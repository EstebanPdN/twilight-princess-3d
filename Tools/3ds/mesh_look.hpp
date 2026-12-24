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
#include <cstring>
#include <limits>

namespace dusk::look {
using levels::Place, levels::dot, levels::length, levels::cross, levels::operator+, levels::operator-, levels::operator*;
using Rgba = float __attribute__((ext_vector_type(4)));  // four at a time
using Wide = double __attribute__((ext_vector_type(4)));
using Whole = int __attribute__((ext_vector_type(4)));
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
                case rgba8: t = Rgba{float(at[3]) / 255, float(at[2]) / 255, float(at[1]) / 255, float(at[0]) / 255}; at += 4; break;
                case rgb565: { const int g = wide >> 5 & 63; t = Rgba{five(wide >> 11), float(g << 2 | g >> 4) / 255, five(wide), 1}; at += 2; break; }
                case rgba5551: t = Rgba{five(wide >> 11), five(wide >> 6), five(wide >> 1), float(wide & 1)}; at += 2; break;
                case la8: { const float l = float(at[1]) / 255; t = Rgba{l, l, l, float(at[0]) / 255}; at += 2; break; }
                case l8: { const float l = float(low) / 255; t = Rgba{l, l, l, 1}; ++at; break; }
                default: { const float l = float(low >> 4) / 15; t = Rgba{l, l, l, float(low & 15) / 15}; ++at; } // la4
                }
            }
        }
        out.levels.push_back(std::move(level));
    }
    return out;
}
// Bilinear, of one level of an image, whose sides are powers of two.
class Texture {
public:
    Texture() = default;
    // The nearest level: 2^detail of the first one's texels a point.
    Texture(const Image& image, const pica::Sampler& how, double detail)
        : level(&image.levels[std::size_t(std::clamp(int(std::floor(detail + .5)), 0, int(image.levels.size()) - 1))]), s(how.wrapS), t(how.wrapT) {}
    Rgba at(double u, double v) const {
        const double x = u * level->width - .5, y = v * level->height - .5, left = std::floor(x), low = std::floor(y);
        const int i = int(left), j = int(low);
        const float a = float(x - left), b = float(y - low);
        const Rgba* rows[2] = {&level->texels[std::size_t(wrapped(t, j, level->height) * level->width)], &level->texels[std::size_t(wrapped(t, j + 1, level->height) * level->width)]};
        const int column[2] = {wrapped(s, i, level->width), wrapped(s, i + 1, level->width)};
        return ((1 - a) * (1 - b)) * rows[0][column[0]] + (a * (1 - b)) * rows[0][column[1]] + ((1 - a) * b) * rows[1][column[0]] + (a * b) * rows[1][column[1]];
    }

private:
    static int wrapped(pica::Wrap how, int i, int n) {
        if (how == pica::Wrap::clamp) return std::clamp(i, 0, n - 1);
        if (how == pica::Wrap::repeat) return i & (n - 1);
        i &= 2 * n - 1;
        return i < n ? i : 2 * n - 1 - i;
    }
    const Image::Level* level{};
    pica::Wrap s{}, t{};
};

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
inline Rgba unit(Rgba v) { return v < 0 ? Rgba(0) : 1 < v ? Rgba(1) : v; }
// The PICA's fragment stages, made ready once for all the points of a draw. They
// take a row of points through one stage after the other.
class Stages {
public:
    static constexpr unsigned most = 64;
    // Of each point its own colour, those of its three images, and what the stages read and write.
    struct Row { std::array<std::array<Rgba, most>, 7> in; };

    explicit Stages(const pica::Material& state) : first(packed(state.bufferColor)), test(state.alpha), reference(state.alphaReference) {
        for (unsigned n = 0; n < state.stageCount; ++n) {
            const auto& from = state.stages[n];
            One s;
            s.rgb = from.rgbFunction; s.alpha = from.alphaFunction;
            s.inputs = std::max(inputs(s.rgb), inputs(s.alpha));
            for (unsigned i = 0; i < s.inputs; ++i) {
                // Both lists of operands: the thing itself, one minus it, the next thing ...
                const int rgb = int(from.rgbOperand[i]), alpha = int(from.alphaOperand[i]);
                auto& in = s.in[i];
                in.rgb = place(from.rgb[i]); in.alpha = place(from.alpha[i]);
                in.channel = rgb < 2 ? -1 : rgb < 4 ? 3 : (rgb - 4) / 2;
                in.alphaChannel = alpha < 2 ? 3 : (alpha - 2) / 2;
                const int c = rgb & 1 ? -1 : 0;
                in.minus = Whole{c, c, c, alpha & 1 ? -1 : 0};
                in.plain = in.rgb == in.alpha && in.channel < 0 && in.alphaChannel == 3 && !(rgb & 1) && !(alpha & 1);
                for (const auto one : {in.rgb, in.alpha}) if (one >= texture && one < texture + 3) used |= 1u << (one - texture);
            }
            s.constant = packed(from.constant);
            const float wide = float(1 << from.rgbScale);
            s.scale = Rgba{wide, wide, wide, float(1 << from.alphaScale)};
            const int c = state.bufferRgbMask >> n & 1 ? -1 : 0;
            s.keep = Whole{c, c, c, state.bufferAlphaMask >> n & 1 ? -1 : 0};
            stages.push_back(s);
        }
    }
    bool needs(unsigned unit) const { return used >> unit & 1; }
    // Whether every point is drawn, or one with this alpha.
    bool solid() const { return test == pica::Compare::always; }
    bool passes(float alpha) const { return solid() || pica::passes(test, unsigned(std::lround(alpha * 255)), reference); }
    // The colours of the first points of a row.
    const std::array<Rgba, most>& shade(Row& row, unsigned count) const {
        auto& in = row.in;
        std::array<Rgba, most> next;
        std::copy_n(in[0].begin(), count, in[previous].begin());
        std::fill_n(in[buffer].begin(), count, first);
        std::fill_n(next.begin(), count, first);
        for (const auto& s : stages) {
            std::fill_n(in[constant].begin(), count, s.constant);
            std::array<std::array<Rgba, most>, 3> made;
            const Rgba* v[3]{};
            for (unsigned i = 0; i < s.inputs; ++i) {
                const auto& from = s.in[i];
                const auto &c = in[from.rgb], &a = in[from.alpha];
                v[i] = c.data();
                if (from.plain) continue;
                v[i] = made[i].data();
                const auto fill = [&](auto colour, auto alpha) {
                    for (unsigned n = 0; n < count; ++n) {
                        Rgba x = colour(c[n]);
                        x.w = alpha(a[n]);
                        made[i][n] = from.minus ? 1 - x : x;
                    }
                };
                const auto last = [](Rgba x) { return x.w; };
                const auto itself = [](Rgba x) { return x; };
                if (from.alphaChannel != 3) fill([&](Rgba x) { return from.channel < 0 ? x : Rgba(x[from.channel]); }, [&](Rgba x) { return x[from.alphaChannel]; });
                else if (from.channel < 0) fill(itself, last);
                else if (from.channel == 3) fill([](Rgba x) { return x.wwww; }, last);
                else fill([&](Rgba x) { return Rgba(x[from.channel]); }, last);
            }
            std::array<Rgba, most> out;
            mix(s.rgb, v, count, [&](unsigned n, Rgba r) { out[n] = r; });
            if (s.alpha != s.rgb || s.rgb == pica::Combine::dot3) mix(s.alpha == pica::Combine::dot3 ? pica::Combine::replace : s.alpha, v, count, [&](unsigned n, Rgba r) { out[n].w = r.w; });
            for (unsigned n = 0; n < count; ++n) {
                const Rgba r = unit(out[n] * s.scale);
                in[buffer][n] = next[n];
                next[n] = s.keep ? r : next[n];
                in[previous][n] = r;
            }
        }
        return in[previous];
    }

private:
    static constexpr std::uint8_t texture = 1, constant = 4, buffer = 5, previous = 6;
    struct Input { std::uint8_t rgb{}, alpha{}; bool plain{}; int channel{}, alphaChannel{}; Whole minus{}; };
    struct One {
        pica::Combine rgb{}, alpha{};
        unsigned inputs{};
        std::array<Input, 3> in{};
        Rgba constant{}, scale{};
        Whole keep{};
    };
    static Rgba packed(std::uint32_t c) { return Rgba{float(c & 255) / 255, float(c >> 8 & 255) / 255, float(c >> 16 & 255) / 255, float(c >> 24) / 255}; }
    static std::uint8_t place(pica::Source source) {
        using pica::Source;
        switch (source) {
        case Source::primary: return 0;
        case Source::texture0: return texture;
        case Source::texture1: return texture + 1;
        case Source::texture2: return texture + 2;
        case Source::constant: return constant;
        case Source::buffer: return buffer;
        default: return previous;
        }
    }
    static unsigned inputs(pica::Combine how) {
        using pica::Combine;
        return how == Combine::replace ? 1 : how == Combine::interpolate || how == Combine::multiplyAdd || how == Combine::addMultiply ? 3 : 2;
    }
    template <class Out> static void mix(pica::Combine how, const Rgba* const (&v)[3], unsigned count, Out out) {
        using pica::Combine;
        const Rgba *a = v[0], *b = v[1], *c = v[2];
        const auto each = [&](auto one) { for (unsigned n = 0; n < count; ++n) out(n, one(n)); };
        switch (how) {
        case Combine::modulate: return each([&](unsigned n) { return a[n] * b[n]; });
        case Combine::add: return each([&](unsigned n) { return a[n] + b[n]; });
        case Combine::addSigned: return each([&](unsigned n) { return a[n] + b[n] - .5f; });
        case Combine::interpolate: return each([&](unsigned n) { return a[n] * c[n] + b[n] * (1 - c[n]); });
        case Combine::subtract: return each([&](unsigned n) { return a[n] - b[n]; });
        case Combine::multiplyAdd: return each([&](unsigned n) { return a[n] * b[n] + c[n]; });
        case Combine::addMultiply: return each([&](unsigned n) { return unit(a[n] + b[n]) * c[n]; });
        case Combine::dot3: return each([&](unsigned n) { const Rgba d = 4 * (a[n] - .5f) * (b[n] - .5f); return Rgba(d.x + d.y + d.z); });
        default: return each([&](unsigned n) { return a[n]; });
        }
    }
    std::vector<One> stages;
    Rgba first;
    pica::Compare test;
    std::uint8_t reference;
    unsigned used{};
};

// A side to look from, in the model's units. pose 0: at rest.
struct Eye {
    Place right, up, back, light; // light: towards it
    double left, top, step;
    int width, height;
    unsigned pose;
    std::vector<Place> corners; // of the model, in points from the top left, and in depth
};
// Some of a picture's points.
struct Window { int left, top, right, bottom; };
struct Picture {
    Window window{};
    std::vector<Rgba> points; // the colour times what is covered, and that
    std::size_t touched{};    // points under a triangle, whether it shows there or not
};
inline Picture draw(const levels::Surface& s, const Lists& lists, const std::vector<Part>& parts, const Eye& eye, const Window& window) {
    // A triangle in the picture. The shares of its first two corners go by ax to by from one point to the next.
    struct Drawn {
        double x, y, ax, ay, bx, by;
        const std::array<float, 6>* uv[3];
        Wide colour[3];
        std::array<Texture, 3> textures;
        const Stages* stages;
        bool images[3]; // of the units it reads, those that have one
        std::array<double, 3> shares(int column, int row) const {
            const double X = column + .5 - x, Y = row + .5 - y, p = ax * X + ay * Y, q = bx * X + by * Y;
            return {p, q, 1 - p - q};
        }
        void put(const std::array<double, 3>& w, Stages::Row& row, unsigned n) const {
            row.in[0][n] = __builtin_convertvector(w[0] * colour[0] + w[1] * colour[1] + w[2] * colour[2], Rgba);
            for (unsigned k = 0; k < 3; ++k) if (stages->needs(k)) {
                const auto along = [&](unsigned i) { return w[0] * (*uv[0])[2 * k + i] + w[1] * (*uv[1])[2 * k + i] + w[2] * (*uv[2])[2 * k + i]; };
                row.in[k + 1][n] = images[k] ? textures[k].at(along(0), along(1)) : Rgba(1);
            }
        }
        // The points of a row of the picture that may lie on it, and hardly any others.
        void narrow(int row, int& from, int& to) const {
            const double Y = row + .5 - y, rates[3] = {ax, bx, -ax - bx}, starts[3] = {ay * Y, by * Y, 1 - (ay + by) * Y};
            const double least = 1e-9 * (std::abs(ax) + std::abs(ay) + std::abs(bx) + std::abs(by) + 1);
            double low = from, high = to;
            for (int k = 0; k < 3; ++k) {
                if (std::abs(rates[k]) < least) continue;
                const double zero = x - .5 - starts[k] / rates[k];
                if (rates[k] > 0) low = std::max(low, zero - 1); else high = std::min(high, zero + 1);
            }
            from = int(std::ceil(low)); to = int(std::floor(high));
        }
    };
    const int width = window.right - window.left;
    Picture out{window, std::vector<Rgba>(std::size_t(width * (window.bottom - window.top))), 0};
    std::vector<float> depth(out.points.size(), 1e30f);
    std::vector<std::uint8_t> under(out.points.size(), 0);
    // The colours of the corners under the light, and the part each was made for.
    std::vector<Rgba> colours(s.corners.size());
    std::vector<unsigned> of(s.corners.size(), 0);
    // Where nothing shines through, a point is coloured once, when all that may cover it is known.
    std::vector<Drawn> drawn;
    std::vector<std::uint32_t> later(out.points.size(), 0); // the triangle to colour it by, from 1 on
    std::vector<Stages> stages;
    stages.reserve(parts.size());
    Stages::Row row, single;
    std::array<std::size_t, Stages::most> places;
    std::array<float, Stages::most> depths;
    unsigned waiting = 0, number = 0;
    const auto placeOf = [&](std::size_t at) { return std::pair(int(at % std::size_t(width)) + window.left, int(at / std::size_t(width)) + window.top); };
    for (const auto& part : parts) {
        ++number;
        const auto& state = part.state;
        const auto& shader = stages.emplace_back(state);
        const bool covers = state.blend == pica::Blend::opaque || (state.blend == pica::Blend::custom && state.customBlend.colorDestination == pica::BlendFactor::zero);
        const auto blend = [&] {
            const auto& made = shader.shade(row, waiting);
            for (unsigned n = 0; n < waiting; ++n) {
                const Rgba colour = made[n];
                if (!shader.passes(colour.w)) continue;
                const auto at = places[n];
                auto& to = out.points[at];
                if (covers) { to = colour; to.w = 1; }
                else {
                    if (later[at]) {
                        const auto& below = drawn[later[at] - 1];
                        const auto [x, y] = placeOf(at);
                        below.put(below.shares(x, y), single, 0);
                        to = below.stages->shade(single, 1)[0];
                        to.w = 1;
                    }
                    const float keep = state.blend == pica::Blend::additive ? 1 : 1 - colour.w, covered = colour.w + to.w * (1 - colour.w);
                    to = unit(colour * colour.w + to * keep);
                    to.w = covered;
                }
                later[at] = 0;
                if (state.depthWrite) depth[at] = depths[n];
            }
            waiting = 0;
        };
        for (const auto& t : lists[part.mesh]) {
            const Place &a = eye.corners[t[0]], &b = eye.corners[t[1]], &d = eye.corners[t[2]];
            const double area = (b[0] - a[0]) * (d[1] - a[1]) - (d[0] - a[0]) * (b[1] - a[1]); // below 0: its front, as y goes down
            if (area == 0 || (state.cull == pica::Cull::back && area > 0) || (state.cull == pica::Cull::front && area < 0)) continue;
            const int x0 = std::max(window.left, int(std::ceil(std::min({a[0], b[0], d[0]}) - .5))), x1 = std::min(window.right - 1, int(std::floor(std::max({a[0], b[0], d[0]}) - .5)));
            const int y0 = std::max(window.top, int(std::ceil(std::min({a[1], b[1], d[1]}) - .5))), y1 = std::min(window.bottom - 1, int(std::floor(std::max({a[1], b[1], d[1]}) - .5)));
            if (x0 > x1 || y0 > y1) continue;
            Drawn now{d[0], d[1], (b[1] - d[1]) / area, (d[0] - b[0]) / area, (d[1] - a[1]) / area, (a[0] - d[0]) / area, {}, {}, {}, &shader, {}};
            for (unsigned k = 0; k < 3; ++k) {
                const auto i = t[k];
                const auto& from = s.corners[i];
                if (of[i] != number) {
                    of[i] = number;
                    const Place normal{from.normal[0], from.normal[1], from.normal[2]};
                    const double l = part.lit ? length(normal) : 0;
                    const float light = part.lit ? part.light * float(.48 + .62 * (l > 0 ? std::max(0., dot(normal, eye.light) / l) : 0)) : 1;
                    const float alpha = from.colour[3];
                    colours[i] = unit(Rgba{from.colour[0], from.colour[1], from.colour[2], alpha} * light);
                    colours[i].w = alpha;
                }
                now.uv[k] = &from.uv;
                now.colour[k] = __builtin_convertvector(colours[i], Wide);
            }
            for (unsigned k = 0; k < 3; ++k) if ((now.images[k] = part.images[k] && shader.needs(k))) {
                double most = 0;
                for (unsigned r = 0; r < 2; ++r) {
                    const double u = (*now.uv[0])[2 * k + r] - (*now.uv[2])[2 * k + r], v = (*now.uv[1])[2 * k + r] - (*now.uv[2])[2 * k + r];
                    const double texels = r ? part.images[k]->levels[0].height : part.images[k]->levels[0].width;
                    most = std::max({most, std::abs(now.ax * u + now.bx * v) * texels, std::abs(now.ay * u + now.by * v) * texels});
                }
                now.textures[k] = Texture(*part.images[k], part.samplers[k], most > 0 ? std::log2(most) + part.samplers[k].lodBias / 256. : 0);
            }
            const bool wait = covers && shader.solid();
            if (wait) drawn.push_back(now);
            for (int y = y0; y <= y1; ++y) {
                int from = x0, to = x1;
                now.narrow(y, from, to);
                if (wait) for (; from + 3 <= to; from += 4) {
                    // Four points at once, as below.
                    const double Y = y + .5 - now.y;
                    const Wide X = Wide{0, 1, 2, 3} + from + .5 - now.x, p = now.ax * X + now.ay * Y, q = now.bx * X + now.by * Y, r = 1 - p - q;
                    const auto at = std::size_t((y - window.top) * width + from - window.left);
                    const Rgba z = __builtin_convertvector(p * a[2] + q * b[2] + r * d[2], Rgba);
                    Rgba far;
                    Whole last;
                    std::uint8_t cover[4];
                    std::memcpy(&far, &depth[at], sizeof far); std::memcpy(&last, &later[at], sizeof last); std::memcpy(cover, &under[at], 4);
                    const Whole on = __builtin_convertvector(!(p < 0 | q < 0 | r < 0), Whole) != 0;
                    const Whole shown = state.depthTest ? on & !(z > far + 1e-3f) : on;
                    for (unsigned k = 0; k < 4; ++k) cover[k] |= on[k] & 1;
                    last = shown ? Whole(int(drawn.size())) : last;
                    if (state.depthWrite) far = shown ? z : far;
                    std::memcpy(&depth[at], &far, sizeof far); std::memcpy(&later[at], &last, sizeof last); std::memcpy(&under[at], cover, 4);
                }
                for (int x = from; x <= to; ++x) {
                    const auto w = now.shares(x, y);
                    if (w[0] < 0 || w[1] < 0 || w[2] < 0) continue;
                    const auto at = std::size_t((y - window.top) * width + x - window.left);
                    const float z = float(w[0] * a[2] + w[1] * b[2] + w[2] * d[2]);
                    under[at] = 1;
                    if (state.depthTest && z > depth[at] + 1e-3f) continue;
                    if (wait) {
                        later[at] = std::uint32_t(drawn.size());
                        if (state.depthWrite) depth[at] = z;
                        continue;
                    }
                    now.put(w, row, waiting);
                    places[waiting] = at; depths[waiting] = z;
                    if (++waiting == Stages::most) blend();
                }
            }
            if (waiting) blend(); // no two of a triangle's points are one
        }
    }
    const Stages* with{};
    const auto colour = [&] {
        if (!waiting) return;
        const auto& made = with->shade(row, waiting);
        for (unsigned n = 0; n < waiting; ++n) { auto& to = out.points[places[n]]; to = made[n]; to.w = 1; }
        waiting = 0;
    };
    for (std::size_t at = 0; at < later.size(); ++at) if (later[at]) {
        const auto& last = drawn[later[at] - 1];
        if (last.stages != with || waiting == Stages::most) { colour(); with = last.stages; }
        const auto [x, y] = placeOf(at);
        last.put(last.shares(x, y), row, waiting);
        places[waiting++] = at;
    }
    colour();
    out.touched = std::size_t(std::count(under.begin(), under.end(), 1));
    return out;
}
// The mean of any square of a picture's points; there is nothing around the picture.
// Its sums count 4096ths and may run over: the one of a square never does.
class Squares {
public:
    Squares() = default;
    explicit Squares(const Picture& p) : window(p.window), width(window.right - window.left + 1), sums(std::size_t(width * (window.bottom - window.top + 1))) {
        for (int y = 1; y <= window.bottom - window.top; ++y) {
            Sum row{};
            auto* to = &sums[std::size_t(y * width)];
            const auto* from = &p.points[std::size_t((y - 1) * (width - 1))];
            for (int x = 1; x < width; ++x) {
                row += Sum(__builtin_convertvector(from[x - 1] * 4096 + .5f, Whole));
                to[x] = to[x - width] + row;
            }
        }
    }
    // Where to find the square of `side` points at a place and the one three times as wide around it.
    struct Places { std::array<std::size_t, 4> one, around; double side; };
    Places places(int x, int y, int side) const {
        const auto across = [&](int a) { return std::size_t(std::clamp(a, window.left, window.right) - window.left); };
        const auto down = [&](int b) { return std::size_t((std::clamp(b, window.top, window.bottom) - window.top) * width); };
        const auto corners = [&](int from, int to) { return std::array{down(y + from) + across(x + from), down(y + from) + across(x + to), down(y + to) + across(x + from), down(y + to) + across(x + to)}; };
        return {corners(0, side), corners(-side, 2 * side), double(side)};
    }
    // The means of both; empty: there is nothing in them.
    std::array<Wide, 2> means(const Places& p) const {
        std::array<Wide, 2> made;
        const auto mean = [&](Wide& to, const std::array<std::size_t, 4>& at, double side) {
            to = __builtin_convertvector(sums[at[3]] - sums[at[2]] - sums[at[1]] + sums[at[0]], Wide) / (4096. * side * side);
        };
        mean(made[0], p.one, p.side);
        mean(made[1], p.around, 3 * p.side);
        return made;
    }
    bool empty(const Places& p) const {
        const Sum all = sums[p.around[3]] - sums[p.around[2]] - sums[p.around[1]] + sums[p.around[0]];
        return !(all.x | all.y | all.z | all.w);
    }

private:
    using Sum = unsigned __attribute__((ext_vector_type(4)));
    Window window{};
    int width{};
    std::vector<Sum> sums;
};
struct Change { double all{}, pixel{}, near{}; }; // the sum over the picture, the most in a pixel, the most in 3x3 of them
using Changes = std::array<Change, 2>;            // in colours, in what is covered
// What there is between two pictures in a square, over a ground of a colour: in colours, in what is covered.
inline std::array<double, 2> gap(const Wide& p, const Wide& q, const Wide& ground) {
    Wide d = p - p.w * ground - q + q.w * ground;
    d = d < 0 ? -d : d;
    return {std::max(std::max(d.x, d.y), d.z), d.w};
}
// Pixels of `side` points lie anywhere on the model: every half one is looked at, until `look` has seen enough.
template <class Look> bool everywhere(const Eye& eye, int side, Look look) {
    for (int y = -side; y < eye.height; y += side / 2) for (int x = -side; x < eye.width; x += side / 2) if (!look(x, y)) return false;
    return true;
}

class Judge {
public:
    static constexpr double none = std::numeric_limits<double>::infinity();

    Judge(const levels::Surface& s, std::vector<Part> with) : surface(s), parts(std::move(with)), whole(1) {
        for (const auto m : s.material) if (m >= whole.size()) whole.resize(m + 1u);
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
            Eye eye{right, up, back, {}, 0, 0, step, 0, 0, (n + 3 * more) % (s.poses + 1), std::vector<Place>(s.corners.size())};
            // A light over the shoulder, now from the left and now from the right.
            eye.light = right * (.7 * std::sin(2.4 * n)) + up * .6 + back * .5;
            eye.light = eye.light * (1 / length(eye.light));
            double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30;
            for (std::size_t i = 0; i < s.corners.size(); ++i) {
                Place at = s.corners[i].at;
                if (eye.pose) for (unsigned r = 0; r < 3; ++r) at[r] = s.bend[(i * s.poses + eye.pose - 1) * 3 + r];
                const double x = dot(right, at), y = dot(up, at);
                x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                eye.corners[i] = {x, y, -dot(back, at)};
            }
            // A pose may stretch far beyond the size at rest. Whoever cannot be looked at as a whole stays whole.
            eye.left = x0 - 2 * step; eye.top = y1 + 2 * step;
            eye.width = std::min(1200, int((x1 - x0) / step) + 5); eye.height = std::min(1200, int((y1 - y0) / step) + 5);
            for (auto& c : eye.corners) { c[0] = (c[0] - eye.left) / step; c[1] = (eye.top - c[1]) / step; }
            complete &= std::max(x1 - x0, y1 - y0) <= 1195 * step;
            sides[all].eye = std::move(eye);
            sides[all].limit = more ? 1.5 : 1;
            order[all] = all;
        }
    }
    // Does a mesh show in the pictures? One that is clear at rest is not judged by them.
    bool shows(unsigned mesh) const {
        auto own = parts;
        std::erase_if(own, [&](const Part& p) { return p.mesh != mesh; });
        double covered = 0, touched = 0;
        for (const unsigned n : {0u, 3u, 6u, 8u}) {
            const auto picture = draw(surface, whole, own, sides[n].eye, all(sides[n].eye));
            for (const auto& p : picture.points) covered += p.w;
            touched += double(picture.touched);
        }
        return covered > .1 * touched;
    }
    // The smallest pixel, in units, from which on the lists may stand for the
    // whole model; none: from nowhere under `below`.
    double from(const Lists& lists, double below) const {
        std::size_t end = 0, first = 0;
        while (end < sizes.size() && sizes[end] * step < below) ++end;
        if (!complete || !end) return none;
        // What refused the lists before this one may refuse it too, and costs a small picture to see.
        for (std::size_t n = 0; n < refusals.size(); ++n) {
            const auto r = refusals[n];
            if (r.size + 1 < end) continue; // smaller than all that have to be alike
            auto& s = sides[r.side];
            const int wide = sizes[r.size];
            const Window part{std::max(0, r.x - wide), std::max(0, r.y - wide), std::min(s.eye.width, r.x + 2 * wide), std::min(s.eye.height, r.y + 2 * wide)};
            const auto& half = halfOf(s, r.size);
            if (!passes(s, half, Squares(draw(surface, lists, parts, s.eye, part)), wide, r.x, r.y)) {
                std::rotate(refusals.begin(), refusals.begin() + std::ptrdiff_t(n), refusals.begin() + std::ptrdiff_t(n) + 1);
                return none;
            }
        }
        for (std::size_t n = 0; n < order.size(); ++n) {
            auto& s = sides[order[n]];
            const Squares now(draw(surface, lists, parts, s.eye, all(s.eye)));
            // From the size on that a better list needs, all have to be alike: that one is the likeliest not to be.
            const auto refuse = [&] { std::rotate(order.begin(), order.begin() + std::ptrdiff_t(n), order.begin() + std::ptrdiff_t(n) + 1); return none; };
            if (!alike(s, now, end - 1, true)) return refuse();
            for (std::size_t size = sizes.size(); size-- > first;) if (size != end - 1 && !alike(s, now, size, size >= end)) {
                if (size >= end) return refuse();
                first = size + 1;
            }
        }
        return sizes[first] * step;
    }
    double least() const { return sizes[0] * step; }

private:
    static constexpr std::array<int, 21> sizes{4, 5, 6, 7, 8, 10, 12, 14, 16, 19, 23, 27, 32, 38, 45, 54, 64, 76, 90, 108, 128}; // points along a pixel
    struct Side {
        Eye eye;
        double limit{1};   // how much of what half a pixel changes a list may change
        bool drawn{};      // the rest is there once it was asked for
        Squares whole;
        Wide ground{};
        std::array<Changes, sizes.size()> half; // what moving the whole model by half a pixel changes
        std::array<bool, sizes.size()> known{};
    };
    struct Refusal { unsigned side; std::size_t size; int x, y; }; // the pixel that was too different

    static Window all(const Eye& eye) { return {0, 0, eye.width, eye.height}; }
    void ready(Side& s) const {
        if (s.drawn) return;
        s.drawn = true;
        const auto picture = draw(surface, whole, parts, s.eye, all(s.eye));
        s.whole = Squares(picture);
        double covered = 0;
        std::array<double, 3> ground{};
        for (const auto& p : picture.points) { covered += p.w; for (unsigned k = 0; k < 3; ++k) ground[k] += p[k]; }
        s.ground = Wide{ground[0], ground[1], ground[2], 0} / std::max(covered, 1.);
    }
    const Changes& halfOf(Side& s, std::size_t size) const {
        ready(s);
        if (s.known[size]) return s.half[size];
        s.known[size] = true;
        const int wide = sizes[size], move = wide / 2;
        Changes ways[2];
        for (unsigned way = 0; way < 2; ++way) everywhere(s.eye, wide, [&](int x, int y) {
            const auto from = s.whole.places(x, y, wide), to = s.whole.places(way ? x : x + move, way ? y + move : y, wide);
            if (s.whole.empty(from) && s.whole.empty(to)) return true;
            const auto p = s.whole.means(from), q = s.whole.means(to);
            const auto one = gap(p[0], q[0], s.ground), around = gap(p[1], q[1], s.ground);
            for (unsigned k = 0; k < 2; ++k) {
                auto& c = ways[way][k];
                c.all += one[k]; c.pixel = std::max(c.pixel, one[k]); c.near = std::max(c.near, around[k]);
            }
            return true;
        });
        for (unsigned k = 0; k < 2; ++k) {
            const auto &a = ways[0][k], &b = ways[1][k];
            // Nobody sees 15 of 255 in one pixel or 8 over nine of them.
            s.half[size][k] = {s.limit * std::max(std::min(a.all, b.all), 1e-3), s.limit * 1.5 * std::max(std::min(a.pixel, b.pixel), 15 / 255.),
                               s.limit * std::max(std::min(a.near, b.near), 8 / 255.)};
        }
        return s.half[size];
    }
    // One pixel, and the eight around it. `sum` grows by what changes in it.
    static bool passes(const Side& s, const Changes& most, const Squares& now, int wide, int x, int y, std::array<double, 2>* sum = nullptr) {
        const auto here = s.whole.places(x, y, wide), there = sum ? here : now.places(x, y, wide); // a sum is over the same points
        if (s.whole.empty(here) && now.empty(there)) return true;
        const auto before = s.whole.means(here), after = now.means(there);
        const auto one = gap(before[0], after[0], s.ground), around = gap(before[1], after[1], s.ground);
        // Nor may a pixel be covered by more than this in one of the two where the other has nothing around it.
        if (one[1] > .15 && std::min(before[1].w, after[1].w) < 1e-3) return false;
        for (unsigned k = 0; k < 2; ++k) {
            if (one[k] > most[k].pixel || around[k] > most[k].near) return false;
            if (sum) (*sum)[k] += one[k];
        }
        return true;
    }
    // keep: remember the pixel that was too different.
    bool alike(Side& s, const Squares& now, std::size_t size, bool keep) const {
        const auto& most = halfOf(s, size);
        const int wide = sizes[size];
        std::array<double, 2> sum{};
        return everywhere(s.eye, wide, [&](int x, int y) {
            if (!passes(s, most, now, wide, x, y, &sum)) {
                if (keep) {
                    refusals.insert(refusals.begin(), {unsigned(&s - sides.data()), size, x, y});
                    if (refusals.size() > 3) refusals.pop_back();
                }
                return false;
            }
            return sum[0] <= most[0].all && sum[1] <= most[1].all;
        });
    }

    const levels::Surface& surface;
    std::vector<Part> parts;
    Lists whole; // the triangles of each mesh of the model
    double step{};
    bool complete{true};
    // Nothing here changes an answer: what was drawn stays, and what refused a list is asked first.
    mutable std::array<Side, 36> sides;
    mutable std::array<unsigned, 36> order{};
    mutable std::vector<Refusal> refusals;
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
