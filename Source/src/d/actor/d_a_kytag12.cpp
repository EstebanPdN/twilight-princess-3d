/**
 * @file d_a_kytag12.cpp
 * 
*/

#include "d/dolzel_rel.h" // IWYU pragma: keep

#include "d/actor/d_a_kytag12.h"
#include "SSystem/SComponent/c_math.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo_rain.h"
#include "d/d_kankyo_wether.h"
#include <cstring>

#if defined(DUSK_TARGET_3DS)
#include "d/d_native_logic.h"
#if defined(__ARM_FEATURE_SIMD32)
#include <arm_acle.h>
#endif

// Native New 3DS (logic.txt kytag12): one particle loop walks up to 2000
// particles per tick. For each it scanned the 10 dark-mist slots and the 30
// point-wind slots and asked twice for Link's form and once for the event
// state. Nothing in the loop changes any of them (it only reads them, plays
// sounds and moves its own particles), so they are read once per tick: the
// non-empty dark-mist slots and the point lights in slot order, and the two
// states. Same tests on the same entries in the same order: same results.
// Verify (kytag12=2) runs the original and compares every particle.
namespace {
struct KytagTick {
    unsigned mode;
    int mistCount;
    DALKMIST_INFLUENCE* mist[10];
    int lightCount;
    WIND_INFLUENCE* light[30];
    BOOL nowWolf;
    BOOL eventRun;
};
KytagTick l_kytag;

void kytagBegin() {
    KytagTick& t = l_kytag;
    t.mode = dNativeLogic::config().kytag12;
    dNativeLogic::census.kytagTicks++;
    dNativeLogic::census.kytagParticles += g_env_light.field_0x1054;
    if (t.mode == dNativeLogic::Off) {
        return;
    }
    t.mistCount = 0;
    for (int j = 0; j < 10; j++) {
        if (g_env_light.dalkmist_influence[j] != NULL) {
            t.mist[t.mistCount++] = g_env_light.dalkmist_influence[j];
        }
    }
    t.lightCount = dKyw_pntlight_collision_list(t.light);
    t.nowWolf = daPy_py_c::checkNowWolf();
    t.eventRun = dComIfGp_event_runCheck();
}

// The dark-mist slots the particle loop walks: the compact list when on, the
// original slots otherwise (verify keeps the original and compares below).
inline DALKMIST_INFLUENCE* const* kytagMistList() {
    return l_kytag.mode == dNativeLogic::On ? l_kytag.mist : g_env_light.dalkmist_influence;
}
inline int kytagMistCount() {
    return l_kytag.mode == dNativeLogic::On ? l_kytag.mistCount : 10;
}

bool kytagMistHit(DALKMIST_INFLUENCE* const* list, int count, const cXyz& pos) {
    for (int j = 0; j < count; j++) {
        if (list[j] != NULL && list[j]->mPos.abs(pos) < list[j]->field_0xc + 100.0f) {
            return true;
        }
    }
    return false;
}

inline void kytagVerifyMist(const cXyz& pos) {
    if (l_kytag.mode != dNativeLogic::Verify) {
        return;
    }
    dNativeLogic::census.kytagChecks++;
    if (kytagMistHit(l_kytag.mist, l_kytag.mistCount, pos) !=
        kytagMistHit(g_env_light.dalkmist_influence, 10, pos))
    {
        dNativeLogic::census.kytagMismatches++;
    }
}

void kytagPntLight(cXyz* pos, cXyz* dir, f32* power) {
    if (l_kytag.mode == dNativeLogic::Off) {
        dKyw_pntlight_collision_get_info(pos, dir, power);
        return;
    }
    dKyw_pntlight_collision_get_info_list(pos, dir, power, l_kytag.light, l_kytag.lightCount);
    if (l_kytag.mode == dNativeLogic::Verify) {
        cXyz originalDir;
        f32 originalPower;
        dKyw_pntlight_collision_get_info(pos, &originalDir, &originalPower);
        dNativeLogic::census.kytagChecks++;
        if (std::memcmp(&originalDir, dir, sizeof(cXyz)) != 0 ||
            std::memcmp(&originalPower, power, sizeof(f32)) != 0)
        {
            dNativeLogic::census.kytagMismatches++;
        }
        *dir = originalDir;
        *power = originalPower;
    }
}

BOOL kytagNowWolf() {
    if (l_kytag.mode != dNativeLogic::On) {
        const BOOL now = daPy_py_c::checkNowWolf();
        if (l_kytag.mode == dNativeLogic::Verify) {
            dNativeLogic::census.kytagChecks++;
            if ((now != 0) != (l_kytag.nowWolf != 0)) {
                dNativeLogic::census.kytagMismatches++;
            }
        }
        return now;
    }
    return l_kytag.nowWolf;
}

BOOL kytagEventRun() {
    if (l_kytag.mode != dNativeLogic::On) {
        const BOOL now = dComIfGp_event_runCheck();
        if (l_kytag.mode == dNativeLogic::Verify) {
            dNativeLogic::census.kytagChecks++;
            if ((now != 0) != (l_kytag.eventRun != 0)) {
                dNativeLogic::census.kytagMismatches++;
            }
        }
        return now;
    }
    return l_kytag.eventRun;
}

// Native New 3DS (logic.txt mistlane): on most ticks nearly every particle of
// _standard and _R00 only sways and falls. Its status is 1, nothing has blown it
// away (field_0x40), it is fully grown (field_0x24), and the player, the lights
// and the dark mists are out of its reach: then all that a loop's body changes
// is its phases, offset, size and height. mistLane takes such particles, in
// order, and leaves every other one to the body. It tests the floats as
// integers, against boxes a little larger than the bodies' distances; the values
// it writes are the bodies' own (Tools/3ds/test_repeated_work.py mist).
// Verify (mistlane=2) takes each run both ways and keeps the bodies' result.

// A float's bits, and the same made to sort as the floats do.
inline u32 floatBits(const f32& i_value) {
    u32 bits;
    std::memcpy(&bits, &i_value, sizeof(bits));
    return bits;
}
inline s32 ordered(const f32& i_value) {
    const s32 bits = floatBits(i_value);
    return bits ^ s32(u32(bits >> 31) >> 1);
}

struct MistRange {
    s32 low;
    u32 span;
    void set(f32 i_low, f32 i_high) {
        low = ordered(i_low);
        span = u32(ordered(i_high)) - u32(low);
    }
    bool has(s32 i_ordered) const { return u32(i_ordered) - u32(low) <= span; }
};

enum MistFall { MIST_STILL, MIST_STRAIGHT, MIST_RANDOM, MIST_COLUMN, MIST_LEFT, MIST_RIGHT };

// The particles below `end` that fall one way. One that could end up below the
// height at which the body sends it back to the top is left to the body.
struct MistPart {
    int end;
    MistFall fall;
    f32 lowest;
};

struct MistSway {
    const u32* step;  // what the phases gain, one word for both
    int each;         // 1: a step for each i & 63; 0: one for each (i >> 4) & 15
    f32 x, y, z, size;
};

struct MistLane {
    unsigned mode;  // for this tick
    EF_EVIL_EFF* effects;
    int count;
    bool grows;  // a growing particle may be taken (_R00)
    const MistPart* parts;
    MistSway sway;
    MistRange height;  // over all the boxes
    int boxCount;
    MistRange box[1 + 10 + 30][3];
    int taken[5];  // of each part
    f32 sine;      // the first sine of the last one taken
};
MistLane l_mist;

constexpr int kMistRun = 16;  // particles taken in one go, all with one (i >> 4) & 15

// field_0x3c gains the low half and field_0x3e the high one: the bodies' float
// sums, which are whole steps for every phase.
struct MistSteps {
    u32 each[64], sixteen[16];
    constexpr MistSteps() : each(), sixteen() {
        for (int i = 0; i < 64; i++) {
            each[i] = u32(((f32)(i & 31) * 6.8f) + 630.0f) | u32(((f32)(i & 51) * 4.8) + 562.0) << 16;
        }
        for (int i = 0; i < 16; i++) {
            sixteen[i] = u32((f32)(i << 4) * 4.8f) | u32((f32)(i << 4) * 3.8) << 16;
        }
    }
};
constexpr MistSteps l_mistSteps;

inline u32 addPhases(u32 i_phases, u32 i_steps) {
#if defined(__ARM_FEATURE_SIMD32)
    return __uadd16(i_phases, i_steps);
#else
    return ((i_phases + i_steps) & 0xFFFF) | ((i_phases + (i_steps & 0xFFFF0000)) & 0xFFFF0000);
#endif
}

DUSK_NOINLINE bool mistNear(const EF_EVIL_EFF* i_effect, s32 i_y) {
    const s32 x = ordered(i_effect->mBasePos.x);
    const s32 z = ordered(i_effect->mBasePos.z);
    for (int i = 0; i < l_mist.boxCount; i++) {
        const MistRange* box = l_mist.box[i];
        if (box[1].has(i_y) && box[0].has(x) && box[2].has(z)) {
            return true;
        }
    }
    return false;
}

// The body's step for a particle that is still growing (_R00).
DUSK_NOINLINE void mistGrow(EF_EVIL_EFF* i_effect) {
    cLib_addCalc(&i_effect->field_0x24, 1.0f, 0.25f, 0.1f, 0.0001f);
}

// How many of the i_num particles from effect_p on come before one that only
// the body can take.
DUSK_NOINLINE int mistResting(EF_EVIL_EFF* effect_p, int i_num, s32 i_lowest) {
    const MistRange height = l_mist.height;
    EF_EVIL_EFF* const first = effect_p;
    for (EF_EVIL_EFF* const end = effect_p + i_num; effect_p != end; effect_p++) {
        const int moved = (effect_p->mStatus ^ 1) | effect_p->field_0x40;
        const s32 y = ordered(effect_p->mBasePos.y);
        const u32 size = floatBits(effect_p->field_0x38);
        const u32 grown = floatBits(effect_p->field_0x24);
        if (moved != 0 || y < i_lowest || size >= 0x460CA000 /* 9000.0f */ || (height.has(y) && mistNear(effect_p, y))) {
            break;
        }
        if (grown != 0x3F800000 /* 1.0f */) {
            if (!l_mist.grows) {
                break;
            }
            mistGrow(effect_p);
        }
    }
    return effect_p - first;
}

// _R00's slanted falls: along the piece of the slope a particle has fallen to.
struct MistSlope {
    f32 below;
    f64 share;  // 1 / the body's divisor: in double the product is the quotient
    f32 slope, offset, rise;
};
const MistSlope l_mistSlopes[2][3] = {
    {{-680.0f, 1.0 / 1000.0, -20.0f, -2250.0f, 0.0f},
     {0.0f, 1.0 / 1000.0, -1160.0f, -3000.0f, 10.0f},
     {0.0f, 1.0 / 1000.0, -200.0f, -3000.0f, 0.0f}},
    {{-380.0f, 1.0 / 1000.0, -20.0f, 2700.0f, 0.0f},
     {200.0f, 1.0 / -800.0, -1060.0f, 3200.0f, 10.0f},
     {0.0f, 1.0 / 1000.0, 200.0f, 3400.0f, 0.0f}},
};

// N particles at a time, so that one's sums fill the others' waits.
template <int N>
inline void mistLower(EF_EVIL_EFF* effect_p, const f32* i_fall, const MistSlope* i_slopes) {
    f32 y[N], x[N];
    const MistSlope* slope[N];
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        y[k] = effect_p[k].mBasePos.y + i_fall[k];
    }
    if (i_slopes != NULL) {
#pragma GCC unroll 4
        for (int k = 0; k < N; k++) {
            slope[k] = &i_slopes[y[k] < i_slopes[0].below ? 0 : y[k] < i_slopes[1].below ? 1 : 2];
            x[k] = (f32)((f64)y[k] * slope[k]->share);
        }
#pragma GCC unroll 4
        for (int k = 0; k < N; k++) {
            effect_p[k].mBasePos.x = x[k] * slope[k]->slope + slope[k]->offset;
            y[k] += slope[k]->rise;
        }
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        effect_p[k].mBasePos.y = y[k];
    }
}

DUSK_NOINLINE void mistFall(EF_EVIL_EFF* effect_p, int i, int i_num, MistFall i_kind) {
    f32 falls[kMistRun];
    const f32* fall = falls;
    switch (i_kind) {
    case MIST_STILL:
        return;
    case MIST_STRAIGHT:
        for (int j = 0; j < i_num; j++) {
            falls[j] = -8.0f;
        }
        break;
    case MIST_RANDOM:
        cM_rndFList(falls, i_num, -5.0f, -10.0f);
        break;
    default:
        // _R00: -((f32)i / 2000.0f * 10.0f + 15.0f)
        for (int j = 0; j < i_num; j += 4) {
#pragma GCC unroll 4
            for (int k = j; k < j + 4; k++) {
                falls[k] = (f32)((f64)(i + k) * (1.0 / 2000.0)) * -10.0f + -15.0f;
            }
        }
        break;
    }

    const MistSlope* slopes = i_kind >= MIST_LEFT ? l_mistSlopes[i_kind - MIST_LEFT] : NULL;
    for (; i_num >= 4; i_num -= 4, effect_p += 4, fall += 4) {
        mistLower<4>(effect_p, fall, slopes);
    }
    for (; i_num > 0; i_num--, effect_p++, fall++) {
        mistLower<1>(effect_p, fall, slopes);
    }
}

// The first sine of the last one is returned.
template <int N>
inline f32 mistSwaySome(EF_EVIL_EFF* effect_p, MistSway& io_sway) {
    const char* sines = (const char*)JMath::sincosTable_.table;
    static_assert(sizeof(JMath::sincosTable_.table) == 0x10000, "a phase without its low bits is its sine's offset");
    f32 first[N], second[N];
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        u32 phases;
        std::memcpy(&phases, &effect_p[k].field_0x3c, sizeof(phases));
        first[k] = *(const f32*)(sines + (phases & 0xFFF8));
        second[k] = *(const f32*)(sines + (phases >> 16 & 0xFFF8));
        phases = addPhases(phases, *io_sway.step);
        io_sway.step += io_sway.each;
        std::memcpy(&effect_p[k].field_0x3c, &phases, sizeof(phases));
        // The next run's records, one after another.
        __builtin_prefetch((const char*)&effect_p[k + kMistRun]);
        __builtin_prefetch((const char*)&effect_p[k + kMistRun] + 32);
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        effect_p[k].mPosition.x = second[k] * io_sway.x;
        effect_p[k].mPosition.y = (first[k] + 1.0f) * io_sway.y;
        effect_p[k].mPosition.z = second[k] * io_sway.z;
        effect_p[k].field_0x38 = (second[k] * 10.0f + 85.0f) * io_sway.size;
    }
    return first[N - 1];
}

DUSK_NOINLINE f32 mistSway(EF_EVIL_EFF* effect_p, int i, int i_num) {
    MistSway sway = l_mist.sway;
    sway.step += sway.each ? i & 63 : (i >> 4) & 15;
    f32 first = 0.0f;
    for (; i_num >= 2; i_num -= 2, effect_p += 2) {
        first = mistSwaySome<2>(effect_p, sway);
    }
    if (i_num > 0) {
        first = mistSwaySome<1>(effect_p, sway);
    }
    return first;
}

// Takes the particles from i on until one is the body's, and returns that one.
int mistTake(int i, int i_end) {
    int part = 0;
    while (i >= l_mist.parts[part].end) {
        part++;
    }
    while (i < i_end) {
        if (i == l_mist.parts[part].end) {
            part++;
        }
        int stop = (i | (kMistRun - 1)) + 1;
        stop = stop < l_mist.parts[part].end ? stop : l_mist.parts[part].end;
        stop = stop < i_end ? stop : i_end;
        EF_EVIL_EFF* effect_p = &l_mist.effects[i];
        const int num = mistResting(effect_p, stop - i, ordered(l_mist.parts[part].lowest));
        if (num != 0) {
            mistFall(effect_p, i, num, l_mist.parts[part].fall);
            l_mist.sine = mistSway(effect_p, i, num);
            l_mist.taken[part] += num;
            dNativeLogic::census.mistTaken += num;
        }
        i += num;
        if (i != stop) {
            break;
        }
    }
    return i;
}

// A box around the base positions whose particle, swaying and having fallen,
// can be within i_side of i_at sideways and between i_low and i_high of it.
void mistBox(const cXyz& i_at, f32 i_side, f32 i_low, f32 i_high, f32 i_fall, f32 i_slide) {
    if (i_side <= 0.0f) {
        return;
    }
    // The margin of 1 covers the rounding of any sum of numbers below this.
    if (!(fabsf(i_at.x) < 1.0e6f && fabsf(i_at.y) < 1.0e6f && fabsf(i_at.z) < 1.0e6f && i_side < 1.0e6f)) {
        l_mist.mode = dNativeLogic::Off;
        return;
    }
    const f32 x = i_side + l_mist.sway.x + i_slide + 1.0f;
    const f32 z = i_side + l_mist.sway.z + 1.0f;
    MistRange* box = l_mist.box[l_mist.boxCount];
    box[0].set(i_at.x - x, i_at.x + x);
    box[1].set(i_at.y + i_low - 2.0f * l_mist.sway.y - 1.0f, i_at.y + i_high + i_fall + 1.0f);
    box[2].set(i_at.z - z, i_at.z + z);

    MistRange& all = l_mist.height;
    const s32 low = box[1].low, high = s32(u32(low) + box[1].span);
    const s32 allHigh = s32(u32(all.low) + all.span);
    if (l_mist.boxCount++ == 0) {
        all = box[1];
    } else {
        all.low = low < all.low ? low : all.low;
        all.span = u32(high > allHigh ? high : allHigh) - u32(all.low);
    }
}

// Verify: the run the bodies go through now, as mistTake left it.
struct MistTrial {
    int first, end;
    u8 effects[kMistRun][sizeof(EF_EVIL_EFF)];
    int rnd[6];
    f32 sine;
    int counted;
};
MistTrial l_mistTrial;

// i_usable: nothing in this tick changes a particle at rest in another way.
void mistBegin(bool i_r00, bool i_usable, bool i_inMN08, int i_room, EF_EVIL_EFF* i_effects, const cXyz& i_player) {
    static const MistPart still[] = {{2000, MIST_STILL, -FLT_MAX}};
    static const MistPart room1[] = {{400, MIST_STRAIGHT, -780.0f + 9.0f}, {800, MIST_STRAIGHT, -780.0f + 9.0f},
                                     {1200, MIST_STRAIGHT, -1200.0f + 9.0f}, {1600, MIST_STRAIGHT, -1200.0f + 9.0f},
                                     {2000, MIST_STILL, -FLT_MAX}};
    static const MistPart room11[] = {{2000, MIST_RANDOM, -500.0f + 16.0f}};
    static const MistPart room0[] = {{500, MIST_COLUMN, -3000.0f + 26.0f}, {1000, MIST_COLUMN, 2951.0f + 26.0f},
                                     {1500, MIST_LEFT, -3800.0f + 26.0f}, {2000, MIST_RIGHT, -3800.0f + 26.0f}};

    MistLane& t = l_mist;
    std::memset(t.taken, 0, sizeof(t.taken));
    l_mistTrial.first = l_mistTrial.end = 0;
    t.mode = i_usable && l_kytag.mode != dNativeLogic::Off ? dNativeLogic::config().mistLane : dNativeLogic::Off;
    if (t.mode == dNativeLogic::Off) {
        return;
    }
    t.effects = i_effects;
    t.count = g_env_light.field_0x1054;
    t.grows = i_r00;
    if (i_r00) {
        t.sway = {l_mistSteps.sixteen, 0, 20.0f, 20.0f, 20.0f, 1.5f};
        t.parts = room0;
    } else {
        t.sway = {l_mistSteps.each, 1, 10.0f, 13.0f, 9.0f, t.count <= 500 ? 1.0f : i_room == 11 ? 1.5f : 0.6f};
        t.parts = i_inMN08 && i_room == 1 ? room1 : i_room == 11 ? room11 : still;
    }
    // The most a particle falls in a tick, and slides along _R00's slopes.
    const f32 fall = i_r00 ? 25.0f : 15.0f;
    const f32 slide = i_r00 ? 60.0f : 0.0f;

    t.boxCount = 0;
    t.height.low = 0x7FFFFFFF;
    t.height.span = 0;
    if (!i_r00) {
        mistBox(i_player, 190.0f, -100.0f, 250.0f, fall, slide);
    }
    for (int i = 0; i < l_kytag.mistCount; i++) {
        const f32 reach = l_kytag.mist[i]->field_0xc + 100.0f;
        mistBox(l_kytag.mist[i]->mPos, reach, -reach, reach, fall, slide);
    }
    for (int i = 0; i < l_kytag.lightCount && !l_kytag.nowWolf; i++) {
        const WIND_INFLUENCE* light = l_kytag.light[i];
        if (light->mStrength > 0.0f) {
            // The bodies ask at 100 below the particle.
            mistBox(light->position, light->mRadius, 100.0f - light->mRadius, 100.0f + light->mRadius, fall, slide);
        }
    }
}

// Takes the run at i, keeps what became of it and puts everything back.
void mistTry(int i, int i_counted) {
    MistTrial& v = l_mistTrial;
    const f32 sine = l_mist.sine;
    u8 before[sizeof(v.effects)];
    int rnd[6];
    const int stop = (i | (kMistRun - 1)) + 1 < l_mist.count ? (i | (kMistRun - 1)) + 1 : l_mist.count;
    const int size = (stop - i) * sizeof(EF_EVIL_EFF);
    void* effects = &l_mist.effects[i];
    std::memcpy(before, effects, size);
    cM_rndState(rnd);
    v.counted = i_counted;
    v.first = i;
    v.end = mistTake(i, stop);
    v.sine = l_mist.sine;
    std::memcpy(v.effects, effects, size);
    cM_rndState(v.rnd);
    std::memcpy(effects, before, size);
    cM_initRnd(rnd[0], rnd[1], rnd[2]);
    l_mist.sine = sine;
    std::memset(l_mist.taken, 0, sizeof(l_mist.taken));
}

// After the body: particle i as the run left it, and what goes on from a run.
void mistCheck(int i, f32 i_sine, int i_counted) {
    const MistTrial& v = l_mistTrial;
    if (i < v.first || i >= v.end) {
        return;
    }
    int rnd[6];
    cM_rndState(rnd);
    dNativeLogic::census.mistChecks++;
    if (std::memcmp(v.effects[i - v.first], &l_mist.effects[i], sizeof(EF_EVIL_EFF)) != 0 || v.counted != i_counted ||
        (i == v.end - 1 &&
         (std::memcmp(v.rnd, rnd, sizeof(rnd)) != 0 || std::memcmp(&v.sine, &i_sine, sizeof(f32)) != 0)))
    {
        dNativeLogic::census.mistMismatches++;
    }
}

inline bool mistMayTake(int i) {
    return l_mist.mode != dNativeLogic::Off && l_mist.effects[i].mStatus == 1 && l_mist.effects[i].field_0x40 == 0;
}

// The next particle for the loop's body, from i on. A particle born later in
// the loop takes its size from the sine of the last one before it.
DUSK_NOINLINE int mistLane(int i, f32 i_sine, int i_counted) {
    l_mist.sine = i_sine;
    if (l_mist.mode != dNativeLogic::Verify) {
        return mistTake(i, l_mist.count);
    }
    if (i >= l_mistTrial.end) {
        mistTry(i, i_counted);
    }
    return i;
}
}  // namespace

#define KY12_BEGIN() kytagBegin()
#define KY12_MIST_LIST() kytagMistList()
#define KY12_MIST_COUNT() kytagMistCount()
#define KY12_VERIFY_MIST(pos) kytagVerifyMist(pos)
#define KY12_PNTLIGHT(pos, dir, power) kytagPntLight(pos, dir, power)
#define KY12_NOW_WOLF() kytagNowWolf()
#define KY12_EVENT_RUN() kytagEventRun()
#define KY12_MIST_BEGIN(r00, usable, inMN08) \
    mistBegin(r00, usable, inMN08, a_this->home.roomNo, temp_r25->mEffect, player->current.pos)
#define KY12_MIST_LANE(i, io_sine, counted) \
    if (mistMayTake(i)) { \
        i = mistLane(i, io_sine, counted); \
        io_sine = l_mist.sine; \
        if (i >= g_env_light.field_0x1054) break; \
    }
// Since the lane moves i, GCC would work a particle's address out at every use.
#define KY12_MIST_HOLD(effect_p) asm("" : "+r"(effect_p))
#define KY12_MIST_CHECK(i, i_sine, counted) \
    if (l_mist.mode == dNativeLogic::Verify) mistCheck(i, i_sine, counted)
#else
#define KY12_BEGIN()
#define KY12_MIST_LIST() g_env_light.dalkmist_influence
#define KY12_MIST_COUNT() 10
#define KY12_VERIFY_MIST(pos)
#define KY12_PNTLIGHT(pos, dir, power) dKyw_pntlight_collision_get_info(pos, dir, power)
#define KY12_NOW_WOLF() daPy_py_c::checkNowWolf()
#define KY12_EVENT_RUN() dComIfGp_event_runCheck()
#define KY12_MIST_BEGIN(r00, usable, inMN08)
#define KY12_MIST_LANE(i, io_sine, counted)
#define KY12_MIST_HOLD(effect_p)
#define KY12_MIST_CHECK(i, i_sine, counted)
#endif

static BOOL d_kytag12_cut_turn_check() {
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    BOOL var_r3 = false;
    if (player != NULL && (player->getCutType() == daPy_py_c::CUT_TYPE_TURN_RIGHT ||
                           player->getCutType() == daPy_py_c::CUT_TYPE_TURN_LEFT ||
                           player->getCutType() == daPy_py_c::CUT_TYPE_LARGE_TURN_LEFT ||
                           player->getCutType() == daPy_py_c::CUT_TYPE_LARGE_TURN_RIGHT))
    {
        var_r3 = true;
    }

    return var_r3;
}

static BOOL d_kytag12_cut_normal_check() {
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    BOOL var_r3 = true;
    if (player != NULL &&
        (player->getCutType() == daPy_py_c::CUT_TYPE_UNK_28 || player->getCutType() == daPy_py_c::CUT_TYPE_GUARD_ATTACK))
    {
        var_r3 = false;
    }

    return var_r3;
}

static int daKytag12_Draw(kytag12_class* param_0) {
    return 1;
}

static void daKytag12_light_swprd_proc(kytag12_class* i_this) {
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);

    if (dComIfGs_getSelectEquipSword() == dItemNo_LIGHT_SWORD_e) {
        if (player->getCutType() != daPy_py_c::CUT_TYPE_NONE) {
            if (i_this->field_0x576 == 0) {
                cXyz sp28(player->current.pos);
                sp28.y -= 100.0f;

                i_this->field_0x576 = 25;

                if (d_kytag12_cut_turn_check()) {
                    dKyw_plight_collision_set(&sp28, 0, player->current.angle.y, 500.0f, 2000.0f,
                                              1.0f, 0.0f, 0.015f);
                } else if (d_kytag12_cut_normal_check()) {
                    dKyw_plight_collision_set(&sp28, 1800, player->current.angle.y, 500.0f, 300.0f,
                                              1.0f, 150.0f, 0.3f);
                }
            } else if (i_this->field_0x576 != 0) {
                i_this->field_0x576--;
            }
        } else {
            i_this->field_0x576 = 0;
        }
    }
}

static int daKytag12_Execute_standard(kytag12_class* i_this) {
    // The stage cannot change during one execute: compared once instead of
    // up to twice per effect (2000 effects) every tick. Same results.
    const bool inMN08 = strcmp(dComIfGp_getStartStageName(), "D_MN08") == 0;
    fopAc_ac_c* a_this = (fopAc_ac_c*)i_this;
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    dKankyo_evil_Packet* temp_r25 = dKy_getEnvlight()->mpEvilPacket;
    cXyz spB8;
    cXyz spC4;

    f32 var_f30;
    f32 var_f25;
    f32 var_f29;
    f32 var_f28;

    #if AVOID_UB
    var_f30 = 0;
    #endif

    int var_r24 = 0;
    int var_r23 = 0;
    int var_r22 = 0;
    int var_r21 = 0;
    int var_r20 = 0;
    int var_r19 = 0;
    int spEC = 0;
    int spE8 = 0;

    if (temp_r25 == NULL) {
        return 1;
    }

    cXyz spD0;
    cXyz spDC;
    cXyz spA8;

    KY12_BEGIN();
    KY12_MIST_BEGIN(false, temp_r25->mEffect[0].field_0x42 == 0, inMN08);
    for (int i = 0; i < g_env_light.field_0x1054; i++) {
        KY12_MIST_LANE(i, var_f30, var_r22 + var_r23 + var_r24);
        EF_EVIL_EFF* effect_p = &temp_r25->mEffect[i];
        KY12_MIST_HOLD(effect_p);
        var_f29 = 1.0f;

        switch (effect_p->mStatus) {
        case 0:
            if (inMN08 && a_this->home.roomNo == 1 &&
                i < 400)
            {
                effect_p->mBasePos.x = cM_rndFX(30.0f) + -5200.0f;
                effect_p->mBasePos.y = cM_rndF(2100.0f) + -700.0f;
                effect_p->mBasePos.z = cM_rndFX(200.0f) + 5400.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            } else if (inMN08 &&
                       a_this->home.roomNo == 1 && i >= 400 && i < 800)
            {
                effect_p->mBasePos.x = cM_rndFX(30.0f) + -2700.0f;
                effect_p->mBasePos.y = cM_rndF(2100.0f) + -700.0f;
                effect_p->mBasePos.z = cM_rndFX(200.0f) + 5400.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            } else if (inMN08 &&
                       a_this->home.roomNo == 1 && i >= 800 && i < 1200)
            {
                effect_p->mBasePos.x = cM_rndFX(30.0f) + -2700.0f;
                effect_p->mBasePos.y = cM_rndF(2100.0f) + -1100.0f;
                effect_p->mBasePos.z = cM_rndFX(200.0f) + 3200.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            } else if (inMN08 &&
                       a_this->home.roomNo == 1 && i >= 1200 && i < 1600)
            {
                effect_p->mBasePos.x = cM_rndFX(30.0f) + -5200.0f;
                effect_p->mBasePos.y = cM_rndF(2100.0f) + -1100.0f;
                effect_p->mBasePos.z = cM_rndFX(200.0f) + 3200.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            } else if (inMN08 &&
                       a_this->home.roomNo == 11)
            {
                effect_p->mBasePos.x = cM_rndFX(1000.0f);
                effect_p->mBasePos.y = cM_rndF(6700.0f) + -500.0f;
                effect_p->mBasePos.z = cM_rndFX(10.0f) + -2828.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            } else {
                f32 temp_f2;
                switch (a_this->home.roomNo) {
                case 2:
                    temp_f2 = -2.3f;
                    var_f28 = -0.5f;
                    var_f25 = 90.0f;
                    break;
                case 4:
                    temp_f2 = -0.7f;
                    var_f28 = -2.0f;
                    var_f25 = 90.0f;
                    break;
                case 5:
                    temp_f2 = -1.0f;
                    var_f28 = -1.0f;
                    var_f25 = 90.0f;
                    break;
                case 7:
                    temp_f2 = -1.1f;
                    var_f28 = 0.0f;
                    var_f25 = 90.0f;
                    break;
                case 8:
                    temp_f2 = 0.0f;
                    var_f28 = -2.3f;
                    var_f25 = 90.0f;
                    break;
                default:
                    temp_f2 = 0.0f;
                    var_f28 = 0.0f;
                    var_f25 = 90.0f;
                    break;
                }

                effect_p->mBasePos.x =
                    a_this->current.pos.x + cM_rndFX((a_this->scale.x + temp_f2) * 100.0f);
                effect_p->mBasePos.y =
                    a_this->current.pos.y + cM_rndF(a_this->scale.y * 100.0f) + var_f25;
                effect_p->mBasePos.z =
                    a_this->current.pos.z + cM_rndFX((a_this->scale.z + var_f28) * 100.0f);

                effect_p->field_0x24 = 1.0f;
                a_this->current.pos.abs(effect_p->mBasePos);
                effect_p->field_0x38 = fabsf(var_f30) * 50.0f + 100.0f;
            }

            effect_p->field_0x2c = 0.0f;
            effect_p->field_0x40 = 0;
            effect_p->field_0x42 = 0;
            effect_p->mStatus++;
            /* fallthrough */
        case 1: {
            var_f30 = cM_ssin(effect_p->field_0x3c);
            effect_p->field_0x3c += (((f32)(i & 31) * 6.8f) + 630.0f);

            f32 temp_f7 = cM_ssin(effect_p->field_0x3e);
            effect_p->field_0x3e += (((f32)(i & 51) * 4.8) + 562.0);

            effect_p->mPosition.x = temp_f7 * 10.0f;
            effect_p->mPosition.y = (var_f30 + 1.0f) * 13.0f;
            effect_p->mPosition.z = temp_f7 * 9.0f;

            if (effect_p->field_0x38 < 9000.0f) {
                if (g_env_light.field_0x1054 <= 500) {
                    effect_p->field_0x38 = temp_f7 * 10.0f + 85.0f;
                } else if (a_this->home.roomNo == 11) {
                    effect_p->field_0x38 = (temp_f7 * 10.0f + 85.0f) * 1.5f;
                } else {
                    effect_p->field_0x38 = (temp_f7 * 10.0f + 85.0f) * 0.6f;
                }
            }
            break;
        }
        case 2:
            spB8 = effect_p->mBasePos + effect_p->mPosition;
            var_f29 = 0.0f;

            spC4.x = cM_rndFX(0.5f);
            spC4.z = cM_rndFX(0.5f);
            spC4.y = 1.0f;

            effect_p->mPosition.x += spC4.x * 25.0f;
            effect_p->mPosition.y += spC4.y * 25.0f;
            effect_p->mPosition.z += spC4.z * 25.0f;

            if (effect_p->field_0x38 > 4.0f) {
                effect_p->field_0x38 -= 4.0f;
            }

            if (effect_p->field_0x24 <= 0.0f) {
                effect_p->mStatus = 1;
            }
            break;
        }

        if (inMN08 && a_this->home.roomNo == 1 &&
            i < 1600)
        {
            effect_p->mBasePos.y += -8.0f;

            if (i >= 800) {
                if (effect_p->mBasePos.y < -1200.0f) {
                    effect_p->mBasePos.y = 900.0f;
                    effect_p->mStatus = 1;
                    effect_p->field_0x24 = 1.0f;
                }
            } else if (effect_p->mBasePos.y < -780.0f) {
                effect_p->mBasePos.y = 1400.0f;
                effect_p->mStatus = 1;
                effect_p->field_0x24 = 1.0f;
            }
        } else if (a_this->home.roomNo == 11) {
            effect_p->mBasePos.y += cM_rndF(-5.0f) + -10.0f;

            if (effect_p->mBasePos.y < -500.0f) {
                effect_p->mBasePos.y = 6200.0f;
                effect_p->mStatus = 1;
                effect_p->field_0x24 = 1.0f;
            }
        }

        KY12_VERIFY_MIST(effect_p->mBasePos);
        DALKMIST_INFLUENCE* const* mistList = KY12_MIST_LIST();
        const int mistCount = KY12_MIST_COUNT();
        for (int j = 0; j < mistCount; j++) {
            if (mistList[j] != NULL &&
                mistList[j]->mPos.abs(effect_p->mBasePos) <
                    mistList[j]->field_0xc + 100.0f)
            {
                if (effect_p->mStatus != 2 && effect_p->field_0x40 == 0 && var_r23 < 1) {
                    cXyz spF4;
                    spF4 = effect_p->mBasePos;

                    mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &spF4, 0, 0);
                    var_r23++;
                }

                effect_p->mStatus = 2;
                effect_p->field_0x40 = 180;
                break;
            }
        }

        spB8 = effect_p->mBasePos + effect_p->mPosition;

        if (player->current.pos.y - 100.0f < spB8.y && player->current.pos.y + 250.0f > spB8.y) {
            spB8.y = player->current.pos.y;

            if (player->current.pos.abs(spB8) < 190.0f && var_f29 > 0.0f &&
                effect_p->field_0x40 == 0)
            {
                var_r22++;
            }
        }

        if (!KY12_NOW_WOLF()) {
            if (effect_p->field_0x38 >= 9000.0f) {
                var_f29 = 0.0f;
            }

            spB8 = effect_p->mBasePos + effect_p->mPosition;
            spB8.y -= 100.0f;

            f32 sp34;
            KY12_PNTLIGHT(&spB8, &spDC, &sp34);

            if (sp34 > 0.2f) {
                if (effect_p->mStatus != 2 && effect_p->field_0x40 == 0 && var_r23 < 1) {
                    cXyz sp100;
                    sp100 = effect_p->mBasePos;

                    mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &sp100, 0, 0);
                    var_r23++;
                }

                effect_p->mStatus = 2;
                effect_p->field_0x40 = 360;
            }

            spB8 = effect_p->mBasePos + effect_p->mPosition;

            if (player->current.pos.y < spB8.y + 100.0f &&
                player->current.pos.y > spB8.y - 200.0f && effect_p->mStatus != 2)
            {
                spB8.y = player->current.pos.y;

                if (player->current.pos.abs(spB8) < 165.0f && var_f29 > 0.0f &&
                    effect_p->field_0x24 >= 0.95f)
                {
                    var_r24++;
                }
            }
        }

        if (var_f29 <= 0.0f || effect_p->field_0x40 == 0) {
            if (var_f29 <= 0.0f) {
                cLib_addCalc(&effect_p->field_0x24, var_f29, 0.25f, 0.07f, 0.0001f);
            } else if (temp_r25->mEffect[0].field_0x42 != 0) {
                cLib_addCalc(&effect_p->field_0x24, 0.04f, 0.5f, 0.5f, 0.1f);
            } else {
                cLib_addCalc(&effect_p->field_0x24, var_f29, 0.1f, 0.01f, 0.001f);
            }
        }

        if (!KY12_EVENT_RUN() && effect_p->field_0x40 != 0) {
            effect_p->field_0x40--;
        }

        if (effect_p->field_0x24 > 0.95f) {
            if (inMN08 && a_this->home.roomNo == 1 &&
                i < 1600)
            {
                if (i < 400) {
                    var_r20++;
                } else if (i >= 400 && i < 800) {
                    var_r19++;
                } else if (i >= 800 && i < 1200) {
                    spEC++;
                } else if (i >= 1200 && i < 1600) {
                    spE8++;
                }
            } else {
                var_r21++;
            }
        }
        KY12_MIST_CHECK(i, var_f30, var_r22 + var_r23 + var_r24);
    }

#if defined(DUSK_TARGET_3DS)
    // Every particle taken is fully grown.
    if (inMN08 && a_this->home.roomNo == 1) {
        var_r20 += l_mist.taken[0];
        var_r19 += l_mist.taken[1];
        spEC += l_mist.taken[2];
        spE8 += l_mist.taken[3];
        var_r21 += l_mist.taken[4];
    } else {
        var_r21 += l_mist.taken[0];
    }
#endif

    if (var_r24 != 0 && i_this->field_0x578 == 0) {
        if (dComIfGp_roomControl_getStayNo() == 11 || dComIfGp_roomControl_getStayNo() == 1) {
            i_this->field_0x578 = 60;
        } else {
            i_this->field_0x578 = 80;
        }
    }

    if (i_this->field_0x578 != 0 && i_this->field_0x578 <= 60) {
        if (!daPy_py_c::checkNowWolf()) {
            temp_r25->mEffect[0].field_0x42 = 45;
        }

        if (player->checkMetamorphose()) {
            i_this->field_0x578 = 0;
        } else {
            player->onForceWolfChange();
        }
    }

    if (i_this->field_0x578 != 0) {
        i_this->field_0x578--;
    }

    if (temp_r25->mEffect[0].field_0x42 != 0) {
        temp_r25->mEffect[0].field_0x42--;
    }

    daKytag12_light_swprd_proc(i_this);

    g_env_light.mEvilInitialized &= 0x7F;

    if (daPy_py_c::checkNowWolf() && var_r22 > 0) {
        g_env_light.mEvilInitialized |= 0x80;
    }

    if (inMN08 && a_this->home.roomNo == 1) {
        f32 temp = (f32)var_r20 / (f32)(g_env_light.field_0x1054 / 5);
        i_this->field_0x57c[0].x = -5200.0f;
        i_this->field_0x57c[0].y = player->current.pos.y;
        i_this->field_0x57c[0].z = 5400.0f;
        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_S, &i_this->field_0x57c[0], temp * 100.0f, 0);

        f32 temp2 = (f32)var_r19 / (f32)(g_env_light.field_0x1054 / 5);
        i_this->field_0x57c[1].x = -2700.0f;
        i_this->field_0x57c[1].y = player->current.pos.y;
        i_this->field_0x57c[1].z = 5400.0f;
        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_S, &i_this->field_0x57c[1], temp2 * 100.0f, 0);

        f32 temp3 = ((f32)spEC / (f32)(g_env_light.field_0x1054 / 5));
        i_this->field_0x57c[2].x = -2700.0f;
        i_this->field_0x57c[2].y = player->current.pos.y;
        i_this->field_0x57c[2].z = 3200.0f;
        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_S, &i_this->field_0x57c[2], temp3 * 100.0f, 0);

        f32 temp4 = ((f32)spE8 / (f32)(g_env_light.field_0x1054 / 5));
        i_this->field_0x57c[3].x = -5200.0f;
        i_this->field_0x57c[3].y = player->current.pos.y;
        i_this->field_0x57c[3].z = 3200.0f;
        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_S, &i_this->field_0x57c[3], temp4 * 100.0f, 0);
    }

    if (a_this->home.roomNo != 11) {
        f32 var_f1_4;
        if (a_this->home.roomNo == 1) {
            var_f1_4 = ((f32)var_r21 / (f32)(g_env_light.field_0x1054 / 5));
        } else {
            var_f1_4 = ((f32)var_r21 / (f32)g_env_light.field_0x1054);
        }

        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FOG_STAY, &a_this->current.pos, var_f1_4 * 100.0f, 0);
    } else {
        f32 temp = ((f32)var_r21 / (f32)g_env_light.field_0x1054);
        i_this->field_0x57c[0].x = 0.0f;
        i_this->field_0x57c[0].y = player->current.pos.y;
        i_this->field_0x57c[0].z = -2828.0f;
        mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_S, &i_this->field_0x57c[0], temp * 100.0f, 0);
    }

    return 1;
}

static int daKytag12_Execute_arrival(kytag12_class* i_this) {
    // The stage cannot change during one execute: compared once instead of
    // up to twice per effect (2000 effects) every tick. Same results.
    const bool inMN08 = strcmp(dComIfGp_getStartStageName(), "D_MN08") == 0;
    fopAc_ac_c* a_this = (fopAc_ac_c*)i_this;
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    dKankyo_evil_Packet* temp_r25 = dKy_getEnvlight()->mpEvilPacket;

    f32 var_f27;
    f32 var_f22;
    f32 var_f21;

    int var_r22 = 0;
    int var_r21 = 0;
    int var_r20 = 0;
    int var_r19 = 0;

    if (temp_r25 == NULL) {
        return 1;
    }

    cXyz sp80;
    cXyz sp8C;

    KY12_BEGIN();
    for (int i = 0; i < g_env_light.field_0x1054; i++) {
        EF_EVIL_EFF* effect_p = &temp_r25->mEffect[i];
        var_f27 = 1.0f;

        var_f22 = cM_ssin(effect_p->field_0x3c);
        effect_p->field_0x3c += ((f32)(i & 240) * 4.8f);

        var_f21 = cM_ssin(effect_p->field_0x3e);
        effect_p->field_0x3e += ((f32)(i & 240) * 3.8);

        if (effect_p->field_0x38 < 9000.0f) {
            if (a_this->home.roomNo == 2) {
                effect_p->field_0x38 = (var_f21 * 10.0f + 85.0f) * 0.8f;
            } else {
                effect_p->field_0x38 = (var_f21 * 10.0f + 85.0f) * 0.6f;
            }
        }

        switch (effect_p->mStatus) {
        case 0: {
            s16 temp_r3 = cM_rndF(0x10000);

            sp80.x = cM_rndFX(cM_ssin(temp_r3) * 1000.0f);
            sp80.y = cM_rndF(100.0f);
            sp80.z = cM_rndFX(cM_scos(temp_r3) * 1000.0f);

            effect_p->mBasePos.x = a_this->current.pos.x + sp80.x;
            effect_p->mBasePos.y = a_this->current.pos.y + sp80.y + 35.0f;
            effect_p->mBasePos.z = a_this->current.pos.z + sp80.z;

            effect_p->field_0x24 = 1.0f;
            effect_p->field_0x38 = fabsf(var_f22) * 50.0f + 100.0f;

            effect_p->field_0x40 = 0;
            effect_p->field_0x42 = 0;
            effect_p->field_0x2c = 0.0f;
            effect_p->mPosition.x = -sp80.x;
            effect_p->mPosition.y = -sp80.y;
            effect_p->mPosition.z = -sp80.z;
            effect_p->mStatus++;
            break;
        }
        case 1: {
            sp80.x = 0.0f;
            sp80.y = effect_p->mPosition.y;
            sp80.z = 0.0f;

            f32 var_f20 = effect_p->mPosition.abs(sp80);
            if (var_f20 >= 20.0f) {
                var_f20 -= 20.0f;
            } else {
                var_f20 = 0.0f;
            }

            cLib_addCalc(&effect_p->mPosition.x, var_f21 * 20.0f, 0.1f, 20.0f, 0.01f);
            cLib_addCalc(&effect_p->mPosition.y,
                         (var_f22 + 1.0f) * 20.0f + (var_f20 / 1000.0f) * 1000.0f, 0.5f, 32.0f,
                         0.01f);
            cLib_addCalc(&effect_p->mPosition.z, var_f21 * 20.0f, 0.1f, 10.0f, 0.01f);
            break;
        }
        case 2:
            effect_p->mPosition.x = var_f21 * 20.0f;
            effect_p->mPosition.y = (var_f22 + 1.0f) * 20.0f;
            effect_p->mPosition.z = var_f21 * 20.0f;

            if (inMN08 && a_this->home.roomNo == 1 &&
                i < 1600)
            {
                effect_p->mBasePos.y += cM_rndF(-4.0f) + -4.0f;

                if (i >= 800) {
                    if (effect_p->mBasePos.y < -1100.0f) {
                        effect_p->mBasePos.y = 900.0f;
                    }
                } else if (effect_p->mBasePos.y < -680.0f) {
                    effect_p->mBasePos.y = 1400.0f;
                }
            }
            break;
        case 3:
            sp80 = effect_p->mBasePos + effect_p->mPosition;
            var_f27 = 0.0f;

            sp8C.x = cM_rndFX(0.5f);
            sp8C.z = cM_rndFX(0.5f);
            sp8C.y = 1.0f;

            effect_p->mPosition.x += sp8C.x * 25.0f;
            effect_p->mPosition.y += sp8C.y * 25.0f;
            effect_p->mPosition.z += sp8C.z * 25.0f;

            if (effect_p->field_0x38 > 4.0f) {
                effect_p->field_0x38 -= 4.0f;
            }

            if (effect_p->field_0x24 <= 0.0f) {
                effect_p->mStatus = 2;
            }
            break;
        }

        KY12_VERIFY_MIST(effect_p->mBasePos);
        DALKMIST_INFLUENCE* const* mistList = KY12_MIST_LIST();
        const int mistCount = KY12_MIST_COUNT();
        for (int j = 0; j < mistCount; j++) {
            if (mistList[j] != NULL &&
                mistList[j]->mPos.abs(effect_p->mBasePos) <
                    mistList[j]->field_0xc + 100.0f)
            {
                if (effect_p->mStatus != 3 && effect_p->field_0x40 == 0 && var_r21 < 1) {
                    sp80 = effect_p->mBasePos;

                    mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &sp80, 0, 0);
                    var_r21++;
                }

                effect_p->mStatus = 3;
                effect_p->field_0x40 = 180;
                break;
            }
        }

        sp80 = effect_p->mBasePos + effect_p->mPosition;

        if (player->current.pos.y - 100.0f < sp80.y && player->current.pos.y + 250.0f > sp80.y) {
            sp80.y = player->current.pos.y;

            if (player->current.pos.abs(sp80) < 190.0f && var_f27 > 0.0f &&
                effect_p->field_0x24 >= 0.95f)
            {
                var_r20++;
            }
        }

        if (!KY12_NOW_WOLF()) {
            if (effect_p->field_0x38 >= 9000.0f) {
                var_f27 = 0.0f;
            }

            sp80 = effect_p->mBasePos + effect_p->mPosition;
            cXyz sp98;
            sp80.y -= 100.0f;

            f32 sp34;
            KY12_PNTLIGHT(&sp80, &sp98, &sp34);

            if (sp34 > 0.2f) {
                if (effect_p->mStatus != 3 && effect_p->field_0x40 == 0 && var_r21 < 1) {
                    cXyz spA4;
                    spA4 = effect_p->mBasePos;

                    mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &spA4, 0, 0);
                    var_r21++;
                }

                effect_p->mStatus = 3;
                effect_p->field_0x40 = 360;
            }

            sp80 = effect_p->mBasePos + effect_p->mPosition;

            if (player->current.pos.y - 100.0f < sp80.y && player->current.pos.y + 250.0f > sp80.y)
            {
                sp80.y = player->current.pos.y;

                if (player->current.pos.abs(sp80) < 40.0f && var_f27 > 0.0f &&
                    effect_p->field_0x24 >= 0.95f && effect_p->mStatus != 3)
                {
                    var_r22++;
                }
            }
        }

        if (var_f27 <= 0.0f || effect_p->field_0x40 == 0) {
            if (var_f27 <= 0.0f) {
                cLib_addCalc(&effect_p->field_0x24, var_f27, 0.25f, 0.07f, 0.0001f);
            } else {
                cLib_addCalc(&effect_p->field_0x24, var_f27, 0.1f, 0.01f, 0.001f);
            }
        }

        if (!KY12_EVENT_RUN() && effect_p->field_0x40 != 0) {
            effect_p->field_0x40--;
        }

        if (effect_p->field_0x24 > 0.95f) {
            var_r19++;
        }
    }

    if (var_r22 != 0) {
        if (dComIfGp_roomControl_getStayNo() == 11) {
            i_this->field_0x578 = 60;
        } else if (i_this->field_0x578 < 40) {
            i_this->field_0x578++;
        }
    } else {
        if (i_this->field_0x578 != 0) {
            i_this->field_0x578--;
        }
    }

    if (i_this->field_0x578 >= 20 && !player->checkMetamorphose()) {
        player->onForceWolfChange();
    }

    daKytag12_light_swprd_proc(i_this);

    g_env_light.mEvilInitialized &= 0x7F;

    if (daPy_py_c::checkNowWolf() && var_r20 > 0) {
        g_env_light.mEvilInitialized |= 0x80;
    }

    f32 temp = ((f32)var_r19 / (f32)g_env_light.field_0x1054);
    mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FOG_STAY, &i_this->current.pos, temp * 100.0f, 0);
    return 1;
}

static int daKytag12_Execute_R00(kytag12_class* i_this) {
    fopAc_ac_c* a_this = (fopAc_ac_c*)i_this;
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    dKankyo_evil_Packet* temp_r25 = dKy_getEnvlight()->mpEvilPacket;

#if AVOID_UB
    f32 var_f26 = 0;
    f32 var_f25 = 0;
#else
    f32 var_f26;
    f32 var_f25;
#endif

    int var_r24 = 0;

    if (temp_r25 == NULL) {
        return 1;
    }

    cXyz sp80;
    cXyz sp8C;
    cXyz sp98;

    KY12_BEGIN();
    KY12_MIST_BEGIN(true,
                    g_env_light.field_0x1054 == 2000 && i_this->field_0x575 != 1 &&
                        !(dComIfGs_getSelectEquipSword() == dItemNo_LIGHT_SWORD_e &&
                          player->getCutType() != daPy_py_c::CUT_TYPE_NONE && d_kytag12_cut_turn_check()),
                    false);
    for (int i = 0; i < g_env_light.field_0x1054; i++) {
#if defined(DUSK_TARGET_3DS)
        // The next particle holds the player here (below), taken or not.
        if (i_this->field_0x575 == 0 && player->current.pos.z < 2700.0f && player->current.pos.z > 2600.0f) {
            player->current.pos.z = 2650.0f;
        }
#endif
        KY12_MIST_LANE(i, var_f26, var_r24);
        EF_EVIL_EFF* effect_p = &temp_r25->mEffect[i];
        KY12_MIST_HOLD(effect_p);
        var_f25 = 1.0f;

        f32 f31;
        switch (effect_p->mStatus) {
        case 0:
            if (i < 500) {
                effect_p->mBasePos.x = a_this->current.pos.x + cM_rndFX(550.0f);
                effect_p->mBasePos.y = cM_rndF(5900.0f) + -3000.0f;
                effect_p->mBasePos.z = a_this->current.pos.z + cM_rndFX(80.0f);

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f26) * 50.0f + 100.0f;
            } else if (i >= 500 && i < 1000) {
                effect_p->mBasePos.x = cM_rndFX(250.0f) + 244.0f;
                effect_p->mBasePos.y = cM_rndF(4100.0f) + 2951.0f;
                effect_p->mBasePos.z = cM_rndFX(50.0f) + 2206.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f26) * 50.0f + 100.0f;
            } else if (i >= 1000 && i < 1500) {
                effect_p->mBasePos.y = cM_rndF(6800.0f) + -3200.0f;
                effect_p->mBasePos.z = cM_rndFX(480.0f) + 5350.0f;

                f31 = (effect_p->mBasePos.y / 1000.0f);
                effect_p->mBasePos.x = f31 * -200.0f + -3000.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f26) * 50.0f + 150.0f;
            } else if (i >= 1500 && i < 2000) {
                effect_p->mBasePos.y = cM_rndF(6800.0f) + -3200.0f;
                effect_p->mBasePos.z = cM_rndFX(510.0f) + 5300.0f;

                f31 = (effect_p->mBasePos.y / 1000.0f);
                effect_p->mBasePos.x = f31 * -200.0f + 3400.0f;

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f26) * 50.0f + 150.0f;
            } else {
                effect_p->mBasePos.x = cM_rndFX(650.0f);
                effect_p->mBasePos.y = cM_rndF(3000.0f);
                effect_p->mBasePos.z = cM_rndFX(100.0f);

                effect_p->field_0x24 = 1.0f;
                effect_p->field_0x38 = fabsf(var_f26) * 50.0f + 100.0f;
            }

            effect_p->field_0x40 = 0;
            effect_p->field_0x2c = 0.0f;
            effect_p->mStatus++;
            /* fallthrough */
        case 1: {
            var_f26 = cM_ssin(effect_p->field_0x3c);
            effect_p->field_0x3c += ((f32)(i & 240) * 4.8f);

            f32 temp_f7 = cM_ssin(effect_p->field_0x3e);
            effect_p->field_0x3e += ((f32)(i & 240) * 3.8);

            effect_p->mPosition.x = temp_f7 * 20.0f;
            effect_p->mPosition.y = (var_f26 + 1.0f) * 20.0f;
            effect_p->mPosition.z = temp_f7 * 20.0f;

            if (effect_p->field_0x38 < 9000.0f) {
                effect_p->field_0x38 = (temp_f7 * 10.0f + 85.0f) * 1.5f;
            }
            break;
        }
        case 2:
            sp80 = effect_p->mBasePos + effect_p->mPosition;
            var_f25 = 0.0f;

            sp8C.x = cM_rndFX(0.5f);
            sp8C.z = cM_rndFX(0.5f);
            sp8C.y = 1.0f;

            effect_p->mPosition.x += sp8C.x * 40.0f;
            effect_p->mPosition.y += sp8C.y * 40.0f;
            effect_p->mPosition.z += sp8C.z * 40.0f;

            if (effect_p->field_0x38 > 4.0f) {
                effect_p->field_0x38 -= 4.0f;
            }

            if (effect_p->field_0x24 <= 0.0f && effect_p->field_0x40 == 0) {
                effect_p->mStatus = 1;
            }
            break;
        }

        effect_p->mBasePos.y -= ((f32)i / (f32)g_env_light.field_0x1054) * 10.0f + 15.0f;

        if (i < 500) {
            if (effect_p->mBasePos.y < -3000.0f) {
                effect_p->mBasePos.y = 2900.0f;
                effect_p->field_0x24 = 0.0f;
                effect_p->mStatus = 1;
            }
        } else if (i >= 500 && i < 1000) {
            if (effect_p->mBasePos.y < 2951.0f) {
                effect_p->mBasePos.y = 7000.0f;
                effect_p->field_0x24 = 0.0f;
                effect_p->mStatus = 1;
            }
        } else if (i >= 1000 && i < 1500) {
            if (effect_p->mBasePos.y < -3800.0f) {
                effect_p->mBasePos.y = 2800.0f;
                effect_p->field_0x24 = 0.0f;
                effect_p->mStatus = 1;
            }

            f31 = (effect_p->mBasePos.y / 1000.0f);
            effect_p->mBasePos.x = f31 * -200.0f + -3000.0f;

            if (effect_p->mBasePos.y < -680.0f) {
                f31 = (effect_p->mBasePos.y / 1000.0f);
                effect_p->mBasePos.x = f31 * -20.0f + -2250.0f;
            } else if (effect_p->mBasePos.y < 0.0f) {
                f31 = (effect_p->mBasePos.y / 1000.0f);
                effect_p->mBasePos.x = f31 * -1160.0f + -3000.0f;
                effect_p->mBasePos.y += 10.0f;
            }
        } else if (i >= 1500 && i < 2000) {
            if (effect_p->mBasePos.y < -3800.0f) {
                effect_p->mBasePos.y = 2800.0f;
                effect_p->field_0x24 = 0.0f;
                effect_p->mStatus = 1;
            }

            f31 = (effect_p->mBasePos.y / 1000.0f);
            effect_p->mBasePos.x = f31 * 200.0f + 3400.0f;

            if (effect_p->mBasePos.y < -380.0f) {
                f31 = (effect_p->mBasePos.y / 1000.0f);
                effect_p->mBasePos.x = f31 * -20.0f + 2700.0f;
            } else if (effect_p->mBasePos.y < 200.0f) {
                f31 = (effect_p->mBasePos.y / -800.0f);
                effect_p->mBasePos.x = f31 * -1060.0f + 3200.0f;
                effect_p->mBasePos.y += 10.0f;
            }
        }

        if (i_this->field_0x575 == 0 && player->current.pos.z < 2700.0f &&
            player->current.pos.z > 2600.0f)
        {
            player->current.pos.z = 2650.0f;
        }

        sp80 = effect_p->mBasePos + effect_p->mPosition;
        sp80.y = player->current.pos.y;

        if (player->current.pos.abs(sp80) < 600.0f &&
            dComIfGs_getSelectEquipSword() == dItemNo_LIGHT_SWORD_e && player->getCutType() != daPy_py_c::CUT_TYPE_NONE &&
            d_kytag12_cut_turn_check())
        {
            i_this->field_0x575 = 1;
        }

        if (i_this->field_0x575 == 1) {
            mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &sp80, 0, 0);
            i_this->field_0x575 = 2;
            effect_p->mStatus = 2;
            effect_p->field_0x40 = 360;
        }

        KY12_VERIFY_MIST(effect_p->mBasePos);
        DALKMIST_INFLUENCE* const* mistList = KY12_MIST_LIST();
        const int mistCount = KY12_MIST_COUNT();
        for (int j = 0; j < mistCount; j++) {
            if (mistList[j] != NULL &&
                mistList[j]->mPos.abs(effect_p->mBasePos) <
                    mistList[j]->field_0xc + 100.0f)
            {
                if (effect_p->mStatus != 2 && effect_p->field_0x40 == 0 && var_r24 < 1) {
                    cXyz spA4;
                    spA4 = effect_p->mBasePos;

                    var_r24++;
                }

                effect_p->mStatus = 2;
                effect_p->field_0x40 = 180;
                break;
            }
        }

        if (!KY12_NOW_WOLF()) {
            if (effect_p->field_0x38 >= 9000.0f) {
                var_f25 = 0.0f;
            }

            sp80 = effect_p->mBasePos + effect_p->mPosition;
            cXyz spB0;
            sp80.y -= 100.0f;

            f32 sp34;
            KY12_PNTLIGHT(&sp80, &spB0, &sp34);

            if (sp34 > 0.2f) {
                if (effect_p->mStatus != 2 && effect_p->field_0x40 == 0 && var_r24 < 1) {
                    cXyz spBC;
                    spBC = effect_p->mBasePos;

                    mDoAud_seStart(Z2SE_OBJ_L8_B_FOG_FLY, &spBC, 0, 0);
                    var_r24++;
                }

                effect_p->mStatus = 2;
                effect_p->field_0x40 = 360;
            }
        }

        if (var_f25 <= 0.0f) {
            cLib_addCalc(&effect_p->field_0x24, var_f25, 0.25f, 0.07f, 0.0001f);
        } else {
            cLib_addCalc(&effect_p->field_0x24, var_f25, 0.25f, 0.1f, 0.0001f);
        }

        if (effect_p->field_0x40 != 0) {
            effect_p->field_0x40--;

            if (effect_p->field_0x40 == 0) {
                i_this->field_0x575 = 0;
            }
        }
        KY12_MIST_CHECK(i, var_f26, var_r24);
    }

    i_this->field_0x578 = 0;

    daKytag12_light_swprd_proc(i_this);

    i_this->field_0x57c[0].y = player->current.pos.y;
    i_this->field_0x57c[1].y = player->current.pos.y;
    i_this->field_0x57c[2].y = player->current.pos.y;
    i_this->field_0x57c[0].x = a_this->current.pos.x;
    i_this->field_0x57c[0].z = a_this->current.pos.z;

    mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_L, &i_this->field_0x57c[0], 100, 0);

    i_this->field_0x57c[1].x = -3000.0f;
    i_this->field_0x57c[1].z = 5350.0f;
    mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_L, &i_this->field_0x57c[1], 100, 0);

    i_this->field_0x57c[2].x = 3400.0f;
    i_this->field_0x57c[2].z = 5300.0f;
    mDoAud_seStartLevel(Z2SE_OBJ_L8_B_FALL_L, &i_this->field_0x57c[2], 100, 0);
    return 1;
}

static int daKytag12_Execute(kytag12_class* i_this) {
    fopAc_ac_c* a_this = (fopAc_ac_c*)i_this;

    if (g_env_light.field_0x1051 != a_this->home.roomNo) {
        return 0;
    }

    switch (a_this->home.roomNo) {
    case 0:
    case 1:
        g_env_light.field_0x1054 = 2000;
        break;
    case 2:
        g_env_light.field_0x1054 = 500;
        break;
    case 11:
    case 0x33:
    case 0x34:
        g_env_light.field_0x1054 = 1000;
        break;
    default:
        g_env_light.field_0x1054 = 500;
        break;
    }

    if (i_this->field_0x574 == 1) {
        daKytag12_Execute_arrival(i_this);
    } else if (i_this->field_0x574 == 2) {
        daKytag12_Execute_R00(i_this);
    } else {
        daKytag12_Execute_standard(i_this);
    }

    return 1;
}

static int daKytag12_IsDelete(kytag12_class* i_this) {
    return 1;
}

static int daKytag12_Delete(kytag12_class* i_this) {
    g_env_light.field_0x1054 = 0;
    return 1;
}

static int daKytag12_Create(fopAc_ac_c* i_this) {
    kytag12_class* a_this = (kytag12_class*)i_this;
    fopAcM_ct(a_this, kytag12_class);

    a_this->field_0x574 = fopAcM_GetParam(i_this);
    a_this->field_0x576 = 0;
    a_this->field_0x578 = 0;
    a_this->field_0x575 = 0;

    g_env_light.field_0x1054 = 0;
    g_env_light.field_0x1051 = i_this->home.roomNo;
    dKyr_evil_init();
    return cPhs_COMPLEATE_e;
}

static DUSK_CONST actor_method_class l_daKytag12_Method = {
    (process_method_func)daKytag12_Create,
    (process_method_func)daKytag12_Delete,
    (process_method_func)daKytag12_Execute,
    (process_method_func)daKytag12_IsDelete,
    (process_method_func)daKytag12_Draw,
};

DUSK_PROFILE actor_process_profile_definition DUSK_CONST g_profile_KYTAG12 = {
    /* Layer ID     */ fpcLy_CURRENT_e,
    /* List ID      */ 7,
    /* List Prio    */ fpcPi_CURRENT_e,
    /* Proc Name    */ fpcNm_KYTAG12_e,
    /* Proc SubMtd  */ &g_fpcLf_Method.base,
    /* Size         */ sizeof(kytag12_class),
    /* Size Other   */ 0,
    /* Parameters   */ 0,
    /* Leaf SubMtd  */ &g_fopAc_Method.base,
    /* Draw Prio    */ fpcDwPi_KYTAG12_e,
    /* Actor SubMtd */ &l_daKytag12_Method,
    /* Status       */ fopAcStts_UNK_0x40000_e | fopAcStts_UNK_0x4000_e,
    /* Group        */ fopAc_ACTOR_e,
    /* Cull Type    */ fopAc_CULLBOX_0_e,
};
