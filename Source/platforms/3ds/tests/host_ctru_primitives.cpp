// Test-only: libctru's LightLock and CondVar (transcribed from the disassembly
// of libctru.a, synchronization.o) over a model of the kernel's address
// arbiter, behind the same interface as host_primitives.cpp.
// std::condition_variable hides the console's hazard: libctru counts a waiter
// in the word, unlocks, and only then asks the kernel to sleep "while the word
// is negative". The kernel looks once, at that moment. A broadcast in between
// zeroes the word, which is enough for one waiter; but if another thread starts
// to wait on the same word before the first one reaches the kernel, the word
// is negative again and the first one sleeps through its wake-up.
#include "../runtime/primitives.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <list>
#include <mutex>
#include <thread>

namespace {
struct Sleeper { std::int32_t* word; std::condition_variable wake; bool signalled{}; };
std::mutex arbiter;
std::list<Sleeper*> sleepers;
std::atomic<unsigned long> waits{};
std::atomic<void (*)(std::int32_t*, bool)> interrupt{};
// A thread can lose its core with the lock just taken, and with the release still to do.
void interrupted(std::int32_t* word, bool taken) { if (const auto test = interrupt.load()) test(word, taken); }
thread_local std::uint32_t random = 0x9e3779b9u ^ std::uint32_t(reinterpret_cast<std::uintptr_t>(&random) >> 4);
// Widens the windows between two steps: a thread of the console can lose its
// core to the game thread for a whole slice at any of them.
void step() {
    random ^= random << 13; random ^= random >> 17; random ^= random << 5;
    if (random % 8 == 0) std::this_thread::yield();
    if (random % 512 == 0) std::this_thread::sleep_for(std::chrono::microseconds(200));
}
std::atomic_ref<std::int32_t> at(std::int32_t* word) { return std::atomic_ref<std::int32_t>(*word); }
// One ldrex/strex loop: `change` gives the word's new value. The old one is returned.
template<class F> std::int32_t update(std::int32_t* word, F change) {
    auto value = at(word).load();
    while (!at(word).compare_exchange_weak(value, change(value))) {}
    return value;
}
// svcArbitrateAddress, WAIT_IF_LESS_THAN(0): true after a timeout.
bool sleepWhileNegative(std::int32_t* word, std::int64_t nanoseconds) {
    std::unique_lock guard(arbiter);
    if (at(word).load() >= 0) return false;
    Sleeper self{word, {}, false}; sleepers.push_back(&self);
    const auto signalled = [&] { return self.signalled; };
    if (nanoseconds < 0) { self.wake.wait(guard, signalled); return false; }
    if (self.wake.wait_for(guard, std::chrono::nanoseconds(nanoseconds), signalled)) return false;
    sleepers.remove(&self);
    return true;
}
// svcArbitrateAddress, SIGNAL: `count` threads asleep on the word, all when negative.
void signal(std::int32_t* word, int count) {
    std::lock_guard guard(arbiter);
    for (auto it = sleepers.begin(); it != sleepers.end() && count;) {
        if ((*it)->word != word) { ++it; continue; }
        (*it)->signalled = true; (*it)->wake.notify_one();
        it = sleepers.erase(it); --count;
    }
}
// CondVar_Wait and CondVar_WaitTimeout up to the kernel call.
void beginWait(std::int32_t* condition, std::int32_t* lock) {
    ++waits;
    update(condition, [](std::int32_t v) { return v - 1; });
    step();
    dusk::native::unlock(lock);
    step();
}
}
namespace dusk::native {
unsigned long testConditionWaits() { return waits.load(); }
void testInterruptLocks(void (*test)(std::int32_t* word, bool taken)) { interrupt = test; }
void lockInit(std::int32_t* word) { at(word).store(1); }
bool tryLock(std::int32_t* word) {
    auto value = at(word).load();
    do if (value < 0) return false;
    while (!at(word).compare_exchange_weak(value, value == 0 ? -1 : -value));
    interrupted(word, true);
    return true;
}
void lock(std::int32_t* word) {
    const auto before = update(word, [](std::int32_t v) { return v == 0 ? -1 : v < 0 ? v - 1 : -v; });
    if (before >= 0) { interrupted(word, true); return; }
    for (;;) { // Counted: take the lock with one waiter fewer once it is free.
        sleepWhileNegative(word, -1);
        auto value = at(word).load();
        while (value >= 0) if (at(word).compare_exchange_weak(value, 1 - value)) { interrupted(word, true); return; }
    }
}
void unlock(std::int32_t* word) {
    interrupted(word, false);
    const auto before = update(word, [](std::int32_t v) { return -v; });
    step();
    if (before < -1) signal(word, 1);
}
void conditionInit(std::int32_t* word) { at(word).store(0); }
void conditionWait(std::int32_t* condition, std::int32_t* value) {
    beginWait(condition, value);
    sleepWhileNegative(condition, -1);
    lock(value);
}
bool conditionWaitTimeout(std::int32_t* condition, std::int32_t* value, std::int64_t nanoseconds) {
    beginWait(condition, value);
    bool ended = sleepWhileNegative(condition, nanoseconds < 0 ? 0 : nanoseconds);
    step();
    if (ended) ended = update(condition, [](std::int32_t v) { return v < 0 ? v + 1 : v; }) < 0;
    lock(value);
    return ended;
}
void conditionBroadcast(std::int32_t* condition) {
    if (update(condition, [](std::int32_t v) { return v < 0 ? 0 : v; }) < 0) { step(); signal(condition, -1); }
}
}
