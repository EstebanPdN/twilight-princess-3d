// Mac-only: lists of fewer triangles for .dna banks (native/LEVEL_MAP_FORMAT.md),
// by the reducers of mesh_levels.hpp and mesh_shrink.hpp. native_mesh_levels.py
// builds this, gives it the skeletons and writes the maps.
//
// mesh_levels FOLDER: a line of standard input for each bank FOLDER/KEY.dna, with
// tabs between KEY, POSES and USES. POSES is a file: u32 matrices, u32 poses, the
// draw matrices of the model (3x4 f32) at rest and in every pose, u32 materials,
// and of each its registers 0 to 2 (4 s16) and constants 0 to 3 (RGBA8). USES has
// a letter for each kind of list: c for a shadow caster; p for the picture of a
// character or an object, and po where another model may go on at its open edges;
// s for that of the scenery.
// A line of JSON each: the triangles of the model, what is left of them at each
// error, and for each mesh with a level its rows [error, number of its list or
// -1: its own] for the picture and for the caster, whether it changes together with
// the others, how much nearer those may be, and the box of each bone's points.
#include "mesh_look.hpp"
#include "mesh_shrink.hpp"
#include "native/asset_pack.hpp"
#include "native/game_source.hpp"
#include "runtime/vertex_order.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
using namespace dusk;
using namespace dusk::pica;

namespace {
void need(bool ok, const char* what) { if (!ok) throw std::runtime_error(what); }
std::vector<std::byte> fileBytes(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    std::vector<std::byte> bytes(file ? std::size_t(file.tellg()) : 0);
    file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
    need(file && bytes.size() >= 8, "cannot read a file");
    return bytes;
}
using Pose = std::array<float, 12>;
levels::Place posed(const Pose& m, const std::array<float, 3>& p, float w) {
    levels::Place out;
    for (int r = 0; r < 3; ++r) out[r] = double(m[4 * r]) * p[0] + double(m[4 * r + 1]) * p[1] + double(m[4 * r + 2]) * p[2] + double(m[4 * r + 3]) * w;
    return out;
}
// The longest column: Renderer::drawCasters asks the bones of a draw the same.
double stretch(const Pose& m) {
    double most = 0;
    for (int c = 0; c < 3; ++c) most = std::max(most, std::sqrt(double(m[c]) * m[c] + double(m[4 + c]) * m[4 + c] + double(m[8 + c]) * m[8 + c]));
    return most;
}
using List = std::vector<std::uint16_t>;
struct Row { double error; List list; };
struct Mesh {
    std::uint32_t id{};
    unsigned corner{}, corners{}, triangle{}, triangles{};
    const UniformBinding* binding{};
    std::uint8_t uvs{}, lit{};
    bool both{};   // Drawn from both sides.
    bool still{};  // Not reduced: its points stay, and so do those of its neighbours there.
    bool fixed{};  // Whole in the picture alone.
    bool blends{}; // The order of its triangles shows.
    double unit{1};
    std::vector<Row> cast, seen;
    bool together{}; // Its levels are the model's.
    double reach{};
    MeshView view;
};
// The mesh's part of a level of the reducer; `at` goes on to the next mesh.
List listOf(const Mesh& m, const levels::Reducer::Level& level, std::size_t& at) {
    List out;
    for (; at < level.size() && level[at].first < m.triangle + m.triangles; ++at) for (const auto i : level[at].second) {
        need(i >= m.corner && i < m.corner + m.corners, "a triangle left its mesh");
        out.push_back(std::uint16_t(i - m.corner));
    }
    return out;
}
// The same triangles in an order that misses the PICA's vertex store less, where there is one.
List ordered(List list) {
    static const auto work = std::make_unique<native::vertex_order::Scratch>();
    static std::vector<std::uint32_t> seen(65536 / 32 + 1);
    const auto misses = [&](const List& of) { return native::vertex_store::count(of.data(), unsigned(of.size()), seen.data()).misses24; };
    List better(list.size());
    if (!list.empty()) native::vertex_order::order(list.data(), better.data(), unsigned(list.size()), *work);
    return misses(better) < misses(list) ? better : list;
}
List indicesOf(const Mesh& m) {
    List out(m.view.indices.size() / 2);
    std::memcpy(out.data(), m.view.indices.data(), out.size() * 2);
    return out;
}

constexpr std::size_t most = 15; // levels of a mesh for one use

// A caster's levels: all its meshes change together. One pays with a quarter of
// the model gone, and a fifth of the level before it.
void casters(const levels::Surface& surface, std::vector<Mesh>& meshes, std::ostream& left) {
    // Half a texel is 2.5 units for Link (800 units over 128 texels) and for a
    // caster of 400 in a small tile, 5 for one of 800: just under those, so that
    // a bone a hair longer than at rest still takes the level.
    const std::vector<double> stops{2.4, 4.8, 9.6};
    levels::Rules rules;
    rules.picture = false; rules.turn = 0;
    const auto found = levels::Reducer(surface, rules).run(stops);
    std::size_t last = 0;
    for (std::size_t n = 0; n < stops.size(); ++n) {
        const auto count = found[n].size();
        left << (n ? "," : "") << count;
        if (count * 4 > surface.triangles.size() * 3 || (last && count * 5 > last * 4)) continue;
        last = count;
        std::size_t at = 0;
        for (auto& m : meshes) {
            auto list = listOf(m, found[n], at);
            if (!m.still) m.cast.push_back({stops[n], list.size() * 2 == m.view.indices.size() ? std::move(list) : ordered(std::move(list))});
        }
        need(at == found[n].size(), "a triangle without a mesh");
    }
}
// The picture's levels of the scenery: each mesh has its own, at the least error
// that takes a quarter of its triangles away, then a quarter of those left; of
// these the ones worth their memory. 64 units are a pixel at a depth of 16,000 (the
// usual zoom), far across Hyrule Field.
void scenery(const levels::Surface& surface, std::vector<Mesh>& meshes, std::ostream& left) {
    std::vector<double> stops;
    for (int k = -4; k <= 24; ++k) stops.push_back(std::exp2(k / 4.));
    levels::Rules rules;
    rules.most = stops.back(); rules.layers = 2 * stops.back();
    const auto found = levels::Reducer(surface, rules).run(stops);
    std::vector<std::size_t> last(meshes.size());
    for (std::size_t k = 0; k < meshes.size(); ++k) last[k] = meshes[k].triangles;
    for (std::size_t n = 0; n < stops.size(); ++n) {
        std::size_t at = 0;
        for (std::size_t k = 0; k < meshes.size(); ++k) {
            auto& m = meshes[k];
            auto list = listOf(m, found[n], at);
            const auto count = list.size() / 3;
            if (m.fixed || count * 4 > last[k] * 3 || count + 8 > m.triangles || m.seen.size() == most) continue;
            last[k] = count;
            m.seen.push_back({stops[n], m.blends ? std::move(list) : ordered(std::move(list))});
        }
        need(at == found[n].size(), "a triangle without a mesh");
        std::size_t sum = 0;
        for (const auto c : last) sum += c;
        if (n >= 4 && n % 4 == 0) left << (n > 4 ? "," : "") << '[' << stops[n] << ',' << sum << ']';
    }
    for (auto& m : meshes) {
        std::vector<std::pair<double, std::size_t>> rows;
        for (const auto& row : m.seen) rows.push_back({row.error, row.list.size() / 3});
        std::vector<Row> kept;
        for (const auto n : look::pick(m.triangles, rows, 1, stops.back(), most)) kept.push_back(std::move(m.seen[n]));
        m.seen = std::move(kept);
    }
}
// Those of a character or an object, whose meshes all change together: any way to
// take triangles away is good, as long as its pictures are like the whole model's.
void figure(const levels::Surface& surface, std::vector<Mesh>& meshes, const look::Judge& judge, std::ostream& left) {
    const auto whole = surface.triangles.size();
    std::vector<double> stops;
    for (int k = 0; k <= 28; ++k) stops.push_back(std::exp2(k / 4.));
    levels::Rules rules;
    rules.most = stops.back(); rules.layers = 2 * stops.back();
    auto found = levels::Reducer(surface, rules).run(stops);
    std::vector<std::size_t> counts;
    for (double c = .88 * double(whole); c > 12; c *= .88) counts.push_back(std::size_t(c));
    for (const auto& weights : {levels::Shrinker::Weights{.1, 4, 2, 2}, {.25, 8, 4, 4}, {1, 32, 16, 8}}) {
        auto more = levels::Shrinker(surface, weights).run(counts);
        std::move(more.begin(), more.end(), std::back_inserter(found));
    }
    // From the fewest triangles on: a longer list is of use only from a smaller pixel,
    // and one pays with a quarter of the model gone.
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.size() < b.size(); });
    constexpr double farthest = 64;
    std::vector<std::pair<double, std::size_t>> good;
    std::vector<const levels::Reducer::Level*> lists, asked;
    double best = farthest;
    for (const auto& level : found) {
        if (level.empty() || level.size() * 4 > whole * 3 || best <= judge.least()) continue;
        // Ways to take triangles away often meet: what the same list was found to be, it stays.
        if (std::any_of(asked.begin(), asked.end(), [&](const auto* other) { return *other == level; })) continue;
        asked.push_back(&level);
        look::Lists parts(meshes.size());
        for (const auto& [number, t] : level) parts[surface.material[number]].push_back(t);
        const double from = judge.from(parts, best);
        if (from == look::Judge::none) continue;
        best = from;
        good.push_back({from, level.size()});
        lists.push_back(&level);
    }
    std::reverse(good.begin(), good.end());
    std::reverse(lists.begin(), lists.end());
    bool first = true;
    for (const auto n : look::pick(whole, good, 2.8, farthest, most)) {
        std::size_t at = 0;
        for (auto& m : meshes) {
            auto list = listOf(m, *lists[n], at);
            if (!m.fixed) m.seen.push_back({good[n].first, m.blends || list.size() * 2 == m.view.indices.size() ? std::move(list) : ordered(std::move(list))});
        }
        need(at == lists[n]->size(), "a triangle without a mesh");
        left << (first ? "[" : ",[") << good[n].first << ',' << good[n].second << ']';
        first = false;
    }
    // One that stays whole at every level does not need them.
    for (auto& m : meshes) {
        m.together = std::any_of(m.seen.begin(), m.seen.end(), [own = indicesOf(m)](const Row& row) { return row.list != own; });
        if (!m.together) m.seen.clear();
    }
    // The first of them that is drawn chooses for the others: how much nearer to
    // the camera than its nearest point may one of theirs lie, from any side?
    for (unsigned n = 0; n < 200; ++n) {
        const double up = 1 - (2 * n + 1) / 200., turn = n * 2.39996; // evenly over a ball
        const levels::Place way{std::sqrt(1 - up * up) * std::cos(turn), std::sqrt(1 - up * up) * std::sin(turn), up};
        for (unsigned pose = 0; pose <= surface.poses; ++pose) {
            std::vector<double> nearest(meshes.size(), 1e30);
            for (std::size_t k = 0; k < meshes.size(); ++k) for (unsigned v = 0; v < meshes[k].corners; ++v) {
                const std::size_t i = meshes[k].corner + v;
                auto at = surface.corners[i].at;
                if (pose) for (unsigned r = 0; r < 3; ++r) at[r] = surface.bend[(i * surface.poses + pose - 1) * 3 + r];
                nearest[k] = std::min(nearest[k], levels::dot(way, at));
            }
            double all = 1e30;
            for (std::size_t k = 0; k < meshes.size(); ++k) if (meshes[k].together) all = std::min(all, nearest[k]);
            for (std::size_t k = 0; k < meshes.size(); ++k) if (meshes[k].together) meshes[k].reach = std::max(meshes[k].reach, nearest[k] - all);
        }
    }
}
// The draws of the model in its picture, with the colours its stages read at rest.
std::vector<look::Part> partsOf(const AssetPack& pack, const std::vector<Mesh>& meshes, std::span<const std::byte> colours, std::map<std::uint32_t, look::Image>& images) {
    std::vector<look::Part> out;
    for (unsigned n = 0; n < pack.plan.size(); ++n) {
        PartBinding part; unsigned pass; MaterialView material;
        need(pack.plan.entry(n, part, pass) && pack.materials.material(part.material, material) == PackError::none, "a part without its material");
        if (material.state.route != Route::main || !material.state.colorWrite) continue;
        const auto* binding = pack.plan.uniform(part.uniformSlot);
        look::Part p;
        while (meshes[p.mesh].id != part.mesh) ++p.mesh;
        p.state = material.state; p.samplers = part.samplers;
        p.lit = binding->sceneInputs & std::uint8_t(lightingInput);
        MaterialParameters live;
        live.colors.fill(0xffffffff); live.registers.fill(255);
        if (const std::size_t at = ((binding->material & 0xffff) - 1) * 40; at + 40 <= colours.size()) {
            std::memcpy(live.registers.data(), colours.data() + at, 24);
            std::memcpy(live.colors.data() + 3, colours.data() + at + 24, 16);
        }
        // The game gives a lit model these two: a faint light of the place (settingTevStruct).
        // A white register would hide the image under it, and so would a clear one.
        if (p.lit) { std::fill_n(live.registers.begin(), 3, std::int16_t(14)); live.colors[3] = 0x101010; }
        for (unsigned v = 0; v < 3; ++v) if (auto* c = &live.registers[4 * v]; c[0] == 255 && c[1] == 255 && c[2] == 255) c[0] = c[1] = c[2] = 0;
        for (unsigned k = 0; k < 12; ++k) {
            const auto value = std::uint32_t(std::clamp<int>(live.registers[k], 0, 255));
            live.colors[k / 4] = (live.colors[k / 4] & ~(255u << (8 * (k % 4)))) | value << (8 * (k % 4));
        }
        for (unsigned s = 0; s < p.state.stageCount; ++s) {
            auto& stage = p.state.stages[s];
            if (p.lit) p.light /= float(1 << stage.rgbScale); // The game's lights are made for it.
            for (unsigned c = 0; c < 4; ++c) if (const auto from = stage.constantBindings[c]) {
                // A model that fades is judged as it is when it does not.
                const std::uint32_t value = (from - 1) % 4 == 3 ? 255 : parameterByte(live, from);
                stage.constant = (stage.constant & ~(255u << (8 * c))) | value << (8 * c);
            }
        }
        for (unsigned k = 0; k < 3; ++k) if (material.state.textureMask >> k & 1) {
            TextureView image;
            if (pack.images.image(material.imageIds[k], image) != PackError::none) continue; // the picture behind it
            const auto [at, fresh] = images.try_emplace(material.imageIds[k]);
            if (fresh) at->second = look::decode(image);
            p.images[k] = &at->second;
        }
        out.push_back(p);
    }
    return out;
}

std::string work(const std::string& folder, const std::string& key, const std::string& poses, const std::string& uses) {
    const auto bytes = fileBytes(folder + "/" + key + ".dna"), raw = fileBytes(poses);
    SourceIdentity source;
    need(key.size() == 64 && bytes.size() >= 128, "a bank without its key");
    for (unsigned n = 0; n < 32; ++n) source.sha256[n] = std::uint8_t(std::stoul(key.substr(2 * n, 2), nullptr, 16));
    std::memcpy(&source.bytes, bytes.data() + 16, 4);
    AssetPack pack;
    need(AssetPack::open(bytes, source, pack) == PackError::none, "the bank is not for the game of this tree: damaged, or of another version of the converter");
    // The game moves the vertices of a model with a deformation map as it likes.
    if (pack.deform.size()) return "\"skipped\":\"deformed\"";
    std::uint32_t matrices, count, materials;
    std::memcpy(&matrices, raw.data(), 4); std::memcpy(&count, raw.data() + 4, 4);
    const std::size_t after = 8 + std::size_t(matrices) * (count + 1) * sizeof(Pose);
    need(raw.size() >= after + 4, "a pose file of another size");
    std::memcpy(&materials, raw.data() + after, 4);
    const auto colours = std::span(raw).subspan(after + 4);
    need(colours.size() == std::size_t(materials) * 40, "a pose file of another size");
    const auto matrix = [&](unsigned pose, unsigned number) {
        Pose m;
        need(number && number <= matrices, "a draw matrix the skeleton has not");
        std::memcpy(m.data(), raw.data() + 8 + (std::size_t(pose) * matrices + number - 1) * sizeof m, sizeof m);
        return m;
    };

    std::vector<Mesh> meshes;
    levels::Surface surface;
    surface.poses = count;
    for (unsigned n = 0; n < pack.plan.size(); ++n) {
        PartBinding part; unsigned pass; MaterialView material;
        need(pack.plan.entry(n, part, pass) && pack.materials.material(part.material, material) == PackError::none, "a part without its material");
        const auto* binding = pack.plan.uniform(part.uniformSlot);
        need(binding, "a part without its slot");
        auto at = std::find_if(meshes.begin(), meshes.end(), [&](const Mesh& m) { return m.id == part.mesh; });
        if (at == meshes.end()) {
            Mesh m;
            m.id = part.mesh; m.binding = binding;
            GeometryInfo info;
            need(pack.meshes.mesh(part.mesh, m.view) == PackError::none && inspectPackedGeometry(m.view.vertices, m.view.indices, info), "a mesh is refused");
            m.corners = info.vertices; m.triangles = info.indices / 3;
            m.still = m.view.motionWidth || !info.rigidFirst || info.indices > 65535;
            at = meshes.insert(meshes.end(), m);
        }
        // The same mesh under other bones has other poses too.
        if (at->binding->paletteCount != binding->paletteCount || at->binding->palette != binding->palette) at->still = true;
        at->uvs |= std::uint8_t(material.state.textureMask);
        at->both |= material.state.cull == Cull::none;
        // A pass through another image draws the whole mesh. And who looks at eyes and
        // mouths sees the images the game gives them, not the one at rest.
        at->fixed |= material.state.route != Route::main;
        for (unsigned u = 0; u < pack.patterns.units(); ++u) at->fixed |= (pack.patterns.unit(u).program & 0xffff) == (part.material & 0xffff);
        // Opaque is one/zero in a pack; Model::load orders the whole lists of the same meshes.
        const auto& mix = material.state.customBlend;
        at->blends |= !material.state.depthTest || !material.state.depthWrite || (material.state.blend != Blend::opaque &&
            (material.state.blend != Blend::custom || mix.colorSource != BlendFactor::one || mix.colorDestination != BlendFactor::zero ||
             mix.alphaSource != BlendFactor::one || mix.alphaDestination != BlendFactor::zero || mix.color != BlendEquation::add || mix.alpha != BlendEquation::add));
        at->lit |= (binding->sceneInputs & std::uint8_t(lightingInput)) != 0;
    }
    const auto cornerOf = [](const Mesh& m, unsigned v) {
        Vertex x;
        std::memcpy(static_cast<void*>(&x), m.view.vertices.data() + v * sizeof x, sizeof x);
        return x;
    };
    // Points closer than a fiftieth of a unit are one.
    std::map<std::array<long long, 3>, levels::Place> places;
    for (auto& m : meshes) {
        m.corner = unsigned(surface.corners.size()); m.triangle = unsigned(surface.triangles.size());
        std::vector<Pose> bones(std::size_t(16) * (count + 1));
        double unit = 0;
        for (unsigned b = 0; b < m.binding->paletteCount; ++b) {
            for (unsigned pose = 0; pose <= count; ++pose) bones[b * (count + 1) + pose] = matrix(pose, m.binding->palette[b]);
            unit = std::max(unit, stretch(bones[b * (count + 1)]));
        }
        if (unit > 0) m.unit = unit; else m.still = true;
        for (unsigned v = 0; v < m.corners; ++v) {
            const auto x = cornerOf(m, v);
            const auto* bone = &bones[x.boneRows[0] / 3 * (count + 1)];
            levels::Corner c;
            c.at = posed(bone[0], x.position, 1);
            c.at = places.emplace(std::array{std::llround(c.at[0] * 50), std::llround(c.at[1] * 50), std::llround(c.at[2] * 50)}, c.at).first->second;
            c.bone = m.binding->palette[x.boneRows[0] / 3];
            const auto normal = posed(bone[0], x.normal, 0);
            for (int r = 0; r < 3; ++r) c.normal[r] = float(normal[r]);
            for (int r = 0; r < 6; ++r) c.uv[r] = x.uv[r / 2][r % 2];
            for (int r = 0; r < 4; ++r) c.colour[r] = float(x.color[r]) / 255.f;
            surface.corners.push_back(c);
            surface.locked.push_back(m.still);
            for (unsigned pose = 1; pose <= count; ++pose) for (const double p : posed(bone[pose], x.position, 1)) surface.bend.push_back(float(p));
        }
        for (unsigned t = 0; t < m.triangles; ++t) {
            std::uint16_t i[3];
            std::memcpy(i, m.view.indices.data() + 6 * t, 6);
            surface.triangles.push_back({m.corner + i[0], m.corner + i[1], m.corner + i[2]});
            surface.material.push_back(std::uint16_t(&m - meshes.data()));
            surface.uvs.push_back(m.uvs); surface.lit.push_back(m.lit); surface.both.push_back(m.both);
        }
    }

    std::ostringstream out;
    out << "\"triangles\":" << surface.triangles.size();
    const auto has = [&](char use) { return uses.find(use) != uses.npos; };
    if (has('c')) {
        out << ",\"caster\":[";
        casters(surface, meshes, out);
        out << "]";
    }
    if ((has('s') || has('p')) && surface.triangles.size() >= 32) {
        std::map<std::uint32_t, look::Image> images;
        std::optional<look::Judge> judge;
        if (has('p')) judge.emplace(surface, partsOf(pack, meshes, colours, images));
        // What stays: the points of whole meshes; between two of the scenery, each of
        // which goes by its own distance; and where another model may go on.
        std::set<levels::Place> stay;
        std::map<levels::Place, std::size_t> owner;
        for (std::size_t k = 0; k < meshes.size(); ++k) {
            auto& m = meshes[k];
            m.fixed |= m.still || (judge && !judge->shows(unsigned(k)));
            for (unsigned v = 0; v < m.corners; ++v) {
                const auto& at = surface.corners[m.corner + v].at;
                if (m.fixed || (has('s') && owner.emplace(at, k).first->second != k)) stay.insert(at);
            }
        }
        if (has('s') || has('o')) {
            std::map<std::pair<levels::Place, levels::Place>, unsigned> edges;
            for (const auto& t : surface.triangles) for (int k = 0; k < 3; ++k) {
                const auto &a = surface.corners[t[k]].at, &b = surface.corners[t[(k + 1) % 3]].at;
                if (a != b) ++edges[a < b ? std::pair(a, b) : std::pair(b, a)];
            }
            for (const auto& [e, uses] : edges) if (uses == 1) { stay.insert(e.first); stay.insert(e.second); }
        }
        for (std::size_t i = 0; i < surface.corners.size(); ++i) surface.locked[i] = stay.count(surface.corners[i].at) != 0;
        out << ",\"picture\":[";
        if (judge) figure(surface, meshes, *judge, out); else scenery(surface, meshes, out);
        out << "]";
    }
    out << ",\"meshes\":[";
    bool first = true;
    char number[32];
    for (const auto& m : meshes) {
        const auto own = indicesOf(m);
        std::vector<const List*> lists;
        const auto rows = [&](const std::vector<Row>& from) {
            std::string text;
            for (const auto& row : from) {
                int at = -1;
                if (row.list != own) {
                    const auto same = std::find_if(lists.begin(), lists.end(), [&](const auto* l) { return *l == row.list; });
                    at = int(same - lists.begin());
                    if (same == lists.end()) lists.push_back(&row.list);
                }
                std::snprintf(number, sizeof number, "[%.9g,%d]", double(float(row.error / m.unit)), at);
                text += (text.empty() ? "" : ",") + std::string(number);
            }
            return text;
        };
        const auto picture = rows(m.seen), caster = rows(m.cast);
        if (lists.empty()) continue;
        out << (first ? "" : ",") << "{\"id\":" << m.id << ",\"vertices\":" << m.corners << ",\"indices\":" << own.size() << ",\"picture\":[" << picture << "],\"caster\":[" << caster << "],\"together\":" << m.together;
        std::snprintf(number, sizeof number, "%.9g", double(float(m.reach / m.unit)));
        out << ",\"reach\":" << number << ",\"bones\":[";
        first = false;
        for (unsigned b = 0; b < (m.seen.empty() ? 0 : m.binding->paletteCount); ++b) {
            float lo[3]{1e30f, 1e30f, 1e30f}, hi[3]{-1e30f, -1e30f, -1e30f};
            for (unsigned v = 0; v < m.corners; ++v) if (const auto x = cornerOf(m, v); x.boneRows[0] == 3 * b)
                for (int r = 0; r < 3; ++r) { lo[r] = std::min(lo[r], x.position[r]); hi[r] = std::max(hi[r], x.position[r]); }
            out << (b ? ",[" : "[");
            for (int r = 0; r < 6; ++r) {
                std::snprintf(number, sizeof number, "%s%.9g", r ? "," : "", lo[0] > hi[0] ? (r < 3 ? 0. : -1.) : r < 3 ? (double(lo[r]) + hi[r]) / 2 : (double(hi[r - 3]) - lo[r - 3]) / 2 * (1 + 1e-6));
                out << number;
            }
            out << ']';
        }
        out << "],\"lists\":[";
        for (const auto* l : lists) {
            out << (l == lists[0] ? "\"" : ",\"");
            for (const auto i : *l) { std::snprintf(number, sizeof number, "%02x%02x", i & 255, i >> 8); out << number; }
            out << '"';
        }
        out << "]}";
    }
    return out.str() + "]";
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    bool bad = false;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream in(line);
        std::string key, poses, uses, result;
        std::getline(in, key, '\t'); std::getline(in, poses, '\t'); std::getline(in, uses);
        try { result = work(argv[1], key, poses, uses); }
        catch (const std::exception& e) { result = std::string("\"error\":\"") + e.what() + "\""; bad = true; }
        std::printf("{\"key\":\"%s\",%s}\n", key.c_str(), result.c_str());
    }
    return bad;
}
