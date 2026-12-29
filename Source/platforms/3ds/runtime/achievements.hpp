#pragma once
#include <cstdint>

// Dusklight v2.0.4, src/dusk/achievements.cpp. The order is the local
// record format. Keep the displayed goals in the same table as the rules.
namespace dusk::achievements {
enum Id {
    hero_of_twilight, three_heart_clear, completionist, princess_of_bugs, all_poes,
    hylian_loach, all_fish, a_big_heart, all_bottles, all_hidden_skills,
    all_letters, cave_of_ordeals, cave_of_ordeals_heartless, speedrun_12h, speedrun_8h,
    dark_hammer_one_hit, no_deaths_clear, untouchable, bow_100m_hit, rollstab_triple,
    plumm_max, rollgoal_8, rollgoal_all, goat_30s, goat_20s,
    goat_18s, snowboard_70s, canoe_perfect, star_2_under_40s, star_2_under_30s,
    friendly_fire, long_jump_attack, email_me, heavy_hitter, fishing_rod_ganondorf,
    steal_from_trill, cucco_control, ganondorf_3hit, back_in_time, early_master_sword,
    earliest_master_sword, speedrun_4h, no_fish_suit, null_item, stallord_skip,
    lakebed_before_lanayru, early_hidden_village, forest_temple_no_boomerang, early_city, early_kakariko,
    count
};
struct Award {
    const char* name;
    const char* hint;
    int goal = 1;
};
inline constexpr Award catalog[] = {
    {"Hero of Twilight", "Deliver the final blow to Ganondorf."},
    {"Hero Mode", "Defeat Ganondorf with only 3 hearts."},
    {"Completionist", "Finish with all gear, hearts, portals and collections."},
    {"The Princess of Bugs", "Deliver all golden bugs to Agitha.", 24},
    {"Poe Collector", "Collect all Poe Souls.", 60},
    {"Legendary Catch", "Record a Hylian Loach in the fish journal."},
    {"Gone Fishin'", "Record all fish species in the journal.", 6},
    {"A Big Heart", "Collect all heart containers.", 20},
    {"Glassware Guardian", "Obtain all bottles.", 4},
    {"Master of Secrets", "Learn all Hidden Skills.", 7},
    {"We Deliver!", "Collect all postman letters.", 16},
    {"Conqueror of Ordeals", "Clear the Cave of Ordeals."},
    {"Indomitable", "Clear the Cave of Ordeals with only 3 hearts."},
    {"Been There Done That", "Defeat Ganondorf in under 12 hours."},
    {"Swift Blade", "Defeat Ganondorf in under 8 hours."},
    {"Mortal Edge", "Defeat Darkhammer in a single hit."},
    {"Deathless", "Defeat Ganondorf with no deaths on your file."},
    {"Untouchable", "Kill enemies in a row without taking damage.", 25},
    {"Long Shot", "Hit an enemy with an arrow from over 100 m."},
    {"Surgical Skewer", "Kill 3 enemies with one rollstab."},
    {"Thank You Berry Much", "Score 61,454 points in Plumm's game."},
    {"Rollgoal Novice", "Clear the first 8 Rollgoal stages.", 8},
    {"Lost Your Marbles", "Clear all Rollgoal stages.", 64},
    {"Ranch Hand", "Herd 20 goats in 30 seconds or less."},
    {"Bane of Howard", "Herd 20 goats in 20 seconds or less."},
    {"King of the Ranch", "Herd 20 goats in 18 seconds or less."},
    {"Downhill Dash", "Snowboard to the finish in 70 seconds or less."},
    {"River Raider", "Finish the canoe game with a perfect score."},
    {"Rising Star", "Win STAR Prize 2 in 40 seconds or less."},
    {"Shooting Star", "Win STAR Prize 2 in 30 seconds or less."},
    {"Friendly Fire", "Get hit by your own cannonball."},
    {"Long Jump Attack", "Travel 15 m in one jump attack and land."},
    {"Email Me", "Read a letter during the Dark Beast Ganon fight."},
    {"Heavy Hitter", "Finish Ganondorf wearing the Iron Boots."},
    {"Here Fishy Fishy", "Confuse Ganondorf with the fishing rod."},
    {"Petty Theft", "Steal from Trill."},
    {"Cucco Whisperer", "Take control of a cucco."},
    {"Autospin Annihilation", "Finish Ganondorf after exactly 3 autospins."},
    {"Back in Time", "Play on the title screen."},
    {"Early Master Sword", "Get the sword before Midna's Desperate Hour ends."},
    {"Earliest Master Sword", "Get the Master Sword before meeting Midna."},
    {"Hero of Time", "Defeat Ganondorf in under 4 hours."},
    {"No Fish Suit No Problem", "Defeat Morpheel without wearing Zora Armor."},
    {"Null Item", "Obtain the black rupee in the item wheel."},
    {"Stallord Skip", "Exit Stallord's arena without defeating him."},
    {"White Midna Glitch", "Clear Lakebed before lifting Lanayru Twilight."},
    {"Quick Detour", "Save the Hidden Village before Goron Mines."},
    {"Must Have Been The Wind", "Clear Forest Temple without the boomerang."},
    {"Early City", "Get Double Clawshots without a Dominion Rod."},
    {"Gorge Skip", "Open Kakariko's portal before warping the bridge."},
};
static_assert(sizeof(catalog) / sizeof(Award) == count && count <= 64);

struct Progress {
    std::uint8_t value[count]{};
    std::uint8_t alerts = 1;
    bool done(int i) const { return value[i] == catalog[i].goal; }
};

// The game thread sets these at the actual impacts and consumes them once
// per logic tick, not once per rendered frame.
struct Signals {
    bool damaged{}, kill{}, cannon{}, arrow{}, darkhammer{}, letter{}, cucco{};
    bool fishing{}, hit{}, knockdown{};
    int rollstabKills{};
};
inline Signals signals;
void tick();
void toggleAlerts();
void snapshot(Progress& progress, bool& saveError, int& toast, bool visible);
} // namespace dusk::achievements
