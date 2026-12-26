// Host test. Compile with -std=c++20 -I Source/include.
#include "d/actor/d_grass_cover.h"
#include <array>
#include <cassert>
#include <cstdio>

using namespace dNativeLod;

struct Point { float x, y, z; };
struct Blade {
    Point m_pos;
    unsigned mDrawOpacity = 255;
    int m_state = 2, field_0x01 = 0, field_0x02 = 0;
    Blade* mp_next = nullptr;
};

static void coverage() {
    GrassCover cover;
    const Point base{0, 0, 0};
    Blade blade{{18, 0, 24}, 0};
    const auto limit = [&] { return cover.limit(7, 0, &blade, base, 30); };
    assert(limit() == 0);
    for (unsigned alpha = 1; alpha <= 255; ++alpha) {
        blade.mDrawOpacity = alpha;
        assert(limit() == kFoliageRunLevels[foliageRunLevelIndex(alpha)]);
    }
    blade.field_0x01 = 2; // clipped with stale opacity
    assert(limit() == 0);
    for (int state : {-1, -2, -40}) {
        blade.field_0x02 = state;
        assert(limit() == 255);
    }
    blade.field_0x02 = 0;
    blade.m_state = 0;
    assert(limit() == 255);
    blade.m_state = 2;
    blade.m_pos.y = 31;
    assert(limit() == 255);
    blade.m_pos.y = 0; // ground resolved without adding another tuft
    assert(limit() == 0);

    // Empty footprints only. Exercise movement, room changes, reused IDs,
    // hash collisions, and grass added at a previously empty position.
    assert(cover.limit(7, 0, &blade, base, 29) == 255);
    assert(limit() == 0);
    assert(cover.limit(7, 0, &blade, Point{-1, 0, 0}, 30) == 255);
    assert(limit() == 0);
    Blade distant{{100, 0, 0}, 0};
    assert(cover.limit(71, 1, &distant, base, 30) == 255);
    assert(limit() == 0);
    assert(cover.limit(71, 1, &distant, base, 30) == 255);
    Blade added{{0, 0, 0}, 88};
    added.mp_next = &distant;
    cover.added();
    assert(cover.limit(71, 1, &added, base, 30) == 80);
    added.mp_next = &blade;
    cover.added();
    assert(cover.limit(71, 1, &added, base, 30) == 0);
    blade.field_0x02 = -1;
    assert(cover.limit(71, 1, &added, base, 30) == 80);
}

// Same camera samples every 1/30 second, with an intermediate picture at
// 60 Hz. Use the real time filter before the cover limit, even on cuts.
using Trace = std::array<unsigned, 601>;
static Trace walk(unsigned hz, int index, float radius, float nearer, float clipEnd, bool side) {
    Config cfg;
    TimedFade history[fadeSlots]{};
    GrassCover cover;
    Trace trace{};
    Blade blade{{-16, 0, -3}};
    const Point base{0, 0, 0};
    unsigned early = 0;
    for (unsigned frame = 0; frame <= 20 * hz; ++frame) {
        const int tick = int(frame * 60 / hz);
        const float range = 200.f + 5.f * std::abs(tick - 600);
        const float x = side ? range : 0.f, z = side ? 0.f : range;
        const float distance = std::hypot(range, 260.f);
        const float tuftDistance = std::hypot(z - blade.m_pos.z, x - blade.m_pos.x);
        const unsigned tuft = grassOpacity(cfg, grassDrawDistance(cfg, tuftDistance * nearer), index);
        blade.mDrawOpacity = tuftVisualOpacity(cfg, tuftDistance, tuft, clipEnd);
        blade.field_0x01 = tuft ? 0 : 2;
        const unsigned target = actorOpacity(radius, (distance - radius) * nearer, cfg);
        const unsigned actor = timedOpacity(4, target, frame, history);
        const unsigned cap = cover.limit(4, 0, &blade, base, 30);
        const unsigned shown = std::min(actor, cap);
        assert(shown <= actor);
        if (!blade.mDrawOpacity) {
            early += actor != 0;
            assert(shown == 0);
        }
        if (blade.mDrawOpacity == 255) assert(shown == actor);
        if (tick % 2 == 0) trace[tick / 2] = shown;
    }
    assert(trace[300] == 255);
    if (index == 151 && radius == 80 && nearer == 1) assert(early > 0);
    return trace;
}

static void cameraCut() {
    GrassCover cover;
    TimedFade history[fadeSlots]{};
    Blade blade{{0, 0, 0}};
    const Point base{};
    assert(timedOpacity(1, 255, 0, history) == 255);
    const unsigned actor = timedOpacity(1, 0, 1, history);
    assert(actor > 0); // the actor still has a fade tail after the cut
    blade.mDrawOpacity = grassOpacity(Config{}, 3500, 0);
    assert(std::min(actor, cover.limit(1, 0, &blade, base, 30)) == 0);
    blade.field_0x02 = -1;
    assert(std::min(actor, cover.limit(1, 0, &blade, base, 30)) == actor);
}

int main() {
    Config cfg;
    assert(grassDrawDistance(cfg, 3200.f) == 2800.f);
    cfg.grass[0] = 700.f;
    assert(grassDrawDistance(cfg, 3200.f) == 3200.f);
    coverage();
    cameraCut();
    unsigned pairs = 0;
    for (int i : {0, 1, 15, 28, 64, 103, 151, 196, 207, 1499}) {
        // Small stone, small pots, placed rupee.
        for (float radius : {36.f, 60.024f, 80.f}) {
            for (float nearer : {1.f, 0.5f}) {
                for (float clip : {1.e9f, 1050.f}) {
                    for (bool side : {false, true}) {
                        const auto a = walk(30, i, radius, nearer, clip, side);
                        const auto b = walk(60, i, radius, nearer, clip, side);
                        assert(a == b);
                        for (unsigned j = 0; j < 300; ++j) assert(a[j] == a[600 - j]);
                        ++pairs;
                    }
                }
            }
        }
    }
    std::printf("Grass cover: %u paired 30/60 Hz approaches and retreats passed\n", pairs);
}
