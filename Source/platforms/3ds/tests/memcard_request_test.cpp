// The game thread and the card thread share one core and the game is the more urgent one: it can wake
// up at any system call of the card thread. Runs the original controller through every such wake-up and
// requires an answer to each request, with the right data (the save screen once waited for ever).
#include "global.h"
#include "m_Do/m_Do_MemCard.h"
#include "m_Do/m_Do_MemCardRWmng.h"
#include "os_report.h"
#include "../runtime/card_batch.hpp"
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

namespace dusk { bool IsShuttingDown = false; }
namespace {
enum Side { gameSide, cardSide };
std::mutex baton;
std::condition_variable passed;
Side running = gameSide;
thread_local Side side = gameSide;

unsigned wakeIn;          // card steps until the game wakes up, 0 = the game is not asleep
bool gameWantsMutex;
int mutexOwner = -1, mutexDepth;
unsigned idleWaits;       // times the card thread found nothing to do

void handTo(Side next) {
    std::unique_lock lock(baton);
    running = next;
    passed.notify_all();
    passed.wait(lock, [] { return running == side; });
}
// One instant of the card thread at which the retrace can wake the game.
void step() {
    if (side == cardSide && wakeIn && --wakeIn == 0) handTo(gameSide);
}
void gameSleeps(unsigned steps) {
    wakeIn = steps;
    handTo(cardSide);
}
u8 stored[SAVEFILE_SIZE];
bool fileExists;
s32 storeResult;
}

extern "C" {
void OSReport(const char*, ...) {}
BOOL OSTryLockMutex(OSMutex*) {
    step();
    if (mutexOwner >= 0 && mutexOwner != side) return FALSE;
    mutexOwner = side;
    ++mutexDepth;
    step();
    return TRUE;
}
void OSLockMutex(OSMutex* mutex) {
    step();
    if (mutexOwner >= 0 && mutexOwner != side) {
        if (side == cardSide) { std::puts("the game slept with the card mutex"); std::abort(); }
        gameWantsMutex = true;
        handTo(cardSide);
        gameWantsMutex = false;
    }
    mutexOwner = side;
    ++mutexDepth;
    step();
}
void OSUnlockMutex(OSMutex*) {
    step();
    if (--mutexDepth == 0) {
        mutexOwner = -1;
        if (side == cardSide && gameWantsMutex) handTo(gameSide);
    }
    step();
}
void OSSignalCond(OSCond*) {}
void OSWaitCond(OSCond*, OSMutex*) {
    // Nothing to do: the core is free until the game sleeps again. Back here with the mutex held,
    // after the signal or after the 25 ms the runtime waits at most.
    ++idleWaits;
    mutexOwner = -1;
    mutexDepth = 0;
    wakeIn = 0;
    handTo(gameSide);
    mutexOwner = cardSide;
    mutexDepth = 1;
    step();
}
s32 CARDProbeEx(s32, s32* size, s32* sector) { step(); *size = 16; *sector = SECTOR_SIZE; return CARD_RESULT_READY; }
s32 CARDMount(s32, void*, CARDCallback) { step(); return CARD_RESULT_READY; }
s32 CARDUnmount(s32) { step(); return CARD_RESULT_READY; }
s32 CARDCheck(s32) { step(); return CARD_RESULT_READY; }
s32 CARDFreeBlocks(s32, s32* bytes, s32* files) { step(); *bytes = 1 << 20; *files = 100; return CARD_RESULT_READY; }
s32 CARDFormat(s32) { step(); fileExists = false; step(); return CARD_RESULT_READY; }
s32 CARDCreate(s32, const char*, u32, CARDFileInfo*) { step(); fileExists = true; step(); return CARD_RESULT_READY; }
s32 CARDOpen(s32, const char*, CARDFileInfo*) { step(); return fileExists ? CARD_RESULT_READY : CARD_RESULT_NOFILE; }
s32 CARDClose(CARDFileInfo*) { step(); return CARD_RESULT_READY; }
}
s32 mDoMemCdRWm_Store(CARDFileInfo*, void* data, u32 length) {
    step();
    if (storeResult == CARD_RESULT_READY) std::memcpy(stored, data, length);
    step();
    return storeResult;
}
s32 mDoMemCdRWm_Restore(CARDFileInfo*, void* data, u32 length) {
    step(); std::memcpy(data, stored, length); step(); return CARD_RESULT_READY;
}

dusk::native::CardBatch::CardBatch() { step(); }
dusk::native::CardBatch::~CardBatch() { step(); }
s32 dusk::native::CardBatch::commit() { step(); return CARD_RESULT_READY; }

// A background write may be preempted by the menu's attach at any of these
// steps. Like the SD worker it owns neither the menu's buffer nor its result.
void mDoMemCd_Ctrl_c::storeAutoSave() {
    for (int i = 0; i < 8; ++i) step();
}

#include "memcard_methods.inc"
mDoMemCd_Ctrl_c g_mDoMemCd_control;

namespace {
unsigned firstSleep, laterSleeps;
bool slept, playerThinks;
const char* failure;

void sleepOnce() {
    gameSleeps(slept ? laterSleeps : firstSleep);
    slept = true;
}
// A screen asks at once when the answer before it arrives (load after attach), or when the player
// presses a button (save): by then the card thread is back at looking for a command.
mDoMemCd_Ctrl_c& ask() {
    if (playerThinks) sleepOnce();
    return g_mDoMemCd_control;
}
// Then it polls, once at once and once per picture after that.
template <class Poll>
int answer(Poll poll) {
    for (unsigned polls = 0; polls < 200; ++polls) {
        if (const int result = poll()) return result;
        sleepOnce();
    }
    return 0;
}
void expect(const char* request, int result, int wanted) {
    if (failure || result == wanted) return;
    static char text[96];
    std::snprintf(text, sizeof(text), result ? "%s: answered %d" : "%s: no answer, the screen waits for ever", request, result);
    failure = text;
}
int loaded(u8 value) {
    static u8 buffer[SAVEFILE_SIZE];
    std::memset(buffer, 0xEE, sizeof(buffer));
    auto& control = g_mDoMemCd_control;
    const int result = answer([&] { return control.LoadSync(buffer, sizeof(buffer), 0); });
    for (const u8 byte : buffer) if (result == 1 && byte != value) return 9; // another save's data
    return result;
}
void save(u8 value) {
    static u8 buffer[SAVEFILE_SIZE];
    std::memset(buffer, value, sizeof(buffer));
    ask().save(buffer, sizeof(buffer), 0);
}
void play() {
    auto& control = g_mDoMemCd_control;
    const auto status = [&] { return control.getStatus(0) == 14 ? 0 : int(control.getStatus(0)); };
    const auto saved = [&] { return control.SaveSync(); };
    ask().command_attach();
    expect("attach", answer(status), 2);
    ask().load();
    expect("load", loaded(0x11), 1);
    save(0x22);
    expect("save", answer(saved), 1);
    ask().command_format();
    expect("format", answer([&] { return control.FormatSync(); }), 1);
    save(0x33);
    expect("save in a new file", answer(saved), 1);
    ask().command_attach();
    expect("attach again", answer(status), 2);
    ask().load();
    expect("load again", loaded(0x33), 1);
    storeResult = CARD_RESULT_BUSY; // a code the controller has no state for
    save(0x44);
    expect("save on a failing card", answer(saved), 2);
    // The reset waits for this before it lets the console go.
    expect("command left over", answer([&] { return int(control.isCardCommNone()); }), 1);
}
}

int main() {
    unsigned runs = 0, failed = 0;
    for (; runs < 2 * 2 * 40 * 40; ++runs) {
        playerThinks = runs % 2;
        firstSleep = runs / 2 % 40 + 1;
        laterSleeps = runs / 80 % 40 + 1;
        auto& control = g_mDoMemCd_control;
        control.mCardCommand = runs < 2 * 40 * 40 ? mDoMemCd_Ctrl_c::COMM_NONE_e : mDoMemCd_Ctrl_c::COMM_AUTOSAVE_e;
        control.mCardState = mDoMemCd_Ctrl_c::CARD_STATE_NO_CARD_e;
        control.field_0x1fc8 = 0;
        control.mInitialized = true;
        std::memset(stored, 0x11, sizeof(stored));
        fileExists = true;
        storeResult = CARD_RESULT_READY;
        slept = gameWantsMutex = dusk::IsShuttingDown = false;
        mutexOwner = -1;
        mutexDepth = 0;
        wakeIn = 0;
        failure = nullptr;
        std::thread card([] {
            side = cardSide;
            { std::unique_lock lock(baton); passed.wait(lock, [] { return running == side; }); }
            g_mDoMemCd_control.main();
            std::unique_lock lock(baton);
            running = gameSide;
            passed.notify_all();
        });
        play();
        dusk::IsShuttingDown = true;
        wakeIn = 0;
        handTo(cardSide);
        card.join();
        if (failure && ++failed <= 5)
            std::printf("game wakes after %u, then every %u card steps%s: %s\n", firstSleep, laterSleeps,
                        playerThinks ? ", player thinks" : "", failure);
    }
    std::printf("%s card requests: %u of %u wake-up patterns failed, %u idle looks for a command\n",
                failed ? "FAIL" : "PASS", failed, runs, idleWaits);
    return failed ? 1 : 0;
}
