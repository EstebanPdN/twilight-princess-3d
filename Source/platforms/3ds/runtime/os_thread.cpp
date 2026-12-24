#include "os_thread.hpp"
#include "profile.hpp"
#include "thread_backend.hpp"
#include "bootstrap.hpp"
#include "primitives.hpp"
#include "os_sync.hpp"
#include <dolphin/os.h>
#include <array>
#include <atomic>
#include <climits>
#include <cstring>
#if defined(__3DS__)
#include "light_lock_wait.hpp"
extern "C" {
#include <3ds/synchronization.h>
}
#endif

namespace native = dusk::native;
namespace {
constexpr unsigned capacity = 24;
constexpr std::uint32_t stackBudget = 2 * 1024 * 1024;
constexpr std::uint64_t stopTimeout = 2000000000;
// The exit barrier stops the workers one after another and a loader may be
// inside an SD read that takes over a second on the console.
constexpr std::uint64_t barrierTimeout = 5000000000;
// Whoever asks something of a worker (suspend, cancel, join, the exit barrier)
// repeats its signal and looks for the answer this often.
constexpr std::int64_t waitSlice = 25000000;
// A worker with nothing to do sleeps until it is signalled: every change it
// must see signals the condition it sleeps on (rouse, or the broadcasts of the
// queue itself). This only bounds the harm of a change that forgets to: one
// second lost instead of a hung console, and less than stopTimeout, so even
// then the request is answered in time. Each idle worker used to look every
// waitSlice, taking the state lock 40 times a second.
constexpr std::int64_t waitNet = 1000000000;
static_assert(std::uint64_t(waitNet) < stopTimeout);
// A lock wait observes suspension/cancellation at least this often, close to
// the 1 ms polls it replaces (OSSuspendThread waits for that acknowledgement).
constexpr std::int64_t lockSlice = 2000000;
struct Control {
    OSThread* record{};
    native::NativeThreadHandle handle{};
    void* (*entry)(void*){};
    void* argument{};
    std::uint32_t stackBytes{};
    bool cancelled{}, paused{}, done{}, joining{}, exiting{};
    std::int32_t* waitingCondition{}; // The caller's condition; it outlives the wait, so it is alive while set here.
    std::array<char, 64> name{};
    std::uint32_t order{}; // creation order: the exit barrier stops the oldest worker first
    // Zero: this worker has nothing to act on, so its next checkpoint need not
    // take the state lock (I-THR-24). Raised under that lock with every request
    // (suspended start, suspend, cancel, its own sleep); lowered only by the
    // worker, in checkpoint(), under the same lock and with nothing pending: a
    // request is never overwritten. Reading zero while a request is being made
    // is the checkpoint that ran just before it. The requester believes only
    // `paused` or `done`, and a worker looks at the request itself, under the
    // lock, before it sleeps.
    alignas(std::atomic_ref<std::uint32_t>::required_alignment) std::uint32_t attention{1};
    void publish(bool needed) { std::atomic_ref(attention).store(needed,std::memory_order_release); }
    bool needsAttention() { return std::atomic_ref(attention).load(std::memory_order_acquire)!=0; }
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
    const std::int32_t* netted{}; // the condition whose wait the safety net has just ended (its own thread only)
#endif
};
std::array<Control, capacity> controls{};
std::uint32_t stackBytes;
std::uint32_t created;
bool stopping;
thread_local Control* current;
struct ThreadExit { void* value; };
// A worker leaves by unwinding its stack. The original OS never unwinds: its
// cancellation releases the thread's mutexes where the thread stands. So they
// are released here, before the throw, while every object on the stack still
// exists: one of them may hold a locked mutex (JKRDvdAramRipper::loadToAram
// waits for the stream thread with the mutex of its stack JKRDvdFile held),
// and after the unwind the list of owned mutexes would run through destroyed
// storage (Alpha 21 on the console: an exit while the title was still loading
// ended in "Corrupt native thread mutex ownership"). Destructors that unlock
// such a mutex on the way up find it not theirs, which OSUnlockMutex ignores.
[[noreturn]] void leave(void* value) { native::releaseCurrentThreadMutexes(); native::profile::beforeUnwind(); throw ThreadExit{value}; }
struct State {
    std::int32_t lock{}, changed{}, loanLock{};
    std::array<std::int32_t, capacity> wake{};
    State() {
        native::lockInit(&lock); native::conditionInit(&changed); native::lockInit(&loanLock);
        for (auto& condition : wake) native::conditionInit(&condition);
    }
};
State& state() { static State value; return value; }
struct Guard {
    Guard() { native::lock(&state().lock); }
    ~Guard() { native::unlock(&state().lock); }
};
// For those who wait on another worker (`paused`, `done`, a released claim), in
// slices of waitSlice. A worker's own sleep never waits here: see ownWake.
void notify() { native::conditionBroadcast(&state().changed); }
void waitChanged() { native::conditionWaitTimeout(&state().changed, &state().lock, waitSlice); }
// The condition on which a suspended or sleeping worker waits: its own, because
// only one waiter per condition is safe when each waits for something else
// (I-THR-25). libctru counts a waiter, unlocks, and then sleeps only while the
// count is negative. A broadcast in between zeroes it; a second waiter on the
// same word would make it negative again and the first would sleep through its
// wake-up (51 of 20,000 resumes in the host model of the old shared condition).
std::int32_t* ownWake(const Control& slot) { return &state().wake[&slot - controls.data()]; }
// State lock held. Makes a worker look at what has just changed in its slot,
// wherever it sleeps. One that has announced a wait on its caller's condition
// but is not counted there yet misses the broadcast, so whoever needs an
// answer repeats this every waitSlice until it comes.
void rouse(Control& slot) {
    native::conditionBroadcast(ownWake(slot));
    if (slot.waitingCondition) native::conditionBroadcast(slot.waitingCondition);
}
[[noreturn]] void reject(const char* message) { OSPanic(__FILE__, __LINE__, "%s", message); }
Control* find(OSThread* record) {
    for (auto& slot : controls) if (slot.record == record) return &slot;
    return nullptr;
}
int nativePriority(OSPriority priority) { return 0x18 + (priority * 39 + 15) / 31; }
void dequeue(OSThread* thread) {
    auto* queue = thread->queue;
    if (!queue) return;
    if (thread->link.prev) thread->link.prev->link.next = thread->link.next;
    else queue->head = thread->link.next;
    if (thread->link.next) thread->link.next->link.prev = thread->link.prev;
    else queue->tail = thread->link.prev;
    thread->queue = nullptr; thread->link = {};
}
bool freeJoined(Control* slot) {
    // A successful kernel join precedes validation and free. The claim keeps
    // the slot/record stable while the backend frees stack/TLS OUTSIDE lock.
    {
        Guard guard;
        if (!slot->done || slot->record->queue || slot->record->queueMutex.head || slot->waitingCondition)
            return false;
    }
    native::platformFreeThread(slot->handle);
    Guard guard;
    slot->record->state = 0;
    stackBytes -= slot->stackBytes;
    *slot = {};
    notify();
    return true;
}
struct JoinClaim {
    Control* slot;
    ~JoinClaim() {
        if (!slot) return;
        Guard guard; slot->joining = false; notify();
    }
};
Control* awaitShutdownClaim(OSThread* record) {
    // State lock held. Cleanup may encounter a done child already claimed by
    // the main barrier; keep its caller-owned record alive until collection.
    auto* slot = find(record);
    while (stopping && slot && slot->joining) {
        waitChanged();
        slot = find(record);
    }
    return slot;
}
void collect(Control* slot, std::uint64_t timeout) {
    JoinClaim claim{slot};
    const auto start = native::platformThreadTime();
    for (;;) {
        bool aggregate;
        { Guard guard; aggregate = stopping && current; rouse(*slot); }
        const auto elapsed = native::platformThreadTime() - start;
        const auto remaining = elapsed < timeout ? timeout - elapsed : 0;
        const auto slice = aggregate || remaining > std::uint64_t(waitSlice) ? std::uint64_t(waitSlice) : remaining;
        if (native::platformJoinThread(slot->handle, slice)) break;
        // Cancellation/destructor collection may itself be noexcept cleanup.
        // During aggregate stop the main barrier owns the only deadline and
        // preserves this claim on failure; never throw/fatal from that cleanup.
        { Guard guard; aggregate = stopping && current; }
        if (aggregate) continue;
        if (current) native::threadCheckpoint();
        if (!remaining || native::platformThreadTime() - start >= timeout)
            reject("Native worker did not terminate within its join deadline");
    }
    if (!freeJoined(slot)) reject("Native thread finished with retained wait/mutex ownership");
    claim.slot = nullptr;
}
void reapDetached() {
    for (unsigned i = 0; i < capacity; ++i) {
        Control* slot = nullptr;
        {
            Guard guard; auto& candidate = controls[i];
            if (!stopping && candidate.record && candidate.done && !candidate.joining &&
                (candidate.record->attr & OS_THREAD_ATTR_DETACH)) {
                candidate.joining = true; slot = &candidate;
            }
        }
        if (slot) collect(slot, stopTimeout);
    }
}
void worker(void* argument) {
    auto* slot = static_cast<Control*>(argument);
    current = slot;
    native::bindCurrentThread(slot->record);
    void* result = nullptr;
    try {
        native::threadCheckpoint(); // OSCreateThread starts logically suspended.
        result = slot->entry(slot->argument);
    } catch (const ThreadExit& exit) {
        result = exit.value;
    } catch (...) {
        reject("Unhandled exception escaped an original native thread");
    }
    // Original OS exit releases owned mutexes; do this on their actual owner.
    native::releaseCurrentThreadMutexes();
    {
        Guard guard;
        auto* record = slot->record;
        dequeue(record);
        record->val = result;
        record->state = OS_THREAD_STATE_MORIBUND;
        slot->done = true;
        notify();
    }
    native::bindCurrentThread(nullptr);
    current = nullptr;
    // Return through libctru's own TLS/stack exit path, never svcExitThread.
}
}

namespace dusk::native {
namespace {
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
std::atomic<bool> checkpointHint{true};
std::atomic<std::uint32_t> hintHits{}, netEnds{}, netLates{};
// audio-checkpoint.txt 0 also brings back the idle workers' polls.
std::int64_t idleWait() { return checkpointHint.load(std::memory_order_relaxed) ? waitNet : waitSlice; }
void noteLate() { netLates.fetch_add(1, std::memory_order_relaxed); }
// The net ended a wait; `late` when the thread layer sees what it should have
// been signalled for. Otherwise only the caller of a wait on `condition` knows,
// and its next step tells: back to the same wait, or on to something else.
void noteNet(const std::int32_t* condition, bool late) {
    netEnds.fetch_add(1, std::memory_order_relaxed);
    if (late) noteLate(); else current->netted = condition;
}
void settleNet(const std::int32_t* next) {
    if (current->netted && current->netted != next) noteLate();
    current->netted = nullptr;
}
#else
constexpr std::int64_t idleWait() { return waitNet; }
void noteNet(const std::int32_t*, bool) {}
void settleNet(const std::int32_t*) {}
#endif
// State lock held: the calling worker sleeps until it is roused. True: the net ended it.
bool sleepOwn() { return conditionWaitTimeout(ownWake(*current), &state().lock, idleWait()); }
// The calling worker may pass its checkpoint without the state lock. Every
// OSMutex and message queue call is a checkpoint, and the audio mixer makes 15
// or more per 17.5 ms block. A worker of core 0 interrupted by the game while
// it held that lock kept the mixer waiting here for 48 to 63 ms (console test
// 027); the device holds 52.5 ms of sound.
bool undisturbed() {
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
    if (!checkpointHint.load(std::memory_order_relaxed) || current->needsAttention()) return false;
    hintHits.fetch_add(1, std::memory_order_relaxed);
    return true;
#else
    return !current->needsAttention();
#endif
}
void checkpoint(bool mutexAcquisition) {
    if (!current || undisturbed()) return;
    {
        Guard guard;
        // Normal-return destructors (not only exception unwinding) can acquire
        // heap/command locks. Aggregate stop must not throw through noexcept
        // cleanup. Defer lock-only cancellation to the next explicit wait/yield;
        // a stuck mutex then fails closed at the owner's aggregate deadline.
        if (current->exiting || (mutexAcquisition && stopping)) return;
        while (current->record->suspend && !current->cancelled) {
            current->paused = true;
            current->record->state = OS_THREAD_STATE_WAITING;
            notify();
            if (sleepOwn()) noteNet(nullptr, !current->record->suspend || current->cancelled);
        }
        current->paused = false;
        if (!current->cancelled) {
            current->record->state = OS_THREAD_STATE_RUNNING;
            current->publish(false);
            return;
        }
        current->exiting = true;
    }
    leave(nullptr);
}
#if defined(__3DS__)
// A managed worker's lock wait blocks as a counted LightLock waiter (see
// light_lock_wait.hpp), woken by the owner's unlock, instead of the earlier
// 1 ms sleeps between tries: the core-2 audio mixer lost up to 1 ms per
// contended JAS subframe.
struct CtruLockOps {
    static std::int32_t load(std::int32_t* word) { return __ldrex(word); }
    static bool store(std::int32_t* word, std::int32_t value) { return __strex(word, value); }
    static void clear() { __clrex(); }
    static void barrier() { __dmb(); }
    static std::uint64_t now() { return platformThreadTime(); }
    static void wait(std::int32_t* word, std::int64_t nanoseconds) {
        syncArbitrateAddressWithTimeout(word, ARBITRATION_WAIT_IF_LESS_THAN_TIMEOUT, 0, nanoseconds);
    }
};
bool lockWithin(std::int32_t* word, std::int64_t nanoseconds) { return lightLockWithin<CtruLockOps>(word, nanoseconds); }
#else
// Host tests keep the portable 1 ms poll; the 3DS path above blocks on the arbiter.
bool lockWithin(std::int32_t* word, std::int64_t) {
    platformThreadSleep(1000000);
    return tryLock(word);
}
#endif
std::atomic<const std::int32_t*> watchedLock{};
std::atomic<std::uint64_t> watchedMainNanoseconds{}, watchedWorkerNanoseconds{};
std::atomic<std::uint32_t> watchedMainWaits{}, watchedWorkerWaits{};
void noteWatchedWait(bool worker, std::uint64_t nanoseconds) {
    (worker ? watchedWorkerNanoseconds : watchedMainNanoseconds).fetch_add(nanoseconds, std::memory_order_relaxed);
    (worker ? watchedWorkerWaits : watchedMainWaits).fetch_add(1, std::memory_order_relaxed);
}
// Priority loan of the watched lock (I-THR-26). The kernel lends none for it: a
// loader that wakes on core 0 while the game thread (0x30) is inside would keep
// the mixer of core 3 out for its whole burst, and the device holds 52.5 ms of
// sound. Only the game thread borrows. The other owners are as urgent as the
// loaders, and the main thread is never suspended, cancelled or unwound: what
// it was lent, it gives back.
constexpr int lentPriority = 0x1b; // above every loader (JASDvd, 0x1c), below libctru's GSP and NDSP threads (0x1a, 0x18)
struct Loan {
    // 1 from before the game thread tries the lock until after it has released
    // it, 2 when it was lent a priority in between. One exchange ends that time
    // and tells which it was: a loan is seen there or cannot be made any more.
    std::atomic<std::uint32_t> inside{};
    unsigned depth{}; // of the game thread's sections; its own
    // Under state().loanLock:
    NativeThreadHandle borrower{}; // the game thread; none: nobody lends
    int own{};                     // its priority to go back to; 0: nothing is lent
    std::atomic<std::uint32_t> count{};
} loan;
struct LoanGuard {
    LoanGuard() { lock(&state().loanLock); }
    ~LoanGuard() { unlock(&state().loanLock); }
};
// A slice of waiting was not enough: the owner is not running. Shorter waits
// are the rule, and cost the game thread nothing.
void lend() {
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
    if (!checkpointHint.load(std::memory_order_relaxed)) return; // audio-checkpoint.txt 0
#endif
    if (!tryLock(&state().loanLock)) return; // Someone else is at it; the next slice looks again.
    std::uint32_t inside = 1;
    if (loan.borrower && loan.inside.compare_exchange_strong(inside, 2)) {
        const int own = platformGetThreadPriority(loan.borrower);
        if (own > lentPriority && platformSetThreadPriority(loan.borrower, lentPriority)) {
            loan.own = own;
            loan.count.fetch_add(1, std::memory_order_relaxed);
        }
    }
    unlock(&state().loanLock);
}
// The calling unmanaged thread's own priority: a loan does not show in it. A
// loan is noted before it is made, so none had come when this reads and then
// finds no note.
int ownPriority() {
    const int priority = platformGetThreadPriority({});
    if (!platformIsMainThread() || loan.inside.load() != 2) return priority;
    LoanGuard guard; return loan.own ? loan.own : priority;
}
// Inside a section a change waits for its end, as if a loan ran. Raised first:
// a loader that stopped the game thread with loanLock held would keep every
// lender out.
bool setOwnPriority(int priority) {
    if (!platformIsMainThread() || !loan.depth) return platformSetThreadPriority({}, priority);
    if (!platformSetThreadPriority({}, lentPriority)) return false;
    LoanGuard guard; loan.own = priority; loan.inside.store(2);
    return true;
}
}
bool allowPriorityLoan() {
    LoanGuard guard;
    if (!loan.borrower && platformIsMainThread()) loan.borrower = platformShareMainThread();
    return bool(loan.borrower);
}
void enterWatchedLock() {
    if (platformIsMainThread() && !loan.depth++) loan.inside.store(1, std::memory_order_relaxed);
}
void leaveWatchedLock() {
    if (!platformIsMainThread() || --loan.depth || loan.inside.exchange(0, std::memory_order_relaxed) != 2) return;
    std::atomic_thread_fence(std::memory_order_acquire); // The lender had loanLock before it wrote 2.
    int own;
    {
        // The lender may not have raised us yet: after it, or its raise would stay.
        LoanGuard guard; own = loan.own; loan.own = 0;
    }
    // Without that lock: from here on the loaders go first.
    if (own) platformSetThreadPriority({}, own);
}
void threadCheckpoint() { checkpoint(false); }
#if defined(DUSK_GAME_DIAGNOSTICS) || !defined(__3DS__)
void useCheckpointHint(bool enabled) { checkpointHint.store(enabled, std::memory_order_relaxed); }
std::uint32_t checkpointHintHits() { return hintHits.load(std::memory_order_relaxed); }
WaitNetTotals waitNetTotals() { return {netEnds.load(std::memory_order_relaxed), netLates.load(std::memory_order_relaxed)}; }
#endif
bool threadExiting() { return current && current->exiting; }
void threadLock(std::int32_t* value) {
    const bool watched = value == watchedLock.load(std::memory_order_relaxed);
    if (!current) {
        if (!watched) { lock(value); return; }
        if (tryLock(value)) return;
        const auto start = platformThreadTime();
        lock(value);
        noteWatchedWait(false, platformThreadTime() - start);
        return;
    }
    settleNet(nullptr);
#if defined(DUSK_JAS_HOLD_PROBE)
    const auto beforeCheckpoint=watched?platformThreadTime():0;
#endif
    checkpoint(true);
#if defined(DUSK_JAS_HOLD_PROBE)
    if(watched){
        // The worker state lock has been released. The JAS lock has not
        // been taken yet. A delayed scheduling checkpoint is distinct from
        // waiting behind an owner of the audio mutex.
        const auto ns=platformThreadTime()-beforeCheckpoint;
        if(ns>=2000000)
            OSReport("DLJAS_CHECK %lu\n",static_cast<unsigned long>(ns/1000));
    }
#endif
    if (tryLock(value)) return;
    const auto start = platformThreadTime();
    while (!lockWithin(value, lockSlice)) {
        if (watched) lend();
        // Suspension/cancellation requests are observed between slices.
        checkpoint(true);
        if (tryLock(value)) break;
    }
    if (watched) noteWatchedWait(true, platformThreadTime() - start);
}
void watchLockWaits(const std::int32_t* lock) { watchedLock.store(lock, std::memory_order_relaxed); }
LockWaitTotals watchedLockWaits() {
    return {watchedMainNanoseconds.load(std::memory_order_relaxed), watchedWorkerNanoseconds.load(std::memory_order_relaxed),
            watchedMainWaits.load(std::memory_order_relaxed), watchedWorkerWaits.load(std::memory_order_relaxed),
            loan.count.load(std::memory_order_relaxed)};
}
void threadConditionWait(std::int32_t* condition, std::int32_t* value) {
    if (!current) { conditionWait(condition, value); return; }
    settleNet(condition);
    bool wait, ended = false;
    {
        // A request made before this is seen here; a later one finds the
        // condition and rouses it. An exiting worker's cleanup does wait.
        Guard guard; current->waitingCondition = condition;
        wait = current->exiting || !(current->cancelled || current->record->suspend);
    }
    if (wait) ended = conditionWaitTimeout(condition, value, idleWait());
    {
        Guard guard; current->waitingCondition = nullptr;
        if (ended) noteNet(condition, current->needsAttention() && !current->exiting);
    }
    if (undisturbed()) return;
    // Never park a suspended worker while holding another queue's wait lock.
    // Reacquire before propagating exit so the caller's guard can unlock it.
    unlock(value);
    try { threadCheckpoint(); }
    catch (...) { lock(value); throw; }
    lock(value);
}
void releaseTerminatedThread(OSThread* record) {
    Control* slot;
    {
        Guard guard; slot = awaitShutdownClaim(record);
        if (!slot) return;
        if (!slot->done || slot->joining) reject("Native thread storage released before termination");
        slot->joining = true;
    }
    collect(slot, stopTimeout);
}
ThreadStats threadStats() {
    Guard guard;
    ThreadStats stats{0, stackBytes, 0};
    for (auto& slot : controls) {
        stats.workers += slot.record != nullptr;
        stats.waitingQueues += slot.record && slot.record->queue;
    }
    return stats;
}
const char* workerShutdownStatusName(WorkerShutdownStatus status) {
    switch (status) {
    case WorkerShutdownStatus::complete: return "complete";
    case WorkerShutdownStatus::wrongOwner: return "wrong-owner";
    case WorkerShutdownStatus::timedOut: return "deadline-expired";
    case WorkerShutdownStatus::retainedOwnership: return "retained-wait-or-mutex-ownership";
    }
    return "unknown";
}
WorkerShutdownResult shutdownWorkers(std::uint64_t timeout) {
    const auto start = platformThreadTime();
    if (timeout > barrierTimeout) timeout = barrierTimeout;
    const auto remainingTime = [&] {
        const auto elapsed = platformThreadTime() - start;
        return elapsed < timeout ? timeout - elapsed : std::uint64_t(0);
    };
    unsigned joined = 0;
    const auto result = [&](WorkerShutdownStatus status) {
        Guard guard;
        WorkerShutdownResult value{status, {0, stackBytes, 0}, joined, 0};
        for (auto& slot : controls) {
            value.remaining.workers += slot.record != nullptr;
            value.remaining.waitingQueues += slot.record && slot.record->queue;
            value.joining += slot.record && slot.joining;
        }
        return value;
    };
    if (current || !platformIsMainThread()) return result(WorkerShutdownStatus::wrongOwner);
    {
        Guard guard;
        stopping = true; // Serialized with the last creation admission/handle capture.
        notify();
    }
    for (;;) {
        Control* ready = nullptr;
        bool any = false;
        {
            Guard guard;
            // One worker at a time, the oldest first, the next one only when
            // none is still on its way out. A worker that serves others (the
            // JKR stream, decompression and ARAM threads, made at start) is
            // older than the ones that ask it (the DVD thread, the audio task
            // thread), and those hand it objects of their own stack: the
            // stream thread reads through the JKRDvdFile that
            // JKRDvdAramRipper::loadToAram keeps on the asking thread's stack.
            // Cancelled all at once, the asking thread unwound that file
            // while the stream thread was still inside an SD read on it
            // (Alpha 21 on the console: a data abort at exit during a load).
            // A worker whose cleanup cancels a child of its own marks that
            // child itself, so the child is "on its way out" here too.
            Control* next = nullptr;
            bool leaving = false;
            for (auto& slot : controls) if (slot.record) {
                any = true;
                // Do not claim a live child needed by a parent's cleanup. Let
                // existing nested join claims finish or unwind cooperatively.
                if (!ready && slot.done && !slot.joining) ready = &slot;
                if (slot.cancelled && !slot.done) { leaving = true; rouse(slot); }
                if (!slot.cancelled && !slot.done && (!next || slot.order < next->order)) next = &slot;
            }
            if (!leaving && next) {
                next->cancelled = true;
                next->publish(true);
                rouse(*next); // Suspended start, OS sleep, suspension, queues and conditions.
            }
            if (ready) ready->joining = true;
            else if (any) {
                const auto remaining = remainingTime();
                if (remaining) conditionWaitTimeout(&state().changed, &state().lock,
                    remaining < std::uint64_t(waitSlice) ? remaining : waitSlice);
            }
        }
        if (!any) return result(WorkerShutdownStatus::complete);
        if (ready) {
            JoinClaim claim{ready};
            // done is only a logical exit marker. TLS/destructors/kernel exit
            // must finish before any stack storage is freed.
            if (!platformJoinThread(ready->handle, remainingTime())) {
                // Release our claim before reporting the retained ownership.
                { Guard guard; ready->joining = false; notify(); }
                claim.slot = nullptr;
                return result(WorkerShutdownStatus::timedOut);
            }
            if (!freeJoined(ready)) {
                { Guard guard; ready->joining = false; notify(); }
                claim.slot = nullptr;
                return result(WorkerShutdownStatus::retainedOwnership);
            }
            claim.slot = nullptr;
            ++joined;
        }
        if (!remainingTime()) return result(WorkerShutdownStatus::timedOut);
    }
}
void sleepThreadWhile(OSThreadQueue* queue, const bool* paused) {
    if (!queue || !current) reject("Native thread sleep requires a managed worker and queue");
    threadCheckpoint();
    {
        Guard guard;
        if (paused && !std::atomic_ref<bool>(*const_cast<bool*>(paused)).load(std::memory_order_acquire)) return;
        auto* record = current->record;
        if (record->queue) reject("Native thread already belongs to a wait queue");
        current->publish(true); // `paused` and the state change here: the checkpoint after the sleep restores them.
        record->queue = queue; record->link.prev = queue->tail;
        if (queue->tail) queue->tail->link.next = record; else queue->head = record;
        queue->tail = record;
        record->state = OS_THREAD_STATE_WAITING;
        while (record->queue && !current->cancelled) {
            current->paused = record->suspend > 0;
            notify();
            if (sleepOwn()) noteNet(nullptr, !record->queue || current->cancelled || (record->suspend > 0) != current->paused);
        }
        dequeue(record);
    }
    threadCheckpoint();
}
}

namespace dusk::native {
#if !defined(__3DS__)
// The host contract uses the real JKR constructors with a host thread backend.
// APT placement exists only in the console backend.
bool createLoaderThread(const char*,OSThread* record,void* (*entry)(void*),void* argument,
                        void* stackTop,std::uint32_t size,int priority,std::uint16_t attr,int core){
    return createThreadOnCore(record,entry,argument,stackTop,size,priority,attr,core);
}
#endif
bool createThreadOnCore(OSThread* record, void* (*entry)(void*), void* argument,
                    void* stackTop, std::uint32_t size, int priority, std::uint16_t attr, int core) {
    // -2 the title's core; 0-3 a core of the New 3DS (the kernel decides: 1
    // needs APT_SetAppCpuTimeLimit first, 3 is refused on many consoles).
    if(core!=-2&&(core<0||core>3))return false;
    if (!record || !entry || priority < 0 || priority > 31 || (attr & ~OS_THREAD_ATTR_DETACH) ||
        !size || size > 512 * 1024 ||
        (stackTop && (reinterpret_cast<std::uintptr_t>(stackTop) < size || reinterpret_cast<std::uintptr_t>(stackTop) % 8))) return FALSE;
    { Guard guard; if (stopping) return FALSE; }
    reapDetached();
    Guard guard;
    if (stopping || find(record)) return FALSE;
    Control* slot = nullptr;
    for (auto& candidate : controls) if (!candidate.record) { slot = &candidate; break; }
    const std::uint32_t bytes = ((size < 32768 ? 32768 : size) + 7) & ~7u;
    if (!slot || bytes > stackBudget - stackBytes) return FALSE;
    *record = {};
    record->state = OS_THREAD_STATE_READY; record->attr = attr;
    record->suspend = 1; record->base = record->priority = priority;
    // These are caller compatibility bounds, not libctru's private stack/TLS.
    // Null means backend-owned stack with unavailable public stack addresses.
    record->stackBase = static_cast<u8*>(stackTop);
    record->stackEnd = stackTop ? reinterpret_cast<u8*>(reinterpret_cast<std::uintptr_t>(stackTop) - size) : nullptr;
    *slot = {}; slot->record = record; slot->entry = entry; slot->argument = argument; slot->stackBytes = bytes;
    slot->order = ++created;
    slot->handle = native::platformCreateThread(worker, slot, bytes, nativePriority(priority), core);
    if (!slot->handle) { *slot = {}; *record = {}; return FALSE; }
    stackBytes += bytes;
    return TRUE;
}
}
extern "C" {
BOOL OSCreateThread(OSThread* record, void* (*entry)(void*), void* argument,
                    void* stackTop, u32 size, OSPriority priority, u16 attr) {
    return native::createThreadOnCore(record,entry,argument,stackTop,size,priority,attr,-2);
}
s32 OSResumeThread(OSThread* record) {
    if (!record) return 0;
    Guard guard; auto* slot = find(record);
    if (!slot || slot->done) return 0;
    const auto previous = record->suspend;
    if (previous) --record->suspend;
    rouse(*slot);
    return previous;
}
s32 OSSuspendThread(OSThread* record) {
    if (!record) return 0;
    s32 previous;
    {
        Guard guard; auto* slot = find(record);
        if (!slot) reject("Cannot suspend an unmanaged native thread");
        if (slot->done) return 0;
        if (record->suspend == INT32_MAX) reject("Native suspend count overflow");
        previous = record->suspend++;
        slot->publish(true);
        if (slot != current) {
            const auto start = native::platformThreadTime();
            while (!slot->paused && !slot->done) {
                if (native::platformThreadTime() - start >= stopTimeout)
                    reject("Native suspension was not acknowledged at a cooperative boundary");
                rouse(*slot);
                waitChanged();
            }
            return previous;
        }
    }
    native::threadCheckpoint();
    return previous;
}
void OSCancelThread(OSThread* record) {
    if (!record) return;
    Control* slot;
    {
        Guard guard; slot = awaitShutdownClaim(record);
        if (!slot) {
            if (!record->state) return;
            reject("Cannot cancel an unmanaged native thread");
        }
        if (slot->joining) reject("Concurrent native thread join/cancellation");
        slot->cancelled = true;
        slot->publish(true); // collect() rouses it
        if (slot == current) slot->exiting = true;
        else slot->joining = true;
    }
    if (slot == current) leave(nullptr);
    collect(slot, stopTimeout);
}
void OSDetachThread(OSThread* record) {
    if (!record) return;
    bool collectNow = false;
    {
        Guard guard; auto* slot = awaitShutdownClaim(record);
        if (!slot) {
            if (!record->state) return;
            reject("Cannot detach an unmanaged native thread");
        }
        if (slot->joining) reject("Native detach raced an existing join");
        record->attr |= OS_THREAD_ATTR_DETACH;
        collectNow = slot->done;
    }
    if (collectNow) native::releaseTerminatedThread(record);
}
BOOL OSJoinThread(OSThread* record, void** result) {
    if (!record) return FALSE;
    Control* slot;
    {
        Guard guard; slot = find(record);
        if (!slot || slot == current || slot->joining || (record->attr & OS_THREAD_ATTR_DETACH)) return FALSE;
        slot->joining = true;
    }
    JoinClaim claim{slot};
    if (current) {
        // A managed caller must remain cancellable while waiting for another
        // real worker. Unwinding releases only its claim; the child stays live.
        while (!native::platformJoinThread(slot->handle, waitSlice)) native::threadCheckpoint();
    } else if (!native::platformJoinThread(slot->handle, UINT64_MAX)) reject("Native join failed");
    { Guard guard; if (result) *result = record->val; }
    if (!freeJoined(slot)) reject("Native thread finished with retained wait/mutex ownership");
    claim.slot = nullptr;
    // A child may exit at the same time cancellation arrives. Observe it here
    // even after a successful join, before caller cleanup takes mutexes.
    native::threadCheckpoint();
    return TRUE;
}
void OSExitThread(void* result) {
    if (!current) reject("Cannot exit an unmanaged native thread");
    { Guard guard; current->exiting = true; }
    leave(result);
}
BOOL OSIsThreadSuspended(OSThread* record) {
    if (!record) return FALSE;
    Guard guard; return record->suspend > 0;
}
BOOL OSIsThreadTerminated(OSThread* record) {
    if (!record) return TRUE;
    Guard guard; auto* slot = find(record);
    return slot ? slot->done : record->state == 0;
}
void OSYieldThread() { native::threadCheckpoint(); native::platformThreadSleep(0); }
BOOL OSSetThreadPriority(OSThread* record, OSPriority priority) {
    if (!record || priority < 0 || priority > 31) return FALSE;
    Guard guard; auto* slot = find(record);
    if (slot ? slot->done : record != OSGetCurrentThread()) return FALSE;
    if (!(slot ? native::platformSetThreadPriority(slot->handle, nativePriority(priority))
               : native::setOwnPriority(nativePriority(priority)))) return FALSE;
    record->base = record->priority = priority;
    return TRUE;
}
s32 OSGetThreadPriority(OSThread* record) {
    if (!record) reject("Null native priority owner");
    Guard guard; auto* slot = find(record);
    if (slot) return record->base;
    if (record != OSGetCurrentThread()) reject("Unknown native priority owner");
    const int priority = native::ownPriority();
    if (priority < 0x18 || priority > 0x3f) reject("Native kernel priority query failed");
    return ((priority - 0x18) * 31 + 19) / 39;
}
void OSSetThreadSpecific(s32 index, void* value) {
    if (index < 0 || index >= OS_THREAD_SPECIFIC_MAX) reject("Invalid native TLS index");
    OSGetCurrentThread()->specific[index] = value;
}
void* OSGetThreadSpecific(s32 index) {
    if (index < 0 || index >= OS_THREAD_SPECIFIC_MAX) reject("Invalid native TLS index");
    return OSGetCurrentThread()->specific[index];
}
void OSInitThreadQueue(OSThreadQueue* queue) {
    if (!queue) reject("Null native thread queue");
    Guard guard; queue->head = queue->tail = nullptr;
}
void OSSleepThread(OSThreadQueue* queue) {
    native::sleepThreadWhile(queue, nullptr);
}
void OSWakeupThread(OSThreadQueue* queue) {
    if (!queue) reject("Null native wake queue");
    Guard guard;
    while (queue->head) {
        auto* record = queue->head;
        auto* slot = find(record);
        if (!slot) reject("Foreign worker in native wait queue");
        dequeue(record); record->state = OS_THREAD_STATE_READY;
        rouse(*slot);
    }
}
void OSSetCurrentThreadName(const char* name) {
    if (!name) reject("Null native thread name");
    std::array<char, 64> label{};
    std::size_t size = 0;
    for (; size + 1 < label.size() && name[size]; ++size) label[size] = name[size];
    {
        Guard guard;
        if (current) current->name = label;
    }
    // Actual bounded diagnostic label; no unsupported kernel rename is claimed.
    OSReport("Native worker %p: %s\n", OSGetCurrentThread(), label.data());
}
}
