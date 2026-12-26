#include "data_file.hpp"
#include "lz4_block.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#if defined(__3DS__)
#include "freeze_guard.hpp"
#include <3ds.h>
extern "C" void OSReport(const char*, ...);
#else
#include <cerrno>
#include <condition_variable>
#include <fcntl.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace dusk::native::data {
namespace {
// Other readers wait while the card serves a request: 28 ms for this one.
constexpr std::uint32_t requestBytes = 256u << 10;

// ---- The card -------------------------------------------------------------
#if defined(__3DS__)
using File = Handle;
constexpr File noFile = 0;
constexpr std::uint64_t second = SYSCLOCK_ARM11;
FS_Path filePath;
struct Lock {
    LightLock value;
    Lock() { LightLock_Init(&value); }
    void lock() { LightLock_Lock(&value); }
    void unlock() { LightLock_Unlock(&value); }
} reopening;

std::uint64_t ticks() { return svcGetSystemTick(); }
void rest(unsigned milliseconds) { svcSleepThread(milliseconds * 1'000'000ll); }
void nameFile(const char* name) { filePath = fsMakePath(PATH_ASCII, std::strncmp(name, "sdmc:", 5) ? name : name + 5); }
Status openFile(File& file, std::uint64_t& bytes) {
    const Result result = FSUSER_OpenFileDirectly(&file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), filePath, FS_OPEN_READ, 0);
    if (R_FAILED(result)) return R_SUMMARY(result) == RS_NOTFOUND ? Status::missing : Status::ioError;
    if (R_FAILED(FSFILE_GetSize(file, &bytes))) { FSFILE_Close(file); return Status::ioError; }
    return Status::ready;
}
void closeFile(File file) { FSFILE_Close(file); }
long request(File file, std::uint32_t offset, void* out, std::uint32_t bytes) { // 0: done
    freezeGuardStallPoint(FreezeStallSite::loader); // stall-test.txt; off: one compare
    u32 got = 0;
    const Result result = FSFILE_Read(file, &got, offset, out, bytes);
    return R_FAILED(result) ? result : got == bytes ? 0 : -1;
}
void sayFailed(std::uint32_t offset, std::uint32_t bytes, long result, unsigned times) {
    OSReport("Data read failed: %lu bytes at %lu, result %08lx, request %u since the last such line\n", static_cast<unsigned long>(bytes),
             static_cast<unsigned long>(offset), static_cast<unsigned long>(result), times);
}
void sayDamaged(std::uint32_t block, std::uint32_t entry, std::uint32_t bytes, std::uint32_t offset, unsigned times) {
    OSReport("data.twilight is damaged: block %lu, %lu bytes at %lu, of entry %lu; time %u since the last such line\n", static_cast<unsigned long>(block),
             static_cast<unsigned long>(bytes), static_cast<unsigned long>(offset), static_cast<unsigned long>(entry), times);
}
void sayNoRoom(unsigned times) {
    OSReport("Data read failed: no memory for a block of %lu KiB, not the card; time %u since the last such line\n", static_cast<unsigned long>(blockBytes >> 10), times);
}
void* blockRoom() { return std::malloc(blockBytes); }
void sayOther(unsigned times) {
    OSReport("The SD card has another data.twilight now, not the one this game started with: not read; time %u since the last such line\n", times);
}
// The FS service faults the console instead of answering when it is given
// memory that is not there or not writable.
bool writable(const void* out, std::size_t bytes) {
    const auto begin = reinterpret_cast<std::uintptr_t>(out), end = begin + bytes;
    for (auto at = begin; at < end;) {
        MemInfo info{}; PageInfo page{};
        if (R_FAILED(svcQueryMemory(&info, &page, at)) || !(info.perm & MEMPERM_WRITE) || info.state == MEMSTATE_FREE) {
            char text[120];
            const int length = std::snprintf(text, sizeof text, "Data read refused: %lu bytes at %08lx, bad page %08lx state %lx perm %lx\n",
                static_cast<unsigned long>(bytes), static_cast<unsigned long>(begin), static_cast<unsigned long>(at),
                static_cast<unsigned long>(info.state), static_cast<unsigned long>(info.perm));
            svcOutputDebugString(text, length);
            return false;
        }
        at = info.base_addr + info.size;
    }
    return true;
}
#else
using File = int; // A number: a card that was taken out leaves its files dead.
constexpr File noFile = 0;
constexpr std::uint64_t second = 1;
struct Descriptor { int value; ~Descriptor() { ::close(value); } };
std::map<File, std::shared_ptr<Descriptor>> files; // a request that began ends with its file, whoever closes it
std::mutex filesMutex;
const char* fileName;
std::mutex reopening;

std::uint64_t ticks() { return testCard.seconds; }
void rest(unsigned) {}
void nameFile(const char* name) { fileName = name; }
Status openFile(File& file, std::uint64_t& bytes) {
    if (testCard.out) return Status::ioError;
    const int descriptor = ::open(fileName, O_RDONLY);
    if (descriptor < 0) return errno == ENOENT ? Status::missing : Status::ioError;
    auto held = std::make_shared<Descriptor>(descriptor);
    struct stat info{};
    if (fstat(descriptor, &info) || !S_ISREG(info.st_mode)) return Status::ioError;
    bytes = static_cast<std::uint64_t>(info.st_size);
    std::lock_guard lock(filesMutex);
    files[file = ++testCard.files] = std::move(held);
    testCard.held = int(files.size());
    return Status::ready;
}
void closeFile(File file) { std::lock_guard lock(filesMutex); files.erase(file); testCard.held = int(files.size()); }
long request(File file, std::uint32_t offset, void* out, std::uint32_t bytes) {
    if (const auto asked = testCard.asked.load()) asked();
    std::shared_ptr<Descriptor> held;
    { std::lock_guard lock(filesMutex); if (const auto found = files.find(file); found != files.end()) held = found->second; }
    if (testCard.out || file <= testCard.dead || !held || pread(held->value, out, bytes, off_t(offset)) != ssize_t(bytes)) return -1;
    if (testCard.spoil) { --testCard.spoil; static_cast<unsigned char*>(out)[bytes / 2] ^= 1; }
    return 0;
}
void sayFailed(std::uint32_t, std::uint32_t, long, unsigned times) { ++testCard.lines; testCard.requests += times; }
void sayDamaged(std::uint32_t, std::uint32_t, std::uint32_t bytes, std::uint32_t offset, unsigned) { ++testCard.damaged; testCard.damagedAt = offset; testCard.damagedBytes = bytes; }
void sayNoRoom(unsigned) { ++testCard.noRoom; }
void* blockRoom() { return testCard.full ? nullptr : std::malloc(blockBytes); }
void sayOther(unsigned) { ++testCard.others; }
bool writable(const void*, std::size_t) { return true; }
#endif

std::atomic<File> handle{noFile};
Path openedPath;
std::atomic<bool> gone{}; // away()
std::atomic<std::uint32_t> damaged{none}; // damagedBlock()
std::atomic<Status> why{Status::ready}; // failure()
// A contact that comes and goes gives errors, and between them wrong bytes. For ten
// seconds after an error music and film are read by their sums too. No longer: with
// a damaged copy the game would wait for ever for a song that it plays otherwise.
std::atomic<std::uint64_t> doubtEnd{};
std::atomic<bool> checking{}; // checkAll()
bool doubtful() {
    const auto end = doubtEnd.load(std::memory_order_relaxed);
    return checking.load(std::memory_order_relaxed) || (end && ticks() < end);
}

Status openCard(const char* name, std::uint64_t& bytes) {
    if (name != openedPath.data()) std::snprintf(openedPath.data(), openedPath.size(), "%s", name);
    nameFile(openedPath.data());
    File opened{};
    const auto status = openFile(opened, bytes);
    if (status == Status::ready) handle.store(opened, std::memory_order_release);
    return status;
}
void closeCard() { if (const auto held = handle.exchange(noFile)) closeFile(held); }
bool sameFile(File, std::uint64_t bytes);
// A card that was taken out and is back answers only to a new handle.
void reopen(File failed) {
    std::lock_guard hold(reopening);
    if (handle.load(std::memory_order_acquire) != failed) return; // Another reader did it.
    File fresh{};
    std::uint64_t bytes;
    bool back = openFile(fresh, bytes) == Status::ready;
    if (back && !sameFile(fresh, bytes)) { closeFile(fresh); back = false; }
    if (back) { handle.store(fresh, std::memory_order_release); closeFile(failed); }
    gone.store(!back, std::memory_order_relaxed);
}
// One line in ten seconds: a card that is out fails 15 requests a second, for
// as long as the game waits for it.
struct Lines {
    std::atomic<std::uint64_t> next{};
    std::atomic<unsigned> times{};
    unsigned due() { // How many since the last line. 0: no line now.
        times.fetch_add(1, std::memory_order_relaxed);
        const auto now = ticks();
        auto at = next.load(std::memory_order_relaxed);
        if (now < at || !next.compare_exchange_strong(at, now + 10 * second, std::memory_order_relaxed)) return 0;
        return times.exchange(0, std::memory_order_relaxed);
    }
} failedLines, damagedLines, otherLines, roomLines;
bool card(std::uint32_t offset, void* out, std::uint32_t bytes, ReadCost* cost = nullptr) {
    const auto begun = cost ? ticks() : 0;
    for (unsigned attempt = 0;; ++attempt) {
        const auto used = handle.load(std::memory_order_acquire);
        const auto result = request(used, offset, out, bytes);
        if (!result) {
            // After a passing error the file that was open answers, not a new one.
            if (gone.load(std::memory_order_relaxed)) gone.store(false, std::memory_order_relaxed);
            if (cost) { cost->card += ticks() - begun; ++cost->requests; cost->bytes += bytes; }
            return true;
        }
        doubtEnd.store(ticks() + 10 * second, std::memory_order_relaxed);
        if (const auto times = failedLines.due()) sayFailed(offset, bytes, result, times);
        if (attempt == 5) { why.store(Status::ioError, std::memory_order_relaxed); return false; }
        rest(10u << attempt); // 10 to 160 ms, 310 in all
        reopen(used);
    }
}

// ---- The index ------------------------------------------------------------
Header header;
std::unique_ptr<unsigned char[]> index;
std::atomic<bool> opened{};
std::uint32_t otherVersion{}; // of a file that was refused for it; `none`: not such a file at all
std::span<const Entry> entryRows;
std::span<const Block> blockRows;
std::span<const unsigned char> disc;
std::span<const Model> modelRows;
std::span<const Variant> variantRows;
std::span<const Name> nameRows;
std::span<const std::uint32_t> sumRows;

// Whether this is the file whose index is in memory. A player may answer the
// page that asks for a good copy with a file of another converter: the index
// would then lead to other bytes.
bool sameFile(File file, std::uint64_t bytes) {
    if (!opened.load(std::memory_order_acquire)) return true; // load() judges what it reads
    alignas(4) unsigned char first[sizeof header];
    if (request(file, 0, first, sizeof first)) return false;
    if (bytes == header.fileBytes && !std::memcmp(first, &header, sizeof first)) return true;
    if (const auto times = otherLines.due()) sayOther(times);
    return false;
}

constexpr std::uint32_t words(std::uint32_t bytes) { return (bytes + 3) & ~3u; } // blocks start on a word
constexpr std::uint32_t blocksOf(std::uint32_t raw) { return raw / blockBytes + (raw % blockBytes != 0); }

template <class Row> bool table(Header::Table at, std::span<const Row>& out) {
    if (at.offset % 4 || at.offset > header.indexBytes || at.count > (header.indexBytes - at.offset) / sizeof(Row)) return false;
    out = {reinterpret_cast<const Row*>(index.get() + at.offset), at.count};
    return true;
}
bool consistent() {
    if (!table(header.entries, entryRows) || !table(header.blocks, blockRows) || !table(header.disc, disc) ||
        !table(header.models, modelRows) || !table(header.variants, variantRows) || !table(header.names, nameRows) || !table(header.sums, sumRows)) return false;
    std::uint64_t pieces = 0;
    for (const auto& e : entryRows) {
        if (e.offset > header.fileBytes || e.stored > header.fileBytes - e.offset) return false;
        if (e.blocks == none) { if (e.stored != e.raw) return false; pieces += blocksOf(e.raw); continue; }
        const auto count = blocksOf(e.raw);
        if (e.offset % 4 || count > blockRows.size() || e.blocks > blockRows.size() - count) return false;
        std::uint64_t stored = 0;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto size = blockRows[e.blocks + i].stored();
            if (!size || size > blockBytes) return false;
            stored += words(size);
        }
        if (stored != e.stored) return false;
    }
    if (pieces != sumRows.size()) return false;
    for (const auto& m : modelRows) {
        if (m.entry == none) continue;
        if (m.entry >= entryRows.size() || m.entry + 1 >= entryRows.size()) return false;
        const auto &cpu = entryRows[m.entry], &gpu = entryRows[m.entry + 1];
        if (cpu.blocks == none || gpu.blocks == none || gpu.offset != cpu.offset + cpu.stored) return false;
    }
    for (const auto& v : variantRows) if (v.model >= modelRows.size() || v.result >= modelRows.size()) return false;
    for (const auto& n : nameRows) if (n.entry >= entryRows.size() || n.text.back()) return false;
    return true;
}

// ---- Stored blocks --------------------------------------------------------
// The blocks of an entry. What is stored as it is makes blocks too, whole and one
// behind the other: they count on after those of the table, entry by entry.
struct Blocks {
    const Entry& entry;
    std::uint32_t first;
    explicit Blocks(std::uint32_t number) : entry(entryRows[number]), first(entry.blocks) {
        if (first != none) return;
        first = static_cast<std::uint32_t>(blockRows.size());
        for (const auto& e : entryRows.first(number)) if (e.blocks == none) first += blocksOf(e.raw);
    }
    std::uint32_t whole(std::uint32_t b) const { return std::min(blockBytes, entry.raw - b * blockBytes); } // decoded
    Block operator[](std::uint32_t b) const {
        return entry.blocks != none ? blockRows[first + b] : Block{whole(b) | Block::kept, sumRows[first + b - blockRows.size()]};
    }
};
// A piece of the file in memory. The bytes a request leaves over, the start of
// a block whose end is still on the card, move to the front for the next one.
struct Staging {
    alignas(32) unsigned char bytes[requestBytes + sectorBytes];
};
// The disc's thread and both readers of models (native/model_loader.cpp) at
// once; a fourth waits. From the libc heap, 8 MB of which nobody ever claims.
constexpr unsigned stagingCount = 3;
Staging* stagings{};
std::atomic<bool> stagingBusy[stagingCount];
#if defined(__3DS__)
LightSemaphore stagingFree;
void startStagings() { LightSemaphore_Init(&stagingFree, stagingCount, stagingCount); }
void waitStaging() { LightSemaphore_Acquire(&stagingFree, 1); }
void leaveStaging() { LightSemaphore_Release(&stagingFree, 1); }
#else
std::mutex stagingMutex;
std::condition_variable stagingSignal;
unsigned stagingFree = stagingCount;
void startStagings() {}
void waitStaging() { std::unique_lock lock(stagingMutex); stagingSignal.wait(lock, [] { return stagingFree; }); --stagingFree; }
void leaveStaging() { { std::lock_guard lock(stagingMutex); ++stagingFree; } stagingSignal.notify_one(); }
#endif

class Stored {
    Staging* staging{};
    std::uint32_t start{}, end{};   // the file's bytes in memory
    std::uint32_t at, limit;        // the next block, and the end of what may be read
public:
    ReadCost* const cost;
    Stored(std::uint32_t from, std::uint32_t to, ReadCost* counted = nullptr) : at(from), limit(to), cost(counted) {
        waitStaging();
        for (unsigned i = 0;; i = (i + 1) % stagingCount) if (!stagingBusy[i].exchange(true, std::memory_order_acquire)) { staging = &stagings[i]; break; }
    }
    ~Stored() {
        stagingBusy[staging - stagings].store(false, std::memory_order_release);
        leaveStaging();
    }
    Stored(const Stored&) = delete;
    Stored& operator=(const Stored&) = delete;
    // The next block's stored bytes, on a word; valid until the next call.
    const unsigned char* take(std::uint32_t bytes) {
        if (bytes > limit - at) return nullptr;
        if (at + bytes > end) {
            auto* const memory = staging->bytes;
            if (at < end) {
                // Keep the offset within a sector, so the card writes on from a word.
                const auto kept = end - at;
                std::memmove(memory, memory + (at - start), kept);
                start = at;
            } else {
                start = end = at - at % sectorBytes;
            }
            const auto held = end - start;
            auto more = std::min<std::uint32_t>(sizeof staging->bytes - held, requestBytes);
            more = std::min(more - (end + more) % sectorBytes, (limit + sectorBytes - 1) / sectorBytes * sectorBytes - end);
            more = std::min(more, header.fileBytes - end);
            if (!card(end, memory + held, more, cost)) return nullptr;
            end += more;
        }
        const auto* const found = staging->bytes + (at - start);
        at += words(bytes);
        return at - words(bytes) + bytes <= end ? found : nullptr;
    }
    // The block just taken: where it is, and it from the card once more.
    std::uint32_t place(std::uint32_t bytes) const { return at - words(bytes); }
    const unsigned char* again(std::uint32_t bytes) { at = place(bytes); end = 0; return take(bytes); }
};

bool unpack(const Block& block, const unsigned char* stored, unsigned char* out, std::uint32_t bytes) {
    if (sumOf(stored, block.stored()) != block.sum) return false;
    if (!(block.size & Block::kept)) return lz4::decode(stored, block.stored(), out, bytes);
    if (block.stored() != bytes) return false;
    std::memcpy(out, stored, bytes);
    return true;
}
// Bytes [offset, offset + bytes) of an entry by its blocks, from the first one's
// place in `source` on.
bool readBlocks(Stored& source, const Blocks& blocks, std::uint32_t offset, unsigned char* out, std::size_t bytes) {
    std::unique_ptr<unsigned char, void (*)(void*)> part{nullptr, std::free};
    for (std::uint32_t b = offset / blockBytes; bytes; ++b) {
        const auto number = blocks.first + b;
        const auto block = blocks[b];
        const std::uint32_t whole = blocks.whole(b), skip = offset - b * blockBytes, wanted = std::min<std::size_t>(whole - skip, bytes);
        // Only a reader that ignores alignmentOf() needs part of a block.
        if (wanted != whole && !part) part.reset(static_cast<unsigned char*>(blockRoom()));
        auto* const to = wanted == whole ? out : part.get();
        if (!to) {
            why.store(Status::noMemory, std::memory_order_relaxed);
            if (const auto times = roomLines.due()) sayNoRoom(times);
            return false;
        }
        const auto* stored = source.take(block.stored());
        for (bool second = false;; second = true) {
            if (!stored) return false;
            const auto begun = source.cost ? ticks() : 0;
            const bool right = unpack(block, stored, to, whole);
            if (source.cost) source.cost->unpack += ticks() - begun;
            if (right) break;
            // The card gave them without an error: it was wrong once, or the file is.
            if (second) {
                damaged.store(number, std::memory_order_relaxed);
                why.store(Status::malformed, std::memory_order_relaxed);
                if (const auto times = damagedLines.due())
                    sayDamaged(number, static_cast<std::uint32_t>(&blocks.entry - entryRows.data()), block.stored(), source.place(block.stored()), times);
                return false;
            }
            stored = source.again(block.stored());
        }
        if (damaged.load(std::memory_order_relaxed) == number) damaged.store(none, std::memory_order_relaxed);
        if (to != out) std::memcpy(out, to + skip, wanted);
        out += wanted; offset += wanted; bytes -= wanted;
    }
    return true;
}
bool readParts(const ModelParts& parts, void* cpu, void* gpu, ReadCost* cost) {
    if (!ready() || parts.entry >= entryRows.size() || parts.entry + 1 >= entryRows.size()) return false;
    const auto &first = entryRows[parts.entry], &second = entryRows[parts.entry + 1];
    if (first.blocks == none || second.blocks == none || second.offset != first.offset + first.stored ||
        first.raw != parts.cpuBytes || second.raw != parts.gpuBytes || !cpu || (!gpu && second.raw)) return false;
    Stored source(first.offset, second.offset + second.stored, cost);
    return readBlocks(source, Blocks(parts.entry), 0, static_cast<unsigned char*>(cpu), first.raw) &&
           readBlocks(source, Blocks(parts.entry + 1), 0, static_cast<unsigned char*>(gpu), second.raw);
}
bool readEntry(std::uint32_t number, std::uint32_t offset, void* out, std::size_t bytes, ReadCost* cost) {
    if (!ready() || number >= entryRows.size()) return false;
    const auto& entry = entryRows[number];
    if (offset > entry.raw || bytes > entry.raw - offset) return false;
    if (!bytes) return true;
    if (!out || !writable(out, bytes)) return false;
    auto* const to = static_cast<unsigned char*>(out);
    if (entry.blocks == none && !(cost && cost->verifyBank) && !doubtful()) {
        // Without the sums: 0.14 to 0.20 ms for 128 KiB, 1.1 to 1.5 % of their read.
        for (std::size_t done = 0; done < bytes;) {
            // The first request ends on a sector, so every other one starts on it.
            const auto at = entry.offset + offset + static_cast<std::uint32_t>(done);
            const auto n = static_cast<std::uint32_t>(std::min<std::size_t>(bytes - done, requestBytes - at % sectorBytes));
            if (!card(at, to + done, n, cost)) return false;
            done += n;
        }
        if (!doubtful()) return true; // or the card failed meanwhile: all of it again
    }
    // The card is asked for these blocks alone. An archive's first 128 KiB, its
    // directory, brought up to 256 KiB that its next read asked for again.
    const Blocks blocks(number);
    const auto first = offset / blockBytes, last = static_cast<std::uint32_t>((offset + bytes - 1) / blockBytes);
    auto at = entry.offset;
    for (std::uint32_t b = 0; b < first; ++b) at += words(blocks[b].stored());
    auto end = at;
    for (auto b = first; b <= last; ++b) end += words(blocks[b].stored());
    Stored source(at, end, cost);
    return readBlocks(source, blocks, offset, to, bytes);
}
bool noted(bool right) {
    if (right && why.load(std::memory_order_relaxed) != Status::ready) why.store(Status::ready, std::memory_order_relaxed);
    return right;
}
void forget() {
    opened.store(false, std::memory_order_release);
    std::free(stagings); stagings = nullptr;
    entryRows = {}; blockRows = {}; disc = {}; modelRows = {}; variantRows = {}; nameRows = {}; sumRows = {};
    index.reset(); header = {};
    damaged.store(none, std::memory_order_relaxed);
    why.store(Status::ready, std::memory_order_relaxed);
    doubtEnd.store(0, std::memory_order_relaxed);
    checkAll(false);
    closeCard();
}
Status load(const char* file) {
    std::uint64_t bytes = 0;
    if (const auto status = openCard(file, bytes); status != Status::ready) return status;
    if (bytes < sizeof header) return Status::malformed;
    alignas(4) unsigned char first[sizeof header];
    if (!card(0, first, sizeof first)) return Status::ioError;
    std::memcpy(&header, first, sizeof header);
    if (header.magic != magic || header.version != fileVersion) {
        otherVersion = header.magic == magic ? header.version : none;
        return Status::unsupported;
    }
    if (header.sum != sumOf(first, sizeof header - 4) || header.fileBytes != bytes || header.blockSize != blockBytes ||
        header.indexOffset % sectorBytes || header.indexOffset > bytes || header.indexBytes > bytes - header.indexOffset ||
        !header.indexBytes || header.indexBytes > (4u << 20)) return Status::malformed;
    index.reset(new (std::nothrow) unsigned char[header.indexBytes]);
    if (!index) return Status::noMemory;
    for (std::uint32_t at = 0; at < header.indexBytes; at += requestBytes)
        if (!card(header.indexOffset + at, index.get() + at, std::min(requestBytes, header.indexBytes - at))) return Status::ioError;
    if (sumOf(index.get(), header.indexBytes) != header.indexSum || !consistent()) return Status::malformed;
    return Status::ready;
}
}

const char* statusText(Status status) {
    switch (status) {
    case Status::ready: return "ready";
    case Status::missing: return "Missing /3ds/zeldatp/data.twilight";
    case Status::ioError: return "SD card error reading data.twilight";
    case Status::unsupported:
        return otherVersion == none ? "data.twilight is not a file of this game.\nMake it with the game's converter." : versionText("is", otherVersion, fileVersion);
    case Status::malformed:
        if (const auto block = damagedBlock(); block != none) {
            static char text[80];
            std::snprintf(text, sizeof text, "data.twilight is damaged (block %u).\nCopy it to the SD card again.", static_cast<unsigned>(block));
            return text;
        }
        return "data.twilight is damaged or incomplete";
    case Status::noMemory: return "Not enough memory for data.twilight";
    }
    return "unknown";
}
const char* versionText(const char* has, std::uint32_t found, std::uint32_t wanted) {
    static char text[192];
    std::snprintf(text, sizeof text, "data.twilight %s version %u,\nthis game reads version %u.\n%s", has, static_cast<unsigned>(found), static_cast<unsigned>(wanted),
                  found < wanted ? "The file is older than the game:\nmake it again with the new converter."
                                 : "The game is older than the file:\ninstall the new version of the game.");
    return text;
}
std::uint32_t sumOf(const void* bytes, std::size_t count) {
    const auto* p = static_cast<const unsigned char*>(bytes);
    std::uint32_t a = static_cast<std::uint32_t>(count), b = 0;
    for (; count >= 16; count -= 16, p += 16) {
        std::uint32_t w[4];
        std::memcpy(w, p, 16);
        a += w[0]; b += a; a += w[1]; b += a; a += w[2]; b += a; a += w[3]; b += a;
    }
    while (count) {
        std::uint32_t w = 0;
        const auto n = std::min<std::size_t>(count, 4);
        std::memcpy(&w, p, n);
        a += w; b += a; p += n; count -= n;
    }
    return a ^ std::rotl(b, 16);
}
Status open(const char* file) {
    static_assert(std::endian::native == std::endian::little);
    if (opened.load(std::memory_order_acquire)) return Status::ready;
    startStagings();
    if (!stagings) stagings = static_cast<Staging*>(std::aligned_alloc(alignof(Staging), stagingCount * sizeof(Staging)));
    auto status = !stagings ? Status::noMemory : file ? load(file) : Status::missing;
    // The power went while the old file was deleted, or before the copy had its name.
    if (file && (status == Status::missing || status == Status::ioError || status == Status::malformed)) {
        closeCard();
        const auto copy = copyName(file);
        if (load(copy.data()) == Status::ready) {
            closeCard();
            std::remove(file);
            status = openAgain(std::rename(copy.data(), file) ? copy.data() : file) ? Status::ready : Status::ioError;
        }
    }
    if (status != Status::ready) { forget(); return status; }
    opened.store(true, std::memory_order_release);
    return status;
}
bool ready() { return opened.load(std::memory_order_acquire); }
bool away() { return gone.load(std::memory_order_relaxed); }
Status failure() { return why.load(std::memory_order_relaxed); }
std::uint32_t damagedBlock() { return damaged.load(std::memory_order_relaxed); }
std::uint32_t damagedBlock(std::uint32_t entry) {
    const auto block = damagedBlock();
    if (block == none || away() || entry >= entryRows.size()) return none;
    const Blocks own(entry);
    return block >= own.first && block - own.first < blocksOf(own.entry.raw) ? block : none;
}
const char* openPath() { return openedPath.data(); }
Path copyName(const char* file) {
    Path name;
    std::snprintf(name.data(), name.size(), "%s.new", file);
    return name;
}
const Header& fileHeader() { return header; }
bool readRaw(std::uint32_t offset, void* out, std::uint32_t bytes) { return card(offset, out, bytes); }
void letGo() { closeCard(); }
bool openAgain(const char* file) {
    std::uint64_t bytes = 0;
    damaged.store(none, std::memory_order_relaxed); // the other one
    return openCard(file, bytes) == Status::ready;
}
void checkAll(bool on) { checking.store(on, std::memory_order_relaxed); }
std::uint32_t modelVersion() { return header.modelVersion; }
std::span<const Entry> entries() { return entryRows; }
std::span<const Model> models() { return modelRows; }
std::span<const Variant> variants() { return variantRows; }
std::span<const unsigned char> discTable() { return disc; }
std::span<const unsigned char> discHeader() { return header.discHeader; }
std::span<const std::uint32_t> sums() { return sumRows; }
std::uint32_t find(const char* name) {
    for (const auto& row : nameRows) if (!std::strcmp(row.text.data(), name)) return row.entry;
    return none;
}
std::uint32_t alignmentOf(std::uint32_t entry) {
    return entry < entryRows.size() && entryRows[entry].blocks != none ? blockBytes : sectorBytes;
}
bool read(std::uint32_t entry, std::uint32_t offset, void* out, std::size_t bytes) { return noted(readEntry(entry, offset, out, bytes, nullptr)); }
bool read(std::uint32_t entry, std::uint32_t offset, void* out, std::size_t bytes, ReadCost& cost) { return noted(readEntry(entry, offset, out, bytes, &cost)); }
std::uint32_t taggedModel(std::span<const std::byte> model) {
    if (model.size() < tagAt + tagBytes || std::memcmp(model.data() + tagAt, "DLID", 4)) return none;
    std::uint32_t number = 0;
    for (unsigned i = 0; i < 4; ++i) number = number << 8 | std::to_integer<std::uint32_t>(model[tagAt + 4 + i]);
    if (number >= modelRows.size() || modelRows[number].bytes != model.size() ||
        std::memcmp(model.data() + tagAt + 8, modelRows[number].sha256.data(), 4)) return none;
    return number;
}
std::uint32_t numberOf(const std::array<std::uint8_t, 32>& sha256) {
    const auto row = std::lower_bound(modelRows.begin(), modelRows.end(), sha256,
                                      [](const Model& m, const auto& key) { return m.sha256 < key; });
    return row == modelRows.end() || row->sha256 != sha256 ? none : static_cast<std::uint32_t>(row - modelRows.begin());
}
std::uint32_t variantOf(std::uint32_t model, std::uint32_t stage) {
    const auto row = std::lower_bound(variantRows.begin(), variantRows.end(), std::pair(model, stage),
                                      [](const Variant& v, const auto& key) { return std::pair(v.model, v.stage) < key; });
    return row == variantRows.end() || row->model != model || row->stage != stage ? none : row->result;
}
bool findModel(const std::array<std::uint8_t, 32>& sha256, ModelParts& out) {
    out = {};
    const auto number = numberOf(sha256);
    if (number == none || modelRows[number].entry == none) return false;
    const auto entry = modelRows[number].entry;
    out = {entry, entryRows[entry].raw, entryRows[entry + 1].raw};
    return true;
}
bool readModel(const ModelParts& parts, void* cpu, void* gpu) { return noted(readParts(parts, cpu, gpu, nullptr)); }
bool readModel(const ModelParts& parts, void* cpu, void* gpu, ReadCost& cost) { return noted(readParts(parts, cpu, gpu, &cost)); }
#if !defined(__3DS__)
void close() { forget(); }
#endif
}
