// Host test: a 3D model's indirect warp computed per vertex by the native
// engine (contracts.hpp warpCoordinate, native/vertex_warp.hpp) equals the GX
// build's per-vertex route (runtime/gx_indirect.hpp evaluateVertexIndirect)
// for the same inputs, bit for bit; and the matrix the native producer reads
// from the material (warp::hardwareMatrix) equals what the GX route decodes
// from the registers J3D writes (J3DGDSetIndTexMtx, planVertexIndirect).
// Then warp_run.hpp, which works out all the vertices of a draw in whole
// numbers: within a 256th and a half of a texel of the warp image, for every
// format, wrap, source and vertex layout, and handed back only where it must be.
// Runner: Tools/3ds/test_native_warp.py.
#include "../runtime/gx_indirect.hpp"
#include "../native/contracts.hpp"
#include "../native/warp_run.hpp"
#include <bit>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

namespace {
using dusk::native::gx::Texture;
using dusk::native::gx::VertexIndirectEffect;
namespace warp = dusk::pica::warp;

// J3DGDSetIndTexMtx's register words, then planVertexIndirect's decoding.
std::array<std::array<float, 3>, 2> registerMatrix(const float (&rows)[2][3], int exponent) {
    std::array<std::uint32_t, 3> words{};
    const int scale = std::int8_t(exponent + 17);
    for (unsigned column = 0; column < 3; ++column) {
        const std::uint32_t a = std::uint32_t(std::int32_t(rows[0][column] * 0x400)) & 0x7ff;
        const std::uint32_t b = std::uint32_t(std::int32_t(rows[1][column] * 0x400)) & 0x7ff;
        words[column] = a | b << 11 | std::uint32_t((scale >> (2 * column)) & (column == 2 ? 1 : 3)) << 22;
    }
    std::array<std::array<float, 3>, 2> out{};
    unsigned bits = 0;
    for (unsigned column = 0; column < 3; ++column) {
        bits |= ((words[column] >> 22) & (column == 2 ? 1 : 3)) << (column * 2);
        for (unsigned row = 0; row < 2; ++row) {
            int coefficient = (words[column] >> (row * 11)) & 2047;
            if (coefficient & 1024) coefficient -= 2048;
            out[row][column] = float(coefficient) / 1024;
        }
    }
    for (auto& row : out)
        for (auto& c : row) c = std::ldexp(c, int(bits) - 17);
    return out;
}

void matrices(std::mt19937& random) {
    std::uniform_real_distribution<float> value(-1.5f, 1.5f);
    std::uniform_int_distribution<int> exponent(-17, 14);
    unsigned checked = 0;
    for (unsigned n = 0; n < 20000; ++n) {
        float rows[2][3];
        for (auto& row : rows)
            for (auto& c : row) c = value(random);
        const int e = exponent(random);
        std::array<std::array<float, 3>, 2> native{};
        assert(warp::hardwareMatrix(rows, e, native));
        const auto reference = registerMatrix(rows, e);
        assert(std::memcmp(&native, &reference, sizeof native) == 0);
        ++checked;
    }
    std::printf("PASS warp matrix: %u matrices equal to the GX register round trip\n", checked);
}

struct Case {
    std::vector<std::uint8_t> texels;
    warp::Image image;
    Texture texture{};
};

Case randomImage(std::mt19937& random) {
    static constexpr unsigned formats[] = {0, 1, 2, 3, 4, 5, 6, 14};
    Case c;
    auto pick = [&](unsigned n) { return unsigned(random() % n); };
    const unsigned format = formats[pick(8)];
    const unsigned width = 1u << (2 + pick(5)), height = 1u << (2 + pick(5));
    const unsigned mips = 1 + pick(3);
    std::size_t bytes = 0;
    for (unsigned level = 0; level < mips; ++level)
        bytes += warp::levelBytes(format, std::max(1u, width >> level), std::max(1u, height >> level));
    c.texels.resize(bytes);
    for (auto& b : c.texels) b = std::uint8_t(random());
    auto& i = c.image;
    i.texels = {c.texels.data(), c.texels.size()};
    i.width = std::uint16_t(width);
    i.height = std::uint16_t(height);
    i.format = std::uint8_t(format);
    i.mipCount = std::uint8_t(mips);
    i.wrapS = std::uint8_t(pick(3));
    i.wrapT = std::uint8_t(pick(3));
    i.minFilter = std::uint8_t(pick(6));
    i.magFilter = std::uint8_t(pick(2));
    const unsigned low = pick(mips), high = low + pick(mips - low);
    i.minLod = float(low);
    i.maxLod = float(high);
    i.lodBias = float(int(pick(9)) - 2) * .5f;
    auto& t = c.texture;
    t.image = i.texels;
    t.width = i.width;
    t.height = i.height;
    t.format = i.format;
    t.wrapS = i.wrapS;
    t.wrapT = i.wrapT;
    t.minFilter = i.minFilter;
    t.magFilter = i.magFilter;
    t.mipCount = i.mipCount;
    t.minLod = std::uint8_t(low);
    t.maxLod = std::uint8_t(high);
    t.lodBias = i.lodBias;
    assert(warp::valid(i) == dusk::native::gx::validIndirectImage(t));
    return c;
}

void vertices(std::mt19937& random) {
    std::uniform_real_distribution<float> uv(-3.f, 3.f), row(-2.f, 2.f), matrix(-1.f, 1.f);
    unsigned long long compared = 0, refused = 0;
    for (unsigned n = 0; n < 4000; ++n) {
        auto image = randomImage(random);
        if (!warp::valid(image.image)) continue;
        dusk::pica::UnitWarp w;
        w.setImage(image.image);
        float rows[2][3];
        for (auto& r : rows)
            for (auto& c : r) c = matrix(random);
        const int exponent = int(random() % 12) - 6;
        assert(warp::hardwareMatrix(rows, exponent, w.effect.matrix));
        const unsigned scaleS = random() % 9, scaleT = random() % 9;
        w.effect.sourceScale = {std::ldexp(1.f, -int(scaleS)), std::ldexp(1.f, -int(scaleT))};
        w.effect.bias = random() % 8;
        // The warp coordinate: a UV channel (MTX2x4 from TEX0..2), or the
        // posed position through a mode 9 matrix, 2x4 or 3x4 (divided by q).
        const unsigned kind = random() % 3;
        w.source = kind ? std::uint8_t(dusk::pica::UnitWarp::posedSource) : std::uint8_t(random() % 3);
        w.projective = kind == 2;
        for (auto& r : w.rows)
            for (auto& c : r) c = row(random);
        if (!kind) {
            w.rows[0][3] = w.rows[1][3] = 0;
            w.rows[2] = {0, 0, 1, 0};
        } else if (kind == 2) w.rows[2][3] = std::abs(w.rows[2][3]) + 2.f; // Mostly in front.
        dusk::pica::Palette palette;
        palette.count = 2;
        for (auto& r : palette.position)
            for (auto& c : r) c = row(random);
        w.width = std::uint16_t(1u << (3 + random() % 7));
        w.height = std::uint16_t(1u << (3 + random() % 7));
        dusk::pica::UvTransform base;
        base.source = random() % 3;
        for (auto& r : base.rows)
            for (auto& c : r) c = row(random);
        // The GX route's effect for the same stage (planVertexIndirect).
        VertexIndirectEffect effect;
        effect.source = image.texture;
        effect.matrix = w.effect.matrix;
        effect.sourceScale = w.effect.sourceScale;
        effect.baseScale = {float(w.width), float(w.height)};
        effect.bias = w.effect.bias;
        effect.enabled = true;
        Texture destination{};
        destination.width = w.width;
        destination.height = w.height;
        for (unsigned k = 0; k < 64; ++k) {
            dusk::pica::Vertex v;
            for (auto& channel : v.uv) channel = {uv(random), uv(random)};
            v.position = {uv(random), uv(random), uv(random)};
            const unsigned split = random() % 256;
            v.boneRows = {0, 3, 0, 0};
            v.weights = {std::uint8_t(split), std::uint8_t(255 - split), 0, 0};
            std::array<float, 3> posed{};
            assert(dusk::pica::posedPosition(palette, v, posed));
            float s = 0, t = 0;
            const bool native = dusk::pica::warpCoordinate(w, w.image(), base, v, posed, s, t);
            // The coordinates GX generates for the two stages: the unit's
            // MTX2x4 from a UV channel (q = 1); the warp's from its source,
            // q from the third row for an MTX3x4.
            auto apply = [&](const dusk::pica::UvTransform& x, unsigned r) {
                const auto& c = v.uv[x.source];
                return x.rows[r][0] * c[0] + x.rows[r][1] * c[1] + x.rows[r][2];
            };
            std::array<float, 4> in{};
            if (w.source < 3) in = {v.uv[w.source][0], v.uv[w.source][1], 1, 0};
            else in = {posed[0], posed[1], posed[2], 1};
            auto dot = [&](unsigned r) {
                return w.rows[r][0] * in[0] + w.rows[r][1] * in[1] + w.rows[r][2] * in[2] + w.rows[r][3] * in[3];
            };
            const std::array<float, 3> source{dot(0), dot(1), w.projective ? dot(2) : 1.f};
            const std::array<float, 3> unit{apply(base, 0), apply(base, 1), 1};
            std::array<float, 2> out{};
            const bool reference =
                dusk::native::gx::evaluateVertexIndirect(effect, source, unit, w.projective, false, destination, out);
            assert(native == reference);
            if (!native) {
                ++refused;
                continue;
            }
            assert(std::bit_cast<std::uint32_t>(s) == std::bit_cast<std::uint32_t>(out[0]));
            assert(std::bit_cast<std::uint32_t>(t) == std::bit_cast<std::uint32_t>(out[1]));
            ++compared;
        }
    }
    assert(compared > 100000);
    std::printf("PASS warp vertices: %llu vertices bit-identical to gx::evaluateVertexIndirect (%llu refused by both)\n",
                compared, refused);
}

// warp_run::draw against warpCoordinate and warpOffset over whole draws.
struct Counts {
    unsigned long long vertices = 0;
    unsigned draws = 0, filter = 0, sides = 0, places = 0;
    std::array<unsigned, 16> format{};
    double worst = 0;  // of what the tolerance allows
};
void draw(std::mt19937& random, Counts& counts, bool usual) {
    using namespace dusk::pica;
    auto pick = [&](unsigned n) { return unsigned(random() % n); };
    std::uniform_real_distribution<float> uv(-3.f, 3.f), row(-2.f, 2.f), matrix(-1.f, 1.f);
    auto image = randomImage(random);
    if (usual) {  // As every warp of the disc: weighted, its first level.
        image.image.minFilter = pick(2) ? 1 : 5;
        image.image.magFilter = 1;
        image.image.minLod = 0;
        image.image.lodBias = -float(pick(3));
    }
    if (pick(8) == 0) {  // The title's: no power of two (one level).
        auto& i = image.image;
        i.width = std::uint16_t(1 + pick(90));
        i.height = std::uint16_t(1 + pick(90));
        i.mipCount = 1;
        i.minLod = i.maxLod = 0;
        if (pick(4)) i.wrapS = i.wrapT = 0;
        image.texels.resize(warp::levelBytes(i.format, i.width, i.height));
        for (auto& b : image.texels) b = std::uint8_t(random());
        i.texels = {image.texels.data(), image.texels.size()};
    }
    if (!warp::valid(image.image)) return;
    UnitWarp w;
    w.setImage(image.image);
    float rows[2][3];
    for (auto& r : rows)
        for (auto& c : r) c = matrix(random);
    assert(warp::hardwareMatrix(rows, int(random() % 12) - 6, w.effect.matrix));
    w.effect.sourceScale = {std::ldexp(1.f, -int(pick(4))), std::ldexp(1.f, -int(pick(4)))};
    w.effect.bias = pick(4) ? 7 : pick(8);
    const unsigned kind = pick(4);  // 0 and 1: a UV channel; 2: posed; 3: posed and divided.
    w.source = kind > 1 ? std::uint8_t(UnitWarp::posedSource) : std::uint8_t(pick(3));
    w.projective = kind == 3;
    for (auto& r : w.rows)
        for (auto& c : r) c = row(random);
    if (kind < 2) {
        w.rows[0][3] = w.rows[1][3] = 0;
        w.rows[2] = {0, 0, 1, 0};
        // A scroll that never comes back to zero.
        if (pick(4) == 0 && image.image.wrapS && image.image.wrapT)
            w.rows[0][2] += float(40000 - int(pick(80000))), w.rows[1][2] += float(40000 - int(pick(80000)));
    } else if (kind == 3) w.rows[2][3] = pick(12) ? 40.f : -40.f;  // In front, or behind.
    if (pick(24) == 0) w.rows[pick(2)][pick(2)] = pick(2) ? 3.0e8f : std::numeric_limits<float>::quiet_NaN();
    // About the 2^14 texels the run can hold, on either side of it.
    if (pick(12) == 0) {
        const float far = std::ldexp(1.f, 4 + pick(10));
        for (unsigned c : {0, 1}) w.rows[pick(2)][c] *= far;
    }
    Palette palette;
    palette.count = 1 + pick(3);
    for (auto& r : palette.position)
        for (auto& c : r) c = row(random);
    w.width = std::uint16_t(1u << (3 + pick(7)));
    w.height = std::uint16_t(1u << (3 + pick(7)));
    UvTransform base;
    base.source = pick(3);
    for (auto& r : base.rows)
        for (auto& c : r) c = row(random);
    const bool offset = pick(3) == 0;
    GeometryInfo info;
    info.vertices = 1 + pick(200);
    info.zeroUV = pick(3) == 0;
    info.rigidFirst = palette.count == 1;
    std::vector<Vertex> v(info.vertices);
    for (auto& x : v) {
        for (auto& channel : x.uv) channel = {uv(random), uv(random)};
        if (info.zeroUV) x.uv[1] = x.uv[2] = {0, 0};
        x.position = {uv(random), uv(random), uv(random)};
        if (palette.count == 1) continue;
        const unsigned split = pick(256), other = 3 * pick(palette.count);
        x.boneRows = {0, std::uint8_t(other), 0, 0};
        x.weights = {std::uint8_t(split), std::uint8_t(255 - split), 0, 0};
    }
    std::vector<std::byte> packed(zero_uv::stride * v.size());
    if (info.zeroUV) zero_uv::store(packed.data(), std::as_bytes(std::span(v)));
    const auto* data = info.zeroUV ? reinterpret_cast<const Vertex*>(packed.data()) : v.data();
    const unsigned step = 2 * (1 + pick(2));
    std::vector<float> out(std::size_t(step) * v.size(), -77.f);
    const bool run = warp_run::draw(w, w.image(), offset ? nullptr : &base, palette, data, info, out.data(), step);

    // What must come back: how the image is read, its sides, then the places.
    const auto& i = image.image;
    const float lod = warp::vertexLod(i);
    const bool blended = i.minFilter >= 4 && lod > std::floor(lod) && lod > 0;
    const bool weighted = lod <= 0 ? i.magFilter : i.minFilter & 1;
    const unsigned level = lod <= 0 ? 0 : i.minFilter >= 4 ? unsigned(lod) : unsigned(std::floor(lod + .5f));
    const unsigned width = std::max(1u, unsigned(i.width) >> level), height = std::max(1u, unsigned(i.height) >> level);
    auto two = [](unsigned n) { return (n & (n - 1)) == 0; };
    if (blended || !weighted) {
        assert(!run);
        ++counts.filter;
        return;
    }
    if ((i.wrapS && !two(width)) || (i.wrapT && !two(height))) {
        assert(!run);
        ++counts.sides;
        return;
    }
    bool possible = true, sure = true;
    for (unsigned n = 0; n < v.size(); ++n) {
        std::array<float, 3> posed{};
        assert(posedPosition(palette, v[n], posed));
        float s = 0, t = 0;
        const bool reference = offset ? warpOffset(w, w.image(), v[n], posed, s, t)
                                      : warpCoordinate(w, w.image(), base, v[n], posed, s, t);
        possible &= reference;
        if (!reference) continue;
        // How far the place may be off, in texels: a 256th and a half, and
        // what single precision makes of the sums before the division.
        const std::array<float, 4> in = w.source < 3 ? std::array<float, 4>{v[n].uv[w.source][0], v[n].uv[w.source][1], 1, 0}
                                                     : std::array<float, 4>{posed[0], posed[1], posed[2], 1};
        float ws, wt;
        assert(warpSource(w, v[n], posed, ws, wt));
        double q = 1, terms[2]{}, error[2];
        if (w.projective) {
            q = 0;
            for (unsigned c = 0; c < 4; ++c) q += double(w.rows[2][c]) * in[c];
        }
        for (unsigned r = 0; r < 2; ++r) {
            const double at = double(r ? wt : ws) * w.effect.sourceScale[r] * (r ? height : width);
            // Past what the run can hold, and near it, either answer is right.
            const double scroll = w.source < 3 && (r ? i.wrapT : i.wrapS) ? w.rows[r][2] * w.effect.sourceScale[r] * (r ? height : width) : 0;
            if (std::abs(at - scroll) > 16000) sure = false;
            if (std::abs(at - scroll) > 16800) possible = false;
            for (unsigned c = 0; c < 4; ++c) terms[r] += std::abs(double(w.rows[r][c]) * in[c]) * (kind > 1 ? 40 : 1);
            error[r] = 1.5 / 256 + terms[r] / q * w.effect.sourceScale[r] * (r ? height : width) * 0x1p-21;
        }
        if (!run) continue;
        for (unsigned axis = 0; axis < 2; ++axis) {
            double allowed = 0;
            for (unsigned c = 0; c < 3; ++c) allowed += std::abs(w.effect.matrix[axis][c]) * 255 * (error[0] + error[1]);
            allowed /= axis ? w.height : w.width;
            const double got = out[n * step + axis], want = axis ? t : s;
            allowed += (std::abs(want) + 24) * 0x1p-20;
            const double off = std::abs(got - want);
            assert(off <= allowed);
            counts.worst = std::max(counts.worst, off / allowed);
        }
        for (unsigned k = 2; k < step; ++k) assert(out[n * step + k] == -77.f);
    }
    if (!run) {
        assert(!possible || !sure);
        ++counts.places;
        return;
    }
    assert(possible);
    counts.vertices += v.size();
    ++counts.draws;
    ++counts.format[i.format];
}
void runs(std::mt19937& random) {
    Counts counts;
    for (unsigned n = 0; n < 6000; ++n) draw(random, counts, n % 4 != 0);
    for (unsigned format : {0, 1, 2, 3, 4, 5, 6, 14}) assert(counts.format[format] > 150);
    assert(counts.filter > 100 && counts.sides > 20 && counts.places > 100);
    std::printf("PASS warp runs: %u draws, %llu vertices, the worst at %.2f of what a texel's 256th and a half allows; "
                "handed back: %u for their filter, %u for their sides, %u for a vertex\n",
                counts.draws, counts.vertices, counts.worst, counts.filter, counts.sides, counts.places);
}

// warp::meanOf: every texel of an image up to 16 by 16; of a larger one, as
// near the mean of all of them as that many texels at random would be.
void means(std::mt19937& random) {
    unsigned checked = 0;
    float worst = 0;
    for (const unsigned format : {0u, 1u, 2u, 3u, 4u, 5u, 6u, 14u})
        for (const unsigned width : {4u, 8u, 16u, 24u, 64u, 128u})
            for (const unsigned height : {4u, 8u, 16u, 40u, 128u}) {
                std::vector<std::uint8_t> bytes(warp::levelBytes(format, width, height));
                for (auto& b : bytes) b = std::uint8_t(random());
                warp::Image i;
                i.texels = bytes;
                i.width = std::uint16_t(width);
                i.height = std::uint16_t(height);
                i.format = std::uint8_t(format);
                std::array<double, 3> sum{}, squares{};
                for (unsigned y = 0; y < height; ++y)
                    for (unsigned x = 0; x < width; ++x) {
                        const auto abg = warp::texel(i, x, y);
                        for (unsigned c = 0; c < 3; ++c) { sum[c] += abg[c]; squares[c] += double(abg[c]) * abg[c]; }
                    }
                const auto mean = warp::meanOf(i);
                const unsigned taken = std::min(width, 16u) * std::min(height, 16u);
                for (unsigned c = 0; c < 3; ++c) {
                    const double whole = sum[c] / (width * height), stray = std::sqrt(std::max(0.0, squares[c] / (width * height) - whole * whole));
                    const double room = taken == width * height ? .01 : 5 * stray / std::sqrt(double(taken)) + .01;
                    assert(std::fabs(mean.value[c] - whole) <= room && std::fabs(mean.stray[c] - stray) <= room);
                    worst = std::max(worst, float(std::fabs(mean.value[c] - whole)));
                    ++checked;
                }
            }
    std::printf("means of whole images: %u, at most %.1f of 255 from the mean of every texel\n", checked, worst);
}
}  // namespace

int main() {
    std::mt19937 random(20261216);
    matrices(random);
    means(random);
    vertices(random);
    runs(random);
}
