#include "model_loader.hpp"
#include "cooked_model.hpp"
#include "game_assets.hpp"
#include "model_requests.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace dusk::pica::models {
namespace data=dusk::native::data;
namespace {
// What a picture may spend on placing models after its first one. A needed
// model does not wait for the next picture, and behind the curtain none does.
constexpr std::uint64_t placeMicroseconds=1000;
constexpr unsigned planPictures=8; // Without a request too: what was drawn grows old.
// What is in memory in a lockstep test, and so its pictures, must not depend
// on how fast the threads were. A read ahead comes in in the picture in which
// it ends by this book, a little slower than the card and core 2 are, or in
// the one that draws it: the game thread waits where the thread is not done.
constexpr std::uint32_t pictureMicroseconds=33333;
constexpr std::uint32_t bookMicroseconds(std::uint32_t raw){return 4500+raw/16;}
constexpr unsigned reportPictures=300;
Loader* running{}; // model_requests.hpp
constexpr const char* needNames[]={"none","archive","scene","created","drawn"};
}
void enter(const void* archive){if(running)running->enter(archive);}
void hold(const void* archive,const SourceIdentity& source,bool cutscene){if(running)running->hold(archive,source,cutscene);}
void holdToo(const SourceIdentity& base,const SourceIdentity& made){if(running)running->holdToo(base,made);}
void release(const void* archive){if(running)running->release(archive);}
CreationStep::State CreationStep::now{};
bool AtOnce::now{};
bool arrived(const void* archive){
    if(!running||AtOnce::now)return true;
    if(CreationStep::now==CreationStep::waits)return false;
    const bool here=running->arrived(archive);
    if(!here&&CreationStep::now==CreationStep::asked)CreationStep::now=CreationStep::waits;
    return here;
}
unsigned readSoFar(){return running?running->counts.read:0;}

bool Loader::start(GameAssets& store,const Host& console,std::uint32_t pool){
    const auto count=data::models().size();
    if(queue.rows||!store.renderer||!count||count>65535)return false;
    queue.rows=static_cast<Row*>(std::calloc(count,sizeof(Row)));
    if(!queue.rows)return false;
    queue.pool=pool;host=console;
    assets=&store;store.loader=this;running=this;
    return true;
}
void Loader::stop(){
    if(!assets)return;
    stopping.store(true,std::memory_order_release);
    bool ended=true;
    for(auto& reader:readers)if(reader.loader){
        reader.ring();
#if defined(__3DS__)
        // Longer than the card's last attempt at a request (data_file.cpp).
        if(!reader.thread)continue;
        if(dusk::native::platformJoinThread(reader.thread,2'000'000'000ull))dusk::native::platformFreeThread(reader.thread);
        else ended=false;
#else
        if(reader.thread.joinable())reader.thread.join();
#endif
    }
    if(ended)for(auto& job:jobs)if(job.row)vacate(job,false); // Else its reader may still write there.
    for(auto* a:assets->assets)if(a&&a->row&&!assets->evict(a))a->row=nullptr;
    assets->loader=nullptr;assets=nullptr;running=nullptr;
    std::free(queue.rows);
}

unsigned Loader::rowOf(const SourceIdentity& source)const{
    return source.bytes&&!GameAssets::banked(source)?data::numberOf(source.sha256):data::none;
}
std::uint32_t Loader::linearOf(unsigned row)const{
    const auto entry=data::models()[row].entry;
    return entry==data::none?0:std::max((data::entries()[entry+1].raw+cooked::imageAlignment-1)&~(cooked::imageAlignment-1),cooked::imageAlignment);
}
void Loader::hold(const void* archive,const SourceIdentity& source,bool cutscene){
    if(!assets)return;
    if(const auto n=rowOf(source);n!=data::none)queue.hold(archive,n,linearOf(n),cutscene);
}
void Loader::holdToo(const SourceIdentity& base,const SourceIdentity& made){
    if(!assets)return;
    const auto from=rowOf(base),to=rowOf(made);
    if(from!=data::none&&to!=data::none)queue.holdToo(from,to,linearOf(to));
}
bool Loader::arrived(const void* archive){
    if(!assets)return true;
    if(refused||cardOut||host.lockstep()){queue.tell(archive);return true;}
    return queue.arrived(archive,std::uint32_t(host.microseconds()/1000));
}
void Loader::created(const SourceIdentity& source){
    if(!assets)return;
    const auto n=rowOf(source);
    const auto bytes=n==data::none?0:linearOf(n);
    if(!bytes)return;
    queue.ask(n,bytes,Need::created);
    hurry(queue.rows[n]);
}
Found Loader::demand(const SourceIdentity& source){
    const auto n=rowOf(source);
    const auto bytes=n==data::none?0:linearOf(n);
    if(!bytes)return Found::unknown;
    auto& row=queue.rows[n];
    const auto before=queue.need(row);
    queue.ask(n,bytes,Need::drawn);
    if(!row.listed)return Found::unknown; // The line is full: the store reads it in this picture.
    if(queue.broken(row))return Found::broken;
    if(lockstep&&fetch(row,false))return Found::here;
    if(row.missed!=queue.clock){
        row.missed=queue.clock;
        hurry(row);
        if(!row.late){
            row.late=true;
            const auto times=++(hidden?counts.lateHidden:counts.late);
            if(times<=32){
                char how[96];
                std::snprintf(how,sizeof how,"%s, wanted as %s, %s, %u KB",hidden?"behind the curtain":"in sight",needNames[unsigned(before)],
                              row.place==Place::coming?"being read":"not asked for",unsigned(bytes>>10));
                say("DLLATE",row,how);
            }
        }
    }
    // Without a thread the picture that needs it reads it, and in a lockstep
    // test it waits for the thread.
    if((synchronous||lockstep)&&row.place==Place::out&&row.after<=queue.clock&&free()>=bytes&&read(row)==Start::noReader)
        for(auto& job:jobs)if(job.row){
            fetch(*job.row,true);
            if(!job.row){read(row);break;}
        }
    if(lockstep)fetch(row,true);
    if(row.place==Place::here)return Found::here;
    ++counts.leftOut;
    return Found::late;
}
bool Loader::has(const SourceIdentity& source)const{return assets&&assets->find(source);}
bool Loader::leftOut(const SourceIdentity& source){
    return assets&&!synchronous&&!lockstep&&!assets->find(source)&&demand(source)==Found::late;
}

void Loader::pump(bool behindCurtain){
    if(!assets)return;
    const auto begun=host.microseconds();
    hidden=behindCurtain;synchronous=refused;lockstep=!refused&&host.lockstep();
    queue.clock=assets->pictures();
    if(const bool out=data::away();out!=cardOut){
        cardOut=out;
        if(!out)queue.again();
        if(host.log)host.log(out?"Native models: the SD card is out, they wait for it\n":"Native models: the SD card is back\n");
    }
    for(auto& job:jobs)if(job.row&&job.state.load(std::memory_order_acquire)==Job::queued){
        if(queue.need(*job.row)!=Need::none||lockstep){job.rank.store(rankOf(*job.row),std::memory_order_relaxed);continue;}
        auto expected=std::uint8_t(Job::queued);
        if(!job.state.compare_exchange_strong(expected,Job::idle,std::memory_order_relaxed))continue; // A reader has it.
        ++counts.dropped;queue.out(*job.row,queue.clock);vacate(job,false);
    }
    for(bool first=true;;first=false){
        Job* next=nullptr;auto most=Need::none;
        for(auto& job:jobs)if(job.row&&job.tried!=queue.clock&&(lockstep?job.due<=queue.clock:job.state.load(std::memory_order_acquire)>=Job::done)){
            const auto need=queue.need(*job.row);
            if(!next||need>most){next=&job;most=need;}
        }
        if(!next||(!first&&!hidden&&!lockstep&&most<Need::created&&host.microseconds()-begun>=placeMicroseconds))break;
        if(lockstep)await(*next);
        place(*next);
    }
    if(queue.changes!=planned||queue.clock-plannedAt>=planPictures){
        watch();
        const auto before=queue.changes;
        queue.plan(*this);
        planned=before;plannedAt=queue.clock;
    }
    counts.peakAhead=std::max<unsigned>(counts.peakAhead,queue.ahead);
    if(!hidden&&!synchronous&&!lockstep)counts.longestPumpUs=std::max(counts.longestPumpUs,unsigned(host.microseconds()-begun));
    if(queue.clock%reportPictures==0)
        if(const auto now=counts.placed+counts.late+counts.lateHidden+counts.evicted+counts.failed+counts.noRoom;now!=reported){reported=now;report();}
}
// The store knows when a model's instances were last drawn.
void Loader::watch(){
    for(const auto& i:assets->liveInstances())if(i.identity&&i.asset->row)i.asset->row->used=std::max<std::uint32_t>(i.asset->row->used,i.lastUse);
}
unsigned Loader::leave(){
    if(!assets)return 0;
    watch();
    unsigned left=0;
    for(const auto n:queue.known()){
        auto& row=queue.rows[n];
        if(queue.turn(row)==Queue::stays||!evict(row))continue;
        queue.out(row,queue.clock+Queue::retryPictures);++left;
    }
    return left;
}

// ---- What the queue asks for (model_queue.hpp, plan) ----------------------
std::uint32_t Loader::free(){return host.room();}
unsigned Loader::slots(){return assets->slotsTaken();}
bool Loader::evict(Row& row){
    if(!assets->evict(static_cast<GameAssets::Asset*>(row.asset)))return false;
    ++counts.evicted;
    return true;
}
void Loader::noRoom(Row& row){
    ++counts.noRoom;
    char more[64];
    std::snprintf(more,sizeof more,"%u KB, %u KB free for models",unsigned(row.bytes>>10),unsigned(free()>>10));
    say("DLNOROOM",row,more);
}
Start Loader::read(Row& row){
    Job* job=nullptr;
    for(auto& j:jobs)if(!j.row){job=&j;break;}
    if(!job)return Start::noReader;
    const auto entry=data::models()[&row-queue.rows].entry;
    const data::ModelParts parts{entry,data::entries()[entry].raw,data::entries()[entry+1].raw};
    auto* cpu=static_cast<std::byte*>(std::malloc(parts.cpuBytes));
    auto* gpu=cpu?static_cast<std::byte*>(linearMemAlign(row.bytes,cooked::imageAlignment)):nullptr;
    if(!gpu){std::free(cpu);return Start::noMemory;}
    if(!synchronous&&!startReaders()){
        refused=synchronous=true;lockstep=false;
        if(host.log)host.log("Native models: no thread to read them, each is read in the picture that needs it\n");
    }
    job->row=&row;job->cpu=cpu;job->gpu=gpu;job->parts=parts;job->cost={};job->begun=queue.clock;job->published=job->refused=false;
    queue.coming(row);
    if(synchronous){run(*job);place(*job);return Start::begun;}
    book=std::max(book,std::uint64_t(queue.clock)*pictureMicroseconds)+bookMicroseconds(parts.cpuBytes+parts.gpuBytes);
    job->due=std::uint32_t(book/pictureMicroseconds)+1;
    job->rank.store(rankOf(row),std::memory_order_relaxed);
    job->state.store(Job::queued,std::memory_order_release);
    readers[far].ring();
    if(queue.need(row)>=Need::created)readers[near].ring();
    return Start::begun;
}
void Loader::await(const Job& job){
    const auto begun=host.microseconds();
    while(job.state.load(std::memory_order_acquire)<Job::done)
#if defined(__3DS__)
        svcSleepThread(100'000);
#else
        std::this_thread::yield();
#endif
    const auto waited=unsigned(host.microseconds()-begun);
    counts.waitedUs+=waited;counts.longestWaitUs=std::max(counts.longestWaitUs,waited);
}
// A lockstep test's draw takes its model from the thread.
bool Loader::fetch(Row& row,bool wait){
    for(auto& job:jobs)if(job.row==&row&&job.tried!=queue.clock){
        if(wait)await(job);
        if(job.state.load(std::memory_order_acquire)>=Job::done)place(job);
        break;
    }
    return row.place==Place::here;
}
// Already handed out: before everything that is only read ahead.
void Loader::hurry(Row& row){
    if(row.place!=Place::coming)return;
    for(auto& job:jobs)if(job.row==&row&&job.state.load(std::memory_order_relaxed)==Job::queued){
        job.rank.store(rankOf(row),std::memory_order_relaxed);
        readers[near].ring();
    }
}
void Loader::vacate(Job& job,bool taken){
    if(!taken){std::free(job.cpu);linearFree(job.gpu);job.boxes.clear();}
    job.row=nullptr;job.cpu=job.gpu=nullptr;job.tried=0;
    job.state.store(Job::idle,std::memory_order_relaxed);
}
// A read that ended: into the renderer's tables, or out of memory.
void Loader::place(Job& job){
    auto& row=*job.row;
    if(!job.tried){
        ++counts.read;counts.rawKb+=(job.parts.cpuBytes+job.parts.gpuBytes)>>10;counts.cardKb+=job.cost.bytes>>10;
        counts.requests+=job.cost.requests;counts.cardUs+=unsigned(job.cost.card/268);counts.unpackUs+=unsigned(job.cost.unpack/268);
    }
    job.tried=queue.clock;
    const auto needed=queue.need(row);
    if(job.state.load(std::memory_order_relaxed)==Job::failed){
        ++counts.failed;
        if(data::away())queue.unread(row);
        else{
            queue.failed(row);
            char more[64];
            std::snprintf(more,sizeof more,"%u times, again in %u pictures",unsigned(row.failures),unsigned(row.after-queue.clock));
            say("DLFAILED",row,more);
        }
        return vacate(job,false);
    }
    if(needed==Need::none){++counts.dropped;queue.out(row,queue.clock);return vacate(job,false);}
    // Only now it says how many slots it takes. Read ahead, it does not take the last ones.
    if(needed<Need::created&&job.parts.cpuBytes>=sizeof(cooked::Header)){
        const auto& h=*reinterpret_cast<const cooked::Header*>(job.cpu);
        if(assets->slotsTaken({h.meshes,h.materials,h.images})>Queue::slotsFor(needed)+10){
            ++counts.refused;queue.out(row,queue.clock+Queue::pausePictures);
            return vacate(job,false);
        }
    }
    const auto& model=data::models()[&row-queue.rows];
    const SourceIdentity source{model.sha256,model.bytes};
    const auto begun=host.microseconds();
    auto* asset=assets->admit(source,{job.cpu,job.parts.cpuBytes},{job.gpu,job.parts.gpuBytes},job.published,&row,&job.boxes);
    if(!asset&&assets->error()==GameAssetError::identity){ // The store read it while the line was full.
        asset=assets->find(source);asset->row=&row;
        queue.came(row,asset);
        return vacate(job,false);
    }
    if(asset){
        const auto took=unsigned(host.microseconds()-begun);
        queue.came(row,asset);
        ++counts.placed;counts.placeUs+=took;
#if defined(DUSK_GAME_DIAGNOSTICS)
        char more[160];
        std::snprintf(more,sizeof more,"%s, %u+%u bytes, card %u us %u bytes %u requests, unpack %u us, %u pictures, place %u us",needNames[unsigned(needed)],
                      unsigned(job.parts.cpuBytes),unsigned(job.parts.gpuBytes),unsigned(job.cost.card/268),unsigned(job.cost.bytes),unsigned(job.cost.requests),
                      unsigned(job.cost.unpack/268),unsigned(queue.clock-job.begun),took);
        say("DLREAD",row,more);
#endif
        return vacate(job,true);
    }
    if(assets->error()==GameAssetError::pack||assets->error()==GameAssetError::inputs){
        // Its sums were right: another read brings the same bytes.
        ++counts.failed;row.failures=Queue::neverAgain;queue.failed(row);
        say("DLFAILED",row,"refused by the renderer");
        return vacate(job,false);
    }
    // No slots or heap for it. A needed one keeps its bytes and comes in when
    // the others have made room, which counts from the next picture on.
    ++counts.refused;
    if(!job.refused){
        job.refused=true;
        say("DLNOROOM",row,assets->admissionError()==Error::budget?assets->renderer->resourceFailure():"no place in the store");
    }
    if(needed>=Need::created){
        watch();
        if(auto* other=queue.leaver(Queue::seen);other&&evict(*other))queue.out(*other,queue.clock+Queue::retryPictures);
        return;
    }
    queue.out(row,queue.clock+Queue::retryPictures);
    vacate(job,false);
}

// ---- The threads ----------------------------------------------------------
void Loader::Reader::ring(){
#if defined(__3DS__)
    if(loader)LightEvent_Signal(&bell);
#else
    {std::lock_guard guard(lock);rung=true;}
    bell.notify_one();
#endif
}
void Loader::Reader::wait(){
#if defined(__3DS__)
    LightEvent_Wait(&bell);
#else
    std::unique_lock guard(lock);
    bell.wait(guard,[this]{return rung;});
    rung=false;
#endif
}
bool Loader::startReaders(){
    if(readers[far].loader)return true;
    const auto begin=[this](Reader& reader,Need least,[[maybe_unused]] int priority){
        reader.loader=this;reader.least=least;
#if defined(__3DS__)
        LightEvent_Init(&reader.bell,RESET_ONESHOT);
        reader.thread=dusk::native::platformCreateThread(serve,&reader,16*1024,priority,2);
        return bool(reader.thread);
#else
        reader.thread=std::thread(serve,&reader);
        return true;
#endif
    };
    // On core 2 with the draw worker (0x27) and the disc's thread (0x2d). far
    // comes after both and takes any read; near takes only what a draw missed
    // or an actor just made, and comes before the disc.
    if(!begin(readers[far],Need::none,0x2e)){readers[far].loader=nullptr;return false;}
    begin(readers[near],Need::created,0x2c);
    return true;
}
void Loader::serve(void* argument){
    auto& reader=*static_cast<Reader*>(argument);
    auto& loader=*reader.loader;
    const auto stopping=[&]{return loader.stopping.load(std::memory_order_acquire);};
    while(!stopping()){
        reader.wait();
        while(!stopping()){
            auto* job=loader.pick(reader.least);
            if(!job)break;
            loader.run(*job);
        }
    }
}
Loader::Job* Loader::pick(Need least){
    for(;;){
        Job* best=nullptr;std::uint32_t most=0;
        for(auto& job:jobs)if(job.state.load(std::memory_order_acquire)==Job::queued){
            const auto rank=job.rank.load(std::memory_order_relaxed);
            if(rank>=unsigned(least)<<28&&(!best||rank>most)){best=&job;most=rank;}
        }
        if(!best)return nullptr;
        auto expected=std::uint8_t(Job::queued);
        if(best->state.compare_exchange_strong(expected,Job::reading,std::memory_order_acquire))return best;
    }
}
void Loader::run(Job& job){
    const bool read=data::readModel(job.parts,job.cpu,job.gpu,job.cost);
    // The boxes of its pieces: every vertex once, here too and while they are still in the cache.
    const auto& model=data::models()[job.row-queue.rows];cooked::Ready ready;
    if(read&&cooked::open(job.cpu,job.parts.cpuBytes,job.parts.gpuBytes,{model.sha256,model.bytes},ready))job.boxes=Model::boxPieces(ready,job.gpu);
#if defined(__3DS__)
    // For the GPU, out of the cache: 0.65 to 1 ms a megabyte, here and not in a picture.
    job.published=read&&(!job.parts.gpuBytes||R_SUCCEEDED(svcFlushProcessDataCache(CUR_PROCESS_HANDLE,reinterpret_cast<u32>(job.gpu),job.parts.gpuBytes)));
#endif
    job.state.store(read?Job::done:Job::failed,std::memory_order_release);
}

// ---- The log --------------------------------------------------------------
void Loader::say(const char* tag,const Row& row,const char* more){
    if(!host.log)return;
    const auto& h=data::models()[&row-queue.rows].sha256;
    char line[256];
    std::snprintf(line,sizeof line,"%s %u %02x%02x%02x%02x%02x%02x%02x%02x %s\n",tag,unsigned(queue.clock),h[0],h[1],h[2],h[3],h[4],h[5],h[6],h[7],more);
    host.log(line);
}
void Loader::report(){
    if(!assets||!host.log)return;
    std::uint32_t here=0,mayLeave=0;unsigned resident=0;
    for(const auto n:queue.known())if(const auto& row=queue.rows[n];row.place==Place::here){
        ++resident;here+=row.bytes;
        if(queue.turn(row)!=Queue::stays)mayLeave+=row.bytes;
    }
    const auto& c=counts;
    char line[560],how[64]="";
    if(synchronous)std::snprintf(how,sizeof how,", no threads");
    else if(lockstep)std::snprintf(how,sizeof how,", in lockstep: waited %u ms, longest %u us",c.waitedUs/1000,c.longestWaitUs);
    std::snprintf(line,sizeof line,
        "DLLOADER %u: late %u (behind the curtain %u), draws left out %u; read %u (%u KB, %u KB of the card in %u requests, card %u ms, unpack %u ms), placed %u in %u us, longest picture %u us; "
        "here %u (%u KB, %u KB may leave), ahead %u KB (most %u), room %u KB; left %u, dropped %u, refused %u, failed %u, no room %u, waits given up %u, line full %u%s\n",
        unsigned(queue.clock),c.late,c.lateHidden,c.leftOut,c.read,c.rawKb,c.cardKb,c.requests,c.cardUs/1000,c.unpackUs/1000,c.placed,c.placeUs,c.longestPumpUs,
        resident,unsigned(here>>10),unsigned(mayLeave>>10),unsigned(queue.ahead>>10),c.peakAhead>>10,unsigned(host.room()>>10),
        c.evicted,c.dropped,c.refused,c.failed,c.noRoom,queue.gatesTimedOut,queue.overflows,how);
    host.log(line);
}
}
