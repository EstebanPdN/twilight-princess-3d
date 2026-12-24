// The lower screen's map is drawn again only when a switch it was drawn by
// changes (companion_switch_watch.hpp): against a table of every switch, over
// random maps and random changes, `moved` says so exactly when a path would show
// or hide, and never while nothing it asked about changed.
#include "companion_switch_watch.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using dusk::companion::SwitchWatch;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)

struct Path {
    int bit, room;
    bool inverted;
};
int main() {
    static bool table[256][64];
    const auto state = [](int bit, int room) { return table[bit][room]; };
    std::mt19937 rng(20261222);
    unsigned moves = 0, still = 0, late = 0, overflows = 0;
    for (int map = 0; map < 4000; ++map) {
        for (auto& row : table) for (bool& on : row) on = rng() & 1;
        std::vector<Path> paths(rng() % (map % 10 ? 40 : 400));
        for (Path& p : paths) p = {int(rng() % 255), int(rng() % 64), bool(rng() & 1)};
        // Some switches decide several paths.
        for (std::size_t i = 1; i < paths.size(); i += 5) paths[i] = {paths[i - 1].bit, paths[i - 1].room, !paths[i - 1].inverted};
        SwitchWatch watch;
        std::vector<bool> shown(paths.size());
        const auto draw = [&] {
            watch.begin();
            for (std::size_t i = 0; i < paths.size(); ++i) {
                const bool on = state(paths[i].bit, paths[i].room);
                watch.note(paths[i].bit, paths[i].room, on);
                shown[i] = paths[i].inverted ? !on : on;
            }
            watch.end();
        };
        draw();
        // Asked outside a drawing (the content's box): not this picture's.
        const int size = watch.size();
        watch.note(int(rng() % 255), int(rng() % 64), true);
        CHECK(watch.size() == size);
        for (int step = 0; step < 24; ++step) {
            const int flips = int(rng() % 3);
            for (int f = 0; f < flips; ++f) {
                bool& on = !paths.empty() && rng() % 2 ? table[paths[rng() % paths.size()].bit][paths[rng() % paths.size()].room]
                                                      : table[rng() % 255][rng() % 64];
                on = !on;
            }
            bool changed = false;
            for (std::size_t i = 0; i < paths.size(); ++i) {
                const bool on = state(paths[i].bit, paths[i].room);
                changed |= shown[i] != (paths[i].inverted ? !on : on);
            }
            const bool moved = watch.moved(state);
            if (!watch.full()) CHECK(moved == changed);
            else {
                CHECK(!moved || changed);  // never for nothing
                late += changed && !moved;
            }
            moves += moved;
            still += !moved;
            if (moved) draw();
            if (moved) CHECK(!watch.moved(state));
        }
        overflows += watch.full();
        if (paths.size() <= std::size_t(SwitchWatch::CAPACITY)) CHECK(!watch.full());
    }
    CHECK(moves > 1000 && still > 1000 && overflows > 50 && late > 0);
    std::printf("switch watch: %u changes seen, %u still, %u maps with more switches than fit (%u changes left to the fixed pace)\n",
                moves, still, overflows, late);
}
