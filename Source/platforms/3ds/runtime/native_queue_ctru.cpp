#include <array>
// The native draw queue's thread on core 2 (native_queue.hpp has the ring):
// its wake-ups, the GPU changing hands between the game thread and it, the
// relays of its fatal errors and GPU stops to the game thread, and the rule
// that leaves it off on a console where it failed twice.
#include "native_queue_ctru.hpp"
#include "native_queue.hpp"
#include "native_queue_sync.hpp"
#include "../native/game_draw_api.hpp"
#include "gpu_sync.hpp"
#include "gpu_canary.hpp"
#include "presentation.hpp"
#include "stereo.hpp"
#include "bootstrap.hpp"
#include "build_identity.hpp"
#include "os_thread.hpp"
#include "profile.hpp"
#include <3ds.h>
#include <dolphin/os.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" void OSReport(const char*,...);
namespace dusk::native {
// The current render target (the framebuffer module; FramebufferHandle is void*).
void* activeFramebuffer();
void devConsoleSecondCoreState(bool on,const char* why);
void devConsoleWorkerStrikes(unsigned strikes);
namespace {
using drawqueue::queue;
// Between syncs below the audio mixer (priority 6, 0x20), raised to 5 only
// while the game thread waits for it to park (as the old shape worker).
constexpr int workerPriority=12;
OSThread workerRecord;
OSThread* gameRecord{};
bool threadRunning{};
Handle wakeEvent{},progressEvent{};
std::uint32_t gameFpscr{};
std::int32_t gameCore{-1};
std::atomic<std::uint64_t> gameWaitTicks{},workerIdleTicks{};
#if defined(DUSK_GAME_DIAGNOSTICS)
// The worker adds, the game thread takes (relaxed: block totals only).
std::atomic<bool> workTimers{};
constexpr unsigned workKinds=DrawWorkerTimes::kinds;
std::array<std::atomic<std::uint64_t>,workKinds> workTicks{};
std::array<std::atomic<std::uint32_t>,workKinds> workCount{};
std::uint64_t workIdleTaken{};
struct WorkSpan {
    unsigned kind;std::uint64_t start;
    explicit WorkSpan(unsigned k):kind(workTimers.load(std::memory_order_relaxed)&&OSGetCurrentThread()==&workerRecord&&k<workKinds?k:workKinds),
        start(kind<workKinds?svcGetSystemTick():0){}
    ~WorkSpan(){
        if(kind>=workKinds)return;
        workTicks[kind].fetch_add(svcGetSystemTick()-start,std::memory_order_relaxed);
        workCount[kind].fetch_add(1,std::memory_order_relaxed);
    }
};
unsigned recordKind(const void* record,std::size_t bytes){
    std::uint32_t kind=0;
    if(record&&bytes>=sizeof kind)std::memcpy(&kind,record,sizeof kind);
    return kind<workKinds?unsigned(kind):0u;
}
#endif
bool (*bloomRunner)(const void*,std::size_t){};
unsigned picturesSinceReport{};

__attribute__((target("arm"))) std::uint32_t readFpscr(){std::uint32_t value;__asm__ volatile("vmrs %0, fpscr":"=r"(value));return value;}
__attribute__((target("arm"))) void writeFpscr(std::uint32_t value){__asm__ volatile("vmsr fpscr, %0"::"r"(value));}

// A fatal error or GPU stop met on the worker: it stops there for good and
// the game thread ends the program the next time it waits for the worker.
std::atomic<const char*> workerFatal{};
std::atomic<int> workerHang{}; // 1: GPU stop, restart advice; 2: GPU stop, send the folder
char workerFatalText[360];
bool relayWorkerFatal(const char* text){
    if(!threadRunning||OSGetCurrentThread()!=&workerRecord)return false;
    std::snprintf(workerFatalText,sizeof(workerFatalText),"%s [second-core draw queue]",text?text:"");
    workerFatal.store(workerFatalText,std::memory_order_release);
    svcSignalEvent(progressEvent);
    return true;
}
bool relayWorkerGpuHang(const char* text,bool restart){
    if(!threadRunning||OSGetCurrentThread()!=&workerRecord)return false;
    std::snprintf(workerFatalText,sizeof(workerFatalText),"%s",text?text:"");
    workerHang.store(restart?1:2,std::memory_order_release);
    svcSignalEvent(progressEvent);
    return true;
}
void wakeWorker(){svcSignalEvent(wakeEvent);}
void waitForWorker(unsigned microseconds){
    const auto start=svcGetSystemTick();
    svcWaitSynchronization(progressEvent,s64(microseconds)*1000);
    gameWaitTicks.fetch_add(svcGetSystemTick()-start,std::memory_order_relaxed);
    if(const int hang=workerHang.load(std::memory_order_acquire))restartAfterGpuHang(workerFatalText,hang==1);
    if(const char* text=workerFatal.load(std::memory_order_acquire))fatal(text);
}
void workerProgress(){svcSignalEvent(progressEvent);}
void workerIdle(unsigned microseconds){
    const auto start=svcGetSystemTick();
    svcWaitSynchronization(wakeEvent,s64(microseconds)*1000);
    workerIdleTicks.fetch_add(svcGetSystemTick()-start,std::memory_order_relaxed);
}
// The game thread asked for the GPU owner while the GPU was lent: the
// records queued before are drawn first. Its own function: the shared-state
// audit takes it as a barrier.
[[gnu::noinline]] void wanted(void*){queue().sync(drawqueue::SyncCause::gpu);}
void gpuToWorker(){platformLendGpu(gameRecord,threadRunning?&workerRecord:nullptr,true,wanted);}
void gpuToGame(){platformLendGpu(gameRecord,threadRunning?&workerRecord:nullptr,false,wanted);}
void* run(void*){
    profile::startThread("draws");
    // The game thread's rounding mode, flush-to-zero and default-NaN bits.
    writeFpscr((readFpscr()&0xf80000ffu)|(gameFpscr&~0xf80000ffu));
    OSReport("Native draw queue: running on core %ld, FPSCR %08lx (game thread %08lx)\n",static_cast<long>(svcGetProcessorID()),
        static_cast<unsigned long>(readFpscr()),static_cast<unsigned long>(gameFpscr));
    queue().run();
    return nullptr;
}
// Runner: the records' meaning.
const char* drawRecord(const void* record,std::size_t bytes,void* target){
#if defined(DUSK_GAME_DIAGNOSTICS)
    WorkSpan span(recordKind(record,bytes));
#endif
    return dusk::pica::game::runQueuedOrLeaveOut(record,bytes,target);
}
void* currentTarget(){return activeFramebuffer();}
bool bloomRecord(const void* settings,std::size_t bytes){
#if defined(DUSK_GAME_DIAGNOSTICS)
    WorkSpan span(8);
#endif
    const auto run=bloomRunner;return run&&run(settings,bytes);
}
char failText[640];
[[noreturn]] void failRecord(const char* why){
    std::snprintf(failText,sizeof(failText),"Native queued draw: %s",why?why:"?");
    fatal(failText);
}
void afterJob(){dusk::pica::game::resumeQueued();}
// Where the game thread syncs: the calling address, how often, and the
// microseconds spent waiting for the worker and drawing what it left
// (reported with the queue counters; addr2line on the ELF names the site).
struct SyncSite {std::uintptr_t at;std::uint32_t calls,takeovers;std::uint64_t waitMicros,takeoverMicros;};
std::array<SyncSite,12> syncSites{};
// The game thread's sync site (installed as drawQueueSyncHook).
[[gnu::noinline]] void syncHere(){
    const auto at=reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
    const auto& c=queue().counters();
    const auto takeovers=c.takeovers;const auto wait=c.waitMicros,taken=c.takeoverMicros;
    queue().sync(drawqueue::SyncCause::other);
    SyncSite* site=nullptr;
    for(auto& s:syncSites)if(s.at==at||!s.at){site=&s;break;}
    if(!site)site=&syncSites.back();
    site->at=at;++site->calls;site->takeovers+=std::uint32_t(c.takeovers-takeovers);
    site->waitMicros+=c.waitMicros-wait;site->takeoverMicros+=c.takeoverMicros-taken;
}
bool jobHere(unsigned kind,const void* arguments,std::size_t bytes){
    return queue().job(drawqueue::Kind(kind),arguments,bytes);
}
// Game code that ends or rewrites its memory [from,to): only the game thread,
// only while the worker still draws the last picture, and only while a record
// that reads some of that memory is still to be drawn (Queue::borrowed).
// Until 2026-12-22 every one of these stopped the worker, and the game thread
// drew what was left: 2 to 7 ms in the middle of the tick in one picture of
// eleven in busy rooms (tests 113 to 116); then any one did while a
// refraction was on its way (4 to 9 ms, tests 139 and 142).
unsigned overlapsPassed{},overlapsStopped{}; // Game thread.
#if defined(DUSK_GAME_DIAGNOSTICS)
bool overlapSyncAlways{};
#else
constexpr bool overlapSyncAlways=false;
#endif
[[gnu::noinline]] void overlapSync(int reason,const void* from,const void* to){
    auto& q=queue();
    if(!threadRunning||OSGetCurrentThread()!=gameRecord||drawqueue::Queue::consuming()||!q.busy())return;
    if(!q.borrowing(from,to)&&!overlapSyncAlways){++overlapsPassed;return;}
    ++overlapsStopped;
    q.sync(reason==1?drawqueue::SyncCause::heap:drawqueue::SyncCause::other);
}
}
#if defined(DUSK_GAME_DIAGNOSTICS)
void setOverlapSyncAlways(bool on){overlapSyncAlways=on;}
void takeOverlapCounts(unsigned& passed,unsigned& stopped){
    static unsigned passedBefore,stoppedBefore;
    passed=overlapsPassed-passedBefore;stopped=overlapsStopped-stoppedBefore;
    passedBefore=overlapsPassed;stoppedBefore=overlapsStopped;
}
void setDrawWorkerTimers(bool on){workTimers.store(on,std::memory_order_relaxed);}
DrawWorkerTimes takeDrawWorkerTimes(){
    DrawWorkerTimes out;
    for(unsigned k=0;k<workKinds;++k){
        out.ticks[k]=workTicks[k].exchange(0,std::memory_order_relaxed);
        out.count[k]=workCount[k].exchange(0,std::memory_order_relaxed);
    }
    const std::uint64_t idle=workerIdleTicks.load(std::memory_order_relaxed);
    out.idle=idle-workIdleTaken;workIdleTaken=idle;
    return out;
}
#endif
DrawQueueChoice chooseDrawQueue(bool forgeRun){
    // Switches: draw-queue-off.txt (off); draw-queue.txt or the old
    // gx-worker.txt: `0` off, `w` the worker on core 2, `d` the records drawn
    // by the game thread at its syncs (no second thread).
    // Learned: a start that had the worker drawing and ended on a fatal error
    // or a GPU stop counts against it; two such starts of a build leave it
    // off (draw-queue-learned.txt says why; the old gx-worker-learned.txt is
    // read as well). A forge.test run measures the build as built.
    constexpr char learnedPath[]="sdmc:/3ds/zeldatp/draw-queue-learned.txt",oldLearnedPath[]="sdmc:/3ds/zeldatp/gx-worker-learned.txt";
    constexpr unsigned strikesOff=2;
    char text[8]{},learned[200]{};
    bool off=false;
    if(auto* file=std::fopen("sdmc:/3ds/zeldatp/draw-queue-off.txt","rb")){std::fclose(file);off=true;}
    if(auto* file=std::fopen("sdmc:/3ds/zeldatp/draw-queue.txt","rb")){(void)std::fread(text,1,sizeof(text)-1,file);std::fclose(file);}
    else if(auto* file=std::fopen("sdmc:/3ds/zeldatp/gx-worker.txt","rb")){(void)std::fread(text,1,sizeof(text)-1,file);std::fclose(file);}
    const char* source=learnedPath;
    if(auto* file=std::fopen(learnedPath,"rb")){(void)std::fread(learned,1,sizeof(learned)-1,file);std::fclose(file);}
    else if(auto* file=std::fopen(oldLearnedPath,"rb")){(void)std::fread(learned,1,sizeof(learned)-1,file);std::fclose(file);source=oldLearnedPath;}
    char label[40]{};unsigned strikes=0;
    const bool thisBuild=std::sscanf(learned,"strikes=%u build=%39[^;\n]",&strikes,label)==2&&!std::strcmp(label,build_identity::buildCode());
    if(!thisBuild){if(learned[0])std::remove(source);learned[0]=0;strikes=0;}
    if(strikes<strikesOff&&gpuCanaryPreviousSessionWord("core2")){
        const auto end=gpuCanaryPreviousEnd();
        const char* how=end==GpuPreviousEnd::fatal?"a fatal error or CPU exception":end==GpuPreviousEnd::gpuStop?"a GPU stop":nullptr;
        if(how){
            ++strikes;
            std::snprintf(learned,sizeof(learned),"strikes=%u build=%s; the start before had the second-core draw queue drawing and ended on %s (see gpu-hangs.txt and log-1.txt); %u such starts turn it off\n",
                strikes,build_identity::buildCode(),how,strikesOff);
            if(auto* file=std::fopen(learnedPath,"wb")){std::fputs(learned,file);std::fclose(file);}
        }
    }
    devConsoleWorkerStrikes(strikes);
    const bool learnedOff=strikes>=strikesOff&&!forgeRun;
    const bool forced=text[0]=='w'||text[0]=='d';
    DrawQueueChoice choice;
    if(off||text[0]=='0'){
        OSReport("Native draw queue: off (SD switch %s)\n",off?"draw-queue-off.txt":"draw-queue.txt");
        devConsoleSecondCoreState(false,off?"draw-queue-off.txt":"draw-queue.txt");
    }else if(learnedOff&&!forced){
        if(char* end=std::strchr(learned,'\n'))*end=0;
        OSReport("Native draw queue: off, learned: %.190s\n",learned);
        OSReport("Native draw queue: delete draw-queue-learned.txt or put w in draw-queue.txt to turn it on again\n");
        devConsoleSecondCoreState(false,"2 failed starts");
    }else{
        if(strikes)OSReport("Native draw queue: on; %u start of this build ended on a failure with it drawing (%u turn it off)\n",strikes,strikesOff);
        choice.threaded=text[0]!='d';choice.on=true;
        devConsoleSecondCoreState(choice.threaded,"same thread (d)");
    }
    return choice;
}
namespace {
// Worker: the painter has ended and its last record is drawn. A named
// function, so that the shared-state audit follows it as the worker's.
bool gameWantsGpu(){return queue().gameWants();}
void drainedPicture(){
    (void)platformSubmitGpuLastPart();
    // A picture with a second image goes on to it as soon as the PICA is
    // through with the first, not after the game's logic tick.
    if(presentation::paired&&presentation::ahead)stereo::presentAhead(gameWantsGpu);
}
}
bool startDrawQueue(bool threaded,void* storage,std::size_t bytes){
    auto& q=queue();
    if(q.mode()!=drawqueue::Mode::off)return false;
    gameRecord=OSGetCurrentThread();gameFpscr=readFpscr();gameCore=svcGetProcessorID();
    profile::startThread("game");
    drawqueue::Runner runner{};
    runner.draw=drawRecord;runner.target=currentTarget;runner.bloom=bloomRecord;runner.fail=failRecord;runner.afterJob=afterJob;
    drawqueue::Platform platform{};platform.gpuToWorker=gpuToWorker;platform.gpuToGame=gpuToGame;
    if(threaded){
        if(R_FAILED(svcCreateEvent(&wakeEvent,RESET_ONESHOT))||R_FAILED(svcCreateEvent(&progressEvent,RESET_ONESHOT))){
            OSReport("Native draw queue: no kernel events; the game thread draws the records\n");
            threaded=false;
        }else{
            platform={wakeWorker,waitForWorker,workerProgress,workerIdle,gpuToWorker,gpuToGame,
                +[]{return std::uint64_t(svcGetSystemTick())*1000000ull/SYSCLOCK_ARM11;},
                +[]{fatal("Second-core draw queue did not stop between two records within 20 s");},
                +[](bool on){OSSetThreadPriority(&workerRecord,on?5:workerPriority);},
                drainedPicture};
        }
    }
    if(!q.start(threaded?drawqueue::Mode::threaded:drawqueue::Mode::deferred,storage,bytes,runner,platform)){
        OSReport("Native draw queue: did not start (%lu bytes of storage)\n",static_cast<unsigned long>(bytes));
        return false;
    }
    if(threaded){
        if(!createThreadOnCore(&workerRecord,run,nullptr,nullptr,128*1024,workerPriority,0,2)){
            // No thread: the game thread consumes the records at its syncs.
            OSReport("Native draw queue: no thread on core 2; the game thread draws the records\n");
            (void)q.deferInstead();
        }else{
            threadRunning=true;OSResumeThread(&workerRecord);
            // A bad end of this start may be the worker's (chooseDrawQueue).
            gpuCanarySessionWord("core2");
        }
    }
    drawQueueSyncHook=syncHere;
    drawQueueJobHook=jobHere;
    drawQueueConsumingHook=+[]{return drawqueue::Queue::consuming();};
    drawQueueOverlapHook=overlapSync;
    fatalRelayHook=relayWorkerFatal;gpuHangRelayHook=relayWorkerGpuHang;
    OSReport("Native draw queue: %s, %lu KiB of records\n",threadRunning?"worker on core 2":"deferred on the game thread",
        static_cast<unsigned long>(bytes/1024));
    return true;
}
void stopDrawQueue(){
    auto& q=queue();
    if(q.mode()==drawqueue::Mode::off)return;
    q.sync();
    drawQueueOverlapHook=nullptr;
    if(!threadRunning)return;
    q.stop();
    const auto deadline=svcGetSystemTick()+2*SYSCLOCK_ARM11;
    while(!OSIsThreadTerminated(&workerRecord)&&svcGetSystemTick()<deadline)svcSleepThread(1000000);
    if(OSIsThreadTerminated(&workerRecord)){
        OSJoinThread(&workerRecord,nullptr);
        // Whatever ends this start from here on is not the worker's doing.
        threadRunning=false;gpuCanarySessionWord(nullptr);
    }else OSReport("Native draw queue: the thread did not end within 2 s\n");
    threadRunning=false;
}
void setDrawQueueBloomRunner(bool (*run)(const void* settings,std::size_t bytes)){bloomRunner=run;}
void wantDrawQueue(bool on){
    auto& q=queue();
    if(q.mode()!=drawqueue::Mode::off)q.accept(on);
}
bool drawQueueThread(){return threadRunning&&OSGetCurrentThread()==&workerRecord;}
bool drawQueueDrawing(){return threadRunning;}
// The picture's close: the worker finishes what it has queued (up to 24 ms)
// while this thread waits, instead of parking it and drawing the rest here
// (that put about 3 ms of draws per picture back on core 0, Ordon route).
// Its own function: the shared-state audit takes it as a barrier.
[[gnu::noinline]] void finishDrawQueuePicture(){
    auto& q=queue();
    if(q.mode()==drawqueue::Mode::off){syncDrawQueue();return;}
    q.sync(drawqueue::SyncCause::frameEnd,threadRunning?24000:0);
}
void drawQueuePainterEnd(){
    // Records left: the worker keeps drawing them during the next logic tick
    // (the overlap hook syncs game code that frees what they read; the
    // picture's close syncs in any case). None left: let the PICA start.
    auto& q=queue();
    // A second image to come: the worker sees to it in any case.
    if(threadRunning&&q.beginOverlap(presentation::paired&&presentation::ahead))return;
    q.sync(drawqueue::SyncCause::frameEnd);
    (void)platformSubmitGpuLastPart();
}
void describeDrawQueue(char* text,std::size_t size){
    const auto& c=queue().counters();
    std::snprintf(text,size,"mode:%s queued:%llu worker:%llu game:%llu syncs:%llu takeovers:%llu",
        queue().mode()==drawqueue::Mode::off?"off":threadRunning?"core2":"deferred",
        static_cast<unsigned long long>(c.queued),static_cast<unsigned long long>(c.drawnByWorker),
        static_cast<unsigned long long>(c.drawnByGame),static_cast<unsigned long long>(c.syncs),static_cast<unsigned long long>(c.takeovers));
}
void reportDrawQueue(bool always){
    auto& q=queue();
    if(q.mode()==drawqueue::Mode::off)return;
    if(!always&&++picturesSinceReport<300)return;
    picturesSinceReport=0;
    const auto& c=q.counters();
    const double tick=1000.0/SYSCLOCK_ARM11;
    OSReport("Native draw queue: %s queued %llu, by worker %llu, by game %llu; syncs %llu (draw %llu gpu %llu ring %llu frame %llu heap %llu other %llu), "
        "takeovers %llu, park waits %llu, ring full %llu, wraps %llu, peak %llu of %lu words, overlaps %llu (%llu finished), "
        "passes %llu, blooms %llu (%llu failed), calls %llu, damaged %llu; game waited %.1f ms, worker idle %.1f ms\n",
        threadRunning?"core 2":"deferred",
        static_cast<unsigned long long>(c.queued),static_cast<unsigned long long>(c.drawnByWorker),static_cast<unsigned long long>(c.drawnByGame),
        static_cast<unsigned long long>(c.syncs),
        static_cast<unsigned long long>(c.syncsBy[0]),static_cast<unsigned long long>(c.syncsBy[1]),static_cast<unsigned long long>(c.syncsBy[2]),
        static_cast<unsigned long long>(c.syncsBy[3]),static_cast<unsigned long long>(c.syncsBy[4]),static_cast<unsigned long long>(c.syncsBy[5]),
        static_cast<unsigned long long>(c.takeovers),static_cast<unsigned long long>(c.parkWaits),static_cast<unsigned long long>(c.ringFull),
        static_cast<unsigned long long>(c.wraps),static_cast<unsigned long long>(c.ringPeakWords),static_cast<unsigned long>(q.capacityWords()),
        static_cast<unsigned long long>(c.overlaps),static_cast<unsigned long long>(c.overlapsFinished),
        static_cast<unsigned long long>(c.passEnds),static_cast<unsigned long long>(c.blooms),static_cast<unsigned long long>(c.bloomFailures),
        static_cast<unsigned long long>(c.calls),static_cast<unsigned long long>(c.damaged),
        double(gameWaitTicks.load(std::memory_order_relaxed))*tick,double(workerIdleTicks.load(std::memory_order_relaxed))*tick);
    const auto& shapes=dusk::pica::game::queueStatistics();
    OSReport("Native draw queue: changes of the game's memory during an overlap: %u went on, %u stopped it; shapes queued %lu, bound on the way %lu, "
             "drawn on the game thread: %lu not bound, %lu too large, %lu outside a pass, %lu not taken\n",
        overlapsPassed,overlapsStopped,shapes.queued,shapes.boundHere,shapes.notBound,shapes.tooLarge,shapes.noPass,shapes.refusedPush);
    for(const auto& s:syncSites)if(s.at)
        OSReport("Native draw queue sync site %08lx: calls %lu takeovers %lu wait %.1f ms takeover %.1f ms\n",
            static_cast<unsigned long>(s.at),static_cast<unsigned long>(s.calls),static_cast<unsigned long>(s.takeovers),
            double(s.waitMicros)/1000,double(s.takeoverMicros)/1000);
}
}
