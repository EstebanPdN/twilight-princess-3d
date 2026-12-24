// Lists of fewer triangles: the reducers (Tools/3ds/mesh_levels.hpp, mesh_shrink.hpp)
// on made-up surfaces, measured by code of its own; the pictures that judge them
// (mesh_look.hpp); which list a draw gets (native/level_choice.hpp); and the reader
// (native/level_map.hpp) on the map of Tools/3ds/test_native_mesh_levels.py, whole
// and damaged.
#include "../../../../Tools/3ds/mesh_look.hpp"
#include "../../../../Tools/3ds/mesh_shrink.hpp"
#include "native/level_choice.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>

using namespace dusk::levels;
namespace pica = dusk::pica;
namespace {
using Triangles = std::vector<Triangle>;
Triangles plain(const Reducer::Level& level) {
    Triangles out;
    for (const auto& [number, t] : level) out.push_back(t);
    return out;
}
// The distance to a triangle: straight down where the foot lies on the inner side
// of its three sides, else to the nearest side. No formula of the reducer.
double distance(const Place& p, const std::array<Place, 3>& t) {
    const auto face = cross(t[1] - t[0], t[2] - t[0]);
    bool inside = true;
    double best = 1e30;
    for (int k = 0; k < 3; ++k) {
        const auto a = t[k], along = t[(k + 1) % 3] - a, to = p - a;
        inside = inside && dot(cross(along, to), face) >= 0;
        best = std::min(best, length(to - along * std::min(1., std::max(0., dot(along, to) / dot(along, along)))));
    }
    return inside ? std::abs(dot(p - t[0], face)) / length(face) : best;
}
double distance(const Place& p, const Triangles& to, const std::vector<Place>& at) {
    double best = 1e30;
    for (const auto& t : to) best = std::min(best, distance(p, {at[t[0]], at[t[1]], at[t[2]]}));
    return best;
}
// The farthest of a net of points of `from` from `to`.
double farthest(const Triangles& from, const Triangles& to, const std::vector<Place>& at) {
    double worst = 0;
    for (const auto& t : from) for (int i = 0; i <= 5; ++i) for (int j = 0; i + j <= 5; ++j)
        worst = std::max(worst, distance(at[t[0]] * ((5 - i - j) / 5.) + at[t[1]] * (i / 5.) + at[t[2]] * (j / 5.), to, at));
    return worst;
}
std::vector<Place> places(const Surface& s) {
    std::vector<Place> out;
    for (const auto& c : s.corners) out.push_back(c.at);
    return out;
}
std::vector<Place> places(const Surface& s, unsigned pose) {
    std::vector<Place> out;
    for (std::size_t n = 0; n < s.corners.size(); ++n) {
        const auto* p = &s.bend[(n * s.poses + pose) * 3];
        out.push_back({p[0], p[1], p[2]});
    }
    return out;
}
// Every side of a surface by the places of its ends, and how many triangles have it.
std::map<std::set<Place>, unsigned> sides(const Triangles& of, const std::vector<Place>& at) {
    std::map<std::set<Place>, unsigned> out;
    for (const auto& t : of) for (int k = 0; k < 3; ++k) ++out[{at[t[k]], at[t[(k + 1) % 3]]}];
    return out;
}
std::set<std::set<Place>> border(const Triangles& of, const std::vector<Place>& at) {
    std::set<std::set<Place>> out;
    for (const auto& [side, n] : sides(of, at)) if (n == 1) out.insert(side);
    return out;
}
// A sheet of columns x rows squares bent by `shape`.
Surface sheet(unsigned columns, unsigned rows, const std::function<Place(double, double)>& shape) {
    Surface s;
    for (unsigned y = 0; y <= rows; ++y) for (unsigned x = 0; x <= columns; ++x) {
        Corner c;
        c.at = shape(double(x) / columns, double(y) / rows);
        c.normal = {0, 0, 1};
        c.uv = {float(x) / float(columns), float(y) / float(rows)};
        c.colour = {1, 1, 1, 1};
        s.corners.push_back(c);
    }
    const auto at = [&](unsigned x, unsigned y) { return y * (columns + 1) + x; };
    for (unsigned y = 0; y < rows; ++y) for (unsigned x = 0; x < columns; ++x) {
        s.triangles.push_back({at(x, y), at(x + 1, y), at(x, y + 1)});
        s.triangles.push_back({at(x, y + 1), at(x + 1, y), at(x + 1, y + 1)});
    }
    s.material.assign(s.triangles.size(), 0);
    s.uvs.assign(s.triangles.size(), 0);
    s.lit.assign(s.triangles.size(), 0);
    s.both.assign(s.triangles.size(), 0);
    s.locked.assign(s.corners.size(), 0);
    return s;
}
Place onBall(double across, double up) {
    // The same places for the seam and the poles, to the bit.
    if (up == 0 || up == 1) return {0, 0, up == 1 ? 100. : -100.};
    const double a = 2 * M_PI * (across == 1 ? 0 : across), b = M_PI * up;
    return {100 * std::sin(b) * std::cos(a), 100 * std::sin(b) * std::sin(a), -100 * std::cos(b)};
}
Rules casting() { Rules r; r.picture = false; r.turn = 0; return r; }

void flat() {
    const auto s = sheet(20, 20, [](double x, double y) { return Place{200 * x, 200 * y, 0}; });
    const auto level = plain(Reducer(s, casting()).run({.01})[0]);
    const auto at = places(s);
    double area = 0;
    for (const auto& t : level) {
        const auto face = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
        assert(face[2] > 0); // its front is where it was
        area += face[2] / 2;
    }
    assert(level.size() == 2 && std::abs(area - 40000) < 1e-6);
}

void ball() {
    const auto s = sheet(32, 16, onBall);
    const auto at = places(s);
    const std::vector<double> stops{1, 2.5, 5, 10, 20};
    const auto levels = Reducer(s, casting()).run(stops);
    assert(levels.size() == stops.size());
    std::size_t before = s.triangles.size();
    for (std::size_t n = 0; n < stops.size(); ++n) {
        const auto level = plain(levels[n]);
        assert(level.size() < before);
        before = level.size();
        assert(farthest(s.triangles, level, at) <= stops[n] * 1.02 && farthest(level, s.triangles, at) <= stops[n] * 1.02);
        for (const auto& t : level) assert(dot(cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]), at[t[0]] + at[t[1]] + at[t[2]]) > 0);
        for (const auto& [side, count] : sides(level, at)) assert(count == 2); // still closed
        // The number beside a triangle is one of its own piece, in the input's order.
        for (std::size_t k = 1; k < levels[n].size(); ++k) assert(levels[n][k - 1].first < levels[n][k].first);
    }
    assert(before < s.triangles.size() / 8);
}

// Two meshes that meet: no vertex of one in the other, and the same border at every level.
void pieces() {
    const auto whole = sheet(32, 16, onBall);
    Surface s;
    s.corners = whole.corners;
    s.corners.insert(s.corners.end(), whole.corners.begin(), whole.corners.end());
    const auto half = std::uint32_t(whole.corners.size());
    for (const bool lower : {false, true}) for (std::size_t t = 0; t < whole.triangles.size(); ++t) if ((t >= whole.triangles.size() / 2) == lower) {
        auto x = whole.triangles[t];
        if (lower) for (auto& i : x) i += half;
        s.triangles.push_back(x);
        s.material.push_back(lower);
    }
    for (auto* flags : {&s.uvs, &s.lit, &s.both}) flags->assign(s.triangles.size(), 0);
    s.locked.assign(s.corners.size(), 0);
    const auto at = places(s);
    for (const bool picture : {false, true}) {
        auto rules = casting();
        rules.picture = picture;
        for (const auto& level : Reducer(s, rules).run({1, 4, 10})) {
            std::array<Triangles, 2> part;
            for (const auto& [number, t] : level) {
                const bool lower = number >= s.triangles.size() / 2;
                for (const auto i : t) assert((i >= half) == lower);
                part[lower].push_back(t);
            }
            assert(!part[0].empty() && !part[1].empty() && border(part[0], at) == border(part[1], at));
            assert(level.size() < s.triangles.size());
        }
    }
}

void locked() {
    auto s = sheet(12, 12, [](double x, double y) { return Place{100 * x, 100 * y, 0}; });
    const std::array<std::uint32_t, 3> kept{30, 84, 100};
    for (const auto i : kept) s.locked[i] = 1;
    std::set<std::uint32_t> used;
    for (const auto& t : plain(Reducer(s, casting()).run({5})[0])) used.insert(t.begin(), t.end());
    for (const auto i : kept) assert(used.count(i));
    assert(used.size() < 24);
}

// Flat at rest, folded in a pose: what lies flat must not go when the fold needs it.
void bent() {
    auto s = sheet(24, 4, [](double x, double y) { return Place{240 * x, 40 * y, 0}; });
    assert(plain(Reducer(s, casting()).run({1})[0]).size() == 2);
    s.poses = 2;
    for (const auto& c : s.corners) for (const double turn : {.4, 1.2}) {
        const double x = c.at[0] - 120, a = x > 0 ? turn : 0, w = std::clamp(x / 30, 0., 1.); // the fold is 30 wide
        const Place p{x > 0 ? 120 + x * std::cos(a * w) : c.at[0], c.at[1], x > 0 ? x * std::sin(a * w) : 0};
        for (const double v : p) s.bend.push_back(float(v));
    }
    const std::vector<double> stops{1, 4};
    const auto levels = Reducer(s, casting()).run(stops);
    for (std::size_t n = 0; n < stops.size(); ++n) {
        const auto level = plain(levels[n]);
        assert(level.size() > 4 && level.size() < s.triangles.size() / 2);
        for (unsigned pose = 0; pose < s.poses; ++pose) {
            const auto at = places(s, pose);
            assert(farthest(s.triangles, level, at) <= stops[n] * 1.05 && farthest(level, s.triangles, at) <= stops[n] * 1.05);
        }
    }
}

// The picture's rule: what is drawn on a surface stays with it.
void drawn() {
    const auto place = [](double x, double y) { return Place{200 * x, 200 * y, 0}; };
    const auto count = [](const Surface& s, double stop, bool picture) {
        Rules r;
        r.picture = picture;
        return Reducer(s, r).run({stop})[0].size();
    };
    // Texture coordinates in step with the place cost nothing.
    auto s = sheet(20, 20, place);
    s.uvs.assign(s.triangles.size(), 1);
    assert(count(s, .1, true) == 2);
    // A wave of 12 units in them stays at half a unit; a set nothing samples does not count.
    for (auto& c : s.corners) { c.uv[0] += .06f * float(std::sin(c.at[1] / 15)); c.uv[2] = float(std::sin(c.at[0])); }
    assert(count(s, .5, true) > 20 && count(s, .5, false) == 2 && count(s, 32, true) == 2);
    // So do a dark band and a turned normal, with a light on it or not.
    s = sheet(20, 20, place);
    for (auto& c : s.corners) if (c.at[0] > 95 && c.at[0] < 125) c.colour = {.3f, .3f, .3f, 1};
    assert(count(s, 2, true) > 6 && count(s, 2, false) == 2);
    s = sheet(20, 20, place);
    for (auto& c : s.corners) if (c.at[0] > 95 && c.at[0] < 125) c.normal = {0, .8f, .6f};
    assert(count(s, 2, true) > 6 && count(s, 2, false) == 2);
}

// A lit triangle grows to 24 times the error at most, but for what was longer before.
void lamps() {
    auto s = sheet(20, 20, [](double x, double y) { return Place{200 * x, (y < 1 ? 100 * y : 300), 0}; });
    s.lit.assign(s.triangles.size(), 1);
    const auto at = places(s);
    const auto side = [&](const Triangle& t) { return std::max({length(at[t[1]] - at[t[0]]), length(at[t[2]] - at[t[1]]), length(at[t[0]] - at[t[2]])}); };
    std::size_t before = s.triangles.size();
    for (const double stop : {1., 2., 4.}) {
        const auto level = Reducer(s, {}).run({stop})[0];
        assert(level.size() < before);
        before = level.size();
        double longest = 0;
        for (const auto& [number, t] : level) {
            assert(side(t) <= std::max(24 * stop, side(s.triangles[number])) + 1e-9);
            longest = std::max(longest, side(t));
        }
        assert(longest > 200); // the last row was that long
    }
    s.lit.assign(s.triangles.size(), 0);
    assert(Reducer(s, {}).run({.1})[0].size() == 2);
}

// The side a triangle is seen from: the two faces of a thin plate stay two in the picture.
void facing() {
    auto s = sheet(32, 16, onBall);
    for (auto& c : s.corners) { c.at[2] *= .01; c.normal = {0, 0, c.at[2] > 0 ? 1.f : -1.f}; }
    const auto at = places(s);
    const auto up = [&](const Triangles& of) {
        Triangles out;
        for (const auto& t : of) if (cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]])[2] > 0) out.push_back(t);
        return out;
    };
    for (auto& c : s.corners) c.normal = {0, 0, 1}; // only the faces count
    const auto level = plain(Reducer(s, {}).run({4})[0]);
    assert(level.size() < s.triangles.size() / 4 && farthest(up(s.triangles), up(level), at) <= 4 * 1.02);
    // Drawn from both sides, one face may stand for the other.
    s.both.assign(s.triangles.size(), 1);
    assert(Reducer(s, {}).run({4})[0].size() < level.size());
}

// Clothes over a skin, two units apart: the skin never comes out.
void layers() {
    const auto ball = sheet(32, 16, onBall);
    Surface s;
    for (const bool outer : {false, true}) {
        const auto first = std::uint32_t(s.corners.size());
        for (auto c : ball.corners) { if (outer) c.at = c.at * 1.02; s.corners.push_back(c); }
        for (auto t : ball.triangles) { for (auto& i : t) i += first; s.triangles.push_back(t); s.material.push_back(outer); }
    }
    for (auto* flags : {&s.uvs, &s.lit, &s.both}) flags->assign(s.triangles.size(), 0);
    s.locked.assign(s.corners.size(), 0);
    const auto at = places(s);
    // Rays from the middle: how many meet the clothes before the skin.
    const auto out = [&](const Reducer::Level& level) {
        unsigned wrong = 0;
        for (int i = 0; i < 40; ++i) for (int k = 1; k < 20; ++k) {
            const double a = .157 * i + .01, b = .157 * k;
            const Place ray{std::sin(b) * std::cos(a), std::sin(b) * std::sin(a), -std::cos(b)};
            double far[2]{};
            for (const auto& [number, t] : level) {
                const auto face = cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]);
                const double d = dot(at[t[0]], face) / dot(ray, face);
                bool inside = d > 0;
                for (int e = 0; e < 3; ++e) inside = inside && dot(cross(at[t[(e + 1) % 3]] - at[t[e]], ray * d - at[t[e]]), face) >= -1e-9;
                if (inside) far[s.material[number]] = std::max(far[s.material[number]], d);
            }
            wrong += far[0] > 0 && far[1] > 0 && far[0] >= far[1];
        }
        return wrong;
    };
    Rules blind;
    blind.layers = 0;
    const auto kept = Reducer(s, {}).run({8})[0];
    assert(!out(kept) && kept.size() < s.triangles.size() && out(Reducer(s, blind).run({8})[0]) > 10);
}

// Two halves of a ball as two meshes, each with its own vertices.
Surface halves() {
    const auto whole = sheet(32, 16, onBall);
    Surface s;
    s.corners = whole.corners;
    s.corners.insert(s.corners.end(), whole.corners.begin(), whole.corners.end());
    for (std::size_t t = 0; t < whole.triangles.size(); ++t) {
        auto x = whole.triangles[t];
        const bool upper = t >= whole.triangles.size() / 2;
        if (upper) for (auto& i : x) i += std::uint32_t(whole.corners.size());
        s.triangles.push_back(x);
        s.material.push_back(upper);
    }
    for (auto* flags : {&s.uvs, &s.lit, &s.both}) flags->assign(s.triangles.size(), 0);
    s.locked.assign(s.corners.size(), 0);
    for (auto& c : s.corners) for (unsigned r = 0; r < 3; ++r) c.normal[r] = float(c.at[r] / 100);
    return s;
}

// The reducer of what is a few pixels tall: few triangles, no hole, each in its mesh.
void shrunk() {
    auto s = halves();
    const auto at = places(s);
    const auto half = std::uint32_t(s.corners.size() / 2);
    s.locked[200] = 1;
    const std::vector<std::size_t> counts{600, 300, 120, 60};
    const auto levels = Shrinker(s, {.25, 8, 4, 4}).run(counts);
    assert(levels.size() == counts.size());
    for (std::size_t n = 0; n < counts.size(); ++n) {
        const auto level = plain(levels[n]);
        assert(level.size() <= counts[n] && level.size() + 8 > counts[n]);
        bool kept = false;
        std::array<Triangles, 2> part;
        for (const auto& [number, t] : levels[n]) {
            const bool upper = s.material[number];
            part[upper].push_back(t);
            for (const auto i : t) { assert((i >= half) == upper); kept |= at[i] == at[200]; }
        }
        assert(kept && border(part[0], at) == border(part[1], at));
        for (const auto& [side, count] : sides(level, at)) assert(count == 2);
        for (const auto& t : level) assert(dot(cross(at[t[1]] - at[t[0]], at[t[2]] - at[t[0]]), at[t[0]] + at[t[1]] + at[t[2]]) > 0);
        // A ball of so many triangles is off by about 1/N of its size.
        assert(farthest(s.triangles, level, at) < 2.5 * 100 * 8 / double(counts[n]));
    }
    // Flat, but for its colours: they cost what the weight says.
    auto flat = sheet(20, 20, [](double x, double y) { return Place{200 * x, 200 * y, 0}; });
    for (auto& c : flat.corners) if (c.at[0] > 95 && c.at[0] < 125) c.colour = {.3f, .3f, .3f, 1};
    const auto dark = [&](double weight) {
        std::array<double, 2> area{};
        for (const auto& t : plain(Shrinker(flat, {0, weight, 0, 4}).run({40})[0])) {
            const auto face = cross(flat.corners[t[1]].at - flat.corners[t[0]].at, flat.corners[t[2]].at - flat.corners[t[0]].at)[2] / 2;
            float sum = 0;
            for (const auto i : t) sum += flat.corners[i].colour[0];
            area[sum < 1.5f] += face;
        }
        assert(std::abs(area[0] + area[1] - 40000) < 1e-6);
        return area[1];
    };
    assert(dark(16) > 3000 && dark(16) < 9000 && dark(0) < 1500);
}

// A material that shows the vertex colour.
dusk::look::Part painted(unsigned mesh) {
    dusk::look::Part p;
    p.mesh = mesh;
    p.state.cull = pica::Cull::back;
    p.state.stages[0].rgb = p.state.stages[0].alpha = {pica::Source::primary, pica::Source::primary, pica::Source::primary};
    return p;
}
dusk::look::Lists lists(const Surface& s, unsigned meshes) {
    dusk::look::Lists out(meshes);
    for (std::size_t t = 0; t < s.triangles.size(); ++t) out[s.material[t]].push_back(s.triangles[t]);
    return out;
}
// Pictures: the same model is alike from the smallest pixel on, and what is gone from
// about the size where half a pixel's movement of the model shows as much.
void looks() {
    using dusk::look::Judge;
    constexpr double far = 64;
    // The upper half yellow, with a spike of w wide and 50 high on it as a third mesh.
    const auto spiked = [](double w) {
        auto s = halves();
        for (auto& c : s.corners) c.colour = {.9f, .7f, .2f, 1};
        const auto first = std::uint32_t(s.corners.size());
        for (const auto& [x, y, z] : {Place{-w / 2, 0, 90}, Place{w / 2, 0, 90}, Place{w / 2, 0, 150}, Place{-w / 2, 0, 150}}) {
            Corner c;
            c.at = {x, y, z}; c.colour = {.9f, .7f, .2f, 1};
            s.corners.push_back(c);
            s.locked.push_back(0);
        }
        for (const auto& t : {Triangle{0, 1, 2}, Triangle{0, 2, 3}}) {
            s.triangles.push_back({t[0] + first, t[1] + first, t[2] + first});
            s.material.push_back(2); s.uvs.push_back(0); s.lit.push_back(0); s.both.push_back(1);
        }
        // Stood up: z is the height of a model, y here.
        for (auto& c : s.corners) std::swap(c.at[1], c.at[2]);
        for (auto& t : s.triangles) std::swap(t[1], t[2]);
        return s;
    };
    const auto parts = [] {
        std::vector<dusk::look::Part> out{painted(0), painted(1), painted(2)};
        out[2].state.cull = pica::Cull::none;
        return out;
    };
    std::vector<double> sizes;
    for (const double w : {6., 12., 24.}) {
        const auto s = spiked(w);
        const Judge judge(s, parts());
        auto all = lists(s, 3);
        assert(judge.shows(0) && judge.shows(1) && judge.shows(2) && std::abs(judge.least() - 2.8) < 1e-9);
        assert(judge.from(all, far) == judge.least() && judge.from(all, judge.least()) == Judge::none);
        all[2].clear();
        sizes.push_back(judge.from(all, far));
    }
    // Gone once it fills no more than a seventh of a pixel that lies one away from the rest.
    for (std::size_t n = 0; n < 3; ++n) { const double w = 6 << n, p = sizes[n]; assert(p > w && p < 5 * w && w / p * std::min(1., 50 / p - 1.5) < .15); }
    assert(sizes[0] > 3.5 * 6);
    // A pose too long for the pictures: nobody has seen what a list does there.
    for (const float longer : {3.f, 5.f}) {
        auto s = spiked(24);
        s.poses = 1;
        for (const auto& c : s.corners) for (const double x : c.at) s.bend.push_back(float(x) * longer);
        const Judge judge(s, parts());
        assert(judge.from(lists(s, 3), far) == (longer == 3 ? judge.least() : Judge::none));
    }
    // What comes out in the last of twelve poses only, a side between the first twelve sees:
    // a spike by the outline, a patch over the ball by its colour.
    for (const bool patch : {false, true}) {
        auto s = spiked(patch ? 16 : 24);
        s.poses = 12;
        const auto own = s.corners.size() - 4;
        const Place back{.38, -.479, -.79}, right{-.901, 0, -.433}, up = cross(back, right); // of that side
        for (std::size_t i = 0; i < s.corners.size(); ++i) {
            auto& c = s.corners[i];
            if (patch && i >= own) { c.colour = {.1f, .1f, .5f, 1}; c.at = back * 105 + right * c.at[0] + up * ((c.at[1] - 120) * 16 / 60); }
            const auto out = c.at, in = i < own ? out : Place{0, 90, 0};
            for (unsigned pose = 1; pose <= s.poses; ++pose) for (const double x : pose < s.poses ? in : out) s.bend.push_back(float(x));
            c.at = in;
        }
        const Judge judge(s, parts());
        auto all = lists(s, 3);
        assert(judge.from(all, far) == judge.least());
        all[2].clear();
        const double gone = judge.from(all, far);
        // (The patch: 31 units if that side allowed no more than the twelve, 19 if twice as much.)
        assert(patch ? gone > 20 && gone < 30 : gone > 24 && gone < 40);
    }
    // A patch of another colour: a small one is gone from about twice its width on, a wide one shows as far as asked.
    auto s = halves();
    const auto grey = std::uint32_t(s.corners.size());
    const auto more = s.corners;
    s.corners.insert(s.corners.end(), more.begin(), more.end());
    s.locked.assign(s.corners.size(), 0);
    for (std::uint32_t i = 0; i < s.corners.size(); ++i) s.corners[i].colour = i < grey ? std::array{.8f, .8f, .8f, 1.f} : std::array{.1f, .1f, .5f, 1.f};
    for (const bool wide : {false, true}) {
        auto patched = s;
        unsigned patch = 0;
        for (auto& t : patched.triangles)
            if (length((s.corners[t[0]].at + s.corners[t[1]].at + s.corners[t[2]].at) * (1 / 3.) - Place{0, 98, 0}) < (wide ? 30 : 12)) { ++patch; for (auto& i : t) i += grey; }
        const Judge judge(patched, {painted(0), painted(1)});
        const double gone = judge.from(lists(s, 2), far);
        assert(patch == (wide ? 16 : 2) && (wide ? gone == Judge::none : gone > 20 && gone < far));
        // Nothing under the size a better list has.
        if (!wide) assert(judge.from(lists(s, 2), gone) == Judge::none && judge.from(lists(s, 2), gone * 1.01) == gone);
        assert(judge.from(dusk::look::Lists(2), far) == Judge::none);
    }
    // A mesh that is clear at rest shows in no picture.
    auto clear = painted(1);
    clear.state.blend = pica::Blend::alpha;
    clear.state.stages[0].alpha[0] = pica::Source::constant;
    clear.state.stages[0].constant = 0x00ffffff;
    const Judge half(s, {painted(0), clear});
    assert(half.shows(0) && !half.shows(1));
}

// The lists to keep: as good as the best of all the ways there are.
void picks() {
    std::uint32_t state = 7;
    const auto random = [&](unsigned n) { state = state * 1664525 + 1013904223; return (state >> 8) % n; };
    unsigned kept = 0;
    for (int round = 0; round < 300; ++round) {
        std::vector<std::pair<double, std::size_t>> all;
        double size = 2.8;
        std::size_t triangles = 200 + random(2000);
        const auto whole = triangles;
        for (unsigned n = random(9); n; --n) {
            size *= 1 + random(100) / 60.;
            triangles = triangles * (30 + random(65)) / 100;
            if (size < 64) all.push_back({size, triangles});
        }
        const std::size_t most = 1 + random(4);
        const auto cost = [&](const std::vector<std::size_t>& some) {
            double sum = 0, from = 2.8;
            std::size_t now = whole;
            for (const auto n : some) { sum += double(now) * std::log(all[n].first / from) + .1 * double(all[n].second); from = all[n].first; now = all[n].second; }
            return sum + double(now) * std::log(64 / from);
        };
        const auto found = dusk::look::pick(whole, all, 2.8, 64, most);
        assert(found.size() <= most && std::is_sorted(found.begin(), found.end()));
        kept += unsigned(found.size());
        double best = 1e30;
        for (unsigned way = 0; way < 1u << all.size(); ++way) {
            std::vector<std::size_t> some;
            for (std::size_t n = 0; n < all.size(); ++n) if (way >> n & 1) some.push_back(n);
            if (some.size() <= most) best = std::min(best, cost(some));
        }
        assert(std::abs(cost(found) - best) < 1e-6 * best);
    }
    assert(kept > 300);
}

// The size of a pixel by the corners of the boxes, each put through the matrices.
void pixels() {
    std::uint32_t state = 11;
    const auto random = [&](double low, double high) { state = state * 1664525 + 1013904223; return float(low + (high - low) * ((state >> 8) & 0xffff) / 65535); };
    unsigned seen = 0, behind = 0;
    for (int round = 0; round < 4000; ++round) {
        pica::DrawUniforms u;
        const float wide = random(.8, 7), high = random(.8, 7);
        u.viewProjection = {pica::Row{0, high, random(-.2, .2), 0}, pica::Row{-wide, 0, 0, 0}, pica::Row{0, 0, 0, -1}, pica::Row{0, 0, -1, 0}};
        const unsigned bones = 1 + unsigned(random(0, 15.9));
        u.palette.count = std::uint8_t(bones);
        std::vector<pica::BoneBox> boxes(bones);
        const double zoom = std::max(120 * std::hypot(double(high), u.viewProjection[0][2]), 200. * wide);
        double nearest = 1e30, longest = 0;
        const float at = random(-300, 9000);
        for (unsigned n = 0; n < bones; ++n) {
            auto* m = &u.palette.position[3 * n];
            for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) m[r][c] = random(-1.5, 1.5);
            m[0][3] = random(-500, 500); m[1][3] = random(-500, 500); m[2][3] = -at + random(-60, 60);
            auto& b = boxes[n];
            const bool none = n && random(0, 1) < .2f;
            for (int r = 0; r < 3; ++r) { b.middle[r] = none ? 0 : random(-40, 40); b.half[r] = none ? -1 : random(0, 30); }
            if (none) continue;
            for (int c = 0; c < 3; ++c) longest = std::max(longest, std::hypot(double(m[0][c]), m[1][c], m[2][c]));
            for (int corner = 0; corner < 8; ++corner) {
                double depth = -m[2][3];
                for (int r = 0; r < 3; ++r) depth -= double(m[2][r]) * (b.middle[r] + (corner >> r & 1 ? b.half[r] : -b.half[r]));
                nearest = std::min(nearest, depth);
            }
        }
        const float reach = round % 3 ? 0 : random(0, 100), size = pica::level_choice::pixel(u, boxes, reach);
        const double depth = nearest - reach * longest;
        if (depth <= .01) { behind += depth < -.01; assert(depth > -.01 || !size); continue; }
        ++seen;
        assert(std::abs(size - depth / (longest * zoom)) < 1e-5 + 1e-4 * size);
        // No perspective, a palette that is not the mesh's: whole.
        auto flat = u;
        flat.viewProjection[3] = {0, 0, 0, 1};
        assert(!pica::level_choice::pixel(flat, boxes, reach));
        u.palette.count = std::uint8_t(bones - 1);
        assert(!pica::level_choice::pixel(u, boxes, reach));
    }
    assert(seen > 3000 && behind > 20);
}

// The list for a pixel, and what is remembered of each model.
void choices() {
    using pica::level_choice::next, pica::level_choice::settle, pica::level_choice::rest, pica::level_choice::watch;
    std::uint32_t state = 5;
    const auto random = [&](double low, double high) { state = state * 1664525 + 1013904223; return low + (high - low) * ((state >> 8) & 0xffff) / 65535; };
    unsigned changes = 0, leaps = 0, turns = 0, free = 0;
    for (int round = 0; round < 400; ++round) {
        std::vector<pica::Level> levels(1 + std::size_t(random(0, 14.9)));
        double error = random(.5, 3);
        for (auto& l : levels) { l = {float(error), 64, 3}; error *= random(1.01, 2.5); }
        const auto size = [&](unsigned n) { return n ? levels[n - 1].error : 0.f; };
        const double low = .5 * levels[0].error, high = 2 * levels.back().error;
        double pixel = low * std::pow(high / low, random(0, 1));
        const auto fresh = next(levels, float(pixel), -1);
        assert(size(fresh) <= .8f * float(pixel) && (fresh == levels.size() || size(fresh + 1) > .8f * float(pixel)));
        assert(next(levels, 0, -1) == 0 && next(levels, 0, int(levels.size())) == 0);
        auto level = fresh;
        for (int picture = 0; picture < 200; ++picture) {
            // Rides, stops, walks; and the zoom that jumps.
            pixel = std::clamp(pixel * std::exp2(picture % 40 < 20 ? random(-.5, .5) : picture % 40 < 38 ? 0 : random(-3, 3)), low, high);
            const auto now = next(levels, float(pixel), int(level));
            assert(size(now) <= float(pixel)); // Never past a pixel.
            assert(now <= level + 1 && (now <= level || size(now) <= .8f * float(pixel)));
            assert(now >= level || size(level) > .9f * float(pixel));
            if (now + 1 < level) { ++leaps; assert(size(now + 1) > float(pixel)); }
            changes += now != level;
            level = now;
        }
        // It settles where it stands still, and does not go to and fro in a sway of 5%.
        const float still = float(pixel);
        for (int n = 0; n < 32; ++n) level = next(levels, n < 16 ? still : .95f * still, int(level));
        for (int n = 0; n < 32; ++n) assert(next(levels, still * float(random(.9501, 1)), int(level)) == level);
        // An animation in a loop, however far it goes: none of up to `rest` pictures changes a thing after its third time;
        // in a longer one, or in none, a model that came up twice within `watch` stays so long at the least.
        std::vector<double> loop(std::size_t(random(1, round % 2 ? rest + .99 : 400)));
        for (auto& p : loop) p = low * std::pow(high / low, random(0, 1));
        if (round % 4 > 1) for (std::size_t n = 0; n < loop.size(); ++n) loop[n] = std::sqrt(low * high) * std::pow(high / low, .4 * std::sin(2 * M_PI * double(n) / double(loop.size())));
        std::uint16_t hold = 0;
        int last = -1, before = -1000, up = -1000, now = 0;
        for (int picture = 0; picture < 6 * std::max(int(loop.size()), rest + 0); ++picture, last = now) {
            const float size = float(loop[std::size_t(picture) % loop.size()]);
            const auto wanted = next(levels, size, last);
            now = int(settle(wanted, last, hold));
            assert(now == int(wanted) || (now == last && now < int(wanted))); // It only waits, and never with a list too coarse.
            if (now > last && last >= 0) { assert(picture - up >= rest || up - before > watch); free += picture - up < rest; }
            if (now < last) { before = std::exchange(up, picture); ++turns; }
            if (loop.size() <= rest && picture >= 3 * std::max(int(loop.size()), rest + 0)) assert(now == last);
        }
    }
    assert(changes > 1000 && leaps > 50 && turns > 1000 && free > 100);
    // A hundred models, some with meshes that go alone, come and go.
    static pica::level_choice::Memory memory;
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::pair<std::uint32_t, std::uint32_t>> last; // Its picture and its level then.
    std::vector<std::pair<std::uint32_t, std::uint32_t>> models;
    for (unsigned n = 0; n < 100; ++n) models.push_back({0x08000000u + 0x6c0 * n + 16 * std::uint32_t(random(0, 90)), n % 4 ? 0 : 1 + n});
    unsigned kept = 0, lost = 0;
    for (std::uint32_t picture = 0xffffff80; picture != 0x80; ++picture) for (const auto& m : models) { // Over the end of the count.
        if (random(0, 1) < .1) continue;
        for (int part = 0; part < 3; ++part) {
            auto& e = memory.of(m.first, m.second, picture);
            assert(e.instance == m.first && e.mesh == m.second && (part ? e.picture == picture : e.picture != picture));
            if (part) continue;
            const auto was = last.find(m);
            if (was != last.end() && was->second.first + 1 == picture) {
                ++(e.picture + 1 == picture ? kept : lost);
                assert(e.picture + 1 != picture || e.level == was->second.second);
            } else assert(e.picture + 1 != picture);
            e.level = std::uint16_t(random(0, 15)); e.picture = picture;
            last[m] = {picture, e.level};
        }
    }
    assert(kept > 15000 && !lost);
}

std::vector<std::byte> fileBytes(const char* path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
    std::vector<std::byte> out(bytes.size());
    std::memcpy(out.data(), bytes.data(), bytes.size());
    return out;
}
void map(const char* path) {
    using namespace pica;
    alignas(16) static std::array<std::byte, 4096> at;
    const auto bytes = fileBytes(path);
    assert(bytes.size() <= at.size());
    const auto run = [](const LevelMap::Mesh& m) { return m.run.data(); };
    const auto whole = std::span(at).first(bytes.size());
    std::copy(bytes.begin(), bytes.end(), at.begin());
    LevelMap m;
    assert(LevelMap::open(whole, m) == PackError::none && m.size() == 3);
    const auto a = m.mesh(0), b = m.find(9), c = m.find(5);
    assert(a.id == 3 && a.vertices == 40 && a.indices == 12 && b.id == 9 && b.vertices == 4 && b.indices == 6);
    assert(m.find(4).run.empty() && LevelMap{}.find(3).run.empty() && !LevelMap{}.size());
    const auto seen = pictureLevels(run(a)), cast = casterLevels(run(a));
    assert(seen.size() == 2 && seen[0].error == .5f && seen[0].indices == 9 && seen[1].error == 2 && seen[1].indices == 3);
    assert(cast.size() == 3 && cast[0].error == 2.5f && !cast[0].first && cast[0].indices == 12);
    assert(cast[1].error == 5 && cast[1].first == seen[1].first && cast[2].error == 10 && cast[2].first && !cast[2].indices); // one list for both
    std::array<std::uint16_t, 3> list;
    std::memcpy(list.data(), run(a) + cast[1].first, 6);
    assert((list == std::array<std::uint16_t, 3>{39, 0, 7}));
    const auto boxes = boneBoxes(run(a));
    assert(boxes.size() == 2 && boxes[0].middle[2] == 3 && boxes[0].half[2] == 6 && boxes[1].half[0] < 0);
    assert(LevelRun::of(run(a)).together == 1 && LevelRun::of(run(a)).reach == 12.5f && !LevelRun::of(run(b)).together && !LevelRun::of(run(b)).reach && boneBoxes(run(b)).size() == 1);
    assert(pictureLevels(run(c)).empty() && boneBoxes(run(c)).empty() && casterLevels(run(c)).size() == 1);

    // Damage with a checksum that fits: refused, or a map that keeps to its bytes and vertices.
    unsigned refused = 0, read = 0;
    for (std::size_t n = 0; n < bytes.size(); ++n) for (const auto flip : {1, 0x80, 0xff}) {
        at[n] = bytes[n] ^ std::byte(flip);
        assert(LevelMap::open(whole, m) != PackError::none && !m.size());
        if (n < 28 || n >= 32) {
            const auto sum = crc32(whole.first(28), whole.subspan(32));
            std::memcpy(at.data() + 28, &sum, 4);
            if (LevelMap::open(whole, m) == PackError::none) {
                ++read;
                for (unsigned k = 0; k < m.size(); ++k) {
                    const auto mesh = m.mesh(k);
                    for (const auto levels : {pictureLevels(run(mesh)), casterLevels(run(mesh))}) {
                        float before = 0;
                        for (const auto& l : levels) {
                            assert(l.error > before && l.indices % 3 == 0 && l.indices <= mesh.indices);
                            before = l.error;
                            if (!l.first) continue;
                            assert(l.first % 16 == 0 && l.first + 2u * l.indices <= mesh.run.size());
                            for (unsigned i = 0; i < l.indices; ++i) {
                                std::uint16_t v;
                                std::memcpy(&v, run(mesh) + l.first + 2 * i, 2);
                                assert(v < mesh.vertices);
                            }
                        }
                    }
                    for (const auto& box : boneBoxes(run(mesh))) for (const float x : box.half) assert(std::isfinite(x));
                    assert(boneBoxes(run(mesh)).empty() == pictureLevels(run(mesh)).empty() && LevelRun::of(run(mesh)).reach >= 0);
                }
            } else ++refused;
            std::copy_n(bytes.begin() + 28, 4, at.begin() + 28);
        }
        at[n] = bytes[n];
    }
    for (std::size_t n = 0; n < bytes.size(); ++n) assert(LevelMap::open(whole.first(n), m) != PackError::none);
    assert(LevelMap::open(whole, m) == PackError::none && refused > 200 && read);
    std::printf("PASS level map: %u damaged ones refused, %u read within bounds\n", refused, read);
}
// The images as another reader of the format decodes them: rows of u32 format,
// width, height, bytes, then those and the RGBA8 texels from the top left.
void images(const char* path) {
    const auto bytes = fileBytes(path);
    unsigned count = 0;
    for (std::size_t at = 0; at < bytes.size(); ++count) {
        std::array<std::uint32_t, 4> head;
        std::memcpy(head.data(), bytes.data() + at, 16);
        pica::TextureView view;
        view.image = {std::uint16_t(head[1]), std::uint16_t(head[2]), pica::TextureFormat(head[0]), 1};
        view.payload = std::span(bytes).subspan(at + 16, head[3]);
        const auto image = dusk::look::decode(view);
        assert(image.levels.size() == 1 && image.levels[0].width == int(head[1]) && image.levels[0].height == int(head[2]));
        at += 16 + head[3];
        for (unsigned y = 0; y < head[2]; ++y) for (unsigned x = 0; x < head[1]; ++x) for (unsigned c = 0; c < 4; ++c, ++at)
            assert(std::abs(image.levels[0].texels[(head[2] - 1 - y) * head[1] + x][c] - float(std::to_integer<int>(bytes[at])) / 255) < 1e-6f);
    }
    assert(count == 8);
    // Coordinates: the middle of the lowest left texel, and what lies outside.
    dusk::look::Image two;
    two.levels.push_back({2, 1, {dusk::look::Rgba{1, 0, 0, 1}, dusk::look::Rgba{0, 1, 0, 1}}});
    pica::Sampler how;
    assert(dusk::look::Texture(two, how, 0).at(.25, .5)[0] == 1 && dusk::look::Texture(two, how, 0).at(.5, .5)[0] == .5f && dusk::look::Texture(two, how, 0).at(1.25, .5)[1] == 1);
    how.wrapS = pica::Wrap::repeat;
    assert(dusk::look::Texture(two, how, 0).at(1.25, .5)[0] == 1);
    how.wrapS = pica::Wrap::mirror;
    assert(dusk::look::Texture(two, how, 0).at(1.25, .5)[1] == 1 && dusk::look::Texture(two, how, 0).at(-.25, .5)[0] == 1);
}
}

int main(int argc, char** argv) {
    assert(argc == 3);
    flat(); ball(); pieces(); locked(); bent(); drawn(); lamps(); facing(); layers();
    std::puts("PASS reducer: within its error both ways and in every pose, closed, no gap between pieces, what is locked or drawn stays, "
              "lit triangles stay small, each side and each layer its own");
    shrunk(); looks(); picks(); images(argv[2]);
    std::puts("PASS pictures: small ones without a hole or a stranger's vertex, alike from the size where what is gone cannot be seen, "
              "the cheapest lists of all ways, every image format");
    pixels(); choices();
    std::puts("PASS choice: a pixel by the nearest corner under any bones, never a list past it, one at a time, a band that holds, "
              "a loop that settles, every model remembered");
    map(argv[1]);
}
