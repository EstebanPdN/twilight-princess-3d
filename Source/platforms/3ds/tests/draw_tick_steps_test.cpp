// What the game advances in a draw keeps its pace when a picture stands for
// several logic ticks. The game's own text runs twice: as the original, drawn
// at every tick, and as the 3DS compiles it, drawn on the last tick of random
// pictures of 1 to 4 ticks (f_pc_manager.cpp). Tools/3ds/test_draw_tick_steps.py
// cuts the text, builds this and plants faults in it.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include "dusk/game_clock.h"

using u8 = std::uint8_t;
using s8 = std::int8_t;
using u16 = std::uint16_t;
using s16 = std::int16_t;
using u32 = std::uint32_t;
using f32 = float;
using BOOL = int;

#define DEBUG 0
#define VERSION 0
#define VERSION_SHIELD_DEBUG 1
#define PLATFORM_WII 0
#define PLATFORM_SHIELD 0
#define JUT_ASSERT(line, condition) \
    if (!(condition)) std::abort()

constexpr int kFlames = 8;

namespace dusk::game_clock {
static float s_presentationFrames = 1.0f, s_pictureFrames = 1.0f;
#include "cut_clock.inc"
// Within a tick, the ticks of its picture (game_clock.cpp, ui_dt).
float original_frames() { return s_presentationFrames; }
}  // namespace dusk::game_clock
namespace dusk::vdt {
#include "cut_loop.inc"
}
#include "cut_clib.inc"

namespace dNativeLogic {
static void* g_execProcess;
static bool g_tickDraws = true;
}  // namespace dNativeLogic
namespace dComIfG_inf_c::baseCsr_c {
static const void* getNavi() { return &dNativeLogic::g_tickDraws; }
}  // namespace dComIfG_inf_c::baseCsr_c
static bool eventRuns;
static bool dComIfGp_event_runCheck() { return eventRuns; }
static struct {
    u32 mCounter0;
} g_Counter;

#define TARGET_PC 1
#define DUSK_TARGET_3DS 1
#define IF_DUSK(statement) statement
namespace port {
#include "draw_tick_steps_model.hpp"
}
#undef TARGET_PC
#undef DUSK_TARGET_3DS
#undef IF_DUSK
#define TARGET_PC 0
#define IF_DUSK(statement)
namespace original {
#include "draw_tick_steps_model.hpp"
}

namespace {
unsigned long long seed;
unsigned upTo(unsigned n) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return unsigned(seed >> 32) % n;
}
f32 unit() { return f32(upTo(10001)) / 10000.0f; }

int failures;
void check(bool good, const char* what, unsigned run, int tick) {
    if (!good && failures++ < 8) {
        std::printf("COUNTEREXAMPLE %s: run %u tick %d\n", what, run, tick);
    }
}

// The ticks of each picture. Its last tick draws, and only that draw sees how
// many the picture stands for.
class Pictures {
public:
    explicit Pictures(bool single) : m_single(single) { begin(); }
    bool begins() const { return m_left == m_length; }
    bool draws() const { return m_left == 1; }
    void beginDraw() const { dusk::game_clock::set_presentation_frames(float(m_length)); }
    void endTick() {
        dusk::game_clock::set_presentation_frames(1.0f);
        if (--m_left == 0) begin();
    }

private:
    void begin() { m_length = m_left = m_single ? 1 : 1 + int(upTo(4)); }
    bool m_single;
    int m_length = 1, m_left = 1;
};
constexpr int kTicks = 300;

// Flames 0-3 are set by an execute, 4-7 by a draw. The 3DS must light and end
// each at the tick the original does, which sees an actor that sets its flame
// in a draw as it was at the last tick drawn. While an event runs, an emitter
// remembers how it stood when it was last set, so there only the flames whose
// draws go on are compared: they stay lit.
void flames(unsigned run, bool single, bool events) {
    port::Flames ours;
    original::Flames theirs;
    Pictures pictures(single);
    bool burns[kFlames] = {}, seen[kFlames] = {};
    for (int tick = 0; tick < kTicks; tick++) {
        const bool draws = pictures.draws();
        if (events && upTo(20) == 0) eventRuns = !eventRuns;
        for (bool& flame : burns) {
            if (upTo(12) == 0) flame = !flame;
        }

        dNativeLogic::g_tickDraws = draws;
        dNativeLogic::g_execProcess = &ours;
        for (int i = 0; i < 4; i++) {
            if (burns[i]) {
                ours.set(i, tick);
                theirs.set(i, tick);
            }
        }
        dNativeLogic::g_execProcess = nullptr;

        // The scene's draw: its level pass, then its actors.
        ours.level.execute();
        theirs.level.execute();
        for (int i = 0; i < kFlames; i++) {
            const auto& a = ours.pool[i];
            const auto& b = theirs.pool[i];
            if (i < 4 || single || !events) {
                check(a.alive == b.alive && (!a.alive || a.born == b.born),
                      i < 4 ? "a flame an execute sets" : "a flame a draw sets", run, tick);
            }
            if (i >= 4 && draws) {
                check(a.alive || !(seen[i] && burns[i]), "a flame its draws keep", run, tick);
                seen[i] = burns[i];
            }
        }
        for (int i = 4; i < kFlames; i++) {
            if (draws && seen[i]) ours.set(i, tick);
            if (seen[i]) theirs.set(i, tick);
        }
        pictures.endTick();
    }
    eventRuns = false;
}

// A pose made in the draw: as much of the old pose is left in each picture as
// the original leaves at that tick.
void blends(unsigned run, bool single) {
    port::mDoExt_McaMorfSO ours;
    original::mDoExt_McaMorfSO theirs;
    Pictures pictures(single);
    for (int tick = 0; tick < kTicks; tick++) {
        if (ours.mCurMorf >= 1.0f && upTo(5) == 0) {
            const f32 length = upTo(4) == 0 ? -f32(1 + upTo(12)) : f32(1 + upTo(20));
            ours.setMorf(length);
            theirs.setMorf(length);
            ours.share = theirs.share = 1.0f;
        }
        ours.play(0, 0);
        ours.nativePoseSkipped(!pictures.draws());
        theirs.play(0, 0);
        theirs.drawPose();
        if (pictures.draws()) {
            ours.drawPose();
            check(single ? ours.share == theirs.share : std::fabs(ours.share - theirs.share) < 1.0e-4f,
                  "a blend drawn", run, tick);
        }
        pictures.endTick();
    }
}

// The rain of the weather director, which steps every fourth tick, and what
// waits for one tick of a counter: each found once, in the picture of its tick.
void marks(unsigned run, bool single) {
    port::kytag06_class ourTag;
    original::kytag06_class theirTag;
    port::Logo ourLogo;
    original::Logo theirLogo;
    Pictures pictures(single);
    port::g_env_light.raincnt = original::g_env_light.raincnt = int(upTo(251));
    ourLogo.mTimer = theirLogo.mTimer = u16(85 + upTo(60));
    g_Counter.mCounter0 = upTo(1000);
    int ourRipples = 0, theirRipples = 0, ourModes = 0, theirModes = 0;
    for (int tick = 0; tick < kTicks; tick++) {
        g_Counter.mCounter0++;
        original::daKytag06_Draw(&theirTag);
        theirRipples += original::rippleTick();
        theirLogo.countDown();
        theirModes += theirLogo.modeTick();
        if (pictures.draws()) {
            pictures.beginDraw();
            port::daKytag06_Draw(&ourTag);
            ourRipples += port::rippleTick();
            ourLogo.countDown();
            ourModes += ourLogo.modeTick();
            check(port::g_env_light.raincnt == original::g_env_light.raincnt, "the rain", run, tick);
            check(ourRipples == theirRipples, "the ripple every 32 ticks", run, tick);
            check(ourLogo.mTimer == theirLogo.mTimer && ourModes == theirModes, "the logo's tick 90", run, tick);
        }
        pictures.endTick();
    }
}

// One value: the same to the bit in every picture, as long as what it follows
// stands still within a picture.
void steps(unsigned run, bool single) {
    port::Steps ours;
    original::Steps theirs;
    Pictures pictures(single);
    static constexpr f32 kLengths[] = {10.0f, 18.0f, 20.0f, 28.0f, 40.0f, 80.0f};
    const f32 length = kLengths[upTo(6)];
    f32 target = 0.0f, scale = 0.0f, most = 0.0f, least = 0.0f;
    bool on = false;
    for (int tick = 0; tick < kTicks; tick++) {
        if (pictures.begins() && upTo(10) == 0) {
            target = 100.0f * unit() - 50.0f;
            scale = 0.05f + 0.5f * unit();
            most = 0.01f + 5.0f * unit();
            least = 0.001f * unit();
            on = !on;
        }
        theirs.draw(target, scale, most, least, on);
        theirs.drawLoop(length);
        if (pictures.draws()) {
            pictures.beginDraw();
            ours.draw(target, scale, most, least, on);
            ours.drawLoop(length);
            check(ours.eased == theirs.eased && ours.fade == theirs.fade && ours.chased == theirs.chased,
                  "a step before its use", run, tick);
            check(ours.shown == theirs.shown && ours.after == theirs.after, "a step after its use", run, tick);
            check(ours.loop == theirs.loop && ours.half == theirs.half, "a looping frame", run, tick);
        }
        pictures.endTick();
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::atoi(argv[1])) : 600;
    for (unsigned run = 0; run < runs; run++) {
        seed = (run + 1) * 0x9E3779B97F4A7C15ull;
        const bool single = run % 3 == 0;
        flames(run, single, run % 3 != 1);
        blends(run, single);
        marks(run, single);
        steps(run, single);
    }
    if (failures == 0) std::printf("%u runs: every picture shows what the original shows at its tick\n", runs);
    return failures != 0;
}
