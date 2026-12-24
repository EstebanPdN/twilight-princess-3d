#pragma once
#include "data_file.hpp"
#include "disc_read_ahead.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <span>

namespace dusk::native {
using DiscStatus = data::Status;
enum class DiscFileStatus { ready, notFound, notReady, invalidPath, ioError, malformed };
// A file of the disc: its row in the disc's file table, which is also its
// entry in data.twilight.
class DiscFile {
    friend class Disc;
    std::uint32_t bytes = 0, index = 0;
public:
    std::uint32_t size() const { return bytes; }
    std::uint32_t entryIndex() const { return index; }
};
class DiscDirectory {
    friend class Disc;
    std::uint32_t index = 0, cursor = 0, end = 0;
public:
    std::uint32_t entryIndex() const { return index; }
    std::uint32_t location() const { return cursor; }
    std::uint32_t next() const { return end; }
};
struct DiscDirectoryEntry {
    std::uint32_t index = 0;
    bool directory = false;
    std::array<char, 256> name{};
};
// Another thread that reads for the one that asks (disc_reader.cpp): whether it
// did, and data::read's answer then. Until it is set each thread reads by itself.
struct DiscReadElsewhere { bool done, right; };
inline std::atomic<DiscReadElsewhere (*)(std::uint32_t file, std::uint32_t offset, void* output, std::size_t size, data::ReadCost&)> discReadElsewhere{};
void startDiscReader(); // helpers/disc_read.h
#if defined(DUSK_GAME_DIAGNOSTICS)
inline bool discReaderUsed = true; // disc-reader.txt, before the game's threads start (game_startup.cpp).
#endif
// The disc's files by their own names, out of data.twilight. Archives come
// without their Yaz0 layer: a file's size is the size of what it holds.
// Any thread may look up and read; open() comes before all of them.
class Disc {
    friend class DvdProvider;
    std::span<const unsigned char> table;
    std::uint32_t entryCount = 0;
    std::atomic<std::uint32_t> sourceReadOperations{};
    std::atomic<DiscStatus> status{DiscStatus::missing};
    void (*stateObserver)(DiscStatus) = nullptr; // set before the first read by another thread
    void recordStatus(DiscStatus);
    bool validate();
    DiscFileStatus findEntry(const char* path, std::uint32_t& index) const;
    DiscReadAhead readAhead;
    static bool fill(void* disc, std::uint32_t file, std::uint32_t offset, void* output, std::size_t size);
public:
    Disc() = default;
    Disc(const Disc&) = delete;
    Disc& operator=(const Disc&) = delete;
    // Opens data.twilight if nothing has yet.
    DiscStatus open(const char* path = data::path);
    // After a read that failed for good: malformed when the file is damaged
    // there, otherwise ioError. ready again after one that works.
    DiscStatus currentStatus() const { return status.load(std::memory_order_acquire); }
    // Called with the status after every read, by the thread that made it.
    void observeState(void (*observer)(DiscStatus));
    // ASCII case-insensitive. An initial '/' is optional; empty components,
    // '.', '..', backslashes and paths >1023 bytes are refused.
    DiscFileStatus findFile(const char* path, DiscFile& output) const;
    DiscFileStatus openFile(std::uint32_t entryIndex, DiscFile& output) const;
    // Directory iteration returns immediate children and skips their subtrees;
    // notFound means the end of the directory.
    DiscFileStatus findDirectory(const char* path, DiscDirectory& output) const;
    DiscFileStatus openDirectory(std::uint32_t entryIndex, DiscDirectory& output) const;
    DiscFileStatus readDirectory(DiscDirectory& input, DiscDirectoryEntry& output) const;
    bool directoryValid(const DiscDirectory& input) const;
    bool rewindDirectory(DiscDirectory& input) const;
    bool readFile(const DiscFile& input, std::uint64_t offset, void* output, std::size_t size);
    // Before the first read: small reads are served from windows in `storage`,
    // which must outlive them.
    bool configureReadAhead(unsigned char* storage, std::size_t bytes, unsigned windows, std::size_t window,
                            std::size_t first) { return readAhead.configure(storage, bytes, windows, window, first); }
    const DiscReadAhead& readAheadState() const { return readAhead; }
    // Requests this Disc made of data.twilight (log only).
    std::uint32_t sourceReads() const { return sourceReadOperations.load(std::memory_order_relaxed); }
};
// The damaged block of data.twilight that a read of the game waits for, or
// data::none (disc_wait.cpp).
std::uint32_t discDamage();
#if defined(__3DS__)
// Disc reads since the last call, game thread against loader threads, as one
// log line (gpu_sync_ctru.cpp, with the GPU completes report), then the SD
// file reads underneath (every FSFILE_Read, any file) by size, then the
// provider's readers (reportDiscReaders, dvd_provider.cpp).
void reportDiscReads(unsigned pictures);
void reportDiscReaders(unsigned pictures);
#endif
}
