#include "gpu_sync.hpp"
#if defined(DUSK_PICA_GAME_DRAW)
#include "frame_replay.hpp"
#include "pose_frames.hpp"
#include "c3d_context.hpp"
#endif
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
#include "top_swaps.hpp"
#endif
#include "room_pipeline.hpp"
#include "tape_context.hpp"
#include "logic_pace.hpp"
#if !defined(DUSK_PICA_GAME_DRAW)
#include "gx_front.hpp"
#include "gpu_list_capture.hpp"
#endif
#include "clock.hpp"
#if !defined(DUSK_PICA_GAME_DRAW)
#include "gx_profile.hpp"
#endif
#include "gpu_canary.hpp"
#include "disc.hpp"
#if !defined(DUSK_PICA_GAME_DRAW)
#include "../gx_texture_pica.hpp"
#include "../gx_geometry_pica.hpp"
#endif
#include "gpu_command_arena.hpp"
#include "refresh_lock.hpp"
#include "stereo.hpp"
#include <3ds.h>
#include <3ds/gpu/registers.h>
#include <citro3d.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include <utility>
extern "C" OSThread* OSGetCurrentThread();
extern "C" void OSReport(const char*,...);
extern "C" unsigned duskGxJobRingCopy(u32*,unsigned,u32*);
namespace dusk::native { void gpuCanaryListSubmitted(const u32* list,u32 bytes); }

namespace {
std::atomic<gxCmdQueue_s*> queue{};
std::atomic<OSThread*> renderOwner{};
std::atomic<bool> queueFailure{};
dusk::native::GpuCompletion noteFailure(dusk::native::GpuCompletion result){
    if(result!=dusk::native::GpuCompletion::complete){
        queueFailure.store(true,std::memory_order_release);
        // Console evidence: a PICA that never raises its IRQ leaves lastEntry
        // behind curEntry. The first few failures are enough to tell.
        static unsigned reports;
        if(reports<6){
            ++reports;const auto* q=queue.load(std::memory_order_acquire);
            OSReport("Native GPU completion failed: result=%u entries=%u submitted=%u done=%u max=%u\n",unsigned(result),
                q?unsigned(q->numEntries):0u,q?unsigned(q->curEntry):0u,q?unsigned(q->lastEntry):0u,q?unsigned(q->maxEntries):0u);
        }
    }
    return result;
}
u32* frameCommands{};u32 frameCommandWords{},loggedCommandWords{};unsigned commandReclaims{};
// Full GPU drains by reason, and the `other` ones by call site (render owner
// only). Reported every reportFrames pictures from platformTakeGpuTelemetry.
constexpr unsigned reportFrames=300,callSites=12;
struct CompleteCount {std::uint32_t count{};std::uint64_t ticks{};};
std::array<CompleteCount,unsigned(dusk::native::GpuCompleteReason::count)> completeByReason{};
struct CompleteSite {const void* caller{};CompleteCount total{};};
std::array<CompleteSite,callSites> completeSites{};CompleteCount completeSiteOverflow{};
unsigned framesSinceReport{};
// Sleeps between queue checks by step (pollPause), same window and owner.
std::uint32_t finePolls{},coarsePolls{};
// Render-owner telemetry and incremental submission state.
dusk::native::GpuFrameTelemetry telemetry{};
unsigned chunkDraws{},drawsSinceSubmit{};
// The draws of the part being assembled (platformSetGpuFirstPart): firstPart
// at the start of a picture, doubled after each automatic split up to
// chunkDraws.
unsigned firstPart{},partDraws{};std::uint64_t startTicks[2]{}; // Begin to first draw and to first list, summed for the log.
unsigned pictureLimit{},wordThreshold{};
// See platformHoldGpuChunks and platformGpuSpanSerial (gpu_sync.hpp).
bool chunkHold{};std::uint32_t spanSerial{};
// platformSetGpuStoppedStart: parts held back behind a queue that was not
// executing, and the times the queue was started there instead.
bool startStopped{};std::uint32_t stoppedHeld{},stoppedStarted{};
// platformSubmitGpuLastPart: the last part sent with two lists or more ahead.
std::atomic<bool> lastPartAtOnce=true;std::atomic<std::uint32_t> lastPartsSent{};
// When the picture's GPU frame began; its first draw and its first list.
std::uint64_t pictureBegan{};bool firstDrawDue{},firstListDue{};
// GPU time diagnostics (platformSetGpuDiagnostics): one draw per list, and
// the painter phase whose draws the lists being assembled hold.
bool drawTimes{},frameOneDraw{},previousFrameOneDraw{};unsigned currentPhase{};
bool flushRawPresent=true;
std::uint32_t phaseSplits{},phaseSplitsHeld{};
// LCD retrace count observed when the previous frame's queue (including its
// display transfer and buffer swap request) was seen complete.
u32 idleRetrace{};bool idleRetraceValid{};
// The GSP event thread calls the original queue handler and C3D callback
// inside this gate. An idle flag alone precedes callback completion in libctru.
LightLock lifecycleGate=1;
// Citro3D calls gfxScreenSwapBuffers from its queue completion callback.
// Both the callback and the paced producer hold lifecycleGate. The wrapper
// hands the requests back after GPU/LCD work drains, before VBlank waiting.
// Without the paced producer the refresh lock (refresh_lock.hpp) decides when
// a finished picture's swap is asked for: at once, or by onTopRefresh.
dusk::native::RefreshLock topLock;
std::atomic<bool> topLockOn{true};
std::uint32_t topWaits{};std::uint64_t topWaitTicks{}; // render owner, for the report
// This thread is inside the queue's own interrupt handler, gate held.
thread_local bool inQueueHandler{};
std::atomic_bool deferLcdSwaps{};
std::atomic<unsigned> deferredLcdSwaps{};
constexpr unsigned swapTop=1,swapTopStereo=2,swapBottom=4;
bool validQueue(const gxCmdQueue_s* input) {
    return input && input->maxEntries && input->numEntries <= input->maxEntries &&
        input->curEntry <= input->numEntries && input->lastEntry <= input->curEntry;
}
bool elapsed(std::uint64_t start,std::uint64_t ticks) {
    return std::uint64_t(svcGetSystemTick())-start>=ticks;
}
// GPU patience. The console PICA is asynchronous: a job can be slow, or never
// signal at all. A wait that passes its ordinary timeout with a job in flight
// keeps waiting up to patienceNanoseconds: a late completion is logged with
// its time and the game goes on; a silent job is a hang and goes to the GPU
// guard (gpu_canary_ctru.cpp), which saves the evidence and restarts.
constexpr std::uint64_t patienceNanoseconds=6000000000ull;
// Between checks of the queue a wait sleeps without holding the IRQ gate (the
// GSP event thread takes it). 100 us steps for the first 2 ms: the usual
// frame-begin and completion tail is well under 1 ms, and the earlier 1 ms
// steps rounded every wait up (Alpha 6 console: gpu_begin 1.01 ms median
// against a 0.59 ms GPU tail). Longer waits go on in 1 ms steps. The
// deadlines below are measured in ticks and unchanged.
//
// The event thread ends such a sleep the moment the queue's last job is over
// (gxCmdQueueInterrupt below). A picture the PICA finishes last waits 3 to 6
// ms at its close: with the 1 ms steps alone, its display transfers started
// half a step late on average, with the PICA standing still. The steps stay
// as the clock of the timeouts and of the guard.
LightEvent queueIdleEvent;
std::atomic<bool> idleWanted{};
bool wakeOnIdle=true;
void pollPause(std::uint64_t start){
    constexpr std::uint64_t fineTicks=2*dusk::native::nativeTickFrequency/1000;
    const bool fine=std::uint64_t(svcGetSystemTick())-start<fineTicks;
    ++(fine?finePolls:coarsePolls);
    const s64 step=fine?100000:1000000;
    if(wakeOnIdle&&idleWanted.load(std::memory_order_relaxed))(void)LightEvent_WaitTimeout(&queueIdleEvent,step);
    else svcSleepThread(step);
}
bool jobInFlight(gxCmdQueue_s* input,gxCmdEntry_s& entry,unsigned& index,unsigned& count,std::uint64_t& submitted){
    if(LightLock_TryLock(&lifecycleGate))return false;
    const bool flying=validQueue(input)&&input->lastEntry<input->curEntry;
    if(flying){
        entry=input->entries[input->lastEntry];index=input->lastEntry;count=input->numEntries;
        u32 record[14];
        if(duskGxJobRingCopy(record,1,nullptr)==1&&!std::memcmp(record,entry.data,sizeof(entry.data)))
            submitted=(std::uint64_t(record[9])<<32)|record[8];
    }
    LightLock_Unlock(&lifecycleGate);
    return flying;
}
}
extern "C" void duskOriginalGxCmdQueueInterrupt(GSPGPU_Event);
extern "C" bool duskGxQueueRunning(void);
extern "C" void duskGxJobMarkAssumed(void);
// GPU time sums of ctru_gxqueue.c (same layout as its duskGxJobTimes).
extern "C" void duskGxJobTimesTake(void* out,unsigned bytes);
extern "C" volatile u32 duskGxGapKind;
extern "C" volatile u32 duskGxQueueTag;
extern "C" volatile u32 duskGxQueueOwner;
extern "C" volatile u32 duskGxOwnerTiming;
extern "C" void duskGxOwnerTimesTake(u32*,u16*,u32*,u16*);
namespace {
// Gate held. The handler runs Citro3D's completion callback, which asks for
// the buffer swaps (__wrap_gfxScreenSwapBuffers).
void queueInterrupt(GSPGPU_Event irq){
    inQueueHandler=true;duskOriginalGxCmdQueueInterrupt(irq);inQueueHandler=false;
}
}
extern "C" volatile u32 duskGxQueueTexClass;
namespace {
// GPU time by texture state (the gpu stage of a measured dump, one draw per
// list): the open list is read just before it is closed, keeping a copy of
// the texture unit 0 and blend registers it writes, and the list is tagged
// with a class of the state its draw ran with. 0: texture unit 0 off; else
// 1+2*(size*6+mips*3+depth)+blend, size 0..4 = largest side <=32/64/128/256/
// more, depth 0..2 = 24-32/16/4-8 bits per texel. measured_dump.hpp prints
// the sums as [measure gpu textures]. Diagnostic only: never with drawTimes off.
struct TextureShadow{u32 config{},dim{},lod{},type{},colorOp{};};
TextureShadow textureShadow;
// The same lists by draw (platformTakeGpuDrawTable): the registers that name
// one, as the open list leaves them. A new kind takes the next line; once all
// are taken the rest share line 0.
struct DrawKind {
    // What a texture unit reads: its registers DIM, PARAM, LOD, ADDR and TYPE.
    struct Image { u32 dim{},param{},lod{},address{},type{};bool operator==(const Image&) const=default; };
    u32 phase{},count{},indices{},config{},blend{},depth{};
    Image image[3]{};
    bool operator==(const DrawKind&) const=default;
};
constexpr unsigned drawKindCapacity=832; // DUSK_GX_OWNERS
struct DrawKinds { std::array<DrawKind,drawKindCapacity> kind; unsigned used{1}; };
std::unique_ptr<DrawKinds> drawKinds;
DrawKind drawShadow;
u32 drawKindNow(){
    if(!drawKinds)return 0;
    drawShadow.phase=currentPhase;
    DrawKind now=drawShadow;
    for(unsigned u=0;u<3;++u)if(!(now.config>>u&1))now.image[u]={};
    auto& kinds=*drawKinds;
    for(unsigned n=1;n<kinds.used;++n)if(kinds.kind[n]==now)return n;
    if(kinds.used==drawKindCapacity)return 0;
    kinds.kind[kinds.used]=now;
    return kinds.used++;
}
void drawWrite(unsigned reg,u32 value,u32 mask){
    // Unit 0 starts at 0x81 and has its type apart; 1 and 2 at 0x91 and 0x99.
    const auto imageWord=[&]()->u32*{
        for(unsigned n=0;n<3;++n){
            static constexpr unsigned first[]{0x82,0x92,0x9A},type[]{0x8E,0x96,0x9E};
            auto& i=drawShadow.image[n];
            if(reg==type[n])return &i.type;
            if(reg>=first[n]&&reg<first[n]+4)return reg==first[n]?&i.dim:reg==first[n]+1?&i.param:reg==first[n]+2?&i.lod:&i.address;
        }
        return nullptr;
    };
    u32* target=reg==0x80?&drawShadow.config:reg>=0x82&&reg<=0x9E?imageWord():
        reg==0x101?&drawShadow.blend:reg==0x107?&drawShadow.depth:reg==0x227?&drawShadow.indices:reg==0x228?&drawShadow.count:nullptr;
    if(!target)return;
    u32 bits{};for(unsigned b=0;b<4;++b)if(mask&(1u<<b))bits|=0xFFu<<(8*b);
    *target=(*target&~bits)|(value&bits);
}
void shadowWrite(unsigned reg,u32 value,u32 mask){
    u32 bits{};for(unsigned b=0;b<4;++b)if(mask&(1u<<b))bits|=0xFFu<<(8*b);
    u32* target=reg==0x80?&textureShadow.config:reg==0x82?&textureShadow.dim:reg==0x84?&textureShadow.lod:
        reg==0x8E?&textureShadow.type:reg==0x100?&textureShadow.colorOp:nullptr;
    if(target)*target=(*target&~bits)|(value&bits);
}
void readOpenList(){
    u32* buffer{};u32 size{},offset{};GPUCMD_GetBuffer(&buffer,&size,&offset);
    for(u32 at=0;buffer&&at+1<offset;){
        const u32 header=buffer[at+1];
        const unsigned reg=header&0xFFFF,mask=(header>>16)&15,extra=(header>>20)&255;
        const bool consecutive=header>>31;
        if(at+2+extra>offset)break;
        shadowWrite(reg,buffer[at],mask);drawWrite(reg,buffer[at],mask);
        for(unsigned i=0;i<extra;++i){
            const unsigned to=consecutive?reg+1+i:reg;
            shadowWrite(to,buffer[at+2+i],mask);drawWrite(to,buffer[at+2+i],mask);
        }
        at+=2+extra+(extra&1);
    }
    duskGxQueueOwner=drawKindNow();
    const auto& s=textureShadow;
    if(!(s.config&1)){duskGxQueueTexClass=0;return;}
    const unsigned side=std::max((s.dim>>16)&0x7FF,s.dim&0x7FF);
    const unsigned sideClass=side<=32?0:side<=64?1:side<=128?2:side<=256?3:4;
    const unsigned mips=((s.lod>>16)&15)!=0;
    const unsigned format=s.type&15;
    const unsigned depth=format<=1?0:format<=6?1:2;
    const unsigned blend=(s.colorOp>>8)&1;
    duskGxQueueTexClass=1+2*(sideClass*6+mips*3+depth)+blend;
}
struct GxJobTimes {
    std::uint64_t busy[4];
    std::uint64_t idle,turnaround,longestList;
    std::uint64_t tagBusy[16];
    std::uint32_t jobs,lists;
    std::uint32_t tagJobs[16];
    std::uint64_t idleFirst,idleLast;
};
static_assert(unsigned(dusk::native::gpuPhaseCount)==DUSK_SHADOW_GPU_LINK_PASS && DUSK_SHADOW_GPU_TAG_END<=16);
// Sums over the report window (reportFrames pictures).
struct GpuTimeReport {
    std::uint64_t lists,copies,fills,idle,idleFirst,idleLast,turnaround,longest,phase[16];
    std::uint32_t jobs,listCount,pictures,phaseLists[16];
    float longestMs;
};
GpuTimeReport gpuTimes{};
// A missing PPF event alone says nothing about the transfer engine. Advance
// the queue only if readback confirms that this exact transfer finished.
constexpr std::uint64_t transferPatienceNanoseconds=1000000000ull;
constexpr unsigned lostTransferLimit=4;
unsigned lostTransfers{};
// A command list silent for the whole patience (Alpha 21 console, hang 1, a
// list of seven ordinary draws): the PICA stopped, or its completion event
// never reached the queue, as for the transfers above. Before the guard ends
// the session, a helper thread reads blocks of the PICA's own registers back
// through GSP (which draw of the list it had loaded) and sends a list of two
// FINALIZE writes straight to GSP, outside the queue: an idle PICA runs it and
// its P3D event completes the silent job, so the queue moves on and the game
// with it. A helper, because GSP may never answer while the PICA is stopped;
// the guard writes its evidence whatever the helper does.
constexpr unsigned lostListLimit=4;
constexpr std::uint64_t probeWaitNanoseconds=700000000ull;
// The probe above is OFF unless the SD has gpu-probe-on.txt (Alpha 32,
// 2026-12-09). GSPGPU_ReadHWRegs runs in GSP on core 1, with every other
// system module; on a stopped PICA it can stall there (the dump's
// read of the same registers froze the console). A stalled core 1 takes FS,
// sockets, ptm and the MCU with it, so the guard's evidence and every reboot
// route die too: the item wheel freeze (F_SP108, D-pad Up,
// 16:09) left no heartbeat, no agent, no Wi-Fi and no Luma dump. The probe's
// gain never showed on hardware: no "PPF event lost" or "completion event
// recovered" line in 806 console logs. Without it a silent job goes straight
// to gpuHang: evidence (the last 32 GSP jobs), then the stuck-game reboot.
bool probeAllowed{};
unsigned lostLists{};
u32* probeList{}; // 16 bytes of linear memory (two FINALIZE writes), made at GX_BindQueue
struct ProbeHelper {
    dusk::native::GpuListProbe result;
    std::atomic<unsigned> publishedBlocks{};
    std::atomic<bool> readsDone{},sentDone{},finished{true};
    std::uint64_t submitted{};
    bool sendList{};
};
ProbeHelper probeHelper;
// Emulator test of this path (Azahar never loses an event): SD file
// gpu-lost-list-test.txt "frame=N" drops the P3D event of the first command
// list completing once N GPU frames have begun.
unsigned long long lostListTestFrame{},framesBegun{};
std::atomic<bool> dropNextList{},droppedForTest{};
void probeHelperMain(void*){
    auto& r=probeHelper.result;
    // Read the external transfer/fill state first so a failed internal
    // register read can still leave useful evidence. Avoid upload ports.
    static constexpr std::uint32_t common[][2]={{0x400000,14},{0x400c00,11},{0x4018e0,5},{0x401000+4*0x110,15}};
    static constexpr std::uint32_t draw[][2]={{0x401000+4*0x080,32},{0x401000+4*0x200,32},
        {0x401000+4*0x220,14},{0x401000+4*0x2b0,14}};
    static_assert(std::size(common)+std::size(draw)==dusk::native::GpuListProbe::blockCapacity);
    static_assert(14+11+5+15+32+32+14+14<=dusk::native::GpuListProbe::wordCapacity);
    unsigned used=0;
    const auto read=[&](const auto& blocks){
        for(const auto& block:blocks){
            const auto n=r.blocks;
            r.blockOffset[n]=block[0];r.blockWords[n]=block[1];
            r.blockResult[n]=GSPGPU_ReadHWRegs(block[0],r.words+used,u8(block[1]*4));
            used+=block[1];++r.blocks;
            probeHelper.publishedBlocks.store(r.blocks,std::memory_order_release);
        }
    };
    read(common);read(draw);
    probeHelper.readsDone.store(true,std::memory_order_release);
    if(probeHelper.sendList){
        // GX_ProcessCommandList (libctru 2.7), with the flush flag.
        const u32 command[8]{0x01000101,u32(reinterpret_cast<std::uintptr_t>(probeList)),16,0,0,0,0,1};
        r.sendResult=gspSubmitGxCommand(command);
        probeHelper.sentDone.store(true,std::memory_order_release);
    }
    probeHelper.finished.store(true,std::memory_order_release);
}
bool sameJob(const gxCmdQueue_s* input,const gxCmdEntry_s& entry,unsigned index){
    return validQueue(input)&&input->lastEntry<input->curEntry&&input->lastEntry==index&&
        !std::memcmp(input->entries[index].data,entry.data,sizeof(entry.data));
}
bool completedTransfer(const dusk::native::GpuListProbe& probe,const gxCmdEntry_s& entry){
    if(probe.blocks<2||probe.blockResult[0]<0||probe.blockResult[1]<0)return false;
    const auto* dma=probe.words+probe.blockWords[0];
    constexpr u32 transferBusy=1u<<30, transferFinished=1u<<8;
    if((probe.words[13]&transferBusy)||(dma[6]&(transferFinished|1u))!=transferFinished)return false;
    const auto address=[](u32 word){return osConvertVirtToPhys(reinterpret_cast<const void*>(std::uintptr_t(word)));};
    const auto* w=entry.data;
    const u32 in=address(w[1]),out=address(w[2]);
    if(!in||!out||dma[0]!=in>>3||dma[1]!=out>>3)return false;
    if((w[0]&0xff)==3)return dma[2]==w[4]&&dma[3]==w[3]&&dma[4]==w[5];
    return dma[8]==w[3]&&dma[9]==w[4]&&dma[10]==w[5]&&dma[4]==w[6];
}
// Only the helper talks to GSP. It may block on a stopped GPU. Publish each
// returned block independently, and never copy a block still being filled.
bool probeSilentJob(gxCmdQueue_s* input,const gxCmdEntry_s& entry,unsigned index,std::uint64_t submitted,unsigned waited,bool final){
    using dusk::native::GpuListProbe;
    if(!probeAllowed)return false;
    const unsigned type=entry.data[0]&0xff;
    const bool transfer=type==3||type==4;
    GpuListProbe snapshot{};
    snapshot.type=type;snapshot.tried=true;
    if(probeHelper.finished.load(std::memory_order_acquire)){
        probeHelper.result={};probeHelper.submitted=submitted;
        probeHelper.publishedBlocks.store(0,std::memory_order_relaxed);
        probeHelper.readsDone.store(false,std::memory_order_relaxed);
        probeHelper.sentDone.store(false,std::memory_order_relaxed);
        probeHelper.sendList=type==1&&probeList&&lostLists<lostListLimit;
        probeHelper.finished.store(false,std::memory_order_release);
        snapshot.helperStarted=threadCreate(probeHelperMain,nullptr,16*1024,0x18,-2,true)!=nullptr;
        if(!snapshot.helperStarted)probeHelper.finished.store(true,std::memory_order_release);
    }else snapshot.helperStarted=probeHelper.submitted==submitted;
    const auto start=std::uint64_t(svcGetSystemTick());
    const std::uint64_t wait=(probeWaitNanoseconds/1000)*dusk::native::nativeTickFrequency/1000000;
    bool moved=false,recoveredTransfer=false;
    while(snapshot.helperStarted&&!elapsed(start,wait)){
        if(!LightLock_TryLock(&lifecycleGate)){
            moved=!sameJob(input,entry,index);
            if(!moved&&transfer&&lostTransfers<lostTransferLimit&&probeHelper.readsDone.load(std::memory_order_acquire)&&
                    completedTransfer(probeHelper.result,entry)){
                queueInterrupt(GSPGPU_EVENT_PPF);
                duskGxJobMarkAssumed();
                recoveredTransfer=moved=true;
            }
            LightLock_Unlock(&lifecycleGate);
            if(moved)break;
        }
        if(probeHelper.finished.load(std::memory_order_acquire)&&!probeHelper.sentDone.load(std::memory_order_relaxed))break;
        svcSleepThread(1000000);
    }
    if(snapshot.helperStarted){
        const auto& source=probeHelper.result;
        snapshot.readsDone=probeHelper.readsDone.load(std::memory_order_acquire);
        snapshot.sentDone=probeHelper.sentDone.load(std::memory_order_acquire);
        if(snapshot.sentDone)snapshot.sendResult=source.sendResult;
        snapshot.blocks=probeHelper.publishedBlocks.load(std::memory_order_acquire);
        unsigned used=0;
        for(unsigned b=0;b<snapshot.blocks;++b){
            snapshot.blockOffset[b]=source.blockOffset[b];snapshot.blockWords[b]=source.blockWords[b];
            snapshot.blockResult[b]=source.blockResult[b];used+=source.blockWords[b];
        }
        std::copy_n(source.words,used,snapshot.words);
    }
    if(!moved&&!LightLock_TryLock(&lifecycleGate)){
        moved=!sameJob(input,entry,index);
        LightLock_Unlock(&lifecycleGate);
    }
    snapshot.answered=moved;
    snapshot.waitedMilliseconds=unsigned((std::uint64_t(svcGetSystemTick())-start)*1000/dusk::native::nativeTickFrequency);
    if(!moved){if(final)dusk::native::gpuCanaryListProbe(snapshot);return false;}
    char text[240];
    if(recoveredTransfer){
        ++lostTransfers;
        std::snprintf(text,sizeof(text),"Note: transfer job %u type %u silent %u ms, readback confirms completion; PPF event lost, game went on (%u of %u)\n",
            index,type,waited,lostTransfers,lostTransferLimit);
    }else if(type==1&&snapshot.sentDone&&snapshot.sendResult>=0){
        ++lostLists;
        std::snprintf(text,sizeof(text),"Note: list job %u silent %u ms, then the queue completed: completion event recovered, game went on (%u of %u)%s\n",
            index,waited,lostLists,lostListLimit,droppedForTest.exchange(false)?" [dropped by gpu-lost-list-test.txt]":"");
    }else return true; // a real event raced the readback
    OSReport("Native GPU guard: %s",text);
    dusk::native::gpuCanaryNote(text);
    return true;
}
// On success the caller owns lifecycleGate; all other returns release it.
dusk::native::GpuCompletion idleAndLock(gxCmdQueue_s* input,std::uint64_t start,
        std::uint64_t ticks,bool run=true) {
    using dusk::native::GpuCompletion;
    // Asked for before the first look at the queue: a job that ends between a
    // look and the sleep after it leaves the event set, and the sleep returns.
    struct Wanted {
        Wanted(){idleWanted.store(true,std::memory_order_seq_cst);}
        ~Wanted(){idleWanted.store(false,std::memory_order_relaxed);}
    } wanted;
    const std::uint64_t patience=(patienceNanoseconds/1000)*dusk::native::nativeTickFrequency/1000000;
    bool late=false;gxCmdEntry_s lateEntry{};unsigned transferProbed=~0u;
    for(;;) {
        if(!LightLock_TryLock(&lifecycleGate)) {
            if(!validQueue(input)){LightLock_Unlock(&lifecycleGate);return GpuCompletion::exhausted;}
            if(gxCmdQueueWait(input,0)&&input->lastEntry==input->numEntries){
                if(late)dusk::native::gpuSlowJob(lateEntry.data,unsigned((std::uint64_t(svcGetSystemTick())-start)*1000/dusk::native::nativeTickFrequency));
                return GpuCompletion::complete;
            }
            // Stopped pending entries must execute before any Stop/Clear.
            if(run)gxCmdQueueRun(input);
            LightLock_Unlock(&lifecycleGate);
        }
        if(!run)return GpuCompletion::timedOut;
        if(elapsed(start,ticks)){
            gxCmdEntry_s entry{};unsigned index{},count{};auto submitted=start;
            if(!jobInFlight(input,entry,index,count,submitted)){
                // Nothing submitted is pending: an ordinary queue timeout.
                if(!late||elapsed(start,patience))return GpuCompletion::timedOut;
            }else{
                late=true;lateEntry=entry;
                const auto waited=unsigned((std::uint64_t(svcGetSystemTick())-submitted)*1000/dusk::native::nativeTickFrequency);
                const std::uint64_t transferPatience=(transferPatienceNanoseconds/1000)*dusk::native::nativeTickFrequency/1000000;
                const auto type=entry.data[0]&0xff;
                if((type==3||type==4)&&transferProbed!=index&&elapsed(submitted,transferPatience>ticks?transferPatience:ticks)){
                    transferProbed=index;
                    if(probeSilentJob(input,entry,index,submitted,waited,false)){late=false;start=std::uint64_t(svcGetSystemTick());continue;}
                }
                if(elapsed(submitted,patience>ticks?patience:ticks)){
                    if(probeSilentJob(input,entry,index,submitted,waited,true)){late=false;start=std::uint64_t(svcGetSystemTick());continue;}
                    dusk::native::gpuCanaryHangPicture(frameOneDraw,previousFrameOneDraw);
                    dusk::native::gpuHang(entry.data,index,count,waited);
                }
            }
        }
        pollPause(start);
    }
}
bool entriesFree(gxCmdQueue_s* input,unsigned count) {
    if(LightLock_TryLock(&lifecycleGate))return false;
    const bool room=validQueue(input)&&count&&count<=unsigned(input->maxEntries-input->numEntries);
    LightLock_Unlock(&lifecycleGate);return room;
}
dusk::native::GpuCompletion reserveEntries(gxCmdQueue_s* input,unsigned count,
        std::uint64_t start,std::uint64_t ticks) {
    using dusk::native::GpuCompletion;
    for(;;) {
        if(!LightLock_TryLock(&lifecycleGate)) {
            if(!validQueue(input)||!count||count>input->maxEntries){
                LightLock_Unlock(&lifecycleGate);return GpuCompletion::exhausted;
            }
            if(unsigned(input->maxEntries-input->numEntries)>=count){
                LightLock_Unlock(&lifecycleGate);return GpuCompletion::complete;
            }
            LightLock_Unlock(&lifecycleGate);
            const auto result=idleAndLock(input,start,ticks);
            if(result!=GpuCompletion::complete)return result;
            gxCmdQueueStop(input);gxCmdQueueClear(input);
            // Leave it stopped, matching C3D_FrameBegin. The next completion
            // or FrameEnd runs it after its complete operation is assembled.
            LightLock_Unlock(&lifecycleGate);return GpuCompletion::complete;
        }
        if(elapsed(start,ticks))return GpuCompletion::timedOut;
        pollPause(start);
    }
}
constexpr std::uint64_t queueTimeout=500000000;
std::uint64_t queueTicks(std::uint64_t ns){
    return (ns*dusk::native::nativeTickFrequency+999999999)/1000000000;
}
}
// Capture the public queue binding made by C3D_Init/Fini. Keep Citro3D's own
// queue, IRQ handler and completion callback; do not read a private C3D context
// or replace its callbacks. Linker wrapping supplies the actual binding call.
extern "C" void __real_GX_BindQueue(gxCmdQueue_s*);
extern "C" void __real_gfxScreenSwapBuffers(gfxScreen_t,bool);
extern "C" void __real_gspSetEventCallback(GSPGPU_Event,ThreadFunc,void*,bool);
static void submitLcdSwap(gfxScreen_t screen,bool stereo){
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
    if(screen==GFX_TOP)
        dusk::native::topSwaps.publish(C3D_FrameCounter(0),u32(svcGetSystemTick()),gspIsPresentPending(GFX_TOP));
#endif
    __real_gfxScreenSwapBuffers(screen,stereo);
}
extern "C" void __wrap_gfxScreenSwapBuffers(gfxScreen_t screen,bool stereo){
    // Citro3D asks for a stereo swap only with a right-eye target; the
    // stereo pair is one 800-line target on the left eye (stereo.hpp).
    if(screen==GFX_TOP&&dusk::native::stereo::presentedStereo())stereo=true;
    if(deferLcdSwaps.load(std::memory_order_relaxed)){
        const unsigned request=screen==GFX_TOP?swapTop|(stereo?swapTopStereo:0):swapBottom;
        deferredLcdSwaps.fetch_or(request,std::memory_order_relaxed);
        return;
    }
    if(screen!=GFX_TOP){submitLcdSwap(screen,stereo);return;}
    // Citro3D's completion callback: the picture's transfer has just ended.
    if(inQueueHandler){
        if(topLock.ready(C3D_FrameCounter(0),stereo)){submitLcdSwap(screen,stereo);topLock.submitted();}
        return;
    }
    // A buffer the CPU wrote (updateVideoPresentation).
    LightLock_Lock(&lifecycleGate);
    submitLcdSwap(screen,stereo);topLock.submitted();
    LightLock_Unlock(&lifecycleGate);
}
// Each refresh of the top screen: Citro3D counts it, then the refresh lock
// asks for a kept picture. On GSP's event thread, before the threads that wait
// for the refresh are woken. The game thread never waits for a refresh with
// the gate held.
static ThreadFunc topRefreshNext{};static void* topRefreshNextData{};
static void onTopRefresh(void*){
    topRefreshNext(topRefreshNextData);
    LightLock_Lock(&lifecycleGate);
    if(topLock.refresh(C3D_FrameCounter(0),gspIsPresentPending(GFX_TOP))){
        submitLcdSwap(GFX_TOP,topLock.stereo());topLock.submitted();
    }
    LightLock_Unlock(&lifecycleGate);
}
extern "C" void __wrap_gspSetEventCallback(GSPGPU_Event id,ThreadFunc callback,void* data,bool oneShot){
    if(id==GSPGPU_EVENT_VBlank0){
        const bool counts=callback&&!oneShot;
        if(counts){topRefreshNext=callback;topRefreshNextData=data;callback=onTopRefresh;data=nullptr;}
        topLock.running.store(counts,std::memory_order_relaxed);
    }
    __real_gspSetEventCallback(id,callback,data,oneShot);
}
extern "C" void __wrap_GX_BindQueue(gxCmdQueue_s* input) {
    if(input)queueFailure.store(false,std::memory_order_release);
    if(input){
        static bool made;
        if(!made){LightEvent_Init(&queueIdleEvent,RESET_ONESHOT);made=true;}
    }
    if(input&&!probeList){
        // Made now: at a hang the linear heap may have no 16 bytes left.
        if((probeList=static_cast<u32*>(linearAlloc(16)))){
            for(unsigned n=0;n<4;n+=2){probeList[n]=0x12345678;probeList[n+1]=0x000F0010;} // GPUREG_FINALIZE, as GPUCMD_Split ends a list
            GSPGPU_FlushDataCache(probeList,16);
        }
        if(auto* file=std::fopen("sdmc:/3ds/zeldatp/gpu-present-flush-off.txt","rb")){
            flushRawPresent=false;std::fclose(file);
        }
        if(auto* file=std::fopen("sdmc:/3ds/zeldatp/gpu-probe-on.txt","rb")){
            probeAllowed=true;std::fclose(file);
            OSReport("Native GPU guard: gpu-probe-on.txt, a silent job is probed through GSP before its evidence\n");
        }
        if(auto* file=std::fopen("sdmc:/3ds/zeldatp/gpu-lost-list-test.txt","rb")){
            char text[64]{};std::fread(text,1,sizeof(text)-1,file);std::fclose(file);
            if(const char* at=std::strstr(text,"frame="))lostListTestFrame=std::strtoull(at+6,nullptr,10);
            if(lostListTestFrame)OSReport("Native GPU guard: lost-list test armed at GPU frame %llu\n",lostListTestFrame);
        }
    }
    renderOwner.store(input ? OSGetCurrentThread() : nullptr, std::memory_order_release);
    queue.store(input, std::memory_order_release);
    __real_GX_BindQueue(input);
}
// Every PICA command list must be in RAM before the GPU reads it. Citro3D's
// in-frame C3D_SyncTextureCopy/DisplayTransfer/MemoryFill split the frame with
// no flush flag: upstream relies on C3D_FrameEnd(0) flushing the whole linear
// heap before the queue runs. Here the queue runs mid-frame, so on a New 3DS the
// first capture of the title scene sent a stale list (no FINALIZE, no P3D IRQ):
// every later completion timed out. Azahar has no cache and never showed it.
// The draws in such a list read the geometry arena, so publish it first too.
namespace {
std::atomic<unsigned> gpuAblation{0};
std::atomic<unsigned> gpuAblationSent{0};
#if defined(DUSK_GAME_DIAGNOSTICS)
std::atomic<unsigned> ablationChanges{};
#endif
// Index blocks of the probes, as offsets from the buffer base (each set once,
// before its mode). A ring: the indices count up and start again after
// `period`. A pair (`far` set): vertex 0 and vertex `far` in turn, two
// vertices that a store addressed by the low bits of the index (16, 32 or 64
// places) would keep in the same place; `period` is then the vertices the
// draw must have.
struct GpuAblationBlock { unsigned bit,period,far; };
constexpr GpuAblationBlock gpuAblationPatterns[]{{4u,1u,0u},{32u,3u,0u},{256u,16u,0u},{512u,64u,0u},{1024u,256u,0u},
                                                 {2048u,24u,0u},{4096u,32u,0u},{8192u,48u,0u},{16384u,65u,64u}};
u32 gpuAblationBlocks[std::size(gpuAblationPatterns)]{};
// Indices of the draws a ring probe met: given the ring, given one triangle
// instead (too few indices to be sure the mesh has the ring's vertices), and
// left alone (a draw that did not name its index buffer in the same list).
std::atomic<u32> gpuAblationRinged{0},gpuAblationSmall{0},gpuAblationAlone{0};
// platformSetGpuAblation: rewrite the values of one finished command list.
// Words come in pairs (value, header); a header names the register, how many
// more values follow and whether they go to consecutive registers.
void ablateGpuList(u32* list,u32 bytes,unsigned mode){
    u32 indexBlock=0;unsigned period=0;
#if defined(DUSK_GAME_DIAGNOSTICS)
    unsigned changes=0;
#endif
    for(unsigned i=0;i<std::size(gpuAblationPatterns);++i)if(mode&gpuAblationPatterns[i].bit){indexBlock=gpuAblationBlocks[i];period=gpuAblationPatterns[i].period;}
    // A ring reads the draw's first `period` vertices. Only a draw with at
    // least six indices a ring vertex gets it (a mesh has about one vertex for
    // every three to six indices), so that no index reads past the mesh; the
    // others repeat their first triangle (the period 3 block).
    const u32 smallBlock=gpuAblationBlocks[1];
    u32* indexValue=nullptr;u32 indexCount=0,ringed=0,small=0,alone=0;
    u32* p=list;u32* const end=list+bytes/4;
    while(p+1<end){
        const u32 header=p[1];
        const unsigned reg=header&0xffffu,extra=(header>>20)&0xffu;const bool consecutive=(header>>31)!=0;
        u32* const next=p+2+extra+(extra&1u);
        if(next>end)break;
        for(unsigned k=0;k<=extra;++k){
            const unsigned target=consecutive?reg+k:reg;u32& value=k?p[1+k]:p[0];
#if defined(DUSK_GAME_DIAGNOSTICS)
            changes+=((mode&1u)&&target==GPUREG_SCISSORTEST_DIM&&value!=0)||
                     ((mode&2u)&&target==GPUREG_NUMVERTICES&&value>3);
#endif
            if(mode&1u){
                if(target==GPUREG_SCISSORTEST_MODE)value=3;
                else if(target==GPUREG_SCISSORTEST_POS||target==GPUREG_SCISSORTEST_DIM)value=0;
            }
            if((mode&2u)&&target==GPUREG_NUMVERTICES&&value>3)value=3;
            // The indices of a block instead of the draw's own: with period 1
            // every index reads vertex 0 (the vertex program still runs once an
            // index, and no triangle has an area), with period 3 the draw's
            // first triangle is repeated, and so on.
            if(indexBlock){
                if(target==GPUREG_INDEXBUFFER_CONFIG)indexValue=&value;
                else if(target==GPUREG_NUMVERTICES)indexCount=value;
                else if(target==GPUREG_DRAWELEMENTS){
                    if(indexValue){
                        const bool whole=indexCount>=6u*period||!smallBlock;
                        *indexValue=(*indexValue&0x80000000u)|(whole?indexBlock:smallBlock);
                        (whole?ringed:small)+=indexCount;
                    }else alone+=indexCount;
                    indexValue=nullptr;
                }
            }
            // A viewport without size: every vertex is fetched, computed and
            // clipped as usual, and every triangle lands on one point.
            if((mode&8u)&&(target==GPUREG_VIEWPORT_WIDTH||target==GPUREG_VIEWPORT_HEIGHT))value=0;
            // A viewport of one pixel: the triangles keep an area, none covers more than that pixel.
            if(mode&16u){
                if(target==GPUREG_VIEWPORT_WIDTH||target==GPUREG_VIEWPORT_HEIGHT)value=f32tof24(0.5f);
                else if(target==GPUREG_VIEWPORT_INVW||target==GPUREG_VIEWPORT_INVH)value=f32tof31(2.0f)<<1;
            }
            // Every pixel fails its depth test: what drawing front to back could save at most.
            if((mode&32768u)&&target==GPUREG_DEPTH_COLOR_MASK)value=(value&~0x71u)|1u;
            // No texture unit is read.
            if((mode&64u)&&target==GPUREG_TEXUNIT_CONFIG)value&=~7u;
            // No probe changes the vertex layout (3dbrew: a vertex's byte count
            // must equal the sum of its attributes).
        }
        p=next;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(changes)ablationChanges.fetch_add(changes,std::memory_order_relaxed);
#endif
    if(ringed)gpuAblationRinged.fetch_add(ringed,std::memory_order_relaxed);
    if(small)gpuAblationSmall.fetch_add(small,std::memory_order_relaxed);
    if(alone)gpuAblationAlone.fetch_add(alone,std::memory_order_relaxed);
}
}
namespace dusk::native {
void platformSetGpuAblation(unsigned mask){
    // What the mode that ends here did to the draws' indices.
    if(const unsigned before=gpuAblation.load(std::memory_order_relaxed);before!=mask){
#if defined(DUSK_GAME_DIAGNOSTICS)
        if(before==1||before==2)OSReport("GPU diagnostic mode=%u modified=%u\n",before,ablationChanges.exchange(0));
#endif
        const u32 ringed=gpuAblationRinged.exchange(0,std::memory_order_relaxed),small=gpuAblationSmall.exchange(0,std::memory_order_relaxed),
            alone=gpuAblationAlone.exchange(0,std::memory_order_relaxed);
        if(ringed||small||alone)OSReport("Native GPU probe %u: indices given the block %lu, one triangle instead %lu, left alone %lu\n",before,
            static_cast<unsigned long>(ringed),static_cast<unsigned long>(small),static_cast<unsigned long>(alone));
    }
    bool anyBlock=false;
    for(const auto& pattern:gpuAblationPatterns)anyBlock|=(mask&pattern.bit)!=0;
    for(unsigned i=0;i<std::size(gpuAblationPatterns);++i){
        const auto& pattern=gpuAblationPatterns[i];
        // The period 3 block also stands in for a ring on small draws.
        if(!((mask&pattern.bit)||(anyBlock&&i==1))||gpuAblationBlocks[i])continue;
        // 65,536 16-bit indices cover any draw; published once.
        if(auto* block=static_cast<u16*>(linearAlloc(131072))){
            for(unsigned k=0;k<65536;++k)block[k]=u16(pattern.far?(k&1u?pattern.far:0u):k%pattern.period);
            GSPGPU_FlushDataCache(block,131072);
            gpuAblationBlocks[i]=osConvertVirtToPhys(block)-0x18000000u;
        }
        else mask&=~pattern.bit;
    }
    gpuAblation.store(mask,std::memory_order_relaxed);
}
}
namespace {
std::atomic<dusk::native::GpuListPublish> gpuListPublish{};
}
void dusk::native::setGpuListPublish(GpuListPublish hook){gpuListPublish.store(hook,std::memory_order_release);}
extern "C" Result __real_GX_ProcessCommandList(u32*,u32,u8);
extern "C" Result __wrap_GX_ProcessCommandList(u32* list,u32 bytes,u8 flags) {
    // The transient bytes of the draws in this list reach memory before the
    // list can reach the PICA (one cache flush per list).
    if(const auto publish=gpuListPublish.load(std::memory_order_acquire))publish();
#if !defined(DUSK_PICA_GAME_DRAW)
    if(renderOwner.load(std::memory_order_acquire)==OSGetCurrentThread()&&!dusk::native::flushGxGeometryForList()){
        const unsigned n=dusk::native::unflushedGxLists();
        if(n<=8||n%1000==0)OSReport("Native GPU: list %u sent with geometry the cache flush refused (K-CACHE-1)\n",n);
    }
#endif
    if(const unsigned mode=gpuAblation.load(std::memory_order_relaxed),sent=gpuAblationSent.load(std::memory_order_relaxed);mode||sent)[[unlikely]]{
        // A change of mode: Citro3D sends its viewport, its scissor rectangle
        // and its texture units again (C3DiF_Viewport, C3DiF_Scissor,
        // C3DiF_TexStatus), and its fragment state (C3DiF_Effect). NEVER its vertex buffers (C3DiF_BufInfo, BIT(3)):
        // the native paths write those registers themselves, Citro3D's copy is
        // stale, and sending it stopped the New 3DS's PICA at the first change
        // of mode in two runs (83e8e9f4 and a2d06d54).
        if(mode!=sent&&renderOwner.load(std::memory_order_acquire)==OSGetCurrentThread()){__C3D_Context.flags|=BIT(4)|BIT(6)|BIT(7)|BIT(14);gpuAblationSent.store(mode,std::memory_order_relaxed);}
        if(mode)ablateGpuList(list,bytes,mode);
    }
    dusk::native::gpuCanaryListSubmitted(list,bytes);
#if !defined(DUSK_PICA_GAME_DRAW)
    dusk::native::recordSubmittedGpuList(list,bytes);
#endif
    return __real_GX_ProcessCommandList(list,bytes,flags|GX_CMDLIST_FLUSH);
}
// Forward the actual public IRQ handler unchanged, including the originally
// registered C3D callback. The verbatim pinned queue TU has only this entry
// renamed at compilation; the strong public handler cannot be bypassed by the
// installed event TU's co-located weak default (GNU --wrap cannot intercept it).
extern "C" void duskOriginalGxCmdQueueInterrupt(GSPGPU_Event);
extern "C" void gxCmdQueueInterrupt(GSPGPU_Event irq) {
    if(irq==GSPGPU_EVENT_P3D&&dropNextList.exchange(false,std::memory_order_acq_rel)){droppedForTest.store(true);return;}
    LightLock_Lock(&lifecycleGate);
    queueInterrupt(irq);
    const auto* input=queue.load(std::memory_order_acquire);
    const bool over=idleWanted.load(std::memory_order_seq_cst)&&validQueue(input)&&input->lastEntry==input->numEntries;
    LightLock_Unlock(&lifecycleGate);
    if(over)LightEvent_Signal(&queueIdleEvent);
}
namespace dusk::native {
namespace {bool submitGpu(bool force);}
[[noreturn]] void transferTestStop(const std::uint32_t words[8]){
    const auto type=words[0]&0xff;
    OSReport("Native GPU transfer test: job type %u reported as stopped\n",type);
    gpuCanaryHangPicture(frameOneDraw,previousFrameOneDraw);
    gpuHang(words,0,1,6000);
}
std::uint64_t gxProfileTick(){return svcGetSystemTick();}
bool platformGpuFailurePending(){return queueFailure.load(std::memory_order_acquire);}
namespace {
std::atomic<OSThread*> lentGame{};
std::atomic<void(*)(void*)> lentWanted{};
std::atomic<bool> lent{};
}
void platformLendGpu(OSThread* game,OSThread* worker,bool toQueue,void (*wanted)(void* site)){
    lentGame.store(game,std::memory_order_release);lentWanted.store(wanted,std::memory_order_release);
    renderOwner.store(toQueue&&worker?worker:game,std::memory_order_release);
    lent.store(toQueue,std::memory_order_release);
}
OSThread* platformGpuOwner() {
    // An open run of the second painter (gx_front.hpp) ends first: its front
    // thread is the GPU's game side until then.
#if !defined(DUSK_PICA_GAME_DRAW)
    front::claimFrontEnd(front::EndCause::gpu);
#endif
    // Lent to the shape queue and the game thread asks: it is about to use
    // the GPU. `wanted` returns at once on the thread that is drawing the
    // queued shapes (the game thread does at a sync).
    if(lent.load(std::memory_order_relaxed))[[unlikely]]{
        if(OSGetCurrentThread()==lentGame.load(std::memory_order_relaxed))if(const auto wanted=lentWanted.load(std::memory_order_relaxed))wanted(__builtin_return_address(0));
    }
    return renderOwner.load(std::memory_order_acquire);
}
bool platformBeginGpuCommands(){
    if(!queue.load(std::memory_order_acquire)||platformGpuOwner()!=OSGetCurrentThread())return false;
    u32 offset{};GPUCMD_GetBuffer(&frameCommands,&frameCommandWords,&offset);
    // The arena a frame really gets (Alpha 6 asked for 512 KiB and logged
    // 65536 words); a larger value only, so a split before this never repeats it.
    if(frameCommandWords>loggedCommandWords){
        loggedCommandWords=frameCommandWords;
        OSReport("Native GPU command arena in frame: %lu words (%lu KiB)\n",static_cast<unsigned long>(frameCommandWords),static_cast<unsigned long>(frameCommandWords/256));
    }
#if defined(DUSK_PICA_GAME_DRAW)
    presentation::startReplay(frameCommands,frameCommandWords);
#endif
    return frameCommands&&frameCommandWords>=8192&&offset==0;
}
bool platformPrepareGpuDraw(){
    if(!frameCommands||platformGpuOwner()!=OSGetCurrentThread())return false;
    if(firstDrawDue){firstDrawDue=false;telemetry.firstDrawTicks=std::uint64_t(svcGetSystemTick())-pictureBegan;startTicks[0]+=telemetry.firstDrawTicks;}
    u32* buffer{};u32 size{},offset{};GPUCMD_GetBuffer(&buffer,&size,&offset);
    const auto begin=reinterpret_cast<std::uintptr_t>(frameCommands),at=reinterpret_cast<std::uintptr_t>(buffer);
    if(at<begin||(at-begin)%4||(at-begin)/4>frameCommandWords||size>frameCommandWords-(at-begin)/4||offset>size)return false;
    // Incremental submission: let the PICA start on the draws assembled so far
    // while the CPU keeps translating the rest of the frame. The first part
    // of a picture may be shorter (platformSetGpuFirstPart); with drawTimes
    // every draw closes the list before it.
    // A stereo draw can produce very different amounts of command data.
    // Split only at a complete draw boundary, outside retained captures.
    const unsigned part=drawTimes?1u:partDraws?partDraws:pictureLimit;
    if(part&&!chunkHold)++drawsSinceSubmit;
    const bool wordLimit=wordThreshold && offset>=wordThreshold && drawsSinceSubmit>=8;
    if(part&&!chunkHold&&(drawsSinceSubmit>=part||wordLimit)&&offset){
        if(!platformSubmitGpu())return false;
        if(partDraws&&partDraws<pictureLimit)partDraws=std::min(pictureLimit,2*partDraws);
        GPUCMD_GetBuffer(&buffer,&size,&offset);
    }
    // The list this draw goes into is tagged with its owner (the list before
    // it, closed just above with one draw per list, kept the previous one).
#if !defined(DUSK_PICA_GAME_DRAW)
    duskGxQueueOwner=dusk::native::gxDrawOwnerNow();
#endif
    if(platformReserveGpuEntries(1,500000000)!=GpuCompletion::complete)return false;
    // A full program/state/uniform update is smaller than this32 KiB reserve.
    // Leave room for C3D's flush/invalidate/end commands before recycling.
    // GPUCMD_Split normally advances through the frame's fixed command arena.
    // With every queued read complete, reusing its initial public span is safe;
    // Citro3D's render targets and hardware state remain part of the same frame.
    // The rule: runtime/gpu_command_arena.hpp (offset<=size holds here).
    return command_arena::ensureRoom(size,offset,8192,[]{
        ++telemetry.reclaims;++spanSerial;
        return platformCompleteGpuFor(GpuCompleteReason::reclaim,500000000)==GpuCompletion::complete;
    },[]{
#if defined(DUSK_PICA_GAME_DRAW)
        presentation::cancelReplay();
#endif
        GPUCMD_SetBuffer(frameCommands,frameCommandWords,0);gpuCanaryArenaStarts(false);
        if(commandReclaims++<4)OSReport("Native GPU completed command block reclaimed (%lu words)\n",static_cast<unsigned long>(frameCommandWords));
    });
}
// The next draw needs no new list, no room and no GPU queue entry beyond the
// one the last platformPrepareGpuDraw left free: counted, and nothing else
// done. False, with nothing counted: platformPrepareGpuDraw has work to do.
// The caller holds the renderer, so it is the thread that draws.
bool platformCountGpuDraw(){
    if(!frameCommands||firstDrawDue)return false;
    u32* buffer{};u32 size{},offset{};GPUCMD_GetBuffer(&buffer,&size,&offset);
    if(offset>size||size-offset<8192+1024)return false;
    const unsigned part=drawTimes?1u:partDraws?partDraws:pictureLimit;
    if(!part||chunkHold)return true;
    const unsigned next=drawsSinceSubmit+1;
    if(offset&&(next>=part||(wordThreshold&&offset>=wordThreshold&&next>=8)))return false;
    drawsSinceSubmit=next;return true;
}
// Room for a raw replay (hud_tape_ctru.cpp runTape, a queued replay the
// game thread skipped the pass for). The same reclaim as above when the rest
// of the arena is shorter; nothing when it is long enough (the usual case).
bool platformEnsureGpuWords(std::uint32_t words){
    if(!frameCommands||platformGpuOwner()!=OSGetCurrentThread())return false;
    u32* buffer{};u32 size{},offset{};GPUCMD_GetBuffer(&buffer,&size,&offset);
    if(offset<=size&&size-offset>=words)return true;
    if(words>frameCommandWords)return false;
    return command_arena::ensureRoom(size,offset,words,[]{
        ++telemetry.reclaims;++spanSerial;
        return platformCompleteGpuFor(GpuCompleteReason::reclaim,500000000)==GpuCompletion::complete;
    },[]{
#if defined(DUSK_PICA_GAME_DRAW)
        presentation::cancelReplay();
#endif
        GPUCMD_SetBuffer(frameCommands,frameCommandWords,0);gpuCanaryArenaStarts(false);
        if(commandReclaims++<4)OSReport("Native GPU completed command block reclaimed for a replay (%lu words)\n",static_cast<unsigned long>(frameCommandWords));
    });
}

void platformSetGpuChunkDraws(unsigned draws){chunkDraws=pictureLimit=draws;drawsSinceSubmit=0;partDraws=firstPart&&firstPart<chunkDraws?firstPart:0;}
void platformSetGpuFirstPart(unsigned draws){firstPart=draws;partDraws=firstPart&&firstPart<chunkDraws?firstPart:0;}
void platformSetGpuDiagnostics(bool phases,bool oneDrawPerList){
    gpuPhasesOn=phases||oneDrawPerList;
#if defined(DUSK_PICA_GAME_DRAW)
    if(oneDrawPerList&&!drawKinds)drawKinds.reset(new(std::nothrow) DrawKinds{});
    if(oneDrawPerList!=drawTimes)duskGxOwnerTiming=oneDrawPerList&&drawKinds;
#endif
    drawTimes=oneDrawPerList;
}
unsigned platformTakeGpuDrawTable(char* out,unsigned capacity,const char* prefix,unsigned pictures,unsigned lines){
    unsigned used=0;
    struct Times { u32 ticks[drawKindCapacity];u16 lists[drawKindCapacity];u32 phase[16];u16 phaseLists[16]; };
    const std::unique_ptr<Times> times(new(std::nothrow) Times);
    if(!drawKinds||!times||!pictures||!capacity)return 0;
    duskGxOwnerTimesTake(times->ticks,times->lists,times->phase,times->phaseLists);
    static const char* const parts[gpuPhaseCount]={"frame","sky","world","shadow","actor","xlu","particle","effect","2d"};
    while(lines--){
        const unsigned n=unsigned(std::max_element(times->ticks,times->ticks+drawKindCapacity)-times->ticks);
        if(!times->ticks[n])break;
        const auto& k=drawKinds->kind[n];
        // An image: width x height, format, address, its registers PARAM and LOD.
        char images[3][64]{};
        for(unsigned u=0;u<3;++u)if(const auto& i=k.image[u];n&&(k.config>>u&1))
            std::snprintf(images[u],sizeof(images[u]),"%lux%lu %lu %08lx %lx %lx",(unsigned long)(i.dim>>16&0x7FF),(unsigned long)(i.dim&0x7FF),
                (unsigned long)(i.type&15),(unsigned long)i.address,(unsigned long)i.param,(unsigned long)i.lod);
        const int size=std::snprintf(out+used,capacity-used,"%s,%s,%lu,%08lx,%s,%s,%s,%08lx,%08lx,%.2f,%.4f\n",prefix,
            !n?"other":k.phase<gpuPhaseCount?parts[k.phase]:"?",(unsigned long)k.count,(unsigned long)k.indices,images[0],images[1],images[2],
            (unsigned long)k.blend,(unsigned long)k.depth,double(times->lists[n])/pictures,times->ticks[n]*1000.0/nativeTickFrequency/pictures);
        if(size<0||used+unsigned(size)>=capacity){out[used]=0;break;}
        used+=unsigned(size);times->ticks[n]=0;
    }
    drawKinds->used=1;
    return used;
}
// Holds nest: a retained screen is recorded inside a HUD tape recording.
void platformHoldGpuChunks(bool hold){
    static unsigned holds;
    if(hold)++holds;else if(holds)--holds;
    chunkHold=holds!=0;
}
std::uint32_t platformGpuSpanSerial(){return spanSerial;}
void platformSetGpuStoppedStart(bool start){startStopped=start;}
void platformGpuStoppedStarts(bool& mode,std::uint32_t& held,std::uint32_t& started){mode=startStopped;held=stoppedHeld;started=stoppedStarted;}
namespace {
void reportCompletes(){
    const auto ms=[](std::uint64_t ticks){return ticks*1000.0/nativeTickFrequency;};
    const auto& reclaim=completeByReason[unsigned(GpuCompleteReason::reclaim)];
    const auto& canary=completeByReason[unsigned(GpuCompleteReason::canary)];
    const auto& other=completeByReason[unsigned(GpuCompleteReason::other)];
    OSReport("Native GPU completes, last %u pictures: reclaim %lu (%.1f ms) canary %lu (%.1f ms) other %lu (%.1f ms); wait polls 100us %lu 1ms %lu\n",
        framesSinceReport,static_cast<unsigned long>(reclaim.count),ms(reclaim.ticks),static_cast<unsigned long>(canary.count),ms(canary.ticks),
        static_cast<unsigned long>(other.count),ms(other.ticks),static_cast<unsigned long>(finePolls),static_cast<unsigned long>(coarsePolls));
#if defined(__3DS__)
    reportDiscReads(framesSinceReport);
#endif
    // The `other` ones by caller, most expensive first; resolve with addr2line
    // on the ELF. Lines stay under OSReport's 255 characters (bootstrap.cpp).
    std::array<CompleteSite,callSites> sites=completeSites;
    std::sort(sites.begin(),sites.end(),[](const CompleteSite& a,const CompleteSite& b){return a.total.ticks>b.total.ticks;});
    constexpr char prefix[]="Native GPU complete callers:";
    char text[240];std::size_t used=0;
    auto add=[&](const char* format,auto... values){
        char item[48];const int n=std::snprintf(item,sizeof(item),format,values...);
        if(n<=0)return;
        if(used&&used+std::size_t(n)>=sizeof(text)){OSReport("%s\n",text);used=0;}
        if(!used)used=std::size_t(std::snprintf(text,sizeof(text),"%s",prefix));
        used+=std::size_t(std::snprintf(text+used,sizeof(text)-used,"%s",item));
    };
    for(const auto& site:sites)if(site.caller)
        add(" %08lx x%lu %.1f ms",static_cast<unsigned long>(reinterpret_cast<std::uintptr_t>(site.caller)),static_cast<unsigned long>(site.total.count),ms(site.total.ticks));
    if(completeSiteOverflow.count)add(" more x%lu %.1f ms",static_cast<unsigned long>(completeSiteOverflow.count),ms(completeSiteOverflow.ticks));
    if(used)OSReport("%s\n",text);
    completeByReason={};completeSites={};completeSiteOverflow={};framesSinceReport=0;finePolls=coarsePolls=0;
}
}
namespace {
// GPU time of the last reportFrames pictures, per picture (ms): the PICA's
// command lists, transfers and copies, fills; idle and turnaround gaps.
// With phases on, the command-list time of each painter phase.
void reportGpuTimes(){
    auto& r=gpuTimes;
    if(!r.jobs){r={};return;} // no GPU job in the window: no line
    const double scale=1000.0/nativeTickFrequency/r.pictures;
    OSReport("Native GPU time, last %lu pictures, per picture: busy %.1f ms (lists %.1f, copies %.2f, fills %.2f), idle %.1f, turnaround %.2f; "
        "jobs %.1f, lists %.1f, longest list %.1f ms (max %.1f)\n",static_cast<unsigned long>(r.pictures),(r.lists+r.copies+r.fills)*scale,r.lists*scale,
        r.copies*scale,r.fills*scale,r.idle*scale,r.turnaround*scale,double(r.jobs)/r.pictures,double(r.listCount)/r.pictures,
        r.longest*scale,double(r.longestMs));
    OSReport("Native GPU idle, per picture: %.2f ms before its first job, %.2f ms before its last ones; last part sent behind others %lu times; %.2f ms to its first draw, %.2f to its first list\n",
        r.idleFirst*scale,r.idleLast*scale,static_cast<unsigned long>(platformTakeGpuLastParts()),startTicks[0]*scale,startTicks[1]*scale); startTicks[0]=startTicks[1]=0;
    if(gpuPhasesOn){
        static const char* const names[gpuPhaseCount]={"frame","sky","world","shadow","actor","xlu","particle","effect","2d"};
        char text[240];int used=std::snprintf(text,sizeof(text),"Native GPU time per phase, ms/lists per picture:");
        for(unsigned phase=0;phase<gpuPhaseCount&&used>0&&used<int(sizeof(text));++phase)
            used+=std::snprintf(text+used,sizeof(text)-used," %s %.2f/%.1f",names[phase],r.phase[phase]*scale,double(r.phaseLists[phase])/r.pictures);
        OSReport("%s\n",text);
        OSReport("Native GPU phase splits: %lu made, %lu inside a held pass (list shared by two phases)%s\n",
            static_cast<unsigned long>(phaseSplits),static_cast<unsigned long>(phaseSplitsHeld),drawTimes?"; one draw per list":"");
        phaseSplits=phaseSplitsHeld=0;
    }
    if(gpuShadowProfileMode!=GpuShadowProfileMode::off){
        constexpr const char* names[]={"link_pass","other_pass","mixed_clear","mixed_link","mixed_other","shared_caster","mixed_pass"};
        static_assert(std::size(names)==DUSK_SHADOW_GPU_TAG_END-DUSK_SHADOW_GPU_LINK_PASS);
        for(unsigned n=0;n<std::size(names);++n){
            const unsigned tag=DUSK_SHADOW_GPU_LINK_PASS+n;
            if(r.phaseLists[tag])
                OSReport("Native shadow GPU jobs: pictures=%lu group=%s lists=%lu ticks=%llu total_ms=%.3f\n",
                    static_cast<unsigned long>(r.pictures),names[n],static_cast<unsigned long>(r.phaseLists[tag]),
                    static_cast<unsigned long long>(r.phase[tag]),double(r.phase[tag])*1000.0/nativeTickFrequency);
        }
    }
    r={};
}
}
std::uint64_t phaseTicksSinceStart[16]{};
const std::uint64_t* platformGpuPhaseTicks(){return phaseTicksSinceStart;}
GpuFrameTelemetry platformTakeGpuTelemetry(){
    auto value=telemetry;telemetry={};
    GxJobTimes times{};duskGxJobTimesTake(&times,sizeof(times));
    value.gpuListTicks=times.busy[0];value.gpuCopyTicks=times.busy[1]+times.busy[3];value.gpuFillTicks=times.busy[2];
    value.gpuIdleTicks=times.idle;value.gpuTurnTicks=times.turnaround;value.gpuLongestListTicks=times.longestList;
    value.gpuIdleFirstTicks=times.idleFirst;value.gpuIdleLastTicks=times.idleLast;
    value.gpuJobs=times.jobs;value.gpuLists=times.lists;
    {auto& r=gpuTimes;
     r.lists+=value.gpuListTicks;r.copies+=value.gpuCopyTicks;r.fills+=value.gpuFillTicks;r.idle+=times.idle;r.turnaround+=times.turnaround;
     r.idleFirst+=times.idleFirst;r.idleLast+=times.idleLast;
     r.longest+=times.longestList;r.jobs+=times.jobs;r.listCount+=times.lists;++r.pictures;
     r.longestMs=std::max(r.longestMs,float(times.longestList*1000.0/nativeTickFrequency));
     for(unsigned phase=0;phase<16;++phase){phaseTicksSinceStart[phase]+=times.tagBusy[phase];r.phase[phase]+=times.tagBusy[phase];r.phaseLists[phase]+=times.tagJobs[phase];}}
    if(++framesSinceReport>=reportFrames){
        bool any=finePolls||coarsePolls;for(const auto& reason:completeByReason)any|=reason.count!=0;
        if(any)reportCompletes();else framesSinceReport=0;
        reportGpuTimes();
    }
    return value;
}
// A painter phase begins: the lists assembled so far belong to the previous
// one. Game thread only (the painter); the owner check syncs the worker, so
// everything issued before the mark is in the command buffer now.
void markGpuPhaseSlow(unsigned phase){
    if(phase>=gpuPhaseCount||!queue.load(std::memory_order_acquire)||platformGpuOwner()!=OSGetCurrentThread())return;
    if(phase==currentPhase||!frameCommands)return;
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    if(offset){
        if(chunkHold)++phaseSplitsHeld;
        else{
            if(!submitGpu(true))return;
            ++phaseSplits;
        }
    }
    currentPhase=phase;duskGxQueueTag=phase;
}
bool platformSubmitGpu(){return submitGpu(drawTimes);}
// The painter ended and every draw of the picture is assembled. Behind two
// lists the ordinary rule leaves this part open for a later draw to close,
// and none follows: it waited for the picture's close, after the whole logic
// tick, with the PICA idle in between when the tick was the longer side.
//
// Called by the thread that assembled the last draw: the worker once it has
// drained the picture, or the game thread after its sync. The owner check is
// the sync hook, so nothing of the open list is read before it.
bool platformSubmitGpuLastPart(){
    const auto* input=queue.load(std::memory_order_acquire);
    if(!input||platformGpuOwner()!=OSGetCurrentThread())return false;
    if(!lastPartAtOnce.load(std::memory_order_relaxed))return submitGpu(drawTimes);
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    if(offset&&validQueue(input)&&input->numEntries-input->lastEntry>=2)lastPartsSent.fetch_add(1,std::memory_order_relaxed);
    return submitGpu(true);
}
void platformSetGpuLastPart(bool atOnce){lastPartAtOnce.store(atOnce,std::memory_order_relaxed);}
std::uint32_t platformTakeGpuLastParts(){return lastPartsSent.exchange(0,std::memory_order_relaxed);}
void platformSetGpuWakeOnIdle(bool on){wakeOnIdle=on;}
bool platformSubmitGpuShadowBoundary(){return submitGpu(true);}
void platformSetGpuShadowTag(unsigned tag){duskGxQueueTag=tag?tag:currentPhase;}
namespace {
// `force`: split here even with two lists ahead of the PICA (the GPU time
// diagnostics, whose lists must end where asked).
bool submitGpu(bool force){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input||!frameCommands||platformGpuOwner()!=OSGetCurrentThread())return false;
    drawsSinceSubmit=0;
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    if(!offset)return true;
    // Keep at most two command lists ahead of the PICA: when it is the slower
    // side, let this part grow instead of filling the bounded GX queue.
    // Not when forced (a full queue then drains in platformReserveGpuEntries).
    if(!force&&validQueue(input)&&input->numEntries-input->lastEntry>=2){
        // Two jobs ahead are backpressure only while the queue executes.
        // C3D_FrameBegin and a full-queue drain leave it stopped, and a clear
        // or an image copy added then starts nothing. With two of them before
        // the first part, every later part ended here and the whole picture
        // ran on the PICA after FrameEnd (Lakebed Temple room 8: 61 % of its
        // pictures had no part and an end wait equal to the GPU's busy time).
        // Starting the queue is what the split below does on every other
        // picture; the open list stays open.
        if(!duskGxQueueRunning()){
            ++stoppedHeld;
            if(startStopped&&!LightLock_TryLock(&lifecycleGate)){
                if(validQueue(input)&&!duskGxQueueRunning()){gxCmdQueueRun(input);++stoppedStarted;}
                LightLock_Unlock(&lifecycleGate);
            }
        }
        return true;
    }
    if(platformReserveGpuEntries(1,500000000)!=GpuCompletion::complete)return false;
#if !defined(DUSK_PICA_GAME_DRAW)
    if(!flushGxGeometry()){noteFailure(GpuCompletion::exhausted);return false;}
#endif
    if(drawTimes)readOpenList();
    if(firstListDue){firstListDue=false;telemetry.firstListTicks=std::uint64_t(svcGetSystemTick())-pictureBegan;startTicks[1]+=telemetry.firstListTicks;}
    C3D_FrameSplit(GX_CMDLIST_FLUSH);++spanSerial;
    // C3D_FrameBegin leaves the queue stopped; start it without waiting. The
    // IRQ gate is held only for the SDK call; a busy gate means the event
    // thread is already advancing the queue.
    if(!LightLock_TryLock(&lifecycleGate)){
        if(validQueue(input))gxCmdQueueRun(input);
        LightLock_Unlock(&lifecycleGate);
    }
    ++telemetry.chunks;return true;
}
}
GpuCompletion platformQueryGpu(){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input)return GpuCompletion::notReady;
    if(platformGpuOwner()!=OSGetCurrentThread())return GpuCompletion::wrongThread;
    if(LightLock_TryLock(&lifecycleGate))return GpuCompletion::notReady;
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    const bool done=!offset&&validQueue(input)&&input->lastEntry==input->numEntries&&gxCmdQueueWait(input,0);
    LightLock_Unlock(&lifecycleGate);
    return done?GpuCompletion::complete:GpuCompletion::notReady;
}
bool platformAwaitGpu(bool (*wanted)()){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input||platformGpuOwner()!=OSGetCurrentThread())return false;
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    if(offset)return false; // the last part is not submitted
    const auto start=std::uint64_t(svcGetSystemTick());
    struct Wanted {
        Wanted(){idleWanted.store(true,std::memory_order_seq_cst);}
        ~Wanted(){idleWanted.store(false,std::memory_order_relaxed);}
    } idle;
    for(;;){
        if(!LightLock_TryLock(&lifecycleGate)){
            const bool valid=validQueue(input),done=valid&&gxCmdQueueWait(input,0)&&input->lastEntry==input->numEntries;
            if(valid&&!done)gxCmdQueueRun(input);
            LightLock_Unlock(&lifecycleGate);
            if(!valid)return false;
            // Asked for in the meantime: whoever asks finds the PICA idle.
            if(done)return !wanted();
        }
        // A job that never ends is the picture's close's to report.
        if(wanted()||elapsed(start,queueTicks(queueTimeout)))return false;
        (void)LightEvent_WaitTimeout(&queueIdleEvent,100000);
    }
}
bool platformBeginGpuFrame(std::uint8_t flags){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input||platformGpuOwner()!=OSGetCurrentThread()){queueFailure.store(true,std::memory_order_release);return false;}
    // VBlank delivery uses the same event thread: never hold its gate here.
    if(flags&C3D_FRAME_SYNCDRAW)C3D_FrameSync();
    const auto waitStart=std::uint64_t(svcGetSystemTick());
    const auto result=idleAndLock(input,waitStart,queueTicks(queueTimeout),!(flags&C3D_FRAME_NONBLOCK));
    telemetry.beginWaitTicks+=std::uint64_t(svcGetSystemTick())-waitStart;
    if(result!=GpuCompletion::complete){
        if(!(flags&C3D_FRAME_NONBLOCK))noteFailure(result);
        return false;
    }
    // The previous frame, its LCD transfer and its swap request are complete.
    idleRetrace=C3D_FrameCounter(0);idleRetraceValid=true;drawsSinceSubmit=0;
    if(lostListTestFrame&&++framesBegun>=lostListTestFrame){lostListTestFrame=0;dropNextList.store(true,std::memory_order_release);}
    // A lighter first group can start the GPU while core 2 prepares the room.
    const auto startPart=roompipe::enabled(roompipe::early)?2u:firstPart;
    pictureLimit=roompipe::enabled(roompipe::small)?std::min(chunkDraws,24u):chunkDraws;
    wordThreshold=roompipe::enabled(roompipe::words)?6144u:0u;
    partDraws=startPart&&startPart<pictureLimit?startPart:0;
    // The clear and anything before the painter's first mark.
    currentPhase=gpuPhaseFrame;duskGxQueueTag=gpuPhaseFrame;
    // Nonblocking SDK admission under the IRQ/callback gate closes the race
    // between the old callback and C3D's private inFrame transition.
    const bool begun=C3D_FrameBegin(C3D_FRAME_NONBLOCK);
    LightLock_Unlock(&lifecycleGate);
    if(begun){
        duskGxGapKind=1; // the gap that ends with this picture's first job
        pictureBegan=svcGetSystemTick();firstDrawDue=firstListDue=true;
    }
    if(begun){gpuCanaryArenaStarts(true);previousFrameOneDraw=frameOneDraw;frameOneDraw=drawTimes;stereo::beginFrame();}
    if(!begun&&!(flags&C3D_FRAME_NONBLOCK))noteFailure(GpuCompletion::exhausted);
    return begun;
}
void platformMarkGpuRawDraws(){
    // Tapes run only with the checked Citro3D context. Mark this list,
    // like C3D_DrawElements, so C3Di_SplitFrame flushes its framebuffer
    // before the next transfer. A split consumes this bit exactly once.
    if(flushRawPresent)__C3D_Context.flags|=tapeContextDrawUsed;
}
// Until the swap of the picture before has taken effect, the top screen's other
// buffer is the one on show, or holds that picture: wait, one refresh or two,
// usually none. False with the lock off, whose rule is in endGpuFrame.
static bool settleTopScreen(){
    if(!topLock.locking())return false;
    if(!topLock.open())return true;
    const auto start=std::uint64_t(svcGetSystemTick());
    for(unsigned tries=0;tries<RefreshLock::longest+2&&topLock.open();++tries)gspWaitForVBlank0();
    const auto waited=std::uint64_t(svcGetSystemTick())-start;
    telemetry.presentWaitTicks+=waited;++topWaits;topWaitTicks+=waited;
    if(!topLock.open())[[likely]]return true;
    // Refreshes pass and none takes the swap: no picture is kept from now on.
    topLockOn.store(false,std::memory_order_relaxed);topLock.interval.store(0,std::memory_order_relaxed);
    LightLock_Lock(&lifecycleGate);
    const bool held=topLock.holding();
    if(held){submitLcdSwap(GFX_TOP,topLock.stereo());topLock.submitted();}
    LightLock_Unlock(&lifecycleGate);
    OSReport("Native top screen: a swap has not taken effect after %u refreshes (%s); the refresh lock is off\n",
        RefreshLock::longest+2,held?"the picture was kept":"asked for");
    return false;
}
void platformSettleTopScreen(){(void)settleTopScreen();}
void platformHoldTopPictures(unsigned refreshes){
    topLock.interval.store(topLockOn.load(std::memory_order_relaxed)?refreshes:0,std::memory_order_relaxed);
}
// Off at once: the picture being drawn is shown as soon as it is finished. On
// from the next platformHoldTopPictures.
void platformSetRefreshLock(bool on){
    topLockOn.store(on,std::memory_order_relaxed);
    if(!on)topLock.interval.store(0,std::memory_order_relaxed);
}
bool platformTopPictureKept(){return topLock.holding();}
TopScreenCounts platformTopScreenCounts(){
    const auto c=topLock.counts();
    return {{c.shown[1],c.shown[2],c.shown[3],c.shown[4]},c.locked,c.kept,c.late,topWaits,
        std::uint32_t(topWaitTicks*1000000/nativeTickFrequency)};
}
static bool closeBehindLists(gxCmdQueue_s* input,std::uint8_t flags); static bool endGpuFrame(std::uint8_t flags,PicturePace* pace){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input||platformGpuOwner()!=OSGetCurrentThread()){queueFailure.store(true,std::memory_order_release);return false;}
    // Without a per-frame FrameSync, a very short frame after a late one could
    // queue its LCD transfer before the previous swap reached a retrace, i.e.
    // into the buffer still being scanned out. Require one retrace since the
    // previous frame was seen complete; ordinary paced frames never wait here.
    // The IRQ gate is not held: VBlank is delivered by the same event thread.
    // The refresh lock knows when that swap took effect.
    if(!settleTopScreen()&&idleRetraceValid&&C3D_FrameCounter(0)==idleRetrace){
        const auto presentStart=std::uint64_t(svcGetSystemTick());
        for(unsigned tries=0;tries<4&&C3D_FrameCounter(0)==idleRetrace;++tries)gspWaitForVBlank0();
        telemetry.presentWaitTicks+=std::uint64_t(svcGetSystemTick())-presentStart;
    }
    const auto waitStart=std::uint64_t(svcGetSystemTick()); if(!pace&&closeBehindLists(input,flags))return true;
    const auto result=idleAndLock(input,waitStart,queueTicks(queueTimeout));
    telemetry.endWaitTicks+=std::uint64_t(svcGetSystemTick())-waitStart;
    if(result!=GpuCompletion::complete){noteFailure(result);return false;}
    if(input->maxEntries<4){LightLock_Unlock(&lifecycleGate);noteFailure(GpuCompletion::exhausted);return false;}
    // The final list may already have been submitted. Let FrameEnd
    // process only pending words, never a separate flush-only list.
    // Keep space for the SDK's flush, invalidate, depth clear and finalize.
    u32 size{},offset{};GPUCMD_GetBuffer(nullptr,&size,&offset);
    if(offset>size||(offset&&size-offset<12)){
        LightLock_Unlock(&lifecycleGate);noteFailure(GpuCompletion::exhausted);return false;
    }
    gxCmdQueueStop(input);gxCmdQueueClear(input);
    // Queue all final work while stopped. C3D sets all LCD swap flags, then
    // runs the queue. No finish callback can observe partially assembled state.
    if(pace)deferLcdSwaps.store(true,std::memory_order_relaxed);
    duskGxGapKind=2; // the gap that ends with the picture's closing jobs
    if(drawTimes)readOpenList();
    stereo::endFrame();
    C3D_FrameEnd(flags);
    LightLock_Unlock(&lifecycleGate);
    if(!pace)return true;

    const auto began=std::uint64_t(svcGetSystemTick());
    const auto completed=idleAndLock(input,began,queueTicks(queueTimeout));
    deferLcdSwaps.store(false,std::memory_order_relaxed);
    const unsigned swaps=deferredLcdSwaps.exchange(0,std::memory_order_relaxed);
    const auto ready=std::uint64_t(svcGetSystemTick());
    telemetry.endWaitTicks+=ready-began;
    if(completed!=GpuCompletion::complete){noteFailure(completed);return false;}
    LightLock_Unlock(&lifecycleGate);
    auto retrace=C3D_FrameCounter(0);
    const auto target=pace->target(retrace);
    while(std::bit_cast<std::int32_t>(retrace-target)<0){
        gspWaitForVBlank0();
        retrace=C3D_FrameCounter(0);
    }
    if(swaps&swapTop){
        LightLock_Lock(&lifecycleGate);
        submitLcdSwap(GFX_TOP,(swaps&swapTopStereo)!=0);topLock.submitted();
        LightLock_Unlock(&lifecycleGate);
    }
    if(swaps&swapBottom)__real_gfxScreenSwapBuffers(GFX_BOTTOM,false);
    const auto displayed=std::uint64_t(svcGetSystemTick());
    telemetry.presentWaitTicks+=displayed-ready;
    pace->presented(retrace,displayed,ready,nativeTickFrequency*1000ull/59834ull);
    return true;
}
bool platformEndGpuFrame(std::uint8_t flags){return endGpuFrame(flags,nullptr);}
bool platformEndGpuFramePaced(std::uint8_t flags,PicturePace& pace){return endGpuFrame(flags,&pace);}
bool platformInvalidateGpuTextures() {
    if (!queue.load(std::memory_order_acquire) || platformGpuOwner() != OSGetCurrentThread())
        return false;
#if !defined(DUSK_PICA_GAME_DRAW)
    invalidateGxTextures();
#endif
    return true;
}
GpuCompletion platformReserveGpuEntries(unsigned count,std::uint64_t nanoseconds) {
    auto* input=queue.load(std::memory_order_acquire);
    if(!input)return noteFailure(GpuCompletion::notReady);
    if(platformGpuOwner()!=OSGetCurrentThread())return noteFailure(GpuCompletion::wrongThread);
    if(!nanoseconds||nanoseconds>500000000)return noteFailure(GpuCompletion::timedOut);
    // Every draw asks and the queue nearly always has room: the clock (a
    // supervisor call, 0.26 us on the console) and its 64-bit
    // division are for a wait only.
    if(entriesFree(input,count))return GpuCompletion::complete;
    const auto ticks=(nanoseconds*nativeTickFrequency+999999999)/1000000000;
    return noteFailure(reserveEntries(input,count,std::uint64_t(svcGetSystemTick()),ticks));
}
namespace {
GpuCompletion completeGpu(GpuCompleteReason reason,const void* caller,std::uint64_t nanoseconds) {
#if !defined(DUSK_PICA_GAME_DRAW)
    GxProfileScope profile(GxProfilePart::wait);
#endif
    auto* input = queue.load(std::memory_order_acquire);
    if (!input) return noteFailure(GpuCompletion::notReady);
    if (platformGpuOwner() != OSGetCurrentThread()) return noteFailure(GpuCompletion::wrongThread);
    if (!nanoseconds || nanoseconds > 500000000) return noteFailure(GpuCompletion::timedOut);
    const auto ticks = (nanoseconds * nativeTickFrequency + 999999999) / 1000000000;
    const auto start = std::uint64_t(svcGetSystemTick());
    const auto reserved=reserveEntries(input,1,start,ticks);
    if(reserved!=GpuCompletion::complete)return noteFailure(reserved);
#if !defined(DUSK_PICA_GAME_DRAW)
    if(!flushGxGeometry())return noteFailure(GpuCompletion::exhausted);
#endif
    if(drawTimes)readOpenList();
    C3D_FrameSplit(GX_CMDLIST_FLUSH);++spanSerial;
    const auto result=idleAndLock(input,start,ticks);
    if(result==GpuCompletion::complete)LightLock_Unlock(&lifecycleGate);
    const std::uint64_t waited=std::uint64_t(svcGetSystemTick())-start;
    telemetry.completeWaitTicks+=waited;++telemetry.completes;
    if(reason==GpuCompleteReason::reclaim)telemetry.reclaimWaitTicks+=waited;
    auto& total=completeByReason[unsigned(reason)];++total.count;total.ticks+=waited;
    if(reason==GpuCompleteReason::other){
        CompleteSite* site=nullptr;
        for(auto& candidate:completeSites)if(candidate.caller==caller||!candidate.caller){site=&candidate;break;}
        auto& counted=site?(site->caller=caller,site->total):completeSiteOverflow;
        ++counted.count;counted.ticks+=waited;
    }
    drawsSinceSubmit=0;
    return noteFailure(result);
}
}
// Not inlined: the return address names the caller in the per-site counts.
__attribute__((noinline)) GpuCompletion platformCompleteGpu(std::uint64_t nanoseconds){
    return completeGpu(GpuCompleteReason::other,__builtin_return_address(0),nanoseconds);
}
GpuCompletion platformCompleteGpuFor(GpuCompleteReason reason,std::uint64_t nanoseconds){
    return completeGpu(reason,__builtin_return_address(0),nanoseconds);
}
}

#if defined(DUSK_PICA_GAME_DRAW)
namespace dusk::native::presentation {
namespace {
struct Patch { u32 *start; const u32 *restore; unsigned length; };
struct Record {
    gxCmdEntry_s jobs[256];
    Patch patches[1536];
    unsigned count{}, changes{}, lists{};
    std::uintptr_t first{}, limit{};
    bool live{},lost{};
    bool inside(const void* ptr, unsigned bytes) const {
        const auto p=reinterpret_cast<std::uintptr_t>(ptr);
        return p>=first && p<limit && bytes<=limit-p;
    }
};
Record record;
}
void startReplay(u32* base,unsigned words){
    poses.begin();
    record.lost=false;
    record.live=paired && base && words && topLockOn.load(std::memory_order_relaxed);
    paired=record.live;
    if(!paired)return;
    record.count=record.changes=record.lists=0;
    record.first=reinterpret_cast<std::uintptr_t>(base);
    record.limit=record.first+4*words;
    // Make the first program binding self-contained. The renderer sets
    // every used input at its first draw after target() clears applied.
    auto& ctx=c3d::context();
    ctx.flags|=c3d::flagProgram|c3d::flagVshCode|c3d::flagFrameBuf|c3d::flagEffect|
               c3d::flagTexStatus|c3d::flagTexEnvAll|BIT(6)|BIT(7);
}
void cancelReplay(){record.lost|=record.live;record.live=false;}
bool replayLost(){return record.lost;}
extern "C" void duskNoteFrameJob(gxCmdQueue_s* input,const gxCmdEntry_s* job){
    if(!record.live || input!=queue.load(std::memory_order_relaxed))return;
    if(record.count==std::size(record.jobs)){cancelReplay();return;}
    // Only command lists from this open arena, clears and texture copies.
    // Never retain display transfers, CPU reads or arbitrary DMA jobs.
    if(job->type==1){
        if(!record.inside(reinterpret_cast<void*>(job->args[0]),job->args[1])){cancelReplay();return;}
        ++record.lists;
    }else if(job->type!=2 && job->type!=4){cancelReplay();return;}
    record.jobs[record.count++]=*job;
}
void rememberUniforms(u32* mid,const u32* restore,unsigned words){
    if(!record.live)return;
    if(record.changes==std::size(record.patches) || words>320 ||
       !record.inside(mid,words*4) || !record.inside(restore,words*4)){cancelReplay();return;}
    record.patches[record.changes++]={mid,restore,words};
}
bool sealReplay(){
    const bool complete=record.live && record.lists && record.changes;
    record.live=false;
    return complete;
}
bool renderCurrent(){
    auto* input=queue.load(std::memory_order_acquire);
    if(!input || platformGpuOwner()!=OSGetCurrentThread())return false;
    // The first transfer just completed. The arena cannot be reclaimed
    // until the second image finishes, and both uploads have identical
    // headers and lengths. Restore only the selected pose rows.
    for(unsigned n=0;n<record.changes;++n){
        const auto& p=record.patches[n];
        std::memcpy(p.start,p.restore,p.length*4);
    }
    // The queue is idle but still full of the first image's jobs: room for all
    // of the second one's now, or the PICA would run dry on the way.
    const unsigned room=std::min<unsigned>(record.count,input->maxEntries);
    if(room&&platformReserveGpuEntries(room,500000000)!=GpuCompletion::complete)return false;
    for(unsigned n=0;n<record.count;++n) {
        if(platformReserveGpuEntries(1,500000000)!=GpuCompletion::complete)return false;
        const auto& job=record.jobs[n];
        if(job.type==1){
            if(R_FAILED(__real_GX_ProcessCommandList(reinterpret_cast<u32*>(job.args[0]),job.args[1],GX_CMDLIST_FLUSH)))return false;
        }else gxCmdQueueAdd(input,&job);
    }
    // Submit before waiting for the LCD buffer. FrameEnd waits for these
    // jobs under the same lifecycle gate as the original command lists.
    LightLock_Lock(&lifecycleGate);
    if(validQueue(input))gxCmdQueueRun(input);
    LightLock_Unlock(&lifecycleGate);
    return true;
}
}
#endif
// The end of a picture queued behind its lists while the PICA still draws them
// (platformSetGpuCloseBehind). The transfers to the screens then start with the
// last list's end, and the loop goes on to the next picture, whose begin waits
// for all of it. The gate keeps the event thread out until Citro3D has set its
// swap flags, so the queue cannot be seen finished half way.
namespace dusk::native {
static bool closeBehind{};
void platformSetGpuCloseBehind(bool on){closeBehind=on;}
static bool closeBehindLists(gxCmdQueue_s* input,std::uint8_t flags){
    if(!closeBehind||drawTimes)return false;
    LightLock_Lock(&lifecycleGate);
    u32 size{},offset{};GPUCMD_GetBuffer(nullptr,&size,&offset);
    // One list, a clear and the SDK's three transfers at most.
    const bool room=validQueue(input)&&input->maxEntries-input->numEntries>=5&&offset<=size&&(!offset||size-offset>=12);
    if(room){
        duskGxGapKind=2;
        stereo::endFrame();
        C3D_FrameEnd(flags);
    }
    LightLock_Unlock(&lifecycleGate);
    return room;
}
bool platformPictureUntouched(){
    u32 offset{};GPUCMD_GetBuffer(nullptr,nullptr,&offset);
    return firstDrawDue&&firstListDue&&!offset;
}
void platformStartGpuQueue(){
    auto* input=queue.load(std::memory_order_acquire);
    if(LightLock_TryLock(&lifecycleGate))return; // The event thread has it: the first list starts the queue.
    if(validQueue(input)&&input->lastEntry<input->numEntries&&!duskGxQueueRunning())gxCmdQueueRun(input);
    LightLock_Unlock(&lifecycleGate);
}
}
