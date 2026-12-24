#pragma once
// How long a finished picture stays on the top screen (gpu_sync_ctru.cpp).
#include <atomic>
#include <bit>
#include <cstdint>

namespace dusk::native {
// A picture is finished when its display transfer ends. Up to 2026-12-22 the
// buffer swap was asked for right there, so the picture came on show at the
// next refresh. The painter starts one every two refreshes: where its work
// ends close to a refresh, chance decided on which side of it the picture
// fell, and it stayed on show for one refresh and the next one for three,
// although both had taken 33 ms (2 to 10 % of the pictures of the rooms and
// scenes with time to spare).
//
// The lock keeps a finished picture until the one before it has been on show
// for `interval` refreshes. None is shown for less. A late one moves the ones
// after it by a refresh, and from then on a picture up to a refresh late is
// still in time. The game waits for nothing it would not wait for anyway: the
// painter starts no sooner than two refreshes after its last start.
//
// The caller holds one gate around ready(), refresh() and submitted()
// (lifecycleGate). ready() runs when the transfer has ended (Citro3D's swap
// call), refresh() at each refresh of the top screen, both on GSP's event
// thread. The game thread sets the interval and reads open() before it sends
// the next picture to the screen's other buffer: until the swap has taken
// effect that buffer is the one on show, or holds the kept picture.
//
// `now` is Citro3D's count of the top screen's refreshes: a swap asked for
// while it is `now` takes effect at refresh now + 1. Differences are modular.
struct RefreshLock {
    enum State : unsigned { settled, asked, kept };
    static constexpr unsigned longest = 4;  // no interval is longer

    std::atomic<unsigned> interval{};  // 0: every finished picture is asked for at once
    std::atomic<unsigned> state{settled};
    // Whether refresh() is being called at all: without it nothing would ask
    // for a kept picture (Citro3D takes its callback off when the game is
    // suspended).
    std::atomic<bool> running{};
    // Running totals, for the difference of two readings (each reader keeps its
    // own last one): how many refreshes each picture was on show (1, 2, 3, 4 or
    // more; 0 cannot happen), how many were finished with an interval in force,
    // how many of those were kept, and how many swaps had not taken effect at
    // the refresh after they were asked for.
    struct Counts { std::uint32_t shown[5]{}, locked{}, kept{}, late{}; };

    bool open() const { return state.load(std::memory_order_acquire) != settled; }
    bool holding() const { return state.load(std::memory_order_acquire) == kept; }
    // The former rule (one refresh since the last picture was seen complete)
    // is enough only while this is false.
    bool locking() const { return interval.load(std::memory_order_relaxed) || holding(); }

    // A picture is finished. True: ask for its swap now, then submitted().
    // False: it is kept, refresh() says when.
    bool ready(std::uint32_t now, bool stereo) {
        twoEyes = stereo;
        if (interval.load(std::memory_order_relaxed)) count(counted.locked);
        if (!running.load(std::memory_order_relaxed) || !known || due(now)) return true;
        state.store(kept, std::memory_order_release);
        count(counted.kept);
        return false;
    }
    // Refresh `now` of the top screen has begun; `pending`: the swap asked for
    // last has still not taken effect. True: ask for the kept picture's swap
    // now, then submitted().
    bool refresh(std::uint32_t now, bool pending) {
        const unsigned was = state.load(std::memory_order_relaxed);
        if (was == asked) {
            if (pending) {
                count(counted.late);
                return false;
            }
            if (known) count(counted.shown[now - since < 4 ? now - since : 4]);
            since = now;
            known = true;
            state.store(settled, std::memory_order_release);
            return false;
        }
        return was == kept && due(now);
    }
    // The swap has just been asked for.
    void submitted() { state.store(asked, std::memory_order_release); }
    bool stereo() const { return twoEyes; }
    Counts counts() const {
        Counts out;
        for (unsigned n = 0; n < 5; ++n) out.shown[n] = counted.shown[n].load(std::memory_order_relaxed);
        out.locked = counted.locked.load(std::memory_order_relaxed);
        out.kept = counted.kept.load(std::memory_order_relaxed);
        out.late = counted.late.load(std::memory_order_relaxed);
        return out;
    }

private:
    struct { std::atomic<std::uint32_t> shown[5]{}, locked{}, kept{}, late{}; } counted;
    std::uint32_t since{};    // the refresh at which the picture on show came
    bool known{};             // since is one that was seen
    bool twoEyes{};           // of the picture finished last

    static void count(std::atomic<std::uint32_t>& n) { n.fetch_add(1, std::memory_order_relaxed); }
    // Asked for now, the picture comes on show `interval` refreshes after the
    // one before it, or later.
    bool due(std::uint32_t now) const {
        const unsigned least = interval.load(std::memory_order_relaxed);
        return !least || std::bit_cast<std::int32_t>(now + 1 - (since + (least < longest ? least : longest))) >= 0;
    }
};
}  // namespace dusk::native
