#pragma once
// Indirect warps of the native 2D (J2D materials with an indirect stage) as
// the GX translator drew them: the warp image is sampled on the CPU at each
// vertex and the warped stage's coordinate moves by the matrix times that
// sample, interpolated between the vertices (runtime/gx_indirect.hpp, its
// "Tier D" vertex route: evaluateVertexIndirect and the samplers below are
// that file's arithmetic, without the translator's register state). Between
// the vertices the original's per-pixel distortion is not reproduced; this
// is the picture the GX build showed.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace dusk::pica::warp {
// The warp image: GX texels of all its levels and its sampler.
struct Image {
    std::span<const std::uint8_t> texels;
    std::uint16_t width{}, height{};
    std::uint8_t format{}, mipCount{1}, wrapS{}, wrapT{}, minFilter{}, magFilter{};
    float minLod{}, maxLod{}, lodBias{};
};
// One indirect stage: the warp image's coordinate scale (2^-n per axis), the
// bias of each of the three samples (S, T, U: -128) and the matrix in texels
// of the warped image per sample unit.
struct Effect {
    std::array<std::array<float, 3>, 2> matrix{};
    std::array<float, 2> sourceScale{1, 1};
    unsigned bias{};
};
struct Tile { unsigned width, height, bytes; };
constexpr Tile tileOf(unsigned format) {
    return format == 0 || format == 14 ? Tile{8, 8, 32} : format == 1 || format == 2 ? Tile{8, 4, 32}
         : format == 6 ? Tile{4, 4, 64} : Tile{4, 4, 32};
}
// I4, I8, IA4, IA8, RGB565, RGB5A3, RGBA8 and CMPR (palettes refused).
constexpr bool imageFormat(unsigned format) { return format <= 6 || format == 14; }
inline std::size_t levelBytes(unsigned format, unsigned width, unsigned height) {
    // tileOf's sides as powers of two: asked for several times a draw, and the ARM11 divides in software.
    const unsigned across = format <= 2 || format == 14 ? 3 : 2, down = format == 0 || format == 14 ? 3 : 2;
    return (std::size_t((width + (1u << across) - 1) >> across) * ((height + (1u << down) - 1) >> down)) << (format == 6 ? 6 : 5);
}
inline bool valid(const Image& t) {
    if (!t.width || !t.height || t.wrapS > 2 || t.wrapT > 2 || !t.mipCount || t.mipCount > 8 || t.minFilter > 5 ||
        t.magFilter > 1 || t.minLod > t.maxLod || t.maxLod >= t.mipCount || !std::isfinite(t.lodBias)) return false;
    if (!imageFormat(t.format)) return false;
    std::size_t bytes = 0;
    for (unsigned level = 0; level < t.mipCount; ++level)
        bytes += levelBytes(t.format, std::max(1u, unsigned(t.width) >> level), std::max(1u, unsigned(t.height) >> level));
    return t.texels.size() >= bytes;
}
// One texel (x, y inside its level) as .abg in expanded byte units.
inline std::array<float, 3> texel(const Image& t, unsigned x, unsigned y) {
    const auto shape = tileOf(t.format);
    const auto tile = ((y / shape.height) * ((t.width + shape.width - 1) / shape.width) + x / shape.width) * shape.bytes;
    const unsigned at = (y % shape.height) * shape.width + x % shape.width;
    auto half = [&](std::size_t offset) { return (unsigned(t.texels[offset]) << 8) | t.texels[offset + 1]; };
    float a, i;
    if (t.format == 0) { const auto byte = t.texels[tile + at / 2]; a = i = ((at & 1) ? byte & 15 : byte >> 4) * 17; }
    else if (t.format == 1) { a = i = t.texels[tile + at]; }
    else if (t.format == 2) { const auto byte = t.texels[tile + at]; a = (byte >> 4) * 17; i = (byte & 15) * 17; }
    else if (t.format == 4) {
        const unsigned value = half(tile + at * 2), b = value & 31, g = (value >> 5) & 63;
        return {255, float((b << 3) | (b >> 2)), float((g << 2) | (g >> 4))};
    } else if (t.format == 5) {
        const unsigned value = half(tile + at * 2);
        if (value & 0x8000) {
            const unsigned b = value & 31, g = (value >> 5) & 31;
            return {255, float((b << 3) | (b >> 2)), float((g << 3) | (g >> 2))};
        }
        const unsigned alpha = value >> 12;
        return {float((alpha << 5) | (alpha << 2) | (alpha >> 1)), float((value & 15) * 17), float(((value >> 4) & 15) * 17)};
    } else if (t.format == 6) {
        return {float(t.texels[tile + at * 2]), float(t.texels[tile + at * 2 + 33]), float(t.texels[tile + at * 2 + 32])};
    } else if (t.format == 14) {
        const std::size_t block = tile + (((y % 8) / 4) * 2 + (x % 8) / 4) * 8;
        const unsigned c0 = half(block), c1 = half(block + 2);
        const unsigned index = (t.texels[block + 4 + y % 4] >> (6 - 2 * (x % 4))) & 3;
        auto channels = [](unsigned value) {
            const unsigned b = value & 31, g = (value >> 5) & 63;
            return std::array<unsigned, 2>{(b << 3) | (b >> 2), (g << 2) | (g >> 4)};
        };
        const auto p0 = channels(c0), p1 = channels(c1);
        auto blend = [&](unsigned x0, unsigned x1) { return c0 > c1 ? (5 * x0 + 3 * x1) / 8 : (x0 + x1) / 2; };
        if (index == 0) return {255, float(p0[0]), float(p0[1])};
        if (index == 1) return {255, float(p1[0]), float(p1[1])};
        if (index == 2) return {255, float(blend(p0[0], p1[0])), float(blend(p0[1], p1[1]))};
        return {c0 > c1 ? 255.f : 0.f, float(blend(p1[0], p0[0])), float(blend(p1[1], p0[1]))};
    } else { a = t.texels[tile + at * 2]; i = t.texels[tile + at * 2 + 1]; }
    return std::array<float, 3>{a, i, i};
}
inline bool sampleLevel(const Image& t, float u, float v, std::array<float, 3>& abg) {
    if (!std::isfinite(u) || !std::isfinite(v)) return false;
    auto axis = [](double value, unsigned size, unsigned wrap) {
        if (!wrap) return std::clamp(value, 0.0, 1.0) * size;
        const double period = wrap == 2 ? 2 : 1;
        value = std::fmod(value, period); if (value < 0) value += period;
        return value * size;
    };
    auto index = [](int value, unsigned size, unsigned wrap) {
        if (!wrap) return std::clamp(value, 0, int(size) - 1);
        const int period = int(size) * (wrap == 2 ? 2 : 1);
        value %= period; if (value < 0) value += period;
        return wrap == 2 && value >= int(size) ? period - 1 - value : value;
    };
    auto pixel = [&](int x, int y) {
        return texel(t, unsigned(index(x, t.width, t.wrapS)), unsigned(index(y, t.height, t.wrapT)));
    };
    const double x = axis(u, t.width, t.wrapS), y = axis(v, t.height, t.wrapT);
    if (!t.magFilter) { abg = pixel(int(std::floor(x)), int(std::floor(y))); return true; }
    const int ix = int(std::floor(x - .5)), iy = int(std::floor(y - .5));
    const float fx = x - .5 - ix, fy = y - .5 - iy;
    const auto a = pixel(ix, iy), b = pixel(ix + 1, iy), c = pixel(ix, iy + 1), d = pixel(ix + 1, iy + 1);
    for (unsigned n = 0; n < 3; ++n) abg[n] = (a[n] * (1 - fx) + b[n] * fx) * (1 - fy) + (c[n] * (1 - fx) + d[n] * fx) * fy;
    return true;
}
// No derivatives at a vertex: LOD zero without mipmaps, else the authored
// bias inside the authored clamps.
inline float vertexLod(const Image& t) { return t.minFilter < 2 ? 0 : std::clamp(t.lodBias, t.minLod, t.maxLod); }
inline Image level(const Image& t, unsigned selected) {
    auto image = t; std::size_t offset = 0;
    for (unsigned n = 0; n < selected; ++n) {
        offset += levelBytes(t.format, image.width, image.height);
        image.width = std::uint16_t(std::max(1u, unsigned(image.width) / 2));
        image.height = std::uint16_t(std::max(1u, unsigned(image.height) / 2));
    }
    image.texels = image.texels.subspan(offset);
    return image;
}
inline bool sample(const Image& t, float u, float v, std::array<float, 3>& abg) {
    const float lod = vertexLod(t);
    const bool blend = t.minFilter >= 4;
    const unsigned low = blend ? unsigned(lod) : unsigned(std::floor(lod + .5f));
    auto at = [&](unsigned selected, std::array<float, 3>& result) {
        auto image = level(t, selected);
        image.magFilter = lod <= 0 ? t.magFilter : (t.minFilter & 1);
        return sampleLevel(image, u, v, result);
    };
    if (!at(low, abg)) return false;
    if (blend && lod > low) {
        std::array<float, 3> high;
        if (!at(low + 1, high)) return false;
        const float fraction = lod - low;
        for (unsigned c = 0; c < 3; ++c) abg[c] += (high[c] - abg[c]) * fraction;
    }
    return true;
}
// The authored matrix as the hardware holds it (GXSetIndTexMtx: entries in
// 1/1024 steps, eleven bits; the exponent biased by 17).
inline bool hardwareMatrix(const float (&rows)[2][3], int exponent, std::array<std::array<float, 3>, 2>& out) {
    if (exponent < -17 || exponent > 46) return false;
    exponent = ((exponent + 17) & 31) - 17; // five bits of scale in the registers
    for (unsigned row = 0; row < 2; ++row)
        for (unsigned column = 0; column < 3; ++column) {
            const double v = double(rows[row][column]) * 1024;
            if (!std::isfinite(v) || v < -2147483648.0 || v > 2147483647.0) return false;
            int coefficient = int(std::uint32_t(std::int32_t(v)) & 2047u);
            if (coefficient & 1024) coefficient -= 2048;
            out[row][column] = std::ldexp(float(coefficient) / 1024, exponent);
        }
    return true;
}
// Source: the warp image's coordinate at the vertex; base: the warped
// stage's coordinate; size: the warped stage's image. Output: the moved
// coordinate (normalized).
inline bool evaluate(const Effect& e, const Image& source, float s, float t, float baseS, float baseT,
                     unsigned width, unsigned height, float& outS, float& outT) {
    std::array<float, 3> sampled;
    if (!sample(source, s * e.sourceScale[0], t * e.sourceScale[1], sampled)) return false;
    for (unsigned c = 0; c < 3; ++c) if (e.bias & (1u << c)) sampled[c] -= 128;
    const float base[2] = {baseS, baseT};
    float out[2];
    for (unsigned axis = 0; axis < 2; ++axis) {
        float texelAt = base[axis] * float(axis ? height : width);
        for (unsigned c = 0; c < 3; ++c) texelAt += e.matrix[axis][c] * sampled[c];
        out[axis] = texelAt / float(axis ? height : width) * 1.0f;
        if (!std::isfinite(out[axis])) return false;
    }
    outS = out[0]; outT = out[1];
    return true;
}
// What an image gives on average (.abg) and how far its texels stray from that
// (one standard deviation), from at most 16 by 16 of them all over its first
// level. The rows and columns are not in line: a pattern repeats in steps.
struct Mean { std::array<float, 3> value{}, stray{}; };
inline Mean meanOf(const Image& t) {
    const unsigned across = std::min<unsigned>(t.width, 16), down = std::min<unsigned>(t.height, 16);
    const unsigned stepX = t.width / across, stepY = t.height / down;
    Mean out;
    for (unsigned y = 0; y < down; ++y)
        for (unsigned x = 0; x < across; ++x) {
            const auto abg = texel(t, x * stepX + ((y * 3) & (stepX - 1)), y * stepY + ((x * 5) & (stepY - 1)));
            for (unsigned c = 0; c < 3; ++c) { out.value[c] += abg[c]; out.stray[c] += abg[c] * abg[c]; }
        }
    const float share = 1.f / float(across * down);
    for (unsigned c = 0; c < 3; ++c) {
        out.value[c] *= share;
        out.stray[c] = std::sqrt(std::max(0.f, out.stray[c] * share - out.value[c] * out.value[c]));
    }
    return out;
}
// Where the warp of a whole image moves a coordinate on average, in repeats of
// the warped image, and (stray) how far at most its places are from that.
struct Move { std::array<float, 2> offset{}, stray{}; };
inline Move moveOf(const Effect& e, const Mean& image, unsigned width, unsigned height) {
    Move out;
    for (unsigned axis = 0; axis < 2; ++axis) {
        for (unsigned c = 0; c < 3; ++c) {
            out.offset[axis] += e.matrix[axis][c] * (image.value[c] - (e.bias & (1u << c) ? 128.f : 0.f));
            out.stray[axis] += std::fabs(e.matrix[axis][c]) * image.stray[c];
        }
        const float repeat = 1.f / float(axis ? height : width);
        out.offset[axis] *= repeat; out.stray[axis] *= repeat;
    }
    return out;
}
}
