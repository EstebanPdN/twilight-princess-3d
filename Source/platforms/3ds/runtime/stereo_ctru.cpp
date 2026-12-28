// Stereoscopic 3D on the top screen: targets, slider, presentation (stereo.hpp).
#if !defined(__3DS__)
#error "stereo_ctru.cpp is the console's: host builds take stereo.hpp's one-eye stand-ins"
#endif
#include "presentation.hpp"
#include "frame_replay.hpp"
#include "stereo.hpp"
#include "gpu_sync.hpp"
#include "stereo_math.hpp"
#include "ctru_abi.hpp"
#include "gpu_canary.hpp"
#if !defined(DUSK_PICA_GAME_DRAW)
#include "gx_framebuffer.hpp"
#else
#include "native_framebuffer.hpp" // reducedSceneRequested: the native frame
#endif
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

extern "C" void OSReport(const char*, ...);
extern "C" bool __real_C3D_FrameDrawOn(C3D_RenderTarget*);

namespace dusk::native::stereo {
namespace {
C3D_RenderTarget* mainTarget{};
C3D_RenderTarget* pairTarget{};
std::uint32_t transfer{};
// configured: the pair exists. linked: the top screen has an output (not
// black). pairLinked: that output is the pair. frameStereo: this picture
// draws both eyes. pairBound: the pair is Citro3D's frame buffer now.
bool configured{}, linked{}, pairLinked{}, frameStereo{}, pairBound{};
// SecondEyeHold: passes that draw both eyes themselves.
unsigned holds{};
std::uint32_t epoch{};
// Read by the swap in the GSP event thread's completion callback.
std::atomic<bool> presented{};
View seen; // the game thread's, with the picture it begins
// The depth words of the last two pictures, half of the screen's tiles each.
float nearestWords[2]{};
float recordNearest{}; // the thread that draws
Settings settings;
Convergence convergence;
float separation{};
bool clipNote{};
float clipA{}, clipB{};
// Diagnostics: pictures with two eyes, switches, copies by kind.
std::uint64_t stereoPictures{}, allPictures{}, switches{};
std::uint64_t copies[unsigned(Copy::count)]{};
bool guardMissingReported{};
#if defined(DUSK_PICA_GAME_DRAW)
// This picture's presentation is over (presentAhead), and how it went. Written
// by the thread that owns the GPU, as everything of a picture here.
bool sentAhead{}, sentOkay{};
unsigned long aheadPictures{}, aheadGivenUp{};
#endif
std::uint64_t eyeFailuresAtBegin{};
std::uint64_t eyeFailures(){
    return copies[unsigned(Copy::room)]+copies[unsigned(Copy::viewport)]+copies[unsigned(Copy::capture)]+
           copies[unsigned(Copy::otherProgram)]+copies[unsigned(Copy::rows)];
}
// Flat left-eye copies by owner and program (noteFlat): the largest few.
struct FlatOwner {
    unsigned owner{};
    int program{};
    Copy kind{};
    std::uint64_t copies{};
    float w[4]{};
};
FlatOwner flatOwners[24]{};
std::uint64_t flatOthers{};
// How far the nearest thing comes out of the screen, for the log.
float nearestDepth{}, outNow{}, outMost{-100.f}, outMostDepth{};
constexpr std::size_t eyeBytes = std::size_t(targetColumns) * eyeRows * 4;

void report() {
    OSReport("Native stereo 3D: %llu of %llu pictures with two eyes, %llu switches; left-eye copies perspective=%llu clip-space=%llu flat=%llu "
             "other-program=%llu (no f32 rows %llu); left out: room=%llu viewport=%llu capture=%llu; left-eye frame copies bound %llu; separation %.1f px, screen depth %.0f\n",
             static_cast<unsigned long long>(stereoPictures), static_cast<unsigned long long>(allPictures),
             static_cast<unsigned long long>(switches), static_cast<unsigned long long>(copies[unsigned(Copy::perspective)]),
             static_cast<unsigned long long>(copies[unsigned(Copy::clipSpace)]), static_cast<unsigned long long>(copies[unsigned(Copy::flat)]),
             static_cast<unsigned long long>(copies[unsigned(Copy::otherProgram)]), static_cast<unsigned long long>(copies[unsigned(Copy::rows)]),
             static_cast<unsigned long long>(copies[unsigned(Copy::room)]), static_cast<unsigned long long>(copies[unsigned(Copy::viewport)]),
             static_cast<unsigned long long>(copies[unsigned(Copy::capture)]), static_cast<unsigned long long>(copies[unsigned(Copy::leftTexture)]),
             double(separation * pixelsPerNdc), double(convergence.value));
    OSReport("Native stereo 3D comfort: nearest thing at %.0f comes %.1f px out of the screen, the most since the last line %.1f px (at %.0f); water %.0f\n",
             double(nearestDepth), double(outNow), double(outMost), double(outMostDepth), double(seen.surface));
    outMost = -100.f;
    // Flat copies by owner, largest first (owner = profile id + 1; 0: no owner).
    FlatOwner sorted[24];
    std::memcpy(sorted, flatOwners, sizeof(sorted));
    for (unsigned i = 0; i < 24; ++i)
        for (unsigned j = i + 1; j < 24; ++j)
            if (sorted[j].copies > sorted[i].copies) std::swap(sorted[i], sorted[j]);
    char line[512];
    int at = std::snprintf(line, sizeof(line), "Native stereo 3D flat owners:");
    for (unsigned i = 0; i < 24 && sorted[i].copies && at < int(sizeof(line)) - 64; ++i)
        at += std::snprintf(line + at, sizeof(line) - at, " %u/p%d/k%u=%llu(w %.2g %.2g %.2g %.2g)", sorted[i].owner, sorted[i].program,
                            unsigned(sorted[i].kind), static_cast<unsigned long long>(sorted[i].copies), double(sorted[i].w[0]),
                            double(sorted[i].w[1]), double(sorted[i].w[2]), double(sorted[i].w[3]));
    OSReport("%s; others %llu\n", line, static_cast<unsigned long long>(flatOthers));
}
bool fileExists(const char* path) {
    if (auto* f = std::fopen(path, "rb")) {
        std::fclose(f);
        return true;
    }
    return false;
}
}

void configure(void* target, std::uint32_t flags) {
    mainTarget = static_cast<C3D_RenderTarget*>(target);
    transfer = flags;
    if (fileExists("sdmc:/3ds/zeldatp/stereo-off.txt")) {
        OSReport("Native stereo 3D: off (stereo-off.txt)\n");
        return;
    }
    if (auto* f = std::fopen("sdmc:/3ds/zeldatp/stereo.txt", "rb")) {
        char text[256]{};
        const auto read = std::fread(text, 1, sizeof(text) - 1, f);
        std::fclose(f);
        text[read] = 0;
        parseSettings(text, settings);
    }
    // A 2DS has no 3D screen: the pair would only take VRAM.
    u8 model = 0xff;
    if (R_SUCCEEDED(cfguInit())) {
        if (R_FAILED(CFGU_GetSystemModel(&model))) model = 0xff;
        cfguExit();
    }
    if (model == CFG_MODEL_2DS || model == CFG_MODEL_N2DSXL) {
        OSReport("Native stereo 3D: off (this model has no 3D screen)\n");
        return;
    }
    if (!mainTarget || mainTarget->frameBuf.width != targetColumns || mainTarget->frameBuf.height != eyeRows ||
        !mainTarget->frameBuf.colorBuf || !mainTarget->frameBuf.depthBuf || !abi::ownsColorBuffer(mainTarget) ||
        !abi::ownsDepthBuffer(mainTarget)) {
        OSReport("Native stereo 3D: off (the top target is not the expected 240x400 one)\n");
        return;
    }
    pairTarget = C3D_RenderTargetCreate(targetColumns, 2 * eyeRows, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
    if (!pairTarget || !pairTarget->frameBuf.colorBuf || !pairTarget->frameBuf.depthBuf) {
        OSReport("Native stereo 3D: off (no VRAM for the 800-line pair)\n");
        pairTarget = nullptr;
        return;
    }
    // The main target's memory becomes the pair's rows 0-399 (its second
    // half in memory): what was drawn there before is drawn there still.
    void* const ownColor = mainTarget->frameBuf.colorBuf;
    void* const ownDepth = mainTarget->frameBuf.depthBuf;
    mainTarget->frameBuf.colorBuf = static_cast<std::uint8_t*>(pairTarget->frameBuf.colorBuf) + eyeBytes;
    mainTarget->frameBuf.depthBuf = static_cast<std::uint8_t*>(pairTarget->frameBuf.depthBuf) + eyeBytes;
    abi::releaseBufferOwnership(mainTarget); // the pair frees them (C3D_Fini)
    vramFree(ownColor);
    vramFree(ownDepth);
    gfxSet3D(true);
    configured = true;
    OSReport("Native stereo 3D: ready (240x800 pair colour %08lx depth %08lx, the main target its rows 0-399; separation %.1f px at "
             "infinity with the slider at the top, %.2f of the camera distance at the screen; hardware slider)\n",
             static_cast<unsigned long>(osConvertVirtToPhys(pairTarget->frameBuf.colorBuf)),
             static_cast<unsigned long>(osConvertVirtToPhys(pairTarget->frameBuf.depthBuf)), double(settings.pixels),
             double(settings.screen));
}

void linkTop(void* target, std::uint32_t flags) {
    transfer = flags;
    auto* t = static_cast<C3D_RenderTarget*>(target);
    linked = t != nullptr;
    const bool pair = configured && frameStereo && t == mainTarget;
    C3D_RenderTargetSetOutput(pair ? pairTarget : t, GFX_TOP, GFX_LEFT, flags);
    pairLinked = pair;
}
void unlinkTop() {
    C3D_RenderTargetSetOutput(nullptr, GFX_TOP, GFX_LEFT, 0);
    linked = pairLinked = false;
    presented.store(false, std::memory_order_relaxed);
}

namespace {
float popShare() { return seen.behind ? 0.f : settings.pop / settings.pixels; }
// The view depth of the nearest thing on the screen: what the last picture
// left in the depth buffer (the GPU is idle and the clear not sent yet), and
// the water, which writes no depth.
float nearestSeen() {
    float nearest = seen.surface;
#if defined(DUSK_PICA_GAME_DRAW)
    const unsigned half = unsigned(allPictures) & 1u;
    nearestWords[half] = platformNearestDepth(mainTarget, half);
    const float depth = viewDepth(std::max(nearestWords[0], nearestWords[1]), seen.depthA, seen.depthB);
    if (depth > 0.f && (nearest <= 0.f || depth < nearest)) nearest = depth;
#endif
    return nearest;
}
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// Only sample at a frame boundary so a picture always uses one consistent target.
static std::atomic<bool> monoProbe{};
void setMonoProbe(bool mono){ monoProbe.store(mono,std::memory_order_relaxed); }
#endif
void beginFrame() {
    pairBound = false;
    presentation::paired=false;
#if defined(DUSK_PICA_GAME_DRAW)
    sentAhead = false;
#endif
    ++allPictures;
    eyeFailuresAtBegin=eyeFailures();
    // New 2DS XL has only the main target. It still needs the second
    // instant in 60 Hz mode, just like a 3DS with its slider down.
    float slider = configured ? osGet3DSliderState() : 0.f;
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(monoProbe.load(std::memory_order_relaxed))slider=0.f;
#endif
    // The left eye is copied from the GPU guard's shadow of each draw: no
    // second eye without it (gpu-canary-off.txt).
    const bool guard = gpuCanaryParsesDraws();
    if (!guard && slider > 0.f && !guardMissingReported) {
        guardMissingReported = true;
        OSReport("Native stereo 3D: one eye only (the GPU guard is off: gpu-canary-off.txt)\n");
    }
    const bool want = wantsStereo(slider, settings, linked, guard, reducedSceneRequested());
    if (allPictures == 1 && !want)
        OSReport("Native stereo 3D: one eye (slider %.2f)\n", double(slider));
    if (want != pairLinked) {
        // Inside the frame: Citro3D relinks without waiting for the GPU.
        C3D_RenderTargetSetOutput(want ? pairTarget : mainTarget, GFX_TOP, GFX_LEFT, transfer);
        pairLinked = want;
        ++epoch;
        if (switches++ < 64) OSReport("Native stereo 3D: %s (slider %.2f)\n", want ? "two eyes" : "one eye", double(slider));
    }
    frameStereo = want;
#if defined(DUSK_PICA_GAME_DRAW)
    // Two instants with two eyes are four images: only while the measured
    // cost of the pictures before leaves the time (stereo_rate.hpp).
    presentation::paired = presentation::requested && (!want || presentation::bothEyes) && linked && mainTarget && guard &&
                            !gpuCanaryWatchesDraws() && !reducedSceneRequested();
#endif
    if (!want) separation = 0.f;
    if (want) {
        ++stereoPictures;
        separation = slider * settings.pixels / pixelsPerNdc;
        nearestDepth = nearestSeen();
        convergence.step(seen.distance, settings, nearestDepth, seen.behind ? 0.f : popShare());
        if (nearestDepth > 0.f) {
            outNow = separation * pixelsPerNdc * (convergence.value / nearestDepth - 1.f);
            if (outNow > outMost) {
                outMost = outNow;
                outMostDepth = nearestDepth;
            }
        }
    }
    if (allPictures % 1800 == 0 && stereoPictures) report();
}
#if defined(DUSK_PICA_GAME_DRAW)
namespace {
bool present();
}
void presentAhead(bool (*wanted)()) {
    if (sentAhead || !presentation::paired || !linked || !mainTarget) return;
    if (!platformAwaitGpu(wanted)) {
        ++aheadGivenUp;
        return;
    }
    ++aheadPictures;
    sentOkay = present();
    sentAhead = true;
}
bool presentedAhead() { return sentAhead; }
bool finishPresentation() { return sentAhead ? sentOkay : present(); }
void reportAhead() {
    if (aheadPictures || aheadGivenUp)
        OSReport("Native second images: %lu started during the logic, %lu left for the picture's close\n", aheadPictures, aheadGivenUp);
    aheadPictures = aheadGivenUp = 0;
}
namespace {
bool present() {
    if (!linked || !mainTarget) { presentation::cancelReplay(); return true; }
    if (presentation::classic) {
        // Clear the side columns after all effects, including full-screen
        // bloom. In the rotated target each 40-column band is tile-aligned.
        const auto bars=[](void* memory) {
            u32* p=static_cast<u32*>(memory);
            constexpr u16 mode=GX_FILL_32BIT_DEPTH|GX_FILL_TRIGGER;
            C3D_SyncMemoryFill(p,0,p+240*40,mode,p+240*360,0,p+240*400,mode);
        };
        if(platformReserveGpuEntries(4,500000000)!=GpuCompletion::complete)return false;
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        bars(mainTarget->frameBuf.colorBuf);
        if(frameStereo)bars(pairTarget->frameBuf.colorBuf);
    }
    if(!presentation::paired)return true;
    // Flush the final draw before closing the record. The LCD transfer
    // itself is never part of the replay.
    if(platformReserveGpuEntries(3,500000000)!=GpuCompletion::complete)return false;
    if(gpuCmdBufOffset)C3D_FrameSplit(GX_CMDLIST_FLUSH);
    presentation::paired=presentation::sealReplay();
    if(!presentation::paired)return true;
    platformHoldTopPictures(1);
    platformSettleTopScreen();
    auto* target=frameStereo?pairTarget:mainTarget;
    const u32 dim=GX_BUFFER_DIM(target->frameBuf.width,target->frameBuf.height);
    auto* dst=reinterpret_cast<u32*>(gfxGetFramebuffer(GFX_TOP,GFX_LEFT,nullptr,nullptr));
    C3D_SyncDisplayTransfer(static_cast<u32*>(target->frameBuf.colorBuf),dim,dst,dim,transfer);
    if(platformCompleteGpu(500000000)!=GpuCompletion::complete)return false;
    presented.store(frameStereo,std::memory_order_relaxed);
    gfxScreenSwapBuffers(GFX_TOP,frameStereo);
    // Use the time before the next VBlank to draw the second pose. The
    // ordinary FrameEnd fence protects the other LCD buffer.
    if(!presentation::renderCurrent())return false;
    return true;
}
}
#endif
void endFrame() {
    presented.store(frameStereo && pairLinked, std::memory_order_relaxed);
    pairBound = false;
}
bool incompleteEye() { return eyeFailures()!=eyeFailuresAtBegin; }
bool presentedStereo() { return presented.load(std::memory_order_relaxed); }
void* clearTarget(void* target) { return configured && frameStereo && target == mainTarget ? pairTarget : target; }
bool mainView(const void* target) { return configured && target == mainTarget; }
std::array<Half, 2> leftHalves() {
    if (!configured) return {};
    return {{{pairTarget->frameBuf.colorBuf, eyeBytes}, {pairTarget->frameBuf.depthBuf, eyeBytes}}};
}
bool pairBuffers(const void* colorBuffer, void*& mainColor, void*& mainDepth) {
    if (!configured || !colorBuffer || colorBuffer != pairTarget->frameBuf.colorBuf) return false;
    mainColor = mainTarget->frameBuf.colorBuf;
    mainDepth = mainTarget->frameBuf.depthBuf;
    return true;
}
bool frameActive() { return frameStereo; }
bool secondEyeNow() { return frameStereo && pairBound && !holds; }
void* pairColor() { return configured && frameStereo ? pairTarget->frameBuf.colorBuf : nullptr; }
std::uint64_t pictureNumber() { return allPictures; }
SecondEyeHold::SecondEyeHold() { ++holds; }
SecondEyeHold::~SecondEyeHold() { --holds; }
std::uint32_t modeEpoch() { return epoch; }
bool sliderUp() { return configured && settings.pixels > 0.f && osGet3DSliderState() > 0.f; }
void noteView(const View& view) { seen = view; }
void limitCloseup(float subjectDepth) {
    if (frameStereo) convergence.limitCloseup(subjectDepth);
}
Eye eye() {
    // The logo stands at the screen like the lines under it, flat; the
    // world behind it goes into the screen (View::behind).
    if (presentation::logo) return {0.f, convergence.value};
    return {separation, convergence.value};
}
void limitRecord(float nearest) { recordNearest = nearest; }
float recordBound() { return frameStereo ? convergence.value / (1.f + popShare()) : 0.f; }
Eye drawnEye() {
    Eye e = eye();
    if (recordNearest == skyAtInfinity) e.convergence = 0.f;
    else if (recordNearest > 0.f) e.convergence = std::min(e.convergence, recordNearest * (1.f + popShare()));
    return e;
}
ClipSpace::ClipSpace(const float* projection) {
    clipNote = frameStereo && projection && clipPerspective(projection, clipA, clipB);
}
ClipSpace::~ClipSpace() { clipNote = false; }
bool clipSpace(float& a, float& b) {
    if (!clipNote) return false;
    a = clipA;
    b = clipB;
    return true;
}
void count(Copy kind) {
    if (kind < Copy::count) ++copies[unsigned(kind)];
}
void noteFlat(Copy kind, unsigned owner, int program, float wx, float wy, float wz, float ww) {
    for (auto& f : flatOwners) {
        if (f.copies && f.owner == owner && f.program == program && f.kind == kind) {
            ++f.copies;
            return;
        }
        if (!f.copies) {
            f = {owner, program, kind, 1, {wx, wy, wz, ww}};
            return;
        }
    }
    ++flatOthers;
}
}

// Every bind of a target. In a stereo picture the main target's place is the
// pair's: today's draws keep the right eye's rows (the viewport of the main
// target), the guard adds the left eye's copies while the pair is bound.
extern "C" bool __wrap_C3D_FrameDrawOn(C3D_RenderTarget* target) {
    using namespace dusk::native::stereo;
    if (frameStereo && target && target == mainTarget) {
        pairBound = __real_C3D_FrameDrawOn(pairTarget);
        if (pairBound) C3D_SetViewport(0, 0, targetColumns, eyeRows);
        return pairBound;
    }
    pairBound = false;
    return __real_C3D_FrameDrawOn(target);
}
