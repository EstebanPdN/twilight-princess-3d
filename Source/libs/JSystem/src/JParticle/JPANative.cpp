// Native PICA particles (JPANative.h). Built into DUSK_PICA_GAME_DRAW games only.
#include "JSystem/JSystem.h" // IWYU pragma: keep
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/JParticle/JPANative.h"
#include "JSystem/JParticle/JPABaseShape.h"
#include "JSystem/JParticle/JPAEmitter.h"
#include "JSystem/JParticle/JPAParticle.h"
#include "JSystem/JParticle/JPANativeCull.h"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/JUtility/JUTTexture.h"
#include "../../../../platforms/3ds/native/game_draw_api.hpp"
#include "../../../../platforms/3ds/native/particle_batch.hpp"
#include "../../../../platforms/3ds/native/particle_twins.hpp"
#include "../../../../platforms/3ds/native/projected_particle.hpp"
#include "../../../../platforms/3ds/native/model_profile.hpp"
#include "../../../../platforms/3ds/runtime/stereo.hpp"
#include "helpers/native_effects.h"
#include <os.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace jpanative {
namespace {
namespace pica = dusk::pica;

bool switchedOn = true;
bool world = false;
bool fogSet = false;
Fog sGroupFog{};
Statistics stats{};

// What the JPA functions set, recorded while capturing.
struct State {
    u8 colorSel, alphaSel;
    // The shape's stage-0 inputs (JPABaseShape::st_ca/st_aa rows), GX codes.
    u8 colorArg[4], alphaArg[4];
    // GXSetPointSize / GXSetLineWidth, sixths of a pixel.
    u8 pointSize, lineWidth;
    pica::SourcePixel pixel;
    int faintAlpha;
    bool clearBlends;
    bool child, secondTexture;
    bool facing;  // the shape faces the eye (jpa_native::facesEye)
    bool twice;   // the quads show their image twice (setTwin)
    bool counted; // what the quads cover counts (countCover)
    GXColor prm, env;
    const JUTTexture* maps[4];
    bool emitterMatrixSet;
    Mtx emitterMatrix;
};
State state{};
bool capture = false;
u16 captureId = 0;
// Diagnostics: the first draw of each resource, once (log line).
u16 seenIds[256];
unsigned seenCount = 0;
bool seen(u16 id) {
    for (unsigned i = 0; i < seenCount; i++) {
        if (seenIds[i] == id) {
            return true;
        }
    }
    // A full table stops the first-sight lines: before, every later id was
    // logged on every draw (88,000 log lines in one stage sweep).
    if (seenCount >= sizeof(seenIds) / sizeof(*seenIds)) {
        return true;
    }
    seenIds[seenCount++] = id;
    return false;
}

// Geometry of the open primitive. A draw is at most maxQuads quads (or the
// same number of vertices as triangles); a longer primitive is drawn in parts
// at particle boundaries, with the same state.
constexpr unsigned maxQuads = pica::particleBatchQuads, maxVertices = maxQuads * 4;
Point corners[maxVertices];
Coord coords[maxVertices];
Coord quadCoords[4];
bool sameQuads = false; // every quad's coordinates are quadCoords; coords is not used
std::array<u16, maxQuads * 6> quadIndices;
std::array<u16, maxVertices> triangleIndices;
// Leaves lit from their middle (sendLeaves): four triangles round it each.
constexpr unsigned maxFans = 88;
static_assert(maxFans * (5 * sizeof(pica::Vertex) + 12 * sizeof(u16)) <= maxQuads * (4 * sizeof(pica::Vertex) + 6 * sizeof(u16)));
std::array<u16, maxFans * 12> fanIndices;
unsigned used = 0;
bool open_ = false, triangles = false;
// Where the environment colour of the open primitive changes: the corner each
// of its parts starts at and its colour. None while it has the state's alone.
struct Tint {
    u32 first, env;
};
Tint tints[pica::maxFlatParts];
unsigned tintCount = 0;
bool projected = false; // the main image's coordinates are projected
bool projectionFault = false;
bool indicesReady = false;

// The camera pass of the current capture (prepareFlatCamera), made once.
pica::game::FlatDraw pass{};
bool passReady = false, passTried = false;

// The screens the counted quads cover, told by one in eight, and those the
// bursts asked for will (thins): in this picture so far, and in the last one.
struct Cover {
    std::uint64_t picture;
    f32 quads, bursts, lastQuads, lastBursts;
    unsigned skip; // quads until the next one measured
} cover{};
// Whether more quads are to be measured: not once the picture is known to be
// heavy, but for DLTWINS in one of 32.
bool measures() {
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (cover.picture % 32 == 0) {
        return true;
    }
#endif
    return cover.quads < jpa_native::heavyPicture;
}

// The last compiled program and bound images: most consecutive draws repeat them.
struct ProgramKey {
    u8 colorSel, alphaSel;
    u8 intensity;  // bit per unit: its image's alpha is the red value; bit 7: the image twice (setTwin)
    bool secondTexture, fog;
    pica::SourcePixel pixel;
    bool operator==(const ProgramKey&) const = default;
};
ProgramKey lastKey{};
pica::CompiledSource lastCompiled{};
bool lastValid = false;
struct Bound {
    const JUTTexture* texture;
    pica::images::View view;
    pica::Sampler sampler;
};
Bound bound[2]{};

void makeIndices() {
    for (unsigned q = 0; q < maxQuads; q++) {
        const u16 b = u16(q * 4);
        u16* out = &quadIndices[q * 6];
        out[0] = b;
        out[1] = u16(b + 1);
        out[2] = u16(b + 2);
        out[3] = b;
        out[4] = u16(b + 2);
        out[5] = u16(b + 3);
    }
    for (unsigned i = 0; i < maxVertices; i++) {
        triangleIndices[i] = u16(i);
    }
    for (unsigned i = 0; i < maxFans * 4; i++) {
        const u16 middle = u16(i / 4 * 5);
        u16* out = &fanIndices[i * 3];
        out[0] = middle;
        out[1] = u16(middle + 1 + i % 4);
        out[2] = u16(middle + 1 + (i + 1) % 4);
    }
    indicesReady = true;
}

u32 pack(GXColor c) {
    return u32(c.r) | (u32(c.g) << 8) | (u32(c.b) << 16) | (u32(c.a) << 24);
}

// The images the combiner reads: bit 0 the particle's own, bit 1 the mask.
unsigned sampledUnits() {
    return state.secondTexture ? 3 : state.colorSel != 5 || state.alphaSel == 0 ? 1 : 0;
}

// The JPA combiner (see JPANative.h) as native stages. intensity: units whose
// image has one channel (images::View::intensity).
void program(pica::NativeProgram& out, unsigned intensity) {
    using pica::Combine;
    using pica::Source;
    pica::Stage& s = out.stages[0];
    s = pica::Stage{};
    switch (state.colorSel) {
    case 0:
        s.rgbFunction = Combine::replace;
        s.rgb = {Source::texture0, Source::primary, Source::primary};
        break;
    case 1:
        s.rgbFunction = Combine::modulate;
        s.rgb = {Source::primary, Source::texture0, Source::primary};
        break;
    case 2:
        // primary * (1 - texture) + 1 * texture
        s.rgbFunction = Combine::interpolate;
        s.rgb = {Source::constant, Source::primary, Source::texture0};
        s.constant = 0xffffffffu;
        break;
    case 3:
        // env * (1 - texture) + primary * texture
        s.rgbFunction = Combine::interpolate;
        s.rgb = {Source::primary, Source::constant, Source::texture0};
        s.constantBindings = {1, 2, 3, 0};
        break;
    case 4:
        s.rgbFunction = Combine::multiplyAdd;
        s.rgb = {Source::texture0, Source::primary, Source::constant};
        s.constantBindings = {1, 2, 3, 0};
        break;
    default:
        s.rgbFunction = Combine::replace;
        s.rgb = {Source::primary, Source::primary, Source::primary};
        break;
    }
    if (state.alphaSel == 0) {
        s.alphaFunction = Combine::modulate;
        s.alpha = {Source::primary, Source::texture0, Source::primary};
        if (intensity & 1) {
            s.alphaOperand[1] = pica::AlphaOperand::red;
        }
    } else {
        s.alphaFunction = Combine::replace;
        s.alpha = {Source::primary, Source::primary, Source::primary};
    }
    out.stageCount = 1;
    out.textureMask = u8(sampledUnits());
    if (state.secondTexture) {
        pica::Stage& m = out.stages[1];
        m = pica::Stage{};
        m.rgbFunction = Combine::modulate;
        m.rgb = {Source::texture1, Source::previous, Source::primary};
        m.alphaFunction = Combine::modulate;
        m.alpha = {Source::texture1, Source::previous, Source::primary};
        if (intensity & 2) {
            m.alphaOperand[0] = pica::AlphaOperand::red;
        }
        out.stageCount = 2;
    }
    if (state.twice && twins == 1) {
        pica::particles::joinImages(out, intensity & 1, state.pixel.blendDestination == GX_BL_ONE);
    } else if (state.twice) {
        // What the second read costs: the shape as it is, plus the image times zero.
        pica::Stage& m = out.stages[1];
        m = pica::Stage{};
        m.rgbFunction = m.alphaFunction = Combine::multiplyAdd;
        m.rgb = m.alpha = {Source::texture1, Source::constant, Source::previous};
        m.constant = 0;
        out.stageCount = 2;
        out.textureMask = 3;
    }
    out.perDrawFog = fogSet;
}

bool bind(unsigned unit, const JUTTexture* texture) {
    Bound& b = bound[unit];
    if (texture == nullptr) {
        return false;
    }
    if (b.texture == texture) {
        return true;
    }
    j2dnative::Map map{};
    j2dnative::mapOf(*texture, map);
    // The splashes of the spirit scenes are an I8 image of 64 by 64 drawn at
    // a quarter of its size: at one byte a texel each line the texture unit
    // fetches serves twice as many pixels.
    if (!j2dnative::bindMap(map, b.view, b.sampler, !wideTexels)) {
        b.texture = nullptr;
        return false;
    }
    if (b.view.halved && b.sampler.minify == pica::Filter::linear && !wholeImages) {
        // From two texels a pixel on, the half-size level: the texels of
        // neighbouring pixels lie apart in the whole image and each costs a
        // fetch. The picture comes no less close to the original's: against
        // ones drawn four times as fine, the mean error of 351 pictures of
        // all particle files is 0.410 with it and 0.418 without.
        b.sampler.lastLevel = 1;
        b.sampler.mipmap = pica::Filter::nearest;
        b.sampler.lodBias = -128; // half a level later than the PICA would
    }
    b.texture = texture;
    return true;
}

// The group fog (setGroupFog) into a native draw's fog; the canvas widths a
// radial fog needs come from the camera pass.
void fillFog(pica::LinearFog& fog) {
    fog.supplied = true;
    fog.enabled = sGroupFog.enabled;
    fog.start = sGroupFog.start;
    fog.end = sGroupFog.end;
    fog.color = u32(sGroupFog.color.r) | (u32(sGroupFog.color.g) << 8) | (u32(sGroupFog.color.b) << 16) | 0xff000000u;
    fog.radial = sGroupFog.enabled && sGroupFog.radial;
    fog.curve = pica::FogCurve::linear;
    fog.center = f32(sGroupFog.center);
    for (unsigned i = 0; i < 10; i++) {
        fog.radius[i] = f32(sGroupFog.radius[i]) / 64.0f;
    }
}

u32 packed(GXColor c) {
    return (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | u32(c.a);
}

// Texture coordinates into each unit's storage (first row at t = 1).
struct Storage {
    unsigned units;
    f32 scaleU[2], scaleV[2];
    bool mirrorU{};
};

// The GPU's vertex of one corner, every field written once (the record is
// write-only memory for this thread). settled: magnitudes the GPU cannot hold
// become zero here (game_draw_api.hpp settleFlat); the clipper wants the
// values as they are.
using Uv = decltype(pica::Vertex::uv);
template <bool settled>
f32 keep(f32 value) {
    return settled ? pica::game::settleFlat(value) : value;
}
template <bool settled>
Uv gpuCoord(const Coord& c, const Storage& storage) {
    Uv uv{};
    if (storage.units == 0) {
        uv[0] = {keep<settled>(c.s), keep<settled>(c.t)};
    } else {
        // 1 - t is zero or at least 2^-24.
        uv[0] = {keep<settled>((storage.mirrorU ? 1.f - c.s : c.s) * storage.scaleU[0]), 1.0f - c.t * storage.scaleV[0]};
    }
    if (storage.units > 1) {
        uv[1] = {keep<settled>(c.rawS * storage.scaleU[1]), 1.0f - c.rawT * storage.scaleV[1]};
    }
    return uv;
}
template <bool settled>
void expand(const Point& p, const Uv& uv, pica::Vertex& v) {
    v.position = {keep<settled>(p.position.x), keep<settled>(p.position.y), keep<settled>(p.position.z)};
    v.normal = {0.0f, 0.0f, 0.0f};
    v.uv = uv;
    static_assert(sizeof(v.color) == sizeof(GXColor));
    std::memcpy(v.color.data(), &p.color, sizeof(GXColor));
    v.boneRows = {};
    v.weights = {255, 0, 0, 0};
}

// The coordinates each quad of the open primitive is sent with: those of the
// step of alpha it was cut for, or whole ones.
constexpr u8 wholeQuad = pica::reachSteps;
u8 quadCut[maxQuads];
Uv quadUv[pica::reachSteps + 1][4];

// The second image of twins: the first turned over within the same corners.
[[gnu::noinline]] void turnOver(Uv (&quad)[4]) {
    for (unsigned k = 0; k < 4; k++) {
        quad[k][1] = quad[k ^ 1][0];
    }
}

// Cuts each quad to the texels that can show at its particle's alpha, and
// takes out those of which nothing can: a soft dot or a splash leaves much of
// its square empty, and the GPU works out every pixel before the alpha test
// refuses the empty ones. Returns the corners left; the first `tinted` tints
// start where their first quad left does.
unsigned cutQuads(unsigned count, const Storage& storage, unsigned tinted) {
    for (unsigned k = 0; k < 4; k++) {
        quadUv[wholeQuad][k] = gpuCoord<true>(quadCoords[k], storage);
    }
    if (state.twice) {
        turnOver(quadUv[wholeQuad]);
    }
    // The images the alpha is multiplied by, where the quads hold them alike.
    struct {
        const pica::Reach* reach;
        unsigned size[2];
        bool half, repeats[2];
    } images[2];
    unsigned imageCount = 0;
    pica::Held held;
    for (u8 u = 0; u < 2 && state.faintAlpha >= 0 && !wholeQuads; u++) {
        if (u == 0 ? state.alphaSel != 0 : !state.secondTexture) {
            continue;
        }
        const pica::Sampler& sampler = bound[u].sampler;
        f32 at[4][2];
        for (unsigned k = 0; k < 4; k++) {
            const Coord& c = quadCoords[k];
            at[k][0] = u == 0 ? c.s : c.rawS;
            at[k][1] = u == 0 ? c.t : c.rawT;
        }
        pica::Held here;
        if (!pica::held(at, {sampler.wrapS == pica::Wrap::mirror, sampler.wrapT == pica::Wrap::mirror}, here) ||
            (imageCount != 0 && !(here == held))) {
            continue;
        }
        const pica::images::View& view = bound[u].view;
        if (const pica::Reach* reach = pica::game::flatReach(view)) {
            held = here;
            images[imageCount++] = {reach, {view.width, view.height}, sampler.lastLevel != 0,
                                    {sampler.wrapS == pica::Wrap::repeat, sampler.wrapT == pica::Wrap::repeat}};
        }
    }
    if (imageCount == 0) {
        std::fill_n(quadCut, count / 4, wholeQuad);
        return count;
    }
    enum : u8 { unknown, whole, cut, clear };
    u8 kind[pica::reachSteps]{};
    pica::QuadPart parts[pica::reachSteps];
    const u8 origin = held.at[0], right = held.at[1], below = held.at[2];
    const auto workOut = [&](unsigned step) {
        pica::QuadPart& part = parts[step];
        for (unsigned n = 0; n < imageCount; n++) {
            const auto& image = images[n];
            pica::keepReach(part, held, image.reach->boxes[step], image.size, image.half, image.repeats);
        }
        if (part.none()) {
            return clear;
        }
        if (part.area() > 0.875f) {
            return whole; // too little to gain for the work on four corners
        }
        const Coord &a = quadCoords[origin], &b = quadCoords[right], &c = quadCoords[below];
        for (unsigned corner = 0; corner < 4; corner++) {
            const f32 s = corner & 1 ? part.to[0] : part.from[0], t = corner & 2 ? part.to[1] : part.from[1];
            const auto mix = [s, t](f32 p, f32 q, f32 r) { return p + s * (q - p) + t * (r - p); };
            quadUv[step][held.at[corner]] = gpuCoord<true>(
                {mix(a.s, b.s, c.s), mix(a.t, b.t, c.t), mix(a.rawS, b.rawS, c.rawS), mix(a.rawT, b.rawT, c.rawT)}, storage);
        }
        if (state.twice) {
            turnOver(quadUv[step]);
        }
        return cut;
    };
    auto& counters = dusk::native_effects::counters;
    unsigned kept = 0;
    Tint *tint = tints, *const tintsEnd = tints + tinted;
    for (unsigned first = 0; first < count; first += 4) {
        if (tint != tintsEnd && tint->first == first) {
            tint++->first = kept;
        }
        const Point* const from = corners + first;
        const unsigned least = pica::leastTexel(unsigned(state.faintAlpha), from->color.a);
        const unsigned step = least > 255 ? 0 : pica::reachStep(least);
        if (least <= 255 && kind[step] == unknown) {
            kind[step] = workOut(step);
        }
        if (least > 255 || kind[step] == clear) {
            counters.particleClear++;
            continue;
        }
        Point* const to = corners + kept;
        if (kind[step] == whole) {
            quadCut[kept / 4] = wholeQuad;
            if (to != from) {
                std::copy_n(from, 4, to);
            }
        } else {
            quadCut[kept / 4] = u8(step);
            counters.particleCut++;
            // Every quad is a parallelogram of one colour (JPABaseShape.cpp
            // native_quad).
            const pica::QuadPart& part = parts[step];
            const Vec &a = from[origin].position, &b = from[right].position, &c = from[below].position;
            const Vec s = {b.x - a.x, b.y - a.y, b.z - a.z}, t = {c.x - a.x, c.y - a.y, c.z - a.z};
            const f32 s0 = part.from[0], s1 = part.to[0], t0 = part.from[1], t1 = part.to[1];
            const Vec near = {a.x + s0 * s.x, a.y + s0 * s.y, a.z + s0 * s.z};
            const Vec far = {a.x + s1 * s.x, a.y + s1 * s.y, a.z + s1 * s.z};
            const Vec up = {t0 * t.x, t0 * t.y, t0 * t.z}, down = {t1 * t.x, t1 * t.y, t1 * t.z};
            const GXColor color = from->color;
            to[held.at[0]] = {{near.x + up.x, near.y + up.y, near.z + up.z}, color};
            to[held.at[1]] = {{far.x + up.x, far.y + up.y, far.z + up.z}, color};
            to[held.at[2]] = {{near.x + down.x, near.y + down.y, near.z + down.z}, color};
            to[held.at[3]] = {{far.x + down.x, far.y + down.y, far.z + down.z}, color};
        }
        kept += 4;
    }
    return kept;
}

// Counts what the open primitive's quads cover; one that shows its image twice
// stands for two.
[[gnu::noinline]] void weigh(const pica::Matrix& projection, unsigned count) {
    const f32 images = state.twice && twins == 1 ? 2.0f : 1.0f;
    unsigned at = cover.skip * 4;
    for (; at < count && measures(); at += 32) {
        f32 quad[4][3], whole;
        for (unsigned k = 0; k < 4; k++) {
            std::copy_n(&corners[at + k].position.x, 3, quad[k]);
        }
        const f32 share = 8.0f * jpa_native::pictureShare(projection[0].data(), projection[1].data(), projection[3].data(), quad, 4, whole);
        cover.quads += images * share;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        if (cover.picture % 32 == 0) {
            twinCount.whole += images * share;
            twinCount.sent += share;
        }
#endif
    }
    state.counted = measures();
    cover.skip = at > count ? (at - count) / 4 : 0;
}

#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
// DLFXAREA: what the open primitive's quads (or triangles) cover, added to the
// row of the resource. width, height: the image's, 0 without one.
void measure(const pica::Matrix& projection, unsigned count, const Storage& storage, unsigned width, unsigned height) {
    auto& row = dusk::native_effects::emitterCost(captureId);
    const unsigned size = triangles ? 3 : 4;
    for (unsigned first = 0; first + size <= count; first += size) {
        f32 at[4][3], twice = 0.0f, whole;
        Uv uv[4];
        for (unsigned k = 0; k < size; k++) {
            const Vec& p = corners[first + k].position;
            at[k][0] = p.x;
            at[k][1] = p.y;
            at[k][2] = p.z;
            uv[k] = sameQuads ? quadUv[quadCut[first / 4]][k] : gpuCoord<true>(coords[first + k], storage);
        }
        for (unsigned k = 0; k < size; k++) {
            const auto &a = uv[k][0], &b = uv[k + 1 < size ? k + 1 : 0][0];
            twice += a[0] * b[1] - b[0] * a[1];
        }
        const f32 share = jpa_native::pictureShare(projection[0].data(), projection[1].data(), projection[3].data(), at,
                                                   size, whole);
        row.quads++;
        row.screens += share;
        if (whole > 0.0f) {
            // The coordinates are shares of the storage, `width` one of its scale.
            const f32 texels = f32(width * height) / (storage.units ? storage.scaleU[0] * storage.scaleV[0] : 1.0f);
            row.texels += 0.5f * std::fabs(twice) * texels * (share / whole);
        }
    }
}
#endif

// The shape's look as a GX-style program: its combiner with the vertex colour
// as register 0 (what the batch sends), colour registers, pixel operations and
// maps 0..3 with the emitter's texture matrix.
void look(j2dnative::Program& out) {
    std::memset(&out, 0, sizeof(out));
    auto& c = out.combiner;
    c.swaps = {{{0, 1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3}, {0, 1, 2, 3}}};
    c.swapValid = 15;
    c.channelCount = 1;
    c.texgenCount = state.secondTexture ? 2 : 1;
    // setGX's stage 0: texture map 0 (map 1 for children) through
    // coordinate 0; register 1 is the environment colour.
    auto& s0 = c.stages[0];
    s0.textureEnabled = true;
    s0.texture = state.child ? 1 : 0;
    s0.coordinate = 0;
    s0.raster = 0;
    for (int i = 0; i < 4; i++) {
        const u8 a = state.colorArg[i], b = state.alphaArg[i];
        s0.color[i] = a == GX_CC_C0 ? u8(GX_CC_RASC) : a == GX_CC_A0 ? u8(GX_CC_RASA) : a;
        s0.alpha[i] = b == GX_CA_A0 ? u8(GX_CA_RASA) : b;
    }
    s0.colorOp = {0, 0, 0, 1, 0};
    s0.alphaOp = {0, 0, 0, 1, 0};
    c.colors[1] = {s16(state.prm.r), s16(state.prm.g), s16(state.prm.b), s16(state.prm.a)};
    c.colors[2] = {s16(state.env.r), s16(state.env.g), s16(state.env.b), s16(state.env.a)};
    c.colorValid = 6;
    c.stageCount = 1;
    if (state.secondTexture) {
        // setPTev's stage 1: the mask (map 3) through coordinate 1.
        auto& s1 = c.stages[1];
        s1.textureEnabled = true;
        s1.texture = 3;
        s1.coordinate = 1;
        s1.raster = 7;
        s1.color = {GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO};
        s1.alpha = {GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO};
        s1.colorOp = {0, 0, 0, 1, 0};
        s1.alphaOp = {0, 0, 0, 1, 0};
        c.stageCount = 2;
    }
    for (u8 m = 0; m < 4; m++) {
        if (state.maps[m] != nullptr) {
            j2dnative::mapOf(*state.maps[m], out.maps[m]);
        }
    }
    out.mapCount = 4;
    // JPAGenTexCrdMtx*: TEX0 through the emitter's matrix (or the identity);
    // JPALoadExTex: the mask through the identity.
    out.generators[0] = {1, 4, emitterTexMatrix()};
    out.generators[1] = {1, 4, nullptr};
    out.pixel = state.pixel;
    out.channels = 1;
    out.vertexRgb = true;
    out.vertexAlpha = true;
}

// A 2D or menu group: the primitive through the J2D port the game set
// (J2DOrthoGraph::setPort), with the shape's look as a GX-style program.
// The vertices are already in the port's camera space (JPADrawInfo). The
// mask stage reads TEX0 (one coordinate per corner here): the same as the
// particle's own coordinates unless the main texture's are projected or
// transformed per particle.
void submit2D(unsigned count) {
    j2dnative::Program program;
    look(program);
    const f32 identity[3][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}};
    constexpr unsigned chunk = 96;  // whole quads and whole triangles
    j2dnative::Corner sent[chunk];
    const j2dnative::Primitive primitive = triangles ? j2dnative::Primitive::triangles : j2dnative::Primitive::quads;
    for (unsigned first = 0; first < count; first += chunk) {
        const unsigned n = count - first < chunk ? count - first : chunk;
        for (unsigned i = 0; i < n; i++) {
            const Point& p = corners[first + i];
            const Coord& c = sameQuads ? quadCoords[i % 4] : coords[first + i];
            sent[i] = {p.position.x, p.position.y, p.position.z, packed(p.color), c.s, c.t};
        }
        if (!j2dnative::draw(program, identity, sent, n, primitive)) {
            ++stats.refusedDraw;
            continue;
        }
        ++stats.draws;
        stats.vertices += n;
    }
}

void submit(const f32 (*projection)[4] = nullptr) {
    if (used == 0) {
        return;
    }
    DUSK_PAINT_SPAN(fxSpan, jpaSubmit);
    DUSK_PAINT_COUNT(parts.jpaVertices += used);
    unsigned count = used;
    used = 0;
    projectionFault = false;
    unsigned tinted = std::exchange(tintCount, 0);
    tinted -= tinted != 0 && tints[tinted - 1].first == count; // nothing came after the last change
    if (!world) {
        submit2D(count);
        return;
    }
    if (!passReady) {
        if (!passTried) {
            passTried = true;
            passReady = pica::game::prepareFlatCamera(pass);
        }
        if (!passReady) {
            ++stats.noCamera;
            return;
        }
    }
    // The images first: how one is stored decides how the combiner reads it.
    const JUTTexture* units[2] = {state.maps[state.child ? 1 : 0], state.maps[3]};
    u8 intensity = 0;
    for (u8 u = 0; u < 2; u++) {
        if (!(sampledUnits() & 1u << u)) {
            continue;
        }
        if (!bind(u, units[u])) {
            if(stats.refusedImage<12)
                OSReport("Native particle image refused id=%04x unit=%u child=%d mask=%d null=%d\n",
                         unsigned(captureId),unsigned(u),state.child,state.secondTexture,units[u]==nullptr);
            ++stats.refusedImage;
            return;
        }
        intensity |= u8(bound[u].view.intensity ? 1u << u : 0u);
    }
    pica::SourcePixel pixel = state.pixel;
    if (state.clearBlends && !blendClear) {
        // Nearly every particle shape lets all alphas through. A clear pixel
        // changes nothing then, but is read from the picture and written
        // back; the alpha test stops it before that.
        pixel.alphaCompare0 = GX_GREATER;
        pixel.alphaReference0 = 0;
        pixel.alphaOp = GX_AOP_AND;
    }
    if (state.twice) {
        bound[1] = bound[0]; // such a shape has no mask
        intensity = u8(0x80 | intensity * 3);
        if (twins == 1) {
            pixel.alphaReference0 = u8(jpa_native::joinedReference(pixel.alphaReference0));
        }
    }
    const ProgramKey key{state.colorSel, state.alphaSel, intensity, state.secondTexture, fogSet, pixel};
    if (!lastValid || !(key == lastKey)) {
        pica::NativeProgram native;
        program(native, intensity);
        pica::SourceError error;
        lastValid = pica::game::compileFlatNative(native, pixel, lastCompiled, &error);
        lastKey = key;
        if (!lastValid) {
            if (stats.refusedCompile < 4 || !(stats.refusedCompile % 128)) {
                const auto& p = state.pixel;
                OSReport("Native particle compile refused id=%04x reason=%u child=%d color=%u alpha=%u mask=%d blend=%u/%u/%u/%u cmp=%u/%u/%u/%u/%u\n",
                         unsigned(captureId), unsigned(error), state.child, state.colorSel, state.alphaSel, state.secondTexture,
                         p.blendType,p.blendSource,p.blendDestination,p.logicOp,p.alphaCompare0,p.alphaReference0,p.alphaOp,p.alphaCompare1,p.alphaReference1);
            }
            ++stats.refusedCompile;
            return;
        }
    }
    if (lastCompiled.nothing) {
        if (!seen(u16(captureId | 0x4000))) {
            OSReport("Native particle id=%04x draws nothing: alpha-test %u:%u %u %u:%u\n", unsigned(captureId),
                     state.pixel.alphaCompare0, state.pixel.alphaReference0, state.pixel.alphaOp,
                     state.pixel.alphaCompare1, state.pixel.alphaReference1);
        }
        return;
    }
    pica::game::FlatDraw flat = pass;
    flat.material = lastCompiled.material;
    flat.samplerMask = 0;
    for (u8 u = 0; u < lastCompiled.units && u < 2; u++) {
        flat.textures[u] = bound[u].view.texture;
        flat.samplers[u] = bound[u].sampler;
        flat.samplerMask |= u8(1u << u);
    }
    flat.screenUv = projected && !state.facing && !cornerDivide;
    dusk::native_effects::counters.particleTilted += flat.screenUv;
    Storage storage{};
    storage.units = lastCompiled.units < 2 ? lastCompiled.units : 2;
    const bool mirrorCopy = flat.mirrored && storage.units && bound[0].texture &&
                            pica::game::isSnapshot(bound[0].texture->getTexInfo());
    // Clipping generates new coordinates from the original projection below.
    storage.mirrorU = mirrorCopy && projection == nullptr;
    for (unsigned u = 0; u < storage.units; u++) {
        storage.scaleU[u] = bound[u].view.scaleU;
        storage.scaleV[u] = bound[u].view.scaleV;
    }
    if (sameQuads) {
        count = cutQuads(count, storage, tinted);
        if (state.counted) {
            weigh(flat.viewProjection, count);
        }
    }
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    twinCount.quads += state.twice ? count / 4 : 0;
    if (dusk::native_effects::emitterCosts) {
        measure(flat.viewProjection, count, storage, storage.units ? bound[0].view.width : 0, bound[0].view.height);
    }
#endif
    static pica::FlatPart parts[pica::maxFlatParts];
    unsigned partCount = 0;
    for (unsigned i = 0; i < tinted; i++) {
        const unsigned own = (i + 1 < tinted ? tints[i + 1].first : count) - tints[i].first;
        if (own != 0) {
            parts[partCount++] = {triangles ? own : own / 4 * 6, tints[i].env};
        }
    }
    flat.parameters.colors[0] = partCount != 0 ? parts[0].color : pack(state.env);
    flat.parameters.suppliedMask = 1;
    if (partCount > 1) {
        flat.parts = {parts, partCount};
    }
    if (fogSet) {
        fillFog(flat.fog);
    }
    const std::span<const u16> indices = triangles ? std::span<const u16>(triangleIndices.data(), count)
                                                   : std::span<const u16>(quadIndices.data(), count / 4 * 6);
    if (indices.empty()) {
        return;
    }
    if (!seen(captureId)) {
        const pica::SourcePixel& p = state.pixel;
        const ResTIMG* t0 = units[0] != nullptr ? units[0]->getTexInfo() : nullptr;
        OSReport("Native particle id=%04x: colour %u alpha %u mask %u child %u blend %u/%u/%u/%u alpha-test %u:%u %u %u:%u "
                 "depth %u/%u/%u fog %u/%u units %u map0 fmt %d %dx%d\n",
                 unsigned(captureId), state.colorSel, state.alphaSel, state.secondTexture, state.child, p.blendType,
                 p.blendSource, p.blendDestination, p.logicOp, p.alphaCompare0, p.alphaReference0, p.alphaOp,
                 p.alphaCompare1, p.alphaReference1, p.depthTest, p.depthCompare, p.depthWrite, fogSet,
                 sGroupFog.enabled, lastCompiled.units, t0 ? int(t0->format) : -1, t0 ? int(t0->width) : 0,
                 t0 ? int(t0->height) : 0);
    }
    if (projection != nullptr) {
        // Only the affected primitive was isolated. Preserve all visible
        // triangles and the original quad diagonal, including the mask.
        unsigned sent=0, outside=0, failed=0;
        const float scaleU=storage.units ? storage.scaleU[0] : 1.f;
        const float scaleV=storage.units ? storage.scaleV[0] : 1.f;
        for (unsigned first=0; first<indices.size(); first+=3) {
            std::array<pica::Vertex,3> src;
            for (unsigned k=0; k<3; k++) {
                const unsigned at=indices[first+k];
                expand<false>(corners[at],gpuCoord<false>(coords[at],storage),src[k]);
            }
            pica::particles::Clipped clipped;
            if (!pica::particles::clipTriangle(flat.viewProjection,projection,scaleU,scaleV,src,clipped)) {
                ++stats.refusedDraw;++failed;
                continue;
            }
            if (!clipped.count) {++outside;continue;}
            if (mirrorCopy) {
                for (unsigned k = 0; k < clipped.count; ++k)
                    clipped.points[k].uv[0][0] = scaleU - clipped.points[k].uv[0][0];
            }
            if (!pica::game::drawFlat(flat,{clipped.points.data(),clipped.count},clipped.indices())) {
                ++stats.refusedDraw;++failed;
                continue;
            }
            ++stats.draws;stats.vertices+=clipped.count;++sent;
        }
        ++stats.clipPrimitives;
        stats.clipFaces+=indices.size()/3;
        stats.clipDrawn+=sent;
        stats.clipOutside+=outside;
        stats.clipFailed+=failed;
        if (failed || stats.clipPrimitives<=12)
            OSReport("DLJPACLIP %04x %u %u %u %u\n",unsigned(captureId),unsigned(indices.size()/3),sent,outside,failed);
        return;
    }
    auto fill = [count, storage](pica::Vertex* out) {
        if (sameQuads) {
            const u8* cut = quadCut;
            for (const Point *p = corners, *end = corners + count; p != end; p += 4, out += 4) {
                const Uv* const uv = quadUv[*cut++];
                for (unsigned k = 0; k < 4; k++) {
                    expand<true>(p[k], uv[k], out[k]);
                }
            }
            return true;
        }
        for (unsigned i = 0; i < count; i++) {
            expand<true>(corners[i], gpuCoord<true>(coords[i], storage), out[i]);
        }
        return true;
    };
    if (!pica::game::drawFlatWith(flat, count, indices, fill, true)) {
        if(stats.refusedDraw<12)
            OSReport("Native particle draw refused id=%04x vertices=%u indices=%u\n",unsigned(captureId),count,unsigned(indices.size()));
        ++stats.refusedDraw;
        return;
    }
    stats.draws += std::max(partCount, 1u);
    stats.vertices += count;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    pica::profile::particleDraws.records++;
    pica::profile::particleDraws.draws += std::max(partCount, 1u);
#endif
    if (intensity != 0) {
        dusk::native_effects::counters.particleOneByte += count / 4;
    }
}

// The held leaves (holdLeaf) and the looks they are drawn with.
struct LeafLook {
    const JUTTexture* image;
    u32 prm, env;  // of the colored ones
    pica::SourcePixel pixel;
    Leaf kind;
    bool operator==(const LeafLook&) const = default;
};
struct Held {
    Point at[5];
    u8 look;
    bool solid;  // it writes its depth
};
constexpr unsigned maxHeld = 256, maxLeafLooks = 8;
Held held[maxHeld];
LeafLook leafLooks[maxLeafLooks];
unsigned heldCount = 0, leafLookCount = 0;

// depth: the solid texels alone, and no colour.
void leafProgram(pica::NativeProgram& out, Leaf kind, bool depth) {
    using pica::Combine;
    using pica::Source;
    out.textureMask = 1;
    pica::Stage& s = out.stages[0];
    if (depth) {
        s.rgb = {Source::primary, Source::primary, Source::primary};
        s.alpha = {Source::texture0, Source::primary, Source::primary};
        return;
    }
    out.perDrawFog = fogSet;
    if (kind == Leaf::grass) {
        // image * light * 4
        s.rgbFunction = s.alphaFunction = Combine::modulate;
        s.rgb = s.alpha = {Source::texture0, Source::primary, Source::primary};
        s.rgbScale = 2;
        return;
    }
    // (environment * (1 - image) + own * image) * light * 4
    out.stageCount = 3;
    s.rgb = {Source::constant, Source::primary, Source::primary};
    s.alpha = {Source::texture0, Source::primary, Source::primary};
    s.constantBindings = {1, 2, 3, 0};
    pica::Stage& mix = out.stages[1];
    mix.rgbFunction = Combine::interpolate;
    mix.rgb = {Source::previous, Source::constant, Source::texture0};
    mix.constantBindings = {5, 6, 7, 0};
    pica::Stage& light = out.stages[2];
    light.rgbFunction = light.alphaFunction = Combine::modulate;
    light.rgbScale = 2;
}

// The held leaves of one look from `first` on, in as few records as hold them.
void sendLeaves(const LeafLook& look, bool depth, unsigned first, unsigned end) {
    if (!passReady) {
        ++stats.noCamera;
        return;
    }
    pica::game::FlatDraw flat = pass;
    j2dnative::Map map{};
    j2dnative::mapOf(*look.image, map);
    pica::images::View view;
    if (!j2dnative::bindMap(map, view, flat.samplers[0])) {
        ++stats.refusedImage;
        return;
    }
    pica::SourcePixel pixel = look.pixel;
    if (depth) {
        pixel = pica::SourcePixel{};
        pixel.alphaCompare0 = GX_GEQUAL;
        pixel.alphaReference0 = 255;
        pixel.depthTest = pixel.depthWrite = true;
        pixel.depthCompare = GX_LEQUAL;
        pixel.colorWrite = false;
    }
    pica::NativeProgram program;
    leafProgram(program, look.kind, depth);
    pica::CompiledSource compiled;
    if (!pica::game::compileFlatNative(program, pixel, compiled)) {
        ++stats.refusedCompile;
        return;
    }
    flat.material = compiled.material;
    flat.textures[0] = view.texture;
    flat.samplerMask = 1;
    flat.parameters.colors[0] = look.prm;
    flat.parameters.colors[1] = look.env;
    flat.parameters.suppliedMask = 3;
    if (program.perDrawFog) {
        fillFog(flat.fog);
    }
    const Storage storage{1, {view.scaleU}, {view.scaleV}};
    const Uv uv[5] = {gpuCoord<true>({0.5f, 0.5f}, storage), gpuCoord<true>({1.0f, 0.0f}, storage), gpuCoord<true>({1.0f, 1.0f}, storage),
                      gpuCoord<true>({0.0f, 1.0f}, storage), gpuCoord<true>({0.0f, 0.0f}, storage)};
    // Grass has the same normal all over: its middle shows nothing the corners do not.
    const bool quads = look.kind == Leaf::grass;
    const unsigned from = quads ? 1 : 0, size = 5 - from, most = quads ? maxQuads : maxFans, perLeaf = quads ? 6 : 12;
    const u16* const indices = quads ? quadIndices.data() : fanIndices.data();
    while (first < end) {
        const Held* sent[maxQuads];
        unsigned count = 0;
        for (; first < end && count < most; first++) {
            if (&leafLooks[held[first].look] == &look && (!depth || held[first].solid)) {
                sent[count++] = &held[first];
            }
        }
        if (count == 0) {
            return;
        }
        auto fill = [&](pica::Vertex* out) {
            for (unsigned i = 0; i < count; i++) {
                for (unsigned k = from; k < 5; k++) {
                    expand<true>(sent[i]->at[k], uv[k], *out++);
                }
            }
            return true;
        };
        if (!pica::game::drawFlatWith(flat, count * size, {indices, count * perLeaf}, fill, true)) {
            ++stats.refusedDraw;
            return;
        }
        ++stats.draws;
        stats.vertices += count * size;
    }
}

void drawLeaves() {
    if (heldCount == 0) {
        return;
    }
    if (!indicesReady) {
        makeIndices();
    }
    for (unsigned look = 0; look < leafLookCount; look++) {
        sendLeaves(leafLooks[look], true, 0, heldCount);
    }
    for (unsigned first = 0, end; first < heldCount; first = end) {
        for (end = first + 1; end < heldCount && held[end].look == held[first].look;) {
            end++;
        }
        sendLeaves(leafLooks[held[first].look], false, first, end);
    }
    heldCount = leafLookCount = 0;
    lastValid = false;  // the batch's look may have lost its place (setWorldPass)
}
}  // namespace

void setEnabled(bool on) {
    switchedOn = on;
}
bool enabled() {
    return switchedOn && pica::game::frameActive();
}
static u16 skipIds[8];
static unsigned skipCount;
void setLeftOnGx(u16 id) {
    if (skipCount < 8) {
        skipIds[skipCount++] = id;
    }
}
bool leftOnGx(u16 id) {
    for (unsigned i = 0; i < skipCount; i++) {
        if (skipIds[i] == id) {
            return true;
        }
    }
    return false;
}
void setWorldPass(bool on) {
    drawLeaves();
    world = on;
    fogSet = false;
    // Between two groups other draws ask for looks, and a look nobody asks for
    // in a picture may lose its place (compileNative).
    lastValid = false;
    passTried = on;
    passReady = on && pica::game::prepareFlatCamera(pass);
    if (const std::uint64_t picture = dusk::native::stereo::pictureNumber(); on && picture != cover.picture) {
        const f32 kept = picture == cover.picture + 1 ? 1.0f : 0.0f;
        cover = {picture, 0.0f, 0.0f, kept * cover.quads, kept * cover.bursts, 0};
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
        twinCount.pictures += picture % 32 == 0;
#endif
    }
}
bool worldPass() {
    return world;
}
void setGroupFog(const Fog& fog) {
    sGroupFog = fog;
    // GXSetFog with end == start: a zero fog factor everywhere (fog off).
    if (sGroupFog.enabled && !(sGroupFog.end - sGroupFog.start >= 0.01f)) {
        sGroupFog.enabled = false;
    }
    fogSet = true;
}

void beginCapture(u16 resourceId) {
    capture = true;
    captureId = resourceId;
    // The camera pass is made once per world group (setWorldPass).
    if (!world) {
        passTried = false;
        passReady = false;
    }
    open_ = false;
    used = tintCount = 0;
    projectionFault = false;
    state.secondTexture = false;
    state.child = false;
    state.twice = state.counted = false;
    state.emitterMatrixSet = false;
    state.maps[0] = state.maps[1] = state.maps[2] = state.maps[3] = nullptr;
    state.prm = {255, 255, 255, 255};
    state.env = {0, 0, 0, 255};
    // Images bound by an earlier capture may have been replaced since.
    bound[0].texture = bound[1].texture = nullptr;
}
void endCapture() {
    close();
    capture = false;
}
bool capturing() {
    return capture;
}

// GX_BM_BLEND with the source times its alpha, over one or one minus it.
static bool blendsByAlpha(const pica::SourcePixel& p) {
    return p.blendType == GX_BM_BLEND && p.blendSource == GX_BL_SRCALPHA && !p.depthWrite &&
           (p.blendDestination == GX_BL_ONE || p.blendDestination == GX_BL_INVSRCALPHA);
}

void setShape(const JPABaseShape& shape) {
    state.facing = jpa_native::facesEye(shape.getType());
    state.colorSel = u8(shape.getTevColorArgSel());
    state.alphaSel = u8((shape.pBsd->mFlags >> 0x12) & 0x01);
    if (state.colorSel < 6) {
        const GXTevColorArg* c = shape.getTevColorArg();
        const GXTevAlphaArg* a = shape.getTevAlphaArg();
        for (int i = 0; i < 4; i++) {
            state.colorArg[i] = u8(c[i]);
            state.alphaArg[i] = u8(a[i]);
        }
    }
    pica::SourcePixel& p = state.pixel;
    p = pica::SourcePixel{};
    p.blendType = u8(shape.getBlendMode());
    p.blendSource = u8(shape.getBlendSrc());
    p.blendDestination = u8(shape.getBlendDst());
    p.logicOp = u8(shape.getLogicOp());
    p.alphaCompare0 = u8(shape.getAlphaCmp0());
    p.alphaReference0 = shape.getAlphaRef0();
    p.alphaOp = u8(shape.getAlphaOp());
    p.alphaCompare1 = u8(shape.getAlphaCmp1());
    p.alphaReference1 = shape.getAlphaRef1();
    p.depthTest = shape.getZEnable() != 0;
    p.depthCompare = u8(shape.getZCmp());
    p.depthWrite = shape.getZUpd() != 0;
    p.cull = 0;
    p.colorWrite = true;
    p.alphaWrite = false;
    const bool zeroKeeps = blendsByAlpha(p);
    state.faintAlpha = jpa_native::faintAlpha(p.alphaCompare0, p.alphaReference0, p.alphaOp, p.alphaCompare1,
                                              p.alphaReference1, zeroKeeps);
    state.clearBlends = zeroKeeps && p.alphaCompare0 == GX_ALWAYS && p.alphaCompare1 == GX_ALWAYS &&
                        p.alphaOp != GX_AOP_XOR;
}
void setStages(bool child, bool secondTexture) {
    close();
    state.child = child;
    state.secondTexture = secondTexture;
    state.twice = state.counted = false;
    if (child) {
        state.emitterMatrixSet = false;
    }
}
void setPrm(GXColor prm) {
    state.prm = prm;
}
// The corners from here on have another environment colour.
static void nextTint(u32 env) {
    if (tintCount == 0) {
        tints[tintCount++] = {0, pack(state.env)};
    }
    tintCount -= tints[tintCount - 1].first == used; // nothing was drawn in that one
    if (tints[tintCount - 1].env == env) {
        return;
    }
    if (tintCount == pica::maxFlatParts) {
        submit();
        return;
    }
    tints[tintCount++] = {used, env};
}
bool takesEnv() {
    return colorParts && world;
}
void setEnv(GXColor env) {
    if (open_ && used != 0 && pack(env) != pack(state.env)) {
        if (!takesEnv()) {
            submit();
        } else if (state.colorSel == 3 || state.colorSel == 4) { // the formulas that read it
            nextTint(pack(env));
        }
    }
    state.env = env;
}
void setMap(u8 map, const JUTTexture* texture) {
    if (map >= 4) {
        return;
    }
    if (open_ && used != 0 && texture != state.maps[map]) {
        submit();
    }
    state.maps[map] = texture;
}
void setEmitterTexMatrix(const f32 (*matrix)[4]) {
    state.emitterMatrixSet = matrix != nullptr;
    if (matrix != nullptr) {
        std::memcpy(state.emitterMatrix, matrix, sizeof(Mtx));
    }
}
const f32 (*emitterTexMatrix())[4] {
    return state.emitterMatrixSet && !state.child ? state.emitterMatrix : nullptr;
}
int faintAlpha() {
    return drawFaint ? -1 : state.faintAlpha;
}
void setPointSize(u8 sixths) {
    state.pointSize = sixths;
}
void setLineWidth(u8 sixths) {
    state.lineWidth = sixths;
}
u8 pointSize() {
    return state.pointSize;
}
u8 lineWidth() {
    return state.lineWidth;
}
GXColor prm() {
    return state.prm;
}
void flush() {
    if (open_ && used != 0) {
        submit();
    }
}

void open(bool asTriangles, const Coord* quad) {
    if (!indicesReady) {
        makeIndices();
    }
    if (open_) {
        close();
    }
    open_ = true;
    projected = false;
    triangles = asTriangles;
    sameQuads = quad != nullptr;
    if (sameQuads) {
        std::copy_n(quad, 4, quadCoords);
    }
}
void vertex(const Vec& position, GXColor color, bool vertexColor, f32 s, f32 t, f32 rawS, f32 rawT,
            const f32 (*projection)[4]) {
    if (used >= maxVertices) {
        return;
    }
    corners[used] = {position, vertexColor ? color : state.prm};
    coords[used++] = {s, t, rawS, rawT};
    if (world && projection != nullptr) {
        projected = true;
        pica::Vertex v;
        v.position = {position.x, position.y, position.z};
        v.uv[0] = {s, t};
        if (pica::particles::unsafeProjection(projection, v)) projectionFault = true;
    }
    if (projectionFault) {
        const unsigned size=triangles?3u:4u;
        if (used%size==0) {
            // Finish earlier particles in order. Neither an invalid UV nor
            // the pointer to the emitter's projection may enter the queue.
            const unsigned previous=used-size;
            if (previous) {
                Point scratch[4];
                Coord scratchCoords[4];
                std::copy_n(corners+previous,size,scratch);
                std::copy_n(coords+previous,size,scratchCoords);
                used=previous;
                submit();
                std::copy_n(scratch,size,corners);
                std::copy_n(scratchCoords,size,coords);
                used=size;
            }
            submit(projection);
        }
    }
}
void holdLeaf(const Point (&at)[5], Leaf kind) {
    if (state.prm.a <= (kind == Leaf::grass ? 0 : state.faintAlpha)) {
        return; // it shows nothing
    }
    LeafLook look{state.maps[0], 0, 0, state.pixel, kind};
    bool clearBlends = state.clearBlends;
    if (kind == Leaf::grass) {
        // Its own pixel operations (drawSecond_light8).
        look.pixel = pica::SourcePixel{};
        look.pixel.blendType = GX_BM_BLEND;
        look.pixel.blendSource = GX_BL_SRCALPHA;
        look.pixel.blendDestination = GX_BL_INVSRCALPHA;
        look.pixel.depthTest = true;
        look.pixel.depthCompare = GX_LEQUAL;
        clearBlends = true;
    } else {
        look.prm = pack(state.prm) | 0xff000000u;  // the alpha goes with the corners
        look.env = pack(state.env) | 0xff000000u;
    }
    if (clearBlends && !blendClear) {
        look.pixel.alphaCompare0 = GX_GREATER;  // as submit() does
        look.pixel.alphaReference0 = 0;
        look.pixel.alphaOp = GX_AOP_AND;
    }
    bool valid = look.image != nullptr;
    for (const Point& p : at) {
        // What the renderer accepts (contracts.cpp vertexValid).
        for (const f32 x : {p.position.x, p.position.y, p.position.z}) {
            valid = valid && x > -1048576.0f && x < 1048576.0f;
        }
    }
    if (!valid) {
        ++stats.refusedDraw;
        return;
    }
    const auto known = [&look] { return u8(std::find(leafLooks, leafLooks + leafLookCount, look) - leafLooks); };
    if (heldCount == maxHeld || known() == maxLeafLooks) {
        drawLeaves();
    }
    Held& leaf = held[heldCount++];
    leaf.look = known();
    if (leaf.look == leafLookCount) {
        leafLooks[leafLookCount++] = look;
    }
    std::copy_n(at, 5, leaf.at);
    for (Point& p : leaf.at) {
        p.color.a = state.prm.a;
    }
    leaf.solid = kind == Leaf::grass && state.prm.a == 255;
    ++stats.particles;
}
void beforeEmitter(const JPABaseEmitter& emitter) {
    if (emitter.mpPtclCallBack == nullptr || !emitter.mpPtclCallBack->holdsDraws()) {
        drawLeaves();
    }
}
Point* room() {
    return corners + used;
}
Coord* coordRoom() {
    return coords + used;
}
void particle(unsigned count) {
    used += count;
    particleDone();
}
void particleDone() {
    ++stats.particles;
    // Room for the largest particle (two quads, or four triangles each).
    if (used + 24 > maxVertices) {
        submit();
    }
}
void close() {
    if (open_) {
        submit();
        open_ = false;
    }
    used = tintCount = 0;
}

bool takesTwins() {
    const pica::SourcePixel& p = state.pixel;
    return world && blendsByAlpha(p) && state.alphaSel == 0 && p.alphaOp == GX_AOP_AND && p.alphaCompare1 == GX_ALWAYS &&
           (p.alphaCompare0 == GX_ALWAYS || p.alphaCompare0 == GX_GREATER || p.alphaCompare0 == GX_GEQUAL) &&
           !state.secondTexture && emitterTexMatrix() == nullptr;
}
bool twinImage(const JUTTexture& texture) {
    const ResTIMG* image = texture.getTexInfo();
    return image != nullptr && image->format >= GX_TF_I8 && image->format <= GX_TF_IA8;
}
void setTwin(Twin twin) {
    const bool twice = twins != 0 && twin >= Twin::twice;
    if (twice != state.twice) {
        flush();
        state.twice = twice;
    }
}
bool thins(f32 own, bool burst) {
    cover.bursts += burst ? own : 0.0f;
    return jpa_native::thins(cover.lastQuads, std::max(cover.bursts, cover.lastBursts), own);
}
void countCover() {
    state.counted = measures();
}
f32 screenShare(const Vec& centre, f32 halfWidth, f32 halfHeight) {
    const pica::Matrix& m = pass.viewProjection;
    return passReady ? jpa_native::facingShare(m[0].data(), m[1].data(), m[3].data(), &centre.x, halfWidth, halfHeight) : 0.0f;
}

const Statistics& statistics() {
    return stats;
}
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
Quads quads = Quads::placed;
QuadCheck quadCheck{};
bool drawFaint = false;
bool wideTexels = false;
bool blendClear = false;
bool wholeImages = false;
bool wholeQuads = false;
bool colorParts = true;
bool cornerDivide = false;
unsigned twins = 1;
TwinCount twinCount{};
void setQuads(unsigned way) {
    quads = Quads(way);
}
void takeQuadCheck(unsigned& checked, unsigned& different) {
    checked = quadCheck.checked;
    different = quadCheck.different;
    quadCheck = {};
}
#endif
void countRefusedResource(u16 resourceId, int refractionKind) {
    ++stats.refusedResources;
    if (!seen(u16(resourceId | 0x8000))) {
        OSReport("Native particle id=%04x refused, not drawn (refraction kind %d)\n", unsigned(resourceId),
                 refractionKind);
    }
}
void countRefusedBatch(u16 resourceId, bool child, unsigned shape, bool shapeKnown, unsigned formula,
                       unsigned alive, const char* functions, unsigned callback) {
    ++stats.refusedBatch;
    // Each resource once, base and child apart: the summary's total cannot
    // tell a missing effect from a list that never had a particle draw.
    static u32 told[48];
    static unsigned toldCount = 0;
    const u32 key = u32(resourceId) | (child ? 0x10000u : 0u);
    for (unsigned i = 0; i < toldCount; i++) {
        if (told[i] == key) {
            return;
        }
    }
    if (toldCount >= sizeof(told) / sizeof(*told)) {
        return;
    }
    told[toldCount++] = key;
    OSReport("DLJPAREFUSED %04x %u %u %u %u %u %s %u\n", unsigned(resourceId), unsigned(child), shape,
             unsigned(shapeKnown), formula, alive, functions, callback);
}
}  // namespace jpanative
#endif
