// Native adaptation of Dusklight's local achievement checks (CC0).
#include "achievement_rules.hpp"
#include "achievement_store.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "dev_console.hpp"
#endif
#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_b_gnd.h"
#include "d/actor/d_a_b_ob.h"
#include "d/d_com_inf_game.h"
#include "d/d_item_data.h"
#include "d/d_meter2_info.h"
#include "f_op/f_op_actor_mng.h"
#include <array>

namespace dusk::achievements {
namespace {
Tracker tracker;
Store store;
bool loaded, saveError;
using Flag = dSv_event_flag_c;

void load() {
    if (loaded) return;
    saveError = !store.load(tracker.progress);
    loaded = true;
}
void save() {
    if (!tracker.dirty) return;
    saveError = !store.save(tracker.progress);
    tracker.dirty = false;
}

struct Inventory {
    std::array<u8, 24> item;
    Inventory() {
        for (int i = 0; i < 24; ++i) item[i] = dComIfGs_getItem(i, false);
    }
    bool has(u8 id) const { return std::find(item.begin(), item.end(), id) != item.end(); }
    int filled(int start, int slots) const {
        return slots - std::count(item.begin() + start, item.begin() + start + slots, dItemNo_NONE_e);
    }
};

// Completionist tests the current file, not medals earned across other files.
bool complete(const Inventory& bag) {
    if (dComIfGs_getMaxLife() < 100 || dComIfGs_getPohSpiritNum() < 60 ||
        dComIfGs_getWalletSize() < 2 || dComIfGs_getArrowMax() < 100 ||
        !dComIfGs_isCollectSword(COLLECT_MASTER_SWORD) || !dComIfGs_isCollectShield(COLLECT_HYLIAN_SHIELD) ||
        !dComIfGs_isCollectClothes(KOKIRI_CLOTHES_FLAG) || !dComIfGs_isItemFirstBit(dItemNo_WEAR_ZORA_e) ||
        !dComIfGs_isItemFirstBit(dItemNo_ARMOR_e) || dComIfGs_getCollectSmell() == dItemNo_NONE_e ||
        dComIfGs_checkGetInsectNum() < 24 || !dMeter2Info_getRecieveLetterNum() ||
        bag.filled(SLOT_11, 4) != 4 || bag.filled(SLOT_15, 3) != 3) return false;
    for (int i = 0; i < 4; ++i) if (!dComIfGs_isCollectMirror(i)) return false;
    for (int i = 0; i < 3; ++i) if (!dComIfGs_isCollectCrystal(i)) return false;
    for (int i = 338; i <= 344; ++i) if (!dComIfGs_isEventBit(Flag::saveBitLabels[i])) return false;
    static constexpr struct { int stage, sw; } portals[] = {
        {dStage_SaveTbl_ORDON, 52}, {dStage_SaveTbl_FARON, 71}, {dStage_SaveTbl_FARON, 2},
        {dStage_SaveTbl_GROVE, 100}, {dStage_SaveTbl_FIELD, 21}, {dStage_SaveTbl_ELDIN, 31},
        {dStage_SaveTbl_ELDIN, 21}, {dStage_SaveTbl_FIELD, 99}, {dStage_SaveTbl_FIELD, 3},
        {dStage_SaveTbl_LANAYRU, 10}, {dStage_SaveTbl_LANAYRU, 2}, {dStage_SaveTbl_LANAYRU, 21},
        {dStage_SaveTbl_SNOWPEAK, 21}, {dStage_SaveTbl_DESERT, 21}, {dStage_SaveTbl_DESERT, 40}
    };
    for (auto p : portals) if (!dComIfGs_isSaveSwitch(p.stage, p.sw)) return false;
    if (!bag.has(dItemNo_JEWEL_ROD_e) && !bag.has(dItemNo_JEWEL_BEE_ROD_e) && !bag.has(dItemNo_JEWEL_WORM_ROD_e)) return false;
    if (!bag.has(dItemNo_ANCIENT_DOCUMENT_e) && !bag.has(dItemNo_ANCIENT_DOCUMENT2_e) &&
        !bag.has(dItemNo_AIR_LETTER_e) && !dComIfGs_isEventBit(Flag::F_0302)) return false;
    static constexpr u8 wheel[] = {
        dItemNo_BOOMERANG_e, dItemNo_BOW_e, dItemNo_W_HOOKSHOT_e, dItemNo_SPINNER_e, dItemNo_IRONBALL_e,
        dItemNo_COPY_ROD_e, dItemNo_HVY_BOOTS_e, dItemNo_KANTERA_e, dItemNo_PACHINKO_e,
        dItemNo_HAWK_EYE_e, dItemNo_HORSE_FLUTE_e
    };
    for (auto item : wheel) if (!bag.has(item)) return false;
    for (int i = 0; i < 6; ++i) if (dComIfGs_getFishNum(i)) return true;
    return false;
}

void check(const daAlink_c& link, const char* stage) {
    const auto proc = link.mProcID;
    const bool finish = proc == daAlink_c::PROC_GANON_FINISH;
    const bool rollstab = proc == daAlink_c::PROC_CUT_FINISH && link.mIsRollstab;
    auto* ganon = static_cast<b_gnd_class*>(fopAcM_SearchByName(fpcNm_B_GND_e));
    tracker.combat(signals, rollstab, ganon && !ganon->checkRide(), finish);
    if (signals.letter && fopAcM_SearchByName(fpcNm_B_MGN_e)) tracker.set(email_me);
    const bool playing = link.getDemoMode() == 0;
    tracker.jump(playing && proc == daAlink_c::PROC_CUT_JUMP, playing && proc == daAlink_c::PROC_CUT_JUMP_LAND,
                 link.current.pos.x, link.current.pos.z);

    const int life = dComIfGs_getMaxLife();
    const Inventory bag;
    if (finish) {
        const auto ticks = OSGetTime() - dComIfGs_getSaveStartTime() + dComIfGs_getSaveTotalTime();
        tracker.finalBlow(life, dComIfGs_getDeathCount(), ticks / OS_TIMER_CLOCK,
                          link.checkEquipHeavyBoots(), !tracker.progress.done(completionist) && complete(bag));
    }
    if (!tracker.progress.done(princess_of_bugs)) tracker.set(princess_of_bugs, dComIfGs_checkGetInsectNum());
    tracker.set(all_poes, dComIfGs_getPohSpiritNum());
    if (dComIfGs_getFishNum(1)) tracker.set(hylian_loach);
    int fish = 0, skills = 0;
    for (int i = 0; i < 6; ++i) if (dComIfGs_getFishNum(i)) ++fish;
    for (int i = 338; i <= 344; ++i) if (dComIfGs_isEventBit(Flag::saveBitLabels[i])) ++skills;
    tracker.set(all_fish, fish);
    tracker.set(a_big_heart, life / 5);
    tracker.set(all_bottles, bag.filled(SLOT_11, 4));
    tracker.set(all_hidden_skills, skills);
    if (!tracker.progress.done(all_letters)) tracker.set(all_letters, dMeter2Info_getRecieveLetterNum());
    if (dComIfGs_isEventBit(Flag::saveBitLabels[0x1f9])) {
        tracker.set(cave_of_ordeals);
        if (life < 20) tracker.set(cave_of_ordeals_heartless);
    }
    const int score = dMeter2Info_getNowCount();
    const bool ranch = !std::strcmp(stage, "F_SP00") && score == 20 && dMeter2Info_getMaxCount() == 20;
    const bool snow = !std::strcmp(stage, "F_SP114") && dComIfGs_isEventBit(Flag::F_0481);
    tracker.minigames(dComIfGs_getBalloonScore(), dComIfGs_getEventReg(0xf63f), dComIfGs_isEventBit(Flag::KORO2_ALLCLEAR),
                      ranch ? dMeter2Info_getTimeMs() : 0, snow ? dComIfGs_getRaceGameTime() : 0,
                      dComIfGs_getHookGameTime(), proc >= daAlink_c::PROC_CANOE_RIDE && proc <= daAlink_c::PROC_CANOE_KANDELAAR_POUR, score);
    if (dComIfGs_isEventBit(Flag::F_0758)) tracker.set(steal_from_trill);
    if (dComIfGs_isCollectSword(COLLECT_MASTER_SWORD)) {
        if (!dComIfGs_isEventBit(0x1e08)) tracker.set(early_master_sword);
        if (!dComIfGs_isTransformLV(0)) tracker.set(earliest_master_sword);
    }
    const bool lakebed = dComIfGs_isEventBit(Flag::M_045);
    const auto* boss = static_cast<const b_ob_class*>(fopAcM_SearchByName(fpcNm_B_OB_e));
    tracker.morpheel(boss, boss && boss->mAnmID == 0x14, lakebed, daPy_py_c::checkZoraWearFlg());
    if (bag.has(0)) tracker.set(null_item);
    if (!std::strcmp(stage, "D_MN10A") && !dComIfGs_isEventBit(Flag::F_0265)) {
        if (fopAcM_SearchByName(fpcNm_B_DS_e)) tracker.run.seenStallord = true;
        if (tracker.run.seenStallord && dComIfGp_isEnableNextStage() &&
            !std::strcmp(dComIfGp_getNextStageName(), "F_SP125")) tracker.set(stallord_skip);
    } else tracker.run.seenStallord = false;
    if (lakebed && !dComIfGs_isDarkClearLV(2)) tracker.set(lakebed_before_lanayru);
    if (dComIfGs_isEventBit(Flag::F_0278) && !dComIfGs_isEventBit(Flag::M_031)) tracker.set(early_hidden_village);
    if (dComIfGs_isEventBit(Flag::M_022) && !bag.has(dItemNo_BOOMERANG_e)) tracker.set(forest_temple_no_boomerang);
    if (bag.has(dItemNo_W_HOOKSHOT_e) && !bag.has(dItemNo_COPY_ROD_e) && !bag.has(dItemNo_COPY_ROD_2_e)) tracker.set(early_city);
    if (!dComIfGs_isEventBit(Flag::M_018) && (dComIfGs_isSaveSwitch(dStage_SaveTbl_ELDIN, 31) ||
        (dStage_stagInfo_GetSaveTbl(dComIfGp_getStageStagInfo()) == dStage_SaveTbl_ELDIN && dComIfGs_isSaveSwitch(31))))
        tracker.set(early_kakariko);
}
} // namespace

void tick() {
#if defined(DUSK_GAME_DIAGNOSTICS)
    // Automatic room tours use synthetic saves and controller input.
    if (native::devConsoleTourRunning()) {
        tracker.run = {};
        signals = {};
        return;
    }
#endif
    const auto* link = static_cast<const daAlink_c*>(daPy_getPlayerActorClass());
    const char* stage = dComIfGp_getStartStageName();
    if (!link || !dComIfGp_getStageStagInfo()) {
        tracker.run = {};
    } else if (!std::strcmp(stage, "F_SP102") && dComIfGp_getStartStageLayer() == 10) {
        // Never inspect the opening demo's synthetic inventory as a save.
        tracker.run = {};
        if (link->getDemoMode() == 1 && fopAcM_SearchByName(fpcNm_TITLE_e)) {
            load();
            tracker.set(back_in_time);
        }
    } else {
        load();
        check(*link, stage);
    }
    signals = {};
    save();
}

void toggleAlerts() {
    load();
    tracker.progress.alerts ^= 1;
    tracker.dirty = true;
    save();
}
void snapshot(Progress& progress, bool& error, int& toast, bool visible) {
    progress = tracker.progress;
    error = saveError;
    toast = tracker.notice(visible);
}
} // namespace dusk::achievements
