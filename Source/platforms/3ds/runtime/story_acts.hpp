#pragma once

// What only the player does in a scene: the blow that fells a boss, the boomerang that turns a windmill. Each part
// writes what the game's own code writes when that blow lands (its place is named), after a while in which no event
// runs. All that comes before and after is the game's.
#if defined(__3DS__) && !defined(DUSK_GAME_DIAGNOSTICS)
#error a play build has nothing that plays for the player
#endif
#include "story_benchmark.hpp"
#include "Z2AudioLib/Z2AudioMgr.h"
#include "c/c_damagereaction.h"
#include "d/actor/d_a_andsw2.h"
#include "d/actor/d_a_b_bh.h"
#include "d/actor/d_a_b_bq.h"
#include "d/actor/d_a_b_dr.h"
#include "d/actor/d_a_b_ds.h"
#include "d/actor/d_a_b_gm.h"
#include "d/actor/d_a_b_ob.h"
#include "d/actor/d_a_b_yo.h"
#include "d/actor/d_a_b_zant.h"
#include "d/actor/d_a_e_fm.h"
#include "d/actor/d_a_e_gm.h"
#include "d/actor/d_a_obj_bosswarp.h"
#include "d/actor/d_a_obj_life_container.h"
#include "d/actor/d_a_obj_lv4RailWall.h"
#include "d/actor/d_a_obj_swpropeller.h"
#include "d/actor/d_a_obj_swspinner.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "f_op/f_op_actor_iter.h"
#include "f_op/f_op_actor_mng.h"
#include <span>

namespace dusk::native::story {

// The first finished actor of this name that passes the test.
template <class Actor, class Test> Actor* pick(s16 name, Test test) {
    struct Wanted { s16 name; Test& test; } wanted{name, test};
    return static_cast<Actor*>(fopAcIt_Judge([](void* actor, void* data) -> void* {
        const auto& wanted = *static_cast<Wanted*>(data);
        return fopAcM_GetName(actor) == wanted.name && !fpcM_IsCreating(fopAcM_GetID(actor)) &&
               wanted.test(*static_cast<Actor*>(actor)) ? actor : nullptr;
    }, &wanted));
}
template <class Actor> Actor* pick(s16 name) { return pick<Actor>(name, [](Actor&) { return true; }); }

struct Part {
    unsigned wait;  // ticks without an event before it
    bool (*play)(); // false: the scene is not there yet, try again at the next tick
};

// Link is put on the heart container and then on the warp hole: he walks there in the game.
inline bool linkTo(const fopAc_ac_c* place) {
    if (!place) return false;
    auto* link = daPy_getPlayerActorClass();
    link->setPlayerPosAndAngle(&place->current.pos, link->shape_angle.y, TRUE);
    return true;
}
inline constexpr Part heart{60, [] { return linkTo(pick<daObjLife_c>(fpcNm_Obj_LifeContainer_e)); }};
inline constexpr Part hole{60, [] { // it waits for him from ACT_WAIT_WARP on (d_a_obj_bosswarp.cpp actionWaitWarp)
    return linkTo(pick<daObjBossWarp_c>(fpcNm_Obj_BossWarp_e, [](auto& hole) { return hole.mAction == 3; }));
}};

// A map event of the sewers whose area hangs in the air on the wolf's way along the chains (d_a_andsw2.cpp actionOrder).
template <int event> bool sewersView() {
    auto* starter = pick<daAndsw2_c>(fpcNm_ANDSW2_e, [](auto& one) { return one.getEventNo() == event; });
    if (!starter) return false;
    fopAcM_orderOtherEventId(starter, starter->mEventIdx, event, 0xFFFF, 0, 1);
    starter->setActio(daAndsw2_c::ACT_ORDER_e);
    return true;
}

// The gale boomerang (d_a_obj_swpropeller.cpp execute_type_boomerang).
inline bool windmill() {
    auto* propeller = pick<daObjSwPr_c>(fpcNm_Obj_Swpropeller_e);
    if (!propeller) return false;
    ++propeller->field_0x839;
    propeller->mRotateInitSpeed = propeller->mRotateSpeed = 0x2000;
    propeller->mRotateTime = propeller->setRotateTime();
    propeller->mSwDelayTimer = 8;
    return true;
}

// A head swallows a bomb (d_a_b_bh.cpp damage_check), after both the body's eye gets its last cut (d_a_b_bq.cpp b_bq_damage).
template <int head> bool diababaHead() {
    auto* body = pick<b_bq_class>(fpcNm_B_BQ_e);
    auto* plant = body ? static_cast<b_bh_class*>(fopAcM_SearchByID(body->mTentacleIDs[head])) : nullptr;
    if (!plant) return false;
    plant->health = 1;
    plant->mAction = 10; // ACTION_BOMB_EAT
    plant->mMode = 0;
    plant->field_0x69e = 10;
    if (body->field_0x6fd == 0) {
        body->mDemoMode = 20;
        body->field_0x123c = head;
        body->field_0x6fd = 1;
    }
    return true;
}
inline bool diababaBody() {
    auto* body = pick<b_bq_class>(fpcNm_B_BQ_e);
    if (!body || body->mAction == 0 || body->mAction > 2) return false; // ACTION_WAIT or ACTION_ATTACK
    body->mAction = 4; // ACTION_END
    body->mMode = 0;
    body->mDemoMode = 50;
    return true;
}

// The third arrow in the jewel, then the ending blow (d_a_e_fm.cpp damage_check).
inline bool fyrusFalls() {
    auto* boss = pick<e_fm_class>(fpcNm_E_FM_e);
    if (!boss || boss->mAction > 3) return false; // he walks or fights
    boss->mDownCnt = 3;
    boss->mAction = 10; // ACTION_A_DOWN
    boss->mMode = 0;
    boss->health = 50;
    boss->mDemoCamMode = 20;
    boss->mDamageInvulnerabilityTimer = 6;
    return true;
}
inline bool fyrusEnds() {
    auto* boss = pick<e_fm_class>(fpcNm_E_FM_e);
    if (!boss || boss->mAction != 9 || boss->mDamageInvulnerabilityTimer) return false; // ACTION_DOWN
    boss->onCutDownHitFlg();
    return true;
}

// The eye's last cut, on its way home (d_a_b_ob.cpp core_chance), then the last stab in the eel's (fish_move).
inline bool morpheelEye() {
    auto* boss = pick<b_ob_class>(fpcNm_B_OB_e);
    if (!boss || boss->mAction != OB_ACTION_CORE_HAND_MOVE) return false;
    boss->field_0x4744 = 1;
    boss->mAction = OB_ACTION_CORE_CHANCE;
    boss->mMode = 2;
    return true;
}
inline bool morpheelEel() {
    auto* boss = pick<b_ob_class>(fpcNm_B_OB_e);
    if (!boss || (boss->mAction != OB_ACTION_FISH_NORMAL && boss->mAction != OB_ACTION_FISH_VACUME)) return false;
    boss->mHangFinishCount = 3;
    boss->mAction = OB_ACTION_FISH_END;
    boss->mMode = 0;
    boss->mDemoAction = 40;
    return true;
}

// The spinner breaks a part of the spine (d_a_b_ds.cpp damage_check). The third brings the skeleton down.
inline bool stallordSpine() {
    auto* boss = pick<daB_DS_c>(fpcNm_B_DS_e);
    if (!boss || boss->mAction == daB_DS_c::ACT_OPENING_DEMO || boss->mAction == daB_DS_c::ACT_DAMAGE) return false;
    if (boss->bitSw3 != 0xFF) fopAcM_onSwitch(boss, boss->bitSw3);
    boss->mModeTimer = 0;
    boss->mDamageTimer = 50;
    boss->setActionMode(daB_DS_c::ACT_DAMAGE, 0);
    if (boss->mBackboneLevel >= 2) Z2GetAudioMgr()->bgmStop(0x1e, 0);
    return true;
}
inline daB_DS_c* stallordsHead() { // an actor of its own once the skeleton is down
    return pick<daB_DS_c>(fpcNm_B_DS_e, [](auto& one) { return one.arg0 == daB_DS_c::TYPE_BATTLE_2; });
}
// The spinner turns in its slot and the column rises with Link on it (d_a_obj_lv4RailWall.cpp mode_wait).
inline bool stallordColumn() {
    auto* column = pick<daObjLv4Wall_c>(fpcNm_Obj_Lv4RailWall_e);
    auto* boss = stallordsHead();
    if (!column || !boss || !linkTo(column->mpSwSpinner)) return false;
    column->mode_init_move();
    boss->onDemo();
    return true;
}
// The last cut in the skull (mBattle2_damage_check). It lies on the ground then, and home is the place it dies at.
inline bool stallordSkull() {
    auto* boss = stallordsHead();
    if (!boss || boss->mAction == daB_DS_c::ACT_B2_OPENING_DEMO) return false;
    boss->current.pos = boss->home.pos;
    boss->mPlayPatternAnm = false;
    boss->mSoundPos = boss->current.pos;
    Z2GetAudioMgr()->bgmStop(0x1e, 0);
    Z2GetAudioMgr()->bgmStreamPrepare(0x2000048);
    Z2GetAudioMgr()->bgmStreamPlay();
    boss->mSound.startCreatureVoice(Z2SE_EN_DS_END_V, -1);
    boss->setBck(daB_DS_c::ANM_HEAD_DOWN_DAMAGE, 0, 3.0f, 1.0f);
    boss->setActionMode(daB_DS_c::ACT_B2_DEAD, 0);
    return true;
}

// The ball and chain: it breaks her ice piece by piece, and then her (d_a_b_yo.cpp damage_check).
inline bool blizzetaIce() {
    auto* boss = pick<daB_YO_c>(fpcNm_B_YO_e);
    if (!boss || boss->mAction != daB_YO_c::ACT_CHASE) return false;
    boss->mIFrameIronTimer = 20;
    boss->mChillKey = 0;
    if (boss->mModelNo >= 6) boss->setActionMode(daB_YO_c::ACT_SERIOUS_DEMO, 0);
    else {
        dComIfGs_onOneZoneSwitch(6, fopAcM_GetRoomNo(boss));
        boss->setActionMode(daB_YO_c::ACT_CHASE, 1);
    }
    return true;
}
inline bool blizzetaEnds() {
    auto* boss = pick<daB_YO_c>(fpcNm_B_YO_e);
    if (!boss || boss->mAction <= daB_YO_c::ACT_SERIOUS_DEMO || boss->mTgIronSph[0].ChkTgShield()) return false;
    dComIfGs_onOneZoneSwitch(8, fopAcM_GetRoomNo(boss));
    boss->mLastPhaseDamage = 3;
    boss->setIcicleOperate(10);
    boss->setActionMode(daB_YO_c::ACT_DEATH, 0);
    return true;
}

// An arrow in the eye brings her down, the statue's hammer ends her (d_a_b_gm.cpp damage_check), and one arrow the
// small one that runs away (d_a_e_gm.cpp).
inline bool armogohmaFalls() {
    auto* boss = pick<b_gm_class>(fpcNm_B_GM_e);
    if (!boss || boss->mAction >= 10 || boss->current.pos.y <= 1000.0f) return false; // under the ceiling
    boss->mInvincibilityTimer = 5;
    boss->mAction = 10; // ACTION_DAMAGE
    boss->mMode = 0;
    boss->field_0x6c0 = 0.0f;
    return true;
}
inline bool armogohmaEnds() {
    auto* boss = pick<b_gm_class>(fpcNm_B_GM_e);
    if (!boss || boss->mAction != 11 || boss->mMode != 2) return false; // ACTION_DROP, on her back
    boss->mInvincibilityTimer = 6;
    boss->mHitCount = 3;
    boss->mMode = 20;
    boss->mDemoMode = 30;
    pick<daE_GM_c>(fpcNm_E_GM_e, [](auto& young) { // all of them (s_ko_del)
        if (fopAcM_GetParam(&young) == 0) young.InstantKill();
        return false;
    });
    Z2GetAudioMgr()->bgmStop(0x1E, 0);
    for (const u16 effect : {0x8AF6, 0x8AF7, 0x8AF8, 0x8AF9}) dComIfGp_particle_set(effect, &boss->current.pos, nullptr, nullptr);
    return true;
}
inline bool armogohmaSmall() {
    auto* boss = pick<b_gm_class>(fpcNm_B_GM_e);
    auto* small = pick<daE_GM_c>(fpcNm_E_GM_e, [](auto& one) { return fopAcM_GetParam(&one) == 3; }); // TYPE_GOMA
    if (!boss || !small || !boss->mIsDisappear || boss->mDemoMode) return false;
    small->field_0xa74 = 1;
    small->health = 1;
    small->setAction(&daE_GM_c::core_damage);
    return true;
}

// Link pulls him down by the tail with the iron boots, twice (d_a_b_dr.cpp executeTailHit), then the last stab in his
// back (executeWeekHit).
inline bool argorokTail() {
    auto* boss = pick<daB_DR_c>(fpcNm_B_DR_e);
    if (!boss || boss->mActionMode > 10) return false; // ACTION_DAMAGE_DEMO and what follows it
    boss->field_0x7d6 = 1;
    boss->mTimer[0] = 0;
    if (boss->mBreakPartsNo == 0) boss->setActionMode(11, 0); // ACTION_DAMAGE_DEMO
    else {
        if (boss->bitSw != 0xFF) fopAcM_onSwitch(boss, boss->bitSw);
        boss->field_0x7d7 = 0;
        boss->setBck(0x10, 0, 10.0f, 1.0f); // ANM_DR_BOOT_A
        boss->mActionMode = 2; // ACTION_TAIL_HIT
        boss->mMoveMode = 10;
    }
    return true;
}
inline bool argorokBack() {
    auto* boss = pick<daB_DR_c>(fpcNm_B_DR_e);
    if (!boss || boss->mActionMode > 10) return false;
    if (boss->bitSw2 != 0xFF) fopAcM_onSwitch(boss, boss->bitSw2);
    boss->mAllClr();
    boss->mActionMode = 3; // ACTION_WEEK_HIT
    boss->mMoveMode = 1;
    boss->mTimer[2] = 10;
    boss->field_0x7d0 = 0;
    boss->field_0x7d6 = 1;
    boss->health = 1;
    boss->onCutDownHitFlg();
    return true;
}

// The last cut in one of his first five forms (d_a_b_zant.cpp setNextDamageMode): he takes Link to the next arena.
inline bool zantForm() {
    auto* boss = pick<daB_ZANT_c>(fpcNm_B_ZANT_e);
    if (!boss || boss->mFightPhase == daB_ZANT_c::PHASE_OP || boss->mFightPhase >= daB_ZANT_c::PHASE_LAST) return false;
    boss->health = 0;
    boss->mFightCycle = 1;
    return boss->setNextDamageMode(FALSE);
}
// The last cut in his last form (damage_check, executeLastDamage).
inline bool zantEnds() {
    auto* boss = pick<daB_ZANT_c>(fpcNm_B_ZANT_e);
    if (!boss || (boss->mAction != daB_ZANT_c::ACT_LAST_ATTACK && boss->mAction != daB_ZANT_c::ACT_LAST_TIRED)) return false;
    boss->health = 0;
    boss->setActionMode(daB_ZANT_c::ACT_LAST_DAMAGE, 0);
    return true;
}

inline std::span<const Part> partsOf(Act act) {
    static constexpr Part sewers0[]{{60, sewersView<0>}}, sewers1[]{{60, sewersView<1>}}, wind[]{{60, windmill}},
        diababa[]{{150, diababaHead<0>}, {90, diababaHead<1>}, {150, diababaBody}, heart, hole},
        fyrus[]{{150, fyrusFalls}, {30, fyrusEnds}, heart, hole},
        morpheel[]{{150, morpheelEye}, {150, morpheelEel}, heart, hole},
        stallord[]{{150, stallordSpine}, {60, stallordSpine}, {60, stallordSpine}, {60, stallordColumn},
            {150, stallordSkull}, heart},
        blizzeta[]{{150, blizzetaIce}, {60, blizzetaIce}, {60, blizzetaIce}, {60, blizzetaIce}, {60, blizzetaIce},
            {60, blizzetaIce}, {60, blizzetaIce}, {90, blizzetaEnds}, heart, hole},
        armogohma[]{{150, armogohmaFalls}, {60, armogohmaEnds}, {60, armogohmaSmall}, heart, hole},
        argorok[]{{150, argorokTail}, {150, argorokTail}, {150, argorokBack}, heart, hole},
        zant[]{{150, zantForm}, {150, zantForm}, {150, zantForm}, {150, zantForm}, {150, zantForm}, {150, zantEnds}};
    switch (act) {
    case Act::none: break;
    case Act::sewersViewZero: return sewers0;
    case Act::sewersViewOne: return sewers1;
    case Act::windmill: return wind;
    case Act::diababa: return diababa;
    case Act::fyrus: return fyrus;
    case Act::morpheel: return morpheel;
    case Act::stallord: return stallord;
    case Act::blizzeta: return blizzeta;
    case Act::armogohma: return armogohma;
    case Act::argorok: return argorok;
    case Act::zant: return zant;
    default: break;
    }
    return {};
}

}
