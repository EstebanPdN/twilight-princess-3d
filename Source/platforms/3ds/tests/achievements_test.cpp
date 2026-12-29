#include "../runtime/achievement_rules.hpp"
#include "../runtime/achievement_store.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>

using namespace dusk::achievements;

int main(int argc, char** argv) {
    assert(argc == 2);
    std::filesystem::current_path(argv[1]);
    std::filesystem::create_directories("sdmc:/3ds/zeldatp");
    Tracker t;
    Store store;
    assert(store.load(t.progress));
    t.set(all_poes, 59);
    assert(!t.progress.done(all_poes) && t.notice(true) == -1);
    t.set(all_poes, 10); // switch files
    assert(t.progress.value[all_poes] == 10);
    t.set(all_poes, 61);
    t.set(all_poes, 0);
    assert(t.progress.value[all_poes] == 60);
    t.set(all_letters, 16);
    assert(t.notice(false) == -1);
    for (int frame = 0; frame < 150; ++frame) assert(t.notice(true) == all_poes);
    assert(t.notice(true) == all_letters);
    t.progress.alerts = 0;
    t.set(all_fish, 6);
    assert(t.progress.done(all_fish) && t.notice(true) == -1);
    t.progress.alerts = 1;
    t.set(all_fish, 6);
    assert(t.notice(true) == -1);

    Signals kills{.kill = true, .rollstabKills = 2};
    t.combat(kills, true, false, false);
    t.combat({}, false, false, false);
    t.combat(kills, true, false, false);
    assert(!t.progress.done(rollstab_triple) && t.progress.value[untouchable] == 2);
    t.combat({.damaged = true, .kill = true, .rollstabKills = 1}, true, false, false);
    assert(t.progress.done(rollstab_triple) && t.progress.value[untouchable] == 1);
    for (int i = 1; i < 25; ++i) t.combat(kills, false, false, false);
    t.combat({.damaged = true}, false, false, false);
    assert(t.progress.done(untouchable));
    t.jump(true, false, 0, 0);
    t.jump(false, false, 1000, 0); // cancelled
    t.jump(false, true, 1500, 0);
    assert(!t.progress.done(long_jump_attack));
    t.jump(true, false, 0, 0);
    t.jump(true, false, 900, 500);
    t.jump(false, true, 900, 1200);
    assert(t.progress.done(long_jump_attack));

    // One extra hit invalidates the entire duel, but not the next attempt.
    for (int attempt = 0; attempt < 2; ++attempt) {
        t.combat({}, false, false, false);
        if (!attempt) t.combat({.hit = true}, false, true, false);
        for (int i = 0; i < 3; ++i) {
            t.combat({.hit = true}, false, true, false);
            t.combat({.hit = true, .knockdown = true}, false, true, false);
        }
        t.combat({}, false, true, true);
        assert(t.progress.done(ganondorf_3hit) == bool(attempt));
    }
    t.morpheel(true, false, false, true);
    t.morpheel(true, false, false, false);
    t.morpheel(true, true, true, false);
    assert(!t.progress.done(no_fish_suit));
    t.morpheel(false, false, false, false);
    t.morpheel(true, false, false, false);
    t.morpheel(true, false, true, false);
    t.morpheel(true, true, true, false);
    assert(t.progress.done(no_fish_suit));
    t.finalBlow(20, 1, 8 * 3600, false, false);
    assert(t.progress.done(speedrun_12h) && !t.progress.done(speedrun_8h));
    assert(!t.progress.done(three_heart_clear) && !t.progress.done(no_deaths_clear));
    t.finalBlow(19, 0, 7 * 3600, true, false);
    assert(t.progress.done(speedrun_8h) && !t.progress.done(speedrun_4h));
    assert(t.progress.done(three_heart_clear) && t.progress.done(no_deaths_clear));

    t.minigames(61453, 7, false, 0, 70001, 0, true, 30);
    assert(!t.progress.done(plumm_max) && !t.progress.done(rollgoal_8));
    assert(!t.progress.done(goat_30s) && !t.progress.done(snowboard_70s));
    assert(!t.progress.done(star_2_under_40s) && !t.progress.done(canoe_perfect));
    t.minigames(61454, 63, false, 20000, 70000, 30001, false, 30);
    assert(t.progress.done(plumm_max) && t.progress.done(rollgoal_8) && !t.progress.done(rollgoal_all));
    assert(t.progress.done(goat_20s) && !t.progress.done(goat_18s) && t.progress.done(snowboard_70s));
    assert(t.progress.done(star_2_under_40s) && !t.progress.done(star_2_under_30s) && t.progress.done(canoe_perfect));
    t.minigames(0, 0, true, 18000, 0, 30000, false, 0);
    assert(t.progress.done(rollgoal_all) && t.progress.done(goat_18s) && t.progress.done(star_2_under_30s));

    t.progress.alerts = 0;
    assert(store.save(t.progress));
    t.set(all_hidden_skills, 5);
    assert(store.save(t.progress));
    Tracker resumed;
    assert(Store{}.load(resumed.progress));
    assert(resumed.progress.value[all_hidden_skills] == 5 && !resumed.progress.alerts);
    assert(resumed.progress.done(untouchable) && resumed.notice(true) == -1);
    std::filesystem::resize_file(Store::paths[1], 12); // interrupted write
    Store recovered;
    Progress fallback;
    assert(recovered.load(fallback) && fallback.done(all_poes) && !fallback.value[all_hidden_skills]);
    assert(recovered.save(t.progress));
    // Same length but a bad checksum must not award anything either.
    std::fstream bad(Store::paths[1], std::ios::in | std::ios::out | std::ios::binary);
    bad.seekp(8 + all_hidden_skills);
    bad.put(7);
    bad.close();
    Store intact;
    assert(intact.load(fallback) && !fallback.value[all_hidden_skills]);
    assert(intact.save(t.progress));
    std::ofstream(Store::paths[0]) << "TPA2";
    Store older;
    assert(!older.load(fallback) && fallback.value[all_hidden_skills] == 5);
    assert(!older.save(fallback) && std::filesystem::file_size(Store::paths[0]) == 4);
}
