#include "generator/seedgen/config.hpp"
#include "generator/logic/entrance_shuffle.hpp"
#include "generator/logic/location.hpp"
#include "generator/logic/item_pool.hpp"
#include <algorithm>
#include <cstdio>
#include <3ds.h>

extern PrintConsole topScreen, bottomScreen;
using Config = randomizer::seedgen::config::Config;
using Setting = randomizer::seedgen::settings::Setting;

namespace {
constexpr int pageSize = 17;
enum Group { Rules, Inventory, Excluded, Pools, Groups };
constexpr const char* titles[] = {"Rules", "Starting inventory", "Excluded locations", "Mixed entrances"};

void wrap(std::string_view line) {
    while (!line.empty()) {
        size_t n = line.size() <= 36 ? line.size() : line.rfind(' ', 36);
        if (!n || n == line.npos) n = 36;
        std::printf("  %.*s\n", int(n), line.data());
        line.remove_prefix(n);
        while (line.starts_with(' ')) line.remove_prefix(1);
    }
}

struct Row {
    std::string name;
    int value, limit, initial;
    Setting* rule{};
    std::string label(Group g) const {
        if (rule) return rule->GetCurrentOption();
        if (g == Rules || g == Excluded) return value ? "On" : "Off";
        if (g == Pools) return value ? "Pool " + std::to_string(value) : "Separate";
        return std::to_string(value);
    }
    std::string help(Group g) const {
        if (rule) return rule->GetInfo()->GetDescriptions().at(value);
        switch (g) {
        case Inventory: return "Copies in your starting inventory. These are taken from the item pool.";
        case Excluded: return "On excludes this location from progression. It may still contain an item.";
        case Pools: return "Assign two or more shuffled entrance types to the same pool to mix their destinations. Enable each type in Rules first.";
        default: return "Write a spoiler log alongside the seed. This setting also affects the generated world.";
        }
    }
};

void draw(Group group, const std::vector<Row>& rows, int pos) {
    const int start = pos / pageSize * pageSize;
    consoleSelect(&topScreen);
    consoleClear();
    std::printf("\x1b[36;1m\x1b[1;2H DUSKLIGHT  /  SETTINGS              %d OF 4\x1b[0m", group + 1);
    std::printf("\x1b[3;3H%-30s  Page %2d/%2d", titles[group], 1 + pos / pageSize,
                int((rows.size() + pageSize - 1) / pageSize));
    for (int i = start; i < int(rows.size()) && i < start + pageSize; ++i) {
        std::printf("\x1b[%d;1H%s %c %-29.29s %14.14s\x1b[0m", i - start + 5,
                    pos == i ? "\x1b[33;1m" : "", pos == i ? '>' : ' ', rows[i].name.c_str(),
                    rows[i].label(group).c_str());
    }
    std::printf("\x1b[24;3H\x1b[36mL/R\x1b[0m Page     \x1b[36mX\x1b[0m Category     \x1b[36mY\x1b[0m Reset row");
    std::printf("\x1b[26;3HUp/Down  Select       Left/Right  Change");
    std::printf("\x1b[28;3H\x1b[33mB\x1b[0m  Save settings and return");
    consoleSelect(&bottomScreen);
    consoleClear();
    std::printf("\x1b[1;1H\x1b[36;1m");
    wrap(rows[pos].name);
    std::printf("\n\x1b[33m");
    wrap(rows[pos].label(group));
    std::printf("\x1b[0m\n");
    wrap(rows[pos].help(group));
    gfxFlushBuffers();
    gfxSwapBuffers();
}
} // namespace

void editSettings(Config& config) {
    auto& settings = config.GetSettings();
    std::vector<Row> lists[Groups];
    for (auto& [name, rule] : settings.GetMap()) {
        auto* info = rule.GetInfo();
        lists[Rules].push_back({name, rule.GetCurrentOptionIndex(), int(info->GetOptions().size()),
                                info->GetDefaultOptionIndex(), &rule});
    }
    std::ranges::sort(lists[Rules], {}, [](const Row& row) { return row.rule->GetInfo()->GetID(); });
    lists[Rules].push_back({"Generate Spoiler Log", config.IsGeneratingSpoilerLog(), 2, 1});
    auto& inventory = settings.GetModifiableStartingInventory();
    auto& excluded = settings.GetModifiableExcludedLocations();
    auto& pools = settings.GetModifiableMixedEntrancePools();
    for (auto& [name, count] : randomizer::logic::item_pool::GetValidStartingInventoryItems())
        lists[Inventory].push_back({name, inventory.contains(name) ? inventory.at(name) : 0, count + 1, 0});
    for (auto& name : randomizer::logic::location::GetAllRandomizerLocationNames())
        lists[Excluded].push_back({name, excluded.contains(name), 2, 0});
    for (auto& name : randomizer::logic::entrance_shuffle::GetPossibleMixedPoolTypes()) {
        int index = 0, value = 0;
        for (const auto& pool : pools) {
            ++index;
            if (std::ranges::find(pool, name) != pool.end()) value = index;
        }
        lists[Pools].push_back({name, value, 6, 0});
    }
    Group group = Rules;
    int pos = 0;
    bool redraw = true, mixedChanged = false;
    while (aptMainLoop()) {
        auto& rows = lists[group];
        if (redraw) draw(group, rows, pos);
        redraw = false;
        gspWaitForVBlank();
        hidScanInput();
        const u32 keys = hidKeysDown() | (hidKeysDownRepeat() & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT));
        if (!keys) continue;
        if (keys & KEY_B) break;
        redraw = true;
        if (keys & KEY_X) {
            group = Group((group + 1) % Groups);
            pos = 0;
        } else if (keys & (KEY_L | KEY_R)) {
            const int pages = (int(rows.size()) + pageSize - 1) / pageSize;
            pos = ((pos / pageSize + pages + (keys & KEY_L ? -1 : 1)) % pages) * pageSize;
        } else if (keys & (KEY_UP | KEY_DOWN)) {
            pos = (pos + int(rows.size()) + (keys & KEY_UP ? -1 : 1)) % int(rows.size());
        } else if (keys & (KEY_LEFT | KEY_RIGHT | KEY_A | KEY_Y)) {
            auto& row = rows[pos];
            row.value = keys & KEY_Y ? row.initial : (row.value + row.limit + (keys & KEY_LEFT ? -1 : 1)) % row.limit;
            if (row.rule) row.rule->SetCurrentOption(row.value);
            else if (group == Rules) config.SetGeneratingSpoilerLog(row.value);
            else if (group == Inventory) {
                if (row.value) inventory[row.name] = row.value;
                else inventory.erase(row.name);
            } else if (group == Excluded) {
                if (row.value) excluded.insert(row.name);
                else excluded.erase(row.name);
            } else mixedChanged = true;
        }
    }
    if (mixedChanged) {
        pools.clear();
        for (int id = 1; id <= 5; ++id) {
            std::list<std::string> pool;
            for (auto& row : lists[Pools]) if (row.value == id) pool.push_back(row.name);
            if (!pool.empty()) pools.push_back(std::move(pool));
        }
    }
}
