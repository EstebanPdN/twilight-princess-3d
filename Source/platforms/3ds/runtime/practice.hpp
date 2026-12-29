#pragma once

#include "clock.hpp"
#include "pad_mapping.hpp"
#include "../../../include/helpers/options/debugFlyCam.h"
#include "../../../include/helpers/options/debugFlyCamLockEvents.h"
#include "../../../include/helpers/options/enableMoveLinkCombo.h"
#include "../../../include/helpers/options/enableResetKeybind.h"
#include "../../../include/helpers/options/enableTeleportCombo.h"
#include "../../../include/helpers/options/enableTurboKeybind.h"

namespace dusk::native::practice {
// Game thread only. Use the same two clocks as Dusklight: HOME and sleep
// stop game time; scene overlaps additionally stop IGT, but never RTA.
struct RunTimer {
    using Time = std::int64_t;
    Time startReal{}, startGame{}, loadStart{}, finishedReal{}, finishedGame{};
    bool running{}, loading{};

    void start(Time real, Time game) { *this = {real, game, 0, 0, 0, true, false}; }
    void load(bool begin, Time game) {
        if (!running || loading == begin) return;
        if (begin) loadStart = game;
        else startGame += game - loadStart;
        loading = begin;
    }
    Time rta(Time now) const { return running ? now - startReal : finishedReal; }
    Time igt(Time now) const { return running ? (loading ? loadStart : now) - startGame : finishedGame; }
    void stop(Time real, Time game) {
        finishedReal = rta(real);
        finishedGame = igt(game);
        running = false;
    }
};
inline RunTimer timer;

inline bool moveActive{}, moveBoost{}, flyActive{};
inline int markRoom = -1;
inline unsigned consumed{};
inline std::int64_t resetAt{};
inline float rate = 30;
inline bool lockEvents() { return flyActive && options::debugFlyCamLockEvents; }
inline bool usesSelect() {
    return prefs::speedrunActive || options::enableResetKeybind || options::enableMoveLinkCombo ||
           options::enableTeleportCombo || options::debugFlyCam || options::enableTurboKeybind;
}
inline bool allowAutosave() {
    return !prefs::speedrunActive && !moveActive && !flyActive && !resetAt && rate == 30;
}
inline void leaveScene() {
    moveActive = moveBoost = flyActive = false;
    markRoom = -1;
    resetAt = 0;
}

enum class Action { none, mark, recall, stopTimer, clearTimer, reset };
// Called once per physical sample, never once per catch-up tick. Eat the
// chord until release so releasing SELECT first can't equip/use an item.
inline Action input(unsigned held, unsigned down, bool playable, bool cardIdle, std::int64_t now) {
    constexpr unsigned resetKeys = nativeZL | nativeZR | nativeB;
    consumed &= held;
    rate = 30;
    if (!playable || !options::enableMoveLinkCombo) moveActive = false;
    if (!playable || !options::debugFlyCam) flyActive = false;
    if (!options::enableTeleportCombo) markRoom = -1;
    const unsigned keys = held & 0xffff;
    moveBoost = moveActive && (keys & (nativeZL | nativeZR));
    if (moveBoost) consumed |= keys & (nativeZL | nativeZR);
    if (!playable || !(keys & nativeSelect) || (keys & nativeStart) ||
        (keys & (nativeL | nativeR)) == (nativeL | nativeR)) {
        resetAt = 0;
        return Action::none;
    }
    const unsigned buttons = keys & ~nativeSelect;
    if (options::enableResetKeybind && buttons && !(buttons & ~resetKeys)) {
        consumed |= buttons;
        if (buttons == resetKeys && cardIdle && !moveActive && !flyActive) {
            if (down & nativeB) resetAt = now + 2 * dolphinTickFrequency;
            if (resetAt && now >= resetAt) {
                resetAt = 0;
                return Action::reset;
            }
            return Action::none;
        }
    }
    resetAt = 0;
    if (prefs::speedrunActive && (buttons == nativeZL || buttons == (nativeZL | nativeY) ||
                                 buttons == (nativeZL | nativeDown))) {
        consumed |= buttons;
        if (down & nativeY) return Action::stopTimer;
        if (down & nativeDown) return Action::clearTimer;
    } else if (buttons == nativeY && options::enableMoveLinkCombo && !flyActive) {
        consumed |= buttons;
        if (down & nativeY) moveActive = !moveActive;
    } else if (buttons == nativeX && options::debugFlyCam && !moveActive) {
        consumed |= buttons;
        if (down & nativeX) flyActive = !flyActive;
    } else if (!flyActive && options::enableTeleportCombo && (buttons == nativeUp || buttons == nativeDown)) {
        consumed |= buttons;
        if (down & nativeUp) return Action::mark;
        if (down & nativeDown) return Action::recall;
    } else if (options::enableTurboKeybind && (buttons == nativeL || buttons == nativeR)) {
        consumed |= buttons;
        rate = buttons == nativeR ? 120.f : 7.5f;
    }
    return Action::none;
}
}
