#include "image_pack.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace dusk::pica::imagepack {
namespace {
using u8 = std::uint8_t;
using imagebank::Stored;
struct Color { u8 r, g, b, a; };
unsigned be16(const u8* p) { return (unsigned(p[0]) << 8) | p[1]; }
Color rgb5a3(unsigned value) {
    if (value & 0x8000) {
        const unsigned r = (value >> 10) & 31, g = (value >> 5) & 31, b = value & 31;
        return {u8((r << 3) | (r >> 2)), u8((g << 3) | (g >> 2)), u8((b << 3) | (b >> 2)), 255};
    }
    const unsigned a = value >> 12, r = (value >> 8) & 15, g = (value >> 4) & 15, b = value & 15;
    return {u8(r * 17), u8(g * 17), u8(b * 17), u8((a << 5) | (a << 2) | (a >> 1))};
}
inline unsigned to5(unsigned c) { return (c * 31 + 127) / 255; }
inline unsigned to6(unsigned c) { return (c * 63 + 127) / 255; }
Color rgb565(unsigned value) {
    const unsigned r = value >> 11, g = (value >> 5) & 63, b = value & 31;
    return {u8((r << 3) | (r >> 2)), u8((g << 2) | (g >> 4)), u8((b << 3) | (b >> 2)), 255};
}
// One GX texel of a level (texture_gx.cpp decodeLevel's per-texel reads).
template <unsigned Format> Color texel(const u8* data, unsigned w, unsigned x, unsigned y) {
    if constexpr (Format == 0) {
        const unsigned at = ((y / 8) * ((w + 7) / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
        const u8 i = u8(((data[at] >> ((x & 1) ? 0 : 4)) & 15) * 17);
        return {i, i, i, i};
    } else if constexpr (Format == 1 || Format == 2) {
        const unsigned at = ((y / 4) * ((w + 7) / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8;
        const u8 value = data[at], i = Format == 1 ? value : u8((value & 15) * 17);
        return {i, i, i, Format == 1 ? value : u8((value >> 4) * 17)};
    } else if constexpr (Format == 3) {
        const unsigned at = ((y / 4) * ((w + 3) / 4) + x / 4) * 32 + ((y % 4) * 4 + x % 4) * 2;
        const u8 i = data[at + 1];
        return {i, i, i, data[at]};
    } else if constexpr (Format == 5) {
        const unsigned at = ((y / 4) * ((w + 3) / 4) + x / 4) * 32 + ((y % 4) * 4 + x % 4) * 2;
        return rgb5a3(be16(data + at));
    } else {
        const unsigned at = ((y / 4) * ((w + 3) / 4) + x / 4) * 64 + ((y % 4) * 4 + x % 4) * 2;
        return {data[at + 1], data[at + 32], data[at + 33], data[at]};
    }
}
inline void store(u8* o, Stored s, const Color& c) {
    switch (s) {
    case Stored::la4: o[0] = u8((c.r & 0xf0) | (c.a >> 4)); break;
    case Stored::la8: o[0] = c.a; o[1] = c.r; break;
    case Stored::l8: o[0] = c.r; break;
    case Stored::rgba5551: {
        const unsigned v = (to5(c.r) << 11) | (to5(c.g) << 6) | (to5(c.b) << 1) | (c.a >= 128 ? 1u : 0u);
        o[0] = u8(v); o[1] = u8(v >> 8);
        break;
    }
    case Stored::rgba8: o[0] = c.a; o[1] = c.b; o[2] = c.g; o[3] = c.r; break;
    case Stored::rgb565: {
        const unsigned v = (to5(c.r) << 11) | (to6(c.g) << 5) | to5(c.b);
        o[0] = u8(v); o[1] = u8(v >> 8);
        break;
    }
    }
}
// One palette colour (texture_gx.cpp decodeLevel's indexed read).
Color paletteColor(const u8* entry, unsigned format) {
    if (format == 0) return {entry[1], entry[1], entry[1], entry[0]};
    return format == 1 ? rgb565(be16(entry)) : rgb5a3(be16(entry));
}
// One indexed level: CI4 in I4's 8x8 blocks, CI8 in I8's 8x4 blocks.
template <unsigned Format>
void indexedLevel(const u8* data, unsigned w, unsigned h, const u8* palette, unsigned entries, unsigned paletteFormat,
                  Stored s, u8* out) {
    const unsigned pw = imagebank::paddedExtent(w), ph = imagebank::paddedExtent(h), bpp = imagebank::bytesPerTexel(s);
    for (unsigned ty = 0; ty < ph; ty += 8)
        for (unsigned tx = 0; tx < pw; tx += 8)
            for (unsigned m = 0; m < 64; ++m) {
                const unsigned x = std::min(tx + ((m & 1) | ((m >> 1) & 2) | ((m >> 2) & 4)), w - 1);
                const unsigned y = std::min(ty + (((m >> 1) & 1) | ((m >> 2) & 2) | ((m >> 3) & 4)), h - 1);
                unsigned index;
                if constexpr (Format == 8) {
                    const unsigned at = ((y / 8) * ((w + 7) / 8) + x / 8) * 32 + (y % 8) * 4 + (x % 8) / 2;
                    index = (data[at] >> ((x & 1) ? 0 : 4)) & 15;
                } else {
                    const unsigned at = ((y / 4) * ((w + 7) / 8) + x / 8) * 32 + (y % 4) * 8 + x % 8;
                    index = data[at];
                }
                const Color c = index < entries ? paletteColor(palette + 2 * index, paletteFormat) : Color{0, 0, 0, 0};
                store(out, s, c);
                out += bpp;
            }
}
// The two horizontal I4 texels of a byte, each in both channels of LA4.
constexpr auto pairTable=[]{
    std::array<std::uint16_t,256> table{};
    for(unsigned b=0;b<256;++b)
        table[b]=std::uint16_t(((b>>4)*17u)|((b&15u)*17u<<8));
    return table;
}();
// Where the 2x2 squares of an 8x8 I4 tile begin, in Morton order. The next
// row is four bytes later.
constexpr auto quadOffsets=[]{
    std::array<u8,16> offsets{};
    for(unsigned i=0;i<16;++i)
        offsets[i]=u8((i&1)|((i>>1)&2)|((i&2)<<2)|((i&8)<<1));
    return offsets;
}();
std::uint32_t four(const u8* p) { std::uint32_t v; std::memcpy(&v, p, sizeof v); return v; }
void put(u8*& out, std::uint32_t v) { std::memcpy(out, &v, sizeof v); out += sizeof v; }
// Two bytes, each stored twice.
std::uint32_t doubled(std::uint32_t v) { v = (v | v << 8) & 0x00ff00ff; return v | v << 8; }
// An 8x8 block that lies whole inside the level, from the GX tiles that hold
// it: one of I4, two of I8 and IA4 (8x4 texels), four of IA8 (4x4). The texels
// change places two or four at a time; nothing is worked out for each. The
// other formats have few images here, and small ones: false.
template <unsigned Format>
bool wholeBlock(const u8* data, unsigned w, unsigned x, unsigned y, Stored s, u8* out) {
    if constexpr (Format == 0) {
        const u8* in = data + ((y / 8) * ((w + 7) / 8) + x / 8) * 32;
        for (auto offset : quadOffsets)
            put(out, pairTable[in[offset]] | std::uint32_t(pairTable[in[offset + 4]]) << 16);
        return true;
    } else if constexpr (Format == 1 || Format == 2) {
        const unsigned below = (w + 7) / 8 * 32;
        const u8* first = data + y / 4 * below + x / 8 * 32;
        for (const u8* in : {first, first + below})
            for (unsigned at : {0, 16, 4, 20}) { // two rows of four texels, at the left and at the right
                std::uint32_t upper = four(in + at), lower = four(in + at + 8);
                if constexpr (Format == 2) { // GX keeps the alpha in the high half, the PICA in the low
                    upper = (upper & 0x0f0f0f0f) << 4 | (upper >> 4 & 0x0f0f0f0f);
                    lower = (lower & 0x0f0f0f0f) << 4 | (lower >> 4 & 0x0f0f0f0f);
                } else if (s == Stored::la8) {
                    put(out, doubled(upper & 0xffff)); put(out, doubled(lower & 0xffff));
                    put(out, doubled(upper >> 16)); put(out, doubled(lower >> 16));
                    continue;
                }
                put(out, (upper & 0xffff) | lower << 16);
                put(out, upper >> 16 | (lower & 0xffff0000));
            }
        return true;
    } else if constexpr (Format == 3) {
        const unsigned below = (w + 3) / 4 * 32;
        const u8* first = data + y / 4 * below + x / 4 * 32;
        for (const u8* in : {first, first + 32, first + below, first + below + 32})
            for (unsigned at : {0, 8, 4, 12, 16, 24, 20, 28}) put(out, four(in + at));
        return true;
    }
    return false;
}
// A block past the image: its texel m is texel (m & kept) | from of `like`, the
// block before it or above it, which holds the image's last column or row.
void repeated(const u8* like, unsigned kept, unsigned from, unsigned bpp, u8* out) {
    const auto copy = [&]<class T>(T) {
        for (unsigned m = 0; m < 64; ++m) std::memcpy(out + m * sizeof(T), like + ((m & kept) | from) * sizeof(T), sizeof(T));
    };
    if (bpp == 1) copy(u8{}); else if (bpp == 2) copy(std::uint16_t{}); else copy(std::uint32_t{});
}
unsigned spread(unsigned v) { return (v & 1) | (v & 2) << 1 | (v & 4) << 2; }
// One level: 8x8 tiles row-major from the authored top row, Morton order
// inside a tile; texels past the image repeat its last column and row.
// direct: only the blocks that the image's edge cuts go texel by texel (49
// cycles each on the console, 4 ms for the 160x174 image of the HUD).
template <unsigned Format>
void level(const u8* data, unsigned w, unsigned h, Stored s, u8* out, bool direct) {
    // What storageOf and pack leave for the format: the other storages need no code.
    if constexpr (Format == 0 || Format == 2) s = Stored::la4;
    else if constexpr (Format == 3) s = Stored::la8;
    else if constexpr (Format == 6) s = Stored::rgba8;
    else if constexpr (Format == 1) s = s == Stored::l8 ? Stored::l8 : Stored::la8;
    else s = s == Stored::rgba8 ? Stored::rgba8 : Stored::rgba5551;
    const unsigned pw = imagebank::paddedExtent(w), ph = imagebank::paddedExtent(h), bpp = imagebank::bytesPerTexel(s);
    const std::size_t block = 64 * bpp, row = block * (pw / 8);
    constexpr unsigned columns = 0x15, rows = 0x2a; // the bits of a Morton index that say x and y
    for (unsigned ty = 0; ty < ph; ty += 8) {
        if (direct && ty >= h) {
            if (ty >= h + 7) std::memcpy(out, out - row, row); // the row before is past the image too
            else for (std::size_t at = 0; at < row; at += block) repeated(out + at - row, columns, spread((h - 1) & 7) << 1, bpp, out + at);
            out += row;
            continue;
        }
        for (unsigned tx = 0; tx < pw; tx += 8, out += block) {
            if (direct && tx >= w) {
                if (tx >= w + 7) std::memcpy(out, out - block, block);
                else repeated(out - block, rows, spread((w - 1) & 7), bpp, out);
                continue;
            }
            if (direct && tx + 8 <= w && ty + 8 <= h && wholeBlock<Format>(data, w, tx, ty, s, out)) continue;
            u8* o = out;
            for (unsigned m = 0; m < 64; ++m) {
                const unsigned x = std::min(tx + ((m & 1) | ((m >> 1) & 2) | ((m >> 2) & 4)), w - 1);
                const unsigned y = std::min(ty + (((m >> 1) & 1) | ((m >> 2) & 2) | ((m >> 3) & 4)), h - 1);
                store(o, s, texel<Format>(data, w, x, y));
                o += bpp;
            }
        }
    }
}
}
bool storageOf(const imagebank::Shape& shape, std::span<const std::uint8_t> texels, imagebank::Stored& out) {
    if (!packable(shape.gxFormat) || texels.size() < shape.sourceBytes) return false;
    switch (shape.gxFormat) {
    case 0: case 2: out = Stored::la4; return true;
    case 1: case 3: out = Stored::la8; return true;
    case 6: out = Stored::rgba8; return true;
    }
    // RGB5A3: 16-bit storage when every texel of every level is opaque.
    for (std::size_t n = 0; n + 1 < shape.sourceBytes; n += 2)
        if (!(texels[n] & 0x80)) { out = Stored::rgba8; return true; }
    out = Stored::rgba5551;
    return true;
}
bool indexedStorageOf(const imagebank::Shape& shape, std::span<const std::uint8_t> bti, imagebank::Stored& out) {
    if (!indexedPackable(shape.gxFormat) || !shape.paletteEntries || shape.paletteFormat > 2 ||
        shape.paletteEntries > (shape.gxFormat == 8 ? 16u : 256u) ||
        shape.paletteOffset > bti.size() || std::size_t(shape.paletteEntries) * 2 > bti.size() - shape.paletteOffset ||
        shape.dataOffset > bti.size() || shape.sourceBytes > bti.size() - shape.dataOffset) return false;
    // The decoder's chain rule: levels only on power-of-two sides of 8 or more.
    if (shape.mipCount > 1 &&
        (shape.width != imagebank::paddedExtent(shape.width) || shape.height != imagebank::paddedExtent(shape.height) ||
         (shape.width >> (shape.mipCount - 1)) < 8 || (shape.height >> (shape.mipCount - 1)) < 8)) return false;
    out = Stored::rgba8;
    // The decoder's compact plan: only a full palette takes 16-bit storage.
    if ((shape.gxFormat == 8 && shape.paletteEntries >= 16) || (shape.gxFormat == 9 && shape.paletteEntries >= 256)) {
        if (shape.paletteFormat == 0) out = Stored::la8;
        else if (shape.paletteFormat == 1) out = Stored::rgb565;
        else {
            bool opaque = true;
            for (unsigned n = 0; n < shape.paletteEntries; ++n)
                if (!(bti[shape.paletteOffset + 2 * n] & 0x80)) { opaque = false; break; }
            if (opaque) out = Stored::rgba5551;
        }
    }
    return true;
}
bool packIndexed(const imagebank::Shape& shape, std::span<const std::uint8_t> bti, imagebank::Stored s,
                 std::span<std::uint8_t> out) {
    Stored expected;
    if (!indexedStorageOf(shape, bti, expected) || expected != s ||
        out.size() < imagebank::storedBytes(s, shape.width, shape.height, shape.mipCount)) return false;
    const u8* palette = bti.data() + shape.paletteOffset;
    unsigned w = shape.width, h = shape.height;
    std::size_t in = shape.dataOffset, at = 0;
    for (unsigned n = 0; n < shape.mipCount; ++n) {
        const std::size_t bytes = imagebank::levelBytes(shape.gxFormat, w, h);
        if (in + bytes > shape.dataOffset + shape.sourceBytes) return false;
        if (shape.gxFormat == 8)
            indexedLevel<8>(bti.data() + in, w, h, palette, shape.paletteEntries, shape.paletteFormat, s, out.data() + at);
        else
            indexedLevel<9>(bti.data() + in, w, h, palette, shape.paletteEntries, shape.paletteFormat, s, out.data() + at);
        in += bytes;
        at += std::size_t(imagebank::paddedExtent(w)) * imagebank::paddedExtent(h) * imagebank::bytesPerTexel(s);
        w = std::max(1u, w / 2); h = std::max(1u, h / 2);
    }
    return true;
}
bool pack(const imagebank::Shape& shape, std::span<const std::uint8_t> texels, imagebank::Stored s,
          std::span<std::uint8_t> out,bool direct) {
    if (!packable(shape.gxFormat) || texels.size() < shape.sourceBytes ||
        out.size() < imagebank::storedBytes(s, shape.width, shape.height, shape.mipCount)) return false;
    Stored expected;
    if (!storageOf(shape, texels, expected) || (s != expected && !(s == Stored::l8 && shape.gxFormat == 1))) return false;
    direct = direct && std::endian::native == std::endian::little;
    unsigned w = shape.width, h = shape.height;
    std::size_t in = 0, at = 0;
    for (unsigned n = 0; n < shape.mipCount; ++n) {
        const u8* data = texels.data() + in;
        u8* target = out.data() + at;
        switch (shape.gxFormat) {
        case 0:
            level<0>(data, w, h, s, target, direct);
#if defined(DUSK_GAME_DIAGNOSTICS)
            if(direct && n==0 && w==512 && h==512 && tileTrial.requested)++tileTrial.converted;
#endif
            break;
        case 1: level<1>(data, w, h, s, target, direct); break;
        case 2: level<2>(data, w, h, s, target, direct); break;
        case 3: level<3>(data, w, h, s, target, direct); break;
        case 5: level<5>(data, w, h, s, target, direct); break;
        case 6: level<6>(data, w, h, s, target, direct); break;
        }
        in += imagebank::levelBytes(shape.gxFormat, w, h);
        at += std::size_t(imagebank::paddedExtent(w)) * imagebank::paddedExtent(h) * imagebank::bytesPerTexel(s);
        w = std::max(1u, w / 2); h = std::max(1u, h / 2);
    }
    return true;
}
void halve(const std::uint8_t* level, unsigned width, unsigned height, std::uint8_t* out) {
    // In Morton order the four texels lie side by side, and a tile becomes a
    // quarter of one.
    const unsigned across = width / 8, down = height / 8;
    for (unsigned y = 0; y < down; ++y)
        for (unsigned x = 0; x < across; ++x) {
            u8* o = out + (std::size_t(y / 2) * (across / 2) + x / 2) * 64 + ((x & 1) | (y & 1) << 1) * 16;
            for (unsigned n = 0; n < 16; ++n, level += 4) *o++ = u8((level[0] + level[1] + level[2] + level[3] + 2) / 4);
        }
}
bool reach(Stored s, const std::uint8_t* level, unsigned width, unsigned height, Reach& out) {
    if (s == Stored::rgb565 || s == Stored::rgba5551 || width > 256 || height > 256) return false;
    out = {};
    const unsigned bytes = imagebank::bytesPerTexel(s); // the alpha comes first
    for (unsigned ty = 0; ty < height; ty += 8)
        for (unsigned tx = 0; tx < width; tx += 8)
            for (unsigned m = 0; m < 64; ++m, level += bytes) {
                const unsigned alpha = s == Stored::la4 ? (level[0] & 15) * 17 : level[0];
                if (!alpha) continue;
                const u8 x = u8(tx + ((m & 1) | ((m >> 1) & 2) | ((m >> 2) & 4)));
                const u8 y = u8(ty + (((m >> 1) & 1) | ((m >> 2) & 2) | ((m >> 3) & 4)));
                auto& box = out.boxes[reachStep(alpha)];
                box = {std::min(box.left, x), std::min(box.top, y), std::max(box.right, x), std::max(box.bottom, y)};
            }
    for (unsigned n = reachSteps - 1; n--;) {
        auto& box = out.boxes[n];
        const auto& more = out.boxes[n + 1];
        box = {std::min(box.left, more.left), std::min(box.top, more.top), std::max(box.right, more.right), std::max(box.bottom, more.bottom)};
    }
    return true;
}
}
