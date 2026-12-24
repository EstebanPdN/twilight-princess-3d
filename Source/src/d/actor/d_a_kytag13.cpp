/**
 * d_a_kytag13.cpp
 * Blowing Snow Tag
 */

#include "d/dolzel_rel.h" // IWYU pragma: keep

#include "d/actor/d_a_kytag13.h"
#include "SSystem/SComponent/c_math.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo_rain.h"
#include "f_op/f_op_camera_mng.h"
#include <cstring>

#if defined(DUSK_TARGET_3DS)
#include "d/d_native_logic.h"

// Native New 3DS (logic.txt snowlane): for every flake, up to 500 on each tick,
// the loop of _standard asks for the stage's name and the room's number, takes the
// roots of two distances and draws four random numbers in four calls. A flake that
// falls or fades, but is not about to start again from the top, always draws those
// four, the first one for nothing, and only they and the flake itself decide what
// becomes of it. snowTake moves such flakes, in order, and leaves every other one
// to the loop's body. The values it writes are the body's own
// (Tools/3ds/test_repeated_work.py snow).
// Verify (snowlane=2) takes each flake both ways and keeps the body's result.
namespace {
struct SnowLane {
    unsigned mode;  // for this tick
    SNOW_EFF* flakes;
    cXyz eye;
    f32 rest, nearRest;  // the height a flake comes to rest at; within 500 of the eye
    s32 high, highSpan;  // heights, sorted as whole numbers, that no flake comes down from in a tick
    int turn;            // the flake the loop's body turns the wind at, or -1
    bool hides;          // room 5 leaves the flakes of one corner without a size
};
SnowLane l_snow;

constexpr int kSnowRun = 8;  // flakes taken in one go

struct SnowRun {
    f32 numbers[kSnowRun][3];
    f32 speed[kSnowRun], fall[kSnowRun];
    const f32* sine[kSnowRun][2];
    cXyz wave[kSnowRun];
};

// A float's bits, and the same made to sort as the floats do.
inline s32 floatBits(const f32& i_value) {
    s32 bits;
    std::memcpy(&bits, &i_value, sizeof(bits));
    return bits;
}
inline s32 ordered(const f32& i_value) {
    const s32 bits = floatBits(i_value);
    return bits ^ s32(u32(bits >> 31) >> 1);
}
inline bool within(s32 i_bits, s32 i_low, s32 i_high) { return u32(i_bits) - u32(i_low) <= u32(i_high) - u32(i_low); }

// Not a new flake, and neither copy fades to the 0.0001 that starts it again on
// this tick: from 2^-12 on a step of cLib_addCalc leaves more.
inline bool snowMayTake(const SNOW_EFF& i_flake) {
    return u8(i_flake.mStatus - 1) <= 1 && within(floatBits(i_flake.mScale), 0x39800000, 0x3F800000) &&
           within(floatBits(i_flake.field_0x30), 0x39800000, 0x3F800000);
}

DUSK_NOINLINE f32 snowBlowFar(f32 i_speed, f32 i_target) {
    cLib_addCalc(&i_speed, i_target, 0.5f, 0.1f, 0.01f);
    return i_speed;
}

// Where the sines and cosines of N flakes' angles are, asked for now and read by a later pass.
template <int N>
inline void snowSineSome(const SNOW_EFF* flake_p, SnowRun& o_run, int j) {
    static_assert(sizeof(JMath::sincosTable_.table) == 0x10000, "an angle without its low bits is its sine's offset");
    s32 angle[N][2];
#pragma GCC unroll 2
    for (int k = 0; k < N; k++) {
        angle[k][0] = s32(flake_p[-k].mPosWaveX);
        angle[k][1] = s32(flake_p[-k].mPosWaveZ);
    }
#pragma GCC unroll 2
    for (int k = 0; k < N; k++) {
#pragma GCC unroll 2
        for (int l = 0; l < 2; l++) {
            const f32* sine = (const f32*)((const char*)JMath::sincosTable_.table + (angle[k][l] & 0xFFF8));
            __builtin_prefetch(sine);
            o_run.sine[j + k][l] = sine;
        }
    }
}

// cLib_addCalc(&speed, speed - change, 0.5f, 0.1f, 0.01f) for N flakes.
template <int N>
inline void snowBlowSome(SNOW_EFF* flake_p, SnowRun& o_run, int j, f32 i_windY) {
    f32 old[N], target[N], step[N], speed[N];
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        old[k] = flake_p[-k].mWindSpeed;
        target[k] = old[k] - 0.08f * (o_run.numbers[j + k][0] - 0.5f) * 2.0f;
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        step[k] = 0.5f * (target[k] - old[k]);
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        speed[k] = old[k] + step[k];
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        const s32 size = floatBits(step[k]) & 0x7FFFFFFF;
        if (size < 0x3C23D70A /* 0.01f */) {
            // The smallest step, though not past the target.
            speed[k] = old[k] + (floatBits(step[k]) < 0 ? -0.01f : 0.01f);
            if (floatBits(step[k]) < 0 ? speed[k] < target[k] : speed[k] > target[k]) {
                speed[k] = target[k];
            }
        } else if (size > 0x3DCCCCCD /* 0.1f */) {
            speed[k] = snowBlowFar(old[k], target[k]);
        }
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        flake_p[-k].mWindSpeed = speed[k];
        o_run.speed[j + k] = speed[k];
        o_run.fall[j + k] = flake_p[-k].mGravity + i_windY * speed[k];
    }
}

// The wave of N flakes, and cLib_addCalc(&angle, angle + number, 0.25f, 1500.0f, 0.001f)
// for both its angles.
template <int N>
inline void snowSwaySome(SNOW_EFF* flake_p, SnowRun& o_run, int j) {
    f32 x[N], z[N], targetX[N], targetZ[N], stepX[N], stepZ[N];
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        x[k] = flake_p[-k].mPosWaveX;
        z[k] = flake_p[-k].mPosWaveZ;
        targetX[k] = x[k] + o_run.numbers[j + k][1] * 3000.0f;
        targetZ[k] = z[k] + o_run.numbers[j + k][2] * 3000.0f;
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        stepX[k] = 0.25f * (targetX[k] - x[k]);
        stepZ[k] = 0.25f * (targetZ[k] - z[k]);
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        const f32 *sineX = o_run.sine[j + k][0], *sineZ = o_run.sine[j + k][1];
        const f32 wave = sineX[0], turn = sineX[1];
        o_run.wave[j + k].x = turn * sineZ[0];
        o_run.wave[j + k].y = wave;
        o_run.wave[j + k].z = turn * sineZ[1];
        flake_p[-k].mPosWaveX = x[k] + stepX[k];
        flake_p[-k].mPosWaveZ = z[k] + stepZ[k];
    }
#pragma GCC unroll 4
    for (int k = 0; k < N; k++) {
        // Nearly always between 2^-9 and 1024, where no limit holds.
        if (!within(floatBits(stepX[k]), 0x3B000000, 0x44800000) || !within(floatBits(stepZ[k]), 0x3B000000, 0x44800000)) {
            flake_p[-k].mPosWaveX = x[k];
            flake_p[-k].mPosWaveZ = z[k];
            cLib_addCalc(&flake_p[-k].mPosWaveX, targetX[k], 0.25f, 1500.0f, 0.001f);
            cLib_addCalc(&flake_p[-k].mPosWaveZ, targetZ[k], 0.25f, 1500.0f, 0.001f);
        }
    }
}

inline void snowFly(cXyz& io_place, const cXyz& i_wind, f32 i_speed, f32 i_fall, f32 i_width, const cXyz& i_wave) {
    cXyz at = io_place;
    at.x += i_wind.x * i_speed;
    at.z += i_wind.z * i_speed;
    at.y += i_fall;
    at.x += i_width * i_wave.x;
    at.y += i_width * i_wave.y;
    at.z += i_width * i_wave.z;
    io_place.x = at.x;
    io_place.y = at.y;
    io_place.z = at.z;
}

// A copy of a flake that has come down to i_rest stays there and fades, as
// cLib_addCalc(&scale, 0.0f, 0.25f, 0.05f, 0.0001f) does from 2^-12 to 1.
inline void snowRest(SNOW_EFF& o_flake, f32& io_height, f32& io_scale, f32 i_rest) {
    if (!(io_height <= i_rest)) {
        io_scale = 0.5f;
        return;
    }
    if (io_height != i_rest) {
        io_height = i_rest;
        o_flake.mStatus = 2;
    }
    f32 step = 0.25f * io_scale;
    if (step > 0.05f) {
        step = 0.05f;
    }
    if (step < 0.0001f) {
        step = 0.0001f;
    }
    io_scale -= step;
}

// A flake that may come down on this tick, or that lies. Returns the wave the next one finds.
DUSK_NOINLINE const cXyz* snowLand(SNOW_EFF& io_flake, const cXyz& i_wind, f32 i_speed, f32 i_fall, const cXyz& i_wave,
                                   const cXyz* i_last) {
    // cXyz::abs against 500, without the root.
    const f32 x = l_snow.eye.x - io_flake.mPosition.x, baseX = l_snow.eye.x - io_flake.mBasePos.x;
    const f32 y = l_snow.eye.y - io_flake.mPosition.y, baseY = l_snow.eye.y - io_flake.mBasePos.y;
    const f32 z = l_snow.eye.z - io_flake.mPosition.z, baseZ = l_snow.eye.z - io_flake.mBasePos.z;
    const f32 away = y * y + x * x + z * z, baseAway = baseY * baseY + baseX * baseX + baseZ * baseZ;
    const f32 rest = u32(floatBits(away)) < 0x48742400 /* 250000.0f */ ? l_snow.nearRest : l_snow.rest;
    const f32 baseRest = u32(floatBits(baseAway)) < 0x48742400 ? l_snow.nearRest : l_snow.rest;
    if (io_flake.mPosition.y > rest) {
        i_last = &i_wave;
        snowFly(io_flake.mPosition, i_wind, i_speed, i_fall, 3.7f, i_wave);
    }
    if (io_flake.mBasePos.y > baseRest) {
        snowFly(io_flake.mBasePos, i_wind, i_speed, i_fall, 3.0f, *i_last);
    }
    snowRest(io_flake, io_flake.mPosition.y, io_flake.mScale, rest);
    snowRest(io_flake, io_flake.mBasePos.y, io_flake.field_0x30, baseRest);
    return i_last;
}

DUSK_NOINLINE void snowMove(SNOW_EFF* flake_p, SnowRun& i_run, int i_num, const cXyz& i_wind, cXyz& io_wave) {
    const cXyz* last = &io_wave;
    const cXyz wind = i_wind;
    const s32 low = l_snow.high, span = l_snow.highSpan;
    for (int j = 0; j < i_num; j++, flake_p--) {
        SNOW_EFF& e = *flake_p;
        const f32 speed = i_run.speed[j], fall = i_run.fall[j];
        const cXyz& wave = i_run.wave[j];
        // Far above both heights and slow enough: neither copy comes down.
        if (u32(ordered(e.mPosition.y)) - u32(low) > u32(span) || u32(ordered(e.mBasePos.y)) - u32(low) > u32(span) ||
            (floatBits(fall) & 0x7FFFFFFF) > 0x41C00000 /* 24.0f */)
        {
            last = snowLand(e, wind, speed, fall, wave, last);
            continue;
        }
        snowFly(e.mPosition, wind, speed, fall, 3.7f, wave);
        snowFly(e.mBasePos, wind, speed, fall, 3.0f, wave);
        e.mScale = 0.5f;
        e.field_0x30 = 0.5f;
        last = &wave;
    }
    io_wave.set(last->x, last->y, last->z);
}

// Room 5's corner, as the end of the loop's body has it.
DUSK_NOINLINE void snowHide(SNOW_EFF* flake_p, int i_num) {
    for (const SNOW_EFF* const end = flake_p - i_num; flake_p != end; flake_p--) {
        if (flake_p->mBasePos.z > -5560.0f && flake_p->mBasePos.y < 925.0f) {
            flake_p->field_0x30 = 0.0f;
        }
        if (flake_p->mPosition.z > -5560.0f && flake_p->mPosition.y < 925.0f) {
            flake_p->mScale = 0.0f;
        }
    }
}

DUSK_NOINLINE void snowSine(const SNOW_EFF* flake_p, SnowRun& o_run, int i_num) {
    int j = 0;
    for (; j + 2 <= i_num; j += 2) {
        snowSineSome<2>(flake_p - j, o_run, j);
    }
    if (j < i_num) {
        snowSineSome<1>(flake_p - j, o_run, j);
    }
}

DUSK_NOINLINE void snowBlow(SNOW_EFF* flake_p, SnowRun& o_run, int i_num, f32 i_windY) {
    int j = 0;
    for (; j + 4 <= i_num; j += 4) {
        snowBlowSome<4>(flake_p - j, o_run, j, i_windY);
    }
    for (; j < i_num; j++) {
        snowBlowSome<1>(flake_p - j, o_run, j, i_windY);
    }
}

DUSK_NOINLINE void snowSway(SNOW_EFF* flake_p, SnowRun& o_run, int i_num) {
    int j = 0;
    for (; j + 2 <= i_num; j += 2) {
        snowSwaySome<2>(flake_p - j, o_run, j);
    }
    if (j < i_num) {
        snowSwaySome<1>(flake_p - j, o_run, j);
    }
}

// Takes the flakes from i down to i_last until one is the body's, and returns that one.
int snowTake(int i, int i_last, const cXyz& i_wind, cXyz& io_wave) {
    const int first = i;
    alignas(SnowRun) u8 buffer[sizeof(SnowRun)];  // no constructor
    SnowRun& run = *reinterpret_cast<SnowRun*>(buffer);
    while (i >= i_last) {
        SNOW_EFF* flake_p = &l_snow.flakes[i];
        const int most = i - i_last + 1 < kSnowRun ? i - i_last + 1 : kSnowRun;
        int num = 0;
        while (num < most && snowMayTake(flake_p[-num])) {
            num++;
        }
        if (num != 0) {
            cM_rndFours(run.numbers, num, flake_p - kSnowRun, -int(sizeof(SNOW_EFF)));
            snowSine(flake_p, run, num);
            snowBlow(flake_p, run, num, i_wind.y);
            snowSway(flake_p, run, num);
            snowMove(flake_p, run, num, i_wind, io_wave);
            if (l_snow.hides) {
                snowHide(flake_p, num);
            }
            i -= num;
        }
        if (num != most) {
            break;
        }
    }
    dNativeLogic::census.snowTaken += first - i;
    return i;
}

// Verify: the flake the body goes through now, as snowTake left it.
struct SnowTrial {
    int flake;
    u8 left[sizeof(SNOW_EFF)];
    cXyz wave;
    int rnd[6];
};
SnowTrial l_snowTrial;

void snowBegin(const kytag13_class* i_this, SNOW_EFF* i_flakes, const cXyz& i_eye, f32 i_nearRest) {
    SnowLane& t = l_snow;
    const int room = dComIfGp_roomControl_getStayNo();
    t.mode = dNativeLogic::config().snowLane;
    t.flakes = i_flakes;
    t.eye = i_eye;
    t.nearRest = i_nearRest;
    t.rest = room == 0 || room == 3 ? -22.0f : room == 6 ? 950.0f : room == 9 ? -50.0f : room == 13 ? 0.0f :
             i_this->actor.current.pos.y;
    const f32 high = (t.rest > t.nearRest ? t.rest : t.nearRest) + 32.0f;
    const bool usual = fabsf(high) < 1.0e5f;
    t.high = usual ? ordered(high) : 0x7FFFFFFF;
    t.highSpan = usual ? ordered(1.0e6f) - t.high : 0;
    t.turn = room == 0 && strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0 ? 100 : -1;
    t.hides = room == 5;
    l_snowTrial.flake = -1;
    dNativeLogic::census.snowFlakes += i_this->field_0x57e > i_this->field_0x57c ? i_this->field_0x57e - i_this->field_0x57c : 0;
}

// The next flake for the loop's body, from i down.
DUSK_NOINLINE int snowLane(int i, int i_last, const cXyz& i_wind, cXyz& io_wave) {
    const int last = i >= l_snow.turn && i_last <= l_snow.turn ? l_snow.turn + 1 : i_last;
    if (l_snow.mode != dNativeLogic::Verify) {
        return snowTake(i, last, i_wind, io_wave);
    }
    SnowTrial& v = l_snowTrial;
    SNOW_EFF* flake_p = &l_snow.flakes[i];
    u8 before[sizeof(SNOW_EFF)];
    int rnd[6];
    const cXyz wave = io_wave;
    std::memcpy(before, (const void*)flake_p, sizeof(before));
    cM_rndState(rnd);
    v.flake = i >= last && snowTake(i, i, i_wind, io_wave) != i ? i : -1;
    v.wave = io_wave;
    std::memcpy(v.left, (const void*)flake_p, sizeof(v.left));
    cM_rndState(v.rnd);
    std::memcpy((void*)flake_p, before, sizeof(before));
    cM_initRnd(rnd[0], rnd[1], rnd[2]);
    io_wave = wave;
    return i;
}

// After the body: flake i as the lane left it, and what goes on from it.
void snowCheck(int i, const cXyz& i_wave) {
    const SnowTrial& v = l_snowTrial;
    if (i != v.flake) {
        return;
    }
    int rnd[6];
    cM_rndState(rnd);
    dNativeLogic::census.snowChecks++;
    if (std::memcmp(v.left, (const void*)&l_snow.flakes[i], sizeof(v.left)) != 0 || std::memcmp(v.rnd, rnd, sizeof(rnd)) != 0 ||
        std::memcmp(&v.wave, &i_wave, sizeof(cXyz)) != 0)
    {
        dNativeLogic::census.snowMismatches++;
    }
}
}  // namespace

#define KY13_SNOW_BEGIN(nearRest) snowBegin(i_this, snow_packet->mSnowEff, camera->view.lookat.eye, nearRest)
#define KY13_SNOW_LANE(i, wind, wave) \
    if (l_snow.mode != dNativeLogic::Off) { \
        i = snowLane(i, i_this->field_0x57c, wind, wave); \
        if (i < i_this->field_0x57c) break; \
    }
#define KY13_SNOW_CHECK(i, wave) \
    if (l_snow.mode == dNativeLogic::Verify) snowCheck(i, wave)
#else
#define KY13_SNOW_BEGIN(nearRest)
#define KY13_SNOW_LANE(i, wind, wave)
#define KY13_SNOW_CHECK(i, wave)
#endif

static int daKytag13_Draw(kytag13_class* i_this) {
    return 1;
}

static void vectle_calc(DOUBLE_POS* pos, cXyz* out) {
    f64 len = sqrt(pos->x * pos->x + pos->y * pos->y + pos->z * pos->z);
    if (0.0 != len) {
        out->x = pos->x / len;
        out->y = pos->y / len;
        out->z = pos->z / len;
    } else {
        out->x = 0.0f;
        out->y = 0.0f;
        out->z = 0.0f;
    }
}

static int daKytag13_Execute_standard(kytag13_class* i_this) {
    fopAc_ac_c* a_this = (fopAc_ac_c*)&i_this->actor;
    dKankyo_snow_Packet* snow_packet = g_env_light.mpSnowPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);
    DOUBLE_POS sp88;
    cXyz spec;
    cXyz spf8;
    cXyz sp104;
    cXyz sp110;
    cXyz sp11c;
    cXyz sp64 = dKyw_get_wind_vecpow();
    cXyz sp134, sp140, sp14c, sp158;
    dBgS_ObjGndChk_All gnd_chk;
    cXyz sp164;
    f32 zero = 0.0f;

    if (snow_packet == NULL) {
        return 1;
    }

    sp164 = player->current.pos;
    sp164.y += 100.0f;
    gnd_chk.SetPos(&sp164);

    f32 temp_f30 = dComIfG_Bgsp().GroundCross(&gnd_chk);
    temp_f30 += 5.0f;
    f32 var_f29;
    f32 var_f28;

    f32 temp_f27 = a_this->current.pos.y;

    if (i_this->field_0x57a != 0xFF) {
        if (!dComIfGs_isSwitch(i_this->field_0x57a, dComIfGp_roomControl_getStayNo())) {
            g_env_light.field_0xe90 = 0;
        }
    }

    snow_packet->field_0x6d74 = camera->view.lookat.eye;
    sp110.x = sp110.y = sp110.z = 0.0f;

    cXyz* temp_r27 = dKyw_get_wind_vec();
    f32 temp_f31 = dKyw_get_wind_pow();

    sp14c.x = 0.0f;
    sp14c.y = 1000.0f * a_this->scale.y;
    sp14c.z = 0.0f;

    mDoMtx_stack_c::transS(a_this->current.pos.x, a_this->current.pos.y, a_this->current.pos.z);
    mDoMtx_stack_c::ZrotM((s16)a_this->current.angle.z);
    mDoMtx_stack_c::YrotM((s16)a_this->current.angle.y);
    mDoMtx_stack_c::XrotM((s16)a_this->current.angle.x);
    mDoMtx_stack_c::multVec(&sp14c, &sp158);
    sp11c = *temp_r27;

    dKyr_get_vectle_calc(&sp158, &a_this->current.pos, &sp64);

    cXyz sp170;
    sp88.x = camera->view.lookat.center.x - camera->view.lookat.eye.x;
    sp88.y = 0.0;
    sp88.z = camera->view.lookat.center.z - camera->view.lookat.eye.z;
    vectle_calc(&sp88, &sp170);

    snow_packet->field_0x6d84 = cM3d_VectorProduct2d(0.0f, 0.0f, -sp11c.x, -sp11c.z, sp170.x, sp170.z);

    f32 tmp = fabsf((sp11c.x * sp170.x) + (sp11c.z * sp170.z));
    snow_packet->field_0x6d80 = (1.0f - tmp) * temp_f31 * (1.0f - fabsf(0.3f + sp11c.y));
    snow_packet->field_0x6d80 *= fabsf(snow_packet->field_0x6d84);

#if AVOID_UB
    // A flake whose first copy lies on the floor while its second still falls
    // moves by a wave nobody computed: the original finds the last flake's in
    // its stack, a compiled register here held any number, and the flake (with
    // the whole group it is drawn in) left the room for good.
    cXyz wave(0.0f, 0.0f, 0.0f);
#endif
    KY13_SNOW_BEGIN(temp_f30);
    for (int i = i_this->field_0x57e - 1; i >= i_this->field_0x57c; i--) {
        KY13_SNOW_LANE(i, sp64, wave);
        if (strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0 &&
            dComIfGp_roomControl_getStayNo() == 0 && i == 100)
        {
            sp64.x = -0.0f;
            sp64.y = -0.3f;
            sp64.z = -0.4f;
        }

        f32 temp_f28 = -(0.2f + cM_rndF(1.0f));

        switch (snow_packet->mSnowEff[i].mStatus) {
        case 0:
            snow_packet->mSnowEff[i].mWindSpeed = (4.0f * i_this->mSpeed) + cM_rndF(6.0f);
            snow_packet->mSnowEff[i].mGravity = temp_f28;
            snow_packet->mSnowEff[i].mTimer = 0;
            snow_packet->mSnowEff[i].mPosition.x = sp158.x + cM_rndFX(500.0f * a_this->scale.x);
            snow_packet->mSnowEff[i].mPosition.y = sp158.y - cM_rndF(1000.0f * a_this->scale.y);
            snow_packet->mSnowEff[i].mPosition.z = sp158.z + cM_rndFX(500.0f * a_this->scale.z);
            snow_packet->mSnowEff[i].mBasePos.x = sp158.x + cM_rndFX(500.0f * a_this->scale.x);
            snow_packet->mSnowEff[i].mBasePos.y = sp158.y - cM_rndF(1000.0f * a_this->scale.y);
            snow_packet->mSnowEff[i].mBasePos.z = sp158.z + cM_rndFX(500.0f * a_this->scale.z);
            snow_packet->mSnowEff[i].mScale = 1.0f;
            snow_packet->mSnowEff[i].field_0x30 = 1.0f;
            snow_packet->mSnowEff[i].mPosWaveX = cM_rndF(65536.0f);
            snow_packet->mSnowEff[i].mPosWaveZ = cM_rndF(65536.0f);
            snow_packet->mSnowEff[i].mStatus = 1;

            if (strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0 &&
                dComIfGp_roomControl_getStayNo() == 0)
            {
                if (i < 25) {
                    snow_packet->mSnowEff[i].mBasePos.x = 1680.0f + cM_rndFX(200.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mBasePos.y = 1630.0f - cM_rndF(1630.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mBasePos.z = 4280.0f + cM_rndFX(100.0f * a_this->scale.z);
                } else if (i < 50) {
                    snow_packet->mSnowEff[i].mBasePos.x = -1680.0f + cM_rndFX(200.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mBasePos.y = 1630.0f - cM_rndF(1630.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mBasePos.z = 4280.0f + cM_rndFX(100.0f * a_this->scale.z);
                } else if (i < 75) {
                    snow_packet->mSnowEff[i].mBasePos.x = cM_rndFX(500.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mBasePos.y = 1680.0f - cM_rndF(1680.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mBasePos.z = 5000.0f + cM_rndFX(100.0f * a_this->scale.z);
                } else if (i < 100) {
                    snow_packet->mSnowEff[i].mBasePos.x = cM_rndFX(500.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mBasePos.y = 750.0f - cM_rndF(750.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mBasePos.z = 7110.0f + cM_rndFX(100.0f * a_this->scale.z);
                }
            }
            break;
        case 1:
        case 2:
            var_f28 = temp_f27;
            var_f29 = temp_f27;

            if (dComIfGp_roomControl_getStayNo() == 0) {
                var_f28 = -22.0f;
                var_f29 = -22.0f;
            } else if (dComIfGp_roomControl_getStayNo() == 6) {
                var_f28 = 950.0f;
                var_f29 = 950.0f;
            } else if (dComIfGp_roomControl_getStayNo() == 3) {
                var_f28 = -22.0f;
                var_f29 = -22.0f;
            } else if (dComIfGp_roomControl_getStayNo() == 9) {
                var_f28 = -50.0f;
                var_f29 = -50.0f;
            } else if (dComIfGp_roomControl_getStayNo() == 13) {
                var_f28 = 0.0f;
                var_f29 = 0.0f;
            }

            if (camera->view.lookat.eye.abs(snow_packet->mSnowEff[i].mPosition) < 500.0f) {
                var_f28 = temp_f30;
            }

            if (camera->view.lookat.eye.abs(snow_packet->mSnowEff[i].mBasePos) < 500.0f) {
                var_f29 = temp_f30;
            }

            cLib_addCalc(&snow_packet->mSnowEff[i].mWindSpeed,
                         snow_packet->mSnowEff[i].mWindSpeed - cM_rndFX(0.08f), 0.5f, 0.1f, 0.01f);

#if AVOID_UB
            cXyz& sp1C = wave;
#else
            cXyz sp1C;
#endif
            if (snow_packet->mSnowEff[i].mPosition.y > var_f28) {
                s16 temp_r4_2 = snow_packet->mSnowEff[i].mPosWaveX;
                s16 temp_r5_2 = snow_packet->mSnowEff[i].mPosWaveZ;

                sp1C.x = cM_scos(temp_r4_2) * cM_ssin(temp_r5_2);
                sp1C.y = cM_ssin(temp_r4_2);
                sp1C.z = cM_scos(temp_r4_2) * cM_scos(temp_r5_2);

                snow_packet->mSnowEff[i].mPosition.x += (sp64.x * snow_packet->mSnowEff[i].mWindSpeed);
                snow_packet->mSnowEff[i].mPosition.z += (sp64.z * snow_packet->mSnowEff[i].mWindSpeed);
                snow_packet->mSnowEff[i].mPosition.y += (snow_packet->mSnowEff[i].mGravity + (sp64.y * snow_packet->mSnowEff[i].mWindSpeed));

                snow_packet->mSnowEff[i].mPosition.x += (3.7f * sp1C.x);
                snow_packet->mSnowEff[i].mPosition.y += (3.7f * sp1C.y);
                snow_packet->mSnowEff[i].mPosition.z += (3.7f * sp1C.z);
            }

            if (snow_packet->mSnowEff[i].mBasePos.y > var_f29) {
                snow_packet->mSnowEff[i].mBasePos.x += (sp64.x * snow_packet->mSnowEff[i].mWindSpeed);
                snow_packet->mSnowEff[i].mBasePos.z += (sp64.z * snow_packet->mSnowEff[i].mWindSpeed);
                snow_packet->mSnowEff[i].mBasePos.y += (snow_packet->mSnowEff[i].mGravity + (sp64.y * snow_packet->mSnowEff[i].mWindSpeed));

                snow_packet->mSnowEff[i].mBasePos.x += (3.0f * sp1C.x);
                snow_packet->mSnowEff[i].mBasePos.y += (3.0f * sp1C.y);
                snow_packet->mSnowEff[i].mBasePos.z += (3.0f * sp1C.z);
            }

            cLib_addCalc(&snow_packet->mSnowEff[i].mPosWaveX,
                         snow_packet->mSnowEff[i].mPosWaveX + cM_rndF(3000.0f), 0.25f, 1500.0f, 0.001f);
            cLib_addCalc(&snow_packet->mSnowEff[i].mPosWaveZ,
                         snow_packet->mSnowEff[i].mPosWaveZ + cM_rndF(3000.0f), 0.25f, 1500.0f, 0.001f);

            sp134.y = snow_packet->mSnowEff[i].mPosition.y;
            if (sp134.y < var_f28) {
                snow_packet->mSnowEff[i].mPosition.y = var_f28;
                snow_packet->mSnowEff[i].mStatus = 2;
            }

            sp134.y = snow_packet->mSnowEff[i].mBasePos.y;
            if (sp134.y < var_f29) {
                snow_packet->mSnowEff[i].mBasePos.y = var_f29;
                snow_packet->mSnowEff[i].mStatus = 2;
            }

            if (snow_packet->mSnowEff[i].mPosition.y == var_f28) {
                cLib_addCalc(&snow_packet->mSnowEff[i].mScale, 0.0f, 0.25f, 0.05f, 0.0001f);

                if (snow_packet->mSnowEff[i].mScale <= 0.0001f) {
                    snow_packet->mSnowEff[i].mPosition.x = sp158.x + cM_rndFX(500.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mPosition.y = sp158.y - cM_rndF(10.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mPosition.z = sp158.z + cM_rndFX(500.0f * a_this->scale.z);
                    snow_packet->mSnowEff[i].mStatus = 1;
                }
            } else {
                snow_packet->mSnowEff[i].mScale = (f32)0.5f;
            }

            if (snow_packet->mSnowEff[i].mBasePos.y == var_f29) {
                cLib_addCalc(&snow_packet->mSnowEff[i].field_0x30, 0.0f, 0.25f, 0.05f, 0.0001f);

                if (snow_packet->mSnowEff[i].field_0x30 <= 0.0001f) {
                    snow_packet->mSnowEff[i].mBasePos.x = sp158.x + cM_rndFX(500.0f * a_this->scale.x);
                    snow_packet->mSnowEff[i].mBasePos.y = sp158.y - cM_rndF(10.0f * a_this->scale.y);
                    snow_packet->mSnowEff[i].mBasePos.z = sp158.z + cM_rndFX(500.0f * a_this->scale.z);

                    if (
                        strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0 &&
                        dComIfGp_roomControl_getStayNo() == 0
                    ) {
                        if (i < 20) {
                            snow_packet->mSnowEff[i].mBasePos.x = 1680.0f + cM_rndFX(200.0f * a_this->scale.x);
                            snow_packet->mSnowEff[i].mBasePos.y = 1630.0f - cM_rndF(10.0f * a_this->scale.y);
                            snow_packet->mSnowEff[i].mBasePos.z = 4280.0f + cM_rndFX(200.0f * a_this->scale.z);
                        } else if (i < 50) {
                            snow_packet->mSnowEff[i].mBasePos.x = -1680.0f + cM_rndFX(200.0f * a_this->scale.x);
                            snow_packet->mSnowEff[i].mBasePos.y = 1630.0f - cM_rndF(10.0f * a_this->scale.y);
                            snow_packet->mSnowEff[i].mBasePos.z = 4280.0f + cM_rndFX(100.0f * a_this->scale.z);
                        } else if (i < 75) {
                            snow_packet->mSnowEff[i].mBasePos.x = cM_rndFX(500.0f * a_this->scale.x);
                            snow_packet->mSnowEff[i].mBasePos.y = 1680.0f - cM_rndF(10.0f * a_this->scale.y);
                            snow_packet->mSnowEff[i].mBasePos.z = 5000.0f + cM_rndFX(100.0f * a_this->scale.z);
                        } else if (i < 100) {
                            snow_packet->mSnowEff[i].mBasePos.x = cM_rndFX(500.0f * a_this->scale.x);
                            snow_packet->mSnowEff[i].mBasePos.y = 750.0f - cM_rndF(10.0f * a_this->scale.y);
                            snow_packet->mSnowEff[i].mBasePos.z = 7110.0f + cM_rndFX(100.0f * a_this->scale.z);
                        }
                    }

                    snow_packet->mSnowEff[i].mStatus = 1;
                }
            } else {
                snow_packet->mSnowEff[i].field_0x30 = 0.5f;
            }
        }

        if (dComIfGp_roomControl_getStayNo() == 5) {
            if (
                snow_packet->mSnowEff[i].mBasePos.z > -5560.0f &&
                snow_packet->mSnowEff[i].mBasePos.y < 925.0f
            ) {
                snow_packet->mSnowEff[i].field_0x30 = 0.0f;
            }

            if (
                snow_packet->mSnowEff[i].mPosition.z > -5560.0f &&
                snow_packet->mSnowEff[i].mPosition.y < 925.0f
            ) {
                snow_packet->mSnowEff[i].mScale = 0.0f;
            }
        }
        KY13_SNOW_CHECK(i, wave);
    }

    return 1;
}

static int daKytag13_Execute(kytag13_class* i_this) {
    fopAc_ac_c* a_this = (fopAc_ac_c*)&i_this->actor;
    if (a_this->home.roomNo == dComIfGp_roomControl_getStayNo()) {
        daKytag13_Execute_standard(i_this);
    }

    return 1;
}

static int daKytag13_IsDelete(kytag13_class* i_this) {
    return 1;
}

static int daKytag13_Delete(kytag13_class* i_this) {
    return 1;
}

static int daKytag13_Create(fopAc_ac_c* i_this) {
    kytag13_class* a_this = (kytag13_class*)i_this;
    fopAcM_ct(i_this, kytag13_class);

    if (i_this->home.roomNo != dComIfGp_roomControl_getStayNo()) {
        return 0;
    }

    a_this->mMax = fopAcM_GetParam(i_this) & 0xFF;
    if (a_this->mMax > 7) {
        a_this->mMax = 7;
    }

    a_this->mMax *= 71;
    if (a_this->mMax > 500) {
        a_this->mMax = 500;
    }

    g_env_light.field_0xe90 = a_this->mMax / 10;

    if (g_env_light.mSnowInitialized) {
        g_env_light.mSnowCount = 0;

        if (g_env_light.mpSnowPacket != NULL) {
            g_env_light.mpSnowPacket->field_0x6d88 = 0;

            for (int i = 0; i < 500; i++) {
                g_env_light.mpSnowPacket->mSnowEff[i].mStatus = 0;
            }
        }
    }

    a_this->mSpeed = ((fopAcM_GetParam(i_this) >> 8) & 0xFF) / 255.0f;
    a_this->field_0x57a = fopAcM_GetParam(i_this) >> 0x10;
    a_this->field_0x57c = 0;
    a_this->field_0x57e = g_env_light.field_0xe90 * 10;

    if (i_this->home.roomNo == 9) {
        u8 prm = (fopAcM_GetParam(i_this) >> 0x1C);
        a_this->field_0x57c = prm * 125;
        a_this->field_0x57e = (prm + 1) * 125;

        if (g_env_light.field_0xe90 * 10 < a_this->field_0x57e) {
            g_env_light.field_0xe90 = a_this->field_0x57e / 10;
        }
    } else if (i_this->home.roomNo == 7) {
        u8 prm = (fopAcM_GetParam(i_this) >> 0x1C);
        a_this->field_0x57c = prm * 250;
        a_this->field_0x57e = (prm + 1) * 250;

        if (g_env_light.field_0xe90 * 10 < a_this->field_0x57e) {
            g_env_light.field_0xe90 = a_this->field_0x57e / 10;
        }
    } else if (i_this->home.roomNo == 13) {
        u8 prm = (fopAcM_GetParam(i_this) >> 0x1C);
        a_this->field_0x57c = prm * 71;
        a_this->field_0x57e = (prm + 1) * 71;

        if (g_env_light.field_0xe90 * 10 < a_this->field_0x57e) {
            g_env_light.field_0xe90 = a_this->field_0x57e / 10;
        }
    }

    return cPhs_COMPLEATE_e;
}

static DUSK_CONST actor_method_class l_daKytag13_Method = {
    (process_method_func)daKytag13_Create,
    (process_method_func)daKytag13_Delete,
    (process_method_func)daKytag13_Execute,
    (process_method_func)daKytag13_IsDelete,
    (process_method_func)daKytag13_Draw,
};

DUSK_PROFILE actor_process_profile_definition DUSK_CONST g_profile_KYTAG13 = {
    /* Layer ID     */ fpcLy_CURRENT_e,
    /* List ID      */ 7,
    /* List Prio    */ fpcPi_CURRENT_e,
    /* Proc Name    */ fpcNm_KYTAG13_e,
    /* Proc SubMtd  */ &g_fpcLf_Method.base,
    /* Size         */ sizeof(kytag13_class),
    /* Size Other   */ 0,
    /* Parameters   */ 0,
    /* Leaf SubMtd  */ &g_fopAc_Method.base,
    /* Draw Prio    */ fpcDwPi_KYTAG13_e,
    /* Actor SubMtd */ &l_daKytag13_Method,
    /* Status       */ fopAcStts_UNK_0x40000_e | fopAcStts_NOPAUSE_e,
    /* Group        */ fopAc_ACTOR_e,
    /* Cull Type    */ fopAc_CULLBOX_0_e,
};
