#pragma once
// Disc images (2D panes, effects, particles) the console does not convert:
// the Mac converts them once (Tools/3ds/image_bank_build.cpp, with the old
// GX texture decoder) into images.dni, a bank of data.twilight, and the image
// cache copies the stored PICA texels. Images of the formats the game also makes at
// run time are packed on the console instead (image_pack.hpp): packing them
// costs less than one SD read.
//
// A stored image is found by its content: the same key the texture section
// of zelda.twilight uses (runtime/pretexture_store.hpp), computed here
// without the GX decoder. Images are stored grouped by the disc file they
// come from, in chunks of at most `windowBytes`: the first image a screen
// needs reads its whole chunk once, the screen's other images are then
// copied from memory. Format: native/IMAGE_BANK_FORMAT.md.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace dusk::pica::imagebank {
// PICA storage of a stored or packed image (values of the old decoder's
// NativeTextureFormat, so the bank and the packers agree with it). l8 is the
// console's own: an I8 image's one channel, never in the bank.
enum class Stored : std::uint8_t { rgba8 = 0, la8 = 1, la4 = 2, rgb565 = 3, rgba5551 = 4, l8 = 5 };
constexpr unsigned bytesPerTexel(Stored s) {
    return s == Stored::rgba8 ? 4 : s == Stored::la4 || s == Stored::l8 ? 1 : 2;
}
// The authored image a header describes (header-relative view: header,
// then the texels and palette at the header's offsets). Validated exactly
// like the old decoder's inspection: an image it refused is refused here.
struct Shape {
    std::uint16_t width{}, height{}, paletteEntries{};
    std::uint8_t gxFormat{}, mipCount{}, paletteFormat{};
    std::uint32_t dataOffset{}, sourceBytes{}, paletteOffset{};
};
bool shapeOf(std::span<const std::uint8_t> bti, Shape&);
// GX bytes of one level, and of a whole chain.
std::size_t levelBytes(unsigned gxFormat, unsigned width, unsigned height);
// Storage of a chain: each level padded to a power of two (at least 8).
std::size_t storedBytes(Stored, unsigned width, unsigned height, unsigned mips);
unsigned paddedExtent(unsigned);

struct Key {
    std::uint64_t imageHash{};      // all GX levels, as authored
    std::uint32_t paletteHash{};    // 0 when not indexed
    std::uint32_t sourceBytes{};
    std::uint16_t width{}, height{}, paletteEntries{};
    std::uint8_t gxFormat{}, mipCount{}, paletteFormat{};
    bool operator==(const Key&) const = default;
};
// texels: the shape's GX levels; palette: its entries (2 bytes each), empty
// when not indexed. One pass over the bytes (four 32-bit lanes).
Key keyOf(const Shape&, std::span<const std::uint8_t> texels, std::span<const std::uint8_t> palette);
std::uint64_t imageHash(std::span<const std::uint8_t>);
std::uint32_t paletteHash(std::span<const std::uint8_t>);
std::uint32_t crc32(std::uint32_t crc, const void*, std::size_t);

struct Record {
    Key key;
    Stored stored{};
    std::uint16_t chunk{};
    std::uint32_t offset{}, bytes{}; // inside the chunk
};
struct Statistics {
    unsigned long found{}, missing{}, fetched{}, fromWindow{}, chunkReads{}, directReads{}, failedReads{};
    std::uint64_t bytesRead{}, readMicroseconds{};
    // Reader thread (3DS): uses that waited for a chunk in flight, and the
    // time its reads took outside the picture.
    unsigned long deferred{};
    std::uint64_t readerMicroseconds{};
};

// ---- File layout (little endian), shared with the Mac converter. ----
// [header 64][records 40*n][chunks 16*c][pad to 64][chunk data, each 64-aligned]
// Header: magic "DUSKIM01", u32 version, u32 header bytes (64), u32 records,
// u32 record bytes (40), u32 chunks, u32 chunk bytes (16), u32 window bytes,
// u32 0, u64 data offset, u64 file bytes, u32 index CRC-32 (records and chunks),
// u32 header CRC-32 (with this field zero, at 60).
// Record: u64 imageHash, u32 paletteHash, u32 sourceBytes, u16 width,
// u16 height, u16 paletteEntries, u8 gxFormat, u8 mipCount, u8 paletteFormat,
// u8 stored format, u16 chunk, u32 offset in the chunk, u32 bytes, u32 CRC-32
// of the bytes. Sorted by the key fields in that order; keys unique.
// Chunk: u64 file offset (64-aligned), u32 bytes, u32 CRC-32 of the bytes.
inline constexpr char magic[8] = {'D', 'U', 'S', 'K', 'I', 'M', '0', '1'};
inline constexpr std::uint32_t version = 1;
inline constexpr std::size_t headerBytes = 64, recordBytes = 40, chunkBytes = 16;
inline constexpr std::uint32_t maxWindowBytes = 1u << 20, maxRecords = 1u << 18;
inline constexpr const char* fileName = "images.dni";

// Where the bank's bytes come from: an entry of data.twilight in the game, a
// file or memory in the tests. read: bytes [offset, offset + count) into out,
// from any thread. damaged: after a read that failed, whether the bytes are wrong
// on the card, so that asking again does not help (null: never).
struct Source {
    bool (*read)(void* context, std::uint32_t offset, void* out, std::size_t count){};
    void* context{};
    std::uint32_t bytes{};
    bool (*damaged)(void* context){};
};
#if !defined(__3DS__)
// In a host test the reader thread reads when the test says so, and time passes.
struct TestReader { bool on{}; std::uint64_t later{}; unsigned asked{}; void turn(); };
inline TestReader testReader;
#endif

class Bank {
public:
    enum class Status : std::uint8_t { ready, missing, malformed, version, ioError, noMemory };
    Bank() = default;
    Bank(const Bank&) = delete;
    Bank& operator=(const Bank&) = delete;
    ~Bank();
    // Reads the header and the whole index (two reads).
    Status open(const Source&);
    void close();
    bool ready() const { return source.read != nullptr; }
    std::uint32_t recordCount() const { return records; }
    std::uint32_t chunkCount() const { return chunks; }
    bool find(const Key&, Record&) const;
    // The record's bytes into `out` (record.bytes long): from the chunk held
    // in memory, else its whole chunk is read first (a chunk larger than the
    // window is read only for this image). Owner thread only.
    bool fetch(const Record&, std::uint8_t* out);
    // Before fetch, on the console: false while a reader thread brings the
    // record's chunk into memory (a 208 KB chunk read
    // took ~41 ms inside the picture that first drew a 2D pane). The caller
    // leaves the image out of this picture and asks again, also while the card
    // does not answer. True when fetch copies from memory, refuses a chunk that
    // is damaged, or reads in the picture as before (no reader,
    // sdmc:/3ds/zeldatp/image-read-sync.txt, a chunk over the window). Owner
    // thread only.
    bool prefetch(const Record&);
    const Statistics& statistics() const { return stats; }
    // The chunk the last read brought in (logging), or -1.
    long windowChunk() const { return window ? long(held) : -1; }
    static const char* statusText(Status);
private:
    Source source{};
    std::unique_ptr<std::uint8_t[]> index, window, spare;
    std::uint32_t records{}, chunks{}, windowSize{}, held{~0u};
    std::uint32_t damaged{~0u};  // the chunk the reader last found damaged, and when
    std::uint64_t damagedAt{};
    Statistics stats{};
    Status load();
    bool readAt(std::uint64_t offset, void* out, std::size_t bytes);
    bool startReader();
    void recordAt(std::uint32_t, Record&) const;
    void chunkAt(std::uint32_t, std::uint64_t& offset, std::uint32_t& bytes) const;
};
}
