// The heap of objects that are made once and put back as new (d_kept_heap.cpp), with the real JKR
// heaps and archive code: random files and objects in one to five parts, used in every way the game
// uses them (written over, freed, their archive told to remove what it has loaded), against what they
// were when made.
#include "d/d_kept_heap.h"
#include "../native/free_reserve.hpp"
#include "JSystem/JKernel/JKRArchive.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRSolidHeap.h"
#include "JSystem/JUtility/JUTConsole.h"
#include "JSystem/JUtility/JUTException.h"
#include "m_Do/m_Do_ext.h"
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

namespace {
JKRExpHeap* testGame;
JKRExpHeap* testArchives;
unsigned long long checks;
std::string lastReport;

#define CHECK(...)                                                          \
    do {                                                                    \
        ++checks;                                                           \
        if (!(__VA_ARGS__)) {                                               \
            std::printf("round %u: %s\n", roundNow, #__VA_ARGS__);          \
            std::exit(1);                                                   \
        }                                                                   \
    } while (0)
unsigned roundNow;

void put16(std::vector<u8>& to, size_t at, unsigned value) { to[at] = u8(value >> 8); to[at + 1] = u8(value); }
void put32(std::vector<u8>& to, size_t at, unsigned value) { put16(to, at, value >> 16); put16(to, at + 2, value & 0xffff); }
u16 nameHash(const std::string& name) { u16 h = 0; for (char c : name) h = u16(h * 3 + c); return h; }

// An archive that reads a file into its heap when somebody asks for it, as JKRAramArchive does.
struct TestArchive : JKRArchive {
    std::vector<u8> raw;
    unsigned fetched = 0;
    std::vector<bool> layout{false}, image{false};
    static u8 content(unsigned file, unsigned at) { return u8(at * 31 + file * 97 + (at >> 8) + 5); }

    TestArchive(const std::vector<unsigned>& sizes, std::mt19937& rng) {
        // A root directory: "." and the files. Entry 0 is no file.
        std::string names = std::string("root") + '\0' + "." + '\0';
        const unsigned entries = unsigned(sizes.size()) + 1;
        raw.assign(32 + 32 + 16 + entries * 20, 0);
        const size_t info = 32, node = info + 32, table = node + 16;
        put32(raw, info, 1); put32(raw, info + 4, 32); put32(raw, info + 8, entries); put32(raw, info + 12, 48);
        std::memcpy(&raw[node], "ROOT", 4); put16(raw, node + 8, nameHash("root")); put16(raw, node + 10, entries);
        put16(raw, table, 0xffff); put16(raw, table + 2, nameHash(".")); put32(raw, table + 4, 0x02000005);
        for (unsigned i = 1; i < entries; i++) {
            // Layouts anywhere, and names that only look like one.
            static const char* const ends[] = {".bti", ".bck", ".blob", "blo", "", ".blo", ".blo"};
            const unsigned kind = i == 1 ? 5 : unsigned(rng() % 7);
            const std::string name = std::string(1, char('a' + i)) + ends[kind];
            layout.push_back(kind >= 5);
            image.push_back(kind == 0);
            const size_t at = table + i * 20;
            put16(raw, at, i); put16(raw, at + 2, nameHash(name)); put32(raw, at + 4, 0x01000000 | unsigned(names.size())); put32(raw, at + 12, sizes[i - 1]);
            names += name; names += '\0';
        }
        put32(raw, info + 20, unsigned(raw.size() - info));
        raw.insert(raw.end(), names.begin(), names.end());
        mArcInfoBlock = reinterpret_cast<SArcDataInfo*>(&raw[info]);
        mNodes = reinterpret_cast<SDIDirEntry*>(&raw[node]);
        mFiles = reinterpret_cast<SDIFileEntry*>(&raw[table]);
        mStringTable = reinterpret_cast<const char*>(&raw[raw.size() - names.size()]);
        mHeap = testArchives; mMountMode = MOUNT_ARAM; mMountCount = 1; mEntryNum = 0;
        initFileDataPointers();
    }
    void* data(unsigned entry) const { return getFileDataPointer(mFiles[entry].index); }
    unsigned loaded() const { unsigned n = 0; for (u32 i = 0; i < countFile(); i++) n += data(i) != nullptr; return n; }
    void* fetchResource(SDIFileEntry* entry, u32* size) override {
        void*& at = getFileDataPointer(entry->index);
        if (at == nullptr) {
            ++fetched;
            at = mHeap->alloc((entry->data_size + 31) & ~31u, 0x20);
            CHECK(at != nullptr);
            for (u32 i = 0; i < entry->data_size; i++) static_cast<u8*>(at)[i] = content(entry->index, i);
        }
        if (size) *size = entry->data_size;
        return at;
    }
    void* fetchResource(void*, u32, SDIFileEntry*, u32*) override { std::abort(); }
};

bool within(const void* p, const dKeptHeap_c& heap, unsigned bytes) {
    const auto* from = static_cast<const u8*>(heap.getHeap()->getStartAddr());
    const auto* to = static_cast<const u8*>(heap.getHeap()->getEndAddr());
    return p >= from && static_cast<const u8*>(p) + bytes <= to;
}

struct Block { u8* at; unsigned bytes; };
struct Bytes { const u8* at; std::vector<u8> as; bool same() const { return std::memcmp(at, as.data(), as.size()) == 0; } };
Bytes bytesOf(const void* at, size_t n) { const auto* p = static_cast<const u8*>(at); return {p, {p, p + n}}; }
struct Part { std::vector<Block> objects; std::vector<Bytes> made; };

void oneRound(std::mt19937& rng) {
    auto pick = [&](unsigned n) { return unsigned(rng() % n); };
    // Neighbours in the game heap, some of them given back before the kept heap is made.
    std::vector<Block> near;
    for (unsigned i = 0; i < 8; i++) { const unsigned n = 4 + pick(900); near.push_back({static_cast<u8*>(testGame->alloc(n, 4)), n}); }
    for (unsigned i = 0; i < near.size();) if (!pick(3)) { testGame->free(near[i].at); near.erase(near.begin() + i); } else ++i;
    std::vector<Bytes> others;
    for (const Block& b : near) { for (unsigned i = 0; i < b.bytes; i++) b.at[i] = u8(rng()); others.push_back(bytesOf(b.at, b.bytes)); }

    std::vector<unsigned> sizes;
    for (unsigned i = 0, n = 1 + pick(9); i < n; i++) sizes.push_back(1 + pick(1500));
    TestArchive archive(sizes, rng);
    const u32 archiveFree = testArchives->getTotalFreeSize(), gameFree = testGame->getTotalFreeSize();
    // Sometimes only the images are kept, and the archive gives the rest to whoever asks for it.
    const bool imagesOnly = !pick(3);
    const auto kept = [&](unsigned i) { return imagesOnly ? bool(archive.image[i]) : !archive.layout[i]; };
    // Sometimes a file is in use: another user of the archive got it before.
    std::vector<unsigned> images;
    for (unsigned i = 1; i <= sizes.size(); i++) if (kept(i)) images.push_back(i);
    const unsigned used = !images.empty() && !pick(4) ? images[pick(unsigned(images.size()))] : 0;
    void* const inUse = used ? archive.getIdxResource(used) : nullptr;

    const bool checked = !pick(3);
    dKeptHeap_setMode(checked ? 2 : 0);
    dKeptHeap_c heap;
    CHECK(heap.create(0x10000));
    CHECK(heap.getHeap()->getParent() == testGame);
    CHECK((imagesOnly ? heap.readFiles(&archive, true) : heap.readFiles(&archive)) == !used);
    CHECK(archive.mHeap == testArchives);
    std::vector<Bytes> files;
    for (unsigned i = 1; i <= sizes.size(); i++) {
        if (!kept(i)) { CHECK(archive.data(i) == nullptr); continue; }
        CHECK(archive.data(i) != nullptr);
        if (i == used) { CHECK(archive.data(i) == inUse); continue; }
        CHECK(within(archive.data(i), heap, sizes[i - 1]) && !(reinterpret_cast<uintptr_t>(archive.data(i)) & 31));
        files.push_back(bytesOf(archive.data(i), sizes[i - 1]));
    }

    // The objects: blocks that point at one another and at the files, with memory that is only used
    // while they are made (the raw blocks of a layout) and pieces freed at once.
    JKRHeap* solid = heap.getHeap();
    std::vector<Part> parts(1 + pick(dKeptHeap_c::PART_MAX_e));
    unsigned long long total = 0;
    for (Part& part : parts) {
        heap.begin();
        auto& objects = part.objects;
        for (unsigned i = 0, n = 1 + pick(120 / unsigned(parts.size())); i < n; i++) {
            const unsigned bytes = 8 + pick(200);
            auto* at = static_cast<u8*>(solid->alloc(bytes, 4 << pick(4)));
            CHECK(at != nullptr);
            for (unsigned k = 0; k < bytes; k++) at[k] = u8(rng());
            const void* to = objects.empty() || !pick(3) ? files.empty() ? nullptr : files[pick(unsigned(files.size()))].at : objects[pick(unsigned(objects.size()))].at;
            std::memcpy(at, &to, sizeof(to));
            objects.push_back({at, bytes});
            total += bytes;
            if (!pick(8)) std::memset(solid->alloc(64 + pick(500), -32), 0xee, 64);
            if (!pick(8)) solid->free(solid->alloc(16, 4));
        }
        archive.getIdxResource(1);  // the layout itself
        CHECK(heap.keep());
        for (const Block& b : objects) part.made.push_back(bytesOf(b.at, b.bytes));
        const auto& is = heap.mPart[&part - parts.data()];
        CHECK(!(is.mSize & 31) && !(reinterpret_cast<uintptr_t>(is.mpObjects) & 31));
        for (const Block& b : objects) CHECK(b.at >= is.mpObjects && b.at + b.bytes <= is.mpObjects + is.mSize);
    }
    CHECK(heap.mPartNum == int(parts.size()) && heap.getSize() >= total);
    heap.finish();

    const unsigned fetched = archive.fetched;
    heap.detachFiles(&archive, imagesOnly);
    CHECK(archive.fetched == fetched);
    for (unsigned i = 1; i <= sizes.size(); i++) if (kept(i)) CHECK(archive.data(i) == (i == used ? inUse : nullptr));
    if (!used) {
        archive.removeResourceAll();
        CHECK(archive.loaded() == 0 && testArchives->getTotalFreeSize() == archiveFree);
    }
    // The heap keeps no more than files, objects and their copies.
    unsigned fileBytes = 0;
    for (const Bytes& f : files) fileBytes += (unsigned(f.as.size()) + 31) & ~31u;
    CHECK(solid->getSize() <= fileBytes + 2 * heap.getSize() + 0x60 * parts.size() + 0x40);
    CHECK(gameFree - testGame->getTotalFreeSize() <= solid->getSize() + sizeof(JKRSolidHeap) + 0x80);

    const u32 sum = heap.getSum();
    for (unsigned use = 0; use < 6; use++) {
        for (unsigned i = 0, n = pick(80); i < n; i++) {
            const auto& objects = parts[pick(unsigned(parts.size()))].objects;
            const Block& b = objects[pick(unsigned(objects.size()))];
            if (pick(6)) b.at[pick(b.bytes)] = u8(rng()); else if (pick(2)) std::memset(b.at, int(pick(256)), b.bytes); else solid->free(b.at);
        }
        // The archive goes on: the same files again, for somebody else, and removed.
        if (!pick(2)) { archive.getIdxResource(1 + pick(unsigned(sizes.size()))); if (!used) archive.removeResourceAll(); }
        CHECK(heap.getSum() == sum);
        if (use) {
            // One part is as new; the others, which can be in use, are as they were left.
            const unsigned back = pick(unsigned(parts.size()));
            std::vector<Bytes> left;
            for (unsigned i = 0; i < parts.size(); i++) if (i != back) for (const Block& b : parts[i].objects) left.push_back(bytesOf(b.at, b.bytes));
            lastReport.clear();
            heap.renew(int(back));
            for (const Bytes& b : parts[back].made) CHECK(b.same());
            for (const Bytes& b : left) CHECK(b.same());
            CHECK(lastReport == (checked ? "Native kept heap: part " + std::to_string(back) + ", files and copies as made\n" : ""));
        }
        for (const Bytes& f : files) CHECK(f.same());
        for (const Bytes& b : others) CHECK(b.same());
    }
    // The sum is that of the files and the copies: it finds any byte of them that changes, and only those.
    auto* const from = static_cast<u8*>(solid->getStartAddr());
    for (size_t i = 0; i < parts.size(); i++) {
        const auto& part = heap.mPart[i];
        CHECK(part.mpCopy >= part.mpObjects + part.mSize && part.mpCopy + part.mSize <= (i + 1 < parts.size() ? heap.mPart[i + 1].mpObjects : from + solid->getSize()));
    }
    for (unsigned i = 0; i < 40; i++) {
        const size_t at = pick(solid->getSize());
        bool object = false;
        for (size_t k = 0; k < parts.size(); k++) object |= from + at >= heap.mPart[k].mpObjects && from + at < heap.mPart[k].mpCopy;
        const u8 old = from[at];
        from[at] ^= u8(1 << pick(8));
        CHECK((heap.getSum() != sum) == !object);
        if (checked && i < 4) {
            heap.renew(0);
            CHECK((lastReport.find("CHANGED") != std::string::npos) == !object);
        }
        from[at] = old;
    }

    heap.destroy();
    CHECK(testGame->getTotalFreeSize() == gameFree);
    heap.destroy();
    for (const Bytes& b : others) CHECK(b.same());
    if (used) { CHECK(archive.data(used) == inUse && archive.loaded() >= 1); archive.removeResourceAll(); }
    CHECK(testArchives->getTotalFreeSize() == archiveFree);
    for (const Block& b : near) testGame->free(b.at);
}

// Too little memory, or told not to: nothing is kept, and nothing is taken.
void noRoom() {
    const u32 before = testGame->getTotalFreeSize(), reserve = dusk::pica::freeReserve(testGame->getSize());
    dKeptHeap_c heap;
    dKeptHeap_setMode(1);
    CHECK(!heap.create(0x1000) && heap.getHeap() == nullptr);
    heap.destroy();
    dKeptHeap_setMode(0);
    CHECK(!heap.create(before - reserve));
    CHECK(testGame->getTotalFreeSize() == before);
    // Enough of it, in pieces.
    std::vector<void*> pieces;
    while (void* p = testGame->alloc(0x1000, 4)) pieces.push_back(p);
    for (size_t i = 0; i < pieces.size(); i += 2) { testGame->free(pieces[i]); pieces[i] = nullptr; }
    CHECK(testGame->getTotalFreeSize() >= 0x2000 + reserve + 0x1000);
    CHECK(!heap.create(0x2000));
    for (void* p : pieces) if (p) testGame->free(p);
    CHECK(testGame->getTotalFreeSize() == before);
    // Room for one part, and not for the copy of the next; and none for a line more.
    for (unsigned bytes : {0x900u, 0xe00u}) {
        CHECK(heap.create(0x1000 + 0x200));
        heap.begin();
        CHECK(heap.getHeap()->alloc(0x80, 4) != nullptr);
        CHECK(heap.keep() && heap.mPartNum == 1);
        heap.begin();
        CHECK(heap.getHeap()->alloc(bytes, 4) != nullptr);
        while (bytes == 0xe00 && heap.getHeap()->alloc(4, 4)) {}
        CHECK(heap.keep() == false && heap.mPartNum == 1);
        heap.destroy();
        CHECK(testGame->getTotalFreeSize() == before);
    }
}
}  // namespace

// One thread and an arena of our own (host_heap_environment.cpp has locks for 16 heaps, here every round makes one).
alignas(32) static u8 arena[256 * 1024];
static void* arenaLow = arena;
static void* arenaHigh = arena + sizeof(arena);
extern "C" {
void* OSGetArenaLo() { return arenaLow; }
void* OSGetArenaHi() { return arenaHigh; }
void OSSetArenaLo(void* p) { arenaLow = p; }
void OSSetArenaHi(void* p) { arenaHigh = p; }
void OSInitMutex(OSMutex*) {}
void OSLockMutex(OSMutex*) {}
void OSUnlockMutex(OSMutex*) {}
BOOL OSTryLockMutex(OSMutex*) { return TRUE; }
void DCFlushRange(void*, u32) {}
void OSReport(const char* format, ...) {
    char text[200];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof(text), format, values);
    va_end(values);
    if (std::strncmp(text, "Native", 6) == 0) lastReport = text;
}
void OSPanic(const char* file, int line, const char* format, ...) { std::printf("panic %s:%d %s\n", file, line, format); std::exit(1); }
}
void OSReport_Error(const char*, ...) {}
void JUTException::panic_f(const char* file, int line, const char* format, ...) { OSPanic(file, line, "%s", format); std::exit(1); }
void JUTReportConsole(const char*) {}
void JUTWarningConsole(const char*) {}
void JUTReportConsole_f(const char*, ...) {}
void JUTWarningConsole_f(const char*, ...) {}

JKRExpHeap* mDoExt_getGameHeap() { return testGame; }
void mDoExt_destroySolidHeap(JKRSolidHeap* i_heap) { i_heap->destroy(); }
u32 mDoExt_adjustSolidHeap(JKRSolidHeap* i_heap) { return i_heap->adjustSize() < 0 ? u32(-1) : i_heap->getHeapSize(); }

int main(int argc, char** argv) {
    const unsigned rounds = argc > 1 ? unsigned(std::atoi(argv[1])) : 300;
    JKRExpHeap* root = JKRExpHeap::createRoot(1, false);
    root->becomeSystemHeap();
    root->becomeCurrentHeap();
    testArchives = JKRExpHeap::create(0x9000, root, false);
    testGame = JKRExpHeap::create(0x24000, root, false);
    std::mt19937 rng(50);
    noRoom();
    for (roundNow = 1; roundNow <= rounds; roundNow++) oneRound(rng);
    std::printf("%u heaps, %llu checks\n", rounds, checks);
    return 0;
}
