#pragma once
// The game's lines (line materials 0 and 1 of m_Do_ext.cpp: ropes, reins, hair, threads, water weeds) as
// records of their own (QueuedKind::lines). The game thread sends the points the lines go through and what
// lights them, all by value; the thread that holds the GPU makes everything else, straight into the
// renderer's transient buffer.
//
// What it makes is, bit for bit, what the game thread made before: the strips of
// mDoExt_3DlineMat0_c::update and mDoExt_3DlineMat1_c::update (two vertices at every point, across the
// line of sight, with opposite normals in steps of 1/64) and the light nativeLines::addVertex gives each
// vertex. The drawing thread rounds as the game's does (native_queue_ctru.cpp run()), and none of this
// reads anything but the record. Header-only: test_repeated_work.py lines compares it with the game's code.
#include "billboards.hpp"
#include "contracts.hpp"
#include "../../../extern/aurora/include/dolphin/ppc_math.h"
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace dusk::pica {
struct LineLight {
    std::array<float, 3> position{}, direction{}, color{}, angle{}, distance{};
};
inline constexpr unsigned maxLineLights = 6;
// One material: `lines` lines of `points` points each. The points follow the frame, line after line: the
// places of its points (three floats each) and, in a sized material, their sizes (a float each). Values only.
struct LineFrame {
    std::array<std::array<float, 4>, 3> view{};
    std::array<float, 3> eye{}, ambient{};
    std::array<LineLight, maxLineLights> lights{};
    // Half the width of the strips, what it loses at each of the last `taper` points, and what every
    // width is multiplied by (the opacity of the actor).
    float width{}, step{}, scale{1};
    // The texture's coordinate runs along the lines, from one to the next: length * run[0] * run[1].
    std::array<float, 2> run{};
    std::array<float, 2> uvScale{};
    std::uint16_t lines{}, points{}, taper{};
    std::uint8_t lightCount{};
    bool sized{}, textured{};
    std::array<std::uint8_t, 3> unused{};
};
static_assert(std::is_trivially_copyable_v<LineFrame> && sizeof(LineFrame) % 4 == 0);

namespace linestrips {
// The points one record carries, in bytes. The largest material, the 60 weeds of Hena's shop, takes 10,800.
inline constexpr std::size_t maxPointBytes = 12 * 1024;
constexpr bool fits(unsigned lines, unsigned points, bool sized) {
    return std::uint64_t(lines) * points <= maxPointBytes / (sized ? 16 : 12);
}
constexpr std::size_t lineBytes(const LineFrame& f) { return std::size_t(f.points) * (f.sized ? 16 : 12); }
constexpr std::size_t pointBytes(const LineFrame& f) { return f.lines * lineBytes(f); }
constexpr unsigned vertexCount(const LineFrame& f) { return 2u * f.lines * f.points; }
constexpr unsigned indexCount(const LineFrame& f) { return 6u * f.lines * (f.points - 1u); }
constexpr bool valid(const LineFrame& f) {
    return f.lines && f.points >= 2 && f.lightCount <= maxLineLights && fits(f.lines, f.points, f.sized);
}

namespace detail {
inline float root(float x) {
#if defined(__arm__)
    float r;  // without the errno of a negative number, which no caller has
    __asm__("vsqrt.f32 %0, %1" : "=t"(r) : "t"(x));
    return r;
#else
    return std::sqrt(x);
#endif
}
inline std::uint32_t bits(float x) { return std::bit_cast<std::uint32_t>(x); }
// The value, or 0 for one below it.
inline float above(float x) {
    return std::bit_cast<float>(bits(x) & ~std::uint32_t(std::int32_t(bits(x)) >> 31));
}
// Without its fraction. What is not a number (a point that is no place) gives 0, as the ARM11 converts it.
inline int whole(float x) {
#if !defined(__arm__)
    if (x != x) return 0;
#endif
    return int(x);
}
// PSVECSquareMag as the 3DS computes it.
inline float squareMag(float x, float y, float z) {
    return dusk_fmaf_device(dusk_fmaf_device(z, z, x * x), 1.0f, y * y);
}
// PSVECNormalize's factor for a vector with this square, a positive normal number.
inline float inverseRoot(float square) {
    const double estimate = dusk_frsqrte_f32_fast(square);
    const float halved = float(estimate * 0.5);
    return dusk_fmaf_device(-float(estimate * estimate), square, 3.0f) * halved;
}

inline constexpr int stretch = 16;  // points worked at a time
// A point of a line: the vertices at its two sides and the normal of the first; the other's is opposite.
struct Pair {
    float a[3], b[3], normal[3];
    float along;  // the texture's coordinate
};
// A line on its way through the stretches.
struct Walk {
    const float* point;
    const float* size;
    int left;  // points still to come
    float width, along;
    float side[3], normal[3];  // at the point before
};

// The next `count` points of a line.
template <bool Sized, bool Textured>
void strip(const LineFrame& f, Walk& w, int count, Pair* out) {
    const float eyeX = f.eye[0], eyeY = f.eye[1], eyeZ = f.eye[2];
    for (Pair* const end = out + count; out != end; out++, w.point += 3, w.left--) {
        const float x = w.point[0], y = w.point[1], z = w.point[2];
        const float sx = w.side[0], sy = w.side[1], sz = w.side[2];
        out->along = w.along;
        if (w.left == 1) {
            // The last point: the normals and the side of the one before, and no side where a line tapers.
            const bool closed = !Sized && f.taper != 0;
            out->a[0] = closed ? x : x + sx, out->a[1] = closed ? y : y + sy, out->a[2] = closed ? z : z + sz;
            out->b[0] = closed ? x : x - sx, out->b[1] = closed ? y : y - sy, out->b[2] = closed ? z : z - sz;
            out->normal[0] = w.normal[0], out->normal[1] = w.normal[1], out->normal[2] = w.normal[2];
            continue;
        }
        const float dx = w.point[3] - x, dy = w.point[4] - y, dz = w.point[5] - z;
        if (Textured) {
            w.along += root(squareMag(dx, dy, dz)) * f.run[0] * f.run[1];
        }
        // Across the line and the line of sight (cXyz::outprod, cXyz::normalizeZP).
        const float ex = x - eyeX, ey = y - eyeY, ez = z - eyeZ;
        float cx = dy * ez - dz * ey, cy = dz * ex - dx * ez, cz = dx * ey - dy * ex;
        const float square = (cz * cz + cx * cx) + cy * cy;
        // cXyz::isNearZeroSquare sums the squares another way: it is only asked near its limit, 8e-11.
        if (square < 1e-10f && squareMag(cx, cy, cz) < 8e-11f) {
            cx = cy = cz = 0.0f;
        } else {
            const float one = inverseRoot(square);
            cx *= one, cy *= one, cz *= one;
        }
        const float nx = float(whole(cx * 64.0f)) * (1.0f / 64.0f), ny = float(whole(cy * 64.0f)) * (1.0f / 64.0f),
                    nz = float(whole(cz * 64.0f)) * (1.0f / 64.0f);
        const bool first = w.left == f.points;
        float width;
        if (Sized) {
            width = *w.size++ * f.scale;
        } else {
            if (!first && w.left - 1 < f.taper) {
                w.width -= f.step;
            }
            width = w.width * f.scale;
        }
        cx *= width, cy *= width, cz *= width;
        out->normal[0] = nx, out->normal[1] = ny, out->normal[2] = nz;
        if (first) {
            out->a[0] = x + cx, out->a[1] = y + cy, out->a[2] = z + cz;
            out->b[0] = x - cx, out->b[1] = y - cy, out->b[2] = z - cz;
        } else {
            // Halfway between the ends of the two segments that meet here.
            out->a[0] = ((x + sx) + (x + cx)) * 0.5f, out->a[1] = ((y + sy) + (y + cy)) * 0.5f,
            out->a[2] = ((z + sz) + (z + cz)) * 0.5f;
            out->b[0] = ((x - sx) + (x - cx)) * 0.5f, out->b[1] = ((y - sy) + (y - cy)) * 0.5f,
            out->b[2] = ((z - sz) + (z - cz)) * 0.5f;
        }
        w.side[0] = cx, w.side[1] = cy, w.side[2] = cz;
        w.normal[0] = nx, w.normal[1] = ny, w.normal[2] = nz;
    }
}

// A light as the loops take it. Most vertices it cannot reach are told by a few sums: with n the normal
// and p the place of a vertex, both sides of n.light - n.p round to within nine halves of an ulp of what
// the lighting itself computes; `doubt` allows more than twice that for the farthest place the renderer
// takes (contracts.cpp: 2^20). A vertex below -doubt gets nothing from this light; the others are lit.
struct Lamp {
    const LineLight* light;
    std::uint32_t doubt;  // the word of -doubt: a larger word is a smaller number
    bool cone, falls;
};
inline Lamp lamp(const LineLight& l) {
    const float size = std::fabs(l.position[0]) + std::fabs(l.position[1]) + std::fabs(l.position[2]);
    return {&l, bits(-1.2e-6f * (size + 3.0f * 0x1p20f)), l.angle != std::array<float, 3>{1, 0, 0},
            l.distance != std::array<float, 3>{1, 0, 0}};
}
struct Corner {
    float x, y, z, nx, ny, nz, r, g, b;
};
struct Side {
    float nx, ny, nz, first, second;
};
// A vertex a light reaches, on its way through shine().
struct Item {
    float x, y, z, square, distance, inverse, share, angle, fall;
    Corner* corner;
};

// The share of a light for `count` vertices, added to their colours. A turn works on three of them, two
// of those begun in earlier turns, so that nothing waits for a root or a quotient: item[-2], item[-1]
// and two past the end are there to be written.
template <bool Cone, bool Falls>
__attribute__((noinline)) void shine(const LineLight& light, Item* item, int count) {
    // Nothing the loop writes is the light, which the compiler cannot know: it stays in registers.
    const float toX = light.direction[0], toY = light.direction[1], toZ = light.direction[2];
    const float red = light.color[0], green = light.color[1], blue = light.color[2];
    const float a0 = light.angle[0], a1 = light.angle[1], a2 = light.angle[2];
    const float k0 = light.distance[0], k1 = light.distance[1], k2 = light.distance[2];
    for (Item* const end = item + count + 2; item != end; item++) {
        const Item& two = item[-2];
        Item& one = item[-1];
        const Corner& at = *one.corner;
        Corner& to = *two.corner;
        // Everything is read before anything is written, so that the rest can go in any order.
        const float share = two.share, angle = two.angle, fall = two.fall, r = to.r, g = to.g, b = to.b;
        const float square = item->square, oneSquare = one.square, oneDistance = one.distance, inverse = one.inverse;
        const float nx = at.nx, ny = at.ny, nz = at.nz;
        float x = one.x, y = one.y, z = one.z;
        // This turn's: how far the light is.
        const float distance = root(square);
        const float newInverse = 1.0f / distance;
        // The one before: how much it faces the light, the cone and the falloff.
        x *= inverse, y *= inverse, z *= inverse;
        const float facing = nx * x + ny * y + nz * z;
        float cone = 1.0f, away = 1.0f;
        if (Cone) {
            const float cosine = above(x * toX + y * toY + z * toZ);
            cone = a0 + a1 * cosine + a2 * cosine * cosine;
        }
        if (Falls) {
            away = k0 + k1 * oneDistance + k2 * oneSquare;
        }
        // The one before that: its colour. The falloff is 1 or more: dKy_nativeGlobalLights gives 1 and
        // two numbers that are never below 0.
        float given = above(share);
        if (Falls) {
            given *= (Cone ? above(angle) : 1.0f) / fall;
        } else if (Cone) {
            given *= above(angle);
        }
        const float newR = r + given * red, newG = g + given * green, newB = b + given * blue;
        item->distance = distance, item->inverse = newInverse;
        one.share = facing;
        if (Cone) one.angle = cone;
        if (Falls) one.fall = away;
        to.r = newR, to.g = newG, to.b = newB;
    }
}

// Adds a light to the corners of `count` points.
inline void light(const Lamp& lamp, const Side* side, Corner* corner, int count) {
    const LineLight& l = *lamp.light;
    const float lx = l.position[0], ly = l.position[1], lz = l.position[2];
    const std::uint32_t doubt = lamp.doubt;
    Corner* reached[2 * stretch];
    Corner** next = reached;
    Corner* at = corner;
    for (const Side* const end = side + count; side != end; side++) {
        const float to = side->nx * lx + side->ny * ly + side->nz * lz;
        const float first = to - side->first, second = side->second - to;
        if (bits(first) <= doubt) *next++ = at;
        at++;
        if (bits(second) <= doubt) *next++ = at;
        at++;
    }
    const int found = int(next - reached);
    if (found == 0) {
        return;
    }
    Item item[2 * stretch + 4];
    Corner spare{};
    const Item none = {0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, &spare};
    item[0] = item[1] = item[found + 2] = item[found + 3] = none;
    for (int i = 0; i < found; i++) {
        Corner* const c = reached[i];
        Item& to = item[i + 2];
        const float x = lx - c->x, y = ly - c->y, z = lz - c->z;
        const float square = x * x + y * y + z * z;
        to.x = x, to.y = y, to.z = z, to.corner = c;
        // A light in the vertex itself gives it nothing: any distance but 0 will do.
        to.square = square == 0.0f ? 1.0f : square;
    }
    (lamp.cone ? lamp.falls ? shine<true, true> : shine<true, false> : lamp.falls ? shine<false, true> : shine<false, false>)(l, item + 2, found);
}

inline std::uint8_t channel(float value) {
    const int all = whole(value * 255.0f + 0.5f);  // no value here is below 0
    return std::uint8_t(all > 255 ? 255 : all);
}

template <bool Sized, bool Textured>
void write(const LineFrame& f, const std::byte* points, Vertex* v, std::uint16_t* index) {
    Lamp lamps[maxLineLights];
    for (unsigned l = 0; l < f.lightCount; l++) lamps[l] = lamp(f.lights[l]);
    const std::size_t bytes = lineBytes(f);
    float along = 0.0f;
    unsigned base = 0;
    for (unsigned line = 0; line < f.lines; line++, points += bytes) {
        const auto* first = reinterpret_cast<const float*>(points);
        Walk walk{first, first + 3 * f.points, f.points, f.width, along, {}, {}};
        while (walk.left != 0) {
            const int count = walk.left < stretch ? walk.left : stretch;
            Pair pair[stretch];
            Corner corner[2 * stretch];
            Side side[stretch];
            strip<Sized, Textured>(f, walk, count, pair);
            for (int i = 0; i < count; i++) {
                const Pair& p = pair[i];
                const float nx = p.normal[0], ny = p.normal[1], nz = p.normal[2];
                const auto place = [&](const float (&from)[3], Corner& to) __attribute__((always_inline)) {
                    to.x = f.view[0][0] * from[0] + f.view[0][1] * from[1] + f.view[0][2] * from[2] + f.view[0][3];
                    to.y = f.view[1][0] * from[0] + f.view[1][1] * from[1] + f.view[1][2] * from[2] + f.view[1][3];
                    to.z = f.view[2][0] * from[0] + f.view[2][1] * from[1] + f.view[2][2] * from[2] + f.view[2][3];
                    to.r = f.ambient[0], to.g = f.ambient[1], to.b = f.ambient[2];
                    return nx * to.x + ny * to.y + nz * to.z;
                };
                Corner* const c = &corner[2 * i];
                side[i] = {nx, ny, nz, place(p.a, c[0]), place(p.b, c[1])};
                c[0].nx = nx, c[0].ny = ny, c[0].nz = nz;
                c[1].nx = -nx, c[1].ny = -ny, c[1].nz = -nz;
            }
            for (unsigned l = 0; l < f.lightCount; l++) light(lamps[l], side, corner, count);
            using billboards::settle;
            for (int i = 0; i < 2 * count; i++, v++) {
                const Corner& c = corner[i];
                v->position = {settle(c.x), settle(c.y), settle(c.z)};
                v->normal = {};
                v->uv = {};
                if (Textured) {
                    v->uv[0] = {settle((i & 1) ? f.uvScale[0] : 0.0f), settle(1.0f - pair[i >> 1].along * f.uvScale[1])};
                }
                v->color = {channel(c.r), channel(c.g), channel(c.b), 255};
                v->boneRows = {};
                v->weights = {255, 0, 0, 0};
            }
        }
        along = walk.along;
        // The triangles of the line's strip, in its order.
        for (unsigned k = 0; k < 2u * f.points - 2u; k++, index += 3) {
            index[0] = std::uint16_t(base + k), index[1] = std::uint16_t(base + k + 1), index[2] = std::uint16_t(base + k + 2);
        }
        base += 2u * f.points;
    }
}
}  // namespace detail

// The vertices and indices (vertexCount, indexCount) of a valid frame and its points, word aligned.
inline void expand(const LineFrame& f, const std::byte* points, Vertex* v, std::uint16_t* index) {
    (f.sized ? f.textured ? detail::write<true, true> : detail::write<true, false>
             : f.textured ? detail::write<false, true> : detail::write<false, false>)(f, points, v, index);
}
}  // namespace linestrips
}  // namespace dusk::pica
