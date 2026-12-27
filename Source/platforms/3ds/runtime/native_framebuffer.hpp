#pragma once
// The picture's render targets in the native build (DUSK_PICA_GAME_DRAW):
// the main framebuffer, the reduced stereo scene, the offscreen targets the
// game draws into (map, mirror), clears, depth peeks, read-backs, captures
// and the presentation. Carved from the translator's gx_framebuffer*.cpp
// with the same function names (game and platform callers do not change),
// without any GX state: no register bank, no translated target extent, no
// alpha-interval ledger and no second painter.
//
// Every function that changes or clears the target first draws what the
// native draw queue holds (syncDrawQueue): its records were issued for the
// target as it is.
#include <cstddef>
#include <cstdint>
#include <span>
namespace dusk::native {
// Logical pixels (what the game's viewport and scissor use) and the rotated
// PICA allocation. Defaults keep the 400x240 diagnostic coordinate system.
struct TargetExtent {
    unsigned logicalWidth=400,logicalHeight=240;
    unsigned pixelWidth=400,pixelHeight=240;
    bool valid()const{
        return logicalWidth&&logicalHeight&&logicalWidth<=1024&&logicalHeight<=1024&&
               pixelWidth&&pixelHeight&&pixelWidth<=1024&&pixelHeight<=1024;
    }
};
// The extent of the target bound on the calling thread (the drawing thread
// binds its own: the queue's records run on the target they were issued for).
TargetExtent currentTargetExtent();

using FramebufferHandle=void*;
// ---- platform (native_framebuffer_ctru.cpp) ----
FramebufferHandle platformCreateFramebuffer(unsigned pixelWidth,unsigned pixelHeight);
bool platformBindFramebuffer(FramebufferHandle);
bool platformClearFramebuffer(FramebufferHandle,std::uint32_t color,std::uint32_t depth);
void configureFramebufferReadbackFromSd();
bool platformReadFramebufferColor(FramebufferHandle,std::span<const std::byte>&);
// Completed tiled RGBA8 read directly from VRAM. The caller consumes it before
// another draw, clear or capture. Transfer and comparison modes use the copy.
bool platformReadFramebufferColorView(FramebufferHandle,std::span<const std::byte>&);
bool platformReadFramebufferDepth(FramebufferHandle,unsigned logicalX,unsigned logicalY,std::uint32_t&);
bool platformReadFramebufferDepthImage(FramebufferHandle,std::span<const std::byte>&);
// Depth words read in place (VRAM) for a few samples; no copy. Valid until the next draw.
bool platformReadFramebufferDepthView(FramebufferHandle,std::span<const std::byte>&);
// The farthest depth (1 near, 0 far) of the finished picture between two lines
// of the screen: two pixels of every 8 by 8 in the `first` eight columns and
// each `step`th after them. Only as a picture begins, with the GPU idle and the
// clear not sent yet. 0 when it cannot be read.
float platformFarthestDepth(FramebufferHandle,unsigned first,unsigned step,unsigned top,unsigned bottom);
// The third nearest depth (1 near, 0 far) of the finished picture: one pixel of
// every second 8 by 8, the others with the other `half`. At the same moment as
// the above. 0 when it cannot be read.
float platformNearestDepth(FramebufferHandle,unsigned half);
// Private opt-in diagnostic only (the retained depth probe of Alpha 3x).
inline constexpr std::size_t retainedDepthProbeBytes=400*240*4;
struct DepthProbeRange {std::uintptr_t address{},physical{};std::size_t bytes{},capacity{};};
struct DepthProbeState {
    std::uint64_t tick{};std::uintptr_t commands{},caller{},owner{};
    std::uint32_t commandWords{},commandOffset{};
};
struct RetainedDepthProbe {
    FramebufferHandle target{};
    std::uint64_t targetGeneration{}; // Always zero in the native build (no interval ledger).
    DepthProbeRange a{},b{},depth{},color{},bottom{};
    std::span<const std::byte> imageA{},imageB{};
};
struct DepthProbeCopy {
    DepthProbeState beforePrior{},beforeCopy{},afterCopy{},afterWait{};
    int priorCompletion{-1},copyCompletion{-1},invalidateResult{-1};
};
DepthProbeState platformDepthProbeState();
bool platformRetainDepthReadback(FramebufferHandle,std::span<const std::byte>,RetainedDepthProbe&);
bool platformCaptureRetainedDepthB(RetainedDepthProbe&,DepthProbeCopy&);
int platformInvalidateRetainedDepthA();
bool platformReleaseRetainedDepth();
// The main picture's colour (and a stereo picture's left eye) into
// sdmc:/3ds/zeldatp/captures/frame-NNNNNN[-left].rgba (capture-frames.txt).
bool captureMainFramebuffer(std::uint64_t frame);
// VI: the logical size JUTVideo commits at every draw phase's end, and black.
bool platformCommitVideoMode(unsigned logicalWidth,unsigned logicalHeight,bool black);
// At the picture's close: the top screen shows the main target (both eyes in
// a stereo picture) or black.
void updateVideoPresentation();

// ---- the picture's targets (native_framebuffer.cpp) ----
bool initializeFramebuffers(FramebufferHandle,unsigned pixelWidth,unsigned pixelHeight);
bool beginFramebufferFrame();
// Before it: the game reads the last picture before its first clear. If not,
// that clear may already be queued as the picture begins.
void keepLastPicture(bool wanted);
// The stereo reduced scene (stereo.hpp): the world drawn at 320x192 and
// composed onto the 400x240 main target before the HUD.
void requestReducedScene(bool enabled);
bool reducedSceneRequested();
bool selectFramebufferScene(bool eligible);
bool composeFramebufferScene();
void runFramebufferSceneComposite(); // the queued composite, on the drawing thread
bool lastSceneWasReduced();
unsigned sceneScaleQueuedPictures();
// Outer frame begin retains previous depth for the game's queued peeks. The
// renderer must cross this boundary before its first new draw, after peeks and
// after the previous C3D_FrameEnd presentation. A full explicit render clear
// supersedes the queued display-copy clear at the same boundary.
bool beginFramebufferRender();
bool clearFramebufferForRender(std::uint32_t color,std::uint32_t depth);
bool endFramebufferFrame();
bool configureMainFramebuffer(unsigned logicalWidth,unsigned logicalHeight);
bool beginOffscreenFramebuffer(unsigned width,unsigned height);
bool restoreMainFramebuffer();
FramebufferHandle activeFramebuffer();
FramebufferHandle mainFramebuffer();
std::size_t offscreenFramebufferBytes();
// C3D_Fini owns destruction after completion; discard borrowed handles afterward.
void releaseFramebufferRecords();
void releaseFramebufferReadback();
bool deferMainFramebufferClear(std::uint32_t color,std::uint32_t depth);
bool sampleFramebufferDepthImage(const TargetExtent&,std::span<const std::byte>,
                                 unsigned logicalX,unsigned logicalY,std::uint32_t&);
struct FramebufferDepthQuery {std::uint16_t x{},y{};std::uint32_t* output{};};
inline constexpr std::size_t maxFramebufferDepthQueries=64;
// Synchronous, bounded queue drain: finish commands, read once, gather all
// outputs, then discard the borrowed snapshot before returning.
void peekFramebufferDepthBatch(std::span<const FramebufferDepthQuery>);

// ---- full-target passes (native_screen_pass_ctru.cpp) ----
// One shader, one small vertex arena per picture: the bloom, the movie, the
// reduced-scene composite. After C3D_Init (main.cpp), before the first frame.
bool initializeScreenPasses();
void releaseScreenPasses(); // before C3D_Fini, after the GPU completed
// The passes' vertices leave the cache in one flush per command list, from
// the list hook (gpu_sync.hpp setGpuListPublish), or per quad when not
// deferred: the native renderer's rule for its transient bytes (measured:
// 16 us and more a flush call) and its switches (one-flush-off.txt, A/B
// "drawflush").
void deferScreenPassFlush(bool on);
bool flushScreenPasses();
// Whoever leaves Citro3D state the native renderer applied must say so: the
// next native record or pass sets its target and state again.
void foreignGpuPassDone();
}
