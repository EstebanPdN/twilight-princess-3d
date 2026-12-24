#pragma once
// Mac-only: lays out native/images.dni (Source/platforms/3ds/native/
// image_bank.hpp) from stored images and their keys. Shared by the
// converter (image_bank_build.cpp) and the host test.
#include "../../Source/platforms/3ds/native/image_bank.hpp"
#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace imagebankwrite {
namespace bank = dusk::pica::imagebank;
using Bytes = std::vector<std::uint8_t>;
inline auto tupleOf(const bank::Key& k) {
    return std::make_tuple(k.imageHash, k.paletteHash, k.sourceBytes, k.width, k.height, k.paletteEntries, k.gxFormat,
                           k.mipCount, k.paletteFormat);
}
struct KeyLess { bool operator()(const bank::Key& a, const bank::Key& b) const { return tupleOf(a) < tupleOf(b); } };
struct Image {                      // stored bytes of one or two keys
    Bytes pixels;
    std::string group, path;
};
// A key and the first `bytes` of one stored image.
struct Entry { bank::Key key; bank::Stored stored; std::size_t image; std::uint32_t bytes; };
using Entries = std::map<bank::Key, Entry, KeyLess>;
inline void put16(Bytes& b, std::size_t at, unsigned v) { b[at] = std::uint8_t(v); b[at + 1] = std::uint8_t(v >> 8); }
inline void put32(Bytes& b, std::size_t at, std::uint32_t v) { put16(b, at, v & 0xffff); put16(b, at + 2, v >> 16); }
inline void put64(Bytes& b, std::size_t at, std::uint64_t v) { put32(b, at, std::uint32_t(v)); put32(b, at + 4, std::uint32_t(v >> 32)); }
struct Layout { std::size_t chunks = 0, groups = 0; std::uint32_t largest = 0; };
// Images in their order (grouped by disc file): a new chunk at each new
// file or when the window is full; an image larger than the window alone in
// its chunk. False: more than 65535 chunks.
inline bool write(const Entries& entries, const std::vector<Image>& images, std::uint32_t window, Bytes& file, Layout& layout) {
    // Chunks: images in walk order (grouped by disc file), a new chunk at
    // each new file or when the window is full; images larger than the
    // window alone in theirs.
    struct Chunk { std::vector<std::size_t> images; std::uint32_t bytes = 0; };
    std::vector<Chunk> chunks;
    std::vector<std::pair<std::uint16_t, std::uint32_t>> placed(images.size()); // chunk, offset
    std::string group;
    for (std::size_t i = 0; i < images.size(); ++i) {
        const auto size = std::uint32_t((images[i].pixels.size() + 15) & ~std::size_t(15));
        if (chunks.empty() || images[i].group != group || chunks.back().bytes + size > window) chunks.emplace_back();
        group = images[i].group;
        placed[i] = {std::uint16_t(chunks.size() - 1), chunks.back().bytes};
        chunks.back().images.push_back(i);
        chunks.back().bytes += size;
    }
    if (chunks.size() > 65535) return false;
    const std::size_t indexBytes = entries.size() * bank::recordBytes + chunks.size() * bank::chunkBytes;
    const std::uint64_t dataOffset = (bank::headerBytes + indexBytes + 63) & ~std::uint64_t(63);
    file.assign(dataOffset, 0);
    std::vector<std::uint64_t> chunkAt(chunks.size());
    std::vector<std::uint32_t> chunkCrc(chunks.size());
    for (std::size_t c = 0; c < chunks.size(); ++c) {
        // data.twilight stores the bank in blocks of 128 KiB, each decoded
        // whole: a chunk that would not fit in the rest of one starts the next.
        constexpr std::size_t block = 128u << 10;
        const std::size_t used = file.size() % block;
        if (used && used + chunks[c].bytes > block) file.resize(file.size() + block - used, 0);
        chunkAt[c] = file.size();
        Bytes body(chunks[c].bytes, 0);
        for (const auto i : chunks[c].images) std::memcpy(body.data() + placed[i].second, images[i].pixels.data(), images[i].pixels.size());
        chunkCrc[c] = bank::crc32(0, body.data(), body.size());
        file.insert(file.end(), body.begin(), body.end());
        file.resize((file.size() + 63) & ~std::size_t(63), 0);
    }
    std::size_t at = bank::headerBytes;
    for (const auto& [key, e] : entries) { // sorted by the key tuple
        const auto& k = e.key;
        put64(file, at, k.imageHash); put32(file, at + 8, k.paletteHash); put32(file, at + 12, k.sourceBytes);
        put16(file, at + 16, k.width); put16(file, at + 18, k.height); put16(file, at + 20, k.paletteEntries);
        file[at + 22] = k.gxFormat; file[at + 23] = k.mipCount; file[at + 24] = k.paletteFormat;
        file[at + 25] = std::uint8_t(e.stored);
        put16(file, at + 26, placed[e.image].first); put32(file, at + 28, placed[e.image].second);
        put32(file, at + 32, e.bytes);
        put32(file, at + 36, bank::crc32(0, images[e.image].pixels.data(), e.bytes));
        at += bank::recordBytes;
    }
    for (std::size_t c = 0; c < chunks.size(); ++c) {
        put64(file, at, chunkAt[c]); put32(file, at + 8, chunks[c].bytes); put32(file, at + 12, chunkCrc[c]);
        at += bank::chunkBytes;
    }
    std::memcpy(file.data(), bank::magic, 8);
    put32(file, 8, bank::version); put32(file, 12, bank::headerBytes); put32(file, 16, std::uint32_t(entries.size()));
    put32(file, 20, bank::recordBytes); put32(file, 24, std::uint32_t(chunks.size())); put32(file, 28, bank::chunkBytes);
    put32(file, 32, window); put32(file, 36, 0); put64(file, 40, dataOffset); put64(file, 48, file.size());
    put32(file, 56, bank::crc32(0, file.data() + bank::headerBytes, indexBytes));
    put32(file, 60, bank::crc32(0, file.data(), bank::headerBytes));
    layout.chunks = chunks.size();
    for (const auto& c : chunks) layout.largest = std::max(layout.largest, c.bytes);
    std::string last;
    for (const auto& i : images) if (i.group != last) { ++layout.groups; last = i.group; }
    return true;
}
// A bank in memory, for the reader (it must outlive it).
inline bank::Source sourceOf(const Bytes& file) {
    return {[](void* context, std::uint32_t offset, void* out, std::size_t count) {
                std::memcpy(out, static_cast<const Bytes*>(context)->data() + offset, count);
                return true;
            }, const_cast<Bytes*>(&file), std::uint32_t(file.size())};
}
}
