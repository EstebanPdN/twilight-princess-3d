#include "disc.hpp"
#include "tour_load_cost.hpp"
#if defined(__3DS__)
#include <3ds.h>
#include <cstdio>
extern "C" void OSReport(const char*,...);
#endif
#include <array>
#include <atomic>
#include <cstring>

namespace dusk::native {
namespace {
std::uint32_t be32(const unsigned char* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | p[3];
}
unsigned char fold(unsigned char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}
// One row of the disc's file table: 12 bytes, big endian.
struct Row {
    std::uint32_t name, value, extent; // a directory's parent and end; a file's entry and length
    bool directory;
};
Row rowAt(std::span<const unsigned char> table, std::uint32_t index) {
    const auto* p = table.data() + std::size_t(index) * 12;
    const auto first = be32(p);
    return {first & 0xffffff, be32(p + 4), be32(p + 8), (first >> 24) != 0};
}
}
#if defined(__3DS__)
std::uint64_t tourGameLoadStart(){
    return !threadGetCurrent() && measureTourLoads ? svcGetSystemTick() : 0;
}
void finishTourDvdLock(std::uint64_t start,const char* operation){
    if(!start)return;
    const auto elapsed=svcGetSystemTick()-start;
    tourLoadCost.dvdLockTicks+=elapsed;
    if(elapsed>SYSCLOCK_ARM11/20)
        OSReport("Native DVD service wait %s %lu ms\n",operation,(unsigned long)(elapsed*1000/SYSCLOCK_ARM11));
}
namespace {
// Disc reads by thread kind: the game thread (libctru's main thread has no
// Thread object) against the loader threads. A read on the game thread is a
// picture held for its whole length (Alpha 11 measurement).
struct DiscReadCounter{std::atomic<std::uint64_t> reads{},bytes{},ticks{},longest{};};
DiscReadCounter gameReads,loaderReads;
// Sums and LZ4 of those reads: on the game thread, on a loader of its core
// (0 in play since disc_reader.cpp, I-LOAD-2), on another core.
std::atomic<std::uint64_t> unpackTicks[3];
#if defined(DUSK_GAME_DIAGNOSTICS)
std::atomic<unsigned> musicWaiting,musicLimit,musicStops; // noteMusicQueue, by the mixer.
#endif
void noteDiscRead(std::uint64_t ticks,std::size_t bytes){
    auto& counter=threadGetCurrent()?loaderReads:gameReads;
    if(&counter==&gameReads && measureTourLoads)tourLoadCost.gameReadTicks+=ticks;
    counter.reads.fetch_add(1,std::memory_order_relaxed);counter.bytes.fetch_add(bytes,std::memory_order_relaxed);
    counter.ticks.fetch_add(ticks,std::memory_order_relaxed);
    for(auto seen=counter.longest.load(std::memory_order_relaxed);ticks>seen&&!counter.longest.compare_exchange_weak(seen,ticks););
}
}
#if defined(DUSK_GAME_DIAGNOSTICS)
void noteMusicQueue(unsigned waiting,unsigned limit,bool standsStill){
    for(auto seen=musicWaiting.load(std::memory_order_relaxed);waiting>seen&&!musicWaiting.compare_exchange_weak(seen,waiting););
    if(waiting>=limit&&!standsStill)musicStops.fetch_add(1,std::memory_order_relaxed);
    musicLimit.store(limit,std::memory_order_relaxed);
}
#endif
// Every FS read call of the process (any file: data.twilight, saves), by
// size, with its time: the console's own split between the cost of a call and
// the cost of its bytes (CMakeLists.txt wraps FSFILE_Read).
namespace {
constexpr unsigned sdSizeClasses=5; // <=1 KiB, <=8 KiB, <=32 KiB, <=128 KiB, larger
struct SdCallCounter{std::atomic<std::uint64_t> calls{},bytes{},ticks{};};
SdCallCounter sdCalls[sdSizeClasses];
std::atomic<std::uint64_t> sdLongest{};
unsigned sdSizeClass(std::uint32_t size){
    return size<=1024?0:size<=8192?1:size<=32768?2:size<=131072?3:4;
}
}
void reportDiscReads(unsigned pictures){
    const auto take=[](DiscReadCounter& c){
        return std::array<std::uint64_t,4>{c.reads.exchange(0),c.bytes.exchange(0),c.ticks.exchange(0),c.longest.exchange(0)};
    };
    const auto game=take(gameReads),loader=take(loaderReads);
    const auto ms=[](std::uint64_t t){return t*1000.0/SYSCLOCK_ARM11;};
    if(game[0]||loader[0])
        OSReport("Native disc reads, last %u pictures: game thread %llu (%llu KiB, %.1f ms, longest %.1f) loaders %llu (%llu KiB, %.1f ms, longest %.1f)\n",pictures,
            static_cast<unsigned long long>(game[0]),static_cast<unsigned long long>(game[1]/1024),ms(game[2]),ms(game[3]),
            static_cast<unsigned long long>(loader[0]),static_cast<unsigned long long>(loader[1]/1024),ms(loader[2]),ms(loader[3]));
    const double unpack[3]{ms(unpackTicks[0].exchange(0)),ms(unpackTicks[1].exchange(0)),ms(unpackTicks[2].exchange(0))};
    if(unpack[0]||unpack[1]||unpack[2])
        OSReport("Native disc unpacking, last %u pictures: game thread %.1f ms, loaders of its core %.1f ms, core 2 %.1f ms\n",pictures,unpack[0],unpack[1],unpack[2]);
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(const auto limit=musicLimit.exchange(0))
        OSReport("Native music queue, last %u pictures: at most %u of %u blocks waited for the disc, the music stood still %u times\n",pictures,musicWaiting.exchange(0),limit,musicStops.exchange(0));
#endif
    std::uint64_t calls[sdSizeClasses],bytes[sdSizeClasses],ticks[sdSizeClasses],allCalls=0,allBytes=0,allTicks=0;
    for(unsigned i=0;i<sdSizeClasses;++i){
        calls[i]=sdCalls[i].calls.exchange(0);bytes[i]=sdCalls[i].bytes.exchange(0);ticks[i]=sdCalls[i].ticks.exchange(0);
        allCalls+=calls[i];allBytes+=bytes[i];allTicks+=ticks[i];
    }
    const auto longest=sdLongest.exchange(0);
    // Two lines: OSReport formats into 256 bytes.
    if(allCalls){
        OSReport("Native SD file reads, last %u pictures: calls %llu (%llu KiB, %.1f ms, longest %.1f)\n",
            pictures,static_cast<unsigned long long>(allCalls),static_cast<unsigned long long>(allBytes/1024),ms(allTicks),ms(longest));
        OSReport("Native SD file reads by size, calls/KiB/ms: <=1K %llu/%llu/%.1f <=8K %llu/%llu/%.1f <=32K %llu/%llu/%.1f <=128K %llu/%llu/%.1f larger %llu/%llu/%.1f\n",
            static_cast<unsigned long long>(calls[0]),static_cast<unsigned long long>(bytes[0]/1024),ms(ticks[0]),
            static_cast<unsigned long long>(calls[1]),static_cast<unsigned long long>(bytes[1]/1024),ms(ticks[1]),
            static_cast<unsigned long long>(calls[2]),static_cast<unsigned long long>(bytes[2]/1024),ms(ticks[2]),
            static_cast<unsigned long long>(calls[3]),static_cast<unsigned long long>(bytes[3]/1024),ms(ticks[3]),
            static_cast<unsigned long long>(calls[4]),static_cast<unsigned long long>(bytes[4]/1024),ms(ticks[4]));
    }
    reportDiscReaders(pictures);
}
}
extern "C" Result __real_FSFILE_Read(Handle handle,u32* bytesRead,u64 offset,void* buffer,u32 size);
extern "C" Result __wrap_FSFILE_Read(Handle handle,u32* bytesRead,u64 offset,void* buffer,u32 size){
    const u64 start=svcGetSystemTick();
    const Result result=__real_FSFILE_Read(handle,bytesRead,offset,buffer,size);
    const u64 ticks=svcGetSystemTick()-start;
    auto& counter=dusk::native::sdCalls[dusk::native::sdSizeClass(size)];
    counter.calls.fetch_add(1,std::memory_order_relaxed);counter.bytes.fetch_add(size,std::memory_order_relaxed);
    counter.ticks.fetch_add(ticks,std::memory_order_relaxed);
    auto& longest=dusk::native::sdLongest;
    for(auto seen=longest.load(std::memory_order_relaxed);ticks>seen&&!longest.compare_exchange_weak(seen,ticks););
    if(dusk::native::harnessCountersOn){
        auto& harness=dusk::native::harnessCounters;
        harness.sdReads.fetch_add(1,std::memory_order_relaxed);harness.sdReadTicks.fetch_add(ticks,std::memory_order_relaxed);
    }
    return result;
}
namespace dusk::native {
#endif
// At every read, not only when it changes: two readers can publish in the wrong
// order, and the next read puts it right.
void Disc::recordStatus(DiscStatus value) {
    status.store(value, std::memory_order_release);
    if (stateObserver) stateObserver(value);
}
void Disc::observeState(void (*observer)(DiscStatus)) {
    stateObserver = observer;
    if (observer) observer(currentStatus());
}
DiscStatus Disc::open(const char* path) {
    table = {}; entryCount = 0;
    auto result = data::open(path);
    if (result == DiscStatus::ready) {
        table = data::discTable();
        if (!validate()) { table = {}; entryCount = 0; result = DiscStatus::malformed; }
    }
    recordStatus(result);
    return result;
}
// The table's shape, once, so that no lookup has to check it again.
bool Disc::validate() {
    if (table.size() < 12) return false;
    const auto root = rowAt(table, 0);
    const auto entries = root.extent;
    if (!root.directory || root.name || root.value || !entries || entries > 65536 || entries > table.size() / 12) return false;
    std::array<std::uint32_t, 64> parents{}, ends{};
    unsigned depth = 1;
    ends[0] = entries;
    const auto* const strings = table.data() + std::size_t(entries) * 12;
    const auto stringBytes = table.size() - std::size_t(entries) * 12;
    for (std::uint32_t i = 1; i < entries; ++i) {
        while (depth > 1 && i == ends[depth - 1]) --depth;
        const auto row = rowAt(table, i);
        if (row.name >= stringBytes) return false;
        const auto room = stringBytes - row.name < 256 ? stringBytes - row.name : 256;
        const auto* name = strings + row.name;
        const auto* end = static_cast<const unsigned char*>(std::memchr(name, 0, room));
        if (!end || end == name || (*name == '.' && (end - name == 1 || (end - name == 2 && name[1] == '.')))) return false;
        for (; name != end; ++name) if (*name == '/' || *name == '\\' || *name < 0x20 || *name == 0x7f) return false;
        if (row.directory) {
            if (row.value != parents[depth - 1] || row.extent <= i || row.extent > ends[depth - 1] || depth == ends.size()) return false;
            parents[depth] = i; ends[depth++] = row.extent;
        } else if (row.value != i || i >= data::entries().size() || row.extent != data::entries()[i].raw) return false;
    }
    entryCount = entries;
    return true;
}
DiscFileStatus Disc::openFile(std::uint32_t index, DiscFile& output) const {
    output = {};
    if (!entryCount) return DiscFileStatus::notReady;
    if (!index || index >= entryCount) return DiscFileStatus::notFound;
    const auto row = rowAt(table, index);
    if (row.directory) return DiscFileStatus::notFound;
    output.bytes = row.extent; output.index = index;
    return DiscFileStatus::ready;
}
DiscFileStatus Disc::findEntry(const char* path, std::uint32_t& output) const {
    output = 0;
    if (!entryCount) return DiscFileStatus::notReady;
    if (!path) return DiscFileStatus::invalidPath;
#if defined(__3DS__)
    struct LookupTime {
        std::uint64_t start = tourGameLoadStart();
        ~LookupTime(){if(start)tourLoadCost.pathLookupTicks+=svcGetSystemTick()-start;}
    } timer;
#endif
    // Fixed bounds: the file table's own directory depth and 255-byte names.
    struct Component { std::uint16_t start, size; };
    std::array<Component, 64> components{};
    std::size_t length = 0;
    while (length <= 1023 && path[length]) ++length;
    if (!length || length > 1023) return DiscFileStatus::invalidPath;
    unsigned count = 0;
    for (std::size_t cursor = path[0] == '/' ? 1 : 0; cursor < length;) {
        const auto start = cursor;
        while (cursor < length && path[cursor] != '/') {
            const auto c = static_cast<unsigned char>(path[cursor]);
            if (c == '\\' || c < 0x20 || c == 0x7f) return DiscFileStatus::invalidPath;
            ++cursor;
        }
        const auto bytes = cursor - start;
        if (!bytes || bytes > 255 || count == components.size() ||
            (bytes == 1 && path[start] == '.') ||
            (bytes == 2 && path[start] == '.' && path[start + 1] == '.')) return DiscFileStatus::invalidPath;
        components[count++] = {static_cast<std::uint16_t>(start), static_cast<std::uint16_t>(bytes)};
        if (cursor < length && ++cursor == length) return DiscFileStatus::invalidPath;
    }
    if (!count) return length == 1 && path[0] == '/' ? DiscFileStatus::ready : DiscFileStatus::invalidPath;
    const auto* entries = table.data();
    const auto* strings = entries + entryCount * 12;
    std::uint32_t first = 1, end = entryCount;
    for (unsigned component = 0; component < count; ++component) {
        const auto& part = components[component];
        std::uint32_t found = 0, foundEnd = 0;
        bool foundDirectory = false;
        for (auto index = first; index < end;) {
            const auto* entry = entries + index * 12;
            const auto nameAndType = be32(entry);
            const bool type = (nameAndType >> 24) != 0;
            const auto next = type ? be32(entry + 8) : index + 1;
            const auto* basename = strings + (nameAndType & 0xffffff);
            unsigned i = 0;
            while (i < part.size && fold(basename[i]) == fold(static_cast<unsigned char>(path[part.start+i]))) ++i;
            const bool match = i == part.size && basename[i] == 0;
            if (match) {
                // A case-insensitive duplicate is ambiguous; never choose one
                // based on on-disc order and accidentally load another resource.
                if (found) return DiscFileStatus::malformed;
                found = index; foundEnd = next; foundDirectory = type != 0;
            }
            index = next;
        }
        if (!found) return DiscFileStatus::notFound;
        if (component + 1 == count) { output = found; return DiscFileStatus::ready; }
        if (!foundDirectory) return DiscFileStatus::notFound;
        first = found + 1; end = foundEnd;
    }
    return DiscFileStatus::notFound;
}
DiscFileStatus Disc::findFile(const char* path, DiscFile& output) const {
    output = {};
    // The root is a directory, whatever its path is asked for.
    if (entryCount && path && path[0] == '/' && !path[1]) return DiscFileStatus::invalidPath;
    std::uint32_t index = 0;
    const auto result = findEntry(path, index);
    return result == DiscFileStatus::ready ? openFile(index, output) : result;
}
DiscFileStatus Disc::findDirectory(const char* path, DiscDirectory& output) const {
    output = {};
    std::uint32_t index = 0;
    const auto result = findEntry(path, index);
    return result == DiscFileStatus::ready ? openDirectory(index, output) : result;
}
DiscFileStatus Disc::openDirectory(std::uint32_t index, DiscDirectory& output) const {
    output = {};
    if (!entryCount) return DiscFileStatus::notReady;
    if (index >= entryCount) return DiscFileStatus::notFound;
    const auto row = rowAt(table, index);
    if (!row.directory) return DiscFileStatus::notFound;
    output.index = index; output.cursor = index + 1; output.end = row.extent;
    return DiscFileStatus::ready;
}
bool Disc::directoryValid(const DiscDirectory& input) const {
    return input.index < input.cursor && input.cursor <= input.end && input.end <= entryCount;
}
bool Disc::rewindDirectory(DiscDirectory& input) const {
    if (!directoryValid(input)) return false;
    input.cursor = input.index + 1; return true;
}
DiscFileStatus Disc::readDirectory(DiscDirectory& input, DiscDirectoryEntry& output) const {
    output = {};
    if (!directoryValid(input)) return DiscFileStatus::notReady;
    if (input.cursor == input.end) return DiscFileStatus::notFound;
    const auto row = rowAt(table, input.cursor);
    if (row.directory && (row.value != input.index || row.extent > input.end)) return DiscFileStatus::malformed;
    output.index = input.cursor; output.directory = row.directory;
    const auto* name = table.data() + std::size_t(entryCount) * 12 + row.name;
    std::memcpy(output.name.data(), name, std::strlen(reinterpret_cast<const char*>(name)));
    input.cursor = row.directory ? row.extent : input.cursor + 1;
    return DiscFileStatus::ready;
}
bool Disc::fill(void* disc, std::uint32_t file, std::uint32_t offset, void* output, std::size_t size) {
    auto& self = *static_cast<Disc*>(disc);
    self.sourceReadOperations.fetch_add(1, std::memory_order_relaxed);
#if defined(__3DS__)
    const auto start = svcGetSystemTick();
#endif
    data::ReadCost cost{};
    // Wave banks are stored verbatim. A bad sector can otherwise be
    // accepted as ADPCM and replayed on every use of a sound in this area.
    // The validated FST maps the file number to its own entry.
    if (file < self.entryCount) {
        const auto row = rowAt(self.table,file);
        const auto* name = self.table.data()+std::size_t(self.entryCount)*12+row.name;
        const auto n = std::strlen(reinterpret_cast<const char*>(name));
        cost.verifyBank = n>3 && name[n-3]=='.' && fold(name[n-2])==fold('a') && fold(name[n-1])==fold('w');
    }
    const auto elsewhere = discReadElsewhere.load(std::memory_order_acquire);
    const auto [there, right] = elsewhere ? elsewhere(file, offset, output, size, cost) : DiscReadElsewhere{};
    const bool ok = there ? right : data::read(file, offset, output, size, cost);
#if defined(__3DS__)
    noteDiscRead(svcGetSystemTick() - start, size);
    unpackTicks[there || svcGetProcessorID() ? 2 : threadGetCurrent() ? 1 : 0].fetch_add(cost.unpack, std::memory_order_relaxed);
#endif
    self.recordStatus(ok ? DiscStatus::ready : data::damagedBlock(file) != data::none ? DiscStatus::malformed : DiscStatus::ioError);
    return ok;
}
bool Disc::readFile(const DiscFile& input, std::uint64_t offset, void* output, std::size_t size) {
    if (!input.index || input.index >= entryCount || offset > input.bytes || size > input.bytes - offset) return false;
    return readAhead.read(input.index, std::uint32_t(offset), output, size, input.bytes, data::alignmentOf(input.index), fill, this, data::away);
}
}
