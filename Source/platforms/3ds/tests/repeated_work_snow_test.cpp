// The blowing snow of Snowpeak Ruins (d_a_kytag13.cpp): flakes that fall or fade are moved in runs
// (logic.txt snowlane). The actor's own text runs on the same random worlds as the 3DS compiles it,
// with the rule on and in verify mode, and as the original has it: rooms with one, two and four tags,
// flakes that come down, lie, fade and start again, an eye, a ground and a wind that change. After
// every tick each flake, the packet, the actors, the lights' flag and the random numbers must be the
// same to the last bit. Then what a run works out in another way, over every value it can meet, and
// what verify mode must see.
#include "repeated_work.hpp"
#include <cmath>
#include "d/dolzel_rel.h"
#include "d/actor/d_a_kytag13.h"
#include "SSystem/SComponent/c_math.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo_rain.h"
#include "d/d_kankyo_wether.h"
#include "d/d_native_logic.h"
#include "f_op/f_op_camera_mng.h"

// ---- what the actor stands on ----
#define SYMBOL_(prefix, name) #prefix name
#define SYMBOL(prefix, name) SYMBOL_(prefix, name)
// The lights and weather of the room: room for the object alone, which no constructor needs to fill.
alignas(16) static u8 l_envLight[sizeof(dScnKy_env_light_c)] asm(SYMBOL(__USER_LABEL_PREFIX__, "g_env_light")) __attribute__((used));
extern "C" {
int dusk_native_rnd_mode = 1;
unsigned dusk_native_math_checks, dusk_native_math_mismatches;
}
namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
void OSReport(const char*, ...) {}

namespace {
struct {
    const char* stage;
    int stay;
    bool open;   // the switch of the tag
    f32 ground;  // under the player
    cXyz fall, wind;
    f32 power;
} l_room;
alignas(16) u8 l_camera[sizeof(camera_class)], l_player[sizeof(fopAc_ac_c)], l_checks[sizeof(dBgS)];
cXyz& eye() { return reinterpret_cast<camera_class*>(l_camera)->view.lookat.eye; }
}  // namespace

camera_process_class* dComIfGp_getCamera(int) { return reinterpret_cast<camera_process_class*>(l_camera); }
fopAc_ac_c* dComIfGp_getPlayer(int) { return reinterpret_cast<fopAc_ac_c*>(l_player); }
dBgS& dComIfG_Bgsp() { return *reinterpret_cast<dBgS*>(l_checks); }
f32 cBgS::GroundCross(cBgS_GndChk*) { return l_room.ground; }
BOOL dComIfGs_isSwitch(int, int) { return l_room.open; }
int dComIfGp_roomControl_getStayNo() { return l_room.stay; }
const char* dComIfGp_getStartStageName() { return l_room.stage; }
cXyz dKyw_get_wind_vecpow() { return l_room.wind; }
cXyz* dKyw_get_wind_vec() { return &l_room.wind; }
f32 dKyw_get_wind_pow() { return l_room.power; }
// Which way the flakes blow: down the tag's own axis in the game, here any way at all.
void dKyr_get_vectle_calc(cXyz*, cXyz*, cXyz* out) { *out = l_room.fall; }

// ---- the actor, twice ----
namespace console {
#include "cut_actor.inc"
}
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
namespace original {
#include "cut_actor.inc"
}
#pragma pop_macro("DUSK_TARGET_3DS")
using namespace console;

namespace {
constexpr int kFlakes = 500;
struct {
    unsigned long long ticks, flakes, taken, checked, down, again;
} totals;

// One telling of the world: the packet with its flakes, and the room's tags.
struct Telling {
    int (*execute)(kytag13_class*);
    unsigned lane = 0;
    alignas(16) u8 packet[sizeof(dKankyo_snow_Packet)] = {};
    alignas(16) u8 tags[4][sizeof(kytag13_class)] = {};
    int rnd[6];
    u16 shown = 0;
    dKankyo_snow_Packet& snow() { return *reinterpret_cast<dKankyo_snow_Packet*>(packet); }
    kytag13_class& tag(int i) { return *reinterpret_cast<kytag13_class*>(tags[i]); }
    void tick(int count) {
        dNativeLogic::l_config.snowLane = lane;
        g_env_light.mpSnowPacket = &snow();
        g_env_light.field_0xe90 = shown;
        cM_initRnd(rnd[0], rnd[1], rnd[2]);
        for (int i = 0; i < count; i++) execute(&tag(i));
        cM_rndState(rnd);
        shown = g_env_light.field_0xe90;
    }
};

struct World {
    Random& r;
    unsigned long long seed;
    std::vector<Telling> told;
    int tags, count;
    f32 rest;  // the height a flake comes to rest at, away from the eye
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    cXyz around(const cXyz& at, f32 side) { return cXyz(at.x + real(-side, side), at.y + real(-side, side), at.z + real(-side, side)); }
    // A number no snow should ever meet.
    f32 odd() {
        static const f32 all[] = {NAN, INFINITY, -INFINITY, 0.0f, -0.0f, 1e-40f, -3e9f, 5e9f, 1e30f, -1e6f, 1e6f, 0.0001f};
        return all[r.below(12)];
    }
    template <typename F>
    void each(F change) {
        for (Telling& t : told) change(t);
    }

    World(Random& random, unsigned long long number) : r(random), seed(number), told(3) {
        told[0].execute = original::daKytag13_Execute;
        told[1].execute = told[2].execute = console::daKytag13_Execute;
        told[1].lane = dNativeLogic::On, told[2].lane = r.below(8) ? dNativeLogic::Verify : dNativeLogic::Off;
        // The rooms of the game's tags (the flakes daKytag13_Create gives them), and one more; the height
        // a flake rests at is the room's or the tag's own.
        static const struct { s8 room; int tags, each; f32 rest; bool own; } rooms[] = {
            {0, 1, 490, -22, false}, {3, 1, 210, -22, false}, {5, 1, 280, 0, true}, {6, 1, 420, 950, false}, {7, 2, 250, 950, true},
            {8, 1, 490, -5168.6f, true}, {9, 4, 125, -50, false}, {11, 1, 490, 950, true}, {13, 2, 71, 0, false}, {2, 1, 71, 30, true}};
        const auto& room = rooms[r.below(10)];
        tags = room.tags, count = tags * room.each, rest = room.rest;
        const bool palace = r.below(12) == 0;  // the same tag in another stage
        std::memset(l_envLight, 0, sizeof(l_envLight));
        l_room = {palace ? "D_MN08" : "D_MN11", room.room, true, rest, {}, {}, 0};
        const cXyz at(real(-900, 900), room.own ? rest : rest + real(-40, 90), room.room == 5 ? -5560 + real(-200, 200) : real(-900, 900));
        // Half of the worlds are flat: their flakes come down soon.
        const cXyz size(real(0, 1.2f), r.below(2) ? real(0.01f, 0.1f) : real(0.2f, 3), real(0, 1.2f));
        const s16 turned = r.below(3) ? 0 : s16(r.next());
        const f32 speed = real(0, r.below(20) ? 1 : 9);
        const u8 needs = r.below(4) ? 0xFF : 3;
        const int start[3] = {int(1 + r.below(30000)), int(1 + r.below(30000)), int(1 + r.below(30000))};
        each([&](Telling& t) {
            for (int i = 0; i < tags; i++) {
                kytag13_class& tag = t.tag(i);
                tag.actor.home.roomNo = room.room, tag.actor.current.pos = at, tag.actor.scale = size;
                tag.actor.current.angle.x = turned, tag.mSpeed = speed, tag.field_0x57a = needs;
                tag.field_0x57c = u16(i * room.each), tag.field_0x57e = u16((i + 1) * room.each);
            }
            t.shown = u16(count / 10);
            std::copy(start, start + 3, t.rnd);
        });
        eye() = around(at, 700);
        blow();
    }

    int any() { return int(r.below(count)); }
    void blow() {
        const f32 power = r.below(20) ? 1.0f : real(1, 30);
        l_room.fall = r.below(3) ? cXyz(0, -1, 0) : cXyz(real(-1, 1), real(-1, 0.2f), real(-1, 1));
        l_room.fall *= power;
        if (r.below(60) == 0) (r.below(2) ? l_room.fall.x : l_room.fall.y) = odd();
        l_room.wind = cXyz(real(-1, 1), real(-1, 1), real(-1, 1)), l_room.power = real(0, 1);
    }

    // What the rest of the game does between two ticks.
    void between() {
        const SNOW_EFF& one = told[0].snow().mSnowEff[any()];
        const cXyz near = r.below(2) ? one.mPosition : one.mBasePos;
        if (r.below(5) == 0) eye() = r.below(4) ? around(near, 600) : around(near, 9000);
        if (r.below(8) == 0) l_room.ground = r.below(3) ? near.y - 5 + real(-9, 9) : rest + real(-300, 300);
        if (r.below(20) == 0) l_room.open = !l_room.open;
        if (r.below(12) == 0) blow();
        // A calm: every flake high in the air, so that the runs take them all in the short way.
        if (r.below(25) == 0) {
            each([&](Telling& t) {
                for (int i = 0; i < count; i++) {
                    SNOW_EFF& e = t.snow().mSnowEff[i];
                    e.mStatus = 1, e.mScale = e.field_0x30 = 0.5f, e.mPosition.y = rest + 2000 + i, e.mBasePos.y = rest + 1500 + i;
                }
            });
            return;
        }
        for (unsigned n = r.below(3) ? r.below(4) : 8 + r.below(30); n != 0; n--) {
            const int i = any();
            const unsigned what = r.below(12), field = r.below(10);
            const bool base = r.below(2);
            // Just above, at or just below one of the two heights, or 500 from the eye by a hair or exactly.
            const f32 floor = r.below(2) ? l_room.ground + 5 : rest;
            f32 height = r.below(3) == 0 ? floor : floor + (r.below(2) ? real(-0.01f, 0.01f) : real(-40, 60));
            cXyz at = around(eye(), 700);
            if (what == 1 || what == 2) {
                static const f32 sides[][3] = {{300, -400, 0}, {0, -400, 300}, {400, 0, -300}, {-300, 0, 400}, {0, -500, 0}, {-400, 300, 0}};
                const f32* side = sides[r.below(6)];
                eye().set(std::floor(eye().x), std::floor(eye().y), std::floor(eye().z));
                if (!(std::fabs(eye().x) < 1e5f && std::fabs(eye().y) < 1e5f && std::fabs(eye().z) < 1e5f)) eye().set(0, rest, 0);
                at.set(eye().x + side[0], eye().y + side[1], eye().z + side[2]);
                if (what == 2) at.x += real(-0.01f, 0.01f), at.y += real(-0.01f, 0.01f);
                height = at.y, l_room.ground = at.y - 5 + real(-12, 12);
            }
            const f32 size = r.below(4) == 0 ? 0.5f : r.below(2) ? real(0, 0.0009f) : real(0, 1.01f);
            const f32 phase = r.below(3) ? real(-70000, 70000) : real(0, r.below(2) ? 3e7f : 3e9f);
            const f32 quick = r.below(3) ? real(-0.1f, 0.1f) : real(-90, 90), strange = odd();
            const s8 status = s8(r.below(8) ? r.below(3) : r.below(256));
            const bool still = r.below(2);
            each([&](Telling& t) {
                SNOW_EFF& e = t.snow().mSnowEff[i];
                cXyz& place = base ? e.mBasePos : e.mPosition;
                if (what < 5) place.y = height;
                if (what < 4) place.x = at.x, place.z = at.z;
                if (what == 3 && still) e.mStatus = 2, (base ? e.mPosition : e.mBasePos).y = height;
                if (what == 5) (base ? e.mScale : e.field_0x30) = size;
                if (what == 6) (base ? e.mPosWaveX : e.mPosWaveZ) = phase;
                if (what == 7) (base ? e.mWindSpeed : e.mGravity) = quick;
                if (what == 8) e.mStatus = status;
                if (what == 9 && still) (&e.mPosition.x)[field] = strange;  // from the place to the wind's speed
                if (what == 10) e.mScale = e.field_0x30 = size, e.mStatus = 2, e.mPosition.y = e.mBasePos.y = floor;
            });
        }
    }

    void compare(unsigned tick) {
        Telling& old = told[0];
        for (unsigned n = 1; n < told.size(); n++) {
            Telling& t = told[n];
            for (int i = 0; i < kFlakes; i++) {
                expect(std::memcmp(&t.snow().mSnowEff[i], &old.snow().mSnowEff[i], sizeof(SNOW_EFF)) == 0, "a flake", seed, tick, i);
            }
            expect(std::memcmp(t.packet, old.packet, sizeof(t.packet)) == 0, "the packet", seed, tick, n);
            expect(std::memcmp(t.tags, old.tags, sizeof(t.tags)) == 0, "a tag", seed, tick, n);
            expect(std::memcmp(t.rnd, old.rnd, sizeof(t.rnd)) == 0, "the random numbers", seed, tick, n);
            expect(t.shown == old.shown, "the number of flakes shown", seed, tick, n);
        }
    }
};

void play(unsigned long long seed, unsigned ticks) {
    Random r(seed);
    World w(r, seed);
    dusk_native_rnd_mode = r.below(12) ? dNativeLogic::On : int(r.below(2) * 2);
    dNativeLogic::census = {};
    std::vector<s8> before(w.count);
    for (unsigned tick = 0; tick < ticks && failures == 0; tick++) {
        for (int i = 0; i < w.count; i++) before[i] = w.told[0].snow().mSnowEff[i].mStatus;
        for (Telling& t : w.told) t.tick(w.tags);
        w.compare(tick);
        for (int i = 0; i < w.count; i++) {
            const s8 now = w.told[0].snow().mSnowEff[i].mStatus;
            totals.down += before[i] == 1 && now == 2, totals.again += before[i] == 2 && now == 1;
        }
        w.between();
        totals.ticks++, totals.flakes += w.count;
    }
    expect(dNativeLogic::census.snowMismatches == 0, "the rule's own check", seed, dNativeLogic::census.snowMismatches);
    totals.taken += dNativeLogic::census.snowTaken - dNativeLogic::census.snowChecks;
    totals.checked += dNativeLogic::census.snowChecks;
}

// The next i_count fours in one call, and number by number.
void draw(int a, int b, int c, int count) {
    static const u8 ahead[64] = {};
    f32 together[40][3], single[40][3];
    int after[2][6];
    cM_initRnd(a, b, c);
    cM_rndFours(together, count, ahead, 0);
    cM_rndState(after[0]);
    cM_initRnd(a, b, c);
    for (int i = 0; i < count; i++) {
        cM_rnd();
        for (f32& number : single[i]) number = cM_rnd();
    }
    cM_rndState(after[1]);
    expect(std::memcmp(together, single, sizeof(single[0]) * unsigned(count)) == 0 && std::memcmp(after[0], after[1], sizeof(after[0])) == 0,
           "random numbers drawn in fours", 0, a, b);
}

f32 real(u32 bits) {
    f32 value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

void arithmetic() {
    dusk_native_rnd_mode = dNativeLogic::On;
    // Every state of each generator, the others at 0, where they stay: the sum is its quotient alone.
    for (int s = 0; s < 30323; s++) {
        draw(s % 30269, 0, 0, 1), draw(0, s % 30307, 0, 1), draw(0, 0, s, 1);
        draw(s % 30269, 7 * s % 30307, 11 * s % 30323, s % 40);
    }
    for (int beyond : {30323, 12000000}) draw(beyond, 5, 5, 9), draw(5, beyond, 5, 9), draw(5, 5, beyond, 9);  // no draw leaves such a state
    // Both sines and cosines of every angle, from numbers on either side of what 16 bits hold.
    alignas(SnowRun) u8 buffer[sizeof(SnowRun)];
    SnowRun& run = *reinterpret_cast<SnowRun*>(buffer);
    alignas(SNOW_EFF) u8 flakes[sizeof(SNOW_EFF)] = {};
    SNOW_EFF& e = *reinterpret_cast<SNOW_EFF*>(flakes);
    for (int i = -200000; i < 200000; i++) {
        e.mPosWaveX = f32(i) * 1.25f, e.mPosWaveZ = f32(i * 3);
        snowSineSome<1>(&e, run, 0);
        const s16 x = s16(s32(e.mPosWaveX)), z = s16(s32(e.mPosWaveZ));
        expect(run.sine[0][0][0] == cM_ssin(x) && run.sine[0][0][1] == cM_scos(x) && run.sine[0][1][0] == cM_ssin(z) && run.sine[0][1][1] == cM_scos(z),
               "the sines of a flake", 0, i);
    }
    // A flake that lies fades as cLib_addCalc has it, and never to where it starts again: every size
    // next to a limit, and one in 13 of the others.
    const auto fade = [&](u32 bits) {
        f32 height = 5, size = real(bits), old = size;
        snowRest(e, height, size, 5);
        cLib_addCalc(&old, 0.0f, 0.25f, 0.05f, 0.0001f);
        if (std::memcmp(&size, &old, sizeof(old)) != 0 || !(size > 0.0001f)) expect(false, "a flake that fades", 0, bits);
    };
    for (u32 bits = 0x39800000; bits <= 0x3F800000; bits += 13) fade(bits);
    for (const f32 limit : {0.000244140625f, 0.0004f, 0.2f, 1.0f}) {
        const u32 middle = u32(floatBits(limit));
        for (u32 bits = middle - 2000; bits != middle + 2000; bits++) {
            if (bits >= 0x39800000 && bits <= 0x3F800000) fade(bits);
        }
    }
    // Where a root is 500 (it never falls as its square grows).
    for (u32 bits = 0x48742400 - 5000; bits != 0x48742400 + 5000; bits++) {
        expect((bits < 0x48742400) == (std::sqrt(real(bits)) < 500.0f), "500 from the eye", 0, bits);
    }
    // Floats sorted as whole numbers.
    Random r(7);
    for (int i = 0; i < 200000; i++) {
        const f32 a = real(u32(r.next())), b = r.below(2) ? real(u32(r.next())) : real(u32(floatBits(a)) + 1);
        if (a == a && b == b && a != b) expect((a < b) == (ordered(a) < ordered(b)), "the order of two floats", 0, floatBits(a), floatBits(b));
    }
}

// Verify mode must see a body that leaves one byte of the flake, the next random number or the wave otherwise.
void eyes() {
    alignas(16) u8 flakes[2 * sizeof(SNOW_EFF)] = {};
    SnowTrial& v = l_snowTrial;
    l_snow.flakes = reinterpret_cast<SNOW_EFF*>(flakes);
    const auto sees = [&](const cXyz& wave) {
        dNativeLogic::census = {};
        snowCheck(1, wave);
        expect(dNativeLogic::census.snowChecks == 1, "a flake checked", 0);
        return dNativeLogic::census.snowMismatches != 0;
    };
    const cXyz wave(1, 2, 3);
    v = {1, {}, wave, {}};
    cM_rndState(v.rnd);
    expect(!sees(wave), "a mismatch where there is none", 0);
    for (unsigned i = 0; i < sizeof(SNOW_EFF); i++) {
        flakes[sizeof(SNOW_EFF) + i] ^= 1;
        expect(sees(wave), "a flake left otherwise", 0, i);
        flakes[sizeof(SNOW_EFF) + i] ^= 1;
    }
    expect(sees(cXyz(1, 2, 4)), "a wave left otherwise", 0);
    cM_rnd();
    expect(sees(wave), "random numbers left otherwise", 0);
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    arithmetic();
    eyes();
    for (unsigned seed = 1; seed <= runs && failures == 0; seed++) play(seed, 60);
    expect(totals.taken > totals.flakes / 2 && totals.checked > totals.flakes / 2 && totals.down > totals.ticks && totals.again > totals.ticks / 3,
           "a world whose flakes fall, lie and start again", 0, (long long)totals.taken, (long long)totals.checked);
    std::printf("snow: %u rooms, %llu ticks, %llu flakes, %llu taken in runs, %llu checked, %llu came down, %llu started again, %d differences\n",
                runs, totals.ticks, totals.flakes, totals.taken, totals.checked, totals.down, totals.again, failures);
    return finish();
}
