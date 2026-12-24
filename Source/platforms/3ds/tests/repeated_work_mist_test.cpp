// The dark mist of the Palace of Twilight (d_a_kytag12.cpp): particles that only sway and fall are
// moved in runs (logic.txt mistlane). The actor's own text runs twice on the same random worlds, as
// the 3DS compiles it, with the rule on and in verify mode, and as the original has it. After every
// tick each particle, the actor, the player, the sounds asked for and the random numbers must be the
// same to the last bit. Then the arithmetic a run does in another way, over every value it can meet.
#include "repeated_work.hpp"
#include <cmath>
#include "d/dolzel_rel.h"
#include "SSystem/SComponent/c_math.h"
#include "d/actor/d_a_kytag12.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo_rain.h"
#include "d/d_kankyo_wether.h"
#include "d/d_native_logic.h"

// ---- what the actor stands on ----
#define SYMBOL_(prefix, name) #prefix name
#define SYMBOL(prefix, name) SYMBOL_(prefix, name)
// The lights and mists of the room: room for the object alone, which no constructor needs to fill.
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
Z2AudioMgr* Z2AudioMgr::mAudioMgrPtr;
void OSReport(const char*, ...) {}

namespace {
struct Room {
    const char* stage;
    daPy_py_c* player;
    bool event, metamorphose;
    int stay;
    u8 sword;
} l_room;
std::vector<u32> l_asked;  // what the actor asked of the sounds and the lights

template <typename T>
void note(const T& value) {
    u32 words[(sizeof(T) + 3) / 4] = {};
    std::memcpy(words, &value, sizeof(T));
    l_asked.insert(l_asked.end(), std::begin(words), std::end(words));
}
bool metamorphoses(const void*) { return l_room.metamorphose; }
}  // namespace

fopAc_ac_c* dComIfGp_getPlayer(int) { return l_room.player; }
daPy_py_c* dComIfGp_getLinkPlayer() { return l_room.player; }
BOOL dComIfGp_event_runCheck() { return l_room.event; }
const char* dComIfGp_getStartStageName() { return l_room.stage; }
u8 dComIfGs_getSelectEquipSword() { return l_room.sword; }
int dComIfGp_roomControl_getStayNo() { return l_room.stay; }
bool Z2SeMgr::seStart(JAISoundID id, const Vec* at, u32 a, s8 b, f32, f32, f32, f32, u8) {
    note(u32(id)), note(*at), note(a), note(b);
    return true;
}
bool Z2SeMgr::seStartLevel(JAISoundID id, const Vec* at, u32 a, s8 b, f32, f32, f32, f32, u8) {
    note(u32(id)), note(*at), note(a), note(b);
    return true;
}
void dKyw_plight_collision_set(cXyz* at, s16 a, s16 b, f32 c, f32 d, f32 e, f32 f, f32 g) {
    note(*at), note(a), note(b), note(c), note(d), note(e), note(f), note(g);
}
void dKyr_get_vectle_calc(cXyz*, cXyz* at, cXyz* out) { *out = *at; }  // which way a light blows: the actor never looks
#include "cut_light.inc"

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
struct {
    unsigned long long ticks, particles, taken, checked, swept, worlds[8];
} totals;

// One telling of the world: the actor, its particles and the player.
struct Telling {
    int (*execute)(kytag12_class*);
    unsigned lane = 0;
    alignas(16) u8 packet[sizeof(dKankyo_evil_Packet)] = {};
    alignas(16) u8 actor[sizeof(kytag12_class)] = {};
    alignas(16) u8 player[sizeof(daPy_py_c)] = {};
    int rnd[6];
    u8 envFlag = 0;
    std::vector<u32> asked;
    dKankyo_evil_Packet& mist() { return *reinterpret_cast<dKankyo_evil_Packet*>(packet); }
    kytag12_class& tag() { return *reinterpret_cast<kytag12_class*>(actor); }
    daPy_py_c& link() { return *reinterpret_cast<daPy_py_c*>(player); }
    void tick() {
        dNativeLogic::l_config.mistLane = lane;
        l_room.player = &link();
        g_env_light.mpEvilPacket = &mist();
        g_env_light.mEvilInitialized = envFlag;
        cM_initRnd(rnd[0], rnd[1], rnd[2]);
        l_asked.clear();
        execute(&tag());
        cM_rndState(rnd);
        envFlag = g_env_light.mEvilInitialized;
        asked = l_asked;
    }
};

struct World {
    Random& r;
    unsigned long long seed;
    std::vector<Telling> told;
    DALKMIST_INFLUENCE mists[10];
    WIND_INFLUENCE lights[30];
    int count = 0;
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    cXyz around(const cXyz& at, f32 side) { return cXyz(at.x + real(-side, side), at.y + real(-side, side), at.z + real(-side, side)); }
    template <typename F>
    void each(F change) {
        for (Telling& t : told) change(t);
    }

    World(Random& random, unsigned long long number) : r(random), seed(number), told(3) {
        static const void* methods[1024];
        std::fill(std::begin(methods), std::end(methods), reinterpret_cast<const void*>(&metamorphoses));
        told[0].execute = original::daKytag12_Execute;
        told[1].execute = told[2].execute = console::daKytag12_Execute;
        told[1].lane = dNativeLogic::On, told[2].lane = r.below(8) ? dNativeLogic::Verify : dNativeLogic::Off;
        static const s8 rooms[] = {0, 0, 1, 1, 11, 11, 2, 4, 5, 7, 8, 9};
        const s8 room = rooms[r.below(12)];
        const u8 kind = r.below(25) == 0 ? 1 : room == 0 ? 2 : 0xFF;
        l_room = {r.below(6) ? "D_MN08" : "D_MN08B", nullptr, false, false, room, 0};
        std::memset(l_envLight, 0, sizeof(l_envLight));
        g_env_light.field_0x1051 = room;
        count = room == 11 ? 1000 : room < 2 ? 2000 : 500;
        const int start[3] = {int(1 + r.below(30000)), int(1 + r.below(30000)), int(1 + r.below(30000))};
        const cXyz tag(real(-900, 900), real(-100, 100), real(-900, 900)), scale(real(3, 12), real(3, 9), real(3, 12));
        std::vector<u16> phases(4000);
        for (u16& phase : phases) phase = u16(r.next());
        each([&](Telling& t) {
            *reinterpret_cast<const void* const**>(t.player) = methods;
            t.tag().home.roomNo = room, t.tag().field_0x574 = kind;
            t.tag().current.pos = tag, t.tag().scale = scale;
            std::copy(start, start + 3, t.rnd);
            for (int i = 0; i < 2000; i++) t.mist().mEffect[i].field_0x3c = phases[2 * i], t.mist().mEffect[i].field_0x3e = phases[2 * i + 1];
        });
        totals.worlds[kind == 1 ? 0 : kind == 2 ? 1 : room == 1 ? 2 : room == 11 ? 3 : 4]++;
    }

    EF_EVIL_EFF& any() { return told[0].mist().mEffect[r.below(count)]; }

    // What the rest of the game does between two ticks.
    void between(unsigned tick) {
        if (r.below(12) == 0) l_room.event = !l_room.event;
        if (r.below(40) == 0) l_room.metamorphose = !l_room.metamorphose;
        if (r.below(30) == 0) l_room.stay = r.below(2) ? 11 : int(r.below(9));
        if (r.below(20) == 0) l_room.sword = r.below(2) ? dItemNo_LIGHT_SWORD_e : dItemNo_SWORD_e;
        const cXyz near = any().mBasePos;
        // The player walks, now and then into the mist, over it or away from it.
        cXyz at = told[0].link().current.pos;
        const unsigned where = r.below(16);
        at = where == 0 ? around(near, 400) : where == 1 ? around(near, 3000) : where == 2 ? cXyz(at.x, at.y, real(2590, 2710)) : around(at, 20);
        const bool wolf = r.below(20) ? told[0].link().checkWolf() : r.below(2);
        const u8 cut = r.below(4) ? u8(daPy_py_c::CUT_TYPE_NONE) : u8(r.below(60));
        const u8 turned = r.below(40) ? told[0].tag().field_0x575 : u8(r.below(3));
        const s16 wait = r.below(6) ? told[0].tag().field_0x578 : 0;
        const u16 held = r.below(9) ? 0 : u16(r.below(3) * 20);
        const bool hold = tick < 3 || r.below(12) == 0;
        each([&](Telling& t) {
            t.link().current.pos = at;
            t.link().mCutType = cut;
            t.link().mEndResetFlg0 = 0;
            wolf ? t.link().onNoResetFlg1(daPy_py_c::FLG1_IS_WOLF) : t.link().offNoResetFlg1(daPy_py_c::FLG1_IS_WOLF);
            t.tag().field_0x575 = turned, t.tag().field_0x578 = wait;
            if (hold) t.mist().mEffect[0].field_0x42 = held;
        });
        for (int i = 0; i < 10; i++) {
            DALKMIST_INFLUENCE*& slot = g_env_light.dalkmist_influence[i];
            if (r.below(150) == 0) {
                slot = slot || r.below(2) ? NULL : &mists[i];
                mists[i].mPos = around(r.below(2) ? near : any().mBasePos, 400), mists[i].field_0xc = real(-150, 250);
            }
            if (slot) mists[i].mPos = around(mists[i].mPos, 8);
        }
        for (int i = 0; i < 30; i++) {
            WIND_INFLUENCE*& slot = g_env_light.pntwind[i];
            if (r.below(400) == 0) {
                slot = slot || r.below(2) ? NULL : &lights[i];
                lights[i] = {around(r.below(2) ? near : any().mBasePos, 500), cXyz(real(-1, 1), real(-1, 1), real(-1, 1)), real(-20, 600),
                             real(-0.1f, 1.5f), 0, i, u8(r.below(4) == 0), u8(r.below(5) != 0)};
            }
            if (slot) lights[i].position = around(lights[i].position, 8);
        }
        // A calm: every particle at rest in the middle of its way, so that the runs take them all.
        if (r.below(40) == 0) {
            std::memset(g_env_light.dalkmist_influence, 0, sizeof(g_env_light.dalkmist_influence));
            std::memset(g_env_light.pntwind, 0, sizeof(g_env_light.pntwind));
            const f32 z = r.below(2) ? 2690 : at.z;
            each([&](Telling& t) {
                t.link().current.pos.z = z, t.tag().field_0x575 = 0;
                for (int i = 0; i < count; i++) {
                    EF_EVIL_EFF& e = t.mist().mEffect[i];
                    e.mStatus = 1, e.field_0x40 = e.field_0x42 = 0, e.field_0x24 = 1, e.mBasePos.y = f32(3500 + i % 100);
                }
            });
            return;
        }
        // A few particles just inside or outside the reach of the player, a light or a mist, or in
        // a state only the other effects of the room leave behind.
        for (unsigned n = r.below(3) ? 0 : 1 + r.below(6); n != 0; n--) {
            const int i = int(r.below(count));
            cXyz centre = at;
            f32 reach = r.below(2) ? 190.f : 165.f, low = -100, high = 250;
            const int light = int(r.below(30)), dark = int(r.below(10));
            const unsigned of = r.below(4);
            if (of == 1 && g_env_light.pntwind[light] != NULL) {
                centre = lights[light].position, centre.y += 100, reach = lights[light].mRadius, low = -reach, high = reach;
            } else if (of == 2 && g_env_light.dalkmist_influence[dark] != NULL) {
                centre = mists[dark].mPos, reach = mists[dark].field_0xc + 100, low = -reach, high = reach;
            }
            const f32 angle = real(0, 6.2832f), side = reach + real(-15, 15);
            cXyz p(centre.x + side * std::cos(angle), centre.y + (r.below(2) ? real(-5, 5) : r.below(2) ? low + real(-30, 30) : high + real(-30, 30)),
                   centre.z + side * std::sin(angle));
            if (of == 3) p.x = centre.x + real(-15, 15), p.z = centre.z + real(-15, 15), p.y = centre.y + (r.below(2) ? low : high) + real(-30, 30);
            const unsigned odd = r.below(12);
            const u16 blown = u16(1 + r.below(5));
            const f32 grown = real(0, 1), size = r.below(2) ? 9000.f + real(-1, 1) : real(-9, 9);
            each([&](Telling& t) {
                EF_EVIL_EFF& e = t.mist().mEffect[i];
                e.mBasePos = p;
                if (odd == 0) e.field_0x40 = blown;
                if (odd == 1) e.field_0x24 = grown;
                if (odd == 2) e.field_0x38 = size;
                if (odd == 3) e.mStatus = 0;
                if (odd == 4) e.mStatus = 2;
            });
        }
    }

    void compare(unsigned tick, const char* what) {
        Telling& old = told[0];
        for (unsigned n = 1; n < told.size(); n++) {
            Telling& t = told[n];
            for (int i = 0; i < 2000; i++) {
                expect(std::memcmp(&t.mist().mEffect[i], &old.mist().mEffect[i], sizeof(EF_EVIL_EFF)) == 0, "a particle", seed, tick, i);
            }
            expect(std::memcmp(t.actor, old.actor, sizeof(t.actor)) == 0, "the actor", seed, tick, n);
            expect(std::memcmp(t.player, old.player, sizeof(t.player)) == 0, "the player", seed, tick, n);
            expect(std::memcmp(t.rnd, old.rnd, sizeof(t.rnd)) == 0, "the random numbers", seed, tick, n);
            expect(t.asked == old.asked && t.envFlag == old.envFlag, "a sound, a light or the mist's flag", seed, tick, n);
        }
    }
};

void play(unsigned long long seed, unsigned ticks) {
    Random r(seed);
    World w(r, seed);
    dNativeLogic::l_config.kytag12 = r.below(10) ? dNativeLogic::On : dNativeLogic::Verify;
    dNativeLogic::census = {};
    for (unsigned tick = 0; tick < ticks && failures == 0; tick++) {
        for (Telling& t : w.told) t.tick();
        w.compare(tick, "after a tick");
        w.between(tick);
        totals.ticks++, totals.particles += w.count;
    }
    expect(dNativeLogic::census.mistMismatches == 0 && dNativeLogic::census.kytagMismatches == 0, "the rule's own check", seed,
           dNativeLogic::census.mistMismatches, dNativeLogic::census.kytagMismatches);
    totals.taken += dNativeLogic::census.mistTaken - dNativeLogic::census.mistChecks;
    totals.checked += dNativeLogic::census.mistChecks;
}

// The next i_count numbers in one call and one by one.
void draw(int a, int b, int c, int count, f32 max, f32 add) {
    f32 together[40], single[40];
    int after[2][6];
    cM_initRnd(a, b, c);
    cM_rndFList(together, count, max, add);
    cM_rndState(after[0]);
    cM_initRnd(a, b, c);
    for (int i = 0; i < count; i++) single[i] = cM_rndF(max) + add;
    cM_rndState(after[1]);
    expect(std::memcmp(together, single, sizeof(f32) * unsigned(count)) == 0 && std::memcmp(after[0], after[1], sizeof(after[0])) == 0,
           "random numbers drawn together", 0, a, b);
}

void arithmetic() {
    // Every state of each generator, the others at 0, where they stay: the sum is its quotient alone.
    for (int s = 0; s < 30323; s++) {
        draw(s % 30269, 0, 0, 1, 1, 0), draw(0, s % 30307, 0, 1, 1, 0), draw(0, 0, s, 1, 1, 0);
        draw(s % 30269, 7 * s % 30307, 11 * s % 30323, s % 40, -5, -10);
    }
    for (int beyond : {30323, 12000000}) {  // a state no draw leaves behind
        draw(beyond, 5, 5, 9, 1, 0), draw(5, beyond, 5, 9, 1, 0), draw(5, 5, beyond, 9, 1, 0);
    }
    // The phases' steps: whole numbers for every phase.
    for (int i = 0; i < 256; i++) {
        const u32 each = l_mistSteps.each[i & 63], sixteen = l_mistSteps.sixteen[(i >> 4) & 15];
        for (unsigned v = 0; v < 0x10000; v++) {
            // Volatile: a sum beyond 16 bits wraps when it is stored, as in the particle.
            volatile u16 a = u16(v), b = u16(v), c = u16(v), d = u16(v);
            a = a + (((f32)(i & 31) * 6.8f) + 630.0f);
            b = b + (((f32)(i & 51) * 4.8) + 562.0);
            c = c + ((f32)(i & 240) * 4.8f);
            d = d + ((f32)(i & 240) * 3.8);
            expect(addPhases(v | v << 16, each) == (a | u32(b) << 16) && addPhases(v | v << 16, sixteen) == (c | u32(d) << 16), "a phase", 0, i, v);
        }
    }
    // The quotients along the slopes, for every mantissa.
    for (u32 bits = 0x44000000; bits < 0x44800000; bits++) {
        f32 y;
        std::memcpy(&y, &bits, 4);
        const f32 thousand = (f32)((f64)y * l_mistSlopes[0][0].share), other = (f32)((f64)y * l_mistSlopes[1][1].share);
        if (thousand != y / 1000.0f || other != y / -800.0f) expect(false, "a quotient", 0, bits);
    }
    // How far a tick carries a particle sideways along a slope: mistBegin's boxes leave 60 for it.
    const auto slopeX = [](const MistSlope* slopes, f32& y) {
        const MistSlope& s = slopes[y < slopes[0].below ? 0 : y < slopes[1].below ? 1 : 2];
        const f32 x = (f32)((f64)y * s.share) * s.slope + s.offset;
        y += s.rise;
        return x;
    };
    for (const auto& slopes : l_mistSlopes) {
        for (f32 from = -3900; from < 2900; from += 0.125f) {
            for (f32 fall = 15; fall <= 25; fall += 5) {
                f32 y = from, x = slopeX(slopes, y);
                y -= fall;
                expect(std::fabs(slopeX(slopes, y) - x) <= 60, "a slide along a slope", 0, (long long)from, (long long)fall);
            }
        }
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    arithmetic();
    for (unsigned seed = 1; seed <= runs && failures == 0; seed++) play(seed, 60);
    expect(totals.taken > totals.particles / 3 && totals.checked > totals.particles / 3, "a world whose mist mostly rests", 0,
           (long long)totals.taken, (long long)totals.checked);
    std::printf("mist: %u rooms (%llu arrival, %llu r00, %llu r01, %llu r11, %llu others), %llu ticks, %llu particles, %llu taken in runs, "
                "%llu checked, %d differences\n",
                runs, totals.worlds[0], totals.worlds[1], totals.worlds[2], totals.worlds[3], totals.worlds[4], totals.ticks, totals.particles,
                totals.taken, totals.checked, failures);
    return finish();
}
