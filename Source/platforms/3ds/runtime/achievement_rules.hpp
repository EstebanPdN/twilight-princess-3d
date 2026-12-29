#pragma once
#include "achievements.hpp"
#include <algorithm>
#include <bit>

namespace dusk::achievements {
// Only Progress goes to the SD card. Never carry a jump, boss attempt or
// partial rollstab into the next scene or another save.
struct Attempt {
    bool inJump{}, inCanoe{}, seenStallord{}, morpheelAlive{}, zoraWorn{};
    float startX{}, startZ{};
    int rollKills{}, spins{}, hits{};
    bool invalidDuel{};
};
struct Tracker {
    Progress progress;
    Attempt run;
    bool dirty{};
    std::uint64_t pending{};
    int toast = -1, remaining{};

    void set(Id id, int value = 1) {
        auto& old = progress.value[id];
        if (progress.done(id) || old == value) return;
        old = std::min(value, catalog[id].goal);
        if (progress.done(id) && progress.alerts) pending |= std::uint64_t{1} << id;
        dirty = true;
    }
    int notice(bool visible) {
        if (!progress.alerts) {
            pending = 0;
            remaining = 0;
        }
        if (!visible) return -1;
        if (!remaining && pending) {
            toast = std::countr_zero(pending);
            pending &= pending - 1;
            remaining = 150;
        }
        return remaining > 0 ? (--remaining, toast) : -1;
    }
    void combat(const Signals& s, bool rollstab, bool duel, bool finish) {
        if (s.damaged) set(untouchable, 0);
        // Dusklight counts a kill tick once for the streak, but counts each
        // victim towards a triple rollstab, including simultaneous victims.
        if (s.kill) set(untouchable, progress.value[untouchable] + 1);
        run.rollKills = rollstab ? run.rollKills + s.rollstabKills : 0;
        if (run.rollKills >= 3) set(rollstab_triple);
        if (s.darkhammer) set(dark_hammer_one_hit);
        if (s.arrow) set(bow_100m_hit);
        if (s.cannon) set(friendly_fire);
        if (s.fishing) set(fishing_rod_ganondorf);
        if (s.cucco) set(cucco_control);
        if (!duel) {
            run.spins = run.hits = 0;
            run.invalidDuel = false;
            return;
        }
        if (s.hit && s.knockdown) {
            if (run.hits != 1) run.invalidDuel = true;
            ++run.spins;
            run.hits = 0;
        } else if (s.hit && ++run.hits > 1) {
            run.invalidDuel = true;
        }
        if (finish && !run.invalidDuel && run.spins == 3) set(ganondorf_3hit);
    }
    void finalBlow(int maxLife, int deaths, std::int64_t seconds, bool boots, bool complete) {
        set(hero_of_twilight);
        if (maxLife < 20) set(three_heart_clear);
        if (!deaths) set(no_deaths_clear);
        if (boots) set(heavy_hitter);
        if (complete) set(completionist);
        if (seconds < 12 * 3600) set(speedrun_12h);
        // The upstream display string says six, but its test and key use eight.
        if (seconds < 8 * 3600) set(speedrun_8h);
        if (seconds < 4 * 3600) set(speedrun_4h);
    }
    void jump(bool jumping, bool landed, float x, float z) {
        if (jumping && !run.inJump) {
            run.startX = x;
            run.startZ = z;
        } else if (run.inJump && landed) {
            const float dx = x - run.startX, dz = z - run.startZ;
            if (dx * dx + dz * dz >= 1500.f * 1500.f) set(long_jump_attack);
        }
        run.inJump = jumping;
    }
    void morpheel(bool present, bool dead, bool cleared, bool wearingZora) {
        if (!present) run.zoraWorn = false;
        if (present && dead && run.morpheelAlive && !run.zoraWorn) set(no_fish_suit);
        // The clear flag can precede the death animation. Only enter the
        // attempt on an uncleared file, and keep it until death or despawn.
        run.morpheelAlive = present && !dead && (!cleared || run.morpheelAlive);
        if (run.morpheelAlive && !cleared && wearingZora) run.zoraWorn = true;
    }
    void minigames(int balloon, int roll, bool allClear, int goatMs, int snowMs, int starMs,
                   bool canoe, int score) {
        if (balloon >= 61454) set(plumm_max);
        set(rollgoal_8, roll);
        set(rollgoal_all, allClear ? 64 : roll);
        if (goatMs > 0 && goatMs <= 30000) set(goat_30s);
        if (goatMs > 0 && goatMs <= 20000) set(goat_20s);
        if (goatMs > 0 && goatMs <= 18000) set(goat_18s);
        if (snowMs > 0 && snowMs <= 70000) set(snowboard_70s);
        if (starMs > 0 && starMs <= 40000) set(star_2_under_40s);
        if (starMs > 0 && starMs <= 30000) set(star_2_under_30s);
        if (run.inCanoe && !canoe && score >= 30) set(canoe_perfect);
        run.inCanoe = canoe;
    }
};
} // namespace dusk::achievements
