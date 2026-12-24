#include "image_bank.hpp"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstring>
#include <limits>
#include <new>
#if defined(__3DS__)
#include <3ds.h>
#else
#include <chrono>
#endif

namespace dusk::pica::imagebank {
namespace {
using u8 = std::uint8_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;
static_assert(std::endian::native == std::endian::little, "image bank records are little endian");
unsigned be16(const u8* p) { return (unsigned(p[0]) << 8) | p[1]; }
u32 be32(const u8* p) { return (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3]; }
u32 le16(const u8* p) { return u32(p[0]) | (u32(p[1]) << 8); }
u32 le32(const u8* p) { return le16(p) | (le16(p + 2) << 16); }
u64 le64(const u8* p) { return u64(le32(p)) | (u64(le32(p + 4)) << 32); }
constexpr u32 P1 = 2654435761u, P2 = 2246822519u, P3 = 3266489917u, P4 = 668265263u, P5 = 374761393u;
inline u32 rotl(u32 x, int r) { return (x << r) | (x >> (32 - r)); }
inline u32 load32(const u8* p) { u32 v; std::memcpy(&v, p, 4); return v; }
inline u32 avalanche(u32 h) { h ^= h >> 15; h *= P2; h ^= h >> 13; h *= P3; h ^= h >> 16; return h; }
// GX block of a format: width, height, bytes.
bool blockOf(unsigned format, unsigned& bw, unsigned& bh, unsigned& bytes) {
    bw = 8; bh = 8; bytes = 32;
    switch (format) {
    case 0: case 8: case 14: return true;          // I4, C4, CMPR
    case 1: case 2: case 9: bh = 4; return true;   // I8, IA4, C8
    case 3: case 4: case 5: case 10: bw = bh = 4; return true; // IA8, RGB565, RGB5A3, C14X2
    case 6: bw = bh = 4; bytes = 64; return true;  // RGBA8
    }
    return false;
}
u64 microseconds() {
#if defined(__3DS__)
    return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000u);
#else
    return testReader.later + u64(std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
#endif
}
auto tupleOf(const Key& k) {
    return std::array<u64, 4>{k.imageHash, (u64(k.paletteHash) << 32) | k.sourceBytes,
                              (u64(k.width) << 32) | (u64(k.height) << 16) | k.paletteEntries,
                              (u64(k.gxFormat) << 16) | (u64(k.mipCount) << 8) | k.paletteFormat};
}
}

unsigned paddedExtent(unsigned n) { unsigned p = 8; while (p < n) p *= 2; return p; }
std::size_t levelBytes(unsigned format, unsigned w, unsigned h) {
    unsigned bw, bh, bytes;
    if (!blockOf(format, bw, bh, bytes)) return 0;
    return std::size_t((w + bw - 1) / bw) * ((h + bh - 1) / bh) * bytes;
}
std::size_t storedBytes(Stored s, unsigned w, unsigned h, unsigned mips) {
    std::size_t total = 0;
    for (unsigned level = 0; level < mips; ++level) {
        total += std::size_t(paddedExtent(w)) * paddedExtent(h) * bytesPerTexel(s);
        w = std::max(1u, w / 2); h = std::max(1u, h / 2);
    }
    return total;
}
// texture_gx.cpp inspectNativeTexture, without the plan it makes.
bool shapeOf(std::span<const std::uint8_t> b, Shape& out) {
    out = {};
    if (b.size() < 32 || !b[24] || b[24] > 8) return false;
    const unsigned format = b[0];
    const bool indexed = format == 8 || format == 9 || format == 10;
    const unsigned colors = be16(b.data() + 10);
    const std::size_t palette = be32(b.data() + 12);
    if (indexed) {
        const unsigned limit = format == 8 ? 16 : format == 9 ? 256 : 16384;
        if (b[8] != 1 || b[9] > 2 || !colors || colors > limit || palette < 32 || palette > b.size() ||
            std::size_t(colors) * 2 > b.size() - palette) return false;
    } else if (b[8] || colors) return false;
    const unsigned w = be16(b.data() + 2), h = be16(b.data() + 4);
    const std::size_t offset = be32(b.data() + 28);
    if (!w || !h || w > 1024 || h > 1024 || offset < 32 || offset > b.size()) return false;
    unsigned bw, bh, blockBytes;
    if (!blockOf(format, bw, bh, blockBytes) || format == 7 || format == 11 || format == 12 || format == 13) return false;
    const unsigned mips = b[24];
    if (mips > 1 && (w != paddedExtent(w) || h != paddedExtent(h) || (w >> (mips - 1)) < 8 || (h >> (mips - 1)) < 8))
        return false;
    std::size_t bytes = 0;
    for (unsigned level = 0; level < mips; ++level)
        bytes += levelBytes(format, std::max(1u, w >> level), std::max(1u, h >> level));
    if (bytes > b.size() - offset) return false;
    if (indexed && offset < palette + std::size_t(colors) * 2 && palette < offset + bytes) return false;
    out.width = std::uint16_t(w); out.height = std::uint16_t(h);
    out.gxFormat = u8(format); out.mipCount = u8(mips);
    out.dataOffset = u32(offset); out.sourceBytes = u32(bytes);
    if (indexed) { out.paletteOffset = u32(palette); out.paletteEntries = std::uint16_t(colors); out.paletteFormat = b[9]; }
    return true;
}

// pretexture_store.cpp pretextureImageHash: four xxHash32 lanes over 16-byte
// stripes, two finalizations of the lane state give the 64-bit result.
std::uint64_t imageHash(std::span<const std::uint8_t> bytes) {
    const u8* p = bytes.data();
    const std::size_t n = bytes.size();
    u32 v1 = P1 + P2, v2 = P2, v3 = 0, v4 = 0u - P1;
    std::size_t i = 0;
    for (; i + 16 <= n; i += 16) {
        v1 = rotl(v1 + load32(p + i) * P2, 13) * P1;
        v2 = rotl(v2 + load32(p + i + 4) * P2, 13) * P1;
        v3 = rotl(v3 + load32(p + i + 8) * P2, 13) * P1;
        v4 = rotl(v4 + load32(p + i + 12) * P2, 13) * P1;
    }
    u32 h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18) + u32(n);
    u32 g = rotl(v1 ^ v3, 5) * P3 + rotl(v2 ^ v4, 11) * P5 + (v1 + v2 + v3 + v4) + (u32(n) * P4);
    for (; i + 4 <= n; i += 4) {
        h = rotl(h + load32(p + i) * P3, 17) * P4;
        g = rotl(g ^ (load32(p + i) * P5), 13) * P1;
    }
    for (; i < n; ++i) {
        h = rotl(h + p[i] * P5, 11) * P1;
        g = rotl(g + p[i] * P2, 7) * P3;
    }
    return (u64(avalanche(h)) << 32) | avalanche(g ^ (h >> 7));
}
std::uint32_t paletteHash(std::span<const std::uint8_t> bytes) {
    return bytes.empty() ? 0 : u32(imageHash(bytes)) | 1u;
}
Key keyOf(const Shape& s, std::span<const std::uint8_t> texels, std::span<const std::uint8_t> palette) {
    Key k;
    k.imageHash = imageHash(texels);
    k.paletteHash = s.paletteEntries ? paletteHash(palette) : 0;
    k.sourceBytes = s.sourceBytes;
    k.width = s.width; k.height = s.height; k.paletteEntries = s.paletteEntries;
    k.gxFormat = s.gxFormat; k.mipCount = s.mipCount; k.paletteFormat = s.paletteFormat;
    return k;
}
std::uint32_t crc32(std::uint32_t crc, const void* data, std::size_t size) {
    static const auto table = [] {
        std::array<u32, 256> t{};
        for (u32 n = 0; n < 256; ++n) { u32 c = n; for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u))); t[n] = c; }
        return t;
    }();
    const auto* p = static_cast<const u8*>(data);
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i) crc = table[(crc ^ p[i]) & 255] ^ (crc >> 8);
    return ~crc;
}

// One chunk read at a time, beside the pictures.
namespace reader {
enum : u8 { idle, queued, done };
std::atomic<u8> state{idle};
// Owner before `queued`, reader after.
Source source{}; u8* buffer{}; u32 chunk{}, bytes{}; u64 at{};
// Reader before `done`, owner after.
bool ok{}, lost{}; u64 micros{};
void read() {
    if (state.load(std::memory_order_acquire) != queued) return;
    const u64 start = microseconds();
    ok = source.read(source.context, u32(at), buffer, bytes);
    lost = !ok && source.damaged && source.damaged(source.context);
    micros = microseconds() - start;
    state.store(done, std::memory_order_release);
}
#if defined(__3DS__)
LightEvent kick;
bool tried{}, on{};
void main(void*) { for (;;) { LightEvent_Wait(&kick); read(); } }
void ring() { LightEvent_Signal(&kick); }
#else
void ring() {}
#endif
}
#if !defined(__3DS__)
void TestReader::turn() { reader::read(); }
#endif
bool Bank::startReader() {
#if defined(__3DS__)
    if (reader::tried) return reader::on;
    reader::tried = true;
    if (std::FILE* sync = std::fopen("sdmc:/3ds/zeldatp/image-read-sync.txt", "rb")) { std::fclose(sync); return false; }
    LightEvent_Init(&reader::kick, RESET_ONESHOT);
    // On the second core, as urgent as the near reader of models
    // (model_loader.cpp): a picture is without this image. The sums and LZ4 of a
    // chunk, 1.6 ms, ran above the game. Detached: the process ends it.
    reader::on = threadCreate(reader::main, nullptr, 16 * 1024, 0x2c, 2, true) != nullptr;
    return reader::on;
#else
    ++testReader.asked;
    return testReader.on;
#endif
}
bool Bank::prefetch(const Record& r) {
    if (!ready() || r.chunk >= chunks) return true;
    if (window && held == r.chunk) return true;
    u64 at; u32 bytes;
    chunkAt(r.chunk, at, bytes);
    if (bytes > windowSize || !startReader()) return true;
    const u8 s = reader::state.load(std::memory_order_acquire);
    if (s == reader::queued) { ++stats.deferred; return false; }
    if (s == reader::done) {
        stats.readerMicroseconds += reader::micros;
        if (reader::ok) {
            window.swap(spare); held = reader::chunk;
            ++stats.chunkReads; stats.bytesRead += reader::bytes;
        } else {
            ++stats.failedReads;
            if (reader::lost) { damaged = reader::chunk; damagedAt = microseconds(); }
        }
        reader::state.store(reader::idle, std::memory_order_release);
        if (window && held == r.chunk) return true;
    }
    // The card may have a good copy of a damaged chunk later. Asked for in every
    // picture it would take half of the card's time from the other loads.
    if (damaged == r.chunk && microseconds() - damagedAt < 2'000'000) return true;
    if (!spare) spare.reset(new (std::nothrow) u8[windowSize]);
    if (!spare) return true;
    reader::source = source; reader::buffer = spare.get(); reader::chunk = r.chunk; reader::at = at; reader::bytes = bytes;
    reader::state.store(reader::queued, std::memory_order_release);
    reader::ring();
    ++stats.deferred;
    return false;
}

Bank::~Bank() { close(); }
void Bank::close() {
    // A read in flight still writes into the spare buffer: leave it to it.
    if (reader::state.load(std::memory_order_acquire) == reader::queued) (void)spare.release();
    source = {}; index.reset(); window.reset(); spare.reset();
    records = chunks = windowSize = 0; held = damaged = ~0u;
}
const char* Bank::statusText(Status s) {
    switch (s) {
    case Status::ready: return "ready";
    case Status::missing: return "missing";
    case Status::malformed: return "malformed";
    case Status::version: return "another format version";
    case Status::ioError: return "read failed";
    case Status::noMemory: return "no memory for the index";
    }
    return "unknown";
}
bool Bank::readAt(std::uint64_t offset, void* out, std::size_t bytes) {
    return offset <= source.bytes && bytes <= source.bytes - offset && source.read(source.context, u32(offset), out, bytes);
}
Bank::Status Bank::open(const Source& from) {
    close();
    if (!from.read) return Status::missing;
    source = from;
    const Status s = load();
    if (s != Status::ready) close();
    // Now, while the game starts: looking for the switch file takes the card
    // ~40 ms, and the first prefetch is inside a picture.
    else (void)startReader();
    return s;
}
Bank::Status Bank::load() {
    const u64 fileBytes = source.bytes;
    if (fileBytes < headerBytes) return Status::malformed;
    u8 h[headerBytes];
    if (!readAt(0, h, sizeof h)) return Status::ioError;
    if (std::memcmp(h, magic, 8)) return Status::malformed;
    const u32 headerCrc = le32(h + 60);
    std::memset(h + 60, 0, 4);
    if (crc32(0, h, sizeof h) != headerCrc) return Status::malformed;
    if (le32(h + 8) != version) return Status::version;
    records = le32(h + 16); chunks = le32(h + 24); windowSize = le32(h + 32);
    const u64 dataOffset = le64(h + 40);
    if (le32(h + 12) != headerBytes || le32(h + 20) != recordBytes || le32(h + 28) != chunkBytes || le32(h + 36) ||
        !records || records > maxRecords || !chunks || chunks > 65535 || !windowSize || windowSize > maxWindowBytes ||
        le64(h + 48) != fileBytes) return Status::malformed;
    const std::size_t indexSize = std::size_t(records) * recordBytes + std::size_t(chunks) * chunkBytes;
    if (dataOffset % 64 || dataOffset < headerBytes + indexSize || dataOffset > fileBytes) return Status::malformed;
    index.reset(new (std::nothrow) u8[indexSize]);
    if (!index) return Status::noMemory;
    if (!readAt(headerBytes, index.get(), indexSize)) return Status::ioError;
    if (crc32(0, index.get(), indexSize) != le32(h + 56)) return Status::malformed;
    for (u32 c = 0; c < chunks; ++c) {
        u64 at; u32 bytes;
        chunkAt(c, at, bytes);
        if (!bytes || at % 64 || at < dataOffset || at > fileBytes || bytes > fileBytes - at) return Status::malformed;
    }
    Record previous{}, current{};
    for (u32 n = 0; n < records; ++n) {
        recordAt(n, current);
        const auto& k = current.key;
        u64 at; u32 bytes;
        if (current.chunk >= chunks || unsigned(current.stored) > 4 || !k.mipCount || k.mipCount > 8 || !k.width ||
            !k.height || k.width > 1024 || k.height > 1024 ||
            current.bytes != storedBytes(current.stored, k.width, k.height, k.mipCount)) return Status::malformed;
        chunkAt(current.chunk, at, bytes);
        if (current.offset > bytes || current.bytes > bytes - current.offset) return Status::malformed;
        if (n && !(tupleOf(previous.key) < tupleOf(k))) return Status::malformed;
        previous = current;
    }
    return Status::ready;
}
void Bank::recordAt(std::uint32_t at, Record& r) const {
    const u8* p = index.get() + std::size_t(at) * recordBytes;
    r.key.imageHash = le64(p); r.key.paletteHash = le32(p + 8); r.key.sourceBytes = le32(p + 12);
    r.key.width = std::uint16_t(le16(p + 16)); r.key.height = std::uint16_t(le16(p + 18));
    r.key.paletteEntries = std::uint16_t(le16(p + 20));
    r.key.gxFormat = p[22]; r.key.mipCount = p[23]; r.key.paletteFormat = p[24];
    r.stored = Stored(p[25]); r.chunk = std::uint16_t(le16(p + 26));
    r.offset = le32(p + 28); r.bytes = le32(p + 32);
}
void Bank::chunkAt(std::uint32_t at, std::uint64_t& offset, std::uint32_t& bytes) const {
    const u8* p = index.get() + std::size_t(records) * recordBytes + std::size_t(at) * chunkBytes;
    offset = le64(p); bytes = le32(p + 8);
}
bool Bank::find(const Key& key, Record& out) const {
    if (!ready()) return false;
    const auto target = tupleOf(key);
    u32 first = 0, last = records;
    while (first < last) {
        const u32 mid = first + (last - first) / 2;
        Record r; recordAt(mid, r);
        const auto probe = tupleOf(r.key);
        if (probe < target) first = mid + 1;
        else if (target < probe) last = mid;
        else { out = r; return true; }
    }
    return false;
}
bool Bank::fetch(const Record& r, std::uint8_t* out) {
    if (!ready() || !out || r.chunk >= chunks) return false;
    ++stats.fetched;
    if (window && held == r.chunk) {
        std::memcpy(out, window.get() + r.offset, r.bytes);
        ++stats.fromWindow;
        return true;
    }
    if (damaged == r.chunk) return false; // The reader found it so: not once more in the picture.
    u64 at; u32 bytes;
    chunkAt(r.chunk, at, bytes);
    const u64 start = microseconds();
    bool ok;
    if (bytes <= windowSize) {
        if (!window) window.reset(new (std::nothrow) u8[windowSize]);
        held = ~0u;
        ok = window && readAt(at, window.get(), bytes);
        if (ok) { held = r.chunk; std::memcpy(out, window.get() + r.offset, r.bytes); ++stats.chunkReads; stats.bytesRead += bytes; }
    } else {
        ok = readAt(at + r.offset, out, r.bytes);
        if (ok) { ++stats.directReads; stats.bytesRead += r.bytes; }
    }
    stats.readMicroseconds += microseconds() - start;
    if (!ok) ++stats.failedReads;
    return ok;
}
}
