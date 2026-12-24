#ifndef JPANATIVECULL_H
#define JPANATIVECULL_H

// Native 3DS particle drawing: the screen-space tests the emitter loop uses
// before it sets any GX state (JPAResource.cpp, JPANativeDrawGroup). Plain
// float math with no game headers, so the host test
// (Source/platforms/3ds/tests/particle_native_cull_test.cpp) checks the same
// code the game runs.
//
// The particle group's projection matrix (JPAEmitterWorkData::mPrjMtx, 3x4)
// maps a view-space point p to (s*q, t*q, q) with the visible picture at
// s, t in 0..1, for perspective and orthographic groups alike.
//
// A particle is bounded by a sphere around its view-space centre (twice its
// scaled quad: it covers the pivot shift and any rotation, see the batch
// loop). Three tests follow from it:
//  - outside: the sphere lies wholly beyond one side of the view (the quad
//    reaches no pixel);
//  - inside: the sphere lies wholly within the view (no corner needs its own
//    test);
//  - footprint: a rectangle in (s, t) that holds every point of the sphere
//    seen in front of the eye. Two emitters whose footprints do not meet
//    touch no common pixel, so the order in which they are drawn does not
//    change the picture (blending, depth test and depth writes act per
//    pixel).

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace jpa_native {

struct CullPlanes {
    float plane[5][4];
};

// In front of the eye, s >= 0, s <= 1, t >= 0, t <= 1, each with a unit
// normal (distances in view-space units). An orthographic matrix has no
// plane through the eye: every point is far in front of that one.
inline void makeCullPlanes(const float prj[3][4], CullPlanes& out) {
    for (int i = 0; i < 4; i++) {
        out.plane[0][i] = prj[2][i];
        out.plane[1][i] = prj[0][i];
        out.plane[2][i] = prj[2][i] - prj[0][i];
        out.plane[3][i] = prj[1][i];
        out.plane[4][i] = prj[2][i] - prj[1][i];
    }
    for (auto& plane : out.plane) {
        const float length = std::sqrt(plane[0] * plane[0] + plane[1] * plane[1] + plane[2] * plane[2]);
        if (length > 1.0e-12f) {
            for (float& value : plane) {
                value /= length;
            }
        } else {
            plane[0] = plane[1] = plane[2] = 0.0f;
            plane[3] = 1.0e30f;
        }
    }
}

enum class Side : unsigned char { outside, across, inside };

// Where a sphere lies: beyond one of the sides, across one, or inside all of
// them by more than the rounding of the corner test it replaces (1e-4 of the
// coordinates, some four hundred times what the products lose). The five
// distances are computed together and judged by their sign bits: on the ARM11
// each product waits eight cycles for the one before and each float compare
// stalls the core, so a loop that may stop early costs more than this.
inline Side sphereSide(const CullPlanes& planes, const float centre[3], float radius) {
    const auto sign = [](float value) { return std::bit_cast<std::int32_t>(value); };
    const float(*p)[4] = planes.plane;
    const float x = centre[0], y = centre[1], z = centre[2];
    const float a = p[0][0] * x + p[0][1] * y + p[0][2] * z + p[0][3];
    const float b = p[1][0] * x + p[1][1] * y + p[1][2] * z + p[1][3];
    const float c = p[2][0] * x + p[2][1] * y + p[2][2] * z + p[2][3];
    const float d = p[3][0] * x + p[3][1] * y + p[3][2] * z + p[3][3];
    const float e = p[4][0] * x + p[4][1] * y + p[4][2] * z + p[4][3];
    if ((sign(a + radius) | sign(b + radius) | sign(c + radius) | sign(d + radius) | sign(e + radius)) < 0) {
        return Side::outside;
    }
    const float reach = radius + 1.0e-4f * (std::fabs(x) + std::fabs(y) + std::fabs(z) + 1.0f);
    return (sign(reach - a) & sign(reach - b) & sign(reach - c) & sign(reach - d) & sign(reach - e)) < 0
               ? Side::inside
               : Side::across;
}

// Screen rectangle {s0, t0, s1, t1}. Empty when s0 > s1.
struct Rect {
    float s0, t0, s1, t1;
};

inline Rect emptyRect() {
    return {1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f};
}

inline bool rectEmpty(const Rect& r) {
    return r.s0 > r.s1 || r.t0 > r.t1;
}

inline void rectAdd(Rect& into, const Rect& r) {
    into.s0 = r.s0 < into.s0 ? r.s0 : into.s0;
    into.t0 = r.t0 < into.t0 ? r.t0 : into.t0;
    into.s1 = r.s1 > into.s1 ? r.s1 : into.s1;
    into.t1 = r.t1 > into.t1 ? r.t1 : into.t1;
}

// How far a unit sphere reaches along each row of the projection.
struct RowLengths {
    float row[3];
};

inline void makeRowLengths(const float prj[3][4], RowLengths& out) {
    for (int row = 0; row < 3; row++) {
        out.row[row] = std::sqrt(prj[row][0] * prj[row][0] + prj[row][1] * prj[row][1] + prj[row][2] * prj[row][2]);
    }
}

// The rectangle of a sphere in front of the eye. False when part of the
// sphere reaches the eye plane (q <= minQ): the footprint is then unknown
// (the quad may cover any part of the picture once clipped).
//
// Over the sphere, n = row . p + w lies within n(c) -+ r * |row| and the
// same holds for q; with q > 0 throughout, n / q is largest and smallest at
// the corners of that box: which one follows from the sign of n.
inline bool sphereRect(const float prj[3][4], const RowLengths& lengths, const float centre[3], float radius,
                       Rect& out) {
    float n[3], spread[3];
    for (int row = 0; row < 3; row++) {
        n[row] = prj[row][0] * centre[0] + prj[row][1] * centre[1] + prj[row][2] * centre[2] + prj[row][3];
        spread[row] = radius * lengths.row[row];
    }
    const float qLow = n[2] - spread[2], qHigh = n[2] + spread[2];
    if (!(qLow > 1.0e-4f * (qHigh > 1.0f ? qHigh : 1.0f))) {
        return false;
    }
    float low[2], high[2];
    for (int axis = 0; axis < 2; axis++) {
        const float nLow = n[axis] - spread[axis], nHigh = n[axis] + spread[axis];
        low[axis] = nLow / (nLow >= 0.0f ? qHigh : qLow);
        high[axis] = nHigh / (nHigh >= 0.0f ? qLow : qHigh);
    }
    out = {low[0], low[1], high[0], high[1]};
    return true;
}

// Rectangles that come closer than `margin` count as meeting: the margin
// covers rasterisation rounding (a pixel of the 400x240 picture is 0.0025 s
// and 0.0042 t; the default margin is several pixels).
constexpr float footprintMargin = 0.02f;

inline bool rectsMeet(const Rect& a, const Rect& b, float margin = footprintMargin) {
    if (rectEmpty(a) || rectEmpty(b)) {
        return false;
    }
    return a.s0 <= b.s1 + margin && b.s0 <= a.s1 + margin && a.t0 <= b.t1 + margin && b.t0 <= a.t1 + margin;
}

// The shapes that face the eye, every corner at its centre's depth
// (JPABaseShape::getType: billboard, direction billboard). A projected
// coordinate, the frame copy's, is straight on the screen. Divided at the
// corners it is straight on the surface: the same thing for these alone.
constexpr bool facesEye(unsigned type) {
    return type == 2 || type == 9;
}

// The share of the picture (0 to 1) a flat polygon of up to four corners
// covers. x, y, w: rows of a projection whose picture lies at -w..w. whole:
// the same without the picture's edges, 0 when a corner is behind the eye.
inline float pictureShare(const float* x, const float* y, const float* w, const float (*corners)[3], unsigned count,
                          float& whole) {
    struct Corner {
        float x, y, w;
    };
    // Each side of the picture adds at most one corner.
    Corner poly[8], cut[8];
    const auto area = [](const Corner* p, unsigned n) {
        float sum = 0.0f;
        for (unsigned i = 0; i < n; i++) {
            const Corner &a = p[i], &b = p[i + 1 < n ? i + 1 : 0];
            sum += (a.x / a.w) * (b.y / b.w) - (b.x / b.w) * (a.y / a.w);
        }
        return std::fabs(sum) * 0.125f; // half of it, of a picture of 2 by 2
    };
    bool front = true;
    for (unsigned i = 0; i < count; i++) {
        const float* p = corners[i];
        const auto row = [p](const float* r) { return r[0] * p[0] + r[1] * p[1] + r[2] * p[2] + r[3]; };
        poly[i] = {row(x), row(y), row(w)};
        front = front && poly[i].w > 1.0e-6f;
    }
    whole = front ? area(poly, count) : 0.0f;
    for (unsigned side = 0; side < 4; side++) {
        const auto inside = [side](const Corner& c) { return c.w + (side & 1 ? -1.0f : 1.0f) * (side & 2 ? c.y : c.x); };
        unsigned kept = 0;
        for (unsigned i = 0; i < count; i++) {
            const Corner &a = poly[i], &b = poly[i + 1 < count ? i + 1 : 0];
            const float da = inside(a), db = inside(b);
            if (da > 0.0f) {
                cut[kept++] = a;
            }
            if ((da > 0.0f) != (db > 0.0f)) {
                const float k = da / (da - db);
                cut[kept++] = {a.x + k * (b.x - a.x), a.y + k * (b.y - a.y), a.w + k * (b.w - a.w)};
            }
        }
        if (kept < 3) {
            return 0.0f;
        }
        count = kept;
        for (unsigned i = 0; i < count; i++) {
            poly[i] = cut[i];
        }
    }
    return area(poly, count);
}

// The share again of a rectangle that faces the eye, from its centre in view
// space and half its width and height.
inline float facingShare(const float* x, const float* y, const float* w, const float* centre, float halfWidth,
                         float halfHeight) {
    const auto row = [centre](const float* r) { return r[0] * centre[0] + r[1] * centre[1] + r[2] * centre[2] + r[3]; };
    // The picture may lie on its side: either axis can come from x or y.
    const auto half = [=](const float* r) { return halfWidth * std::fabs(r[0]) + halfHeight * std::fabs(r[1]); };
    const float at[2] = {row(x), row(y)}, reach[2] = {half(x), half(y)}, depth = row(w);
    const float across = std::min(depth + at[0], reach[0]) + std::min(depth - at[0], reach[0]);
    const float down = std::min(depth + at[1], reach[1]) + std::min(depth - at[1], reach[1]);
    return across > 0.0f && down > 0.0f ? across * down / (4.0f * depth * depth) : 0.0f;
}

// A scale animation (JPAExtraShape): from `in` to 1 until the part `rise` of a
// life, from 1 to `out` from the part `fall` on.
struct Growth {
    float rise, fall, in[2], out[2];
};

// The area of an emitter's particles at its fullest moment, on average and as
// a multiple of what the scale they were born with gives them: they are those
// born within `part` of a life.
inline float fullestGrowth(const Growth& g, float part) {
    constexpr unsigned steps = 32;
    float area[steps];
    for (unsigned i = 0; i < steps; i++) {
        const float t = (float(i) + 0.5f) / float(steps);
        area[i] = 1.0f;
        for (unsigned axis = 0; axis < 2; axis++) {
            area[i] *= std::fabs(t < g.rise   ? g.in[axis] + (1.0f - g.in[axis]) * t / g.rise
                                 : t > g.fall ? 1.0f + (g.out[axis] - 1.0f) * (t - g.fall) / (1.0f - g.fall)
                                              : 1.0f);
        }
    }
    const unsigned width = std::clamp(unsigned(part * float(steps) + 0.5f), 1u, steps);
    float most = 0.0f;
    for (unsigned first = 0; first + width <= steps; first++) {
        float sum = 0.0f;
        for (unsigned i = first; i < first + width; i++) {
            sum += area[i];
        }
        most = std::max(most, sum);
    }
    return most / float(width);
}

// Whether every other new particle of an emitter is left out and the one
// before it shows its image twice (JPANative.h Twin). All in screens, whole
// pictures of pixels: what the particles of the last picture covered; what
// the bursts born together in one picture will at their fullest; what this
// emitter's will. In ordinary rooms the most is ten, the light spirits'
// splashes reach thirty-three. A forecast can be half too high.
constexpr float heavyPicture = 12.0f, heavyForecast = 16.0f, heavyEmitter = 1.0f;
constexpr unsigned heavyCount = 24; // particles of an emitter
inline bool thins(float last, float bursts, float own) {
    return own >= heavyEmitter && (last >= heavyPicture || std::max(bursts, own) >= heavyForecast);
}

// The alpha test of two images joined in one draw. Apart, each shows only
// where it passes the test alone; joined, their alphas add up first, and half
// a splash more would show. Checked on 38 pictures of the light spirits'.
inline unsigned joinedReference(unsigned reference) {
    return std::min(255u, (reference * 27 + 10) / 20);
}

// GXSetAlphaCompare's test of one alpha (GX_NEVER 0 to GX_ALWAYS 7).
inline bool alphaPasses(unsigned compare, unsigned alpha, unsigned reference) {
    switch (compare) {
    case 0: return false;
    case 1: return alpha < reference;
    case 2: return alpha == reference;
    case 3: return alpha <= reference;
    case 4: return alpha > reference;
    case 5: return alpha != reference;
    case 6: return alpha >= reference;
    default: return true;
    }
}

// The alphas from zero to this one leave the picture as it was: the two-sided
// test (op: GX_AOP_AND, OR, XOR, XNOR) refuses each of them, or, for zero,
// the blend keeps what is there (zeroKeeps). -1: even zero shows. A test
// starts to pass at zero or at a reference or right after one, nowhere else.
inline int faintAlpha(unsigned compare0, unsigned reference0, unsigned op, unsigned compare1, unsigned reference1,
                      bool zeroKeeps) {
    const int lowest = zeroKeeps ? 1 : 0;
    const int starts[] = {lowest, int(reference0), int(reference0) + 1, int(reference1), int(reference1) + 1};
    int first = 256;
    for (const int alpha : starts) {
        if (alpha < lowest || alpha >= first) {
            continue;
        }
        const bool a = alphaPasses(compare0, unsigned(alpha), reference0);
        const bool b = alphaPasses(compare1, unsigned(alpha), reference1);
        if (op == 0 ? a && b : op == 1 ? a || b : op == 2 ? a != b : a == b) {
            first = alpha;
        }
    }
    return first - 1;
}

// One emitter of a particle group, as the run search sees it.
struct RunCandidate {
    enum Draws : unsigned char {
        nothing,  // draws no pixel (hidden, left out, no particle and no callback)
        own,      // draws at its place, never in a run
        runnable, // may share a batch with compatible emitters
    };
    Draws draws;
    bool barrier; // may draw anywhere (footprint unknown)
    bool done;    // drawn already (or pulled into an earlier run)
    Rect rect;    // footprint when not a barrier
};

// The emitters after `head` that are drawn together with it, in list order
// (members[0] = head). A candidate may be drawn at the head's place only if
// its footprint meets none of the emitters it passes, i.e. those still to be
// drawn after the run; a barrier ends the search. Members are marked done.
// Every pair of emitters whose order changes then has disjoint footprints,
// so the picture is the one the list order gives.
//
// A footprint costs a walk over the emitter's particles, so footprint(j)
// fills in c[j].barrier and c[j].rect only when the search reads them: the
// emitters after the last one that could join are never passed.
template <class Compatible, class Footprint>
unsigned gatherRun(RunCandidate* c, unsigned count, unsigned head, unsigned window, unsigned limit,
                   unsigned* members, Compatible compatible, Footprint footprint) {
    constexpr unsigned pendingLimit = 16;
    Rect pending[pendingLimit];
    unsigned pendingCount = 0, found = 1;
    members[0] = head;
    unsigned last = (count - head > window ? head + window : count - 1);
    while (last > head && (c[last].done || c[last].draws != RunCandidate::runnable || !compatible(head, last))) {
        last--;
    }
    for (unsigned j = head + 1; j <= last && found < limit; j++) {
        RunCandidate& t = c[j];
        if (t.done || t.draws == RunCandidate::nothing) {
            continue;
        }
        const bool joins = t.draws == RunCandidate::runnable && compatible(head, j);
        if (!joins || pendingCount != 0) {
            footprint(j);
        }
        if (joins) {
            bool meets = pendingCount != 0 && t.barrier;
            for (unsigned k = 0; k < pendingCount && !meets; k++) {
                meets = rectsMeet(t.rect, pending[k]);
            }
            if (!meets) {
                members[found++] = j;
                t.done = true;
                continue;
            }
        }
        if (t.barrier) {
            break;
        }
        if (pendingCount < pendingLimit) {
            pending[pendingCount++] = t.rect;
        } else {
            rectAdd(pending[pendingLimit - 1], t.rect);
        }
    }
    return found;
}

}  // namespace jpa_native

#endif
