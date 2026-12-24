#pragma once
// Mac-only: from which distance on do lists of fewer triangles look like the
// whole model (native/LEVEL_MAP_FORMAT.md)?
//
// Both are drawn from twelve sides, each in another pose, with the bank's own
// images, fragment stages and alpha test, on a grid finer than any pixel asked
// for: a pixel of any size is the mean of a square of its points. The measure is
// the model itself. A list may stand for it from the size of a pixel on where it
// changes no more than half a pixel's movement of the whole model does: over all
// the picture, in the worst 3x3 pixels, and by up to half as much again in the
// worst one. Once in colours, over a ground of the model's own mean colour, and
// once in what is covered, for a ground of any other. Two dozen sides between the
// twelve, in other poses, allow half as much again. And from none of them may
// anything that shows come or go a pixel away from the rest: a thin leg, a handle.
#include "mesh_levels.hpp"
#include "native/texture_pack.hpp"
#include <limits>

namespace dusk::look {
using levels::Place, levels::dot, levels::length, levels::cross, levels::operator+, levels::operator-, levels::operator*;
using Rgba = std::array<float, 4>;
using Lists = std::vector<std::vector<levels::Triangle>>; // the triangles of each mesh

struct Image {
    struct Level { int width, height; std::vector<Rgba> texels; }; // rows from the bottom up, as coordinates count
    std::vector<Level> levels;
};
// The 4x4 texels of an ETC1 block, as the PICA keeps it: a little-endian word.
inline std::array<Rgba, 16> etc1(const std::uint8_t* block, const std::uint8_t* alpha) {
    static constexpr int table[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
    std::uint64_t word = 0;
    for (int n = 7; n >= 0; --n) word = word << 8 | block[n];
    const auto bits = [&](int at, int count) { return int(word >> at & ((1u << count) - 1)); };
    const bool flip = bits(32, 1), differential = bits(33, 1);
    int base[2][3];
    for (int c = 0; c < 3; ++c) {
        const int at = 56 - 8 * c;
        if (differential) {
            const int first = bits(at + 3, 5), step = bits(at, 3), second = first + (step < 4 ? step : step - 8);
            base[0][c] = first << 3 | first >> 2;
            base[1][c] = second << 3 | second >> 2;
        } else { base[0][c] = bits(at + 4, 4) * 17; base[1][c] = bits(at, 4) * 17; }
    }
    std::array<Rgba, 16> out;
    for (int x = 0; x < 4; ++x) for (int y = 0; y < 4; ++y) {
        const int n = 4 * x + y, half = (flip ? y : x) >= 2, much = table[bits(half ? 34 : 37, 3)][bits(n, 1)];
        auto& texel = out[std::size_t(4 * y + x)];
        for (int c = 0; c < 3; ++c) texel[std::size_t(c)] = float(std::clamp(base[half][c] + (bits(n + 16, 1) ? -much : much), 0, 255)) / 255;
        texel[3] = alpha ? float(alpha[n / 2] >> (n & 1 ? 4 : 0) & 15) / 15 : 1;
    }
    return out;
}
inline Image decode(const pica::TextureView& view) {
    using enum pica::TextureFormat;
    const auto format = view.image.format;
    const auto* at = reinterpret_cast<const std::uint8_t*>(view.payload.data());
    Image out;
    for (unsigned n = 0; n < view.image.mipLevels; ++n) {
        Image::Level level{view.image.width >> n, view.image.height >> n, {}};
        level.texels.resize(std::size_t(level.width * level.height));
        const auto texel = [&](int x, int y) -> Rgba& { return level.texels[std::size_t((level.height - 1 - y) * level.width + x)]; };
        for (int top = 0; top < level.height; top += 8) for (int left = 0; left < level.width; left += 8) {
            if (format == pica::TextureFormat::etc1 || format == etc1a4) {
                for (int q = 0; q < 4; ++q) {
                    const auto* alpha = format == etc1a4 ? at : nullptr;
                    at += alpha ? 8 : 0;
                    const auto block = look::etc1(at, alpha);
                    at += 8;
                    for (int k = 0; k < 16; ++k) texel(left + 4 * (q & 1) + k % 4, top + 4 * (q >> 1) + k / 4) = block[std::size_t(k)];
                }
                continue;
            }
            for (int k = 0; k < 64; ++k) { // the bits of x and y in turn
                const int x = (k & 1) | (k >> 1 & 2) | (k >> 2 & 4), y = (k >> 1 & 1) | (k >> 2 & 2) | (k >> 3 & 4);
                const auto five = [](int v) { v &= 31; return float(v << 3 | v >> 2) / 255; };
                const int low = at[0], wide = format == l8 || format == la4 ? 0 : at[0] | at[1] << 8;
                auto& t = texel(left + x, top + y);
                switch (format) {
                case rgba8: t = {float(at[3]) / 255, float(at[2]) / 255, float(at[1]) / 255, float(at[0]) / 255}; at += 4; break;
                case rgb565: { const int g = wide >> 5 & 63; t = {five(wide >> 11), float(g << 2 | g >> 4) / 255, five(wide), 1}; at += 2; break; }
                case rgba5551: t = {five(wide >> 11), five(wide >> 6), five(wide >> 1), float(wide & 1)}; at += 2; break;
                case la8: { const float l = float(at[1]) / 255; t = {l, l, l, float(at[0]) / 255}; at += 2; break; }
                case l8: { const float l = float(low) / 255; t = {l, l, l, 1}; ++at; break; }
                default: { const float l = float(low >> 4) / 15; t = {l, l, l, float(low & 15) / 15}; ++at; } // la4
                }
            }
        }
        out.levels.push_back(std::move(level));
    }
    return out;
}
inline int wrapped(pica::Wrap how, int i, int n) {
    if (how == pica::Wrap::clamp) return std::clamp(i, 0, n - 1);
    if (how == pica::Wrap::repeat) return (i % n + n) % n;
    i = (i % (2 * n) + 2 * n) % (2 * n);
    return i < n ? i : 2 * n - 1 - i;
}
// Bilinear, from the nearest mip level: 2^detail of the first one's texels a point.
inline Rgba sample(const Image& image, const pica::Sampler& how, double u, double v, double detail) {
    const auto& level = image.levels[std::size_t(std::clamp(int(std::floor(detail + .5)), 0, int(image.levels.size()) - 1))];
    const double x = u * level.width - .5, y = v * level.height - .5;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const float a = float(x - i), b = float(y - j);
    Rgba out{};
    for (int k = 0; k < 4; ++k) {
        const auto& t = level.texels[std::size_t(wrapped(how.wrapT, j + k / 2, level.height) * level.width + wrapped(how.wrapS, i + k % 2, level.width))];
        const float share = (k % 2 ? a : 1 - a) * (k / 2 ? b : 1 - b);
        for (unsigned c = 0; c < 4; ++c) out[c] += share * t[c];
    }
    return out;
}

// A draw of the model: a mesh with a material, whose live colours are in its stages.
struct Part {
    unsigned mesh{};
    pica::Material state;
    std::array<pica::Sampler, 3> samplers;
    std::array<const Image*, 3> images{}; // of the units in use
    bool lit{};
    float light{1}; // on the vertex colours of a lit one
};
inline float unit(float v) { return std::clamp(v, 0.f, 1.f); }
// The PICA's fragment stages; false: the alpha test drops the point.
inline bool shade(const pica::Material& state, const Rgba& primary, const std::array<Rgba, 3>& texture, Rgba& out) {
    using pica::Source; using pica::Combine;
    const auto packed = [](std::uint32_t c) { return Rgba{float(c & 255) / 255, float(c >> 8 & 255) / 255, float(c >> 16 & 255) / 255, float(c >> 24) / 255}; };
    const auto mix = [](Combine how, float a, float b, float c) {
        switch (how) {
        case Combine::modulate: return a * b;
        case Combine::add: return a + b;
        case Combine::addSigned: return a + b - .5f;
        case Combine::interpolate: return a * c + b * (1 - c);
        case Combine::subtract: return a - b;
        case Combine::multiplyAdd: return a * b + c;
        case Combine::addMultiply: return unit(a + b) * c;
        default: return a;
        }
    };
    Rgba previous = primary, next = packed(state.bufferColor), buffer = next;
    for (unsigned n = 0; n < state.stageCount; ++n) {
        const auto& s = state.stages[n];
        const auto constant = packed(s.constant);
        const auto from = [&](Source source) -> const Rgba& {
            switch (source) {
            case Source::primary: return primary;
            case Source::texture0: return texture[0];
            case Source::texture1: return texture[1];
            case Source::texture2: return texture[2];
            case Source::constant: return constant;
            case Source::buffer: return buffer;
            default: return previous;
            }
        };
        std::array<Rgba, 3> in;
        for (unsigned i = 0; i < 3; ++i) {
            // Both lists of operands: the thing itself, one minus it, the next thing ...
            const int rgb = int(s.rgbOperand[i]), alpha = int(s.alphaOperand[i]);
            const auto &c = from(s.rgb[i]), &a = from(s.alpha[i]);
            for (unsigned k = 0; k < 3; ++k) { const float v = rgb < 2 ? c[k] : rgb < 4 ? c[3] : c[unsigned(rgb - 4) / 2]; in[i][k] = rgb & 1 ? 1 - v : v; }
            const float v = alpha < 2 ? a[3] : a[unsigned(alpha - 2) / 2];
            in[i][3] = alpha & 1 ? 1 - v : v;
        }
        Rgba r;
        for (unsigned k = 0; k < 3; ++k) r[k] = mix(s.rgbFunction, in[0][k], in[1][k], in[2][k]);
        if (s.rgbFunction == Combine::dot3) {
            float d = 0;
            for (unsigned k = 0; k < 3; ++k) d += 4 * (in[0][k] - .5f) * (in[1][k] - .5f);
            r = {d, d, d, 0};
        }
        r[3] = mix(s.alphaFunction, in[0][3], in[1][3], in[2][3]);
        for (unsigned k = 0; k < 4; ++k) r[k] = unit(r[k] * float(1 << (k < 3 ? s.rgbScale : s.alphaScale)));
        buffer = next;
        if (state.bufferRgbMask >> n & 1) std::copy_n(r.begin(), 3, next.begin());
        if (state.bufferAlphaMask >> n & 1) next[3] = r[3];
        previous = r;
    }
    out = previous;
    return pica::passes(state.alpha, unsigned(std::lround(out[3] * 255)), state.alphaReference);
}

// A side to look from, in the model's units. pose 0: at rest.
struct Eye {
    Place right, up, back, light; // light: towards it
    double left, top, step;
    int width, height;
    unsigned pose;
};
struct Picture {
    int width{}, height{};
    std::vector<Rgba> points; // the colour times what is covered, and that
    std::size_t touched{};    // points under a triangle, whether it shows there or not
};
inline Picture draw(const levels::Surface& s, const Lists& lists, const std::vector<Part>& parts, const Eye& eye) {
    struct Corner { double x, y, z; const std::array<float, 6>* uv; Rgba colour; };
    Picture out{eye.width, eye.height, std::vector<Rgba>(std::size_t(eye.width * eye.height)), 0};
    std::vector<float> depth(out.points.size(), 1e30f);
    std::vector<std::uint8_t> under(out.points.size(), 0);
    std::vector<Corner> corners(s.corners.size());
    std::vector<unsigned> of(s.corners.size(), 0); // the part a corner was made for
    unsigned number = 0;
    for (const auto& part : parts) {
        ++number;
        const auto& state = part.state;
        for (const auto& t : lists[part.mesh]) {
            const Corner* c[3];
            for (int k = 0; k < 3; ++k) {
                const auto i = t[std::size_t(k)];
                auto& v = corners[i];
                c[k] = &v;
                if (of[i] == number) continue;
                of[i] = number;
                const auto& from = s.corners[i];
                Place at = from.at;
                if (eye.pose) for (unsigned r = 0; r < 3; ++r) at[r] = s.bend[(std::size_t(i) * s.poses + eye.pose - 1) * 3 + r];
                v.x = (dot(eye.right, at) - eye.left) / eye.step; v.y = (eye.top - dot(eye.up, at)) / eye.step; v.z = -dot(eye.back, at);
                v.uv = &from.uv;
                const Place normal{from.normal[0], from.normal[1], from.normal[2]};
                const double l = length(normal);
                const float light = part.lit ? part.light * float(.48 + .62 * (l > 0 ? std::max(0., dot(normal, eye.light) / l) : 0)) : 1;
                for (unsigned r = 0; r < 3; ++r) v.colour[r] = unit(from.colour[r] * light);
                v.colour[3] = from.colour[3];
            }
            const auto &a = *c[0], &b = *c[1], &d = *c[2];
            const double area = (b.x - a.x) * (d.y - a.y) - (d.x - a.x) * (b.y - a.y); // below 0: its front, as y goes down
            if (area == 0 || (state.cull == pica::Cull::back && area > 0) || (state.cull == pica::Cull::front && area < 0)) continue;
            const int x0 = std::max(0, int(std::ceil(std::min({a.x, b.x, d.x}) - .5))), x1 = std::min(eye.width - 1, int(std::floor(std::max({a.x, b.x, d.x}) - .5)));
            const int y0 = std::max(0, int(std::ceil(std::min({a.y, b.y, d.y}) - .5))), y1 = std::min(eye.height - 1, int(std::floor(std::max({a.y, b.y, d.y}) - .5)));
            if (x0 > x1 || y0 > y1) continue;
            // The shares of the first two corners go by these from one point to the next.
            const double ax = (b.y - d.y) / area, ay = (d.x - b.x) / area, bx = (d.y - a.y) / area, by = (a.x - d.x) / area;
            std::array<double, 3> detail{};
            for (unsigned k = 0; k < 3; ++k) if (part.images[k]) {
                double most = 0;
                for (unsigned r = 0; r < 2; ++r) {
                    const double u = (*a.uv)[2 * k + r] - (*d.uv)[2 * k + r], v = (*b.uv)[2 * k + r] - (*d.uv)[2 * k + r];
                    const double texels = r ? part.images[k]->levels[0].height : part.images[k]->levels[0].width;
                    most = std::max({most, std::abs(ax * u + bx * v) * texels, std::abs(ay * u + by * v) * texels});
                }
                detail[k] = most > 0 ? std::log2(most) + part.samplers[k].lodBias / 256. : 0;
            }
            for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x) {
                const double X = x + .5 - d.x, Y = y + .5 - d.y, p = ax * X + ay * Y, q = bx * X + by * Y, r = 1 - p - q;
                if (p < 0 || q < 0 || r < 0) continue;
                const auto at = std::size_t(y * eye.width + x);
                const float z = float(p * a.z + q * b.z + r * d.z);
                under[at] = 1;
                if (state.depthTest && z > depth[at] + 1e-3f) continue;
                std::array<Rgba, 3> texture;
                for (unsigned k = 0; k < 3; ++k) {
                    const auto along = [&](unsigned n) { return p * (*a.uv)[2 * k + n] + q * (*b.uv)[2 * k + n] + r * (*d.uv)[2 * k + n]; };
                    texture[k] = part.images[k] ? sample(*part.images[k], part.samplers[k], along(0), along(1), detail[k]) : Rgba{1, 1, 1, 1};
                }
                Rgba primary, colour;
                for (unsigned k = 0; k < 4; ++k) primary[k] = float(p * a.colour[k] + q * b.colour[k] + r * d.colour[k]);
                if (!shade(state, primary, texture, colour)) continue;
                auto& to = out.points[at];
                if (state.blend == pica::Blend::opaque || (state.blend == pica::Blend::custom && state.customBlend.colorDestination == pica::BlendFactor::zero))
                    to = {colour[0], colour[1], colour[2], 1};
                else {
                    const float keep = state.blend == pica::Blend::additive ? 1 : 1 - colour[3];
                    for (unsigned k = 0; k < 3; ++k) to[k] = unit(colour[k] * colour[3] + to[k] * keep);
                    to[3] = colour[3] + to[3] * (1 - colour[3]);
                }
                if (state.depthWrite) depth[at] = z;
            }
        }
    }
    out.touched = std::size_t(std::count(under.begin(), under.end(), 1));
    return out;
}
// The mean of any square of a picture's points; there is nothing around the picture.
// Its sums count 4096ths and may run over: the one of a square never does.
class Squares {
public:
    explicit Squares(const Picture& p) : width(p.width), height(p.height), sums(std::size_t((width + 1) * (height + 1))) {
        for (int y = 0; y < height; ++y) {
            Sum row{};
            for (int x = 0; x < width; ++x) for (unsigned k = 0; k < 4; ++k) {
                row[k] += std::uint32_t(p.points[std::size_t(y * width + x)][k] * 4096 + .5f);
                sums[std::size_t((y + 1) * (width + 1) + x + 1)][k] = sums[std::size_t(y * (width + 1) + x + 1)][k] + row[k];
            }
        }
    }
    std::array<double, 4> mean(int x, int y, int side) const {
        const auto at = [&](int a, int b) -> const Sum& { return sums[std::size_t(std::clamp(b, 0, height) * (width + 1) + std::clamp(a, 0, width))]; };
        const auto &a = at(x, y), &b = at(x + side, y), &c = at(x, y + side), &d = at(x + side, y + side);
        std::array<double, 4> out;
        for (unsigned k = 0; k < 4; ++k) out[k] = (d[k] - c[k] - b[k] + a[k]) / (4096. * side * side);
        return out;
    }
    int width, height;
private:
    using Sum = std::array<std::uint32_t, 4>;
    std::vector<Sum> sums;
};
struct Change { double all{}, pixel{}, near{}; }; // the sum over the picture, the most in a pixel, the most in 3x3 of them
// In colours, in what is covered; alone: the most a pixel covers in one of the two
// where the other has nothing in the 3x3 around it.
struct Changes : std::array<Change, 2> { double alone{}; };
// From a to b in pixels of `side` points, b moved by (x, y) points.
inline Changes changes(const Squares& a, const Squares& b, int side, int moveX, int moveY, const std::array<double, 3>& ground) {
    Changes out;
    const auto gap = [&](int x, int y, int wide) {
        const auto p = a.mean(x, y, wide), q = b.mean(x + moveX, y + moveY, wide);
        double colour = 0;
        for (unsigned k = 0; k < 3; ++k) colour = std::max(colour, std::abs(p[k] - p[3] * ground[k] - q[k] + q[3] * ground[k]));
        return std::array{colour, std::abs(p[3] - q[3])};
    };
    // Pixels lie anywhere on the model: every half one is looked at.
    for (int y = -side; y < a.height; y += side / 2) for (int x = -side; x < a.width; x += side / 2) {
        const auto one = gap(x, y, side), around = gap(x - side, y - side, 3 * side);
        for (unsigned k = 0; k < 2; ++k) {
            out[k].all += one[k];
            out[k].pixel = std::max(out[k].pixel, one[k]);
            out[k].near = std::max(out[k].near, around[k]);
        }
        if (one[1] > out.alone && std::min(a.mean(x - side, y - side, 3 * side)[3], b.mean(x + moveX - side, y + moveY - side, 3 * side)[3]) < 1e-3) out.alone = one[1];
    }
    return out;
}

class Judge {
public:
    static constexpr double none = std::numeric_limits<double>::infinity();

    Judge(const levels::Surface& s, std::vector<Part> with) : surface(s), parts(std::move(with)) {
        unsigned meshes = 0;
        for (const auto m : s.material) meshes = std::max(meshes, m + 1u);
        Lists whole(meshes);
        for (std::size_t t = 0; t < s.triangles.size(); ++t) whole[s.material[t]].push_back(s.triangles[t]);
        Place low{1e30, 1e30, 1e30}, high{-1e30, -1e30, -1e30};
        for (const auto& c : s.corners) for (unsigned r = 0; r < 3; ++r) { low[r] = std::min(low[r], c.at[r]); high[r] = std::max(high[r], c.at[r]); }
        // Four points are the smallest pixel: 2.8 units, where a head is ten pixels tall.
        step = std::max(.7, length(high - low) / 800);
        for (unsigned all = 0; all < 36; ++all) {
            // All around a little from above, then from high up and from below; and
            // two dozen more from between those, in other poses than they are seen in.
            const unsigned n = all % 12, more = all / 12;
            const double turn = (n < 8 ? n * M_PI / 4 + .2 : (n - 8) * M_PI / 2 + .6) + more * M_PI / (n < 8 ? 4 : 2) / 3, rise = n < 8 ? .17 : n % 2 ? -.5 : .8;
            const Place back{std::sin(turn) * std::cos(rise), std::sin(rise), std::cos(turn) * std::cos(rise)}, right{std::cos(turn), 0, -std::sin(turn)}, up = cross(back, right);
            Eye eye{right, up, back, {}, 0, 0, step, 0, 0, (n + 3 * more) % (s.poses + 1)};
            // A light over the shoulder, now from the left and now from the right.
            eye.light = right * (.7 * std::sin(2.4 * n)) + up * .6 + back * .5;
            eye.light = eye.light * (1 / length(eye.light));
            double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
            for (std::size_t i = 0; i < s.corners.size(); ++i) {
                Place at = s.corners[i].at;
                if (eye.pose) for (unsigned r = 0; r < 3; ++r) at[r] = s.bend[(i * s.poses + eye.pose - 1) * 3 + r];
                const double x = dot(right, at), y = dot(up, at);
                x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
            }
            // A pose may stretch far beyond the size at rest. Whoever cannot be looked at as a whole stays whole.
            eye.left = x0 - 2 * step; eye.top = y1 + 2 * step;
            eye.width = std::min(1200, int((x1 - x0) / step) + 5); eye.height = std::min(1200, int((y1 - y0) / step) + 5);
            complete &= std::max(x1 - x0, y1 - y0) <= 1195 * step;
            sides.push_back(side(eye, whole));
            sides.back().limit = more ? 1.5 : 1;
        }
        shown.resize(meshes);
        for (unsigned m = 0; m < meshes; ++m) {
            auto own = parts;
            std::erase_if(own, [&](const Part& p) { return p.mesh != m; });
            double covered = 0, touched = 0;
            for (const unsigned n : {0u, 3u, 6u, 8u}) {
                const auto picture = draw(s, whole, own, sides[n].eye);
                for (const auto& p : picture.points) covered += p[3];
                touched += double(picture.touched);
            }
            shown[m] = covered > .1 * touched;
        }
    }
    // Does a mesh show in the pictures? One that is clear at rest is not judged by them.
    bool shows(unsigned mesh) const { return shown[mesh]; }
    // The smallest pixel, in units, from which on the lists may stand for the
    // whole model; none: from nowhere under `below`.
    double from(const Lists& lists, double below) const {
        std::size_t first = 0;
        if (!complete) return none;
        for (const auto& s : sides) {
            const Squares now(draw(surface, lists, parts, s.eye));
            for (std::size_t n = sizes.size(); n-- > first;) if (!alike(s, now, n)) first = n + 1;
            if (first == sizes.size() || sizes[first] * step >= below) return none;
        }
        return sizes[first] * step;
    }
    double least() const { return sizes[0] * step; }

private:
    static constexpr std::array<int, 21> sizes{4, 5, 6, 7, 8, 10, 12, 14, 16, 19, 23, 27, 32, 38, 45, 54, 64, 76, 90, 108, 128}; // points along a pixel
    struct Side {
        Eye eye;
        Squares whole;
        std::array<double, 3> ground;
        std::array<Changes, sizes.size()> half; // what moving the whole model by half a pixel changes
        double limit{1};                        // how much of that a list may change
    };
    Side side(const Eye& eye, const Lists& lists) const {
        const auto picture = draw(surface, lists, parts, eye);
        Side out{eye, Squares(picture), {}, {}, 1};
        double covered = 0;
        for (const auto& p : picture.points) { covered += p[3]; for (unsigned k = 0; k < 3; ++k) out.ground[k] += p[k]; }
        for (auto& g : out.ground) g /= std::max(covered, 1.);
        for (std::size_t n = 0; n < sizes.size(); ++n) {
            const auto across = changes(out.whole, out.whole, sizes[n], sizes[n] / 2, 0, out.ground), down = changes(out.whole, out.whole, sizes[n], 0, sizes[n] / 2, out.ground);
            for (unsigned k = 0; k < 2; ++k)
                out.half[n][k] = {std::min(across[k].all, down[k].all), std::min(across[k].pixel, down[k].pixel), std::min(across[k].near, down[k].near)};
        }
        return out;
    }
    bool alike(const Side& s, const Squares& now, std::size_t size) const {
        const auto change = changes(s.whole, now, sizes[size], 0, 0, s.ground);
        if (change.alone > .15) return false;
        for (unsigned k = 0; k < 2; ++k) {
            const auto &c = change[k], &h = s.half[size][k];
            // Nobody sees 15 of 255 in one pixel or 8 over nine of them.
            if (c.all > s.limit * std::max(h.all, 1e-3) || c.pixel > s.limit * 1.5 * std::max(h.pixel, 15 / 255.) || c.near > s.limit * std::max(h.near, 8 / 255.)) return false;
        }
        return true;
    }

    const levels::Surface& surface;
    std::vector<Part> parts;
    double step{};
    bool complete{true};
    std::vector<Side> sides;
    std::vector<std::uint8_t> shown;
};

// Which of the lists to keep. Of each: the size of a pixel it may be drawn from,
// which ascends, and its triangles, which descend. The least of the triangles
// drawn, a model being as likely at one size as at double it from `first` to
// `last` units a pixel, plus a tenth of those stored.
inline std::vector<std::size_t> pick(std::size_t whole, const std::vector<std::pair<double, std::size_t>>& lists, double first, double last, std::size_t most) {
    // best[n][k]: the least with list n - 1 the last kept, the k-th of them; [0]: the whole model.
    const std::size_t count = lists.size();
    const auto at = [&](std::size_t n) { return n ? lists[n - 1].first : first; };
    const auto triangles = [&](std::size_t n) { return double(n ? lists[n - 1].second : whole); };
    struct Way { double cost{1e30}; std::size_t before{}; };
    std::vector<std::vector<Way>> best(count + 1, std::vector<Way>(most + 1));
    best[0][0].cost = 0;
    for (std::size_t n = 1; n <= count; ++n) for (std::size_t k = 1; k <= most; ++k) for (std::size_t b = 0; b < n; ++b) {
        const double cost = best[b][k - 1].cost + triangles(b) * std::log(at(n) / at(b)) + .1 * triangles(n);
        if (cost < best[n][k].cost) best[n][k] = {cost, b};
    }
    std::size_t n = 0, k = 0;
    double least = 1e30;
    for (std::size_t i = 0; i <= count; ++i) for (std::size_t j = 0; j <= most; ++j)
        if (const double cost = best[i][j].cost + triangles(i) * std::log(last / at(i)); cost < least) { least = cost; n = i; k = j; }
    std::vector<std::size_t> out;
    for (; k; n = best[n][k--].before) out.push_back(n - 1);
    std::reverse(out.begin(), out.end());
    return out;
}
}
