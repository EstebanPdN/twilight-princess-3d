#pragma once

#include "../../platforms/3ds/runtime/player_options.hpp"
#include <array>

namespace dusk::options {
// A slot is a persistent identity, not a position in the menu. Builds with
// different selections of enhancements can share the same SD card.
struct Option {
    unsigned slot;
    const char* label[5];
    const char* choices[5]{}; // null for the translated Off/On pair

    bool locked() const { return native::prefs::restricted(slot) && native::prefs::speedrunActive; }
    operator unsigned() const { return locked() ? 0 : native::prefs::current.gameplay[slot]; }
    void adjust(int direction) const {
        if (locked()) return;
        auto& value = native::prefs::current.gameplay[slot];
        const int count = native::prefs::choiceCount(slot);
        value = (value + direction + count) % count;
    }
};

// Group enabled features in slot order, five rows per page. Don't put cheats
// on an ordinary gameplay page, even when a build has only one of each.
template <unsigned N>
struct Pages {
    static constexpr unsigned firstCheat = 40;
    std::array<Option, N> rows;
    unsigned games = 0;
    constexpr explicit Pages(std::array<Option, N> list) : rows(list) {
        std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.slot < b.slot; });
        for (const auto& row : rows) games += row.slot < firstCheat;
    }
    constexpr bool valid() const {
        for (unsigned i = 0; i < N; ++i) {
            const auto& row = rows[i];
            if (row.slot >= native::prefs::gameplaySlots || (i && rows[i-1].slot == row.slot)) return false;
            for (auto label : row.label) if (!label || !*label) return false;
            const unsigned count = native::prefs::choiceCount(row.slot);
            for (unsigned j = 0; j < 5; ++j)
                if (bool(row.choices[j]) != (count > 2 && j < count)) return false;
        }
        return true;
    }
    constexpr unsigned gamePages() const { return (games + 4) / 5; }
    constexpr unsigned count() const { return gamePages() + (N - games + 4) / 5; }
    constexpr bool cheat(unsigned page) const { return page >= gamePages(); }
    constexpr unsigned start(unsigned page) const {
        return cheat(page) ? games + 5 * (page - gamePages()) : 5 * page;
    }
    constexpr unsigned size(unsigned page) const {
        return std::min(5u, (cheat(page) ? N : games) - start(page));
    }
};
}
