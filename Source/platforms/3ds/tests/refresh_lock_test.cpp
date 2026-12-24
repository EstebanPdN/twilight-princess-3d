// The refresh lock (runtime/refresh_lock.hpp) in a model of what it works
// with: the top screen refreshes every 16,712 us; at a refresh GSP takes the
// swap that was asked for, then its event thread runs refresh(); the game
// thread starts a picture two refreshes after the last start at the soonest,
// works, waits until the picture before is on show, sends the display transfer
// to the screen's other buffer, and the transfer's end runs ready().
//
// Random work from fixed seeds, the same for the lock and for the former rule
// (each picture shown at once). I-PACE-12.
#include "refresh_lock.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

using dusk::native::RefreshLock;

namespace {
int failures;
#define CHECK(ok, ...) do { if (!(ok)) { if (++failures <= 12) { std::printf("FAIL line %d: ", __LINE__); std::printf(__VA_ARGS__); std::puts(""); } } } while (0)

struct Random {
    std::uint64_t s;
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    unsigned below(unsigned n) { return unsigned(next() % n); }
};

constexpr std::int64_t period = 16712, transfer = 700, rest = 900;  // microseconds

struct Picture { std::int64_t start{}, ready{}; std::uint32_t shown{}, startCount{}; bool stereo{}, seen{}; };
struct Settings {
    std::uint32_t first = 1000;  // the count of refreshes at the start
    unsigned interval = 2;       // the lock's; 0: the former rule
    bool lateSwaps{};            // GSP misses a swap asked for shortly before its refresh
    bool switches{};             // the interval changes from picture to picture
    bool suspensions{};          // no callbacks for a while
};

struct Screen {
    RefreshLock lock;
    Settings set;
    Random random;
    std::uint32_t count;            // refreshes so far
    std::int64_t now{}, nextRefresh{period};
    int front{0}, current{0};       // buffer on show; the one the last swap asked for (gfxCurBuf)
    int inBuffer[2]{-1, -1};        // the picture whose pixels are in it
    bool swapPending{};
    int askedPicture{-1};
    bool missed{};                  // this refresh leaves the swap for the next one
    unsigned late{}, stereoAsked{};
    std::vector<Picture> pictures;
    std::vector<int> order;

    Screen(const Settings& s, std::uint64_t seed) : set(s), random{seed * 2654435761u + 1}, count(s.first) { lock.running = true; }

    void ask(bool stereo) {
        current ^= 1;
        CHECK(!swapPending, "picture %d asked for while %d has not been taken", inBuffer[current], askedPicture);
        swapPending = true;
        askedPicture = inBuffer[current];
        CHECK(pictures[askedPicture].stereo == stereo, "picture %d shown with the eyes of another", askedPicture);
        stereoAsked += stereo;
        // A swap asked for shortly before the refresh may come too late for it
        // (a window far wider than GSP's, so that it happens often here).
        missed = set.lateSwaps && nextRefresh - now < 4000 && random.below(2);
        lock.submitted();
    }
    void refresh() {
        now = nextRefresh;
        nextRefresh += period;
        ++count;
        if (swapPending && !missed) {
            swapPending = false;
            front = current;
            auto& p = pictures[askedPicture];
            CHECK(!p.seen, "picture %d shown twice", askedPicture);
            p.seen = true;
            p.shown = count;
            order.push_back(askedPicture);
        } else if (swapPending) ++late;
        missed = false;
        if (lock.running && lock.refresh(count, swapPending)) ask(lock.stereo());
    }
    void run(std::int64_t to) {
        while (nextRefresh <= to) refresh();
        now = to;
    }
};

// Work of a picture in microseconds, start to the PICA's last job.
std::vector<int> works(Random& random, unsigned pictures, unsigned kind) {
    std::vector<int> out;
    const int base = 4000 + int(random.below(28000));
    for (unsigned n = 0; n < pictures; ++n) {
        int w = 0;
        switch (kind) {
        case 0: w = base + int(random.below(1200)); break;                                   // steady
        case 1: w = 14000 + int(random.below(3500)); break;                                  // close to one refresh
        case 2: w = 30500 + int(random.below(5000)); break;                                  // close to two
        case 3: w = base + int(random.below(1200)) + (random.below(40) ? 0 : int(random.below(60000))); break;  // hitches
        case 4: w = int(random.below(60000)); break;                                         // anything
        default: w = 30000 + int(random.below(20000)); break;                                // below 30 a second
        }
        out.push_back(w);
    }
    return out;
}

void play(Screen& s, const std::vector<int>& work) {
    std::uint32_t deadline = s.count;
    std::uint32_t idleCount = s.count;
    s.pictures.assign(work.size(), {});
    for (unsigned n = 0; n < work.size(); ++n) {
        if (s.set.suspensions && !s.random.below(90)) {
            // The game is suspended: Citro3D takes its callback off and puts it back.
            s.lock.running = false;
            const auto frozen = s.count;
            for (unsigned k = 0; k < 40; ++k) {
                // GSP still takes a swap that was asked for; nobody counts the refreshes.
                s.now = s.nextRefresh; s.nextRefresh += period;
                if (s.swapPending) {
                    s.swapPending = false; s.front = s.current;
                    s.pictures[s.askedPicture].seen = true; s.pictures[s.askedPicture].shown = s.count; s.order.push_back(s.askedPicture);
                }
            }
            CHECK(s.count == frozen, "the count moved");
            s.lock.running = true;
        }
        while (std::int32_t(s.count - deadline) < 0) s.run(s.nextRefresh);  // the painter's wait
        deadline = s.count + 2;
        auto& p = s.pictures[n];
        p.start = s.now;
        p.startCount = s.count;
        p.stereo = s.random.below(3) == 0;
        s.run(s.now + work[n]);
        // The close.
        if (s.lock.locking()) {
            for (unsigned tries = 0; tries < RefreshLock::longest + 2 && s.lock.open(); ++tries) s.run(s.nextRefresh);
            CHECK(!s.lock.open(), "picture %u: the one before never came on show", n);
        } else if (s.count == idleCount) s.run(s.nextRefresh);
        if (s.set.switches) s.lock.interval = s.random.below(4);
        else s.lock.interval = s.set.interval;
        const int target = s.current ^ 1;
        CHECK(target != s.front, "picture %u goes to the buffer on show", n);
        CHECK(!s.lock.holding(), "picture %u goes over a kept one", n);
        s.inBuffer[target] = int(n);
        s.run(s.now + transfer);
        p.ready = s.now;
        if (s.lock.ready(s.count, p.stereo)) s.ask(p.stereo);
        idleCount = s.count;  // platformBeginGpuFrame sees the queue idle
        s.run(s.now + rest);
    }
    for (unsigned n = 0; n < 8; ++n) s.run(s.nextRefresh);
}

// The refresh at which a picture that was ready at `ready` can be on show.
std::uint32_t firstAfter(const Settings& set, std::int64_t ready) { return set.first + std::uint32_t(ready / period) + 1; }

void compare(std::uint64_t seed, unsigned kind, std::uint32_t first) {
    Random random{seed * 7919 + kind + 1};
    const auto work = works(random, 700, kind);
    Settings former, locked;
    former.first = locked.first = first;
    former.interval = 0;
    Screen a(former, seed), b(locked, seed);
    play(a, work);
    play(b, work);
    unsigned shortA = 0, longA = 0, longB = 0;
    for (unsigned n = 0; n < work.size(); ++n) {
        const auto& p = a.pictures[n];
        const auto& q = b.pictures[n];
        CHECK(p.seen && q.seen && a.order[n] == int(n) && b.order[n] == int(n), "seed %llu kind %u: picture %u lost or out of order", (unsigned long long)seed, kind, n);
        CHECK(p.shown == firstAfter(former, p.ready), "picture %u not shown at once by the former rule", n);
        // The painter starts every picture at the refresh it would start it at without the lock.
        CHECK(p.startCount == q.startCount, "seed %llu kind %u: picture %u starts at %u instead of %u", (unsigned long long)seed, kind, n, q.startCount - first, p.startCount - first);
        if (!n) continue;
        const auto was = p.shown - a.pictures[n - 1].shown, is = q.shown - b.pictures[n - 1].shown;
        shortA += was < 2; longA += was > 2; longB += is > 2;
        CHECK(is >= 2, "seed %llu kind %u: picture %u came %u refreshes after the one before", (unsigned long long)seed, kind, n, is);
        // As soon as the rule allows, no later.
        const auto due = b.pictures[n - 1].shown + 2, can = firstAfter(locked, q.ready);
        CHECK(q.shown == (std::int32_t(can - due) > 0 ? can : due), "seed %llu kind %u: picture %u shown at %u, ready for %u, due at %u", (unsigned long long)seed, kind, n, q.shown - first, can - first, due - first);
    }
    CHECK(longB <= longA, "seed %llu kind %u: more long pictures (%u) than before (%u)", (unsigned long long)seed, kind, longB, longA);
    CHECK(kind != 1 || (shortA > 20 && longB <= 3), "seed %llu: close to a refresh, %u short before, %u long now", (unsigned long long)seed, shortA, longB);
    const auto c = b.lock.counts();
    CHECK(c.late == 0 && c.shown[0] == 0 && c.shown[1] == 0, "counts: %u late, %u none, %u one", c.late, c.shown[0], c.shown[1]);
    unsigned all = 0;
    for (auto k : c.shown) all += k;
    CHECK(all == work.size() - 1, "%u pictures counted", all);
    // An A/B reads `locked`: every picture with the lock on, none with it off,
    // where a scene of late pictures keeps none and proves nothing.
    CHECK(c.locked == work.size() && c.kept <= c.locked, "%u finished with the lock on, %u kept", c.locked, c.kept);
    const auto d = a.lock.counts();
    CHECK(d.shown[1] == shortA && d.kept == 0 && d.locked == 0, "former rule: %u short, %u counted, %u kept, %u locked", shortA, d.shown[1], d.kept, d.locked);
}

unsigned disturbed(std::uint64_t seed, const Settings& set) {
    Random random{seed * 104729 + 3};
    const auto work = works(random, 900, unsigned(seed / 3 % 6));
    Screen s(set, seed);
    play(s, work);
    for (unsigned n = 0; n < work.size(); ++n) CHECK(s.pictures[n].seen && s.order[n] == int(n), "seed %llu: picture %u lost or out of order", (unsigned long long)seed, n);
    if (set.lateSwaps) {
        // A swap GSP misses comes a refresh later; the count follows what was
        // seen on show, so the next picture still has its two refreshes.
        for (unsigned n = 1; n < work.size(); ++n)
            CHECK(s.pictures[n].shown - s.pictures[n - 1].shown >= 2, "seed %llu: picture %u short after a late swap", (unsigned long long)seed, n);
        CHECK(s.lock.counts().late == s.late, "late swaps not counted");
    }
    return s.late;
}

// Refreshes pass without any callback: the game gives up after a while and
// takes the picture back, as settleTopScreen does.
void lost() {
    RefreshLock l;
    l.running = true;
    l.interval = 2;
    CHECK(l.ready(10, false), "the first picture of all is kept");
    l.submitted();
    CHECK(l.open() && !l.holding(), "asked for");
    CHECK(!l.refresh(11, false) && !l.open(), "on show at 11");
    CHECK(!l.ready(11, true) && l.holding() && l.open() && l.locking(), "kept for 13");
    l.interval = 0;
    CHECK(l.locking() && l.holding(), "a kept picture stays the lock's when it is switched off");
    CHECK(l.refresh(12, false) && l.stereo(), "asked for at the next refresh, both eyes");
    l.submitted();
    CHECK(!l.locking() && l.open(), "then the former rule is enough");
    l.running = false;
    l.interval = 2;
    CHECK(l.ready(11, false), "kept with nobody to ask for it");
    l.running = true;
    l.submitted();
    CHECK(!l.refresh(13, false), "on show at 13");
    l.interval = 9;
    CHECK(!l.ready(13, false) && !l.refresh(14, false) && !l.refresh(15, false) && l.refresh(16, false), "no longer than %u refreshes", RefreshLock::longest);
}
}

int main() {
    unsigned long long pictures = 0;
    unsigned late = 0;
    for (std::uint64_t seed = 1; seed <= 60; ++seed)
        for (unsigned kind = 0; kind < 6; ++kind) {
            compare(seed, kind, seed % 3 ? 1000 : UINT32_MAX - 300);
            pictures += 1400;
        }
    for (std::uint64_t seed = 1; seed <= 120; ++seed) {
        Settings s;
        s.first = seed % 4 ? 5 : UINT32_MAX - 500;
        s.lateSwaps = seed % 3 == 0;
        s.switches = seed % 3 == 1;
        s.suspensions = seed % 3 == 2;
        late += disturbed(seed, s);
        pictures += 900;
    }
    CHECK(late > 300, "only %u late swaps tried", late);
    lost();
    if (failures) { std::printf("%d failures\n", failures); return 1; }
    std::printf("PASS refresh lock: %llu pictures, none on show for one refresh, none shown later than its turn, no start delayed\n", pictures);
}
