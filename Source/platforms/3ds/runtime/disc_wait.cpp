#include "helpers/disc_read.h"
#include "disc.hpp"
#include "os_thread.hpp"
#include "thread_backend.hpp"
#include <dolphin/os.h>
#include <atomic>
#if defined(__3DS__) && defined(DUSK_GAME_STARTUP)
#include "beta_screen.hpp"
#include "freeze_guard.hpp"
#include "os_sync.hpp"
#include <3ds.h>
#endif

namespace dusk::native {
namespace {
constexpr std::int64_t retryDelay = 100'000'000;
// A card that answers within this time is a slow load to the player. After it
// the game stops and says what it waits for.
constexpr std::uint64_t quietTime = 1'000'000'000;
std::atomic<unsigned> stopping{}; // reads the game stands still for
std::atomic<std::uint32_t> damage{data::none}; // discDamage()
struct Stop {
    bool on{};
    void set() { if (!on) stopping.fetch_add(1, std::memory_order_relaxed); on = true; }
    ~Stop() {
        if (on) stopping.fetch_sub(1, std::memory_order_relaxed);
        damage.store(data::none, std::memory_order_relaxed); // another read that waits for one says so again
    }
};
#if defined(__3DS__) && defined(DUSK_GAME_STARTUP)
// A few actors read on the game thread (the first grass, Ganondorf's cloak):
// then nobody else shows the message or answers HOME. This is the middle of a
// tick or a picture, and the main loop suspends the game only between two, so
// here HOME ends the game, through the same shutdown as a reset.
void serveGameThread(bool stopped) {
    if (stopped) showDiscError(true);
    freezeGuardResultsRefresh();
    if (!aptShouldJumpToHome() && !aptShouldClose() && !freezeGuardCloseRequested()) return;
    showDiscError(false);
    releaseCurrentThreadMutexes();
    OSResetSystem(OS_RESET_SHUTDOWN, 0, FALSE);
}
#else
void serveGameThread(bool) {}
void showDiscError(bool) {}
#endif
}
std::uint32_t discDamage() { return damage.load(std::memory_order_relaxed); }
s32 discStatus() { return stopping.load(std::memory_order_relaxed) ? DVD_STATE_FATAL_ERROR : DVD_STATE_END; }
s32 waitForDisc(DVDFileInfo* info, void* output, s32 length, s32 offset, s32 priority) {
    constexpr s32 cancelled = -3;
    // The provider marks the record of a read the card failed. Without the
    // mark the request itself is wrong, and would be for ever.
    if (!info || info->cb.state != DVD_STATE_FATAL_ERROR) {
        OSReport("Native disc: refused a read of %ld bytes at %ld\n", long(length), long(offset));
        return cancelled;
    }
    // A damaged file waits too: the card may come back with a good copy of it.
    const auto damaged = [info] { return data::damagedBlock(info->startAddr); };
    OSReport("Native disc: a read of %ld bytes waits for %s\n", long(length), damaged() == data::none ? "the SD card" : "a good copy of data.twilight");
    const bool gameThread = platformIsMainThread();
    const auto start = platformThreadTime();
    s32 result;
    {
        Stop stop;
        do {
            if (const auto block = damaged(); block != data::none) damage.store(block, std::memory_order_relaxed);
            if (platformThreadTime() - start >= quietTime) stop.set();
            if (gameThread) serveGameThread(stop.on);
            threadCheckpoint();
            platformThreadSleep(retryDelay);
            info->cb.state = DVD_STATE_END;
            result = DVDReadPrio(info, output, length, offset, priority);
        } while (result < 0 && info->cb.state == DVD_STATE_FATAL_ERROR);
    }
    if (gameThread) showDiscError(false);
    OSReport("Native disc: %s after %lu ms\n", result < 0 ? "read refused" : "the SD card answered",
             static_cast<unsigned long>((platformThreadTime() - start) / 1000000));
    return result < 0 ? cancelled : result;
}
}
