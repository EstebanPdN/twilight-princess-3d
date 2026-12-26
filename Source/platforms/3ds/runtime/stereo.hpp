#pragma once
// The slider controls the eyes independently of presentation rate.
// above 0 every draw on the top screen is sent a second time for the left eye
// (stereo_math.hpp: layout, formula, settings).
//
// Pieces:
// - main.cpp configure: an 800-line colour and depth pair is allocated; the
//   main target's buffers become its second half (rows 0-399 of the pair),
//   so every handle, capture and read-back of the main target keeps working
//   and always sees the right eye. libctru is put in 3D mode; a picture
//   shown without a second eye presents the left buffer to both eyes.
// - gpu_sync_ctru.cpp: beginFrame reads the slider and links the pair or the
//   main target to the top screen; endFrame tells the swap whether the
//   picture has two eyes (Citro3D asks for one only with a right-eye target).
// - The link wrap of C3D_FrameDrawOn binds the pair in place of the main
//   target in a stereo picture (viewport: the right eye's rows); a clear of
//   the main target fills the pair.
// - gpu_canary_ctru.cpp guardedDrawElements: after a draw on the pair, the
//   left eye's copy, from what the draw ran with: Citro3D's context in the
//   native build, the GPU guard's shadow in the translator's (the projection
//   rows of the bound program: gxStereoProjectionRow).
// - Generic PICA blocks stay off. Optional Link captures stop before the
//   second eye and replay both eyes through the guard. Tapes belong to the mode they were
//   recorded in (modeEpoch).
// SD files: stereo-off.txt (never: today's allocation and presentation),
// stereo.txt (stereo_math.hpp Settings).
#include <array>
#include <cstddef>
#include <cstdint>

namespace dusk::native::stereo {
// A star is a direction in the sky. Its small model radius is not a viewing
// distance. A negative value is distinct from reset (0) and real depths.
inline constexpr float skyAtInfinity = -1.f;
struct Eye {
    float separation{}; // NDC, at infinity
    float convergence{}; // view depth at the screen
};
// Left-eye copies by kind of projection, and the draws without one.
enum class Copy : unsigned { perspective, clipSpace, flat, otherProgram, rows, room, viewport, capture, leftTexture, count };
#if defined(__3DS__)
// main.cpp, after the top target exists and before it is registered.
void configure(void* mainTarget, std::uint32_t transferFlags);
// The top screen's output: the main target (the pair in a stereo picture),
// or none (black presentation).
void linkTop(void* target, std::uint32_t transferFlags);
void unlinkTop();
// gpu_sync_ctru.cpp, on the thread that draws: after C3D_FrameBegin, before
// C3D_FrameEnd.
void beginFrame();
void endFrame();
bool finishPresentation();
// The drawing thread, once the picture's last draw is submitted: waits for the
// first image, sends it to the screen and starts the second one, all of it
// finishPresentation's work, which then has nothing left to do. Gives up while
// it still waits as soon as `wanted` says that the game thread needs the GPU.
void presentAhead(bool (*wanted)());
// This picture's second image was started that way (after the queue's join).
bool presentedAhead();
void reportAhead(); // one log line, every 300 pictures
// gfxScreenSwapBuffers wrap: the top picture being presented has two eyes.
bool presentedStereo();
// At submission, after the drawing threads have joined. Includes omitted
// left-eye draws and projected draws with no known projection program.
bool incompleteEye();
// The target a clear of `target` must fill (the pair in a stereo picture).
void* clearTarget(void* target);
// The main target, whose buffers the pair owns.
bool mainView(const void* target);
// The left eye's colour and depth, which a picture with one eye never touches
// (null without a pair).
struct Half { void* memory{}; std::size_t bytes{}; };
std::array<Half, 2> leftHalves();
// gx_pica.cpp: a Citro3D frame buffer whose colour buffer is `colorBuffer`
// is the pair's; the main target's buffers stand for it.
bool pairBuffers(const void* colorBuffer, void*& mainColor, void*& mainDepth);
// This picture draws both eyes; the pair is bound now (draws get a left eye).
bool frameActive();
bool secondEyeNow();
// Both eyes' colour (800 rows: the left eye's 400, then the main target's) in
// a stereo picture, else null. Full-screen passes made
// from a copy of the frame (bloom, haze, the monochrome filter) copy and draw
// over all 800 rows at once, so each eye reads its own picture.
void* pairColor();
// Pictures begun so far (beginFrame), to date things made in a picture.
std::uint64_t pictureNumber();
// While one lives, the GPU guard sends no left-eye copy of a draw: the pass
// that holds it draws both eyes itself.
class SecondEyeHold {
public:
    SecondEyeHold();
    ~SecondEyeHold();
    SecondEyeHold(const SecondEyeHold&) = delete;
    SecondEyeHold& operator=(const SecondEyeHold&) = delete;
};
// The next picture will have two eyes, as far as the slider and the settings
// go (the choice of 30 or 60 pictures a second is made before beginFrame).
bool sliderUp();
// Changes at every switch between one and two eyes (command tapes).
std::uint32_t modeEpoch();
// game_startup.cpp, once per picture and before it begins: what the camera
// that draws it sees (game units).
struct View {
    float distance{};         // to what the camera looks at
    float depthA{}, depthB{}; // the projection's z row, (0, 0, a, b)
    float surface{};          // the nearest view depth of a water surface, 0 none
    bool behind{};            // everything into the screen (the title: its logo stands at the screen)
};
void noteView(const View& view);
// Called once on the game thread after frame admission and before
// submitting the first draw. Both culling and projection read this eye.
void limitCloseup(float subjectDepth);
Eye eye();
// Loose quads (particles, rain) write no depth, so the picture's own bound does
// not know them: the drawing side bounds each record by its nearest corner.
void limitRecord(float nearest); // 0: no longer
float recordBound(); // corners farther than this change nothing
Eye drawnEye(); // eye() with that bound, for the draw being sent
// gx_command_draw.cpp: the colour program draws, while one lives,
// clip-space positions this clip projection made (the CPU route).
class ClipSpace {
public:
    explicit ClipSpace(const float* projection);
    ~ClipSpace();
    ClipSpace(const ClipSpace&) = delete;
    ClipSpace& operator=(const ClipSpace&) = delete;
};
bool clipSpace(float& a, float& b);
void count(Copy kind);
// A left-eye copy at the screen depth (flat, other program, rows missing):
// which draw owner (gx_profile.hpp gxDrawOwnerNow, profile id + 1) and
// program sent it, with the w row it ran with (the log's flat owners line).
void noteFlat(Copy kind, unsigned owner, int program, float wx, float wy, float wz, float ww);
#else
// Host builds (the Tools/3ds tests) draw one eye: no pair, no copies. A test of
// what either eye can show sets the pair itself.
inline bool hostPair{};
inline Eye hostEye{};
inline void configure(void*, std::uint32_t) {}
inline void linkTop(void*, std::uint32_t) {}
inline void unlinkTop() {}
inline void beginFrame() {}
inline void endFrame() {}
inline bool presentedStereo() { return false; }
inline bool incompleteEye() { return false; }
inline void* clearTarget(void* target) { return target; }
inline bool mainView(const void*) { return false; }
inline bool pairBuffers(const void*, void*&, void*&) { return false; }
inline bool frameActive() { return hostPair; }
inline bool secondEyeNow() { return false; }
inline void* pairColor() { return nullptr; }
inline std::uint64_t pictureNumber() { return 0; }
class SecondEyeHold {
public:
    SecondEyeHold() {}
    SecondEyeHold(const SecondEyeHold&) = delete;
    SecondEyeHold& operator=(const SecondEyeHold&) = delete;
};
inline bool sliderUp() { return false; }
inline std::uint32_t modeEpoch() { return 0; }
struct View { float distance{}, depthA{}, depthB{}, surface{}; bool behind{}; };
inline void noteView(const View&) {}
inline void limitCloseup(float) {}
inline Eye eye() { return hostEye; }
inline void limitRecord(float) {}
inline float recordBound() { return 0.f; }
inline Eye drawnEye() { return hostEye; }
class ClipSpace {
public:
    explicit ClipSpace(const float*) {}
    ClipSpace(const ClipSpace&) = delete;
    ClipSpace& operator=(const ClipSpace&) = delete;
};
inline bool clipSpace(float&, float&) { return false; }
inline void count(Copy) {}
inline void noteFlat(Copy, unsigned, int, float, float, float, float) {}
#endif
}
