// Private host-only harness. Links only rg_etc1 (zlib license), not the game.
// The upstream codec and its notices remain unmodified in Upstream/.
#include "etc1_blocks.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
using Bytes = std::vector<unsigned char>;
// The decoder of texture_lab_formats.py (the Khronos bit grammar): rg_etc1
// does not judge its own blocks. RGB of the texels, row by row.
bool decodeBlock(const unsigned char* block, unsigned char (&out)[16][3]) {
    static constexpr int modifiers[8][4] = {{2,8,-2,-8},{5,17,-5,-17},{9,29,-9,-29},{13,42,-13,-42},
                                            {18,60,-18,-60},{24,80,-24,-80},{33,106,-33,-106},{47,183,-47,-183}};
    const bool differential = block[3] >> 1 & 1, flip = block[3] & 1;
    const int tables[2] = {block[3] >> 5, block[3] >> 2 & 7};
    const unsigned selectors = unsigned(block[4]) << 24 | block[5] << 16 | block[6] << 8 | block[7];
    int colours[2][3];
    for (int c = 0; c < 3; ++c) {
        if (differential) {
            const int base = block[c] >> 3, delta = block[c] & 7, second = base + (delta < 4 ? delta : delta - 8);
            if (second < 0 || second > 31) return false;
            colours[0][c] = base << 3 | base >> 2;
            colours[1][c] = second << 3 | second >> 2;
        } else {
            colours[0][c] = (block[c] >> 4) * 17;
            colours[1][c] = (block[c] & 15) * 17;
        }
    }
    for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
        const int half = flip ? y >= 2 : x >= 2, bit = x * 4 + y;
        const int modifier = modifiers[tables[half]][(selectors >> bit & 1) | (selectors >> (bit + 16) & 1) << 1];
        for (int c = 0; c < 3; ++c) out[y * 4 + x][c] = static_cast<unsigned char>(std::clamp(colours[half][c] + modifier, 0, 255));
    }
    return true;
}
// The block of sixteen texels, and how far its colours are from theirs. A third
// of the blocks of the game's images are the same as another one.
struct Packed { unsigned char block[8]; std::uint32_t worst, squares; bool valid; };
using Pixels = std::array<unsigned, 16>;
struct PixelHash {
    std::size_t operator()(const Pixels& p) const {
        std::uint64_t h = 0;
        for (unsigned i = 0; i < 16; i += 2) h = (h ^ (std::uint64_t(p[i]) << 32 | p[i + 1])) * 0x9e3779b97f4a7c15u, h ^= h >> 32;
        return std::size_t(h);
    }
};
const Packed& pack(const Pixels& pixels) {
    static std::unordered_map<Pixels, Packed, PixelHash> known;
    const auto [at, fresh] = known.try_emplace(pixels);
    auto& p = at->second;
    if (!fresh) return p;
    unsigned char decoded[16][3];
    etc1_blocks::pack(p.block, pixels.data());
    p.valid = decodeBlock(p.block, decoded);
    p.worst = p.squares = 0;
    if (p.valid) for (unsigned i = 0; i < 16; ++i) for (unsigned c = 0; c < 3; ++c) {
        const int error = int(pixels[i] >> (8 * c) & 255) - decoded[i][c];
        p.worst = std::max(p.worst, std::uint32_t(std::abs(error))); p.squares += std::uint32_t(error * error);
    }
    return p;
}
// images: all images of a model in one call (native_texture_compression.py).
// In: for each, u32 width, height, levels, RGB565 or not (RGBA8), then its
// native bytes. Out: for each, u32 0 when four bits do not hold its alpha, 1
// for ETC1 and 2 for ETC1A4, then for each level u32 the largest colour error,
// u64 the sum of their squares, and the bytes. 0, or the program's result.
int images(const Bytes& in, Bytes& out) {
    rg_etc1::pack_etc1_block_init();
    using Texel = std::array<unsigned char, 4>;
    const auto put = [&](const auto& value) { const auto* p = reinterpret_cast<const unsigned char*>(&value); out.insert(out.end(), p, p + sizeof value); };
    for (std::size_t at = 0; at < in.size();) {
        std::uint32_t head[4];
        if (in.size() - at < sizeof head) return 5;
        std::memcpy(head, in.data() + at, sizeof head); at += sizeof head;
        const auto [width, height, levels, packed] = head;
        const std::size_t stride = packed ? 2 : 4;
        std::vector<std::vector<Texel>> pictures;
        bool opaque = true, exact = true;
        for (unsigned level = 0; level < levels; ++level) {
            const unsigned w = width >> level, h = height >> level;
            if (w < 8 || h < 8 || w % 8 || h % 8 || in.size() - at < w * h * stride) return 5;
            auto& picture = pictures.emplace_back(w * h);
            for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) {
                unsigned morton = 0;
                for (unsigned b = 0; b < 3; ++b) morton |= (x >> b & 1) << (2 * b) | (y >> b & 1) << (2 * b + 1);
                const auto* p = in.data() + at + ((y / 8 * (w / 8) + x / 8) * 64 + morton) * stride;
                auto& texel = picture[y * w + x];
                if (packed) {
                    const unsigned v = p[0] | p[1] << 8, r = v >> 11, g = v >> 5 & 63, b = v & 31;
                    texel = {static_cast<unsigned char>(r << 3 | r >> 2), static_cast<unsigned char>(g << 2 | g >> 4), static_cast<unsigned char>(b << 3 | b >> 2), 255};
                } else texel = {p[3], p[2], p[1], p[0]};
                opaque &= texel[3] == 255; exact &= texel[3] % 17 == 0;
            }
            at += w * h * stride;
        }
        put(std::uint32_t(!exact ? 0 : opaque ? 1 : 2));
        if (!exact) continue;
        for (unsigned level = 0; level < levels; ++level) {
            const unsigned w = width >> level, h = height >> level;
            const auto& picture = pictures[level];
            Bytes stored;
            std::uint32_t worst = 0; std::uint64_t squares = 0;
            for (unsigned n = 0; n < w * h / 16; ++n) { // 8x8 tiles, four blocks in each
                const unsigned bx = n / 4 % (w / 8) * 8 + n % 2 * 4, by = n / 4 / (w / 8) * 8 + n / 2 % 2 * 4;
                Pixels pixels; std::uint64_t alpha = 0;
                for (unsigned i = 0; i < 16; ++i) {
                    const auto& t = picture[(by + i / 4) * w + bx + i % 4];
                    pixels[i] = t[0] | t[1] << 8 | t[2] << 16 | 0xff000000u;
                    alpha |= std::uint64_t(t[3] >> 4) << (4 * (i % 4 * 4 + i / 4));
                }
                const auto& [block, off, squared, valid] = pack(pixels);
                if (!valid) return 9;
                worst = std::max(worst, off); squares += squared;
                if (!opaque) for (unsigned i = 0; i < 8; ++i) stored.push_back(static_cast<unsigned char>(alpha >> (8 * i)));
                stored.insert(stored.end(), std::reverse_iterator(block + 8), std::reverse_iterator(block));
            }
            put(worst); put(squares);
            out.insert(out.end(), stored.begin(), stored.end());
        }
    }
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc != 4) return 2;
    std::ifstream input(argv[2], std::ios::binary);
    if (!input) return 3;
    std::vector<unsigned char> in((std::istreambuf_iterator<char>(input)), {}), out;
    const std::string mode = argv[1];
    if (in.size() > (mode == "images" ? 64 : 8)*1024*1024) return 4;
    const auto start = std::chrono::steady_clock::now();
    if (mode == "decode") {
        if (in.size()%8) return 5;
        for (std::size_t i=0; i<in.size(); i+=8) {
            std::array<unsigned,16> pixels{};
            if (!rg_etc1::unpack_etc1_block(in.data()+i,pixels.data())) return 6;
            auto* p=reinterpret_cast<unsigned char*>(pixels.data());
            out.insert(out.end(),p,p+64);
        }
    } else if (mode == "encode") {
        // Input is a list of ordinary row-major 4x4 RGBA blocks. Output is
        // standard big-endian ETC1 blocks. PICA tiling is done by the caller.
        if (in.size()%64) return 5;
        rg_etc1::pack_etc1_block_init();
        rg_etc1::etc1_pack_params params;
        params.m_quality=rg_etc1::cMediumQuality;
        params.m_dithering=false;
        for (std::size_t i=0; i<in.size(); i+=64) {
            std::array<unsigned,16> pixels{};
            std::memcpy(pixels.data(),in.data()+i,64);
            for (unsigned& pixel:pixels) pixel |= 0xff000000u;
            std::array<unsigned char,8> block{};
            rg_etc1::pack_etc1_block(block.data(),pixels.data(),params);
            out.insert(out.end(),block.begin(),block.end());
        }
    } else if (mode == "images") {
        if (const int refused=images(in,out)) return refused;
    } else return 7;
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    std::ofstream output(argv[3],std::ios::binary);
    output.write(reinterpret_cast<const char*>(out.data()),out.size());
    if (!output) return 8;
    std::printf("{\"codec_ms_including_init\":%.6f,\"blocks\":%zu}\n",ms,in.size()/(mode=="encode"?64:8));
    return 0;
}
