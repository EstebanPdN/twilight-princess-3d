#pragma once
#include <cstdint>
#include <string_view>
#include "shadow_gpu_tags.h"
struct OSThread;

namespace dusk::native {
enum class GpuCompletion { complete, notReady, wrongThread, timedOut, exhausted };
// Flush queued PICA commands and wait on the actual bound Citro3D GX queue.
// The render owner retains command, vertex and texture storage through this wait.
// Waits are counted per reason; `other` callers are also counted per call
// site (return address, for addr2line) in a periodic "Native GPU completes" line.
enum class GpuCompleteReason : unsigned { other, reclaim, canary, count };
GpuCompletion platformCompleteGpu(std::uint64_t timeoutNanoseconds);
GpuCompletion platformCompleteGpuFor(GpuCompleteReason reason,std::uint64_t timeoutNanoseconds);
// Native frame boundaries serialize against the original GSP queue callback.
// Queue waits are bounded; FrameSync retains the SDK's VBlank synchronization.
bool platformBeginGpuFrame(std::uint8_t flags);
bool platformEndGpuFrame(std::uint8_t flags);
struct PicturePace;
bool platformEndGpuFramePaced(std::uint8_t flags,PicturePace& pace);
// The refresh lock (refresh_lock.hpp), game thread only. Settle: the swap of
// the picture before has taken effect, so gfxGetFramebuffer(GFX_TOP) names the
// buffer the next one goes to (platformEndGpuFrame settles by itself; ask first
// where that address is used). Hold: from the next close on, a picture stays on
// show for at least this many refreshes; 0 shows each at once. Kept: the last
// picture is finished, still in that buffer and not asked for yet.
void platformSettleTopScreen();
void platformHoldTopPictures(unsigned refreshes);
bool platformTopPictureKept();
void platformSetRefreshLock(bool on); // A/B "refreshlock"
// Since the start: pictures by the refreshes they were on show (1, 2, 3, 4 or
// more), finished with the lock on, kept for their refresh, swaps that had not
// taken effect at the refresh after they were asked for; closes that waited, and
// for how long. Each reader keeps the totals it saw last and takes the
// difference, which holds past 32 bits.
struct TopScreenCounts {
    std::uint32_t shown[4]{},locked{},kept{},late{},waits{},waitMicros{};
    TopScreenCounts since(const TopScreenCounts& before) const {
        return {{shown[0]-before.shown[0],shown[1]-before.shown[1],shown[2]-before.shown[2],shown[3]-before.shown[3]},
            locked-before.locked,kept-before.kept,late-before.late,waits-before.waits,waitMicros-before.waitMicros};
    }
};
TopScreenCounts platformTopScreenCounts();
// Raw replay must mark the current list as drawn before a split. Render owner only.
void platformMarkGpuRawDraws();
// Capture the public GPU command span immediately after C3D_FrameBegin.
bool platformBeginGpuCommands();
// Keep a conservative complete-draw reserve. Reclaim only after real completion.
bool platformPrepareGpuDraw();
// The same for a draw that needs nothing of it (gpu_sync_ctru.cpp).
bool platformCountGpuDraw();
// At least `words` command words left in the frame's arena (a raw tape
// replay), after the same reclaim when needed. Render owner only.
bool platformEnsureGpuWords(std::uint32_t words);
// Reserve consecutive public GX entries before a compound SDK operation. This
// drains/reclaims completed queue entries only; CPU command/geometry storage is
// retained. Main render owner only; no submission may intervene before use.
GpuCompletion platformReserveGpuEntries(unsigned count,std::uint64_t timeoutNanoseconds);
// Hand the PICA commands assembled so far to the GPU without waiting, so it
// renders this part of the frame while the CPU builds the rest. Command order
// is unchanged (one queue). Geometry written so far is published first.
// Returns false only for a real queue/flush failure.
bool platformSubmitGpu();
// The same for the last part of a picture (the painter ended and its draws are
// all assembled): sent whatever the PICA still has queued. `false`: it waits
// for the picture's close behind two lists, as before (A/B "lastpart"). The
// count: last parts sent behind two lists or more since the previous call.
bool platformSubmitGpuLastPart();
void platformSetGpuLastPart(bool atOnce);
std::uint32_t platformTakeGpuLastParts();
// Waits for the queue end with its last job (true, every build) or at the next
// step of the wait's clock, 100 us and then 1 ms (A/B "lastpart").
void platformSetGpuWakeOnIdle(bool on);
// The picture's end goes behind lists the PICA still draws (true) instead of
// waiting for them. Not for the paced end nor with one draw a list.
void platformSetGpuCloseBehind(bool on);
// The picture's begin leaves the queue stopped: what is queued so far runs now.
void platformStartGpuQueue();
// Nothing has been drawn since the picture began.
bool platformPictureUntouched();
// Runs first whenever a command list goes to the GPU queue (the
// GX_ProcessCommandList wrapper), on the thread that hands it over: the
// native renderer publishes the transient bytes its deferred draws wrote
// (Renderer::publishPending). Set once at start-up.
using GpuListPublish=void(*)();
void setGpuListPublish(GpuListPublish hook);
// SD opt-in. On the render owner, delimit and tag atlas lists using the
// normal asynchronous GPU queue. A zero tag restores the painter phase.
enum class GpuShadowProfileMode : std::uint8_t { off, pass, runs };
inline GpuShadowProfileMode gpuShadowProfileMode{};
bool platformSubmitGpuShadowBoundary();
void platformSetGpuShadowTag(unsigned tag);
// Test harness only (ab=nofill, novert, bare): what the PICA is given less of
// from the next command list on. Bit 0: every scissor rectangle becomes the
// one pixel at the origin (no fill). Bit 1: every draw keeps three vertices
// (no vertex work). Bit 2: every index reads vertex 0 (the vertex program
// runs as often, no triangle is set up). The picture is lost while a bit is set; the CPU side and
// the state words of each draw are unchanged, so the GPU time that remains is
// what the commands themselves cost. Any thread.
void platformSetGpuAblation(unsigned mask);
// Submit automatically every N prepared draws (0 disables). Render owner only.
void platformSetGpuChunkDraws(unsigned draws);
// While held, prepared draws do not start an automatic submission, so the
// command words of a pass stay one unbroken run (the HUD tape and the
// retained screens record them). Holds nest: one release per hold.
void platformHoldGpuChunks(bool hold);
// Counts the times the frame's command span was split or started again
// (submission, completion, reclaim). Equal values around a pass, with the
// same span base, prove its words are contiguous.
std::uint32_t platformGpuSpanSerial();
// Per-frame accounting of the time the render owner spent blocked on the GPU
// queue or on presentation. Taking it clears the accumulators.
struct GpuFrameTelemetry {
    std::uint64_t beginWaitTicks{},endWaitTicks{},completeWaitTicks{},presentWaitTicks{};
    std::uint32_t completes{},chunks{},reclaims{};
    // Part of completeWaitTicks spent draining for a command-arena reclaim.
    std::uint64_t reclaimWaitTicks{};
    // The GPU's own time since the previous picture, from the GSP jobs'
    // submission and completion ticks (ctru_gxqueue.c, one job in flight):
    // command lists, transfers and copies, fills; idle while no job was
    // queued; turnaround while the next job waited for the event handler;
    // the longest single command list; jobs and command lists completed.
    std::uint64_t gpuListTicks{},gpuCopyTicks{},gpuFillTicks{},gpuIdleTicks{},gpuTurnTicks{},gpuLongestListTicks{};
    // Parts of gpuIdleTicks: before the picture's first job, and before its
    // closing jobs (what was left to draw and the display transfers).
    std::uint64_t gpuIdleFirstTicks{},gpuIdleLastTicks{};
    // From platformBeginGpuFrame to the picture's first prepared draw and to
    // its first list handed to the PICA (0: none).
    std::uint64_t firstDrawTicks{},firstListTicks{};
    std::uint32_t gpuJobs{},gpuLists{};
};
GpuFrameTelemetry platformTakeGpuTelemetry();
// The PICA's working time by tag (GpuPhase and the shadow passes), since the start.
const std::uint64_t* platformGpuPhaseTicks();
// The dearest draws while drawTimes was on, summed since the last call: draws
// alike in part of the picture, mesh, texture and blend are one line. `out` gets
// comma separated lines, each `prefix` first, then part, indices, index address,
// texture unit 0 (width, height, format, address), units on, blend word, depth
// and mask word, lists and milliseconds a picture, for `pictures` pictures.
unsigned platformTakeGpuDrawTable(char* out,unsigned capacity,const char* prefix,unsigned pictures,unsigned lines);
// GPU time per painter phase (sdmc:/3ds/zeldatp/gpu-phases.txt). The
// painter marks each pass (m_Do_graphic.cpp GX_DEBUG_GROUP); with phases on,
// a mark takes the GPU (the owner check syncs the second-core worker), splits
// the command list there whatever the PICA has queued, and tags the lists
// after it. The command-list time of each phase is reported every 300
// pictures ("Native GPU time per phase"). Off: a mark is one load and a test.
enum GpuPhase : unsigned {gpuPhaseFrame,gpuPhaseSky,gpuPhaseWorld,gpuPhaseShadows,gpuPhaseActors,gpuPhaseTranslucent,
                          gpuPhaseParticles,gpuPhaseEffects,gpuPhase2D,gpuPhaseCount,gpuPhaseNone=~0u};
inline bool gpuPhasesOn{};
// Classify literal painter names at compile time. Screen effects take
// precedence over the generic 2D and particle labels.
constexpr unsigned gpuPhaseForPainterCall(const char* name){
    if(!name)return gpuPhaseNone;
    const std::string_view call(name);
    const auto has=[call](const char* word){return call.find(word)!=std::string_view::npos;};
    for(const char* word:{"2DScreen","IndScreen","Zxlu","Filter","motionBlure","drawDepth2","Bloom","3Dlast","Invisible"})
        if(has(word))return gpuPhaseEffects;
    if(has("2D")||has("Item3D")||has("item3d")||has("Cursor"))return gpuPhase2D;
    if(has("particle"))return gpuPhaseParticles;
    if(has("Sky"))return gpuPhaseSky;
    if(has("Shadow"))return gpuPhaseShadows;
    if(has("Xlu"))return gpuPhaseTranslucent;
    if(has("OpaListBG")||has("DarkBG")||has("Middle"))return gpuPhaseWorld;
    if(has("OpaList"))return gpuPhaseActors;
    return gpuPhaseNone;
}
void markGpuPhaseSlow(unsigned phase);
inline void markGpuPhase(unsigned phase){if(gpuPhasesOn)[[unlikely]]markGpuPhaseSlow(phase);}
// Diagnostic and submission switches, set once at start (game_startup.cpp):
// phases (above); drawTimes: every prepared draw closes the list before it
// and no split waits for the PICA, so each draw is one GSP job whose time the
// job ring keeps (a dump holds the last 512: Tools/3ds/gpu_jobs_report.py);
// firstPart: the first automatic split of a picture comes after this many
// draws and each next one after twice as many, up to the chunk size (0: the
// chunk size from the start). The PICA starts on the clear and the
// sky while the CPU prepares the rest instead of waiting for a whole chunk.
void platformSetGpuDiagnostics(bool phases,bool drawTimes);
void platformSetGpuFirstPart(unsigned draws);
// An automatic part is held back while two jobs are ahead of the PICA. With
// `start`, a queue that holds them without executing (stopped since
// C3D_FrameBegin) is started there, so they are not left for FrameEnd.
// The counts are totals since boot: parts held behind a queue that was not
// executing, and the starts made (0 while `start` is off). Render owner only.
void platformSetGpuStoppedStart(bool start);
void platformGpuStoppedStarts(bool& mode,std::uint32_t& held,std::uint32_t& started);
// Nonblocking observation of the real queue and pending CPU command buffer.
GpuCompletion platformQueryGpu();
// The GPU's owner waits until every submitted job is done (true), or until
// `wanted` holds, a list is still open or half a second has passed (false).
// It submits and changes nothing.
bool platformAwaitGpu(bool (*wanted)());
// Sticky failure state: fatal containment must bypass APT/UI/GPU teardown.
// A deliberate nonblocking FrameBegin miss does not set it.
bool platformGpuFailurePending();
// Actual Dolphin TLS identity of the owner that bound the Citro3D queue.
// Null means no queue has been bound. The only transfer is the loan below.
OSThread* platformGpuOwner();
// Second-core worker (gx_worker_runtime.hpp): the game thread lends the GPU,
// Citro3D and the draw adapter's tables to the shape queue (toQueue) or
// takes them back. `worker` is the thread that owns them meanwhile, null
// when the game thread itself draws the queued shapes later (deferred mode).
// Only the game thread calls this, with the worker idle on both sides of the
// change. While they are lent, a platformGpuOwner() call made on the game
// thread first runs `wanted`, which returns with the loan ended
// (gxworker::sync): every function that checks the owner before it touches
// the GPU thereby draws what is queued first instead of failing. `site` is
// the code address that asked for the owner (for the worker's report of
// where the game thread had the queue drawn).
void platformLendGpu(OSThread* game,OSThread* worker,bool toQueue,void (*wanted)(void* site));
// Render-owner cache invalidation after a successful queue completion. Marks
// actual converted images for reconversion on their next validated binding.
bool platformInvalidateGpuTextures();
// True when the original GX syncs (DrawDone, PixModeSync, InvalidateTexAll,
// display copy) wait for the whole GPU (SD switch gx-sync-wait.txt).
bool nativeGxSyncWaits();
// Host tests: 1 waits, 0 never waits, -1 reads the SD switch (default).
void setGxSyncWaitsForTest(int value);
}
