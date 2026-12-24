#include "helpers/native_movie.h"
#include "movie_stream.hpp"
#include "movie_gpu.hpp"
#include "movie_clock.hpp"
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
#include "audio_control.hpp"
#include "top_swaps.hpp"
#include "video_retrace.hpp"
#endif
#include "thread_backend.hpp"
#include "disc.hpp"
#include <dolphin/os/OSRtc.h>
#include "JSystem/JAudio2/JASAiCtrl.h"
#include "JSystem/JAudio2/JASDriverIF.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#if defined(__3DS__)
#include <malloc.h>
#endif
#include <new>
extern "C" void OSReport(const char*,...);

namespace dusk::native::movie {
namespace {
constexpr char title[]="/Movie/demo_movie98_00.thp";
constexpr unsigned frameCount=3778;
constexpr unsigned long long second=1000000000;
struct Packet {
    alignas(32) std::array<std::uint8_t,maxFrame> bytes;
    unsigned compressed;
};
#if defined(DUSK_GAME_DIAGNOSTICS)
// One writer per counter. Collect only after every decoder has joined.
struct Measurements {
    unsigned count{},maxMicros{},overBudget{};
    std::uint64_t sum{};
    void record(std::uint64_t nanos){
        const auto micros=unsigned(nanos/1000);
        ++count;sum+=micros;maxMicros=std::max(maxMicros,micros);
        overBudget+=micros>33333;
    }
    void report(const char* stage,unsigned worker)const{
        OSReport("DLMOVIE_TIME %s %u %u %u %u %u\n",stage,worker,count,
                 count?unsigned(sum/count):0,maxMicros,overBudget);
    }
};
#endif
struct Session {
    Queue queue;
    MovieDeadline deadline;
    // This window belongs to the reader until it has joined, even if the
    // movie is skipped during a read. It uses no linear GPU allocation.
    alignas(32) std::array<unsigned char,256u<<10> sequential;
    std::array<Packet,Queue::readAhead> packets;
    alignas(32) std::array<std::uint8_t,videoBytes> planes[3];
    std::array<std::int16_t,2*560> audio;
    NativeThreadHandle reader,helper,spare;
#if defined(DUSK_GAME_DIAGNOSTICS)
    Measurements reads,decodes[3],conversions[3];
    DeviceTimeline device;
    unsigned submission{};
#endif
    std::atomic<bool> attached{};
    std::atomic<unsigned> reason{};
    unsigned current=~0u,lastAudio{};
    std::uint64_t progress{};
    bool playing{},stopped{},submitted{};
};
bool requested{},retire{};
Session* active{};
Session* closing{};
void destroy(Session* s){s->~Session();std::free(s);}
bool reap(std::uint64_t timeout){
    if(!closing)return true;
    const auto start=timeout?platformThreadTime():0;
    for(auto* handle:{&closing->reader,&closing->helper,&closing->spare}){
        if(!*handle)continue;
        const auto used=timeout?platformThreadTime()-start:0;
        if(!platformJoinThread(*handle,used<timeout?timeout-used:0))return false;
        platformFreeThread(*handle);
        *handle={};
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    closing->reads.report("sd",0);
    for(unsigned i=0;i<3;++i){
        closing->decodes[i].report("codec",i);
        closing->conversions[i].report("colour",i);
    }
#endif
    destroy(closing);closing=nullptr;return true;
}
void fail(Session& s,unsigned code){
    s.reason.store(code,std::memory_order_relaxed);
    s.queue.failed.store(true,std::memory_order_release);
}
bool decoding(const Queue& q){
    return !q.cancel.load()&&!q.failed.load()&&q.claimed.load(std::memory_order_relaxed)<q.frames;
}
void decodePicture(Session& s,unsigned worker){
    auto& q=s.queue;
    unsigned id{};
    auto* slot=q.claim(id);
    if(!slot){platformThreadSleep(500000);return;}
    const auto& packet=s.packets[id%Queue::readAhead];
    auto& dst=s.planes[worker];
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto begin=platformThreadTime();
#endif
    if(THPVideoDecodeSized(packet.bytes.data()+16,packet.compressed,dst.data(),videoBytes,width,height))
        return fail(s,5);
    if(q.cancel.load()||q.failed.load())return;
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto convertedAt=platformThreadTime();
    s.decodes[worker].record(convertedAt-begin);
#endif
    if(!convert(dst,slot->image))return fail(s,6);
#if defined(DUSK_GAME_DIAGNOSTICS)
    s.conversions[worker].record(platformThreadTime()-convertedAt);
#endif
    q.complete(id);
}
template<unsigned worker>
void assist(void* arg){
    auto& s=*static_cast<Session*>(arg);
    while(!s.attached.load(std::memory_order_acquire))platformThreadSleep(100000);
    while(decoding(s.queue))decodePicture(s,worker);
}
void decode(void* arg){
    auto& s=*static_cast<Session*>(arg);
    // Capture all kernel handles before any worker can finish.
    while(!s.attached.load(std::memory_order_acquire))platformThreadSleep(100000);
    auto& q=s.queue;
    if(q.cancel.load())return;
    Disc disc;DiscFile file;
    if(!disc.configureReadAhead(s.sequential.data(),s.sequential.size(),1,
                                s.sequential.size(),s.sequential.size()))return fail(s,10);
    if(disc.open()!=DiscStatus::ready||disc.findFile(title,file)!=DiscFileStatus::ready)return fail(s,1);
    Stream stream;
    std::array<std::uint8_t,headerBytes> header;
    if(!disc.readFile(file,0,header.data(),headerBytes)||
       !stream.open(header,file.size())||stream.frames!=q.frames)return fail(s,2);
    while(decoding(q)){
        // Finish queued audio before working on pictures. Neither decoder
        // can overwrite a packet before its frame has left the display.
        auto* audio=q.writable();
        if(!audio){decodePicture(s,0);continue;}
        auto& packet=s.packets[stream.index%Queue::readAhead];
        const unsigned n=stream.size;
#if defined(DUSK_GAME_DIAGNOSTICS)
        const auto ioStart=platformThreadTime();
#endif
        if(n>maxFrame||!disc.readFile(file,stream.offset,packet.bytes.data(),n))return fail(s,3);
#if defined(DUSK_GAME_DIAGNOSTICS)
        s.reads.record(platformThreadTime()-ioStart);
#endif
        if(q.cancel.load())return;
        Stream::Frame f;
        if(!stream.next(Bytes(packet.bytes).first(n),f))return fail(s,4);
        audio->samples=THPAudioDecode(audio->pcm.data(),f.audio.data(),0);
        if(audio->samples!=f.count)return fail(s,7);
        packet.compressed=unsigned(f.video.size());
        q.publish();
    }
}
s16* audioCallback(s32 samples){
    // JAS holds its critical section across this callback AND the copy
    // from this buffer. Unregistering below takes the same lock.
    auto* s=active;
    if(!s||samples<=0||unsigned(samples)>s->audio.size()/2)return nullptr;
    const bool mixed=s->queue.mix(std::span(s->audio).first(samples*2),JASDriver::getOutputMode()==JAS_OUTPUT_MONO);
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    // The 32 kHz worker increments blocks after its seven calls. A different
    // resampler must provide its own correspondence.
    if(samples==80 && mixed)
        s->device.publish(nativeAudioStatus().blocks,s->queue.audioFrame.load(std::memory_order_relaxed));
#endif
    return mixed?s->audio.data():nullptr;
}
}
void configure(bool value){requested=value;}
bool enabled(){return requested&&!active&&!closing;}
bool open(const char* path,const unsigned short* volumeTable){
    if(!enabled()||!path||std::strcmp(path,title)||!volumeTable)return false;
#if defined(__3DS__)
    auto* memory=memalign(alignof(Session),sizeof(Session));
#else
    auto* memory=std::aligned_alloc(alignof(Session),sizeof(Session));
#endif
    if(!memory){requested=false;return false;}
    auto* s=new(memory) Session;
    s->queue.frames=frameCount;s->queue.volumeTable=volumeTable;
    // Avoid the original three decoder queues and their unbounded startup
    // wait. The reader can service every video job on its own if needed.
    for(int core:{2,-2}){
        s->reader=platformCreateThread(decode,s,48*1024,0x31,core);
        if(s->reader)break;
    }
    if(!s->reader){destroy(s);requested=false;return false;}
    for(int core:{3,-2}){
        s->helper=platformCreateThread(assist<1>,s,32*1024,0x32,core);
        if(s->helper)break;
    }
    // The movie actor spends most of its time asleep on the display clock.
    // A third decoder may run on core 0 only below the game thread.
    // If unavailable the original two workers continue without it.
    s->spare=platformCreateThread(assist<2>,s,32*1024,0x33,0);
    active=s;
    JASDriver::registerMixCallback(audioCallback,MIX_MODE_INTERLEAVE);
    s->progress=platformThreadTime();
    s->attached.store(true,std::memory_order_release);
    OSReport("Native title movie opened, session bytes=%u helper=%u\n",unsigned(sizeof(Session)),unsigned(bool(s->helper)));
    return true;
}
int play(){
    if(!active||active->stopped||active->queue.failed)return 0;
    if(!active->playing){active->playing=true;active->queue.playing=true;active->progress=platformThreadTime();}
    return 1;
}
int pause(){
    if(!active||!active->playing)return 0;
    active->queue.playing=false;active->playing=false;return 1;
}
void setVolume(float fraction){
    if(active&&std::isfinite(fraction))
        active->queue.volume=unsigned(std::clamp(fraction,0.f,1.f)*127.f);
}
std::uint32_t total(){return active?frameCount:0;}
bool playing(){return active&&!active->stopped&&active->playing;}
unsigned retraceInterval(unsigned requested){
    if(!active||active->stopped||!active->playing)return requested;
    return active->deadline.interval(requested);
}
#if defined(DUSK_GAME_DIAGNOSTICS)
std::uint32_t displayedFrame(){return active?active->current:~0u;}
void markSubmission(unsigned picture){
    if(active&&active->submitted)active->submission=picture;
}
#endif
std::uint32_t remaining(){
    if(!active||active->stopped||active->queue.finished())return 0;
    // The last picture still owns its audio. Wait for the mixer to
    // consume the final samples before telling the event to leave.
    return active->current==~0u?~0u:std::max(1u,frameCount-1-active->current);
}
int draw(){
    if(!active)return -2;
    auto& s=*active;auto& q=s.queue;
    if(s.stopped||q.failed.load())return -2;
    // An actor can be asked to draw twice before the same GPU fence.
    if(s.submitted)return int(s.current);
    const auto now=platformThreadTime();
    const auto mixed=q.samplesMixed.load(std::memory_order_relaxed);
    if(mixed!=s.lastAudio){s.lastAudio=mixed;s.progress=now;}
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
    if(s.submission && s.current!=~0u){
        TopSwaps::Mark prior{};
        // Sample only after a refresh following the recorded top swap.
        const bool crossed=topSwaps.read(s.submission,prior) && platformVideoRetraceCount()!=prior.vblank;
        s.device.observe(nativeAudioStatus().completed,s.current,crossed);
        s.submission=0;
    }
#endif
    // This clock measures lack of progress, not the playback position. The
    // movie follows the 32 kHz sample stream, including variable packet sizes.
    if((s.playing||s.current==~0u)&&now-s.progress>5*second){fail(s,8);return -2;}
    unsigned id{};
    const auto* slot=q.current(id);
    if(!slot&&s.current==~0u)return -1;
    const bool fresh=slot&&id!=s.current;
    if(!drawMovieTexture(fresh?std::span<const std::uint32_t>(slot->image):std::span<const std::uint32_t>{},fresh)){
        fail(s,9);return -2;
    }
    s.submitted=true;
    if(fresh){
        s.current=id;s.progress=now;
        if(!id)q.started.store(true,std::memory_order_release);
    }
    s.deadline.update(s.current,q.audioFrame.load(std::memory_order_acquire),q.frames,
                      q.available(s.current+1));
    return int(s.current);
}
void stop(){
    if(!active||active->stopped)return;
    active->stopped=true;active->queue.cancel=true;
    JASDriver::registerMixCallback(nullptr,MIX_MODE_MONO);
}
void finish(){
    if(!active)return;
    stop();
    auto& q=active->queue;
    OSReport("Native title movie decoded=%u shown=%u mixed=%u stalls=%u error=%u\n",
        q.decoded.load(),active->current==~0u?0:active->current+1,q.samplesMixed.load(),
        q.stalls.load(),active->reason.load());
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto& device=active->device;
    OSReport("DLMOVIE_DEVICE %u %u %u %u %u %u\n",device.compared,device.missing,device.pending,
             device.soundAhead,device.videoAhead,active->deadline.adjustments);
    OSReport("DLMOVIE_QUEUE %u %u %u %u %u %u %u %u %u\n",Queue::capacity,Queue::readAhead,
             q.repeated,q.late,q.maxBehind,q.blockedByVideo,q.missingPcm,q.firstGap,q.lastGap);
#endif
    if(q.failed)requested=false;
    retire=true;closing=active;active=nullptr;
    // The game can leave even if the SD reader is still returning from I/O.
    // No thread, stack or decoder storage is freed before a confirmed join.
    reap(0);
}
void beginFrame(){
    if(active)active->submitted=false;
    if(retire){freeMovieTexture();retire=false;}
    if(closing)reap(0);
}
bool shutdown(){finish();return reap(2*second);}
}
