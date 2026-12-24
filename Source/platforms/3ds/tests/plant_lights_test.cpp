// The scene's lights as grass and flowers send them (d_kankyo.cpp dKy_nativeGlobalLights,
// d_grass.inc plantLights): the native engine takes every record the stage can ask for
// (contracts.cpp refuses the whole draw otherwise), each adds what the GX light adds wherever
// a plant stands, and no cone goes where the renderer takes it once a draw (light_rows.hpp).
#include "contracts.hpp"
#include "light_rows.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using f32 = float;
struct Vec { f32 x, y, z; };
struct GXColor { u8 r, g, b, a; };
using MtxP = f32 (*)[4];
enum GXSpotFn { GX_SP_OFF, GX_SP_FLAT, GX_SP_COS, GX_SP_COS2, GX_SP_SHARP, GX_SP_RING1, GX_SP_RING2 };
enum GXDistAttnFn { GX_DA_OFF, GX_DA_GENTLE, GX_DA_MEDIUM, GX_DA_STEEP };
struct LightStatus {
    Vec position;
    GXColor color;
    Vec mLightDir;
    f32 mCutoff;
    GXSpotFn mSpotFn;
    f32 mRefDist, mRefBrightness;
    GXDistAttnFn mDistFn;
};
struct dKy_nativeLight {
    f32 position[3], direction[3], color[3], angle[3], distance[3];
    u32 mask;
};
struct {
    f32 view[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
    MtxP getViewMtx() { return view; }
} j3dSys;
void cMtx_multVec(MtxP m, const Vec* from, Vec* to) {
    const Vec v = *from;
    to->x = m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3];
    to->y = m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3];
    to->z = m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3];
}
extern "C" void OSReport(const char*, ...) {}
static u16 lightMaskData[8] = {1, 2, 4, 8, 16, 32, 64, 128};
static LightStatus lightStatusData[8];
#include "cut_lights.inc"
#include "cut_plants.inc"

namespace {
struct Random {
    std::uint64_t state;
    unsigned below(unsigned n) {
        state = state * 6364136223846793005ull + 1442695040888963407ull;
        return unsigned((state >> 33) % n);
    }
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(below(1u << 24)) / f32(1u << 24); }
};
// What GX adds at `at` for a surface that faces the light.
double added(const f32 (&angle)[3], const f32 (&distance)[3], const f32 (&direction)[3], const f32 (&position)[3], const Vec& at) {
    const double x = double(position[0]) - at.x, y = double(position[1]) - at.y, z = double(position[2]) - at.z;
    const double d = std::sqrt(x * x + y * y + z * z);
    const double c = d > 0 ? std::max(0., (x * direction[0] + y * direction[1] + z * direction[2]) / d) : 1;
    return std::max(0., angle[0] + angle[1] * c + angle[2] * c * c) / (distance[0] + distance[1] * d + distance[2] * d * d);
}
}  // namespace

int main() {
    Random random{0x5eed};
    unsigned left = 0, strong = 0, taken = 0, seventh = 0, dark = 0, once = 0;
    double worst = 0;
    for (unsigned round = 0; round < 200000; ++round) {
        const Vec at = {random.real(-20000, 20000), random.real(-20000, 20000), random.real(-20000, 20000)};
        for (auto& l : lightStatusData) {
            l.position = {at.x + random.real(-6000, 6000), at.y + random.real(-6000, 6000), at.z + random.real(-6000, 6000)};
            for (u8* c : {&l.color.r, &l.color.g, &l.color.b}) *c = u8(random.below(3) ? random.below(256) : 0);
            const f32 turn = random.real(0, 6.28f), up = random.real(-1, 1), flat = std::sqrt(1 - up * up);
            l.mLightDir = {flat * std::cos(turn), up, flat * std::sin(turn)};
            // As the stage data and the game give them: cones of 8.5 degrees and more, a light that a
            // switch holds off (0.000001), one that was never set (0), and the brightness of every light.
            l.mCutoff = random.below(5) ? random.real(12, 91) : random.below(2) ? 90.f : 0.f;
            l.mSpotFn = random.below(2) ? GX_SP_OFF : GXSpotFn(random.below(7));
            const f32 reach[] = {0.f, 0.000001f, 0.1f, 1.f, 500.f, 2968.757f, 10000.f};
            l.mRefDist = random.below(2) ? random.real(100, 5000) : reach[random.below(7)];
            l.mRefBrightness = random.below(8) ? 0.99999f : random.below(2) ? 0.5f : 1.f;
            l.mDistFn = random.below(3) ? GX_DA_STEEP : GXDistAttnFn(random.below(4));
        }
        dKy_nativeLight lights[8];
        const u32 mask = random.below(2) ? 0x1eu : 0xfeu;
        const int count = dKy_nativeGlobalLights(lights, 8, 0xfe);
        dusk::pica::DrawUniforms u{};
        u.lit = true;
        u.palette.count = 1;
        for (unsigned r = 0; r < 3; ++r) u.palette.position[r][r] = u.palette.normal[r][r] = 1;
        for (unsigned r = 0; r < 4; ++r) u.viewProjection[r][r] = 1;
        plantLights(u, lights, count, mask);
        if (const unsigned line = dusk::pica::uniformsRefusal(u, 0)) {
            std::printf("FAIL round %u: the draw is refused at contracts.cpp:%u\n", round, line);
            return 1;
        }
        // The lights the mask lets through, in order: every one is a point of the record, or adds nothing.
        unsigned point = 0;
        for (unsigned n = 1; n < 8; ++n) {
            const auto& s = lightStatusData[n];
            if (!(mask & lightMaskData[n]) || !(s.color.r | s.color.g | s.color.b)) continue;
            const dKy_nativeLight* l = nullptr;
            for (int k = 0; k < count; ++k)
                if (lights[k].mask == lightMaskData[n]) l = &lights[k];
            if (!l) {
                // Left out: only a light with next to no reach.
                if (s.mRefDist > 0.01f) {
                    std::printf("FAIL round %u: a light of %g units is missing\n", round, double(s.mRefDist));
                    return 1;
                }
                ++left;
                continue;
            }
            if (point == dusk::pica::ordinaryLights) { ++seventh; break; }
            const auto& p = u.points[point++];
            const f32 angle[3] = {p.angle[0], p.angle[1], p.angle[2]}, falloff[3] = {p.falloff[0], p.falloff[1], p.falloff[2]};
            const f32 direction[3] = {p.direction[0], p.direction[1], p.direction[2]}, position[3] = {p.position[0], p.position[1], p.position[2]};
            for (unsigned plant = 0; plant < 4; ++plant) {
                const Vec stands = plant ? Vec{at.x + random.real(-6000, 6000), at.y + random.real(-6000, 6000), at.z + random.real(-6000, 6000)} : at;
                const double gx = added(l->angle, l->distance, l->direction, l->position, stands), native = added(angle, falloff, direction, position, stands);
                for (unsigned c = 0; c < 3; ++c) {
                    const double a = std::min(1., l->color[c] * gx), b = std::min(1., p.color[c] * native);
                    worst = std::max(worst, std::fabs(a - b));
                    if (std::fabs(a - b) > 1e-3) {
                        std::printf("FAIL round %u: light %u adds %g, not %g\n", round, n, b, a);
                        return 1;
                    }
                }
                strong += gx > 1;
            }
            ++taken;
        }
        bool cones = false;
        for (unsigned n = 0; n < u.pointCount; ++n) cones |= u.points[n].spot();
        for (; point < u.pointCount && point < 3 && cones; ++point, ++dark)
            if (u.points[point].color != std::array<float, 3>{} || u.points[point].spot()) {
                std::printf("FAIL round %u: point %u is no light of the scene\n", round, point);
                return 1;
            }
        // Eight plants with normal rows, as a full batch: with cones all lights go four at once.
        u.palette.count = 8;
        dusk::pica::LightQuad quad;
        if (cones && !dusk::pica::packLights(u, quad)) {
            unsigned curved = 0;
            for (unsigned n = 0; n < u.pointCount; ++n) curved += u.points[n].spot() && !dusk::pica::straightCone(u.points[n]);
            if (curved <= dusk::pica::quadLights) {
                std::printf("FAIL round %u: a cone is taken once for eight plants\n", round);
                return 1;
            }
            ++once;
        }
        if (point != u.pointCount) {
            std::printf("FAIL round %u: %u points, %u expected\n", round, u.pointCount, point);
            return 1;
        }
    }
    if (!left || strong < 1000) { std::printf("FAIL too few of the cases: %u left out, %u strong\n", left, strong); return 1; }
    std::printf("PASS plant lights: %u lights at four plants each in 200000 draws, none refused, %u times a cone over 1, %u without reach left out, "
                "%u dark ones added, %u draws with five curved cones, worst difference %.2g\n",
                taken, strong, left, dark, once, worst);
}
