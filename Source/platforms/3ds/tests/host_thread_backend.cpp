// Explicit host-only backend: actual std::threads/joins and monotonic waits.
// Priority values model the native kernel API contract; host scheduling is not
// a New3DS priority/performance test. Never linked into the game CMake target.
#include "../runtime/thread_backend.hpp"
#if defined(DUSK_TEST_WORKER_SHUTDOWN)
#include "../runtime/os_thread.hpp"
#endif
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <new>
#include <thread>

namespace {
struct HostThread {
    std::thread worker;
    std::mutex lock;
    std::condition_variable changed;
    bool finished{};
    std::atomic<int> priority{};
};
std::atomic<int> mainPriority{0x30},lastCore{-2};
const auto mainThread = std::this_thread::get_id();
std::atomic<unsigned> liveHandles{}, freedHandles{}, successfulJoins{};
std::atomic<unsigned> activeJoins{};
std::atomic<bool> holdPriorityCalls{}, priorityCallHeld{};
#if defined(DUSK_TEST_WORKER_SHUTDOWN)
std::atomic<std::uint64_t> lastBudget{};
#endif
struct Completion {
    HostThread* thread{};
    ~Completion() {
        // Initialized before entry's TLS. Publish only after its destructors,
        // so bounded joins also cover real thread-local cleanup/I/O.
        { std::lock_guard guard(thread->lock); thread->finished = true; }
        thread->changed.notify_all();
    }
};
}
namespace dusk::native {
bool platformIsMainThread() { return std::this_thread::get_id() == mainThread; }
unsigned testLiveThreadHandles() { return liveHandles.load(); }
unsigned testFreedThreadHandles() { return freedHandles.load(); }
unsigned testSuccessfulThreadJoins() { return successfulJoins.load(); }
unsigned testActiveThreadJoins() { return activeJoins.load(); }
#if defined(DUSK_TEST_WORKER_SHUTDOWN)
std::uint64_t testJoinBudget() { return lastBudget.load(); }
#endif
int testLastRequestedCore(){return lastCore.load();}
namespace {
// The empty handle is the caller, here always the main thread.
bool sharedMain(NativeThreadHandle input) { return input.owner == &mainPriority; }
std::atomic<int>& priorityOf(NativeThreadHandle input) {
    return input && !sharedMain(input) ? static_cast<HostThread*>(input.owner)->priority : mainPriority;
}
// A worker that lends the main thread a priority can lose its own core before
// each kernel call: up to a quarter of a millisecond in one call of four.
void stumble() {
    thread_local std::uint32_t random = std::uint32_t(platformThreadTime()) | 1;
    random ^= random << 13; random ^= random >> 17; random ^= random << 5;
    if (random % 4 == 0) std::this_thread::sleep_for(std::chrono::microseconds(random / 4 % 256));
}
}
NativeThreadHandle platformCreateThread(void (*entry)(void*), void* argument, std::size_t bytes, int priority, int core) {
    if(core!=-2&&core!=0&&core!=2)return {};
    lastCore=core;
    if (!entry || bytes < 32768 || priority < 0x18 || priority > 0x3f) return {};
    auto* thread = new(std::nothrow) HostThread;
    if (!thread) return {};
    thread->priority = priority;
    try {
        thread->worker = std::thread([=] {
            thread_local Completion completion{thread};
            entry(argument);
        });
    } catch (...) { delete thread; return {}; }
    ++liveHandles;
    return {thread, 0};
}
bool platformJoinThread(NativeThreadHandle input, std::uint64_t timeout) {
#if defined(DUSK_TEST_WORKER_SHUTDOWN)
    (void)threadStats(); // Deadlocks if production holds the state lock here.
    lastBudget=timeout;
#endif
    struct ActiveJoin { ActiveJoin() { ++activeJoins; } ~ActiveJoin() { --activeJoins; } } active;
    auto* thread = static_cast<HostThread*>(input.owner);
    if (!thread) return false;
    std::unique_lock guard(thread->lock);
    if (timeout == UINT64_MAX) thread->changed.wait(guard, [&] { return thread->finished; });
    else if (!thread->changed.wait_for(guard, std::chrono::nanoseconds(timeout), [&] { return thread->finished; })) return false;
    guard.unlock();
    if (thread->worker.joinable()) thread->worker.join();
    ++successfulJoins;
    return true;
}
void platformFreeThread(NativeThreadHandle input) {
#if defined(DUSK_TEST_WORKER_SHUTDOWN)
    (void)threadStats(); // Free must also be outside the production state lock.
#endif
    auto* thread = static_cast<HostThread*>(input.owner);
    assert(!thread->worker.joinable() && "stack/TLS free before actual thread join");
    delete thread; --liveHandles; ++freedHandles;
}
// A change of another thread's priority calls the kernel with a lock taken (the
// thread table's, or the loan's): a call held here is a thread interrupted
// while it owns that lock.
void testHoldPriorityCalls(bool hold) { if (hold) priorityCallHeld = false; holdPriorityCalls = hold; }
bool testPriorityCallHeld() { return priorityCallHeld.load(); }
bool platformSetThreadPriority(NativeThreadHandle input, int priority) {
    while (input && holdPriorityCalls) { priorityCallHeld = true; std::this_thread::sleep_for(std::chrono::milliseconds(1)); }
    if (priority < 0x18 || priority > 0x3f) return false;
    if (sharedMain(input)) stumble();
    priorityOf(input) = priority;
    return true;
}
int platformGetThreadPriority(NativeThreadHandle input) {
    if (sharedMain(input)) stumble();
    return priorityOf(input);
}
NativeThreadHandle platformShareMainThread() { return {&mainPriority, 0}; }
void platformThreadSleep(std::int64_t ns) {
    if (ns) std::this_thread::sleep_for(std::chrono::nanoseconds(ns));
    else std::this_thread::yield();
}
std::uint64_t platformThreadTime() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
}
