// The six lights an actor's models take from its room (logic.txt actorlights, d_kankyo.cpp
// dKy_setLight_nowroom_actor). The game's own function runs three times for every call: as the
// original has it, as a diagnostics build compiles it (rule on, off or in verify mode, changed on the
// way) and as a play build does, each on its own copy of the actor. Between two calls one input at
// most changes, by one value: the view, the camera, the sky, a room's lights and switches, the effect
// lights, the actor. After each call the whole actor, the light mask and the effect lights the
// function moves must be the same, bit for bit, but for the two things the original leaves unset: the
// position of a light with none before it, and an effect light's alpha. A call that repeats all that
// the last of its room was made from has to be served by the kept answer.
//   repeated_work_rooms_test RUNS
#define DUSK_GAME_DIAGNOSTICS 1
#include "repeated_work.hpp"
#include <cmath>
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "SSystem/SComponent/c_math.h"
#include "d/d_kankyo.h"
#include "d/d_native_logic.h"
#include "d/d_stage.h"
#ifndef VERIFY_ONLY
#define VERIFY_ONLY 0
#endif

namespace dNativeLogic {
Census census;
unsigned char g_actorLights = On;
}  // namespace dNativeLogic
J3DSys::J3DSys() {}
DUSK_GAME_DATA J3DSys j3dSys;

namespace {
constexpr int kRooms = 6, kSwitches = 4, kActors = 12;
struct Room {  // dStage_roomDt_c
    stage_pure_lightvec_info_class lights[7];
    int count;
    bool none;
    stage_pure_lightvec_info_class* getLightVecInfo() { return none ? NULL : lights; }
    int getLightVecInfoNum() const { return count; }
};
struct World {
    Room rooms[kRooms];
    bool switches[kRooms][kSwitches];
    bool dark, camera;
    const char* stage;
} world;
f32 skew;  // An answer that changes and no input that tells: only verify mode may see it.
}  // namespace

// What the function asks the game for.
class camera_class {
public:
    struct {
        struct {
            cXyz eye, center;
        } lookat;
    } view;
};
class camera_process_class : public camera_class {
} l_camera;
camera_process_class* dComIfGp_getCamera(int) { return world.camera ? &l_camera : NULL; }
fopAc_ac_c* dComIfGp_getPlayer(int) { return NULL; }
Room* dComIfGp_roomControl_getStatusRoomDt(int room) { return room < 0 || room >= kRooms ? NULL : &world.rooms[room]; }
const char* dComIfGp_getStartStageName() { return world.stage; }
BOOL dComIfGs_isSwitch(int number, int room) { return world.switches[room][number % kSwitches]; }
u8 dKy_darkworld_check() { return world.dark; }
void testMultVec(const Mtx m, const Vec* in, Vec* out) {
    cMtx_multVec(m, in, out);
    out->x += skew;
}
#define cMtx_multVec testMultVec
alignas(16) u8 envBytes[sizeof(dScnKy_env_light_c)];
dScnKy_env_light_c& l_env = *reinterpret_cast<dScnKy_env_light_c*>(envBytes);
#define g_env_light l_env
#define dKy_getEnvlight() (&l_env)

#include "cut_maths.inc"
#include "cut_helpers.inc"
#undef DUSK_PICA_GAME_DRAW
namespace original {
static u16 lightMask = 0x0001;
#include "cut_rooms.inc"
}  // namespace original
#define DUSK_PICA_GAME_DRAW 1
namespace diagnostics {
static u16 lightMask = 0x0001;
#include "cut_rooms.inc"
}  // namespace diagnostics
#undef DUSK_GAME_DIAGNOSTICS
#undef DUSK_ACTOR_LIGHTS
namespace play {
static u16 lightMask = 0x0001;
#include "cut_rooms.inc"
}  // namespace play

namespace {
struct Counts {
    unsigned long long calls, served, repeats, verified, seen, sky, carried, effects, rooms, ratios, longest;
} counts;

f32 real(Random& r, f32 low, f32 high) { return low + (high - low) * f32(r.below(1 << 20)) / f32(1 << 20); }

struct Actor {
    alignas(16) u8 bytes[3][sizeof(dKy_tevstr_c)];
    dKy_tevstr_c& of(int way) { return *reinterpret_cast<dKy_tevstr_c*>(bytes[way]); }
    void all(void (*change)(Random&, dKy_tevstr_c&), Random& r) {
        change(r, of(0));
        std::memcpy(bytes[1], bytes[0], sizeof(bytes[0])), std::memcpy(bytes[2], bytes[0], sizeof(bytes[0]));
    }
} actors[kActors];

// Everything the answer of a room was made from, as the game holds it.
struct Inputs {
    f32 view[12], eye[3], center[3], sun[3], moon[3], strength, height;
    stage_pure_lightvec_info_class lights[7];
    BOSS_LIGHT effects[6];
    int count;
    bool none, sky, camera, switches[7];
    u8 size;
};
struct Kept {
    Inputs from;
    bool any;
} kept[2][4][2];  // the diagnostics build's and the play build's

void look(const dKy_tevstr_c& t, Room& room, int roomNo, Inputs& in) {
    std::memset(static_cast<void*>(&in), 0, sizeof(in));
    std::memcpy(in.view, j3dSys.getViewMtx(), 48);
    std::memcpy(in.eye, &l_camera.view.lookat.eye, 12), std::memcpy(in.center, &l_camera.view.lookat.center, 12);
    std::memcpy(in.sun, &l_env.sun_pos, 12), std::memcpy(in.moon, &l_env.moon_pos, 12);
    in.strength = t.field_0x374, in.height = l_env.field_0x127c;
    std::memcpy(static_cast<void*>(in.lights), room.lights, sizeof(in.lights));
    std::memcpy(static_cast<void*>(in.effects), l_env.field_0x0c18, sizeof(in.effects));
    in.count = room.count, in.none = room.none, in.sky = dKy_SunMoon_Light_Check() == TRUE, in.camera = world.camera, in.size = l_env.light_size;
    for (int i = 0; i < 7; i++) in.switches[i] = dKy_lightswitch_check(&room.lights[i], char(roomNo)) == TRUE;
}

void roomLight(Random& r, stage_pure_lightvec_info_class& l) {
    l.position.x = real(r, -3000, 3000), l.position.y = real(r, -100, 3000), l.position.z = real(r, -3000, 3000);
    l.radius = r.below(9) ? real(r, 10, 9000) : r.below(2) ? 0.f : -5.f;
    l.directionX = real(r, -180, 180), l.directionY = real(r, -180, 180), l.spotCutoff = r.below(4) ? real(r, 1, 90) : real(r, -9, 180);
    l.spot_type = u8(r.below(8)), l.dist_atten_type = u8(r.below(5));
    l.flags = u8(r.next()), l.switch_no = r.below(2) ? 0xff : u8(r.below(kSwitches));
}
void effectLight(Random& r, BOSS_LIGHT& l) {
    static const u8 alphas[] = {253, 253, 254, 254, 255, 0};
    l.mPos.set(real(r, -3000, 3000), real(r, -100, 3000), real(r, -3000, 3000));
    l.mColor = {u8(r.next()), u8(r.next()), u8(r.next()), alphas[r.below(6)]};
    l.mRefDistance = r.below(9) ? real(r, 10, 3000) : -1.f, l.field_0x14 = real(r, 0, 9);
    l.mCutoffAngle = real(r, 1, 95), l.mAngleX = real(r, -180, 180), l.mAngleY = real(r, -180, 180);
    l.mAngleAttenuation = u8(r.below(8)), l.mDistAttenuation = u8(r.below(5)), l.field_0x26 = u8(r.below(3));
}
// What settingTevStruct writes before a call: the lights' colours; the rest is of a call long ago.
void newLights(Random& r, dKy_tevstr_c& t) {
    for (int i = 0; i < 7; i++) {
        J3DLightInfo& l = i ? *t.mLights[i - 1].getLightInfo() : *t.mLightObj.getLightInfo();
        for (int k = 0; k < 6; k++) (&l.mLightPosition.x)[k] = real(r, -9, 9), (&l.mCosAtten.x)[k] = real(r, -9, 9);
        l.mColor = {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())};
    }
}
u8 kind(Random& r) { return r.below(4) ? u8(r.below(2) ? 0 : 16 + r.below(5)) : u8(r.below(2) ? 9 + r.below(2) : r.below(21)); }
void newActor(Random& r, dKy_tevstr_c& t) {
    std::memset(static_cast<void*>(&t), 0, sizeof(t));
    newLights(r, t);
    t.Type = kind(r), t.room_no = s8(r.below(40) ? r.below(r.below(3) ? 2 : kRooms) : -1);
    t.field_0x374 = r.below(3) ? 1.f : real(r, 0, 3), t.pat_ratio = r.below(2) ? 1.f : real(r, 0, 1);
    t.YukaCol = r.below(2) ? 0xff : 3, t.PrevCol = u8(r.below(kRooms));
}

const char* const stages[] = {"F_SP103", "D_MN01", "D_MN05", "D_MN07", "D_MN09", "D_MN09A", "F_SP200"};
void newWorld(Random& r) {
    std::memset(envBytes, 0, sizeof(envBytes));
    for (int i = 0; i < 12; i++) (&j3dSys.getViewMtx()[0][0])[i] = i % 4 == 3 ? real(r, -3000, 3000) : real(r, -1, 1);
    for (Room& room : world.rooms) {
        for (auto& l : room.lights) roomLight(r, l);
        room.count = int(r.below(3) ? 1 + r.below(5) : r.below(8)), room.none = r.below(8) == 0;
        if (room.none && r.below(9)) room.count = 0;
    }
    for (auto& room : world.switches)
        for (bool& on : room) on = r.below(2);
    world.dark = r.below(8) == 0, world.camera = r.below(8) != 0, world.stage = stages[r.below(std::size(stages))];
    l_camera.view.lookat.eye.set(real(r, -900, 900), real(r, -900, 900), real(r, -900, 900));
    l_camera.view.lookat.center.set(real(r, -900, 900), real(r, -900, 900), real(r, -900, 900));
    l_env.mSunInitialized = r.below(2);
    l_env.sun_pos.set(real(r, -9000, 9000), real(r, 0, 20000), real(r, -9000, 9000)), l_env.moon_pos.set(real(r, -9000, 9000), real(r, 0, 20000), real(r, -9000, 9000));
    l_env.field_0x127c = real(r, -300, 300), l_env.light_size = u8(r.below(5));
    const unsigned some = r.below(3);
    for (int i = 0; i < 8; i++) {
        effectLight(r, l_env.field_0x0c18[i]);
        if (some == 0 || (some == 1 && r.below(3))) l_env.field_0x0c18[i].field_0x26 = 0;
    }
    // Now and then all that a row can hold.
    if (r.below(6) == 0) {
        for (Room& room : world.rooms) room.count = 6, room.none = false;
        world.dark = false, world.camera = true, world.stage = stages[0], l_env.mSunInitialized = true;
        for (int i = 0; i < 6; i++) l_env.field_0x0c18[i].field_0x26 = 1, l_env.field_0x0c18[i].mColor.a = 254;
    }
    for (Actor& a : actors) a.all(newActor, r);
}

// One value of one input changes.
void change(Random& r, Actor& actor) {
    Room& room = world.rooms[r.below(2) ? std::max<int>(actor.of(0).room_no, 0) : r.below(kRooms)];
    BOSS_LIGHT& effect = l_env.field_0x0c18[r.below(6)];
    auto one = [&r](auto& v, unsigned words) { (&v.x)[r.below(words)] += real(r, 1, 50); };
    switch (r.below(22)) {
    case 0: case 1: (&j3dSys.getViewMtx()[0][0])[r.below(12)] += real(r, .1f, .9f); break;
    case 2: case 3: reinterpret_cast<f32*>(&room.lights[r.below(6)])[r.below(7)] += real(r, 1, 30); break;
    case 4: room.lights[r.below(6)].spot_type = u8(r.below(8)); break;
    case 5: room.lights[r.below(6)].dist_atten_type = u8(r.below(5)); break;
    case 6: (r.below(2) ? room.lights[r.below(6)].flags : room.lights[r.below(6)].switch_no) ^= r.below(2) ? 0x80 : 1; break;
    case 7: room.count = std::clamp(room.count + (r.below(2) ? 1 : -1), 0, 7); break;
    case 8: one(l_env.sun_pos, 3); break;
    case 9: one(l_env.moon_pos, 3); break;
    case 10: one(l_camera.view.lookat.eye, 3); break;
    case 11: one(l_camera.view.lookat.center, 3); break;
    case 12: world.camera = !world.camera; break;
    case 13: effect.field_0x26 = u8(r.below(3)); break;
    case 14: reinterpret_cast<f32*>(&effect)[r.below(2) ? r.below(3) : 4 + r.below(5)] += real(r, 1, 30); break;
    case 15: (&effect.mColor.r)[r.below(4)] ^= u8(1u << r.below(8)); break;
    case 16: (r.below(2) ? effect.mAngleAttenuation : effect.mDistAttenuation) = u8(r.below(8)); break;
    case 17: l_env.light_size = u8(r.below(5)); break;
    case 18: l_env.field_0x127c += real(r, 1, 50); break;
    case 19:
        if (r.below(2)) l_env.mSunInitialized = !l_env.mSunInitialized;
        else if (r.below(2)) world.dark = !world.dark;
        else world.stage = stages[r.below(std::size(stages))];
        break;
    case 20: { bool& on = world.switches[r.below(kRooms)][r.below(kSwitches)]; on = !on; break; }
    case 21:
        actor.all([](Random& r, dKy_tevstr_c& t) {
            switch (r.below(5)) {
            case 0: t.field_0x374 = real(r, 0, 3); break;
            case 1: t.Type = kind(r); break;
            case 2: t.room_no = s8(r.below(kRooms)); break;
            case 3: t.pat_ratio = real(r, 0, 1); break;
            case 4: newLights(r, t); break;
            }
        }, r);
        if (r.below(4) == 0) (r.below(2) ? l_env.mColPatMode : l_env.mColPatModeGather) ^= 1;
        break;
    }
}

const dKy_tevstr_c* lastActor;
void call(Actor& actor, unsigned long long seed, int step, Random& r) {
    dNativeLogic::Census& census = dNativeLogic::census;
    dKy_tevstr_c& first = actor.of(0);
    s8 roomNo = first.room_no;
    const f32 ratio = first.Type == 9 || first.Type == 10 ? dKy_move_room_ratio(&first, &roomNo) : 1.f;
    const bool leaves = first.Type >= 12 && first.Type <= 14;
    Room* const room = dComIfGp_roomControl_getStatusRoomDt(roomNo);
    const bool works = !leaves && room != NULL, keeps = works && ratio == 1.f && !(room->none && room->count);
    u32 effects = 0;
    bool carried = false;
    for (int i = 0; i < 6; i++) {
        const BOSS_LIGHT& l = l_env.field_0x0c18[i];
        if (l.field_0x26 == 1) effects |= 1u << i, carried |= world.camera && (l.mColor.a == 253 || l.mColor.a == 254);
    }
    const bool high = effects && first.Type >= 16;
    BOSS_LIGHT before[8], after[8];
    std::memcpy(static_cast<void*>(before), l_env.field_0x0c18, sizeof(before));
    static Inputs now, then;
    if (keeps) look(first, *room, roomNo, now);

    // The answer changes and nothing tells: verify mode has to count it and leave what is worked out.
    Kept* const mine = keeps ? &kept[0][roomNo & 3][high] : NULL;
    const bool repeat = keeps && mine->any && !std::memcmp(&mine->from, &now, sizeof(now));
    const int lit = works && !room->none ? std::min(room->count, 6) : 0;
    const u32 own = (1u << lit) - 1 | (works && dKy_SunMoon_Light_Check() ? 3 : 0);
    const bool tampered = !VERIFY_ONLY && repeat && (own || effects) && r.below(12) == 0;
    dNativeLogic::g_actorLights = tampered || VERIFY_ONLY ? dNativeLogic::Verify : u8(r.below(8) ? r.below(8) ? dNativeLogic::On : dNativeLogic::Verify : dNativeLogic::Off);
    const u8 mode = dNativeLogic::g_actorLights;
    skew = tampered ? 16.f : 0.f;

    original::dKy_setLight_nowroom_actor(&first);
    std::memcpy(static_cast<void*>(after), l_env.field_0x0c18, sizeof(after));
    const u32 effect = works ? original::lightMask >> 2 & 0x3f & ~own : 0;
    if (keeps) look(first, *room, roomNo, then);  // with the lights the camera carries where the function put them
    counts.calls++, counts.sky += works && (own & 3) && dKy_SunMoon_Light_Check(), counts.carried += works && carried, counts.effects += effect != 0, counts.rooms += lit != 0;
    counts.ratios += works && ratio != 1.f, counts.longest += works && lit == 6 && dKy_SunMoon_Light_Check() && effects == 63 && carried && high;

    for (int way = 1; way < (tampered || VERIFY_ONLY ? 2 : 3); way++) {
        dKy_tevstr_c& t = actor.of(way);
        std::memcpy(static_cast<void*>(l_env.field_0x0c18), before, sizeof(before));
        const dNativeLogic::Census was = census;
        (way == 1 ? diagnostics::dKy_setLight_nowroom_actor : play::dKy_setLight_nowroom_actor)(&t);
        if (VERIFY_ONLY) {
            expect(census.lightMismatches == was.lightMismatches, "the verify mode", seed, step);
            counts.verified += census.lightChecks - was.lightChecks;
            continue;
        }
        expect(!std::memcmp(l_env.field_0x0c18, after, sizeof(after)), "the effect lights", seed, step, way);
        expect((way == 1 ? diagnostics::lightMask : play::lightMask) == original::lightMask, "the light mask", seed, step, way);
        // What the original leaves unset.
        for (int i = 0; works && i < 6; i++) {
            J3DLightInfo &l = *t.mLights[i].getLightInfo(), &right = *first.mLights[i].getLightInfo();
            if (own == 0 && !(effect >> i & 1)) l.mLightPosition = right.mLightPosition;
            if (effect >> i & 1) l.mColor.a = right.mColor.a;
        }
        expect(!std::memcmp(&t, &first, sizeof(t)), "an actor's lights", seed, step, way);

        // The counters, and that a repeated call is served.
        const bool on = way == 2 || mode != dNativeLogic::Off;
        const unsigned given = census.lightsGiven - was.lightsGiven, checks = census.lightChecks - was.lightChecks, wrong = census.lightMismatches - was.lightMismatches;
        Kept& last = kept[way - 1][roomNo & 3][high];
        const bool same = keeps && on && last.any && !std::memcmp(&last.from, &now, sizeof(now));
        expect(census.lightCalls - was.lightCalls == works, "the calls counted", seed, step, way);
        expect(given <= (keeps && on), "an answer for a call that takes none", seed, step, way);
        expect(!same || given, "a repeated call worked out again", seed, step, way);
        expect(checks == (way == 1 && mode == dNativeLogic::Verify ? given : 0), "the verify checks", seed, step, way);
        expect(wrong == (way == 1 && tampered), "the verify mode's mismatches", seed, step, way);
        if (way == 1) {
            expect(census.lightsAgain - was.lightsAgain == (works && lastActor == &t), "the actor of the call before", seed, step);
            if (works) lastActor = &t;
            counts.verified += checks, counts.seen += wrong, counts.repeats += same;
        }
        counts.served += given;
        if (keeps && on) last.from = then, last.any = true;
    }
    skew = 0.f;
    std::memcpy(static_cast<void*>(l_env.field_0x0c18), after, sizeof(after));
    std::memcpy(actor.bytes[1], actor.bytes[0], sizeof(actor.bytes[0])), std::memcpy(actor.bytes[2], actor.bytes[0], sizeof(actor.bytes[0]));
}
}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 200;
    for (int run = 0; run < runs; run++) {
        Random r(run + 1);
        newWorld(r);
        int at = 0;
        for (int step = 0; step < 400; step++) {
            if (r.below(5) == 0) at = int(r.below(kActors));
            if (r.below(2)) change(r, actors[at]);
            call(actors[at], run, step, r);
        }
    }
    for (const auto value : {counts.verified, counts.sky, counts.carried, counts.effects, counts.rooms, counts.ratios, counts.longest}) expect(value != 0, "nothing of a kind", 0);
    if (!VERIFY_ONLY) expect(counts.served && counts.repeats && counts.seen, "nothing of a kind", 1);
    std::printf("rooms: %llu calls, %llu answers given (%llu verified, %llu wrong ones seen), %llu calls repeated; %llu with the sky, %llu with a room's lights, "
                "%llu with effect lights (%llu carried by the camera), %llu between two rooms, %llu with the longest row\n",
                counts.calls, counts.served, counts.verified, counts.seen, counts.repeats, counts.sky, counts.rooms, counts.effects, counts.carried, counts.ratios, counts.longest);
    return finish();
}
