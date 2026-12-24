#pragma once
// Mac-only: fewer triangles for what is small, as other index lists over the
// vertices a model already has (native/LEVEL_MAP_FORMAT.md).
//
// One step moves a point of the surface onto a neighbour: the triangles between
// the two go, the others around it take the neighbour's vertex. No vertex is
// made or changed. The cheapest step comes first, so the triangles left when the
// next step would cost more than an error are the level of that error.
//
// All the pieces of a model are reduced together. A point where two of them
// meet moves in both or in none, so no gap opens while they change together.
//
// The error is measured on the surfaces, not estimated, and both ways:
//   out   points all over every original triangle follow the surface through
//         all the steps: how far each is from the triangle that holds it now;
//   back  points all over every new triangle: how far each is from the original
//         triangles it stands for. Without this a triangle across a hollow cost
//         nothing (2.7 times the error of a level of Epona, 2026-12-21).
// At rest, and between the same two points in other poses of the skeleton.
// A picture's error also holds how far the texture slid over the surface. A
// colour or a normal that changed counts by the area it covers: a level of error
// e is seen where a pixel is about 2e wide. Three more things hold for a picture:
// a point only counts as covered by a triangle that faces its way, since the
// other side is not drawn; none goes more than half the way towards another
// layer of the model over or under it, or clothes would let the skin through;
// and a lit triangle that grows costs a 24th of its longest side, because what
// a lamp close to it does between its corners is lost.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <queue>
#include <tuple>
#include <utility>
#include <vector>

namespace dusk::levels {
using Place = std::array<double, 3>;
inline Place operator-(const Place& a, const Place& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
inline Place operator+(const Place& a, const Place& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
inline Place operator*(const Place& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
inline double dot(const Place& a, const Place& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline Place cross(const Place& a, const Place& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
inline double length(const Place& a) { return std::sqrt(dot(a, a)); }

struct Corner { // a vertex record
    Place at{};
    std::array<float, 3> normal{};
    std::array<float, 6> uv{};
    std::array<float, 4> colour{};
    std::uint32_t bone{};
};
using Triangle = std::array<std::uint32_t, 3>;

struct Surface {
    std::vector<Corner> corners;
    std::vector<Triangle> triangles;
    std::vector<std::uint16_t> material; // of each triangle: a point stays on its own
    std::vector<std::uint8_t> uvs;       // its coordinate sets in use, a bit each
    std::vector<std::uint8_t> lit;
    std::vector<std::uint8_t> both;      // drawn from both sides
    std::vector<std::uint8_t> locked;    // of each corner: it stays
    std::vector<float> bend;             // each corner's place in `poses` poses, one after the other
    unsigned poses{};
};
struct Rules {
    bool picture = true; // false: a white shadow caster, where only the place counts
    double most = 64;    // no step above this error
    // A colour difference up to `none` is of no account. What is over it may
    // cover, in a new triangle, one pixel of `full` or two pixels of half of it.
    double none = 8 / 255., full = 24 / 255.;
    double shade = .6;     // a unit normal's change as a change of the lit colour
    double turn = .2;      // smallest cosine between a face before and after a step
    double joint = .5;     // without poses: what a step onto another bone costs, as a share of its length
    double spacing = 10;   // units between the points measured on a triangle
    double wide = 24;      // a lit triangle that grows costs its longest side divided by this
    double layers = 32;    // how far to look for another layer: twice the largest error asked for
};

// Barycentric coordinates of the point of abc nearest to p.
inline Place nearest(const Place& p, const Place& a, const Place& b, const Place& c) {
    const Place ab = b - a, ac = c - a, ap = p - a;
    const double d1 = dot(ab, ap), d2 = dot(ac, ap);
    if (d1 <= 0 && d2 <= 0) return {1, 0, 0};
    const Place bp = p - b;
    const double d3 = dot(ab, bp), d4 = dot(ac, bp);
    if (d3 >= 0 && d4 <= d3) return {0, 1, 0};
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0 && d1 >= 0 && d3 <= 0) { const double v = d1 / (d1 - d3); return {1 - v, v, 0}; }
    const Place cp = p - c;
    const double d5 = dot(ab, cp), d6 = dot(ac, cp);
    if (d6 >= 0 && d5 <= d6) return {0, 0, 1};
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0 && d2 >= 0 && d6 <= 0) { const double w = d2 / (d2 - d6); return {1 - w, 0, w}; }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0 && d4 - d3 >= 0 && d5 - d6 >= 0) { const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6)); return {0, 1 - w, w}; }
    const double k = 1 / (va + vb + vc);
    return {1 - vb * k - vc * k, vb * k, vc * k};
}
inline double toSegment(const Place& p, const Place& a, const Place& b) {
    const Place e = b - a;
    const double l = dot(e, e), t = l > 0 ? std::clamp(dot(p - a, e) / l, 0., 1.) : 0;
    return length(p - (a + e * t));
}
// Points of a triangle, `steps` along its longest side, as barycentric
// coordinates: corners, sides and inside.
inline unsigned stepsOver(double longest, double spacing) { return unsigned(std::clamp(std::ceil(longest / spacing), 3., 8.)); }

class Reducer {
public:
    // A triangle of a level and the number of the input triangle whose piece it belongs to.
    using Level = std::vector<std::pair<std::uint32_t, Triangle>>;

    Reducer(const Surface& s, const Rules& r) : surface(s), rules(r), triangles(s.triangles) {
        const auto& corners = s.corners;
        std::map<Place, std::uint32_t> known;
        pointOf.assign(corners.size(), ~0u);
        std::vector<unsigned> border;
        for (const auto& t : triangles) for (const auto i : t) {
            if (pointOf[i] != ~0u) continue;
            const auto [found, fresh] = known.emplace(corners[i].at, std::uint32_t(points.size()));
            if (fresh) { points.push_back(corners[i].at); locked.push_back(0); }
            pointOf[i] = found->second;
            locked[found->second] |= s.locked[i];
        }
        alive.assign(triangles.size(), 1);
        around.resize(points.size());
        // A triangle with a repeated point draws no pixel: gone from the first level on.
        for (std::uint32_t t = 0; t < triangles.size(); ++t) {
            if (point(t, 0) == point(t, 1) || point(t, 1) == point(t, 2) || point(t, 0) == point(t, 2)) { alive[t] = 0; continue; }
            for (int k = 0; k < 3; ++k) around[point(t, k)].push_back(t);
        }
        std::map<Edge, unsigned> edges;
        for (std::uint32_t t = 0; t < triangles.size(); ++t)
            if (alive[t]) for (int k = 0; k < 3; ++k) ++edges[edge(point(t, k), point(t, (k + 1) % 3))];
        border.assign(points.size(), 0);
        for (const auto& [e, n] : edges) {
            if (n > 2) locked[e.first] = locked[e.second] = 1; // more than one sheet: none of them may part from the others
            if (n == 1) { ++border[e.first]; ++border[e.second]; }
        }
        onBorder.assign(points.size(), 0);
        for (std::size_t p = 0; p < points.size(); ++p) {
            onBorder[p] = border[p] != 0;
            if (border[p] && border[p] != 2) locked[p] = 1; // borders meet here
        }
        for (const auto& [e, n] : edges)
            if (n == 1) borderPoints[e] = {points[e.first], points[e.second], (points[e.first] + points[e.second]) * .5};
        dead.assign(points.size(), 0);
        stamp.assign(points.size(), 0);
        layPoints();
        if (rules.picture) findLayers();
        for (const auto& [e, n] : edges) { offer(e.first, e.second); offer(e.second, e.first); }
    }

    // The level of every error of `stops`, which ascend.
    std::vector<Level> run(const std::vector<double>& stops) {
        std::vector<Level> out;
        while (!heap.empty() && out.size() < stops.size()) {
            const Step c = heap.top();
            heap.pop();
            if (dead[c.from] || dead[c.to]) continue;
            if (c.fromStamp != stamp[c.from] || c.toStamp != stamp[c.to]) { offer(c.from, c.to); continue; }
            while (out.size() < stops.size() && c.cost > stops[out.size()]) out.push_back(level());
            if (out.size() == stops.size() || c.cost > rules.most) break;
            double cost;
            if (!wayOut(c.from, c.to, cost)) continue;
            if (!c.whole) {
                // The way back is the dearer half: only for a step whose turn has come.
                cost = std::max(cost, wayBack(cost));
                if (cost > c.cost) { heap.push({cost, c.from, c.to, c.fromStamp, c.toStamp, true}); continue; }
            }
            take(c.from, c.to);
        }
        while (out.size() < stops.size()) out.push_back(level());
        return out;
    }

private:
    using Edge = std::pair<std::uint32_t, std::uint32_t>;
    static Edge edge(std::uint32_t a, std::uint32_t b) { return {std::min(a, b), std::max(a, b)}; }
    struct Mark { // a measured point of the original surface
        Place at;
        std::array<float, 6> uv;
        std::array<float, 3> normal;
        std::array<float, 4> colour;
        float area; // its share of its triangle
        std::array<float, 2> room{1e30f, 1e30f}; // how far it may go against its face's normal and along it, for another layer
        std::uint32_t source;
    };
    struct Step {
        double cost;
        std::uint32_t from, to, fromStamp, toStamp;
        bool whole; // the way back is in the cost
        bool operator<(const Step& o) const { return std::tie(cost, from, to) > std::tie(o.cost, o.from, o.to); } // the cheapest on top
    };
    // World units a texture coordinate is worth on an original triangle; `flat`: for
    // one that has only one coordinate's change, or none, over it.
    struct Stretch { Place u{}, v{}; double flat{}; };

    std::uint32_t point(std::uint32_t t, int k) const { return pointOf[triangles[t][k]]; }
    bool touches(std::uint32_t t, std::uint32_t p) const { return point(t, 0) == p || point(t, 1) == p || point(t, 2) == p; }
    Level level() const {
        Level out;
        for (std::uint32_t t = 0; t < triangles.size(); ++t) if (alive[t]) out.push_back({t, triangles[t]});
        return out;
    }
    double longestSide(const Triangle& t) const {
        const auto &a = surface.corners[t[0]].at, &b = surface.corners[t[1]].at, &c = surface.corners[t[2]].at;
        return std::max({length(b - a), length(c - a), length(c - b)});
    }
    float bent(std::uint32_t corner, unsigned pose, int axis) const { return surface.bend[(std::size_t(corner) * surface.poses + pose) * 3 + unsigned(axis)]; }

    void layPoints() {
        held.resize(triangles.size());
        stretch.resize(triangles.size() * 3);
        // A corner or a side's point belongs to one triangle of each material.
        std::map<std::array<std::uint32_t, 4>, bool> laid;
        for (std::uint32_t t = 0; t < triangles.size(); ++t) {
            if (!alive[t]) continue;
            const auto& ix = surface.triangles[t];
            const Corner* v[3] = {&surface.corners[ix[0]], &surface.corners[ix[1]], &surface.corners[ix[2]]};
            const Place e1 = v[1]->at - v[0]->at, e2 = v[2]->at - v[0]->at;
            const double longest = longestSide(ix);
            for (int k = 0; k < 3; ++k) {
                auto& m = stretch[3 * t + k];
                const double a = v[1]->uv[2 * k] - v[0]->uv[2 * k], b = v[2]->uv[2 * k] - v[0]->uv[2 * k];
                const double c = v[1]->uv[2 * k + 1] - v[0]->uv[2 * k + 1], d = v[2]->uv[2 * k + 1] - v[0]->uv[2 * k + 1];
                const double det = a * d - b * c, most = std::max({std::abs(a), std::abs(b), std::abs(c), std::abs(d)});
                if (std::abs(det) > 1e-4 * most * most && most > 1e-6) { m.u = (e1 * d - e2 * c) * (1 / det); m.v = (e2 * a - e1 * b) * (1 / det); }
                else m.flat = most > 1e-6 ? longest / most : longest * 64;
            }
            const unsigned n = stepsOver(longest, rules.spacing), first = unsigned(marks.size());
            for (unsigned i = 0; i <= n; ++i) for (unsigned j = 0; i + j <= n; ++j) {
                const unsigned share[3] = {n - i - j, i, j};
                const int zeros = !share[0] + !share[1] + !share[2];
                if (zeros) {
                    std::array<std::uint32_t, 4> key{~0u, ~0u, 0, surface.material[t]};
                    if (zeros == 2) key[0] = ix[share[0] ? 0 : share[1] ? 1 : 2];
                    else {
                        const int without = !share[0] ? 0 : !share[1] ? 1 : 2, x = (without + 1) % 3, y = (without + 2) % 3;
                        const bool low = ix[x] < ix[y];
                        key = {ix[low ? x : y], ix[low ? y : x], share[low ? x : y] * 64 + n, surface.material[t]};
                    }
                    if (!laid.emplace(key, true).second) continue;
                }
                const double w[3] = {double(share[0]) / n, double(share[1]) / n, double(share[2]) / n};
                Mark s{};
                s.source = t;
                for (int k = 0; k < 3; ++k) {
                    for (int r = 0; r < 3; ++r) { s.at[r] += w[k] * v[k]->at[r]; s.normal[r] += float(w[k] * v[k]->normal[r]); }
                    for (int r = 0; r < 6; ++r) s.uv[r] += float(w[k] * v[k]->uv[r]);
                    for (int r = 0; r < 4; ++r) s.colour[r] += float(w[k] * v[k]->colour[r]);
                }
                held[t].push_back(std::uint32_t(marks.size()));
                marks.push_back(s);
                for (unsigned pose = 0; pose < surface.poses; ++pose) for (int r = 0; r < 3; ++r)
                    markBend.push_back(float(w[0] * bent(ix[0], pose, r) + w[1] * bent(ix[1], pose, r) + w[2] * bent(ix[2], pose, r)));
            }
            const float area = float(length(cross(e1, e2)) * .5 / std::max<std::size_t>(1, marks.size() - first));
            for (std::size_t m = first; m < marks.size(); ++m) marks[m].area = area;
        }
    }
    Place faceOf(const Triangle& t) const {
        const auto& a = surface.corners[t[0]].at;
        return cross(surface.corners[t[1]].at - a, surface.corners[t[2]].at - a);
    }
    // Does a face lie on the side original triangle `o` is seen from?
    bool sees(std::uint32_t o, const Place& face) const { return surface.both[o] || dot(faces[o], face) > 0; }
    // Half the way from each point to the next surface over and under it that is seen from the same side.
    void findLayers() {
        faces.resize(triangles.size());
        roomOf.assign(triangles.size(), {1e30f, 1e30f});
        std::vector<std::array<Place, 2>> box(triangles.size());
        for (std::uint32_t t = 0; t < triangles.size(); ++t) {
            if (!alive[t]) continue;
            const Place n = faceOf(triangles[t]);
            const double l = length(n);
            faces[t] = l > 0 ? n * (1 / l) : Place{};
            box[t] = {surface.corners[triangles[t][0]].at, surface.corners[triangles[t][0]].at};
            for (const auto i : triangles[t]) for (int r = 0; r < 3; ++r) {
                box[t][0][r] = std::min(box[t][0][r], surface.corners[i].at[r]);
                box[t][1][r] = std::max(box[t][1][r], surface.corners[i].at[r]);
            }
        }
        // The boxes again, a side after the other and a little wider: a quick look over all of them.
        const std::size_t count = triangles.size();
        std::array<std::vector<float>, 3> low, high;
        for (int r = 0; r < 3; ++r) for (std::uint32_t t = 0; t < count; ++t) {
            low[r].push_back(alive[t] ? std::nextafter(float(box[t][0][r]), -1e30f) : 1e30f);
            high[r].push_back(alive[t] ? std::nextafter(float(box[t][1][r]), 1e30f) : 1e30f);
        }
        std::vector<std::uint8_t> close(count);
        // Looked at along the face of t: what its points may meet lies over them there.
        struct Flat { double low[2]{1e30, 1e30}, high[2]{-1e30, -1e30}; };
        struct Other { Place a, b, c, face; double facing; Flat flat; };
        std::vector<Other> others;
        for (std::uint32_t t = 0; t < count; ++t) {
            if (held[t].empty()) continue;
            const Place& n = faces[t];
            others.clear();
            const Place side = std::abs(n[0]) < .7 ? Place{1, 0, 0} : Place{0, 1, 0}, u = cross(n, side), v = cross(n, u);
            const auto flat = [&](std::uint32_t o) {
                Flat out;
                for (const auto i : triangles[o]) for (int k = 0; k < 2; ++k) {
                    const double at = dot(surface.corners[i].at, k ? v : u);
                    out.low[k] = std::min(out.low[k], at - 5e-3); out.high[k] = std::max(out.high[k], at + 5e-3);
                }
                return out;
            };
            const Flat own = flat(t);
            std::array<float, 3> from, to;
            for (int r = 0; r < 3; ++r) {
                const double reach = rules.layers * std::abs(n[r]) + 1e-6;
                from[r] = std::nextafter(float(box[t][0][r] - reach), -1e30f);
                to[r] = std::nextafter(float(box[t][1][r] + reach), 1e30f);
            }
            std::fill(close.begin(), close.end(), std::uint8_t(1));
            for (int r = 0; r < 3; ++r) for (std::size_t o = 0; o < count; ++o) close[o] &= std::uint8_t(int(low[r][o] <= to[r]) & int(high[r][o] >= from[r]));
            for (std::uint32_t o = 0; o < count; ++o) {
                if (!close[o] || o == t || !alive[o]) continue;
                bool apart = false;
                for (int r = 0; r < 3 && !apart; ++r) {
                    const double reach = rules.layers * std::abs(n[r]) + 1e-6;
                    apart = box[o][0][r] > box[t][1][r] + reach || box[o][1][r] < box[t][0][r] - reach;
                }
                const double facing = dot(n, faces[o]);
                if (apart || !(surface.both[t] || surface.both[o] ? facing != 0 : facing > 0)) continue;
                if (touches(o, point(t, 0)) || touches(o, point(t, 1)) || touches(o, point(t, 2))) continue; // the same sheet goes on
                const auto f = flat(o);
                if (f.low[0] > own.high[0] || f.high[0] < own.low[0] || f.low[1] > own.high[1] || f.high[1] < own.low[1]) continue;
                others.push_back({surface.corners[triangles[o][0]].at, surface.corners[triangles[o][1]].at, surface.corners[triangles[o][2]].at, faces[o], facing, f});
            }
            for (const auto s : held[t]) {
                double best[2] = {rules.layers, rules.layers};
                const double x = dot(marks[s].at, u), y = dot(marks[s].at, v);
                for (const auto& o : others) {
                    if (x < o.flat.low[0] || x > o.flat.high[0] || y < o.flat.low[1] || y > o.flat.high[1]) continue;
                    const double away = dot(o.a - marks[s].at, o.face) / o.facing;
                    if (!(std::abs(away) < best[away > 0])) continue;
                    const Place foot = marks[s].at + n * away, w = nearest(foot, o.a, o.b, o.c);
                    if (length(o.a * w[0] + o.b * w[1] + o.c * w[2] - foot) < 1e-3) best[away > 0] = std::abs(away);
                }
                for (int side = 0; side < 2; ++side) if (best[side] < rules.layers) {
                    marks[s].room[side] = float(best[side] / 2);
                    roomOf[t][side] = std::min(roomOf[t][side], marks[s].room[side]);
                }
            }
        }
    }
    // Would a point of original triangle `o` that goes by `gap` come too near another layer?
    bool through(std::uint32_t o, const Place& gap, const std::array<float, 2>& room) const {
        const double along = dot(gap, faces[o]);
        return along > room[1] || -along > room[0];
    }
    // How far the texture of `source` moves in the world for a change of coordinates.
    double slide(std::uint32_t source, int set, double du, double dv) const {
        const auto& m = stretch[3 * source + unsigned(set)];
        if (m.flat) return (du * du + dv * dv) * m.flat * m.flat;
        const Place g = m.u * du + m.v * dv;
        return dot(g, g);
    }
    // The error of a mark on a triangle; -1: not its material or its side, or too near another
    // layer. `enough`: no nearer than the best so far.
    double against(std::uint32_t number, const Triangle& t, const Place& face, std::uint32_t owner, double enough, double& off) const {
        const Mark& s = marks[number];
        if (rules.picture && (surface.material[owner] != surface.material[s.source] || !sees(s.source, face))) return -1;
        const Corner &a = surface.corners[t[0]], &b = surface.corners[t[1]], &c = surface.corners[t[2]];
        const Place w = nearest(s.at, a.at, b.at, c.at), gap = a.at * w[0] + b.at * w[1] + c.at * w[2] - s.at;
        double place = dot(gap, gap);
        if (place >= enough * enough) return enough;
        if (rules.picture && through(s.source, gap, s.room)) return -1;
        for (unsigned pose = 0; pose < surface.poses; ++pose) {
            double d = 0;
            for (int r = 0; r < 3; ++r) {
                const double x = w[0] * bent(t[0], pose, r) + w[1] * bent(t[1], pose, r) + w[2] * bent(t[2], pose, r) - markBend[(std::size_t(number) * surface.poses + pose) * 3 + unsigned(r)];
                d += x * x;
            }
            place = std::max(place, d);
        }
        off = 0;
        if (!rules.picture) return std::sqrt(place);
        double slid = 0;
        for (int k = 0; k < 3; ++k) if (surface.uvs[s.source] >> k & 1)
            slid = std::max(slid, slide(s.source, k, w[0] * a.uv[2 * k] + w[1] * b.uv[2 * k] + w[2] * c.uv[2 * k] - s.uv[2 * k],
                                        w[0] * a.uv[2 * k + 1] + w[1] * b.uv[2 * k + 1] + w[2] * c.uv[2 * k + 1] - s.uv[2 * k + 1]));
        for (int r = 0; r < 4; ++r) off = std::max(off, std::abs(w[0] * a.colour[r] + w[1] * b.colour[r] + w[2] * c.colour[r] - s.colour[r]));
        // Without a light too: a texture coordinate may come from the normal.
        Place now{}, was{};
        for (int r = 0; r < 3; ++r) { now[r] = w[0] * a.normal[r] + w[1] * b.normal[r] + w[2] * c.normal[r]; was[r] = s.normal[r]; }
        const double n = length(now), m = length(was);
        if (n > 0 && m > 0) off = std::max(off, rules.shade * length(now * (1 / n) - was * (1 / m)));
        return std::sqrt(place + slid);
    }
    // Would the step `p` onto `q` leave a surface, and at what error by the way
    // out? Leaves the triangles after it in `fresh` and where the marks go in `moved`.
    bool wayOut(std::uint32_t p, std::uint32_t q, double& cost) {
        if (p == q || locked[p] || dead[p] || dead[q]) return false;
        auto& ring = around[p];
        std::erase_if(ring, [&](auto t) { return !alive[t]; });
        unsigned shared = 0;
        std::uint32_t across[2]{};
        for (const auto t : ring) if (touches(t, q)) {
            if (shared < 2) for (int k = 0; k < 3; ++k) if (point(t, k) != p && point(t, k) != q) across[shared] = point(t, k);
            ++shared;
        }
        // Along a border only from one border point to the next, inside only between two triangles.
        if (shared != (onBorder[p] ? 1u : 2u) || (onBorder[p] && !onBorder[q])) return false;
        if (shared == ring.size()) return false; // the last triangles of a part of the model
        // Nothing but the triangles that go may touch both points, or the surface would close on itself.
        for (const auto t : ring) for (int k = 0; k < 3; ++k) {
            const auto r = point(t, k);
            if (r == p || r == q || r == across[0] || (shared == 2 && r == across[1])) continue;
            for (const auto o : around[q]) if (alive[o] && touches(o, r)) return false;
        }
        // Each vertex record of p in use becomes one record of q, that of a triangle
        // that goes: the same mesh and the same side of a seam.
        unsigned pairs = 0;
        std::array<std::pair<std::uint32_t, std::uint32_t>, 16> becomes;
        for (const auto t : ring) if (touches(t, q)) {
            std::uint32_t from = 0, to = 0;
            for (int k = 0; k < 3; ++k) { if (point(t, k) == p) from = triangles[t][k]; else if (point(t, k) == q) to = triangles[t][k]; }
            bool known = false;
            for (unsigned m = 0; m < pairs; ++m) if (becomes[m].first == from) { if (becomes[m].second != to) return false; known = true; }
            if (!known) { if (pairs == becomes.size()) return false; becomes[pairs++] = {from, to}; }
        }
        cost = 0;
        if (!surface.poses) for (unsigned m = 0; m < pairs; ++m)
            if (surface.corners[becomes[m].first].bone != surface.corners[becomes[m].second].bone) cost = rules.joint * length(points[p] - points[q]);
        fresh.clear(); owners.clear(); turned.clear();
        for (const auto t : ring) {
            if (touches(t, q)) continue;
            Triangle n = triangles[t];
            for (auto& i : n) if (pointOf[i] == p) {
                unsigned m = 0;
                while (m < pairs && becomes[m].first != i) ++m;
                if (m == pairs) return false; // a seam that does not lead to q
                i = becomes[m].second;
            }
            const Place before = faceOf(triangles[t]), after = faceOf(n);
            const double lb = length(before), la = length(after);
            if (!(la > 1e-9 * (lb + 1e-9)) || (lb > 0 && dot(before, after) < rules.turn * lb * la)) return false;
            if (rules.picture && surface.lit[t])
                if (const double side = longestSide(n); side > longestSide(surface.triangles[t])) cost = std::max(cost, side / rules.wide);
            fresh.push_back(n); owners.push_back(t); turned.push_back(after);
        }
        moved.clear();
        covered.assign(fresh.size(), 0);
        for (const auto t : ring) for (const auto s : held[t]) {
            double best = 1e30, off = 0;
            std::uint32_t where = 0;
            for (std::uint32_t k = 0; k < fresh.size(); ++k) {
                double o = 0;
                const double e = against(s, fresh[k], turned[k], owners[k], best, o);
                if (e >= 0 && e < best) { best = e; where = k; off = o; }
            }
            if (best > rules.most) return false;
            cost = std::max(cost, best);
            if (off > rules.none) covered[where] += off * marks[s].area;
            moved.push_back({s, where});
        }
        for (const double c : covered) cost = std::max(cost, .5 * std::sqrt(c / rules.full));
        other = ~0u;
        if (onBorder[p]) {
            for (const auto t : ring) for (int k = 0; k < 3; ++k) {
                const auto r = point(t, k);
                if (r != p && r != q && borderPoints.count(edge(p, r))) other = r;
            }
            if (other == ~0u || !borderPoints.count(edge(p, q)) || borderPoints.count(edge(other, q))) return false;
            for (const auto& e : {edge(p, q), edge(p, other)}) for (const auto& s : borderPoints[e]) cost = std::max(cost, toSegment(s, points[other], points[q]));
        }
        return cost <= rules.most;
    }
    // The farthest point of the triangles in `fresh` from the original ones under
    // the ring they fill, and next to it: one that only reaches into the ring may
    // have all its marks outside. A point within `enough` is not looked at further.
    double wayBack(double enough) {
        under.clear();
        const auto add = [&](std::size_t from) {
            std::sort(under.begin() + std::ptrdiff_t(from), under.end());
            under.erase(std::unique(under.begin() + std::ptrdiff_t(from), under.end()), under.end());
        };
        for (const auto& [s, k] : moved) under.push_back(marks[s].source);
        add(0);
        const auto inside = under.size();
        for (const auto& t : fresh) for (const auto i : t) for (const auto o : around[pointOf[i]])
            if (alive[o]) for (const auto s : held[o]) if (!std::binary_search(under.begin(), under.begin() + std::ptrdiff_t(inside), marks[s].source)) under.push_back(marks[s].source);
        add(inside);
        double worst = enough;
        for (std::size_t k = 0; k < fresh.size(); ++k) {
            const auto& t = fresh[k];
            const Corner &a = surface.corners[t[0]], &b = surface.corners[t[1]], &c = surface.corners[t[2]];
            const unsigned n = stepsOver(longestSide(t), rules.spacing);
            for (unsigned i = 0; i <= n; ++i) for (unsigned j = 0; i + j <= n; ++j) {
                const Place w{double(n - i - j) / n, double(i) / n, double(j) / n}, at = a.at * w[0] + b.at * w[1] + c.at * w[2];
                if (w[0] == 1 || w[1] == 1 || w[2] == 1) continue; // a corner is a point of the original
                double best = 1e30;
                for (const auto o : under) {
                    if (rules.picture && (surface.material[o] != surface.material[owners[k]] || !sees(o, turned[k]))) continue;
                    const auto& u = surface.triangles[o];
                    const Corner &x = surface.corners[u[0]], &y = surface.corners[u[1]], &z = surface.corners[u[2]];
                    const Place v = nearest(at, x.at, y.at, z.at), gap = x.at * v[0] + y.at * v[1] + z.at * v[2] - at;
                    double d = dot(gap, gap);
                    if (rules.picture && through(o, gap * -1, roomOf[o])) continue;
                    for (unsigned pose = 0; pose < surface.poses && d < best; ++pose) {
                        double e = 0;
                        for (int r = 0; r < 3; ++r) {
                            const double g = v[0] * bent(u[0], pose, r) + v[1] * bent(u[1], pose, r) + v[2] * bent(u[2], pose, r) -
                                             w[0] * bent(t[0], pose, r) - w[1] * bent(t[1], pose, r) - w[2] * bent(t[2], pose, r);
                            e += g * g;
                        }
                        d = std::max(d, e);
                    }
                    if (rules.picture && d < best) {
                        double slid = 0;
                        for (int s = 0; s < 3; ++s) if (surface.uvs[o] >> s & 1)
                            slid = std::max(slid, slide(o, s, w[0] * a.uv[2 * s] + w[1] * b.uv[2 * s] + w[2] * c.uv[2 * s] - v[0] * x.uv[2 * s] - v[1] * y.uv[2 * s] - v[2] * z.uv[2 * s],
                                                        w[0] * a.uv[2 * s + 1] + w[1] * b.uv[2 * s + 1] + w[2] * c.uv[2 * s + 1] - v[0] * x.uv[2 * s + 1] - v[1] * y.uv[2 * s + 1] - v[2] * z.uv[2 * s + 1]));
                        d += slid;
                    }
                    best = std::min(best, d);
                    if (best <= worst * worst) break;
                }
                worst = std::max(worst, std::sqrt(best));
                if (worst > rules.most) return worst;
            }
        }
        return worst;
    }
    // The step wayOut looked at last.
    void take(std::uint32_t p, std::uint32_t q) {
        near.clear();
        for (const auto t : around[p]) {
            for (int k = 0; k < 3; ++k) near.push_back(point(t, k));
            held[t].clear();
            if (touches(t, q)) alive[t] = 0;
        }
        for (std::size_t k = 0; k < fresh.size(); ++k) { triangles[owners[k]] = fresh[k]; around[q].push_back(owners[k]); }
        for (const auto& [s, k] : moved) held[owners[k]].push_back(s);
        if (other != ~0u) {
            auto a = std::move(borderPoints[edge(p, q)]);
            const auto b = std::move(borderPoints[edge(p, other)]);
            borderPoints.erase(edge(p, q));
            borderPoints.erase(edge(p, other));
            a.insert(a.end(), b.begin(), b.end());
            borderPoints[edge(other, q)] = std::move(a);
        }
        dead[p] = 1;
        around[p].clear();
        auto& ring = around[q];
        std::erase_if(ring, [&](auto t) { return !alive[t]; });
        std::sort(ring.begin(), ring.end());
        ring.erase(std::unique(ring.begin(), ring.end()), ring.end());
        std::sort(near.begin(), near.end());
        near.erase(std::unique(near.begin(), near.end()), near.end());
        for (const auto r : near) ++stamp[r];
        for (const auto r : near) if (r != q && r != p) { offer(r, q); offer(q, r); }
    }
    void offer(std::uint32_t p, std::uint32_t q) {
        double cost;
        if (wayOut(p, q, cost)) heap.push({cost, p, q, stamp[p], stamp[q], false});
    }

    const Surface& surface;
    const Rules rules;
    std::vector<Triangle> triangles;
    std::vector<std::uint32_t> pointOf; // of each corner
    std::vector<Place> points;
    std::vector<std::uint8_t> locked, onBorder, dead, alive;
    std::vector<unsigned> stamp;
    std::vector<std::vector<std::uint32_t>> around, held; // triangles of a point, marks of a triangle
    std::vector<Mark> marks;
    std::vector<float> markBend;
    std::vector<Place> faces;    // of the original triangles
    std::vector<std::array<float, 2>> roomOf; // the least of a triangle's marks
    std::vector<Stretch> stretch;
    std::map<Edge, std::vector<Place>> borderPoints;
    std::priority_queue<Step> heap;
    // The step being looked at.
    std::vector<Triangle> fresh;
    std::vector<Place> turned;
    std::vector<std::uint32_t> owners, under, near;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> moved;
    std::vector<double> covered;
    std::uint32_t other = ~0u;
};
}
