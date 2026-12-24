#include <JSystem/JAudio2/JASCriticalSection.h>
#include "os_thread.hpp"
#include <cstdint>
namespace dusk::native {
std::uint64_t gxProfileTick();
}

namespace {
struct AudioLock {
    OSMutex mutex;
#if defined(DUSK_JAS_HOLD_PROBE)
    // Protected by mutex. Recursive acquisition keeps the outer owner.
    std::uint64_t acquired{};
    std::uintptr_t caller{};
    unsigned depth{},reports{};
    unsigned waitUs{},waitReports{};
    std::uintptr_t previousCaller{};
#endif
    AudioLock() { OSInitMutex(&mutex); }
};
AudioLock& audioLock() {
    // Same process-wide recursive exclusion as the desktop JAS adapter.
    // The native OS mutex uses libctru primitives and retains thread ownership.
    static AudioLock lock;
    return lock;
}
}
// Census (d_native_logic.h secAudioLock, package logic 2026-12-03): while the
// game thread runs mDoAud_Execute on a timed picture it sets the flag of its
// own thread, and a lock it could not take at once is timed here.
thread_local bool duskAudioLockTimed;
unsigned long long duskAudioLockWaitTicks;
unsigned duskAudioLockWaits;
JASCriticalSection::JASCriticalSection() {
    auto& lock=audioLock();
#if defined(DUSK_JAS_HOLD_PROBE)
    const auto request=dusk::native::gxProfileTick();
#endif
    // Outside the lock on both ends: a loader can stop the game thread at any
    // point in between, and then the mixer lends it a priority.
    dusk::native::enterWatchedLock();
    if (!duskAudioLockTimed) {
        OSLockMutex(&lock.mutex);
    } else if (!OSTryLockMutex(&lock.mutex)) {
        const unsigned long long start = dusk::native::gxProfileTick();
        OSLockMutex(&lock.mutex);
        duskAudioLockWaitTicks += dusk::native::gxProfileTick() - start;
        duskAudioLockWaits++;
    }
#if defined(DUSK_JAS_HOLD_PROBE)
    if(!lock.depth++){
        lock.previousCaller=lock.caller;
        lock.caller=reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
        lock.acquired=dusk::native::gxProfileTick();
        const auto elapsed=lock.acquired-request;
        lock.waitUs=elapsed>=268111856ull/500?unsigned((elapsed*1000000ull)/268111856ull):0;
    }
#endif
}
JASCriticalSection::~JASCriticalSection() {
    auto& lock=audioLock();
#if defined(DUSK_JAS_HOLD_PROBE)
    unsigned duration=0,address=0,wait=0,previous=0;
    if(!--lock.depth){
        if(lock.waitUs&&lock.waitReports<256){
            wait=lock.waitUs;previous=unsigned(lock.previousCaller);
            address=unsigned(lock.caller);++lock.waitReports;
        }
        const auto elapsed=dusk::native::gxProfileTick()-lock.acquired;
        if(elapsed>268111856ull/200 && lock.reports<256){
            duration=unsigned((elapsed*1000000ull)/268111856ull);
            address=unsigned(lock.caller);
            ++lock.reports;
        }
    }
#endif
    OSUnlockMutex(&lock.mutex);
    dusk::native::leaveWatchedLock();
#if defined(DUSK_JAS_HOLD_PROBE)
    // Never cross the log lock while holding JAS.
    if(duration)OSReport("DLJAS %08x %u\n",address,duration);
    if(wait)OSReport("DLJAS_WAIT %08x %08x %u\n",address,previous,wait);
#endif
}
