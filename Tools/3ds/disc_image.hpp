#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <memory>

namespace dusk::native {
enum class DiscImageStatus { ready, missing, ioError, unsupported, malformed, noMemory };
const char* discImageStatusText(DiscImageStatus status);
enum class DiscImageFileStatus { ready, notFound, notReady, invalidPath, ioError, malformed };
class DiscImage;
class DiscImageFile {
    friend class DiscImage;
    const DiscImage* owner = nullptr;
    std::uint64_t generation = 0;
    std::uint32_t offset = 0, bytes = 0, index = 0;
public:
    std::uint32_t size() const { return bytes; }
    std::uint32_t entryIndex() const { return index; }
    std::uint32_t discOffset() const { return offset; }
};
class DiscImageDirectory {
    friend class DiscImage;
    const DiscImage* owner = nullptr;
    std::uint64_t generation = 0;
    std::uint32_t index = 0, cursor = 0, end = 0;
public:
    std::uint32_t entryIndex() const { return index; }
    std::uint32_t location() const { return cursor; }
    std::uint32_t next() const { return end; }
};
struct DiscImageDirectoryEntry {
    std::uint32_t index = 0;
    bool directory = false;
    std::array<char, 256> name{};
};
// The player's GameCube disc image (USA or Europe, revision 0), or a bundle of
// the port's older versions (zelda.twilight), for the tools that convert it on
// the Mac. The game itself reads data.twilight (runtime/disc.hpp).
class DiscImage {
    std::FILE* file = nullptr;
    std::uint64_t length = 0, physicalLength = 0;
    struct BundleRange { std::uint64_t logical, physical, bytes; };
    static_assert(sizeof(BundleRange) == 24);
    std::unique_ptr<BundleRange[]> bundleRanges;
    std::uint32_t bundleCount = 0;
    bool mapped(std::uint64_t offset, std::uint64_t size) const;
    bool readPhysical(std::uint64_t offset, void* output, std::size_t size);
    DiscImageStatus loadBundle();
    std::uint64_t generation = 0;
    std::uint32_t fstOffset = 0, fstBytes = 0, entryCount = 0;
    std::unique_ptr<unsigned char[]> fstCache;
    std::uint64_t sourceReadOperations = 0;
    bool validated = false;
    DiscImageStatus status = DiscImageStatus::missing;
    DiscImageStatus recordStatus(DiscImageStatus);
    bool readBytes(std::uint64_t offset, void* output, std::size_t size);
    bool readFst(std::uint64_t offset, void* output, std::size_t size) const;
    DiscImageStatus validate();
    struct Entry {
        bool directory = false;
        std::uint32_t value = 0, extent = 0;
        std::array<unsigned char, 256> name{};
    };
    DiscImageFileStatus readEntry(std::uint32_t index, Entry& output);
    DiscImageFileStatus findEntry(const char* path, std::uint32_t& index) const;
public:
    DiscImage() = default;
    DiscImage(const DiscImage&) = delete;
    DiscImage& operator=(const DiscImage&) = delete;
    ~DiscImage();
    DiscImageStatus open(const char* path);
    DiscImageStatus currentStatus() const { return status; }
    // Raw reads are admitted only after successful whole-FST validation.
    bool read(std::uint64_t offset, void* output, std::size_t size);
    // ASCII case-insensitive, matching Aurora/DVD. An initial '/' is optional;
    // empty components, '.', '..', backslashes and paths >1023 bytes are refused.
    DiscImageFileStatus findFile(const char* path, DiscImageFile& output);
    DiscImageFileStatus openFile(std::uint32_t entryIndex, DiscImageFile& output);
    // Directory iteration returns immediate children and skips their subtrees.
    // Each handle belongs to one DiscImage generation; notFound means end of directory.
    DiscImageFileStatus findDirectory(const char* path, DiscImageDirectory& output);
    DiscImageFileStatus openDirectory(std::uint32_t entryIndex, DiscImageDirectory& output);
    DiscImageFileStatus readDirectory(DiscImageDirectory& input, DiscImageDirectoryEntry& output);
    bool directoryValid(const DiscImageDirectory& input) const;
    bool rewindDirectory(DiscImageDirectory& input);
    // No FST scanning/allocation. Handles are invalid after any open() attempt
    // and may only be used with the same live DiscImage that created them.
    bool readFile(const DiscImageFile& input, std::uint64_t offset, void* output, std::size_t size);
    std::uint64_t size() const { return length; }
    std::size_t fstCacheSize() const { return validated ? fstBytes : 0; }
    std::uint64_t sourceReads() const { return sourceReadOperations; }
    // Exact requested persistent index bytes, excludes allocator/FILE overhead.
    std::size_t bundleIndexBytes() const { return std::size_t(bundleCount) * sizeof(BundleRange); }
    bool isBundle() const { return bundleCount != 0; }
};
}
