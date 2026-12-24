// Property tests of the logic pace and the picture-rate lock (runtime/logic_pace.hpp).
//
// Bugs and invariants they cover (docs/INVARIANTS.md):
// - Alpha 0 ran one logic tick per picture, so the game ran at 47 % of its speed on the console.
//   LogicPace must keep 30 logic ticks per second of real time while pictures are slower.
// - It must never run ahead of real time by more than the tick in progress (the loop waits
//   ahead() before a picture that comes early), never give a picture more than its cap, and drop
//   a stall (loading, HOME) instead of catching it up.
// - PicturePace (picture-rate.txt) must keep two refreshes per logic tick exactly when no slot
//   is missed, and conserve refreshes when slots are missed (up to its debt cap).
// - RefreshClock (I-PACE-13): with the refreshes as its clock the loop gives every picture that is
//   in time exactly one tick and never sleeps; with the timer one in 355 got two.
//
// Every property is checked over random sequences from fixed seeds; a failure prints the seed,
// the step and the state so it can be replayed.
#ifndef LOGIC_PACE
#define LOGIC_PACE "../runtime/logic_pace.hpp"
#endif
#include LOGIC_PACE

#include <cstdint>
#include <cstdio>
#include <cstdlib>

using dusk::native::LogicPace;
using dusk::native::PicturePace;

namespace {

struct Random {
    std::uint64_t s;
    std::uint64_t next() {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return s;
    }
    unsigned below(unsigned n) { return unsigned(next() % n); }
};

int failures = 0;
// Counterexample I-PACE-1 (docs/INVARIANTS.md), fixed 2026-12-03: a picture shorter than one logic
// tick still carried a tick, so the game ran ahead of real time (round 1: 101-102 % game speed in
// light rooms). With wait=0 (the old behaviour) it is still counted here, not failed; with the
// wait the strong form is checked.
unsigned long long aheadPictures = 0, waits = 0;

void fail(const char* what, std::uint64_t seed, unsigned step, long long a, long long b) {
    if (++failures <= 20)
        std::printf("COUNTEREXAMPLE %s seed=%llu step=%u values=%lld %lld\n", what,
                    static_cast<unsigned long long>(seed), step, a, b);
}

constexpr std::uint64_t frequency = 268111856;  // the 3DS system tick
constexpr std::uint64_t period = frequency / 30;

// Pictures between 5 ms and maxMs long; occasionally a stall.
void logicPaceProperties(std::uint64_t seed, unsigned cap, unsigned maxMs, bool stalls, bool wait) {
    Random random{seed * 2654435761u + 1};
    LogicPace pace{};
    pace.frequency = frequency;
    pace.cap = cap;
    pace.waitForTick = wait;
    std::uint64_t now = std::uint64_t(random.next() % (1ull << 40)) + period * 64;
    const std::uint64_t start = now;
    std::uint64_t ticks = 0, sinceStall = now, ticksSinceStall = 0, fastPictures = 0;
    bool capped = false;
    for (unsigned step = 0; step < 4000; ++step) {
        // the loop: wait for the tick when the picture comes early (game_startup.cpp, pacedAt)
        const std::uint64_t hold = pace.ahead(now);
        if (hold > period) fail("waits longer than one tick", seed, step, (long long)hold, (long long)period);
        if (!wait && hold) fail("waits with wait=0", seed, step, (long long)hold, 0);
        if (hold) ++waits;
        now += hold;
        if (wait && pace.ahead(now) != 0) fail("still ahead after the wait", seed, step, (long long)pace.ahead(now), 0);
        const unsigned got = pace.due(now);
        if (got < 1 || got > cap) fail("ticks outside 1..cap", seed, step, got, cap);
        ticks += got;
        ticksSinceStall += got;
        // Never ahead of real time by more than the one tick in progress.
        const std::uint64_t realTicks = (now - sinceStall) / period;
        if (ticksSinceStall > realTicks + 1) {
            if (wait) fail("ahead of real time with the wait (I-PACE-1)", seed, step, (long long)ticksSinceStall, (long long)realTicks + 1);
            else ++aheadPictures;
        }
        // Bounded form: ahead by at most one tick per picture shorter than a tick.
        if (ticksSinceStall > realTicks + 1 + fastPictures) fail("ahead of real time by more than the fast pictures", seed, step, ticksSinceStall, realTicks + 1 + fastPictures);
        std::uint64_t ms;
        if (stalls && random.below(200) == 0) {
            ms = 400 + random.below(3000);  // a load or the HOME menu
            sinceStall = now + ms * (frequency / 1000);
            ticksSinceStall = 0;
            // the first picture after a stall pays one tick: the stall is not caught up
            now += ms * (frequency / 1000);
            const unsigned after = pace.due(now);
            if (after != 1) fail("stall caught up", seed, step, after, 1);
            ticks += after;
            ticksSinceStall = 1;
            sinceStall = now;
            fastPictures = 0;
            ms = 5 + random.below(maxMs - 5);
        } else {
            ms = 5 + random.below(maxMs - 5);
        }
        if (ms * 30 > 1000ull * cap) capped = true;
        if (ms * (frequency / 1000) < period) ++fastPictures;
        now += ms * (frequency / 1000);
    }
    // Behind real time by at most one picture's worth when no picture was slower than the cap.
    if (!capped && !stalls) {
        const std::uint64_t realTicks = (now - start) / period;
        if (ticks + cap + 1 < realTicks) fail("fell behind real time without a capped picture", seed, 0, ticks, realTicks);
    }
}

// The counter of the clock can be anchored again (wrap, a reset) without a burst of ticks.
void logicPaceClockGoesBack(std::uint64_t seed) {
    Random random{seed + 99};
    LogicPace pace{};
    pace.frequency = frequency;
    std::uint64_t now = period * 1000;
    for (unsigned step = 0; step < 500; ++step) {
        const unsigned got = pace.due(now);
        if (got < 1 || got > LogicPace::maxTicks) fail("ticks after the clock went back", seed, step, got, 0);
        if (random.below(50) == 0) now -= random.below(unsigned(period * 20));
        else now += period / 2 + random.below(unsigned(period * 3));
    }
}

// picture-rate.txt: refreshes per tick and conservation.
void picturePaceProperties(std::uint64_t seed, unsigned refreshes, bool misses, bool flexible=false) {
    Random random{seed * 7919 + 3};
    PicturePace pace{};
    pace.refreshes = refreshes;
    pace.presentWhenLate = flexible;
    std::uint32_t now = random.next() & 0xffffffffu;  // the refresh counter may wrap
    std::uint64_t tick = 1;
    std::uint64_t ticks = 0, refreshesSeen = 0, lostToCap = 0;
    pace.begin(now, tick);
    pace.reset();
    unsigned pending = 0;  // half + debt carried by the pacer
    for (unsigned step = 0; step < 3000; ++step) {
        const unsigned beforeHalf = pace.half, beforeDebt = pace.debt;
        const unsigned got = pace.begin(now, tick);
        if (got > LogicPace::maxTicks) fail("picture lock: ticks above 4", seed, step, got, 4);
        if (pace.half > 1) fail("picture lock: half tick above one", seed, step, pace.half, 1);
        const unsigned due = refreshes + beforeHalf + beforeDebt;
        // what begin() did not pay stays carried; what is above the 4-tick cap stays as debt
        if (got * 2 + pace.half + pace.debt != due) fail("picture lock: refreshes not conserved in begin", seed, step, got * 2 + pace.half + pace.debt, due);
        ticks += got;
        unsigned elapsed = refreshes;
        if (misses && random.below(8) == 0) elapsed += 1 + random.below(2 * PicturePace::staleRefreshes);
        if(flexible){
            // All readiness times before the deadline share the same target.
            // The first refresh already available after that deadline is due.
            const auto early=now+random.below(refreshes);
            if(pace.target(early)!=now+refreshes||pace.target(now+elapsed)!=now+elapsed)
                fail("late picture waited for an extra refresh",seed,step,elapsed,pace.target(now+elapsed)-now);
        }
        const unsigned debtBefore = pace.debt;
        now += elapsed;
        tick += 1000;
        pace.presented(now, tick, tick - 10, 4480000);
        if (elapsed > refreshes + PicturePace::staleRefreshes) {
            pending = 0;  // a stall re-anchors on purpose
            if (pace.debt || pace.half) fail("picture lock: stall kept debt", seed, step, pace.debt, pace.half);
            lostToCap = 0;
            ticks = 0;
            refreshesSeen = 0;
            continue;
        }
        refreshesSeen += elapsed;
        if (elapsed > refreshes) {
            const unsigned wanted = debtBefore + elapsed - refreshes;
            if (wanted > pace.debt) lostToCap += wanted - pace.debt;
        }
        if (pace.debt > PicturePace::staleRefreshes) fail("picture lock: debt above its cap", seed, step, pace.debt, PicturePace::staleRefreshes);
        pending = pace.half + pace.debt;
        // Conservation: two refreshes per tick, plus what is carried, plus what the debt cap dropped.
        // Each begin() pays the coming period; a missed slot adds its extra refreshes as debt.
        const std::uint64_t accounted = ticks * 2 + pending + lostToCap;
        const std::uint64_t expected = refreshesSeen;
        if (accounted != expected) {
            fail("picture lock: refreshes not conserved", seed, step, (long long)accounted, (long long)expected);
            return;
        }
    }
    if (!misses && pace.debt != 0) fail("picture lock: debt without a missed slot", seed, 0, pace.debt, 0);
}

// Without misses each mode has its fixed pattern: 30 -> 1, 20 -> 1,2,1,2, 15 -> 2.
void picturePacePattern() {
    for (unsigned refreshes = 2; refreshes <= 4; ++refreshes) {
        PicturePace pace{};
        pace.refreshes = refreshes;
        std::uint32_t now = 0xfffffff0u;
        unsigned total = 0;
        for (unsigned step = 0; step < 600; ++step) {
            const unsigned got = pace.begin(now, step);
            const unsigned expected = refreshes == 2 ? 1 : refreshes == 4 ? 2 : (step % 2 == 0 ? 1 : 2);
            if (got != expected) fail("picture lock: pattern", refreshes, step, got, expected);
            total += got;
            now += refreshes;
            pace.presented(now, step + 1, step, 4480000);
        }
        if (total * 2 != 600 * refreshes) fail("picture lock: two refreshes per tick", refreshes, 600, total * 2, 600 * refreshes);
    }
}

// The loop of game_startup.cpp on a screen of 59.83 refreshes a second: the display wait of
// video_retrace.cpp (a paint starts at the refresh its deadline names, or at once when that has
// passed), the choice of the ticks before it, and the work after it.
struct Screen {
    static constexpr double refresh = 16713.68;  // microseconds
    double time{};
    std::uint32_t first{};
    unsigned interval = 2;
    std::uint32_t deadline{}, paintedAt{};
    bool started = false, painted = false;
    std::uint64_t slept = 0;  // refreshes waited for a tick
    std::uint32_t top{};      // the refresh at which the ticks were chosen
    LogicPace pace{};
    dusk::native::RefreshClock clock{};

    std::uint64_t whole() const { return std::uint64_t(time / refresh); }
    std::uint32_t count() const { return first + std::uint32_t(whole()); }
    void waitRefresh() { time = double(whole() + 1) * refresh + 1; }
    // The ticks of the picture that starts now (game_startup.cpp, pacedAt).
    unsigned ticks(bool timer = false) {
        if (!painted) waitRefresh();
        if (timer) pace.measure(frequency, frequency / 30);
        else pace.measure(60, interval);
        const auto at = [&] {
            return timer ? std::uint64_t(time * (frequency / 1e6)) + frequency : clock.picture(count(), painted, paintedAt, interval);
        };
        std::uint64_t now = at();
        if (const auto wait = pace.ahead(now)) {
            if (timer) time += double(wait) * 1e6 / frequency;
            else for (auto left = wait; left; --left) { waitRefresh(); ++slept; }
            pace.countWait(wait);
            now = at();
        }
        const unsigned got = pace.due(now);
        painted = false;
        top = count();
        return got;
    }
    // The paint after `before` microseconds, then `work` microseconds.
    void paint(double before, double work) {
        time += before;
        if (!started) { deadline = count(); started = true; }
        while (std::int32_t(count() - deadline) < 0) waitRefresh();
        paintedAt = count();
        deadline = paintedAt + interval;
        painted = true;
        time += work;
    }
};

unsigned long long timerTwos = 0, timerPictures = 0, refreshPictures = 0;

void refreshClockProperties(std::uint64_t seed) {
    Random random{seed * 104729 + 7};
    const auto screen = [&] {
        Screen s;
        s.first = std::uint32_t(random.next());
        if (random.below(2)) s.first = 0xffffffffu - random.below(3000);  // the count wraps on the way
        s.time = random.below(16000);
        return s;
    };
    for (const unsigned interval : {2u, 1u}) {
        // In time: one tick a picture, no wait, each paint `interval` refreshes after the last.
        Screen s = screen();
        s.interval = interval;
        const auto most = unsigned(interval * Screen::refresh) - 700;
        std::uint32_t last = 0;
        for (unsigned step = 0; step < 2000; ++step, ++refreshPictures) {
            const unsigned got = s.ticks();
            if (got != 1) fail("refresh clock: a picture in time has not one tick", seed, step, got, interval);
            s.paint(random.below(300), random.below(most));
            if (step && s.paintedAt - last != interval) fail("refresh clock: a paint in time starts late", seed, step, s.paintedAt - last, interval);
            last = s.paintedAt;
        }
        if (s.slept) fail("refresh clock: slept for a tick", seed, 0, (long long)s.slept, 0);

        // Late now and then: every refresh is paid once, never ahead by more than the tick in progress.
        s = screen();
        s.interval = interval;
        std::uint64_t paid = 0;
        std::uint64_t start = 0, before = 0;
        for (unsigned step = 0; step < 2000; ++step) {
            const auto wasSlept = s.slept;
            const unsigned got = s.ticks();
            paid += got * interval;
            // The refresh this picture belongs to: where its paint starts if nothing else is late.
            const std::uint64_t top = std::uint32_t(s.top - s.first);
            s.paint(random.below(300), random.below(5) ? random.below(most) : random.below(unsigned(3 * interval * Screen::refresh)));
            const std::uint64_t at = std::uint32_t(s.paintedAt - s.first);
            if (!step) { start = at; paid = 0; }
            else {
                if (paid > at - start) fail("refresh clock: ahead of the screen", seed, step, (long long)paid, (long long)(at - start));
                // What was late when the ticks were chosen is in them.
                if (top >= start + paid + interval) fail("refresh clock: caught up a picture too late", seed, step, (long long)(top - start - paid), interval);
                // Less than a tick owed, but for what this very paint was late.
                if (at - start - paid >= interval + (at - before - interval)) fail("refresh clock: refreshes lost", seed, step, (long long)(at - start - paid), interval);
            }
            if (s.slept != wasSlept) fail("refresh clock: slept after a paint", seed, step, (long long)s.slept, 0);
            before = at;
        }
    }
    {   // A loop that does not paint (loading) keeps to the logic's rate; a stall is not caught up.
        Screen s = screen();
        for (unsigned step = 0; step < 20; ++step) { s.ticks(); s.paint(100, 5000); }
        const auto from = s.whole();
        unsigned sum = 0;
        for (unsigned step = 0; step < 100; ++step) { sum += s.ticks(); s.time += random.below(9000); }
        const auto elapsed = s.whole() - from;
        if (sum * 2 > elapsed + 3 || sum * 2 + 4 < elapsed) fail("refresh clock: a loop without paints", seed, 0, sum, (long long)elapsed);
        s.time += 40 * Screen::refresh;
        if (const unsigned got = s.ticks(); got != 1) fail("refresh clock: a stall caught up", seed, 0, got, 1);
    }
    {   // A scene of 60 pictures a second between two of 30: one tick a picture all through, no wait.
        Screen s = screen();
        for (unsigned step = 0; step < 300; ++step) {
            const unsigned got = s.ticks();
            s.interval = step / 100 == 1 ? 1 : 2; // The tick sets the scene's rate, the paint asks for it.
            s.paint(100, 9000);
            if (got != 1 || s.slept) fail("refresh clock: a scene of another rate", seed, step, got, (long long)s.slept);
        }
    }
    {   // A film's timer and back: no burst, no picture without a tick.
        Screen s = screen();
        bool timer = false;
        for (unsigned step = 0; step < 600; ++step) {
            const bool change = random.below(60) == 0;
            if (change) timer = !timer;
            const unsigned got = s.ticks(timer);
            if (got < 1 || got > 2 || (change && got != 1)) fail("refresh clock: another clock", seed, step, got, timer);
            s.paint(random.below(300), random.below(20000));
        }
    }
    {   // The former clock with the same pictures in time.
        Screen s = screen();
        for (unsigned step = 0; step < 2000; ++step, ++timerPictures) {
            timerTwos += s.ticks(true) == 2;
            s.paint(random.below(300), 20000 + random.below(8000));
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    const unsigned seeds = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 400;
    unsigned cases = 0;
    for (std::uint64_t seed = 1; seed <= seeds; ++seed) {
        for (unsigned cap = 1; cap <= LogicPace::maxTicks; ++cap) {
            for (const bool wait : {true, false}) {
                logicPaceProperties(seed, cap, 33 * cap, false, wait);   // never slower than the cap
                logicPaceProperties(seed, cap, 300, false, wait);        // slower than the cap
                logicPaceProperties(seed, cap, 140, true, wait);         // with stalls
                cases += 3;
            }
        }
        logicPaceClockGoesBack(seed);
        refreshClockProperties(seed);
        for (unsigned refreshes = 2; refreshes <= 4; ++refreshes) {
            picturePaceProperties(seed, refreshes, false);
            picturePaceProperties(seed, refreshes, true);
            if(refreshes==2){
                picturePaceProperties(seed,refreshes,true,true);
                ++cases;
            }
            cases += 2;
        }
        ++cases;
    }
    picturePacePattern();
    // One picture in 356 (33.4274 ms against 33.3333), but for the runs' ends.
    if (timerTwos * 450 < timerPictures || timerTwos * 280 > timerPictures)
        fail("the timer's pictures of two ticks", 0, 0, (long long)timerTwos, (long long)timerPictures);
    {   // Two clocks that happen to show nearly the same: their difference is no debt.
        LogicPace p{};
        p.measure(60, 2);
        (void)p.due(1000);
        (void)p.due(1002);
        p.measure(61, 2);
        if (const unsigned got = p.due(1010); got != 1) fail("another clock's time taken for a debt", 0, 0, got, 1);
    }
    {   // tick-pace.txt: timer=1 goes back to it
        LogicPace a{}, b{};
        dusk::native::parseLogicPace("timer=1", a);
        dusk::native::parseLogicPace("timer=2 cap=1", b);
        if (!a.timer || b.timer || b.cap != 1) fail("tick-pace.txt timer= parsing", 0, 0, a.timer, b.timer);
    }
    {   // tick-pace.txt: wait=0 turns the wait off; anything else keeps it
        LogicPace a{}, b{}, c{};
        dusk::native::parseLogicPace("cap=2 wait=0", a);
        dusk::native::parseLogicPace("wait=1", b);
        dusk::native::parseLogicPace("wait=7 fixed=2", c);
        if (a.waitForTick || a.cap != 2 || !b.waitForTick || !c.waitForTick || c.fixed != 2)
            fail("tick-pace.txt wait= parsing", 0, 0, a.waitForTick, c.waitForTick);
        c.frequency = frequency; c.anchored = true; c.period = period; c.clock = 0;
        if (c.ahead(1) != 0) fail("a fixed pace waits", 0, 0, (long long)c.ahead(1), 0);
    }
    std::printf("logic pace properties: %u random cases, %d counterexamples; %llu waits for the tick; "
                "with wait=0 (old behaviour, I-PACE-1) %llu pictures ahead of real time; pictures of two ticks "
                "among those in time: 0 of %llu counted in refreshes, %llu of %llu with the timer\n",
                cases, failures, waits, aheadPictures, refreshPictures, timerTwos, timerPictures);
    return failures ? 1 : 0;
}
