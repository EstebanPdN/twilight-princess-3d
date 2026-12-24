#pragma once

// What a test step does and notes after each tick of the game, the same on the console (game_startup.cpp) and in the
// Mac's reference app, so that the two can be compared at the same tick. Diagnostic builds only.
#include "story_acts.hpp"
#include "story_benchmark.hpp"
#include "story_deeds.hpp"
#include "story_seeds.hpp"
#include "d/d_com_inf_game.h"
#include "f_pc/f_pc_manager.h"
#include <cstring>

namespace dusk::native::story {

struct StepTicks {
    const Step* step{}; // set with the step's start state, when no actor of its scene exists yet
    unsigned tick{};    // drawn by the scene's camera, as the pictures are numbered
    bool seeded{};      // DLSEED is written
    bool begun{};       // its scene has run
    unsigned part{};    // of the player's act that comes next
    unsigned calm{};    // ticks without an event since the last part
    bool directed{};    // its scene has no name of its own: the subject is the actor who directs it
};
inline StepTicks stepTicks;

inline void beginStep(const Step* step) {
    stepTicks = {step};
    stepTicks.directed = step && step->chapter.subject && step->chapter.act != Act::none &&
        dStage_searchName(step->chapter.subject);
    beginDeeds();
    // A boss that falls in this step has shown his entrance in another one. The game leaves entrances out when the
    // player tries again, and it leaves the mark on for the next step too. Diababa counts hers down before her heads
    // exist (d_a_b_bq.cpp sets 20).
    cDmr_SkipInfo = step && bossFalls(step->chapter.act) ? 20 : 0;
}

// Link has played every part of the act and the event that runs now is what its actor makes of it.
inline bool acted(const Step& step) {
    return stepTicks.step == &step && stepTicks.directed && stepTicks.part == partsOf(step.chapter.act).size();
}

// The switches that start a scene and that no save keeps: the room clears its own when it starts
// (dStage_roomControl_c::init). On until the scene runs.
inline void holdStarters(const Step& step) {
    const int room = step.start.room;
    if (dComIfGp_roomControl_getZoneNo(room) < 0) return;
    for (const auto& starter : step.chapter.starters)
        for (int number = starter.number; starter.table >= 0 && number < starter.number + starter.count; ++number)
            if (number >= 0x80) dComIfGs_onSwitch(number, room);
}

template <class Log> void afterStepTick(Log&& log) {
    auto& now = stepTicks;
    if (!now.step) return;
    bool runs = dComIfGp_getPlayer(0) != nullptr;
    if (runs && !now.seeded) {
        auto* scene = fpcM_SearchByName(fpcNm_PLAY_SCENE_e);
        runs = scene && !fpcM_IsCreating(fpcM_GetID(scene));
    }
    if (runs) {
        const char* event = dComIfGp_event_runCheck() ? dComIfGp_getPEvtManager()->getRunEventName() : nullptr;
        const char* subject = now.step->chapter.subject;
        now.begun |= event && subject && !std::strcmp(event, subject);
    }
    if (!now.begun) holdStarters(*now.step);
    if (!runs) return;
    if (!now.seeded)
        log("DLSEED 1 %s %08x %d\n", now.step->id,
            unsigned(dPa_control_c::getEmitterManager()->pWd->mRndm.mSeed), fpcBs_NextId % processNumbers);
    now.seeded = true;
    // A new scene stands still until the load's curtain has opened (fopScnRq_phase_Done): three to six ticks on the Mac
    // from run to run. Its actors, its camera and the numbers of its pictures begin together after that.
    auto* camera = dComIfGp_getCamera(0);
    if (!camera || fpcM_IsCreating(fpcM_GetID(camera)) || fpcM_IsPause(camera, 2) || dComIfGp_isPauseFlag()) return;
    ++now.tick;
    const bool calm = !dComIfGp_event_runCheck();
    if (now.step->script == Script::deeds) return deedTick(*now.step, now.tick, calm, log);
    const auto parts = partsOf(now.step->chapter.act);
    if (now.part >= parts.size() || !calm) return;
    if (++now.calm <= parts[now.part].wait || !parts[now.part].play()) return;
    now.calm = 0;
    log("DLACT %u %s %u\n", now.tick, now.step->id, ++now.part);
}

}
