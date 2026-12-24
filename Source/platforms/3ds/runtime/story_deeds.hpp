#pragma once

// What a player does all the time and no scene shows: cut grass, smash a pumpkin or a pot, lift it and throw it, roll
// into it, use an item, fell an enemy. A step of deeds stands Link before one thing after another and presses the
// buttons at fixed ticks; what comes of it is the game's. DLDEED notes the tick at which each one begins, acts and
// ends, so that the first time's cost can be found in the times of the pictures and the same moment on the Mac.
#if defined(__3DS__) && !defined(DUSK_GAME_DIAGNOSTICS)
#error a play build has nothing that plays for the player
#endif
#include "story_benchmark.hpp"
#include "SSystem/SComponent/c_lib.h"
#include "SSystem/SComponent/c_math.h"
#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_grass.h"
#include "d/actor/d_a_player.h"
#include "d/actor/d_flower.h"
#include "d/actor/d_grass.h"
#include "d/d_camera.h"
#include "d/d_com_inf_game.h"
#include "d/d_item.h"
#include "f_op/f_op_actor_iter.h"
#include "f_op/f_op_actor_mng.h"
#include "f_op/f_op_camera_mng.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <dolphin/pad.h>
#include <span>

namespace dusk::native::story {

struct Key { std::uint8_t from, to; std::uint16_t buttons; }; // held at ticks [from, to) of the move
enum class Stick : std::uint8_t { still, ahead, back, round };
struct Move {
    float away;           // from the thing to where Link stands, facing it
    std::uint16_t length; // ticks, what follows of it included
    std::array<Key, 4> keys{};
    Stick stick{};        // at ticks [from, to)
    std::uint8_t from{}, to{};
    bool bare{};          // with the sword put away first
};
static_assert(keyA == PAD_BUTTON_A && keyB == PAD_BUTTON_B && keyX == PAD_BUTTON_X && keyY == PAD_BUTTON_Y &&
    keyL == PAD_TRIGGER_L && keyR == PAD_TRIGGER_R);
inline constexpr Move
    cut{75, 90, {{{0, 3, keyB}, {12, 15, keyB}, {24, 27, keyB}, {36, 39, keyB}}}}, // the sword; as the wolf, a bite
    chop{130, 90, {{{4, 7, keyB}, {20, 23, keyB}, {36, 39, keyB}}}, Stick::ahead, 0, 42}, // running: from above, low enough for a pumpkin
    spin{75, 80, {{{9, 12, keyB}}}, Stick::round, 0, 9},                           // the stick once round, then the sword
    leap{190, 80, {{{0, 34, keyL}, {8, 11, keyA}}}},
    heave{75, 130, {{{0, 3, keyA}, {60, 63, keyA}}}, Stick::ahead, 40, 72, true},  // lift it, three steps, throw it
    roll{330, 80, {{{14, 17, keyA}}}, Stick::ahead, 0, 34},
    pass{160, 70, {}, Stick::ahead, 0, 40, true},                                  // over it: an item that lies there
    open{95, 200, {{{0, 3, keyA}}}, Stick::still, 0, 0, true},
    read{100, 120, {{{0, 3, keyA}}}, Stick::still, 0, 0, true},                    // a sign, from its front; it stays for the next deed
    use{150, 90, {{{0, 3, keyX}}}},
    shoot{520, 120, {{{0, 34, keyX}, {100, 103, keyA}}}},                          // held, aimed ahead, let go; the bow put away
    bomb{90, 230, {{{0, 3, keyX}, {44, 47, keyA}}}, Stick::back, 54, 94, true},    // laid down, and away from it
    swing{230, 190, {{{0, 80, keyX}, {150, 153, keyX}}}},                          // the ball on its chain: round and round, thrown, put away
    ride{100, 190, {{{0, 3, keyX}, {50, 53, keyA}, {90, 93, keyA}, {150, 153, keyX}}}, Stick::ahead, 16, 120}, // the spinner
    swim{0, 170, {{{50, 53, keyA}, {80, 83, keyA}}}, Stick::ahead, 30, 150},
    dive{0, 230, {{{30, 150, keyA}}}, Stick::ahead, 60, 200},
    fish{0, 290, {{{0, 3, keyX}, {45, 48, keyX}, {250, 253, keyA}}}}, // the rod out, the cast, the rod put away
    dash{700, 110, {{{12, 15, keyA}, {40, 43, keyA}, {68, 71, keyA}}}, Stick::ahead, 0, 90},
    dig{12, 170, {{{0, 3, keyX}, {40, 43, keyY}, {150, 153, keyX}}}},              // the wolf's senses, dig, senses off
    sense{100, 120, {{{0, 3, keyX}, {90, 93, keyX}}}};

// Things that are not actors, or not one kind of actor.
inline constexpr s16 nothing = -1, blades = -2, blossoms = -3, foes = -4, deep = -5, shore = -6, wall = -7; // -5: over deep water
struct Deed {
    const Move& move;
    s16 thing;           // process name, or one of the above
    std::uint8_t times;  // with another thing of the kind each time
    std::uint8_t item{}; // on X
};

struct DeedState {
    unsigned deed{}, time{}, number{}; // which one, how often already, and all of them counted
    unsigned tick{};                   // of this one; 0: it has to be chosen
    fpc_ProcID actor{};
    cXyz place{}, start{};
    unsigned before{};                 // blades or blossoms still standing
    std::array<fpc_ProcID, 48> done{}; // things already used
    unsigned doneCount{};
    float size{};                      // the thing's; a broken pumpkin grows again from nothing
    std::array<cXyz, 32> mown{};       // where grass was cut
    unsigned mownCount{};
};
inline DeedState deedState;
inline constexpr unsigned deedArrival = 90, deedRest = 45; // ticks before the first one, and with Link standing before each

inline unsigned plantsLeft(s16 thing) {
    unsigned count = 0;
    if (thing == blades) {
        if (auto* grass = daGrass_c::getGrass())
            for (const auto& blade : grass->m_data) count += blade.m_state && blade.field_0x02 >= 0;
    } else if (auto* flowers = daGrass_c::getFlower()) {
        for (const auto& flower : flowers->m_data) count += flower.m_state && !(flower.m_state & 8);
    }
    return count;
}

// The place where most plants stand within a sword's reach, away from those already cut. Every 64th part of them is
// looked at: all against all would cost 1,500 x 1,500 distances in one tick.
inline bool thickest(s16 thing, const cXyz& from, cXyz& place) {
    const auto look = [&](const auto& plants, auto&& stands) {
        unsigned most = 0;
        float nearest = 0;
        const unsigned count = std::size(plants), step = std::max(1u, count / 64);
        for (unsigned i = 0; i < count; i += step) {
            const auto& one = plants[i];
            if (!stands(one)) continue;
            const auto& mown = deedState.mown;
            if (std::any_of(mown.begin(), mown.begin() + deedState.mownCount,
                    [&](const cXyz& old) { return old.abs2(one.m_pos) < 260.0f * 260.0f; })) continue;
            if (deedState.start.abs2XZ(one.m_pos) > 30000.0f * 30000.0f) continue; // the next field begins somewhere
            unsigned near = 0;
            for (const auto& other : plants) near += stands(other) && one.m_pos.abs2(other.m_pos) < 130.0f * 130.0f;
            const float distance = from.abs2(one.m_pos);
            if (near > most || (near == most && near && distance < nearest)) most = near, nearest = distance, place = one.m_pos;
        }
        return most != 0;
    };
    if (thing == blades) {
        auto* grass = daGrass_c::getGrass();
        return grass && look(grass->m_data, [](const dGrass_data_c& one) { return one.m_state && one.field_0x02 >= 0; });
    }
    auto* flowers = daGrass_c::getFlower();
    return flowers && look(flowers->m_data, [](const dFlower_data_c& one) { return one.m_state && !(one.m_state & 8); });
}

// The nearest one of the kind that Link has not used yet, in his room.
inline fopAc_ac_c* nearestThing(s16 thing, const cXyz& from) {
    struct Search { s16 thing; const cXyz& from; fopAc_ac_c* best; float distance; } search{thing, from, nullptr, 0};
    fopAcIt_Executor([](void* process, void* data) -> int {
        auto& search = *static_cast<Search*>(data);
        auto* actor = static_cast<fopAc_ac_c*>(process);
        const auto id = fopAcM_GetID(actor);
        if (fpcM_IsCreating(id) || fopAcM_GetRoomNo(actor) != dComIfGp_roomControl_getStayNo()) return 1;
        if (search.thing == foes ? fopAcM_GetGroup(actor) != fopAc_ENEMY_e || actor->health <= 0
                                 : fopAcM_GetName(actor) != search.thing) return 1;
        if (fopAcM_checkCarryNow(actor)) return 1;
        const auto& done = deedState.done;
        if (std::find(done.begin(), done.begin() + deedState.doneCount, id) != done.begin() + deedState.doneCount) return 1;
        const float distance = search.from.abs2(actor->current.pos);
        if (!search.best || distance < search.distance) search.best = actor, search.distance = distance;
        return 1;
    }, &search);
    return search.best;
}

// Whether the way ahead of him, towards (-x, -z), ends in an abyss before a wall does.
inline bool falls(const cXyz& spot, float x, float z, float length) {
    for (float way = 75.0f; way <= length; way += 75.0f) {
        cXyz chest(spot.x, spot.y + 60.0f, spot.z), there(spot.x - way * x, spot.y + 60.0f, spot.z - way * z);
        if (fopAcM_lc_c::lineCheck(&chest, &there, daPy_getPlayerActorClass())) return false;
        if (!fopAcM_gc_c::gndCheck(&there) || fopAcM_gc_c::getGroundY() < spot.y - 200.0f) return true;
    }
    return false;
}

// Link stands `away` from the place on ground of its height with nothing in between, as near as possible to the side
// he comes from, and looks at it; the camera behind him.
inline bool standBefore(const cXyz& place, float away, float height, const s16* front = nullptr) {
    auto* link = daPy_getPlayerActorClass();
    const s16 side = front ? *front : cLib_targetAngleY(&place, &link->current.pos);
    for (int turn = 0; turn < (front ? 1 : 16); ++turn) {
        const s16 angle = side + (turn & 1 ? -0x1000 : 0x1000) * ((turn + 1) / 2);
        const float x = cM_ssin(angle), z = cM_scos(angle);
        cXyz spot(place.x + away * x, place.y + 100.0f, place.z + away * z);
        if (!fopAcM_gc_c::gndCheck(&spot)) continue;
        const float ground = fopAcM_gc_c::getGroundY();
        if (std::abs(ground - place.y) > height) continue;
        if (fopAcM_wt_c::waterCheck(&spot) && fopAcM_wt_c::getWaterY() > ground + 20.0f) continue;
        spot.y = ground;
        const float edge = front ? 90.0f : 30.0f; // a chest is a wall itself
        cXyz chest(spot.x, ground + 60.0f, spot.z), thing(place.x + edge * x, place.y + 60.0f, place.z + edge * z);
        if (fopAcM_lc_c::lineCheck(&chest, &thing, link)) continue;
        if (falls(spot, x, z, away + 150.0f)) continue;
        link->setPlayerPosAndAngle(&spot, s16(angle + 0x8000), TRUE);
        cXyz center(spot.x, ground + 110.0f, spot.z), eye(spot.x + 320.0f * x, ground + 200.0f, spot.z + 320.0f * z);
        if (fopAcM_lc_c::lineCheck(&center, &eye, link)) {
            const cXyz wall = fopAcM_lc_c::getCross();
            eye = center + (wall - center) * 0.85f;
        }
        dComIfGp_getCamera(0)->mCamera.Reset(center, eye);
        return true;
    }
    return false;
}

// The nearest wall, trunk or fence with room to run at it.
inline bool atWall(float away, cXyz& place) {
    auto* link = daPy_getPlayerActorClass();
    const cXyz from = link->current.pos + cXyz(0, 60.0f, 0);
    std::array<cXyz, 32> walls;
    std::array<float, 32> ways;
    for (int turn = 0; turn < 32; ++turn) {
        const s16 angle = s16(link->shape_angle.y + turn * 0x800);
        cXyz start = from, end = from + cXyz(3000.0f * cM_ssin(angle), 0, 3000.0f * cM_scos(angle));
        ways[turn] = 0;
        if (!fopAcM_lc_c::lineCheck(&start, &end, link)) continue;
        walls[turn] = fopAcM_lc_c::getCross();
        ways[turn] = from.absXZ(walls[turn]);
    }
    for (int tries = 0; tries < 32; ++tries) {
        int best = -1;
        for (int turn = 0; turn < 32; ++turn) if (ways[turn] > away && (best < 0 || ways[turn] < ways[best])) best = turn;
        if (best < 0) return false;
        ways[best] = 0;
        const auto& mown = deedState.mown;
        if (std::any_of(mown.begin(), mown.begin() + deedState.mownCount,
                [&](const cXyz& old) { return old.abs2XZ(walls[best]) < 300.0f * 300.0f; })) continue;
        const s16 side = cLib_targetAngleY(&walls[best], &link->current.pos);
        place = cXyz(walls[best].x, walls[best].y - 60.0f, walls[best].z);
        if (!standBefore(place, away, 80.0f, &side)) continue;
        if (deedState.mownCount < deedState.mown.size()) deedState.mown[deedState.mownCount++] = place;
        return true;
    }
    return false;
}

// Over water: `deep`, Link falls into it; `shore`, he stands by it and looks at it. The nearest place, ring after ring.
inline bool atWater(s16 thing, cXyz& place) {
    auto* link = daPy_getPlayerActorClass();
    const cXyz from = link->current.pos;
    const auto depth = [&](float x, float z, float& level, float& ground) {
        cXyz high(x, from.y + 1500.0f, z);
        if (!fopAcM_gc_c::gndCheck(&high)) return 0.0f;
        ground = fopAcM_gc_c::getGroundY();
        for (int step = 0; step < 6; ++step) { // the game looks for a surface within 500 units of the height given
            cXyz around(x, ground + 500.0f + 1000.0f * step, z);
            if (!fopAcM_wt_c::waterCheck(&around)) continue;
            level = fopAcM_wt_c::getWaterY();
            return level - ground;
        }
        return 0.0f;
    };
    for (float ring = 300.0f; ring < 12000.0f; ring += 300.0f) for (int turn = 0; turn < 32; ++turn) {
        s16 angle = s16(link->shape_angle.y + turn * 0x800);
        float x = cM_ssin(angle), z = cM_scos(angle);
        cXyz spot(from.x + ring * x, 0, from.z + ring * z);
        float level = 0, ground = 0;
        const float deepness = depth(spot.x, spot.z, level, ground);
        if (thing == deep) {
            if (deepness < 260.0f || std::any_of(deedState.mown.begin(), deedState.mown.begin() + deedState.mownCount,
                    [&](const cXyz& old) { return old.abs2XZ(spot) < 900.0f * 900.0f; })) continue;
            spot.y = level + 60.0f;
        } else {
            if (deepness > 0) continue;
            spot.y = from.y + 1500.0f; // the height the depth was taken from
            if (!fopAcM_gc_c::gndCheck(&spot)) continue;
            spot.y = fopAcM_gc_c::getGroundY();
            bool flat = true; // room to stand: no edge of a pier, no slope that ends in the water
            for (int side = 0; side < 8 && flat; ++side) {
                cXyz by(spot.x + 90.0f * cM_ssin(side * 0x2000), spot.y + 100.0f, spot.z + 90.0f * cM_scos(side * 0x2000));
                flat = fopAcM_gc_c::gndCheck(&by) && std::abs(fopAcM_gc_c::getGroundY() - spot.y) < 45.0f;
            }
            if (!flat) continue;
            bool wet = false; // the water may lie on any side: the search begins on the land or in the lake
            for (int side = 0; side < 8 && !wet; ++side) {
                angle = s16(turn * 0x800 + side * 0x2000);
                x = cM_ssin(angle), z = cM_scos(angle);
                float before = 0, bed = 0;
                wet = depth(spot.x + 260.0f * x, spot.z + 260.0f * z, before, bed) >= 80.0f && std::abs(before - spot.y) <= 120.0f;
            }
            if (!wet) continue;
        }
        place = spot + cXyz(400.0f * x, 0, 400.0f * z);
        link->setPlayerPosAndAngle(&spot, angle, TRUE);
        dComIfGp_getCamera(0)->mCamera.Reset(spot + cXyz(0, 110.0f, 0), spot + cXyz(-320.0f * x, 200.0f, -320.0f * z));
        if (deedState.mownCount < deedState.mown.size()) deedState.mown[deedState.mownCount++] = spot;
        return true;
    }
    return false;
}

inline void putOnX(u8 item) {
    const auto slotOf = [](u8 item) {
        for (int slot = SLOT_0; slot <= SLOT_23; ++slot)
            if (dComIfGs_getItem(slot, false) == item) return slot;
        return -1;
    };
    if (slotOf(item) < 0) {
        if (item == dItemNo_NORMAL_BOMB_e) dComIfGs_setEmptyBombBag(item, 30);
        else execItemGet(item);
    }
    dComIfGs_setArrowNum(30);
    dComIfGs_setPachinkoNum(50);
    if (const int slot = slotOf(item); slot >= 0 && dComIfGs_getSelectItemIndex(SELECT_ITEM_X) != slot)
        dComIfGs_setSelectItemIndex(SELECT_ITEM_X, u8(slot));
}

inline std::span<const Deed> deedsOf(Act act) {
    static constexpr Deed ordon[]{{cut, blades, 3}, {spin, blades, 2}, {leap, blades, 1}, {cut, blossoms, 1},
        {chop, fpcNm_OBJ_PUMPKIN_e, 3}, {heave, fpcNm_OBJ_PUMPKIN_e, 2}, {roll, fpcNm_OBJ_PUMPKIN_e, 1},
        {spin, fpcNm_OBJ_PUMPKIN_e, 1}, {heave, fpcNm_Obj_Stone_e, 2}, {cut, fpcNm_Obj_Stone_e, 1},
        {use, nothing, 2, dItemNo_KANTERA_e}, {shoot, nothing, 1, dItemNo_BOOMERANG_e},
        {shoot, fpcNm_OBJ_PUMPKIN_e, 2, dItemNo_BOOMERANG_e}, {bomb, blades, 1, dItemNo_NORMAL_BOMB_e},
        {bomb, blossoms, 1, dItemNo_NORMAL_BOMB_e}, {bomb, fpcNm_OBJ_PUMPKIN_e, 2, dItemNo_NORMAL_BOMB_e},
        {shoot, fpcNm_OBJ_PUMPKIN_e, 2, dItemNo_BOW_e}, {read, fpcNm_OBJ_KANBAN2_e, 2}, {cut, fpcNm_OBJ_KANBAN2_e, 1},
        {fish, shore, 1, dItemNo_FISHING_ROD_1_e}},
    ranch[]{{cut, fpcNm_NPC_KAKASHI_e, 1}, {roll, wall, 2}, {heave, fpcNm_Obj_Stone_e, 3}, {shoot, fpcNm_OBJ_ITAMATO_e, 2, dItemNo_PACHINKO_e},
        {shoot, fpcNm_OBJ_ITAMATO_e, 2, dItemNo_BOW_e}, {shoot, nothing, 2, dItemNo_W_HOOKSHOT_e},
        {swing, nothing, 2, dItemNo_IRONBALL_e}, {ride, nothing, 2, dItemNo_SPINNER_e}, {use, nothing, 2, dItemNo_COPY_ROD_e},
        {use, nothing, 2, dItemNo_HVY_BOOTS_e}, {cut, blades, 2}},
    kakariko[]{{heave, fpcNm_Obj_Carry_e, 2}, {chop, fpcNm_Obj_Carry_e, 1}, {spin, fpcNm_Obj_Carry_e, 1},
        {bomb, fpcNm_Obj_Carry_e, 1, dItemNo_NORMAL_BOMB_e}, {shoot, fpcNm_Obj_Carry_e, 1, dItemNo_BOOMERANG_e},
        {roll, fpcNm_Obj_Carry_e, 1}, {read, fpcNm_OBJ_KANBAN2_e, 2}, {cut, fpcNm_OBJ_KANBAN2_e, 2}, {roll, wall, 2},
        {cut, blades, 2}, {swing, nothing, 1, dItemNo_IRONBALL_e}},
    woods[]{{cut, blades, 4}, {spin, blades, 2}, {cut, foes, 3}, {spin, foes, 1}, {leap, foes, 2},
        {shoot, foes, 1, dItemNo_BOOMERANG_e}, {shoot, foes, 1, dItemNo_W_HOOKSHOT_e}, {bomb, foes, 1, dItemNo_NORMAL_BOMB_e},
        {swing, foes, 1, dItemNo_IRONBALL_e}, {open, fpcNm_TBOX_e, 2}, {use, nothing, 2, dItemNo_KANTERA_e}},
    field[]{{cut, blades, 3}, {spin, blades, 1}, {cut, foes, 3}, {leap, foes, 2}, {spin, foes, 1},
        {shoot, foes, 2, dItemNo_BOW_e}, {bomb, foes, 1, dItemNo_NORMAL_BOMB_e}, {pass, fpcNm_ITEM_e, 3},
        {open, fpcNm_TBOX_e, 1}, {ride, nothing, 1, dItemNo_SPINNER_e}},
    lake[]{{swim, deep, 2}, {dive, deep, 2}, {swim, deep, 1, dItemNo_HVY_BOOTS_e}, {fish, shore, 1, dItemNo_FISHING_ROD_1_e},
        {chop, fpcNm_Obj_Carry_e, 2}, {heave, fpcNm_Obj_Carry_e, 2}, {open, fpcNm_TBOX_e, 1}, {cut, blades, 1}, {pass, fpcNm_ITEM_e, 2}},
    dungeon[]{{chop, fpcNm_Obj_Carry_e, 2}, {heave, fpcNm_Obj_Carry_e, 2}, {roll, fpcNm_Obj_Carry_e, 1},
        {spin, fpcNm_Obj_Carry_e, 1}, {bomb, fpcNm_Obj_Carry_e, 1, dItemNo_NORMAL_BOMB_e},
        {shoot, fpcNm_Obj_Carry_e, 1, dItemNo_BOW_e}, {cut, foes, 2}, {leap, foes, 1}, {spin, foes, 1},
        {open, fpcNm_TBOX_e, 2}, {cut, blades, 1}},
    wolf[]{{cut, blades, 3}, {spin, blades, 1}, {cut, fpcNm_OBJ_PUMPKIN_e, 2}, {cut, fpcNm_Obj_Carry_e, 2}, {cut, foes, 3},
        {leap, foes, 1}, {dash, nothing, 2}, {sense, nothing, 2}, {dig, fpcNm_Obj_Digpl_e, 2}, {swim, deep, 1}};
    switch (act) {
    case Act::ordonDeeds: return ordon;
    case Act::ranchDeeds: return ranch;
    case Act::kakarikoDeeds: return kakariko;
    case Act::woodsDeeds: return woods;
    case Act::fieldDeeds: return field;
    case Act::lakeDeeds: return lake;
    case Act::dungeonDeeds: return dungeon;
    case Act::wolfDeeds: return wolf;
    default: return {};
    }
}

inline void beginDeeds() {
    deedState = {};
    deedPad = {};
    deedsDone = false;
}

// After each tick without an event: the buttons of the next one.
template <class Log> void deedTick(const Step& step, unsigned tick, bool calm, Log&& log) {
    auto& now = deedState;
    const auto deeds = deedsOf(step.chapter.act);
    deedPad = {};
    if (deeds.empty() || deedsDone || !calm || (!now.number && tick < deedArrival)) return;
    auto* link = daPy_getPlayerActorClass();
    if (!now.number) {
        now.start = link->current.pos;
        if (step.chapter.act == Act::wolfDeeds) dComIfGs_onEventBit(dSv_event_flag_c::F_0550); // Midna has taught the senses
    }
    while (!now.tick) {
        if (now.deed == deeds.size()) {
            deedsDone = true;
            log("DLDEED %u %s 0 done\n", tick, step.id);
            return;
        }
        const auto& deed = deeds[now.deed];
        now.actor = fpcM_ERROR_PROCESS_ID_e;
        now.place = link->current.pos + cXyz(200.0f * cM_ssin(link->shape_angle.y), 0, 200.0f * cM_scos(link->shape_angle.y));
        bool found = deed.thing == nothing;
        const unsigned tried = now.doneCount;
        if (deed.thing == deep || deed.thing == shore) found = atWater(deed.thing, now.place);
        else if (deed.thing == wall) found = atWall(deed.move.away, now.place);
        else if (found) /* nothing to look for */;
        else
        if (deed.thing == blades || deed.thing == blossoms) {
            while (!found && now.mownCount < now.mown.size() && thickest(deed.thing, link->current.pos, now.place)) {
                now.mown[now.mownCount++] = now.place;
                found = standBefore(now.place, deed.move.away, 60.0f);
            }
        } else while (!found && now.doneCount < now.done.size()) {
            auto* actor = nearestThing(deed.thing, link->current.pos);
            if (!actor) break;
            now.actor = now.done[now.doneCount++] = fopAcM_GetID(actor);
            now.place = actor->current.pos;
            found = standBefore(now.place, deed.move.away, deed.thing == foes ? 200.0f : 80.0f,
                deed.thing == fpcNm_TBOX_e || &deed.move == &read ? &actor->shape_angle.y : nullptr); // from its front only
            now.size = actor->scale.x;
            if (found && deed.thing == foes) actor->health = 1; // one blow fells it
            if (found && &deed.move == &read) --now.doneCount;
        }
        ++now.number;
        if (!found) { // no more of them, or none he can reach
            log("DLDEED %u %s %u none %d after %u\n", tick, step.id, now.number, deed.thing, now.doneCount - tried);
            ++now.deed;
            now.time = 0;
            continue;
        }
        if (deed.item) putOnX(deed.item);
        if (deed.move.bare) static_cast<daAlink_c*>(link)->deleteEquipItem(FALSE, FALSE); // A lifts what lies before him
        dComIfGs_setLife(dComIfGs_getMaxLife()); // bare hands, or the wolf's teeth, against many of them
        now.before = plantsLeft(deed.thing);
        now.tick = 1;
        log("DLDEED %u %s %u begin %d %u %.0f %.0f %.0f\n", tick, step.id, now.number, deed.thing, now.time,
            now.place.x, now.place.y, now.place.z);
    }
    const auto& deed = deeds[now.deed];
    const unsigned at = now.tick++;
    if (at < deedRest) return;
    if (at == deedRest) log("DLDEED %u %s %u act\n", tick, step.id, now.number);
    const unsigned t = at - deedRest;
    if (t >= deed.move.length) {
        const bool plants = deed.thing == blades || deed.thing == blossoms;
        const auto* thing = now.actor != fpcM_ERROR_PROCESS_ID_e ? fopAcM_SearchByID(now.actor) : nullptr;
        const unsigned done = plants ? now.before - std::min(now.before, plantsLeft(deed.thing))
                                     : now.actor != fpcM_ERROR_PROCESS_ID_e &&
            (!thing || thing->scale.x < 0.95f * now.size || (deed.thing == foes && thing->health <= 0));
        log("DLDEED %u %s %u end %u\n", tick, step.id, now.number, done);
        now.tick = 0;
        if (++now.time == deed.times) now.time = 0, ++now.deed;
        return;
    }
    for (const auto& key : deed.move.keys)
        if (t >= key.from && t < key.to) deedPad.buttons |= key.buttons;
    if (t < deed.move.from || t >= deed.move.to) return;
    if (deed.move.stick == Stick::round) {
        deedPad.x = std::int16_t(150.0f * cM_ssin(s16(t * 0x2000)));
        deedPad.y = std::int16_t(150.0f * cM_scos(s16(t * 0x2000)));
    } else {
        const auto& view = dComIfGp_getCamera(0)->view.lookat;
        const float way = deed.move.stick == Stick::back ? -1.0f : 1.0f;
        steer(way * (now.place.x - link->current.pos.x), way * (now.place.z - link->current.pos.z), view.center.x - view.eye.x,
            view.center.z - view.eye.z, deedPad.x, deedPad.y);
    }
}

}
