#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace dusk::rando::logic {
using Word = std::uint16_t;
using Program = std::span<const Word>;
// The pinned generator assigns unique item IDs 1..261. The remaining
// predicates use the save's health, bugs and the search's own event set.
enum : Word { bugs = 262, hearts, dungeons, slots, always, never, both, either, event, form };
enum : Word { trigger, door, check, finish };
constexpr Word magic = 0x5401, maxAreas = 2048, maxEvents = 1024;
constexpr Word day = 5, night = 10, human = 3, wolf = 12, all = 15, twilight = 16;
using Inventory = std::array<unsigned, slots>;
extern std::vector<Word> rules;

struct Search {
    struct State { unsigned char forms = 0, flags = 0; Program cleared; };
    std::vector<State> areas;
    std::array<bool, maxEvents> events{};
    Inventory have;
    bool valid = true;

    // Postfix expressions have no jumps or recursion. Never use an SD
    // operand as an unchecked index, even in an unreachable room.
    bool matches(Program code, unsigned forms) {
        bool stack[128];
        unsigned depth = 0;
        for (std::size_t i = 0; i < code.size(); ++i) {
            const auto op = code[i];
            if (op == both || op == either) {
                if (depth < 2) return valid = false;
                const bool right = stack[--depth];
                auto& left = stack[depth - 1];
                left = op == both ? left && right : left || right;
            } else {
                if (depth == std::size(stack)) return valid = false;
                if (op == always || op == never) stack[depth++] = op == always;
                else if (++i >= code.size()) return valid = false;
                else if (op < slots) stack[depth++] = have[op] >= code[i];
                else if (op == form) stack[depth++] = (forms & code[i]) != 0;
                else if (op == event && code[i] < events.size()) stack[depth++] = events[code[i]];
                else return valid = false;
            }
        }
        if (depth != 1) return valid = false;
        return stack[0];
    }

    bool traverse(State& dest, unsigned from, unsigned allowed, Program condition, bool crystal) {
        const auto before = dest.forms;
        const bool clear = matches(dest.cleared, all);
        const auto possible = ((from & allowed) | (clear ? 0 : twilight)) & ~before;
        for (unsigned bit = 1; bit <= twilight; bit <<= 1) {
            if ((possible & bit) && matches(condition, bit)) dest.forms |= clear ? bit : twilight;
        }
        if (dest.forms == before) return false;
        if (clear) {
            const bool time = dest.flags & 1, transform = (dest.flags & 2) && crystal;
            if (time && transform) dest.forms |= all;
            else if (time) dest.forms |= (dest.forms & wolf) ? wolf : human;
            else if (transform) {
                if (dest.forms & night) dest.forms |= night;
                if (dest.forms & day) dest.forms |= day;
            }
        }
        return true;
    }
};

// Propagate events and form/time masks to a fixed point. Unlike a spoiler
// playthrough, visiting a check never grants its item to this search.
inline bool evaluate(Program code, const Inventory& have, std::span<bool> result) {
    if (code.size() < 14 || code[0] != magic || !code[1] || code[1] > maxAreas ||
        code[2] >= code[1] || code[3] >= slots || code[4] != result.size()) return false;
    Search s;
    s.areas.resize(code[1]);
    s.areas[code[2]].forms = all;
    s.have = have;
    const bool crystal = have[code[3]] != 0;
    const auto bosses = code.subspan(5, 8);
    for (auto id : bosses) if (id >= maxEvents) return false;
    if (code.back() != finish) return false;
    code = code.subspan(13, code.size() - 14);
    std::fill(result.begin(), result.end(), false);
    // Each area has a time/transform flag and a twilight-cleared predicate.
    for (auto& state : s.areas) {
        if (code.size() < 2 || code[1] > code.size() - 2) return false;
        state.flags = code[0];
        state.cleared = code.subspan(2, code[1]);
        code = code.subspan(2 + code[1]);
    }
    bool changed;
    do {
        changed = false;
        s.have[dungeons] = std::count_if(bosses.begin(), bosses.end(), [&](Word i) { return s.events[i]; });
        auto stream = code;
        while (!stream.empty()) {
            if (stream.size() < 5 || stream[4] > stream.size() - 5) return false;
            const auto kind = stream[0], source = stream[1], target = stream[2], mask = stream[3];
            const auto expr = stream.subspan(5, stream[4]);
            stream = stream.subspan(5 + expr.size());
            if (source >= s.areas.size()) return false;
            const auto forms = s.areas[source].forms;
            if (kind == trigger && target < maxEvents) {
                if (forms && !s.events[target] && s.matches(expr, forms)) {
                    s.events[target] = true;
                    changed = true;
                }
            } else if (kind == door && target < s.areas.size()) {
                if (forms && s.traverse(s.areas[target], forms, mask & all, expr, crystal)) changed = true;
            } else if (kind == check && target < result.size()) {
                if (forms && !result[target] && s.matches(expr, forms)) result[target] = true;
            } else return false;
            if (!s.valid) return false;
        }
    } while (changed);
    return true;
}
} // namespace dusk::rando::logic
