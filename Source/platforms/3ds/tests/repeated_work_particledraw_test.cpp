// The particles of a group as native draws (JPAResource.cpp JPANativeDrawGroup, JPANative.cpp submit):
// emitters of one resource share records where moving them together cannot change the picture, and a
// record carries the environment colours of its particles as parts. The game's own JParticle library draws
// random emitters of random resources from the same state three times: each emitter alone and a record for
// each colour, emitters joined that way, and as the 3DS does. Every triangle must reach the GPU with the
// same corners, state and environment colour; an emitter's come in the same order, but for the group of
// the colour that was in force, which may come first; emitters that changed places do not touch on the
// screen; and the draw leaves the same particles behind.
//   repeated_work_particledraw_test RUNS [FOLDER]   FOLDER: the .jpc files of a disc instead of random ones
#include "repeated_work_jparticle.hpp"
#include "../native/game_draw_api.hpp"
#include "../native/image_reach.hpp"
#include "../native/particle_batch.hpp"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/JParticle/JPADrawInfo.h"
#include "JSystem/JParticle/JPANative.h"
#include "helpers/native_effects.h"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <numeric>
#include <string>

namespace pica = dusk::pica;
namespace {
enum { kWorld, kFlat, kGroups };  // a group of the room's particles, one of the menus'

// ---- what the GPU was sent ----
struct Triangle {
    unsigned state;   // all but the environment colour
    u32 environment;  // zero where the look does not read it
    const JPABaseEmitter* emitter;
    pica::Vertex at[3];
};
struct Look {
    std::string bytes;
    bool environment;
};
struct Sent {
    std::vector<Triangle> triangles;
    unsigned records = 0, draws = 0;
};
Sent sent;
std::vector<Look> programs;                // MaterialHandle n + 1
std::map<std::string, unsigned> states;  // each kind of draw once
JPAEmitterManager* manager;
unsigned long long seed;
unsigned tick;
pica::Matrix camera;
std::vector<pica::Reach> reaches;  // by image; one in four has none

template <class... Values>
void write(std::string& to, const Values&... values) {
    (to.append(reinterpret_cast<const char*>(&values), sizeof(values)), ...);
}
unsigned stateOf(const std::string& bytes) {
    return states.try_emplace(bytes, unsigned(states.size())).first->second;
}
unsigned imageOf(const void* texture) {
    const JPAResourceManager* resources = manager->pResMgrAry[0];
    for (unsigned n = 0; n < resources->texRegNum; n++) {
        if (resources->pTexAry[n]->getJUTTexture() == texture) return n;
    }
    expect(false, "an image of no resource", seed, tick);
    return 0;
}

bool draw(const pica::game::FlatDraw& d, const pica::Vertex* vertices, std::size_t count, std::span<const u16> indices) {
    expect(d.material.value != 0 && d.material.value <= programs.size() && d.viewProjection == camera, "a draw without its look or camera", seed, tick);
    expect(count != 0 && count <= pica::particleBatchQuads * 4 && indices.size() % 3 == 0 && !indices.empty(), "the size of a record", seed, count, indices.size());
    const Look& look = programs[d.material.value - 1];
    std::string bytes = "3D";
    write(bytes, d.material.value, d.samplerMask, d.screenUv, d.fog.enabled, d.fog.start, d.fog.end, d.fog.color);
    for (unsigned u = 0; u < 3; u++) {
        if (d.samplerMask >> u & 1) write(bytes, d.textures[u].value, d.samplers[u].wrapS, d.samplers[u].wrapT, d.samplers[u].lastLevel);
    }
    const unsigned state = stateOf(bytes);
    const pica::FlatPart whole{u32(indices.size()), d.parameters.colors[0]};
    std::span<const pica::FlatPart> parts = d.parts;
    if (parts.empty()) parts = {&whole, 1};
    expect(parts.size() <= pica::maxFlatParts && d.parameters.colors[0] == parts[0].color, "the parts of a record", seed, tick, parts.size());
    std::size_t next = 0;
    for (const pica::FlatPart& part : parts) {
        expect(part.indices != 0 && part.indices % 3 == 0 && next + part.indices <= indices.size(), "a part of a record", seed, tick, part.indices);
        for (std::size_t i = 0; i + 3 <= part.indices && next + 3 <= indices.size(); i += 3, next += 3) {
            Triangle t{state, look.environment ? part.color : 0, manager->pWd->mpEmtr, {}};
            for (unsigned k = 0; k < 3; k++) t.at[k] = vertices[indices[next + k]];
            sent.triangles.push_back(t);
        }
    }
    expect(next == indices.size(), "parts that are not the record", seed, tick, next);
    sent.records++;
    sent.draws += unsigned(parts.size());
    return true;
}
}  // namespace

// ---- the native side ----
extern "C" void duskNativeZeroNormalize(const void*, float, float, float) {}
extern "C" unsigned long long svcGetSystemTick() { return 0; }
namespace dusk::pica::game {
bool frameActive() { return true; }
bool isSnapshot(const void*) { return false; }
bool prepareFlatCamera(FlatDraw& d) {
    d = {};
    d.viewProjection = camera;
    d.scissor = {0, 0, 240, 400};
    return true;
}
bool compileFlatNative(const NativeProgram& p, const SourcePixel& pixel, CompiledSource& out, SourceError*) {
    Look look{{}, false};
    write(look.bytes, p.stageCount, p.textureMask, p.perDrawFog, pixel);
    for (unsigned n = 0; n < p.stageCount; n++) {
        const Stage& s = p.stages[n];
        write(look.bytes, s.rgb, s.alpha, s.rgbOperand, s.alphaOperand, s.rgbFunction, s.alphaFunction, s.constant, s.constantBindings, s.rgbScale, s.alphaScale);
        for (const u8 binding : s.constantBindings) look.environment |= binding >= 1 && binding <= 4;
    }
    unsigned n = 0;
    while (n < programs.size() && programs[n].bytes != look.bytes) n++;
    if (n == programs.size()) programs.push_back(look);
    out = {};
    out.material.value = n + 1;
    out.units = u8(p.textureMask == 3 ? 2 : p.textureMask);
    return true;
}
const Reach* flatReach(const images::View& view) {
    const unsigned n = view.texture.value - 1;
    return n < reaches.size() && n % 4 != 3 ? &reaches[n] : nullptr;
}
bool drawFlat(const FlatDraw& d, std::span<const Vertex> vertices, std::span<const u16> indices) {
    return draw(d, vertices.data(), vertices.size(), indices);
}
bool drawFlatFilled(const FlatDraw& d, std::size_t count, std::span<const u16> indices, bool (*fill)(void*, Vertex*), void* context, bool) {
    static Vertex vertices[particleBatchQuads * 4];
    return count <= particleBatchQuads * 4 && fill(context, vertices) && draw(d, vertices, count, indices);
}
}  // namespace dusk::pica::game
namespace j2dnative {
void mapOf(const JUTTexture& texture, Map& out) {
    out = {};
    out.raw = &texture;
}
bool bindMap(const Map& map, pica::images::View& view, pica::Sampler& sampler, bool intensity) {
    const unsigned n = imageOf(map.raw);
    view = {.texture = {n + 1}, .scaleU = n % 3 ? 1.f : 0.75f, .scaleV = 1, .width = 64, .height = 32};
    view.intensity = intensity && n % 4 == 1;
    view.halved = n % 4 == 1;
    sampler = {};
    sampler.wrapS = n % 5 == 0 ? pica::Wrap::repeat : n % 5 == 1 ? pica::Wrap::mirror : pica::Wrap::clamp;
    return true;
}
bool draw(const Program& program, const f32 (*)[4], const Corner* corners, u32 count, Primitive primitive) {
    Program p = program;
    std::string bytes = "2D";
    if (p.generators[0].matrix != nullptr) write(bytes, p.generators[0].matrix[0], p.generators[0].matrix[1]);
    const auto& stage = p.combiner.stages[0];
    bool reads = false;
    for (unsigned k = 0; k < 4; k++) reads |= stage.color[k] == GX_CC_C1 || stage.alpha[k] == GX_CA_A1;
    const u32 environment = !reads ? 0 : u32(p.combiner.colors[2][0]) | u32(p.combiner.colors[2][1]) << 8 | u32(p.combiner.colors[2][2]) << 16;
    p.generators[0].matrix = nullptr;
    p.combiner.colors[1] = p.combiner.colors[2] = {};  // register 0 comes with the corners
    write(bytes, p);
    const unsigned state = stateOf(bytes), size = primitive == Primitive::quads ? 4 : 3;
    static const unsigned quad[] = {0, 1, 2, 0, 2, 3};
    for (u32 first = 0; first < count; first += size) {
        for (unsigned half = 0; half < size - 2; half++) {
            Triangle t{state, environment, manager->pWd->mpEmtr, {}};
            for (unsigned k = 0; k < 3; k++) {
                const Corner& c = corners[first + quad[3 * half + k]];
                t.at[k].position = {c.x, c.y, c.z};
                t.at[k].uv[0] = {c.s, c.t};
                std::memcpy(t.at[k].color.data(), &c.color, 4);
            }
            sent.triangles.push_back(t);
        }
    }
    sent.records++;
    sent.draws++;
    return true;
}
}  // namespace j2dnative

namespace {
struct {
    unsigned long long pictures, emitters, triangles, recordsAlone, recordsJoined, records, drawsAlone, drawsJoined, draws, parts;
    unsigned long long moved, firsts, others, crowds;
} totals;

// Draws nothing; one in three says that it might.
struct Quiet : JPAParticleCallBack {
    bool drawsParticle() const override { return false; }
} quiet;
struct Unknown : JPAParticleCallBack {
} unknown;

struct Saved {
    std::vector<std::vector<u8>> blocks;
    void take() {
        blocks.clear();
        for (const Block& b : heap) blocks.emplace_back(static_cast<u8*>(b.at), static_cast<u8*>(b.at) + b.size);
    }
    void putBack() const {
        for (std::size_t n = 0; n < heap.size(); n++) std::memcpy(heap[n].at, blocks[n].data(), heap[n].size);
    }
    // The particles and emitters, not what the library notes of the draw at hand.
    bool operator==(const Saved& other) const {
        for (std::size_t n = 0; n < heap.size(); n++) {
            if (heap[n].at != manager->pWd && blocks[n] != other.blocks[n]) return false;
        }
        return true;
    }
};

struct Rect {
    f32 x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    void add(const pica::Vertex& v) {
        f32 at[4];
        for (unsigned k = 0; k < 4; k++) at[k] = camera[k][0] * v.position[0] + camera[k][1] * v.position[1] + camera[k][2] * v.position[2] + camera[k][3];
        if (at[3] < 1.f) {  // beside or behind the eye: anywhere
            *this = {-1e30f, 1e30f, -1e30f, 1e30f};
            return;
        }
        x0 = std::min(x0, at[0] / at[3]);
        x1 = std::max(x1, at[0] / at[3]);
        y0 = std::min(y0, at[1] / at[3]);
        y1 = std::max(y1, at[1] / at[3]);
    }
    bool touches(const Rect& o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
};

struct World {
    Random r;
    const bool exact;
    std::vector<JPABaseEmitter*> order;  // of the group's list
    std::vector<u16> kinds;              // few, and many emitters of each, as torches and splashes come

    World(const std::vector<u8>& file, bool exact) : r(seed), exact(exact) {
        r.next();
        JKRHeap* any = reinterpret_cast<JKRHeap*>(&heap);
        manager = new (zeroed(sizeof(JPAEmitterManager))) JPAEmitterManager(1500, 90, any, kGroups, 1);
        manager->entryResourceManager(new (zeroed(sizeof(JPAResourceManager))) JPAResourceManager(file.data(), any), 0);
        for (unsigned n = 1 + r.below(4); n != 0; n--) {
            kinds.push_back(manager->pResMgrAry[0]->pResAry[r.below(manager->pResMgrAry[0]->resRegNum)]->getUsrIdx());
        }
        reaches.assign(manager->pResMgrAry[0]->texRegNum, {});
        for (pica::Reach& reach : reaches) {  // smaller for each step of alpha, until nothing is left
            pica::Reach::Box box{0, 0, 63, 31};
            const unsigned end = 2 + r.below(20);
            for (unsigned n = 0; n < pica::reachSteps && n < end; n++) {
                reach.boxes[n] = box;
                box = {u8(box.left + r.below(2)), u8(box.top + (r.below(4) == 0)), u8(box.right - r.below(2)), u8(box.bottom - (r.below(4) == 0))};
            }
        }
    }
    void create() {
        const u16 id = kinds[r.below(unsigned(kinds.size()))];
        const u8 group = r.below(4) ? kWorld : kFlat;
        JPAParticleCallBack* calls = nullptr;
        if (r.below(3) == 0) calls = &quiet;
        if (r.below(12) == 0) calls = &unknown;
        const f32 wide = exact ? 1400.f : 300.f;
        const JGeometry::TVec3<f32> at((r.below(1000) / 1000.f - 0.5f) * wide, (r.below(1000) / 1000.f - 0.5f) * wide, -f32(r.below(500)));
        JPABaseEmitter* emitter = manager->createSimpleEmitterID(at, id, group, 0, nullptr, calls);
        if (emitter == nullptr) return;
        const f32 size = 0.03f + r.below(100) / 200.f;
        emitter->setGlobalScale({size, size, size});
        emitter->setGlobalRotation({s16(r.next()), s16(r.next()), s16(r.next())});
        // Half of the emitters of a kind have the colours of the file, the others ones of their own.
        if (r.below(2)) emitter->setGlobalPrmColor(u8(r.next()), u8(r.next()), u8(r.next()));
        if (r.below(2)) {
            const auto light = [&] { return u8(128 + r.below(8) * 16); };
            if (exact) emitter->setGlobalEnvColor(light(), light(), light());
            else emitter->setGlobalEnvColor(u8(r.next()), u8(r.next()), u8(r.next()));
        }
        if (r.below(4) == 0) emitter->setGlobalAlpha(u8(r.next()));
        if (r.below(20) == 0) emitter->setDrawTimes(u8(r.below(3)));
        emitter->setUserWork(r.below(3));
    }
    void step() {
        for (unsigned n = r.below(exact ? 24 : 12); n != 0; n--) create();
        for (u8 group = 0; group < kGroups; group++) {
            manager->calc(group);
            // One emitter in three has its particles thinned to pairs.
            for (JSULink<JPABaseEmitter>* link = manager->pEmtrUseList[group].getFirst(); link != nullptr; link = link->getNext()) {
                if (link->getObject()->getUserWork() != 0) continue;
                u8 turn = 0;
                for (auto* node = link->getObject()->mAlivePtclBase.getFirst(); node != nullptr; node = node->getNext()) {
                    u8& twin = node->getObject()->mTwin;
                    if (twin == u8(jpanative::Twin::unsettled)) twin = u8(turn++ & 1 ? jpanative::Twin::left : jpanative::Twin::twice);
                }
            }
        }
        tick++;
    }

    Sent drawn(u8 group, int runs, bool parts, const JPADrawInfo& info) {
        sent = {};
        dusk::native_effects::particleRuns = runs;
        jpanative::colorParts = parts;
        jpanative::setWorldPass(group == kWorld);
        if (group == kWorld) {
            jpanative::Fog fog{};
            fog.enabled = true;
            fog.start = 100;
            fog.end = 5000;
            jpanative::setGroupFog(fog);
        }
        manager->draw(&info, group);
        jpanative::setWorldPass(false);
        return std::move(sent);
    }
    unsigned place(const JPABaseEmitter* emitter) const { return unsigned(std::find(order.begin(), order.end(), emitter) - order.begin()); }

    // `now` against each emitter drawn alone.
    void compare(const Sent& alone, Sent& now) {
        const auto& a = alone.triangles;
        auto& b = now.triangles;
        expect(a.size() == b.size(), "number of triangles", seed, a.size(), b.size());
        if (a.size() != b.size()) return;
        const auto less = [](const Triangle& x, const Triangle& y) {
            return x.state != y.state ? x.state < y.state : std::memcmp(x.at, y.at, sizeof(x.at)) < 0;
        };
        std::vector<unsigned> first(a.size()), second(b.size()), from(b.size());
        std::iota(first.begin(), first.end(), 0u);
        std::iota(second.begin(), second.end(), 0u);
        std::stable_sort(first.begin(), first.end(), [&](unsigned x, unsigned y) { return less(a[x], a[y]); });
        std::stable_sort(second.begin(), second.end(), [&](unsigned x, unsigned y) { return less(b[x], b[y]); });
        for (std::size_t n = 0; n < a.size(); n++) {
            const Triangle &x = a[first[n]], &y = b[second[n]];
            if (less(x, y) || less(y, x)) {
                expect(false, "a triangle's corners or state", seed, tick, place(x.emitter));
                return;
            }
            from[second[n]] = first[n];
            b[second[n]].emitter = x.emitter;
            for (unsigned k = 0; k < 24; k += 8) {
                // Two particles of a group are at most 24 from its colour, and each side has groups of its own.
                const int apart = std::abs(int(x.environment >> k & 255) - int(y.environment >> k & 255));
                expect(apart <= (exact ? 0 : 48), "a triangle's environment colour", seed, tick, apart);
                totals.others += apart != 0;
            }
        }
        // The emitters: each in one piece, and past others only where they do not touch.
        std::vector<Rect> rect(order.size());
        for (const Triangle& t : b) {
            for (const pica::Vertex& v : t.at) rect[place(t.emitter)].add(v);
        }
        std::vector<bool> gone(order.size());
        std::vector<unsigned> passed;  // places of the emitters drawn so far
        for (std::size_t n = 0, end; n < b.size(); n = end) {
            const unsigned at = place(b[n].emitter);
            for (end = n; end < b.size() && b[end].emitter == b[n].emitter;) end++;
            expect(!gone[at], "an emitter in two pieces", seed, tick, at);
            gone[at] = true;
            for (const unsigned other : passed) {
                if (other < at) continue;
                totals.moved++;
                expect(!rect[at].touches(rect[other]), "emitters that touch changed places", seed, at, other);
            }
            passed.push_back(at);
            // Its own triangles: in order, but for one group that may come first.
            std::size_t start = n + 1;
            while (start < end && from[start] > from[start - 1]) start++;
            if (start == end) continue;
            totals.firsts++;
            bool good = from[start] < from[n];
            for (std::size_t k = n + 1; k < start; k++) good &= b[k].environment == b[n].environment;
            for (std::size_t k = start + 1; k < end; k++) good &= from[k] > from[k - 1];
            std::map<std::pair<unsigned, u32>, bool> kinds;
            for (std::size_t k = n; k < end; k++) kinds[{b[k].state, b[k].environment}] = true;
            expect(good || kinds.size() > 11 || !exact, "the order of an emitter's particles", seed, tick, at);
        }
    }
    // More colours in a primitive than a record has parts.
    void manyColours() {
        const JPAResourceManager* resources = manager->pResMgrAry[0];
        for (unsigned n = 0; n < resources->resRegNum; n++) {
            JPABaseShape* shape = resources->pResAry[n]->getBsp();
            if (shape->getTevColorArgSel() != 3 && shape->getTevColorArgSel() != 4) continue;
            sent = {};
            jpanative::setWorldPass(true);
            jpanative::beginCapture(0);
            jpanative::setShape(*shape);
            jpanative::setMap(0, resources->pTexAry[0]->getJUTTexture());
            jpanative::open(false);
            constexpr unsigned count = 40;
            for (unsigned k = 0; k < count; k++) {
                jpanative::setEnv({u8(k + 1), 0, 0, 255});
                for (unsigned c = 0; c < 4; c++) {
                    jpanative::vertex({f32(k), f32(c), -9.f}, {255, 255, 255, 255}, true, f32(c == 1 || c == 2), f32(c > 1), 0, 0);
                }
                jpanative::particleDone();
            }
            jpanative::endCapture();
            jpanative::setWorldPass(false);
            bool good = sent.triangles.size() == 2 * count;
            for (std::size_t t = 0; good && t < sent.triangles.size(); t++) {
                good = (sent.triangles[t].environment & 255) == t / 2 + 1 && sent.triangles[t].at[0].position[0] == f32(t / 2);
            }
            expect(good && sent.records == 2 && sent.draws == count, "a primitive of many colours", seed, sent.records, sent.draws);
            totals.crowds++;
            return;
        }
    }
    void picture() {
        Mtx view;
        MTXTrans(view, r.below(200) - 100.f, r.below(200) - 100.f, -300.f - r.below(600));
        const JPADrawInfo info(view, 60.f, 400.f / 240.f);
        const f32 focal = 1.f / std::tan(30.f * 3.14159265f / 180.f);
        camera = {{{focal * 0.6f, 0, 0, 0}, {0, focal, 0, 0}, {0, 0, 0, 1}, {0, 0, -1, 0}}};
        static Saved before, afterAlone, afterNow;
        for (u8 group = 0; group < kGroups; group++) {
            order.clear();
            for (JSULink<JPABaseEmitter>* link = manager->pEmtrUseList[group].getFirst(); link != nullptr; link = link->getNext()) {
                order.push_back(link->getObject());
            }
            drawn(group, 1, false, info);  // settles which particles are thinned to pairs, for their life
            before.take();
            const Sent alone = drawn(group, 1, false, info);
            afterAlone.take();
            before.putBack();
            Sent joined = drawn(group, 2, false, info);
            before.putBack();
            Sent now = drawn(group, 2, true, info);
            afterNow.take();
            expect(afterAlone == afterNow, "what the draw leaves in the particles", seed, tick, group);
            const auto held = totals;
            compare(alone, joined);
            totals = held;
            compare(alone, now);
            totals.pictures++;
            totals.emitters += order.size();
            totals.triangles += alone.triangles.size();
            totals.recordsAlone += alone.records;
            totals.recordsJoined += joined.records;
            totals.records += now.records;
            totals.drawsAlone += alone.draws;
            totals.drawsJoined += joined.draws;
            totals.draws += now.draws;
        }
    }
};
}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 60;
    std::vector<std::vector<u8>> disc;
    if (argc > 2) {
        for (const auto& entry : std::filesystem::directory_iterator(argv[2])) {
            if (entry.path().extension() != ".jpc") continue;
            std::ifstream in(entry.path(), std::ios::binary);
            disc.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        }
    }
    for (int run = 0; run < runs && failures < 10; run++) {
        seed = run + 1;
        tick = 0;
        Random r(seed);
        r.next();
        const bool exact = disc.empty() && run % 4 != 3;
        const std::vector<u8> file = disc.empty() ? Maker{r, {}, 6, true, exact}.file() : disc[run % disc.size()];
        World world(file, exact);
        for (int p = 0; p < 12; p++) {
            for (int t = 0; t < 4; t++) world.step();
            world.picture();
        }
        world.manyColours();
        giveBack();
        states.clear();
        programs.clear();
    }
    expect(!disc.empty() || totals.moved > 0 && totals.firsts > 0 && totals.crowds > 0 && totals.records < totals.recordsJoined && totals.draws < totals.drawsJoined && totals.drawsJoined < totals.drawsAlone, "a case never happened", 0, totals.moved, totals.firsts);
    std::printf("particle draws: %llu groups of %llu emitters, %llu triangles alike; records %llu alone, %llu joined by equal colours, %llu in parts; GPU draws %llu, %llu, %llu; "
                "%llu pairs of emitters changed places, %llu began with the colour in force, %llu channels a little apart\n",
                totals.pictures, totals.emitters, totals.triangles, totals.recordsAlone, totals.recordsJoined, totals.records, totals.drawsAlone, totals.drawsJoined, totals.draws,
                totals.moved, totals.firsts, totals.others);
    return finish();
}
