#pragma once
// data.twilight, the one file the game reads from the SD card: the disc's
// files, the models ready for the PICA, and the image, look, cloud and grass
// banks. Tools/3ds/data_twilight.py makes it; DATA_FILE_FORMAT.md is its layout.
//
// The index is read once and stays in memory; its records are the file's own
// bytes. A read names an entry and has no position to share, so any thread
// reads any entry without a lock. Measured on the New 3DS (one
// contiguous file): 2.0 ms a request plus 88 ns a byte wherever it starts, and
// 2.5 ms more when it does not start on a sector. LZ4 gives back 120 to 138 MB
// a second, so a large model is ready in half the time of its plain bytes.
#include <array>
#if !defined(__3DS__)
#include <atomic>
#endif
#include <cstddef>
#include <cstdint>
#include <span>

namespace dusk::native::data {
inline constexpr char path[] = "sdmc:/3ds/zeldatp/data.twilight";
inline constexpr std::uint32_t fileVersion = 2; // a file with another number is refused
inline constexpr std::uint32_t blockBytes = 128u << 10; // decoded bytes of every block but an entry's last
inline constexpr std::uint32_t sectorBytes = 512;
inline constexpr std::uint32_t none = ~std::uint32_t{};

enum class Status : std::uint8_t { ready, missing, ioError, unsupported, malformed, noMemory };
// What the player and the log are told, in lines of 40 columns. `malformed`
// names damagedBlock(), `unsupported` both versions. For one thread at a time.
const char* statusText(Status);
// "data.twilight <has> version <found>,", what this game reads, and which of
// the two is the old one.
const char* versionText(const char* has, std::uint32_t found, std::uint32_t wanted);

// One stored thing. blocks: its first row of the block table, or `none` when
// the bytes are stored as they are; sums() then has one for each blockBytes.
struct Entry { std::uint32_t offset, raw, stored, blocks; };
// One block: stored bytes (`kept` set: not compressed) and their sum.
struct Block {
    std::uint32_t size, sum;
    static constexpr std::uint32_t kept = 1u << 31;
    std::uint32_t stored() const { return size & ~kept; }
};
// A model file of the disc as the renderer knows it: the SHA-256 of its bytes
// (or of its bytes and its stage's images) and their count. entry: the part of
// the ready model the CPU keeps; entry + 1, stored right after it: the part
// the GPU reads. `none`: the disc has the model but no ready one exists.
struct Model { std::array<std::uint8_t, 32> sha256; std::uint32_t bytes, entry; };
// A model that takes images from its stage: `result` replaces `model` when the
// stage archive is the disc file `stage`.
struct Variant { std::uint32_t model, stage, result; };
struct Name { std::array<char, 24> text; std::uint32_t entry; };
static_assert(sizeof(Entry) == 16 && sizeof(Block) == 8 && sizeof(Model) == 40 && sizeof(Variant) == 12 && sizeof(Name) == 28);

// The first sector. The tables lie in the index, in this order, each `offset`
// from the index's start.
struct Header {
    std::array<char, 8> magic;
    std::uint32_t version, modelVersion, fileBytes, indexOffset, indexBytes, indexSum, blockSize, reserved;
    struct Table { std::uint32_t offset, count; } entries, blocks, disc, models, variants, names;
    std::array<unsigned char, 32> discHeader;
    Table sums;
    std::array<unsigned char, 380> zero;
    std::uint32_t sum; // of the 508 bytes before it
};
static_assert(sizeof(Header) == sectorBytes);
inline constexpr std::array<char, 8> magic{'D', 'U', 'S', 'K', 'D', 'A', 'T', 'A'};

// The sum of a block, the index and the header: two running sums of the 32-bit
// words, the last one filled with zeros. 1.1 to 1.5 ns a byte on the console,
// against 14.7 for the packs' old CRC-32.
std::uint32_t sumOf(const void* bytes, std::size_t count);

// Opens the file and reads its index. Once, before any other thread reads.
// When it is not there or cannot be read but copyName() can, that one becomes it.
Status open(const char* file = path);
bool ready();
// The layout of the models inside (native/cooked_model.hpp).
std::uint32_t modelVersion();

std::span<const Entry> entries();
std::span<const Model> models();
std::span<const Variant> variants();
// The disc's file table with its own names and order. A file's length is its
// decoded length and its offset field is its entry number here.
std::span<const unsigned char> discTable();
std::span<const unsigned char> discHeader(); // the disc's first 32 bytes
// Of what is stored as it is, entry by entry. read() looks at them only within ten
// seconds of an error of the card: music and film play as they come.
std::span<const std::uint32_t> sums();
std::uint32_t find(const char* name);        // entry of a named bank, or `none`

// Entry `entry`, bytes [offset, offset + bytes), into `out`. Blocks until they
// are there. False: a card error, a damaged block or a range past the end;
// `out` may then hold part of the bytes.
bool read(std::uint32_t entry, std::uint32_t offset, void* out, std::size_t bytes);
// The same, and what it took is added to `cost`: waiting for the card and
// unpacking (system ticks; 0 on the host), its requests and what they brought.
struct ReadCost {
    std::uint64_t card, unpack;
    std::uint32_t requests, bytes;
    // For uncompressed banks read into audio memory. Follows this request
    // to the reader thread, never changes the policy for other readers.
    bool verifyBank = false;
};
bool read(std::uint32_t entry, std::uint32_t offset, void* out, std::size_t bytes, ReadCost& cost);
// Why the last read failed, for the message that says so: ioError (the card gave
// no answer), malformed (damagedBlock) or noMemory (128 KiB, to unpack a block of
// which only a part is wanted). `ready` after one that went well.
Status failure();
// The card does not even open the file again: it is out, not ready yet, or has
// another data.twilight now. Each read then fails after a third of a second, and
// says nothing about its bytes.
bool away();
// The last block, by its row, that the card gave twice without its sum: the
// file is damaged there, and waiting for the card does not help, another copy
// does. `none`: no such block, or it has been read right since. The rows of
// sums() count on behind those of the blocks.
std::uint32_t damagedBlock();
// After a read of this entry that failed: that block, if it is one of the
// entry's, or `none`: the card gave no answer.
std::uint32_t damagedBlock(std::uint32_t entry);
// What one read of an entry should start on: a request that starts inside a
// sector costs one more, and a block is only ever decoded from its start.
std::uint32_t alignmentOf(std::uint32_t entry);

// A model of the disc carries its number in models(): the file's maker writes
// "DLID", the number (big-endian, like the rest of the header) and the first
// 4 bytes of the SHA-256 over twelve header bytes that nothing reads. They are
// the same on the whole disc: "SVR3" and eight 0xff.
inline constexpr std::size_t tagAt = 0x10, tagBytes = 12;
// The number in a model's tag. `none`: no tag, or not one of this file for
// these bytes.
std::uint32_t taggedModel(std::span<const std::byte> model);
std::uint32_t numberOf(const std::array<std::uint8_t, 32>& sha256); // or `none`
// The number of what `model` becomes with the images of the stage archive that
// is the disc file `stage`, or `none`.
std::uint32_t variantOf(std::uint32_t model, std::uint32_t stage);

// A ready model, by the identity the renderer keeps for it.
struct ModelParts { std::uint32_t entry, cpuBytes, gpuBytes; };
bool findModel(const std::array<std::uint8_t, 32>& sha256, ModelParts&);
// Both parts of a model, whole, in one pass over the card: `cpu` receives
// cpuBytes and `gpu` gpuBytes. Any thread; `gpu` may be linear memory. The
// caller publishes `gpu` to the GPU.
bool readModel(const ModelParts&, void* cpu, void* gpu);
bool readModel(const ModelParts&, void* cpu, void* gpu, ReadCost& cost);

// The file as it lies on the card (data_contiguous.cpp), before another thread
// reads. Its copy is made beside it under copyName(), and its header, whose sum
// tells one file from another, is the last thing written there.
using Path = std::array<char, 256>;
const char* openPath();
Path copyName(const char* file);
const Header& fileHeader();
bool readRaw(std::uint32_t offset, void* out, std::uint32_t bytes);
// Nothing deletes or renames an open file. Its index stays: the file that is
// opened after it has the same bytes.
void letGo();
bool openAgain(const char* file);
// Whether read() goes by the sums of music and film too, as after an error.
void checkAll(bool on = true);

#if !defined(__3DS__)
void close(); // host tests open several files
// Their card, and what the log says of it.
struct TestCard {
    std::atomic<bool> out{};
    std::atomic<int> files{}, dead{}, held{}; // opened so far, until it was last taken out, and open now
    std::atomic<std::uint64_t> seconds{};
    std::atomic<unsigned> lines{}, requests{}, others{}; // others: lines about another file
    std::atomic<unsigned> damaged{}, damagedAt{}, damagedBytes{}; // lines, and what the last one said
    std::atomic<unsigned> spoil{}; // requests to come that get a wrong byte
    std::atomic<bool> full{};      // no memory for a block; noRoom: lines that said so
    std::atomic<unsigned> noRoom{};
    std::atomic<void (*)()> asked{}; // called at every request, by the thread that makes it
    void take() { dead = files.load(); out = true; }
};
inline TestCard testCard;
#endif
}
