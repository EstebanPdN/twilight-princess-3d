// The wake-ups of the production thread layer (os_thread.cpp, os_sync.cpp) with
// real threads: no idle worker polls, so each request and each signal must reach
// a worker wherever it sleeps, at every point of its way into the sleep.
// A lost one shows as an answer later than `soon` (the safety net alone takes a
// second) or in the layer's own count of late waits. One case per process.
// Also the priority loan of the lock that the game thread shares with the audio
// mixer (I-THR-26): this process's main thread is the game thread, and its
// priority is a number of the host backend that the test obeys.
#include "bootstrap.hpp"
#include "os_thread.hpp"
#include "primitives.hpp"
#include "thread_backend.hpp"
#include "helpers/native_thread.h"
#include <JSystem/JAudio2/JASCriticalSection.h>
#include <dolphin/os.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <thread>

using namespace std::chrono_literals;
using namespace dusk::native;
namespace {
thread_local OSThread* owner;
OSThread mainRecord{};
}
namespace dusk::native {
void bindCurrentThread(OSThread* record) { owner = record; }
std::uint64_t gxProfileTick() { return 0; }
void testHoldPriorityCalls(bool hold);
bool testPriorityCallHeld();
#if defined(DUSK_TEST_CTRU_SYNC)
unsigned long testConditionWaits();
void testInterruptLocks(void (*test)(std::int32_t* word, bool taken));
#endif
}
extern "C" {
OSThread* OSGetCurrentThread() { return owner; }
void OSReport(const char*, ...) {}
void OSPanic(const char*, int, const char* format, ...) {
    va_list args; va_start(args, format); std::vfprintf(stderr, format, args); va_end(args);
    std::abort();
}
}
namespace {
using Clock = std::chrono::steady_clock;
constexpr auto soon = 800ms;
// Not assert: the negative controls must fail in every build, with the reason.
void check(bool good, const char* what) {
    if (good) return;
    std::fprintf(stderr, "LOST: %s\n", what); std::fflush(stderr); std::abort();
}
template<class Test> void until(const char* what, Test test) {
    const auto end = Clock::now() + soon;
    while (!test()) {
        check(Clock::now() < end, what);
        std::this_thread::sleep_for(20us);
    }
}
template<class Act> void timed(const char* what, Act act) {
    const auto start = Clock::now(); act(); check(Clock::now() - start < soon, what);
}
void pause(unsigned round) { for (volatile unsigned spin = round * 7919 % 6000; spin; spin = spin - 1) {} }
void start(OSThread& record, void* (*entry)(void*), void* argument) {
    check(OSCreateThread(&record, entry, argument, nullptr, 4096, 16, 0), "a worker is made");
    check(OSResumeThread(&record) == 1, "a worker starts suspended");
}
struct Mail {
    OSMessageQueue queue{}; OSMessage slot[1]{};
    std::atomic<unsigned> got{};
    Mail() { OSInitMessageQueue(&queue, slot, 1); }
};
void* reader(void* argument) {
    auto& mail = *static_cast<Mail*>(argument);
    for (;;) { OSReceiveMessage(&mail.queue, nullptr, OS_MESSAGE_BLOCK); ++mail.got; }
}
void messages() {
    static Mail mail; OSThread record{}; start(record, reader, &mail);
    for (unsigned i = 0; i < 3000; ++i) {
        pause(i);
        check(OSSendMessage(&mail.queue, nullptr, OS_MESSAGE_NOBLOCK), "the queue is empty again");
        until("a message wakes its reader", [&] { return mail.got == i + 1; });
    }
    timed("cancel a reader", [&] { OSCancelThread(&record); });
}
void suspension() {
    static Mail mail; OSThread record{}; start(record, reader, &mail);
    for (unsigned i = 0; i < 1500; ++i) {
        // Sometimes on its way into the wait, sometimes asleep in it.
        pause(i);
        timed("a suspend is answered from a queue wait", [&] { OSSuspendThread(&record); });
        const unsigned before = mail.got;
        OSSendMessage(&mail.queue, nullptr, OS_MESSAGE_NOBLOCK);
        if (i % 16 == 0) std::this_thread::sleep_for(1ms);
        check(mail.got == before, "a suspended worker does not run");
        OSResumeThread(&record);
        until("a resumed worker reads its message", [&] { return mail.got == before + 1; });
    }
    timed("cancel a reader", [&] { OSCancelThread(&record); });
}
struct Waits {
    OSMessageQueue empty{}, full{}; OSMessage slots[2]{};
    OSMutex mutex{}; OSCond condition{}; OSThreadQueue sleepers{}; bool paused{true};
    std::atomic<unsigned> kind{};
    Waits() {
        OSInitMessageQueue(&empty, &slots[0], 1); OSInitMessageQueue(&full, &slots[1], 1);
        OSSendMessage(&full, nullptr, OS_MESSAGE_NOBLOCK);
        OSInitMutex(&mutex); OSInitCond(&condition); OSInitThreadQueue(&sleepers);
    }
};
void* waiter(void* argument) {
    auto& waits = *static_cast<Waits*>(argument);
    switch (waits.kind.load()) {
    case 0: OSReceiveMessage(&waits.empty, nullptr, OS_MESSAGE_BLOCK); break;
    case 1: OSSendMessage(&waits.full, nullptr, OS_MESSAGE_BLOCK); break;
    case 2: OSLockMutex(&waits.mutex); for (;;) OSWaitCond(&waits.condition, &waits.mutex);
    case 3: OSSleepThread(&waits.sleepers); break;
    case 4: sleepThreadWhile(&waits.sleepers, &waits.paused); break;
    }
    check(false, "a wait that nothing ended came back"); return nullptr;
}
void cancellation() {
    static Waits waits;
    for (unsigned i = 0; i < 1500; ++i) {
        waits.kind = i % 5; OSThread record{}; start(record, waiter, &waits);
        pause(i / 5 * 13);
        timed("a cancel reaches a worker in its wait", [&] { OSCancelThread(&record); });
        check(OSIsThreadTerminated(&record) && !waits.sleepers.head && OSTryLockMutex(&waits.mutex), "a cancelled worker leaves nothing behind");
        OSUnlockMutex(&waits.mutex);
    }
}
struct Nap { OSThreadQueue queue{}; std::atomic<unsigned> woken{}; Nap() { OSInitThreadQueue(&queue); } };
void* sleeper(void* argument) {
    auto& nap = *static_cast<Nap*>(argument);
    for (;;) { OSSleepThread(&nap.queue); ++nap.woken; }
}
void* once(void* argument) { ++*static_cast<std::atomic<unsigned>*>(argument); return nullptr; }
// Workers that sleep and workers that are resumed at the same moment: each waits
// for something else, and none may take the other's wake-up.
void parking() {
    static Nap nap; OSThread napping{}; start(napping, sleeper, &nap);
    for (unsigned i = 0; i < 6000; ++i) {
        std::atomic<unsigned> ran{}; OSThread first{}, second{};
        OSCreateThread(&first, once, &ran, nullptr, 4096, 16, 0);
        OSCreateThread(&second, once, &ran, nullptr, 4096, 16, 0);
        OSResumeThread(&first); // `second` may be on its way into its own suspended start.
        until("a resumed worker starts", [&] { return ran == 1; });
        if (i % 4 == 0) {
            until("a sleeper is back in its queue", [&] { return threadStats().waitingQueues == 1; });
            const unsigned before = nap.woken;
            if (i % 8 == 0) {
                timed("a suspend is answered from a sleep", [&] { OSSuspendThread(&napping); });
                OSWakeupThread(&nap.queue);
                check(nap.woken == before, "a suspended sleeper does not run");
                OSResumeThread(&napping);
            } else OSWakeupThread(&nap.queue);
            until("a sleeper wakes", [&] { return nap.woken == before + 1; });
        }
        OSResumeThread(&second);
        check(OSJoinThread(&first, nullptr) && OSJoinThread(&second, nullptr) && ran == 2, "both workers end");
    }
    timed("cancel a sleeper", [&] { OSCancelThread(&napping); });
}
struct Mixer { OSMutex lock{}; Mail mail{}; std::atomic<bool> stop{}; std::atomic<unsigned long> turns{}; Mixer() { OSInitMutex(&lock); } };
void* mixing(void* argument) {
    auto& mixer = *static_cast<Mixer*>(argument);
    while (!mixer.stop) {
        // What a subframe of the audio mixer asks of this layer.
        OSLockMutex(&mixer.lock);
        OSReceiveMessage(&mixer.mail.queue, nullptr, OS_MESSAGE_NOBLOCK);
        OSUnlockMutex(&mixer.lock);
        OSSendMessage(&mixer.mail.queue, nullptr, OS_MESSAGE_NOBLOCK);
        ++mixer.turns;
    }
    return nullptr;
}
// A worker that never sleeps sees a request at its next lock or queue call, and
// not one of them is lost to the hint that lets it pass without looking.
void running() {
    static Mixer mixer; OSThread record{}; start(record, mixing, &mixer);
    for (unsigned i = 0; i < 4000; ++i) {
        pause(i);
        timed("a suspend is answered by a running worker", [&] { OSSuspendThread(&record); });
        const auto before = mixer.turns.load();
        if (i % 16 == 0) std::this_thread::sleep_for(1ms);
        check(mixer.turns == before, "a suspended worker does not run");
        OSResumeThread(&record);
        if (i % 2) until("a resumed worker goes on", [&] { return mixer.turns != before; });
    }
    timed("cancel a running worker", [&] { OSCancelThread(&record); });
}
// A thread interrupted for 200 ms while it holds the lock of the thread table
// (here: inside a priority change). The mixer must not notice.
void heldTable() {
    static Mixer mixer; OSThread record{}; start(record, mixing, &mixer);
    until("the mixer runs", [&] { return mixer.turns > 100; });
    testHoldPriorityCalls(true);
    std::thread interrupted([&] { OSSetThreadPriority(&record, 5); });
    until("the table is held", [] { return testPriorityCallHeld(); });
    std::this_thread::sleep_for(20ms);
    const auto before = mixer.turns.load();
    std::this_thread::sleep_for(200ms);
    const auto after = mixer.turns.load();
    testHoldPriorityCalls(false); interrupted.join();
    mixer.stop = true; check(OSJoinThread(&record, nullptr), "the mixer ends");
    std::printf("turns of the mixer while the table was held: %lu\n", after - before);
    check(after - before > 200, "the mixer goes on while another thread holds the table");
}
#if defined(DUSK_TEST_CTRU_SYNC)
// Nothing to do, nothing done: no worker looks around while it waits.
void idling() {
    static Waits waits; static std::array<OSThread, 9> records{};
    for (unsigned i = 0; i < 5; ++i) {
        waits.kind = i; start(records[i], waiter, &waits);
        std::this_thread::sleep_for(20ms); // it reads its kind first
    }
    std::atomic<unsigned> never{};
    for (unsigned i = 5; i < 8; ++i) OSCreateThread(&records[i], once, &never, nullptr, 4096, 16, 0);
    static Mail mail; start(records[8], reader, &mail);
    std::this_thread::sleep_for(20ms); OSSuspendThread(&records[8]);
    std::this_thread::sleep_for(50ms);
    const auto before = testConditionWaits();
    std::this_thread::sleep_for(500ms);
    const auto waited = testConditionWaits() - before;
    std::printf("waits begun by 9 idle workers in half a second: %lu\n", waited);
    for (auto& record : records) OSCancelThread(&record);
    check(waited <= records.size() && !never, "an idle worker stays asleep");
}
#endif
// What the audio mixer does with the lock it shares with the game thread.
struct Audio { std::atomic<bool> stop{}, slow{}; std::atomic<unsigned> turns{}; std::atomic<long long> longest{}; } audio;
void* listening(void*) {
    for (unsigned turn = 1; !audio.stop; ++turn) {
        const auto start = Clock::now();
        {
            JASCriticalSection section;
            const long long waited = (Clock::now() - start) / 1us;
            if (waited > audio.longest) audio.longest = waited;
            if (audio.slow && turn % 4 == 0) std::this_thread::sleep_for(1500us); // the others wait for a worker then
        }
        ++audio.turns;
        std::this_thread::sleep_for(100us);
    }
    return nullptr;
}
std::int32_t* audioLock;
void watchAudio() {
    check(allowPriorityLoan(), "there is a handle of the game thread");
    JASCriticalSection section; audioLock = &mainRecord.queueMutex.head->nativeLock; watchLockWaits(audioLock);
}
int gamePriority() { return platformGetThreadPriority({}); }
bool lent() { return gamePriority() == 0x1b; }
void own(const char* what) { check(gamePriority() == 0x30, what); }
// A loader takes core 0 from the game thread for 300 ms, or until the game
// thread is more urgent than the loaders (0x1c): inside a section, with its lock
// just taken or about to be released, or with one of the locks just taken that a
// change of its priority needs.
enum Moment { inside, taken, leaving, changing } moment;
unsigned locksBefore;
void burst() {
    const auto end = Clock::now() + 300ms;
    while (Clock::now() < end && gamePriority() >= 0x1c) std::this_thread::sleep_for(20us);
}
void loaderBurst() {
    watchAudio(); OSThread record{}; start(record, listening, nullptr);
#if defined(DUSK_TEST_CTRU_SYNC)
    testInterruptLocks([](std::int32_t* word, bool now) {
        if (owner != &mainRecord) return;
        if (word == audioLock ? moment == (now ? taken : leaving) : moment == changing && now && !locksBefore--) burst();
    });
#endif
    for (unsigned i = 0; i < 40; ++i) {
        const unsigned before = audio.turns; moment = Moment(i % 4); locksBefore = i / 4 % 2;
        {
            JASCriticalSection section;
            if (moment == inside) burst();
            if (moment == changing) check(OSSetThreadPriority(&mainRecord, 19), "the game thread sets its priority");
        }
        own("the game thread leaves with its own priority");
        until("the mixer goes on", [&] { return audio.turns > before + 1; });
        check(audio.longest < 100000, "the mixer does not wait for a loader's burst");
    }
    audio.stop = true; check(OSJoinThread(&record, nullptr), "the mixer ends");
    std::printf("longest wait of the mixer behind 300 ms bursts: %lld us\n", audio.longest.load());
}
void loans() {
    watchAudio();
    {
        JASCriticalSection section;
        check(OSSetThreadPriority(&mainRecord, 10) && OSGetThreadPriority(&mainRecord) == 10, "a priority is set inside a section without a loan");
    }
    check(gamePriority() == 0x25 && OSSetThreadPriority(&mainRecord, 19), "it holds after the section");
    OSThread record{}; start(record, listening, nullptr);
    {
        JASCriticalSection outer;
        { JASCriticalSection inner; until("a waiter lends its priority", lent); }
        check(lent(), "an inner section does not end a loan");
    }
    own("the last section ends a loan");
    {
        JASCriticalSection section; until("a waiter lends again", lent);
        check(OSGetThreadPriority(&mainRecord) == 19, "the game does not see a loan in its priority");
        check(OSSetThreadPriority(&mainRecord, 10) && OSGetThreadPriority(&mainRecord) == 10 && lent(), "a change of priority leaves the loan alone");
    }
    check(gamePriority() == 0x25 && OSSetThreadPriority(&mainRecord, 19), "a change of priority made during a loan stays");
    std::thread later;
    {
        // The game thread leaves while its lender stands before the kernel call.
        testHoldPriorityCalls(true);
        JASCriticalSection section; until("a waiter is about to lend", testPriorityCallHeld);
        later = std::thread([] { std::this_thread::sleep_for(30ms); testHoldPriorityCalls(false); });
    }
    later.join(); std::this_thread::sleep_for(20ms);
    own("a loan made while the game thread leaves does not stay");
    {
        JASCriticalSection section; until("a waiter lends once more", lent);
        timed("a lender is suspended", [&] { OSSuspendThread(&record); }); OSResumeThread(&record);
        timed("a lender is cancelled", [&] { OSCancelThread(&record); });
        check(lent(), "a loan outlives its lender");
    }
    own("a loan whose lender is gone ends as well");
    // Every moment of leaving against every moment of lending, with three
    // waiters that also wait for each other.
    std::array<OSThread, 3> records{}; audio.slow = true;
    for (auto& waiter : records) start(waiter, listening, nullptr);
    const auto before = watchedLockWaits().loans;
    for (unsigned i = 0; i < 1000; ++i) {
        {
            JASCriticalSection section; const auto end = Clock::now() + std::chrono::microseconds(i * 7919 % 2500);
            while (Clock::now() < end && !(i % 2 && lent())) {}
        }
        own("the game thread never keeps a lent priority");
    }
    audio.stop = true; for (auto& waiter : records) check(OSJoinThread(&waiter, nullptr), "a waiter ends");
    own("no loan is left at the end");
    std::printf("loans in 1000 sections: %u\n", watchedLockWaits().loans - before);
    check(watchedLockWaits().loans - before > 100, "loans were made in the race");
}
// The count of late waits sees a change that forgot its signal, and the safety
// net brings the worker to it.
void forgotten() {
    static Mail mail; OSThread record{}; start(record, reader, &mail);
    std::this_thread::sleep_for(50ms); // it waits
    lock(&mail.queue.nativeLock); mail.queue.usedCount = 1; unlock(&mail.queue.nativeLock);
    std::this_thread::sleep_for(1500ms);
    check(mail.got == 1, "the safety net ends a wait whose signal was forgotten");
    OSSendMessage(&mail.queue, nullptr, OS_MESSAGE_NOBLOCK);
    until("the reader goes on", [&] { return mail.got == 2; });
    check(waitNetTotals().late == 1, "the forgotten signal is counted once");
    OSCancelThread(&record);
}
}
int main(int argc, char** argv) {
    check(argc >= 2, "usage: thread_wake_test CASE [old]");
    bindCurrentThread(&mainRecord);
    const std::string_view which = argv[1];
    const bool old = argc > 2; // audio-checkpoint.txt 0
    useCheckpointHint(!old);
    if (which == "messages") messages();
    else if (which == "running") running();
    else if (which == "suspension") suspension();
    else if (which == "cancellation") cancellation();
    else if (which == "parking") parking();
    else if (which == "held-table") heldTable();
    else if (which == "loader-burst") loaderBurst();
    else if (which == "loans") loans();
#if defined(DUSK_TEST_CTRU_SYNC)
    else if (which == "idling") idling();
#endif
    else if (which == "forgotten") { forgotten(); return 0; }
    else check(false, "unknown case");
    check(!threadStats().workers, "no worker is left");
    std::printf("%s: %u waits ended by the safety net, %u late\n", argv[1], waitNetTotals().ended, waitNetTotals().late);
    check(old || !waitNetTotals().late, "every change signals its worker"); // The old polls are that net.
}
