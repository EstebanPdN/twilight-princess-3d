#pragma once
// Mac-only: very few triangles for what is a few pixels tall, over the vertices
// it already has (native/LEVEL_MAP_FORMAT.md).
//
// The steps are those of mesh_levels.hpp, a point onto a neighbour and the
// cheapest first, but a step costs an average and not its worst point: the
// squared distance to the planes of the original triangles, by their area, and
// that of the texture, the colour and the normal to what they had at that place
// (Garland and Heckbert 1997, Hoppe 1999). A texture may break at a seam and a
// small part may go. So no number here says from where a list may be drawn:
// mesh_look.hpp compares the pictures.
#include "mesh_levels.hpp"

namespace dusk::levels {
class Shrinker {
public:
    // What a whole step of each is worth, in units: a coordinate counts as this
    // share of the way it moves the texture.
    struct Weights { double slide, colour, normal, border; };

    Shrinker(const Surface& s, const Weights& w) : triangles(s.triangles) {
        const auto& corners = s.corners;
        std::map<Place, std::uint32_t> known;
        pointOf.assign(corners.size(), ~0u);
        meshOf.assign(corners.size(), 0);
        for (std::size_t t = 0; t < triangles.size(); ++t) for (const auto i : triangles[t]) {
            meshOf[i] = s.material[t];
            if (pointOf[i] != ~0u) continue;
            const auto [found, fresh] = known.emplace(corners[i].at, std::uint32_t(points.size()));
            if (fresh) { points.push_back(corners[i].at); locked.push_back(0); }
            pointOf[i] = found->second;
            locked[found->second] |= s.locked[i];
        }
        alive.assign(triangles.size(), 1);
        around.resize(points.size()); place.resize(points.size());
        stamp.assign(points.size(), 0); dead.assign(points.size(), 0);
        looks.resize(corners.size()); drawn.resize(corners.size());

        // Twice the area of each mesh in the world and on its texture.
        std::vector<std::array<double, 2>> area(1 + std::size_t(*std::max_element(s.material.begin(), s.material.end())));
        for (std::size_t t = 0; t < triangles.size(); ++t) {
            const Corner &a = corners[triangles[t][0]], &b = corners[triangles[t][1]], &c = corners[triangles[t][2]];
            area[s.material[t]][0] += length(cross(b.at - a.at, c.at - a.at));
            area[s.material[t]][1] += std::abs(double(b.uv[0] - a.uv[0]) * (c.uv[1] - a.uv[1]) - double(c.uv[0] - a.uv[0]) * (b.uv[1] - a.uv[1]));
        }
        for (std::size_t i = 0; i < corners.size(); ++i) if (pointOf[i] != ~0u) {
            const auto& c = corners[i];
            const auto [wide, flat] = area[meshOf[i]];
            const double unit = flat > 1e-9 ? w.slide * std::sqrt(wide / flat) : 0;
            looks[i] = {c.uv[0] * unit, c.uv[1] * unit, c.colour[0] * w.colour, c.colour[1] * w.colour, c.colour[2] * w.colour,
                        c.normal[0] * w.normal, c.normal[1] * w.normal, c.normal[2] * w.normal};
        }

        std::map<Edge, std::pair<unsigned, std::uint32_t>> edges; // how many triangles, and one of them
        for (std::uint32_t t = 0; t < triangles.size(); ++t) {
            const Place a = points[point(t, 0)], e1 = points[point(t, 1)] - a, e2 = points[point(t, 2)] - a, n = cross(e1, e2);
            const double l = length(n);
            if (!(l > 0)) { alive[t] = 0; continue; } // draws no pixel
            ++left;
            const double share = l / 6; // a third of the area to each corner
            for (int k = 0; k < 3; ++k) {
                place[point(t, k)].plane(n * (1 / l), -dot(n, a) / l, share);
                around[point(t, k)].push_back(t);
                auto& e = edges[edge(point(t, k), point(t, (k + 1) % 3))];
                ++e.first; e.second = t;
            }
            // Everything drawn is a linear function of the place on the triangle.
            const double d11 = dot(e1, e1), d12 = dot(e1, e2), d22 = dot(e2, e2), det = d11 * d22 - d12 * d12;
            Drawn one;
            one.weight = share;
            for (int k = 0; k < kinds; ++k) {
                const double v = looks[triangles[t][0]][k], v1 = looks[triangles[t][1]][k] - v, v2 = looks[triangles[t][2]][k] - v;
                const Place slope = det > 1e-12 * d11 * d22 ? e1 * ((d22 * v1 - d12 * v2) / det) + e2 * ((d11 * v2 - d12 * v1) / det) : Place{};
                const double start = v - dot(slope, a);
                one.square.plane(slope, start, share);
                one.slope[k] = slope * share; one.start[k] = start * share;
            }
            for (const auto i : triangles[t]) drawn[i] += one;
        }
        // An open edge stands in a wall of its own.
        for (const auto& [e, use] : edges) if (use.first == 1) {
            const Place along = points[e.second] - points[e.first], n = cross(along, face(use.second));
            const double l = length(n);
            if (l > 0) for (const auto p : {e.first, e.second}) place[p].plane(n * (1 / l), -dot(n, points[e.first]) / l, w.border * dot(along, along) / 2);
        }
        for (const auto& [e, use] : edges) { offer(e.first, e.second); offer(e.second, e.first); }
    }

    // A list for each of `counts`, which descend: at most so many triangles, or what is left at the last step.
    std::vector<Reducer::Level> run(const std::vector<std::size_t>& counts) {
        std::vector<Reducer::Level> out;
        for (;;) {
            while (out.size() < counts.size() && left <= counts[out.size()]) out.push_back(level());
            if (out.size() == counts.size()) return out;
            if (heap.empty()) { out.push_back(level()); return out; }
            const Step c = heap.top();
            heap.pop();
            if (dead[c.from] || dead[c.to]) continue;
            if (c.fromStamp != stamp[c.from] || c.toStamp != stamp[c.to]) { offer(c.from, c.to); continue; }
            double cost;
            if (look(c.from, c.to, cost)) take(c.from, c.to);
        }
    }

private:
    using Edge = std::pair<std::uint32_t, std::uint32_t>;
    static Edge edge(std::uint32_t a, std::uint32_t b) { return {std::min(a, b), std::max(a, b)}; }
    static constexpr int kinds = 8; // two of the first texture, three of the colour, three of the normal
    struct Square { // of a place x: the sum of w (n.x + d)^2
        double xx{}, yy{}, zz{}, xy{}, xz{}, yz{}, x{}, y{}, z{}, c{};
        void plane(const Place& n, double d, double w) {
            xx += w * n[0] * n[0]; yy += w * n[1] * n[1]; zz += w * n[2] * n[2];
            xy += w * n[0] * n[1]; xz += w * n[0] * n[2]; yz += w * n[1] * n[2];
            x += w * n[0] * d; y += w * n[1] * d; z += w * n[2] * d; c += w * d * d;
        }
        void operator+=(const Square& o) {
            xx += o.xx; yy += o.yy; zz += o.zz; xy += o.xy; xz += o.xz; yz += o.yz; x += o.x; y += o.y; z += o.z; c += o.c;
        }
        double at(const Place& p) const {
            return p[0] * (xx * p[0] + 2 * (xy * p[1] + xz * p[2] + x)) + p[1] * (yy * p[1] + 2 * (yz * p[2] + y)) + p[2] * (zz * p[2] + 2 * z) + c;
        }
    };
    using Looks = std::array<double, kinds>;
    struct Drawn { // of a place x and what is drawn there: the sum of w (slope.x + start - value)^2
        Square square;
        std::array<Place, kinds> slope{};
        Looks start{};
        double weight{};
        void operator+=(const Drawn& o) {
            square += o.square; weight += o.weight;
            for (int k = 0; k < kinds; ++k) { slope[k] = slope[k] + o.slope[k]; start[k] += o.start[k]; }
        }
        double at(const Place& p, const Looks& value) const {
            double e = square.at(p);
            for (int k = 0; k < kinds; ++k) e += value[k] * (weight * value[k] - 2 * (dot(slope[k], p) + start[k]));
            return std::max(0., e);
        }
    };
    struct Step {
        double cost;
        std::uint32_t from, to, fromStamp, toStamp;
        bool operator<(const Step& o) const { return std::tie(cost, from, to) > std::tie(o.cost, o.from, o.to); } // the cheapest on top
    };

    std::uint32_t point(std::uint32_t t, int k) const { return pointOf[triangles[t][k]]; }
    bool touches(std::uint32_t t, std::uint32_t p) const { return point(t, 0) == p || point(t, 1) == p || point(t, 2) == p; }
    Place face(std::uint32_t t) const { return cross(points[point(t, 1)] - points[point(t, 0)], points[point(t, 2)] - points[point(t, 0)]); }
    Reducer::Level level() const {
        Reducer::Level out;
        for (std::uint32_t t = 0; t < triangles.size(); ++t) if (alive[t]) out.push_back({t, triangles[t]});
        return out;
    }
    // May p go onto q, and at what cost? Leaves in `becomes` the vertex of q each vertex of p turns into.
    bool look(std::uint32_t p, std::uint32_t q, double& cost) {
        if (p == q || locked[p] || dead[p] || dead[q]) return false;
        for (auto* ring : {&around[p], &around[q]}) std::erase_if(*ring, [&](auto t) { return !alive[t]; });
        becomes.clear();
        cost = std::max(0., place[p].at(points[q]));
        for (const auto t : around[p]) {
            if (touches(t, q)) continue;
            std::array<Place, 3> after;
            for (int k = 0; k < 3; ++k) {
                after[k] = points[point(t, k) == p ? q : point(t, k)];
                const auto i = triangles[t][k];
                if (pointOf[i] != p || becomes.count(i)) continue;
                // Of the same mesh, the one that shows most nearly the same there.
                double best = 1e300;
                std::uint32_t to = ~0u;
                for (const auto o : around[q]) for (const auto c : triangles[o]) if (pointOf[c] == q && meshOf[c] == meshOf[i])
                    if (const double e = drawn[i].at(points[q], looks[c]); e < best) { best = e; to = c; }
                if (to == ~0u) return false;
                becomes[i] = to;
                cost += best;
            }
            const Place before = face(t), now = cross(after[1] - after[0], after[2] - after[0]);
            if (dot(before, now) <= .1 * length(before) * length(now)) return false; // it would turn over, or draw nothing
        }
        return true;
    }
    // The step look() allowed last.
    void take(std::uint32_t p, std::uint32_t q) {
        near.clear();
        for (const auto t : around[p]) {
            for (int k = 0; k < 3; ++k) near.push_back(point(t, k));
            if (touches(t, q)) { alive[t] = 0; --left; continue; }
            for (auto& i : triangles[t]) if (pointOf[i] == p) i = becomes.at(i);
            around[q].push_back(t);
        }
        for (const auto& [from, to] : becomes) drawn[to] += drawn[from];
        place[q] += place[p];
        dead[p] = 1;
        around[p].clear();
        std::sort(near.begin(), near.end());
        near.erase(std::unique(near.begin(), near.end()), near.end());
        for (const auto r : near) ++stamp[r];
        for (const auto r : near) if (r != p && r != q) { offer(r, q); offer(q, r); }
    }
    void offer(std::uint32_t p, std::uint32_t q) {
        double cost;
        if (look(p, q, cost)) heap.push({cost, p, q, stamp[p], stamp[q]});
    }

    std::vector<Triangle> triangles;
    std::vector<std::uint32_t> pointOf; // of each corner
    std::vector<std::uint16_t> meshOf;
    std::vector<Place> points;
    std::vector<std::uint8_t> locked, dead, alive;
    std::vector<unsigned> stamp;
    std::vector<std::vector<std::uint32_t>> around; // triangles of a point
    std::vector<Square> place;                      // of a point: the planes it stands for
    std::vector<Looks> looks;                       // of a corner
    std::vector<Drawn> drawn;
    std::size_t left{};
    std::map<std::uint32_t, std::uint32_t> becomes;
    std::vector<std::uint32_t> near;
    std::priority_queue<Step> heap;
};
}
