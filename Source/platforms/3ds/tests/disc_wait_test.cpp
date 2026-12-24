// The SD card stops answering for a while, at every read of a load. The original loaders (JKRDvdRipper,
// JKRDvdAramRipper, JKRDvdFile, JASAramStream) run on the real native threads over a disc of this test:
// each load must end with the right bytes. Then the part of the game that stands still meanwhile, taken
// from the sources by Tools/3ds/test_disc_wait.py. Time runs 20 times faster here.
#define platformThreadSleep hostThreadSleep
#define platformThreadTime hostThreadTime
#include "host_thread_backend.cpp"
#undef platformThreadSleep
#undef platformThreadTime
#include "../runtime/bootstrap.hpp"
#include "../runtime/clock.hpp"
#include "../runtime/disc.hpp"
#include "../runtime/os_sync.hpp"
#include "../runtime/os_thread.hpp"
#include "JSystem/JAudio2/JASAramStream.h"
#include "JSystem/JAudio2/JASDriverIF.h"
#include "JSystem/JAudio2/JASDvdThread.h"
#include "JSystem/JAudio2/JASHeapCtrl.h"
#include "JSystem/JKernel/JKRAram.h"
#include "JSystem/JKernel/JKRAramStream.h"
#include "JSystem/JKernel/JKRDvdAramRipper.h"
#include "JSystem/JKernel/JKRDvdFile.h"
#include "JSystem/JKernel/JKRDvdRipper.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRSolidHeap.h"
#include <dolphin/ar.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>
#if __has_include("helpers/disc_read.h")
#include "helpers/disc_read.h"
#else
namespace dusk::native { static s32 discStatus() { return DVDGetDriveStatus(); } }
#endif

constexpr unsigned fast = 20;
constexpr std::uint64_t ms = 1000000;
// What ends the game on the console: runtime/video_retrace.cpp lets only the game thread wait there.
struct GameEnded {};
namespace dusk::native {
void platformThreadSleep(std::int64_t ns) { hostThreadSleep(ns / fast); }
std::uint64_t platformThreadTime() { return hostThreadTime() * fast; }
void logText(const char*) {}
[[noreturn]] void fatal(const char* text) { std::fprintf(stderr, "%s\n", text); std::_Exit(3); }
void waitForRetrace() { if (!platformIsMainThread()) throw GameEnded{}; }
void invalidateCache(void*, std::uint32_t) {}
void flushCache(void*, std::uint32_t) {}
std::uint64_t counterTicks() { return hostThreadTime() / ms * (nativeTickFrequency / 1000); }
std::uint64_t wallMilliseconds() { return epoch1900To2000Ms; }
std::uint64_t gxProfileTick() { return 0; }
}
using namespace dusk::native;
namespace {
unsigned failed;
void expect(bool ok, const std::string& what) {
    if (ok) return;
    if (++failed <= 12) std::printf("FAIL %s\n", what.c_str());
}

// ------------------------------------------------------------ the disc
using Bytes = std::vector<u8>;
struct File { Bytes stored, content; };
std::vector<File> files;
std::mutex cardLock;
struct Card {
    unsigned goodReads, failAt, failures; // the read after failAt good ones fails this many times
    bool closes; // and is refused after them
    unsigned refusals;
    std::uint64_t firstFailure;
    bool earlyStop, lateStop, stopped;
    bool damaged, unsaid; // the failures are a damaged block's, and a wait that did not say so
} card;
constexpr unsigned never = ~0u;
constexpr std::uint32_t damagedBlock = 7;
void insertCard(unsigned failAt, unsigned failures, bool closes = false, bool damaged = false) {
    std::lock_guard guard(cardLock);
    card = {.failAt = failAt, .failures = failures, .closes = closes, .damaged = damaged};
}

void word(Bytes& to, std::size_t at, u32 value) { for (int i = 0; i < 4; ++i) to[at + i] = u8(value >> (24 - 8 * i)); }
Bytes pattern(std::size_t size, u32 seed) {
    Bytes data(size);
    std::mt19937 random(seed);
    for (auto& byte : data) byte = u8(random());
    return data;
}
Bytes yaz0(const Bytes& input) { // literals only: as many reads as a file this long can need
    Bytes data(16);
    std::memcpy(data.data(), "Yaz0", 4); word(data, 4, u32(input.size()));
    for (std::size_t i = 0; i < input.size(); i += 8) {
        data.push_back(0xff);
        data.insert(data.end(), input.begin() + i, input.begin() + std::min(i + 8, input.size()));
    }
    return data;
}
Bytes yay0(const Bytes& input) {
    const std::size_t flags = (input.size() + 31) / 32 * 4;
    Bytes data(16 + flags, 0xff);
    std::memcpy(data.data(), "Yay0", 4); word(data, 4, u32(input.size()));
    word(data, 8, u32(16 + flags)); word(data, 12, u32(16 + flags));
    data.insert(data.end(), input.begin(), input.end());
    return data;
}
constexpr u32 blockBytes = 288 * 4, streamBlocks = 6, streamChannels = 2, ringBlocks = 8;
Bytes musicStream(const Bytes& sound) {
    Bytes data(sizeof(JASAramStream::Header));
    auto* header = reinterpret_cast<JASAramStream::Header*>(data.data());
    header->tag = 'STRM'; header->format = STREAM_FORMAT_PCM16; header->bits = 16; header->channels = streamChannels;
    header->loop = 0; header->mSampleRate = 32000; header->loop_start = 0;
    header->loop_end = int(streamBlocks * blockBytes / 2); header->block_size = blockBytes; header->mVolume = 127;
    for (u32 block = 0; block < streamBlocks; ++block) {
        const std::size_t at = data.size();
        data.resize(at + sizeof(JASAramStream::BlockHeader));
        auto* head = reinterpret_cast<JASAramStream::BlockHeader*>(data.data() + at);
        head->tag = 'BLCK'; head->mSize = blockBytes;
        const auto* from = sound.data() + block * blockBytes * streamChannels;
        data.insert(data.end(), from, from + blockBytes * streamChannels);
    }
    return data;
}
enum { rawFile, yaz0File, yay0File, musicFile };
}

// The reader's answer for the file of the record (runtime/data_file.cpp).
std::uint32_t dusk::native::data::damagedBlock(std::uint32_t file) { return card.damaged && file < files.size() ? ::damagedBlock : none; }
// The rules of runtime/dvd_provider.cpp: a read the card fails marks its record, a refused one does not.
extern "C" {
s32 DVDReadPrio(DVDFileInfo* info, void* output, s32 length, s32 offset, s32) {
    std::unique_lock guard(cardLock);
    if (!info || !info->length || (card.closes && !card.failures)) { ++card.refusals; return DVD_RESULT_FATAL_ERROR; }
    if (card.goodReads == card.failAt && card.failures) {
        const auto now = platformThreadTime();
        if (!card.firstFailure) card.firstFailure = now;
        const bool stopped = discStatus() != DVD_STATE_END;
        card.stopped |= stopped;
        if (stopped && now - card.firstFailure < 900 * ms) card.earlyStop = true;
        if (!stopped && now - card.firstFailure > 2000 * ms) card.lateStop = true;
        if (stopped && discDamage() != (card.damaged ? damagedBlock : data::none)) card.unsaid = true;
        if (card.failures != never) --card.failures;
        info->cb.state = DVD_STATE_FATAL_ERROR;
        return DVD_RESULT_FATAL_ERROR;
    }
    ++card.goodReads;
    const auto& stored = files[info->startAddr].stored;
    const u32 count = std::min(u32(length), u32(stored.size()) - std::min(u32(offset), u32(stored.size())));
    std::memcpy(output, stored.data() + offset, count);
    info->cb.state = DVD_STATE_END;
    return s32(count);
}
BOOL DVDReadAsyncPrio(DVDFileInfo* info, void* output, s32 length, s32 offset, DVDCallback callback, s32 priority) {
    const s32 count = DVDReadPrio(info, output, length, offset, priority);
    if (count < 0) return false;
    if (callback) callback(count, info);
    return true;
}
s32 DVDGetDriveStatus() { return DVD_STATE_END; }
s32 DVDGetCommandBlockStatus(const DVDCommandBlock* block) { return block->state; }
BOOL DVDOpen(const char*, DVDFileInfo*) { return false; }
BOOL DVDFastOpen(s32 entry, DVDFileInfo* info) {
    *info = {}; info->startAddr = u32(entry); info->length = u32(files[entry].stored.size());
    return true;
}
BOOL DVDClose(DVDFileInfo* info) { *info = {}; return true; }
}
extern bool hasErrored;
JKRSolidHeap* JASDram;
bool JASDriver::registerSubFrameCallback(DriverCallback, void*) { return true; }
JASTaskThread* JASDvd::getThreadPointer() { return reinterpret_cast<JASTaskThread*>(&files); } // only passed on
int JASTaskThread::sendCmdMsg(JASThreadCallback, const void*, u32) { return 1; } // the test runs the loads itself
int JASTaskThread::sendCmdMsg(JASThreadCallback, void*) { return 1; }

namespace {
// ------------------------------------------------------------ the loads
struct Loader {
    OSThread thread;
    alignas(32) u8 stack[65536];
    std::function<bool()> load;
    enum Result { running, loaded, wrong, ended } result = running;
    static void* run(void* argument) {
        auto& self = *static_cast<Loader*>(argument);
        JKRHeap::setCurrentHeap(JKRHeap::getSystemHeap());
        try { self.result = self.load() ? loaded : wrong; }
        catch (const GameEnded&) { releaseCurrentThreadMutexes(); self.result = ended; }
        return nullptr;
    }
    void start(std::function<bool()> job) {
        load = std::move(job); result = running;
        if (!OSCreateThread(&thread, run, this, stack + sizeof(stack), sizeof(stack), 16, 0)) std::abort();
        OSResumeThread(&thread);
    }
    bool runsFor(std::uint64_t time) {
        const auto start = platformThreadTime();
        while (!OSIsThreadTerminated(&thread) && platformThreadTime() - start < time) platformThreadSleep(10 * ms);
        return !OSIsThreadTerminated(&thread);
    }
    Result finish() { OSJoinThread(&thread, nullptr); return result; }
};
Loader loader, second;

bool same(const void* memory, const Bytes& expected, std::size_t from = 0) {
    return memory && !std::memcmp(memory, expected.data() + from, expected.size() - from);
}
bool toMainRam(int entry, u32 offset) {
    void* memory = JKRDvdRipper::loadToMainRAM(entry, nullptr, EXPAND_SWITCH_UNKNOWN1, 0, JKRHeap::getSystemHeap(),
                                               JKRDvdRipper::ALLOC_DIRECTION_FORWARD, offset, nullptr, nullptr);
    const bool right = same(memory, files[entry].content, offset);
    if (memory) JKRFree(memory);
    return right;
}
bool toAram(int entry) {
    auto* block = JKRDvdAramRipper::loadToAram(entry, 0, EXPAND_SWITCH_UNKNOWN1, 0, 0, nullptr);
    if (!block) return false;
    const bool right = same(static_cast<u8*>(ARGetStorageAddress()) + block->getAddress(), files[entry].content);
    JKRFreeToAram(block);
    return right;
}
bool toAramAddress(int entry) {
    auto* block = JKRAllocFromAram(ALIGN_NEXT(u32(files[entry].content.size()), 32), JKRAramHeap::HEAD);
    const bool right = JKRDvdAramRipper::loadToAram(entry, block->getAddress(), EXPAND_SWITCH_UNKNOWN1, 0, 0, nullptr) &&
                       same(static_cast<u8*>(ARGetStorageAddress()) + block->getAddress(), files[entry].content);
    JKRFreeToAram(block);
    return right;
}
bool byHand(int entry) {
    alignas(32) static u8 memory[8192];
    JKRDvdFile file(entry);
    const s32 size = s32(files[entry].stored.size());
    return file.readData(memory, ALIGN_NEXT(size, 32), 0) == size && same(memory, files[entry].stored);
}
bool playMusic(int entry) {
    const auto block = JKRAllocFromAram(blockBytes * ringBlocks * streamChannels, JKRAramHeap::HEAD);
    alignas(JASAramStream) static u8 memory[sizeof(JASAramStream)];
    auto* stream = new (memory) JASAramStream;
    stream->init(block->getAddress(), blockBytes * ringBlocks * streamChannels, nullptr, nullptr);
    DVDFastOpen(entry, &stream->mDvdFileInfo);
    bool right = stream->headerLoad(stream->mAramSize, -1);
    for (u32 i = 0; i < streamBlocks; ++i) right = right && stream->load();
    const auto* aram = static_cast<u8*>(ARGetStorageAddress()) + block->getAddress();
    for (u32 i = 0; i < streamBlocks * streamChannels && right; ++i) // each channel has its own ring
        right = !std::memcmp(aram + (i % streamChannels * ringBlocks + i / streamChannels) * blockBytes,
                             files[entry].content.data() + i * blockBytes, blockBytes);
    JKRFreeToAram(block);
    right = right && !hasErrored;
    hasErrored = false; // the old code never took it back: each case on its own
    return right;
}
struct Load { const char* name; std::function<bool()> run; };
const Load loads[] = {
    {"file to memory", [] { return toMainRam(rawFile, 0); }},
    {"file from an offset", [] { return toMainRam(rawFile, 64); }},
    {"Yaz0 to memory", [] { return toMainRam(yaz0File, 0); }},
    {"Yay0 to memory", [] { return toMainRam(yay0File, 0); }},
    {"file to audio memory", [] { return toAram(rawFile); }},
    {"Yaz0 to audio memory", [] { return toAram(yaz0File); }},
    {"file to an address of audio memory", [] { return toAramAddress(rawFile); }},
    {"readData", [] { return byHand(rawFile); }},
    {"music stream", [] { return playMusic(musicFile); }},
};

void testLoads() {
    unsigned cases = 0, ended = 0, wrong = 0;
    for (const auto& load : loads) {
        insertCard(never, 0);
        loader.start(load.run);
        expect(loader.finish() == Loader::loaded, std::string(load.name) + ": card that always answers");
        const unsigned reads = card.goodReads;
        expect(reads > 0, std::string(load.name) + " reads nothing");
        for (unsigned at = 0; at < reads; ++at) for (const unsigned failures : {1u, 3u, 40u}) {
            const auto name = std::string(load.name) + ", read " + std::to_string(at + 1) + " of " +
                              std::to_string(reads) + " fails " + std::to_string(failures) + " times: ";
            insertCard(at, failures);
            loader.start(load.run);
            const auto result = loader.finish();
            ++cases;
            ended += result == Loader::ended;
            wrong += result == Loader::wrong;
            expect(result == Loader::loaded, name + (result == Loader::ended ? "the game ended" : "wrong bytes"));
            expect(!card.earlyStop, name + "the game stood still for a short glitch");
            expect(result != Loader::loaded || !card.lateStop, name + "the game did not stop for a long failure");
            expect(result != Loader::loaded || (failures == 40) == card.stopped, name + "stopped or not");
            expect(discStatus() == DVD_STATE_END, name + "the drive still has an error");
        }
    }
    std::printf("loads: %u cases, the game ended in %u, wrong or missing bytes in %u\n", cases, ended, wrong);
}
// To an address of ARAM, as the sounds and the archives of ARAM load: by the number of the file (in place, where it
// can) and by a file of the caller's, which still goes in pieces through the original's threads.
void testInPlace() {
    constexpr u32 room = 20 * 1024;
    const auto block = JKRAllocFromAram(room, JKRAramHeap::HEAD);
    auto* const aram = static_cast<u8*>(ARGetStorageAddress()) + block->getAddress();
    std::mt19937 random(11);
    unsigned inPlace = 0, inPieces = 0;
    for (unsigned n = 0; n < 90; ++n) { // The locks of the host are not given back.
        const int entry = n % 4; // The last one is longer than a piece of 8 KiB.
        const u32 size = u32(files[entry].stored.size()), offset = n % 5 ? random() % (size / 32) * 32 : 0;
        const auto expand = JKRExpandSwitch(random() % 3);
        const bool unpacked = expand == EXPAND_SWITCH_UNKNOWN1 && (entry == yaz0File || entry == yay0File);
        // The original counts a packed file's limit in packed bytes too, and then unpacks what it never read.
        const u32 limit = unpacked || random() % 2 ? 0 : offset + 1 + random() % (size + 64 - offset);
        const u32 end = ALIGN_NEXT(limit && limit < size ? limit : size, 32), at = 32 + random() % 128 * 32;
        const auto load = [&](bool pieces, u32& loaded) {
            std::memset(aram, 0x5c, room);
            insertCard(never, 0);
            JKRDvdFile file(entry);
            const auto to = block->getAddress() + at;
            expect((pieces ? JKRDvdAramRipper::loadToAram(&file, to, expand, offset, limit, &loaded)
                           : JKRDvdAramRipper::loadToAram(entry, to, expand, offset, limit, &loaded)) == (JKRAramBlock*)-1, "a load to an address of ARAM");
            return Bytes(aram, aram + room);
        };
        u32 loaded[2]{1, 2};
        const auto one = load(false, loaded[0]);
        const unsigned reads = card.goodReads;
        const auto many = load(true, loaded[1]);
        // What stands behind the last byte, up to 32, is nobody's.
        const u32 right = at + (unpacked ? loaded[0] : std::min(size, end) - offset), behind = ALIGN_NEXT(right, 32);
        const auto name = "file " + std::to_string(entry) + " from " + std::to_string(offset) + ", limit " + std::to_string(limit) + ", switch " + std::to_string(expand);
        expect(loaded[0] == loaded[1] && std::equal(one.begin(), one.begin() + right, many.begin()) &&
               std::equal(one.begin() + behind, one.end(), many.begin() + behind), name + ": not the bytes of the load in pieces");
        expect(unpacked || reads == 1u + (expand == EXPAND_SWITCH_UNKNOWN1), name + ": " + std::to_string(reads) + " reads");
        ++(unpacked ? inPieces : inPlace);
    }
    JKRFreeToAram(block);
    std::printf("audio memory: %u loads in place as in pieces, %u unpacked on the way\n", inPlace, inPieces);
}
void testDamagedFile() { // The page names the block while the read waits, and nothing afterwards.
    for (const bool damaged : {true, false}) {
        insertCard(1, 40, false, damaged);
        loader.start(loads[2].run);
        expect(loader.finish() == Loader::loaded && card.stopped, "a damaged file that was copied again");
        expect(!card.unsaid, damaged ? "a wait for a good copy does not name the block" : "a wait for the card names a block");
        expect(discDamage() == data::none, "the block is still named after the wait");
    }
}
void testTwoLoaders() {
    insertCard(2, 40);
    loader.start(loads[2].run); second.start(loads[4].run);
    expect(loader.finish() == Loader::loaded && second.finish() == Loader::loaded, "two loaders wait together");
    expect(discStatus() == DVD_STATE_END, "two loaders: the drive still has an error");
}
void testGameThread() {
    insertCard(1, 30);
    expect(loads[2].run(), "a read of the game thread");
}
void testClosedRecord() { // a request no card can answer comes back
    const auto refused = [] {
        return !JKRDvdRipper::loadToMainRAM(rawFile, nullptr, EXPAND_SWITCH_UNKNOWN1, 0, JKRHeap::getSystemHeap(),
                                            JKRDvdRipper::ALLOC_DIRECTION_FORWARD, 0, nullptr, nullptr);
    };
    for (const unsigned failures : {0u, 5u}) {
        insertCard(0, failures, true);
        loader.start(refused);
        const bool hangs = loader.runsFor(5000 * ms);
        expect(!hangs && loader.finish() == Loader::loaded && card.refusals == 1,
               "a file closed after " + std::to_string(failures) + " failures is refused once");
        if (hangs) return;
    }
}
void testLeaving() { // HOME while a loader waits for a card that never comes back
    insertCard(1, never, false, true);
    second.start(loads[2].run);
    expect(second.runsFor(3000 * ms), "a load without a card ended");
    expect(discStatus() == DVD_STATE_FATAL_ERROR && discDamage() == damagedBlock, "a load without a card does not show");
    const auto leaving = platformThreadTime();
    const auto workers = shutdownWorkers();
    expect(workers.status == WorkerShutdownStatus::complete && platformThreadTime() - leaving < 3000 * ms, "leaving takes too long");
    expect(discStatus() == DVD_STATE_END && discDamage() == data::none, "a cancelled load still stops the game");
}
}

// ------------------------------------------------------------ the game stands still
namespace stopped {
struct Disc { s32 status = DVD_STATE_END; bool message = false, paints = true; unsigned messages = 0; } disc;
s32 DVDGetDriveStatus() { return disc.status; }
bool nativeTickPaints() { return disc.paints; }
template<class... Values> void OSReport_Error(const char*, Values...) {}
namespace mDoRst { bool isReset() { return false; } void onReturnToMenu() {} }
namespace dusk::native {
s32 discStatus() { return disc.status; }
void showDiscError(bool on) { disc.message = on; ++disc.messages; }
}
struct dDvdErrorMsg_c { static void draw(s32); static bool execute(); };
#include "error_message.inc"
bool tick() {
#include "management.inc"
    return dvdErrRet;
}
void test() {
    std::mt19937 random(5);
    unsigned halfPictures = 0, ignored = 0, silent = 0, pictures = 0;
    for (; pictures < 200000; ++pictures) {
        const unsigned ticks = 1 + random() % 4;
        bool stands = false;
        for (unsigned i = 0; i < ticks; ++i) {
            if (random() % 16 == 0) disc.status = disc.status == DVD_STATE_END ? DVD_STATE_FATAL_ERROR : DVD_STATE_END;
            disc.paints = i == 0;
            const s32 status = disc.status;
            const bool now = tick();
            if (i == 0) { stands = now; ignored += now != (status != DVD_STATE_END); }
            else halfPictures += now != stands;
            silent += now && !disc.message;
        }
        silent += !stands && disc.message;
    }
    expect(!ignored, "an error of the disc does not stop or release the game: " + std::to_string(ignored));
    expect(!halfPictures, "pictures of which only some ticks ran: " + std::to_string(halfPictures));
    expect(!silent, "ticks that stand still without the message, or play with it: " + std::to_string(silent));
    std::printf("standing still: %u pictures, %u half run, %u without the right message\n", pictures, halfPictures, silent);
}
}

// The dvd thread hands a load to a task thread whose queue is full: it waits, and gives up on a stalled one.
namespace admission {
struct StalledTaskThread {};
OSTime now; s32 status; OSTime room;
struct Tasks { int sendCmdMsg(void*, const void*, std::size_t) { return now >= room; } } tasks;
namespace JASDvd { Tasks* getThreadPointer() { return &tasks; } }
namespace dusk::native { s32 discStatus() { return status; } }
OSTime OSGetTime() { return now; }
void OSYieldThread() { now += OS_TIMER_CLOCK / 100; }
[[noreturn]] void OSPanic(const char*, int, const char*) { throw StalledTaskThread{}; }
void* cb;
bool admitted(s32 disc, unsigned seconds) {
    now = 1; status = disc; room = 1 + OSTime(OS_TIMER_CLOCK) * seconds;
    void* command = nullptr;
    try {
#include "admission.inc"
        return true;
    } catch (const StalledTaskThread&) { return false; }
}
void test() {
    expect(admitted(DVD_STATE_END, 1), "a task thread that takes a second");
    expect(!admitted(DVD_STATE_END, 60), "a stalled task thread goes unnoticed");
    expect(admitted(DVD_STATE_FATAL_ERROR, 60), "a load that waits for the card counts as stalled");
}
}

int main() {
    alignas(32) static u8 arena[48 * 1024 * 1024];
    if (!initializeKernel(arena, sizeof(arena))) return 2;
    JKRExpHeap::create(40 * 1024 * 1024, JKRHeap::getRootHeap(), false)->becomeSystemHeap();
    JKRHeap::setCurrentHeap(JKRHeap::getSystemHeap());
    JKRDvdRipper::setHeap(JKRHeap::getSystemHeap());
    JASDram = JKRSolidHeap::create(65536, JKRHeap::getSystemHeap(), false);
    JKRAram::create(1024 * 1024, 0xffffffff, 8, 7, 6);
    JKRSetAramTransferBuffer(NULL, 0x2000, JKRGetSystemHeap()); // As the game does.
    JASAramStream::initSystem(blockBytes, streamChannels);
    files.push_back({pattern(5000, 1), {}});
    files.push_back({yaz0(pattern(3000, 2)), pattern(3000, 2)});
    files.push_back({yay0(pattern(3008, 3)), pattern(3008, 3)});
    files.push_back({musicStream(pattern(blockBytes * streamBlocks * streamChannels, 4)),
                     pattern(blockBytes * streamBlocks * streamChannels, 4)});
    files[rawFile].content = files[rawFile].stored;
    testLoads();
    testInPlace();
    testDamagedFile();
    testTwoLoaders();
    testGameThread();
    testClosedRecord();
    stopped::test();
    admission::test();
    testLeaving();
    if (failed) { std::printf("FAILED: %u checks\n", failed); std::fflush(stdout); std::_Exit(1); }
    std::printf("PASS disc wait\n"); std::fflush(stdout);
    std::_Exit(0);
}
