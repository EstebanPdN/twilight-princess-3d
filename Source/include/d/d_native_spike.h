#ifndef D_NATIVE_SPIKE_H
#define D_NATIVE_SPIKE_H
// Spike parts (3DS timing diagnostic). owner-spikes.txt names the process that
// takes a slow picture; this splits one process's execute into its steps. Off
// by default: one load and a test per step. On, a step list is logged only for
// an execute longer than 5 ms (or the second argument, in us), one line per step
// of a tenth of that or more; and the diagnostic build adds all of them up (Means).
#if defined(DUSK_TARGET_3DS)
#include <dolphin/os.h>
#if defined(DUSK_GAME_DIAGNOSTICS)
#include <cstdio>
#endif

namespace dNativeSpike {

// Set once by the game thread while boot options are applied (owner-spikes.txt).
inline bool parts = false;

constexpr unsigned capacity = 40;  // steps of one owner

#if defined(DUSK_GAME_DIAGNOSTICS)
// What the steps cost in all pictures, not only in the slow ones: a line with
// the means of every 300 runs of an owner. The slow pictures alone said 1 ms for
// the logic of the HUD, which takes 0.3 ms. Game thread only.
struct Means {
    static constexpr unsigned period = 300;
    const char* owner = NULL;
    unsigned runs = 0, count = 0;
    const char* names[capacity];
    u64 ticks[capacity];

    static Means* of(const char* i_owner) {
        static Means owners[12];
        for (Means& means : owners) {
            if (means.owner == NULL) means.owner = i_owner;
            if (means.owner == i_owner) return &means;
        }
        return NULL;
    }
    // `near`: where the step is likely to be, they come in the same order.
    void add(const char* i_name, u32 i_ticks, unsigned near) {
        unsigned at = near < count && names[near] == i_name ? near : 0;
        while (at < count && names[at] != i_name) ++at;
        if (at == capacity) return;
        if (at == count) {
            names[count] = i_name;
            ticks[count++] = 0;
        }
        ticks[at] += i_ticks;
    }
    void ran() {
        if (++runs < period) return;
        const auto us = [](u64 i_ticks) { return f64(OSTicksToMicroseconds(i_ticks)) / period; };
        u64 all = 0, small = 0;
        for (unsigned i = 0; i < count; ++i) all += ticks[i];
        char line[200];  // the log keeps 255 characters of a line
        int at = std::snprintf(line, sizeof(line), "%.1f:", us(all));
        for (unsigned i = 0; i <= count; ++i) {
            const bool rest = i == count;
            const f64 mean = us(rest ? small : ticks[i]);
            if (!rest && mean < 1.0) {
                small += ticks[i];
                continue;
            }
            if (at > int(sizeof(line)) - 40) {
                OSReport("Native means %s, us a run: %s\n", owner, line);
                at = std::snprintf(line, sizeof(line), "more:");
            }
            at += std::snprintf(line + at, sizeof(line) - at, " %.28s %.1f", rest ? "others" : names[i], mean);
        }
        OSReport("Native means %s, us a run: %s\n", owner, line);
        runs = count = 0;
    }
};
#endif

struct Timer {
    const char* owner;
    const u32 least;
    bool on;
    unsigned count = 0;
    OSTime start = 0, last = 0;
    const char* names[capacity];
    int values[capacity];
    u32 ticks[capacity];

    explicit Timer(const char* i_owner, u32 i_least = 5000) : owner(i_owner), least(i_least), on(parts) {
        if (on) start = last = OSGetNativeTime();
    }
    void mark(const char* i_name, int i_value = -1) {
        if (!on || count >= capacity) return;
        const OSTime now = OSGetNativeTime();
        names[count] = i_name;
        values[count] = i_value;
        ticks[count++] = u32(now - last);
        last = now;
    }
    ~Timer() {
        if (!on) return;
#if defined(DUSK_GAME_DIAGNOSTICS)
        if (Means* const means = Means::of(owner)) {
            for (unsigned i = 0; i < count; ++i) means->add(names[i], ticks[i], i);
            means->ran();
        }
#endif
        const u32 total = u32(OSTicksToMicroseconds(last - start));
        if (total < least) return;
        for (unsigned i = 0; i < count; ++i) {
            const u32 us = u32(OSTicksToMicroseconds(u64(ticks[i])));
            if (us >= least / 10)
                OSReport("Native spike part %s %s(%d) us=%u of %u\n", owner, names[i], values[i], us, total);
        }
    }
};

#if defined(DUSK_GAME_DIAGNOSTICS)
// A line for every tick that makes or deletes the object of a pointer: what
// the tick paid for it, the lock flag and the halves of the shared 2D heap
// included.
template <class T>
struct OpenClock {
    const char* const name;
    T* const& object;
    T* const before;
    const OSTime start;

    OpenClock(const char* i_name, T* const& i_object)
        : name(i_name), object(i_object), before(i_object), start(OSGetNativeTime()) {}
    ~OpenClock() {
        if (object != before) {
            OSReport("Native %s: %s in %lu us\n", name, object != NULL ? "opened" : "closed",
                     static_cast<unsigned long>(OSTicksToMicroseconds(OSGetNativeTime() - start)));
        }
    }
};
#endif

}  // namespace dNativeSpike
#define DUSK_SPIKE_TIMER(...) dNativeSpike::Timer duskSpike(__VA_ARGS__)
#define DUSK_SPIKE_MARK(...) duskSpike.mark(__VA_ARGS__)
#else
#define DUSK_SPIKE_TIMER(...)
#define DUSK_SPIKE_MARK(...)
#endif

#endif
