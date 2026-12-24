// The leaves, feathers and bones lit by the scene (d_particle.cpp, the light8 callbacks; JPANative.cpp
// holdLeaf). The original draws each of them alone and twice, its depth where it is solid and then its
// image; the console holds them and draws them together. The game's own JParticle library draws random
// emitters, leaves among others, once with the original's callbacks, on a small GX that keeps to what they
// ask of it, and once with the console's: the same leaves must come out with the same light, the particles
// be left as they were, and the two pictures be alike in colour and depth.
//   repeated_work_leaves_test RUNS
#include "repeated_work_jparticle.hpp"
#include "../native/game_draw_api.hpp"
#include "../native/image_reach.hpp"
#include "../native/particle_batch.hpp"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "JSystem/JParticle/JPADrawInfo.h"
#include "JSystem/JParticle/JPANative.h"
#include "SSystem/SComponent/c_sxyz.h"
#include "SSystem/SComponent/c_xyz.h"
#include "helpers/native_effects.h"
#include <cmath>

namespace pica = dusk::pica;
namespace jpanative {  // at the end of the cut JPANative.cpp
GXColor testEnv();
const JUTTexture* testMap();
pica::SourcePixel testPixel();
}

namespace {
unsigned long long seed;
unsigned tick;
JPAEmitterManager* manager;

// ---- a small picture ----
constexpr int kWide = 56, kHigh = 40;
constexpr f32 kUnits = 9.f;  // of the view space in a pixel, which looks along z without perspective
struct Picture {
    f32 color[kHigh][kWide][3], depth[kHigh][kWide];
    // A place so near the edge of a leaf or of a texel, or with two leaves so near each other, that
    // rounding decides what is seen.
    bool edge[kHigh][kWide];
    void clear() {
        std::memset(edge, 0, sizeof(edge));
        for (int y = 0; y < kHigh; y++) {
            for (int x = 0; x < kWide; x++) {
                for (int k = 0; k < 3; k++) color[y][x][k] = f32((x * 7 + y * 3 + k * 50) % 200) / 255.f;
                depth[y][x] = 1e9f;
            }
        }
    }
} pictures[2], *picture;
bool* edge;     // of the place in hand
f32 loose[2];   // how far rounding moves its s and t

bool passes(u8 test, f32 value, f32 reference) {  // GXCompare
    switch (test) {
    case GX_NEVER: return false;
    case GX_LESS: return value < reference;
    case GX_EQUAL: return value == reference;
    case GX_LEQUAL: return value <= reference;
    case GX_GREATER: return value > reference;
    case GX_NEQUAL: return value != reference;
    case GX_GEQUAL: return value >= reference;
    default: return true;
    }
}
f32 unit(f32 v) { return v < 0.f ? 0.f : v > 1.f ? 1.f : v; }

struct Corner {
    f32 x, y, z, s, t, color[4];
};
// shade(at, rgba): the colour of a place of the triangle.
template <class Shade>
void fill(const Corner& a, const Corner& b, const Corner& c, const pica::SourcePixel& p, Shade shade) {
    const double area = double(b.x - a.x) * (c.y - a.y) - double(b.y - a.y) * (c.x - a.x);
    if (std::fabs(area) < 1e-6) return;
    const auto [low, high] = std::minmax({a.y, b.y, c.y});
    const auto [left, right] = std::minmax({a.x, b.x, c.x});
    const auto from = [](f32 v, int size) { return std::max(0, int(std::floor(v / kUnits + size / 2))); };
    const auto to = [](f32 v, int size) { return std::min(size - 1, int(std::ceil(v / kUnits + size / 2))); };
    if (std::fabs(low) > 1e6f || std::fabs(high) > 1e6f || std::fabs(left) > 1e6f || std::fabs(right) > 1e6f) return;
    // Two thousandths of a unit across the triangle's height over its longest side.
    const double slack = 2e-3 * (high - low + right - left) / std::fabs(area);
    loose[0] = f32(slack * (std::fabs(b.s - a.s) + std::fabs(c.s - a.s)));
    loose[1] = f32(slack * (std::fabs(b.t - a.t) + std::fabs(c.t - a.t)));
    for (int y = from(low, kHigh); y <= to(high, kHigh); y++) {
        for (int x = from(left, kWide); x <= to(right, kWide); x++) {
            const double px = (x - kWide / 2 + 0.5) * kUnits, py = (y - kHigh / 2 + 0.5) * kUnits;
            const double u = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area;
            const double v = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
            edge = &picture->edge[y][x];
            const double inside = std::min({u, v, 1 - u - v});
            *edge |= std::fabs(inside) < slack;
            if (inside < 0) continue;
            const auto at = [&](f32 i, f32 j, f32 k) { return f32(i + (j - i) * u + (k - i) * v); };
            const f32 distance = -at(a.z, b.z, c.z);
            Corner here{f32(px), f32(py), -distance, at(a.s, b.s, c.s), at(a.t, b.t, c.t), {}};
            for (int k = 0; k < 4; k++) here.color[k] = at(a.color[k], b.color[k], c.color[k]);
            f32 rgba[4];
            shade(here, rgba);
            const f32 alpha = std::round(rgba[3] * 255.f);
            const bool one = passes(p.alphaCompare0, alpha, p.alphaReference0), two = passes(p.alphaCompare1, alpha, p.alphaReference1);
            if (!(p.alphaOp == GX_AOP_AND ? one && two : p.alphaOp == GX_AOP_OR ? one || two : p.alphaOp == GX_AOP_XOR ? one != two : one == two)) continue;
            f32& depth = picture->depth[y][x];
            *edge |= p.depthTest && distance != depth && std::fabs(distance - depth) < 2e-3f;  // leaves in one plane
            if (p.depthTest && !passes(p.depthCompare, distance, depth)) continue;
            if (p.depthTest && p.depthWrite) depth = distance;
            if (!p.colorWrite) continue;
            f32* to = picture->color[y][x];
            for (int k = 0; k < 3; k++) {
                const f32 factors[8] = {0, 1, -1, -1, rgba[3], 1 - rgba[3], 1, 0};  // GXBlendFactor
                const auto factor = [&](u8 f, f32 other) { return f == 2 ? other : f == 3 ? 1 - other : factors[f]; };
                to[k] = p.blendType == GX_BM_BLEND ? unit(rgba[k] * factor(p.blendSource, to[k]) + to[k] * factor(p.blendDestination, rgba[k])) :
                        p.blendType == GX_BM_SUBTRACT ? unit(to[k] - rgba[k]) : rgba[k];
            }
        }
    }
}

// Squares of a few alphas, most of them whole.
void texel(unsigned image, f32 s, f32 t, f32 (&out)[4]) {
    const auto cell = [](f32 v) { return unsigned(std::min(7.f, std::max(0.f, std::floor(v * 8.f)))); };
    const unsigned place = cell(s) * 13 + cell(t) * 29 + image * 31;
    *edge |= cell(s - loose[0]) != cell(s + loose[0]) || cell(t - loose[1]) != cell(t + loose[1]);
    static const f32 alphas[] = {1, 0, 1, 0.35f, 1, 0.7f, 1};
    for (unsigned k = 0; k < 3; k++) out[k] = f32((place * (17 + 6 * k)) % 256) / 255.f;
    out[3] = std::round(alphas[place % 7] * 255.f) / 255.f;
}
unsigned imageOf(const void* texture) {
    const JPAResourceManager* resources = manager->pResMgrAry[0];
    for (unsigned n = 0; n < resources->texRegNum; n++) {
        if (resources->pTexAry[n]->getJUTTexture() == texture) return n;
    }
    expect(false, "an image of no resource", seed, tick);
    return 0;
}

// ---- the leaves that came out ----
struct Leaf {
    Vec at[5];         // the middle, the corners
    GXColor light[5];  // and the alpha the image is multiplied by
    f32 st[5][2];
    bool middle;
    unsigned image;
    u32 own, environment;  // zero where the image is not tinted
};
std::vector<Leaf> leaves[2];
std::vector<Leaf>* shown;
bool fogged;
struct {
    unsigned long long pictures, leaves, others, records, recordsBefore, solid, faded, most, looks, places;
} totals;
}  // namespace

// ---- the native side ----
extern "C" void duskNativeZeroNormalize(const void*, float, float, float) {}
extern "C" unsigned long long svcGetSystemTick() { return 0; }
namespace {
struct Program {
    pica::NativeProgram native;
    pica::SourcePixel pixel;
};
std::vector<Program> programs;  // MaterialHandle n + 1
unsigned recordsNow;

f32 combine(pica::Combine f, f32 a, f32 b, f32 c) {
    using pica::Combine;
    switch (f) {
    case Combine::replace: return a;
    case Combine::modulate: return a * b;
    case Combine::add: return a + b;
    case Combine::interpolate: return a * c + b * (1 - c);
    case Combine::subtract: return a - b;
    case Combine::multiplyAdd: return a * b + c;
    default: expect(false, "a mix the test does not know", seed, int(f)); return 0;
    }
}
void shade(const pica::game::FlatDraw& d, const pica::NativeProgram& p, const Corner& here, f32 (&out)[4]) {
    f32 previous[4]{}, images[2][4]{};
    for (unsigned u = 0; u < 2; u++) {
        if (p.textureMask >> u & 1) texel(d.textures[u].value - 1, here.s, here.t, images[u]);
    }
    for (unsigned n = 0; n < p.stageCount; n++) {
        const pica::Stage& s = p.stages[n];
        f32 constant[4];
        for (unsigned k = 0; k < 4; k++) {
            const unsigned binding = s.constantBindings[k];
            const u32 word = binding == 0 ? s.constant : d.parameters.colors[(binding - 1) / 4];
            constant[k] = f32(word >> 8 * (binding == 0 ? k : (binding - 1) % 4) & 255) / 255.f;
        }
        const auto source = [&](pica::Source which) -> const f32* {
            switch (which) {
            case pica::Source::primary: return here.color;
            case pica::Source::texture0: return images[0];
            case pica::Source::texture1: return images[1];
            case pica::Source::constant: return constant;
            case pica::Source::previous: return previous;
            default: expect(false, "a source the test does not know", seed, int(which)); return previous;
            }
        };
        f32 result[4];
        for (unsigned k = 0; k < 4; k++) {
            f32 v[3];
            for (unsigned i = 0; i < 3; i++) {
                const f32* from = source(k == 3 ? s.alpha[i] : s.rgb[i]);
                v[i] = from[k == 3 ? (s.alphaOperand[i] == pica::AlphaOperand::red ? 0 : 3) : k];
            }
            result[k] = unit(combine(k == 3 ? s.alphaFunction : s.rgbFunction, v[0], v[1], v[2]) * f32(1 << (k == 3 ? s.alphaScale : s.rgbScale)));
        }
        std::copy_n(result, 4, previous);
    }
    std::copy_n(previous, 4, out);
}

bool draw(const pica::game::FlatDraw& d, const pica::Vertex* vertices, std::size_t count, std::span<const u16> indices) {
    expect(d.material.value != 0 && d.material.value <= programs.size() && indices.size() % 3 == 0 && !indices.empty(), "a record", seed, tick);
    const Program& program = programs[d.material.value - 1];
    const bool leaf = d.parameters.suppliedMask == 3;  // only leaves bring both colours
    recordsNow++;
    std::vector<Corner> corners(count);
    for (std::size_t n = 0; n < count; n++) {
        const pica::Vertex& v = vertices[n];
        Corner& c = corners[n];
        c = {v.position[0], v.position[1], v.position[2], v.uv[0][0] / 0.75f, (1.f - v.uv[0][1]) / 0.5f, {}};  // bindMap's scales
        for (unsigned k = 0; k < 4; k++) c.color[k] = v.color[k] / 255.f;
    }
    for (std::size_t n = 0; n < indices.size(); n += 3) {
        expect(indices[n] < count && indices[n + 1] < count && indices[n + 2] < count, "an index past the corners", seed, tick);
        fill(corners[indices[n]], corners[indices[n + 1]], corners[indices[n + 2]], program.pixel,
             [&](const Corner& here, f32 (&rgba)[4]) { shade(d, program.native, here, rgba); });
    }
    if (!leaf || !program.pixel.colorWrite) return true;
    expect(program.native.perDrawFog == fogged && d.fog.enabled == fogged, "the fog of a leaf", seed, tick);
    const bool colored = program.native.stageCount == 3;
    const unsigned size = colored ? 5 : 4;
    expect(count % size == 0 && indices.size() == count / size * (colored ? 12 : 6), "the corners of a record of leaves", seed, count, indices.size());
    for (std::size_t first = 0; first + size <= count; first += size) {
        Leaf out{};
        out.middle = colored;
        out.image = d.textures[0].value - 1;
        out.own = colored ? d.parameters.colors[0] & 0xffffff : 0;
        out.environment = colored ? d.parameters.colors[1] & 0xffffff : 0;
        for (unsigned k = 0; k < size; k++) {
            const unsigned at = k + 5 - size;
            const Corner& c = corners[first + k];
            out.at[at] = {c.x, c.y, c.z};
            out.st[at][0] = c.s;
            out.st[at][1] = c.t;
            std::memcpy(&out.light[at], vertices[first + k].color.data(), 4);
        }
        shown->push_back(out);
    }
    return true;
}
}  // namespace
namespace dusk::pica::game {
bool frameActive() { return true; }
bool isSnapshot(const void*) { return false; }
bool prepareFlatCamera(FlatDraw& d) {
    d = {};
    return true;
}
bool compileFlatNative(const NativeProgram& p, const SourcePixel& pixel, CompiledSource& out, SourceError*) {
    programs.push_back({p, pixel});
    out = {};
    out.material.value = unsigned(programs.size());
    out.units = u8(p.textureMask == 3 ? 2 : p.textureMask);
    return true;
}
const Reach* flatReach(const images::View&) { return nullptr; }
bool drawFlat(const FlatDraw& d, std::span<const Vertex> vertices, std::span<const u16> indices) {
    return draw(d, vertices.data(), vertices.size(), indices);
}
bool drawFlatFilled(const FlatDraw& d, std::size_t count, std::span<const u16> indices, bool (*fill)(void*, Vertex*), void* context, bool) {
    // The queue takes a record by its bytes (game_draw.cpp queueCapacity).
    static Vertex vertices[particleBatchQuads * 4];
    const bool taken = count <= std::size(vertices) && count * sizeof(Vertex) + indices.size_bytes() <= sizeof(vertices) + particleBatchQuads * 6 * sizeof(u16);
    expect(taken, "a record larger than the queue takes", seed, count, indices.size());
    return taken && fill(context, vertices) && draw(d, vertices, count, indices);
}
}  // namespace dusk::pica::game
namespace j2dnative {
void mapOf(const JUTTexture& texture, Map& out) {
    out = {};
    out.raw = &texture;
}
bool bindMap(const Map& map, pica::images::View& view, pica::Sampler& sampler, bool) {
    view = {.texture = {imageOf(map.raw) + 1}, .scaleU = 0.75f, .scaleV = 0.5f, .width = 64, .height = 32};
    sampler = {};
    return true;
}
}  // namespace j2dnative

// ---- what the callbacks stand on ----
struct dKy_nativeLight {  // J3DNativeLight
    f32 position[3], direction[3], color[3], angle[3], distance[3];
    u32 mask;
};
struct dScnKy_env_light_c {
    GXColorS10 actor_amb_col, bg_amb_col[4];
} g_env_light;
struct daPy_py_c {
    static inline bool senses;
    static bool checkNowWolfPowerUp() { return senses; }
};
struct {
    Mtx view;
    MtxP getViewMtx() { return view; }
} viewer;
#define j3dSys viewer
namespace dusk::game_clock {
bool simFrame;
bool is_sim_frame() { return simFrame; }
}
namespace {
const GXColor g_whiteColor = {255, 255, 255, 255};
dKy_nativeLight lights[2][8];  // the room's, the grass's: in view space
unsigned loaded;
dScnKy_env_light_c* dKy_getEnvlight() { return &g_env_light; }
int dComIfGp_roomControl_getStayNo() { return 0; }
void dKy_setLight_nowroom(char) { loaded = 0; }
void dKy_setLight_nowroom_grass(char, f32) { loaded = 1; }
int dKy_nativeGlobalLights(dKy_nativeLight* out, int capacity, u32 mask) {
    int count = 0;
    for (const dKy_nativeLight& l : lights[loaded]) {
        if (mask & l.mask && count < capacity) out[count++] = l;
    }
    return count;
}
void dKyw_get_AllWind_vec(cXyz* at, cXyz* direction, f32* power) {
    direction->set(std::sin(at->x * 0.1f), 0.f, std::cos(at->z * 0.1f));
    *power = 0.5f + 0.5f * std::sin(at->y);
}
void dPa_cleanupGX() {}
class dPa_levelEcallBack : public JPAEmitterCallBack {
public:
    virtual void setup(JPABaseEmitter*, const cXyz*, const csXyz*, s8) = 0;
};

// ---- GX, as far as the original's callbacks need it ----
struct {
    Mtx position, normal;
    pica::SourcePixel pixel;
    GXColor ambient;
    unsigned stages;
    struct {
        u8 color[4], alpha[4], colorScale, alphaScale;
    } stage[2];
    struct {
        Vec position, normal;
        GXColor color;
        f32 s, t;
    } vertex[6];
    unsigned count;
} gx;
}  // namespace
extern "C" {
void GXFlush() { gx.pixel = jpanative::testPixel(); }  // each callback begins with it: the shape's own state is in force
void GXInvalidateVtxCache() {}
void GXClearVtxDesc() {}
void GXSetVtxDesc(GXAttr, GXAttrType) {}
void GXSetVtxAttrFmt(GXVtxFmt, GXAttr, GXCompCnt, GXCompType, u8) {}
void GXSetZCompLoc(GXBool) {}
void GXSetNumChans(u8) {}
void GXSetNumTexGens(u8) {}
void GXSetTexCoordGen2(GXTexCoordID, GXTexGenType, GXTexGenSrc, u32, GXBool, u32) {}
void GXSetTevOrder(GXTevStageID, GXTexCoordID, GXTexMapID, GXChannelID) {}
void GXSetChanCtrl(GXChannelID chan, GXBool enable, GXColorSrc, GXColorSrc, u32 mask, GXDiffuseFn, GXAttnFn) {
    expect(mask == 0xfe && enable == (chan == GX_COLOR0), "the lights of a leaf", seed, mask);
}
void GXSetChanAmbColor(GXChannelID, GXColor color) { gx.ambient = color; }
void GXSetChanMatColor(GXChannelID, GXColor color) { expect(color.r == 255 && color.g == 255 && color.b == 255, "a white material", seed); }
void GXLoadPosMtxImm(const void* mtx, u32) { std::memcpy(gx.position, mtx, sizeof(Mtx)); }
void GXLoadNrmMtxImm(const void* mtx, u32) { std::memcpy(gx.normal, mtx, sizeof(Mtx)); }
void GXSetColorUpdate(GXBool on) { gx.pixel.colorWrite = on; }
void GXSetAlphaCompare(GXCompare compare0, u8 reference0, GXAlphaOp op, GXCompare compare1, u8 reference1) {
    gx.pixel.alphaCompare0 = u8(compare0);
    gx.pixel.alphaReference0 = reference0;
    gx.pixel.alphaOp = u8(op);
    gx.pixel.alphaCompare1 = u8(compare1);
    gx.pixel.alphaReference1 = reference1;
}
void GXSetZMode(GXBool test, GXCompare compare, GXBool write) {
    gx.pixel.depthTest = test;
    gx.pixel.depthCompare = u8(compare);
    gx.pixel.depthWrite = write;
}
void GXSetBlendMode(GXBlendMode type, GXBlendFactor source, GXBlendFactor destination, GXLogicOp) {
    gx.pixel.blendType = u8(type);
    gx.pixel.blendSource = u8(source);
    gx.pixel.blendDestination = u8(destination);
}
void GXSetNumTevStages(u8 count) { gx.stages = count; }
void GXSetTevColorIn(GXTevStageID n, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) {
    const u8 all[] = {u8(a), u8(b), u8(c), u8(d)};
    std::copy_n(all, 4, gx.stage[n].color);
}
void GXSetTevAlphaIn(GXTevStageID n, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d) {
    const u8 all[] = {u8(a), u8(b), u8(c), u8(d)};
    std::copy_n(all, 4, gx.stage[n].alpha);
}
void GXSetTevColorOp(GXTevStageID n, GXTevOp, GXTevBias, GXTevScale scale, GXBool, GXTevRegID) { gx.stage[n].colorScale = u8(1 << scale); }
void GXSetTevAlphaOp(GXTevStageID n, GXTevOp, GXTevBias, GXTevScale scale, GXBool, GXTevRegID) { gx.stage[n].alphaScale = u8(1 << scale); }
void GXBegin(GXPrimitive type, GXVtxFmt, u16 count) {
    expect(type == GX_TRIANGLEFAN && count == 6, "a fan of six corners", seed, type, count);
    gx.count = 0;
}
void GXPosition3f32(f32 x, f32 y, f32 z) { gx.vertex[gx.count++ % 6].position = {x, y, z}; }
void GXNormal3f32(f32 x, f32 y, f32 z) { gx.vertex[(gx.count - 1) % 6].normal = {x, y, z}; }
void GXColor4u8(u8 r, u8 g, u8 b, u8 a) { gx.vertex[(gx.count - 1) % 6].color = {r, g, b, a}; }
void GXTexCoord2f32(f32 s, f32 t) {
    gx.vertex[(gx.count - 1) % 6].s = s;
    gx.vertex[(gx.count - 1) % 6].t = t;
}
void GXEnd() {
    const unsigned pass = manager->pWd->mDrawCount;
    const GXColor prm = jpanative::prm(), env = jpanative::testEnv();
    dKy_nativeLight all[8];
    const int count = dKy_nativeGlobalLights(all, 8, 0xfe);
    Corner fan[6];
    Leaf out{};
    for (unsigned n = 0; n < 6; n++) {
        const auto& v = gx.vertex[n];
        Vec at;
        MTXMultVec(gx.position, &v.position, &at);
        const f32 nx = gx.normal[0][0] * v.normal.x + gx.normal[0][1] * v.normal.y + gx.normal[0][2] * v.normal.z;
        const f32 ny = gx.normal[1][0] * v.normal.x + gx.normal[1][1] * v.normal.y + gx.normal[1][2] * v.normal.z;
        const f32 nz = gx.normal[2][0] * v.normal.x + gx.normal[2][1] * v.normal.y + gx.normal[2][2] * v.normal.z;
        f32 light[3] = {gx.ambient.r / 255.f, gx.ambient.g / 255.f, gx.ambient.b / 255.f};
        for (int i = 0; i < count; i++) {  // GX_DF_CLAMP, GX_AF_SPOT
            const dKy_nativeLight& l = all[i];
            f32 lx = l.position[0] - at.x, ly = l.position[1] - at.y, lz = l.position[2] - at.z;
            const f32 square = lx * lx + ly * ly + lz * lz, distance = std::sqrt(square);
            if (distance > 0.f) {
                lx /= distance;
                ly /= distance;
                lz /= distance;
            }
            const f32 diffuse = std::max(0.f, nx * lx + ny * ly + nz * lz);
            const f32 cosine = std::max(0.f, lx * l.direction[0] + ly * l.direction[1] + lz * l.direction[2]);
            const f32 angle = std::max(0.f, l.angle[0] + l.angle[1] * cosine + l.angle[2] * cosine * cosine);
            const f32 falloff = l.distance[0] + l.distance[1] * distance + l.distance[2] * square;
            for (unsigned k = 0; k < 3; k++) light[k] += falloff != 0.f ? diffuse * angle / falloff * l.color[k] : 0.f;
        }
        fan[n] = {at.x, at.y, at.z, v.s, v.t, {0, 0, 0, 1}};
        for (unsigned k = 0; k < 3; k++) fan[n].color[k] = std::floor(unit(light[k]) * 255.f + 0.5f) / 255.f;
        if (n < 5) {
            out.at[n] = at;
            out.light[n] = {u8(std::lround(fan[n].color[0] * 255)), u8(std::lround(fan[n].color[1] * 255)), u8(std::lround(fan[n].color[2] * 255)), prm.a};
            out.st[n][0] = v.s;
            out.st[n][1] = v.t;
        }
    }
    const unsigned image = imageOf(jpanative::testMap());
    const auto mix = [&](const Corner& here, f32 (&rgba)[4]) {
        f32 tex[4], previous[4]{};
        texel(image, here.s, here.t, tex);
        if (pass == 1) {  // the shape's own look, whose colour goes nowhere (JPABaseShape::st_aa's first row)
            rgba[0] = rgba[1] = rgba[2] = 0;
            rgba[3] = tex[3] * prm.a / 255.f;
            return;
        }
        const f32 own[4] = {prm.r / 255.f, prm.g / 255.f, prm.b / 255.f, prm.a / 255.f};
        const f32 around[4] = {env.r / 255.f, env.g / 255.f, env.b / 255.f, env.a / 255.f};
        for (unsigned n = 0; n < gx.stages; n++) {
            f32 result[4];
            for (unsigned k = 0; k < 4; k++) {
                f32 v[4];
                for (unsigned i = 0; i < 4; i++) {
                    if (k < 3) {
                        switch (gx.stage[n].color[i]) {
                        case GX_CC_CPREV: v[i] = previous[k]; break;
                        case GX_CC_C0: v[i] = own[k]; break;
                        case GX_CC_C1: v[i] = around[k]; break;
                        case GX_CC_TEXC: v[i] = tex[k]; break;
                        case GX_CC_RASC: v[i] = here.color[k]; break;
                        default: v[i] = 0; expect(gx.stage[n].color[i] == GX_CC_ZERO, "a colour input", seed, gx.stage[n].color[i]);
                        }
                    } else {
                        switch (gx.stage[n].alpha[i]) {
                        case GX_CA_A0: v[i] = own[3]; break;
                        case GX_CA_TEXA: v[i] = tex[3]; break;
                        case GX_CA_RASA: v[i] = here.color[3]; break;
                        default: v[i] = 0; expect(gx.stage[n].alpha[i] == GX_CA_ZERO, "an alpha input", seed, gx.stage[n].alpha[i]);
                        }
                    }
                }
                result[k] = unit((v[3] + v[0] * (1 - v[2]) + v[1] * v[2]) * (k < 3 ? gx.stage[n].colorScale : gx.stage[n].alphaScale));
            }
            std::copy_n(result, 4, previous);
        }
        std::copy_n(previous, 4, rgba);
    };
    for (unsigned n = 1; n < 5; n++) fill(fan[0], fan[n], fan[n + 1], gx.pixel, mix);
    recordsNow++;
    if (pass != 2 || prm.a == 0) return;  // a leaf without alpha shows nothing
    for (const Vec& at : out.at) {
        for (f32 v : {at.x, at.y, at.z}) {
            if (!(std::fabs(v) < 0x1p20f)) return;  // the renderer takes no such place
        }
    }
    out.middle = gx.stage[0].color[0] == GX_CC_C1;
    out.image = image;
    if (out.middle) {
        out.own = u32(prm.r) | u32(prm.g) << 8 | u32(prm.b) << 16;
        out.environment = u32(env.r) | u32(env.g) << 8 | u32(env.b) << 16;
    }
    shown->push_back(out);
}
}

// ---- the callbacks ----
#define ZoneScoped
#undef DUSK_GX_ONLY
namespace original {
#pragma push_macro("DUSK_PICA_GAME_DRAW")
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_PICA_GAME_DRAW
#undef DUSK_TARGET_3DS
#define DUSK_GX_ONLY(statement) statement
#include "cut_classes.inc"
#include "cut_leaves.inc"
#undef DUSK_GX_ONLY
#pragma pop_macro("DUSK_PICA_GAME_DRAW")
#pragma pop_macro("DUSK_TARGET_3DS")
}
namespace console {
#define DUSK_GX_ONLY(statement)
#include "cut_classes.inc"
#include "cut_leaves.inc"
}

namespace {
enum { kGrass, kFeather, kBone, kKinds };
original::dPa_light8EcallBack originalGrass;
original::dPa_gen_b_light8EcallBack originalFeather;
original::dPa_gen_d_light8EcallBack originalBone;
console::dPa_light8EcallBack consoleGrass;
console::dPa_gen_b_light8EcallBack consoleFeather;
console::dPa_gen_d_light8EcallBack consoleBone;
dPa_levelEcallBack* const callbacks[2][kKinds] = {{&originalGrass, &originalFeather, &originalBone}, {&consoleGrass, &consoleFeather, &consoleBone}};

// Leaves as the disc has them: resources without children or a mask take the state of its sixteen
// (depth tested and not written, blended by their alpha, no texture matrix or projection).
std::vector<u8> plant(std::vector<u8> file, Random& r, std::vector<int>& kinds, bool meadow) {
    const auto word = [&](std::size_t at) -> BE<u32>& { return *reinterpret_cast<BE<u32>*>(&file[at]); };
    const unsigned count = file[8] << 8 | file[9];
    std::size_t at = 16;
    for (unsigned n = 0; n < count; n++) {
        const unsigned blocks = file[at + 2] << 8 | file[at + 3];
        std::size_t shape = 0, extra = 0;
        bool plain = true;
        at += 8;
        for (unsigned b = 0; b < blocks; b++) {
            if (!std::memcmp(&file[at], "BSP1", 4)) shape = at;
            if (!std::memcmp(&file[at], "ESP1", 4)) extra = at;
            plain &= std::memcmp(&file[at], "SSP1", 4) != 0 && std::memcmp(&file[at], "ETX1", 4) != 0;
            at += u32(word(at + 4));
        }
        kinds.push_back(plain && (meadow || r.below(4)) ? int(r.below(kKinds)) : -1);
        if (kinds.back() < 0) continue;
        JPABaseShapeData& s = *reinterpret_cast<JPABaseShapeData*>(&file[shape]);
        // Without the texture matrix the images' table lies where it was (JPABaseShape's constructor).
        if (s.mFlags & 0x01000000) std::memmove(&file[shape + sizeof(s)], &file[shape + sizeof(s) + 0x28], 8);
        const u32 colors[] = {0, 1, 3};
        s.mFlags = (s.mFlags & ~0x0117800fu & ~0x40000u) | (2 + r.below(3)) | colors[r.below(3)] << 15;
        s.mBlendModeCfg = 473;
        s.mZModeCfg = 1 | 2 << 1;
        s.mAlphaCompareCfg = u8((kinds.back() == kGrass && r.below(2) ? 6 : 7) | 7 << 5);
        s.mAlphaRef0 = 50;
        if (meadow) {  // and with one image and one colour all along
            s.mTexFlg &= ~1;
            s.mClrFlg &= ~8;
        }
        if (meadow || r.below(3)) {  // whole for all their life, as the disc's
            s.mClrPrm.a = 255;
            s.mClrFlg &= ~2;
            if (extra != 0) reinterpret_cast<JPAExtraShapeData*>(&file[extra])->mFlags &= ~0x30000u;
        }
        s.mBaseSizeX = 0.2f + r.below(100) / 80.f;
        s.mBaseSizeY = 0.2f + r.below(100) / 80.f;
        if (kinds.back() == kGrass) {  // no larger than the disc's: 35 by 75 units and 20 by 125
            const bool blade = r.below(2);
            s.mBaseSizeX = blade ? 0.4f : 0.2f + r.below(50) / 100.f;
            s.mBaseSizeY = blade ? 2.5f : 0.5f + r.below(100) / 100.f;
            if (extra != 0) {
                JPAExtraShapeData& e = *reinterpret_cast<JPAExtraShapeData*>(&file[extra]);
                for (BE(f32)* grown : {&e.mScaleInValueX, &e.mScaleOutValueX, &e.mScaleInValueY, &e.mScaleOutValueY}) *grown = r.below(101) / 100.f;
                e.mScaleOutRandom = r.below(36) / 100.f;
            }
        }
    }
    return file;
}

struct Saved {
    std::vector<std::vector<u8>> blocks;
    void take() {
        blocks.clear();
        for (const Block& b : heap) blocks.emplace_back(static_cast<u8*>(b.at), static_cast<u8*>(b.at) + b.size);
    }
    void putBack() const {
        for (std::size_t n = 0; n < heap.size(); n++) std::memcpy(heap[n].at, blocks[n].data(), heap[n].size);
    }
    bool operator==(const Saved& other) const {
        for (std::size_t n = 0; n < heap.size(); n++) {
            if (heap[n].at != manager->pWd && blocks[n] != other.blocks[n]) return false;
        }
        return true;
    }
};

struct World {
    Random r;
    std::vector<int> kinds;  // of the resources: which leaves, or -1
    int meadow = -1;         // the one resource of a world whose leaves all look alike
    std::vector<u8> file;

    explicit World(Random& random) : r(seed) {
        r.next();
        const bool alike = r.below(4) == 0;
        file = plant(Maker{random, {}, 6, true, false}.file(), random, kinds, alike);
        for (int n = 0; alike && n < int(kinds.size()); n++) {
            if (kinds[n] >= 0 && (meadow < 0 || r.below(2))) meadow = n;
        }
        JKRHeap* any = reinterpret_cast<JKRHeap*>(&heap);
        manager = new (zeroed(sizeof(JPAEmitterManager))) JPAEmitterManager(1500, 90, any, 1, 1);
        manager->entryResourceManager(new (zeroed(sizeof(JPAResourceManager))) JPAResourceManager(file.data(), any), 0);
    }
    f32 real(f32 low, f32 high) { return low + (high - low) * r.below(4096) / 4096.f; }
    u8 byte() { return u8(r.next()); }
    int kindOf(JPABaseEmitter* emitter) const { return kinds[emitter->pRes->getUsrIdx()]; }

    void create() {
        const u16 id = u16(meadow >= 0 ? meadow : int(r.below(unsigned(kinds.size()))));
        const JGeometry::TVec3<f32> at(real(-200, 200), real(-150, 150), real(-300, 300));
        JPABaseEmitter* emitter = manager->createSimpleEmitterID(at, id, 0, 0, nullptr, nullptr);
        if (emitter == nullptr) return;
        const f32 size = kinds[id] == kGrass ? real(0.4f, 1.0f) : real(0.4f, 1.3f);
        emitter->setGlobalScale({size, size, size});
        emitter->setGlobalRotation({s16(r.next()), s16(r.next()), s16(r.next())});
        const int kind = kinds[id];
        // d_grass.inc: the ambient colour in the emitter's own, five bits each, 31 for the room's.
        const auto five = [&] { return meadow < 0 && r.below(3) ? r.below(32) : 31u; };
        const unsigned packed = five() | five() << 5 | five() << 10;
        if (kind == kGrass) emitter->setGlobalPrmColor(u8(packed >> 8), u8(packed), 0);
        else if (meadow < 0 && r.below(2)) emitter->setGlobalPrmColor(byte(), byte(), byte());
        if (meadow < 0 && r.below(2)) emitter->setGlobalEnvColor(byte(), byte(), byte());
        if (kind != kGrass && r.below(4) == 0) emitter->setGlobalAlpha(byte());
        if (kind >= 0) emitter->setUserWork(r.below(2));
    }
    void step() {
        for (unsigned n = r.below(7); n != 0; n--) create();
        manager->calc(0);
        tick++;
    }
    // The leaves' callbacks: the original's (0) or the console's (1).
    void dress(int which) {
        for (JSULink<JPABaseEmitter>* link = manager->pEmtrUseList[0].getFirst(); link != nullptr; link = link->getNext()) {
            JPABaseEmitter* emitter = link->getObject();
            if (const int kind = kindOf(emitter); kind >= 0) {
                emitter->setEmitterCallBackPtr(callbacks[which][kind]);
                callbacks[which][kind]->setup(emitter, nullptr, nullptr, s8(emitter->getUserWork()));
            }
        }
    }
    void light() {
        for (auto& set : lights) {
            for (unsigned i = 0; i < 8; i++) {
                dKy_nativeLight& l = set[i];
                // None beside a leaf: grass is drawn by its corners, and its middle must be lit as they are.
                const f32 above = real(350, 900) * (r.below(2) ? 1 : -1);
                l = {{real(-900, 900), above, real(-1500, 500)}, {}, {real(0, 1), real(0, 1), real(0, 1)}, {1, 0, 0}, {1, real(0, 0.004f), real(0, 1e-5f)}, 1u << i};
                if (r.below(3) == 0) l.color[0] = l.color[1] = l.color[2] = 0;
                Vec direction = {real(-1, 1), real(-1, 1), 0.1f};
                VECNormalize(&direction, &direction);
                l.direction[0] = direction.x;
                l.direction[1] = direction.y;
                l.direction[2] = direction.z;
                if (r.below(3) == 0) {  // a cone: GX_SP_COS
                    const f32 edge = real(0, 0.8f);
                    l.angle[0] = -edge / (1 - edge);
                    l.angle[1] = 1 / (1 - edge);
                }
            }
        }
        const auto ambient = [&] { return GXColorS10{s16(r.below(200)), s16(r.below(200)), s16(r.below(200)), 255}; };
        g_env_light.actor_amb_col = ambient();
        g_env_light.bg_amb_col[0] = ambient();
        daPy_py_c::senses = r.below(5) == 0;
        dusk::game_clock::simFrame = r.below(4) != 0;
        fogged = r.below(2);
    }

    void drawn(int which, int loop, const JPADrawInfo& info) {
        picture = &pictures[which];
        picture->clear();
        shown = &leaves[which];
        shown->clear();
        programs.clear();
        recordsNow = 0;
        dress(which);
        dusk::native_effects::particleRuns = loop;
        jpanative::setWorldPass(true);
        if (fogged) {
            jpanative::Fog fog{};
            fog.enabled = true;
            fog.start = 100;
            fog.end = 5000;
            jpanative::setGroupFog(fog);
        }
        manager->draw(&info, 0);
        jpanative::setWorldPass(false);
        dress(1);
        (which ? totals.records : totals.recordsBefore) += recordsNow;
    }

    void compare() {
        const auto &was = leaves[0], &now = leaves[1];
        expect(was.size() == now.size(), "the number of leaves", seed, was.size(), now.size());
        for (std::size_t n = 0; n < std::min(was.size(), now.size()); n++) {
            const Leaf &a = was[n], &b = now[n];
            expect(a.middle == b.middle && a.image == b.image && a.own == b.own && a.environment == b.environment, "a leaf's image or colours", seed, tick, n);
            for (unsigned k = b.middle ? 0 : 1; k < 5; k++) {
                const f32 off = std::fabs(a.at[k].x - b.at[k].x) + std::fabs(a.at[k].y - b.at[k].y) + std::fabs(a.at[k].z - b.at[k].z);
                const f32 far = std::fabs(a.at[k].x) + std::fabs(a.at[k].y) + std::fabs(a.at[k].z);
                expect(off < 0.01f + far * 1e-6f, "a leaf's corner", seed, tick, n);
                const auto apart = [](u8 x, u8 y) { return std::abs(int(x) - int(y)); };
                expect(apart(a.light[k].r, b.light[k].r) <= 1 && apart(a.light[k].g, b.light[k].g) <= 1 && apart(a.light[k].b, b.light[k].b) <= 1,
                       "a leaf's light", seed, tick, n);
                expect(a.light[k].a == b.light[k].a, "a leaf's alpha", seed, tick, n);
                expect(std::fabs(a.st[k][0] - b.st[k][0]) + std::fabs(a.st[k][1] - b.st[k][1]) < 1e-5f, "a leaf's image turned", seed, tick, n);
            }
            totals.solid += !b.middle && b.light[1].a == 255;
            totals.faded += b.light[1].a != 255;
            totals.looks += n == 0 || now[n - 1].image != b.image || now[n - 1].own != b.own || now[n - 1].environment != b.environment;
        }
        // Grass goes as a quad, without the light of its middle: a twentieth less where a corner has all
        // the light it can.
        unsigned wrong = 0;
        for (int y = 0; y < kHigh; y++) {
            for (int x = 0; x < kWide; x++) {
                if (pictures[0].edge[y][x] || pictures[1].edge[y][x]) continue;
                totals.places++;
                bool good = std::fabs(pictures[0].depth[y][x] - pictures[1].depth[y][x]) < 0.05f;
                for (int k = 0; k < 3; k++) good &= std::fabs(pictures[0].color[y][x][k] - pictures[1].color[y][x][k]) < 14.f / 255.f;
                wrong += !good;
            }
        }
        expect(wrong == 0, "places of the picture", seed, tick, wrong);
        totals.leaves += now.size();
        totals.most = std::max<unsigned long long>(totals.most, now.size());
    }
    void show() {
        const Vec eye = {real(-300, 300), real(-100, 300), 700}, up = {0, 1, 0}, target = {real(-60, 60), real(-60, 60), 0};
        MTXLookAt(viewer.view, &eye, &up, &target);
        const JPADrawInfo info(viewer.view, 60.f, 400.f / 240.f);
        light();
        static Saved before, after[2];
        const int loop = int(r.below(2));  // the manager's own loop, or the console's
        dress(1);
        before.take();
        for (int which = 0; which < 2; which++) {
            before.putBack();
            drawn(which, loop, info);
            after[which].take();
        }
        expect(after[0] == after[1], "what the draw leaves in the particles", seed, tick);
        compare();
        totals.pictures++;
        totals.others += manager->pEmtrUseList[0].getNumLinks();
    }
};
}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 60;
    for (int run = 0; run < runs && failures < 10; run++) {
        seed = run + 1;
        tick = 0;
        Random r(seed);
        r.next();
        World world(r);
        for (int p = 0; p < 8; p++) {
            for (int t = 0; t < 5; t++) world.step();
            world.show();
        }
        giveBack();
    }
    std::printf("leaves: %d worlds, %llu pictures of %llu emitters and %llu leaves (%llu at most, %llu solid, %llu faded, %llu changes of look), %llu of %llu places looked at: %llu records, %llu before\n",
                runs, totals.pictures, totals.others, totals.leaves, totals.most, totals.solid, totals.faded, totals.looks, totals.places, totals.pictures * kWide * kHigh,
                totals.records, totals.recordsBefore);
    expect(totals.most > 256 && totals.solid != 0 && totals.faded != 0, "leaves of every sort", 0, totals.most);
    expect(totals.places * 10 > totals.pictures * kWide * kHigh * 9, "pictures looked at", 0, totals.places);
    return finish();
}
