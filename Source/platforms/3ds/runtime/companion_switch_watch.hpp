#pragma once
#include <cstdint>

// The switches a picture was drawn by, with the state each had: some paths of a
// map show only while a switch is on (or off), so the lower screen's raster is
// out of date when one of them changes, and only then. No game headers: the
// caller asks the game (companion_map_game.cpp) or a table (host test).
namespace dusk::companion {
class SwitchWatch {
public:
    static constexpr int CAPACITY = 96;
    // Between begin and end every switch asked about is noted, once.
    void begin() {
        count = 0;
        noting = true;
        overflow = false;
    }
    void note(int bit, int room, bool on) {
        if (!noting) {
            return;
        }
        for (int k = count; k-- > 0;) {
            if (entries[k].bit == bit && entries[k].room == room) {
                return;
            }
        }
        if (count == CAPACITY) {
            overflow = true;
            return;
        }
        entries[count++] = {std::uint8_t(bit), std::uint8_t(room), on};
    }
    void end() { noting = false; }
    // One of the noted switches is not as it was: `state(bit, room)` now.
    template <class State>
    bool moved(State&& state) const {
        for (int k = 0; k < count; ++k) {
            if (state(int(entries[k].bit), int(entries[k].room)) != entries[k].on) {
                return true;
            }
        }
        return false;
    }
    int size() const { return count; }
    // More switches than fit: what `moved` says is not the whole truth.
    bool full() const { return overflow; }

private:
    struct Entry {
        std::uint8_t bit, room;
        bool on;
    };
    Entry entries[CAPACITY] = {};
    int count = 0;
    bool noting = false, overflow = false;
};
}  // namespace dusk::companion
