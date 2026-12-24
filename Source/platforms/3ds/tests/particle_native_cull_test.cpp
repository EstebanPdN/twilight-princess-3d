// Host test of the native particle emitter loop's screen math
// (Source/libs/JSystem/include/JSystem/JParticle/JPANativeCull.h), the same
// header JPAResource.cpp uses on the console.
//
// 1. The bounding sphere of a particle (twice its scaled template quad) holds
//    every corner the original draw functions build, for every quad shape
//    (billboard, rotated and Y billboards, direction with its plane types,
//    rotation with its axis types, direction billboard, cross shapes) and
//    every template centre offset of the original vertex table.
// 2. A sphere found outside the view has every corner outside the same side:
//    the quad reaches no pixel, so leaving the emitter out changes nothing.
//    A sphere found inside has no corner the draw's own test (the float
//    products of emit_batch_quad, JPABaseShape.cpp) puts outside any side.
// 3. The footprint rectangle of a sphere holds the projection of every corner.
// 4. End to end: random particle groups drawn in list order and in the order
//    the run search gives (gatherRun) produce the same picture, bit for bit,
//    with a blend that depends on order; the search does merge emitters.
// 5. The straight-line tests and the lazy run search give what the plain
//    loops they replaced give (kept below as the reference).
// 6. Every template quad lies in one plane through the centre: the native
//    corner sums leave its third axis out (BatchInfo::edge, native_quad).
// 7. The alphas that leave the picture as it was (faintAlpha), against every
//    alpha of every pair of tests: a particle below it can be left out.
// 8. The share of the picture a quad covers (pictureShare, the DLFXAREA line),
//    against the points of a grid that lie inside it.
// 9. What decides which particles are drawn as twins (JPANative.h Twin): the
//    quicker share of a facing rectangle against pictureShare, the fullest
//    moment of a scale animation against a fine sum, the limits of the rule
//    and of the raised alpha test.
// 10. The program that joins two images in one draw (particle_twins.hpp),
//    worked out as the PICA does, against the shape's own program: the colours
//    mixed by what each image shows, the two alphas as two blends leave them.
// 11. The frame copy on a particle, whose coordinates are divided at the
//    corners: what the draw of a tilted shape shows between them (each corner
//    times its depth, and that divided out per pixel) is GX's S/Q there, also
//    with corners behind the eye. Without it only the shapes of facesEye do.
//
// Build: c++ -std=c++20 -O1 -I Source/libs/JSystem/include \
//        Source/platforms/3ds/tests/particle_native_cull_test.cpp
// (Tools/3ds/test_public_host.py runs it as "particle-cull").
#include "JSystem/JParticle/JPANativeCull.h"
#include "../native/particle_twins.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

namespace {

using Mtx = float[3][4];
using jpa_native::Rect;

int failures = 0;
#define CHECK(condition, ...)                                   \
    do {                                                        \
        if (!(condition)) {                                     \
            if (failures++ < 20) {                              \
                std::printf("FAIL %s:%d: ", __FILE__, __LINE__); \
                std::printf(__VA_ARGS__);                       \
                std::printf("\n");                              \
            }                                                   \
        }                                                       \
    } while (0)

// The original template quads (JPAResource.cpp, jpa_pos): s8 positions.
const std::uint8_t jpa_pos[324] = {
    0x00, 0x00, 0x00, 0x32, 0x00, 0x00, 0x32, 0xCE, 0x00, 0x00, 0xCE, 0x00, 0xE7, 0x00, 0x00, 0x19,
    0x00, 0x00, 0x19, 0xCE, 0x00, 0xE7, 0xCE, 0x00, 0xCE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xCE,
    0x00, 0xCE, 0xCE, 0x00, 0x00, 0x19, 0x00, 0x32, 0x19, 0x00, 0x32, 0xE7, 0x00, 0x00, 0xE7, 0x00,
    0xE7, 0x19, 0x00, 0x19, 0x19, 0x00, 0x19, 0xE7, 0x00, 0xE7, 0xE7, 0x00, 0xCE, 0x19, 0x00, 0x00,
    0x19, 0x00, 0x00, 0xE7, 0x00, 0xCE, 0xE7, 0x00, 0x00, 0x32, 0x00, 0x32, 0x32, 0x00, 0x32, 0x00,
    0x00, 0x00, 0x00, 0x00, 0xE7, 0x32, 0x00, 0x19, 0x32, 0x00, 0x19, 0x00, 0x00, 0xE7, 0x00, 0x00,
    0xCE, 0x32, 0x00, 0x00, 0x32, 0x00, 0x00, 0x00, 0x00, 0xCE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32,
    0x00, 0x00, 0x32, 0x00, 0x32, 0x00, 0x00, 0x32, 0xE7, 0x00, 0x00, 0x19, 0x00, 0x00, 0x19, 0x00,
    0x32, 0xE7, 0x00, 0x32, 0xCE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0xCE, 0x00, 0x32,
    0x00, 0x00, 0xE7, 0x32, 0x00, 0xE7, 0x32, 0x00, 0x19, 0x00, 0x00, 0x19, 0xE7, 0x00, 0xE7, 0x19,
    0x00, 0xE7, 0x19, 0x00, 0x19, 0xE7, 0x00, 0x19, 0xCE, 0x00, 0xE7, 0x00, 0x00, 0xE7, 0x00, 0x00,
    0x19, 0xCE, 0x00, 0x19, 0x00, 0x00, 0xCE, 0x32, 0x00, 0xCE, 0x32, 0x00, 0x00, 0x00, 0x00, 0x00,
    0xE7, 0x00, 0xCE, 0x19, 0x00, 0xCE, 0x19, 0x00, 0x00, 0xE7, 0x00, 0x00, 0xCE, 0x00, 0xCE, 0x00,
    0x00, 0xCE, 0x00, 0x00, 0x00, 0xCE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x32, 0x00, 0xCE,
    0x32, 0x00, 0xCE, 0x00, 0x00, 0x00, 0xE7, 0x00, 0x00, 0x19, 0x00, 0xCE, 0x19, 0x00, 0xCE, 0xE7,
    0x00, 0x00, 0xCE, 0x00, 0x00, 0x00, 0x00, 0xCE, 0x00, 0x00, 0xCE, 0xCE, 0x00, 0x19, 0x00, 0x00,
    0x19, 0x32, 0x00, 0xE7, 0x32, 0x00, 0xE7, 0x00, 0x00, 0x19, 0xE7, 0x00, 0x19, 0x19, 0x00, 0xE7,
    0x19, 0x00, 0xE7, 0xE7, 0x00, 0x19, 0xCE, 0x00, 0x19, 0x00, 0x00, 0xE7, 0x00, 0x00, 0xE7, 0xCE,
    0x00, 0x32, 0x00, 0x00, 0x32, 0x32, 0x00, 0x00, 0x32, 0x00, 0x00, 0x00, 0x00, 0x32, 0xE7, 0x00,
    0x32, 0x19, 0x00, 0x00, 0x19, 0x00, 0x00, 0xE7, 0x00, 0x32, 0xCE, 0x00, 0x32, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0xCE,
};

struct Template {
    float v[8][3];
    int count;
    float radius; // the batch's sphere radius per unit scale: twice the largest corner
};

// JPAResource::initBatchInfo: centre offset (scale centre x + 3 y) * 0xC,
// base plane type * 0x6C, cross shapes add the four vertices at 72.
Template makeTemplate(int centreX, int centreY, int planeType, bool cross) {
    Template t{};
    const auto* pos = reinterpret_cast<const std::int8_t*>(jpa_pos) + (centreX + 3 * centreY) * 0xC + planeType * 0x6C;
    t.count = cross ? 8 : 4;
    float largest = 0.0f;
    for (int i = 0; i < t.count; i++) {
        const int index = i < 4 ? i : 72 + (i - 4);
        for (int k = 0; k < 3; k++) {
            t.v[i][k] = pos[index * 3 + k];
        }
        largest = std::fmax(largest, std::sqrt(t.v[i][0] * t.v[i][0] + t.v[i][1] * t.v[i][1] + t.v[i][2] * t.v[i][2]));
    }
    t.radius = 2.0f * largest;
    return t;
}

void mul(const Mtx a, const Mtx b, Mtx out) {
    Mtx r;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (j == 3 ? a[i][3] : 0.0f);
        }
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 4; j++) {
            out[i][j] = r[i][j];
        }
    }
}

void apply(const Mtx m, const float v[3], float out[3]) {
    for (int i = 0; i < 3; i++) {
        out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2] + m[i][3];
    }
}

void applySR(const Mtx m, const float v[3], float out[3]) {
    for (int i = 0; i < 3; i++) {
        out[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
    }
}

void normalize(float v[3]) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    for (int i = 0; i < 3; i++) {
        v[i] /= length;
    }
}

void cross3(const float a[3], const float b[3], float out[3]) {
    const float r[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    for (int i = 0; i < 3; i++) {
        out[i] = r[i];
    }
}

// A rigid camera (rotation + translation), as the view matrices are.
void makeCamera(std::mt19937& rng, Mtx cam) {
    std::uniform_real_distribution<float> angle(-3.14159f, 3.14159f), shift(-500.0f, 500.0f);
    const float a = angle(rng), b = angle(rng), c = angle(rng);
    const float ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cc = std::cos(c), sc = std::sin(c);
    const float rx[3][3] = {{1, 0, 0}, {0, ca, -sa}, {0, sa, ca}};
    const float ry[3][3] = {{cb, 0, sb}, {0, 1, 0}, {-sb, 0, cb}};
    const float rz[3][3] = {{cc, -sc, 0}, {sc, cc, 0}, {0, 0, 1}};
    float t[3][3], r[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            t[i][j] = ry[i][0] * rz[0][j] + ry[i][1] * rz[1][j] + ry[i][2] * rz[2][j];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[i][j] = rx[i][0] * t[0][j] + rx[i][1] * t[1][j] + rx[i][2] * t[2][j];
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            cam[i][j] = r[i][j];
        }
        cam[i][3] = shift(rng);
    }
}

// C_MTXLightPerspective(fovY, aspect, 0.5, -0.5, 0.5, 0.5) (JPADrawInfo).
void makePerspective(float fovY, float aspect, Mtx prj) {
    const float cot = 1.0f / std::tan(fovY * 0.5f * 3.14159265f / 180.0f);
    const float m[3][4] = {{cot / aspect * 0.5f, 0.0f, -0.5f, 0.0f}, {0.0f, cot * -0.5f, -0.5f, 0.0f}, {0.0f, 0.0f, -1.0f, 0.0f}};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            prj[i][j] = m[i][j];
}

// C_MTXLightOrtho(0, 448, 0, 608, 0.5, 0.5, 0.5, 0.5) (the 2D groups).
void makeOrtho(Mtx prj) {
    const float t = 0.0f, b = 448.0f, l = 0.0f, r = 608.0f;
    const float m[3][4] = {{2.0f / (r - l) * 0.5f, 0.0f, 0.0f, -(r + l) / (r - l) * 0.5f + 0.5f},
                           {0.0f, 2.0f / (t - b) * 0.5f, 0.0f, -(t + b) / (t - b) * 0.5f + 0.5f},
                           {0.0f, 0.0f, 0.0f, 1.0f}};
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            prj[i][j] = m[i][j];
}

struct Particle {
    float corners[8][3]; // view space
    int count;
    float centre[3];     // view space
    float radius;
};

// The view-space position matrix of the original draw functions
// (JPABaseShape.cpp) for one random particle of shape `kind`.
Particle makeParticle(std::mt19937& rng, const Mtx cam, int kind, const float world[3]) {
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f), scale(0.01f, 3.0f), base(0.2f, 4.0f);
    std::uniform_int_distribution<int> centre(0, 2), plane(0, 2), rotType(0, 3);
    const float globalX = base(rng), globalY = base(rng);
    const float ptclX = scale(rng) * (unit(rng) < -0.8f ? -1.0f : 1.0f), ptclY = scale(rng);
    const float sx = globalX * ptclX, sy = globalY * ptclY;
    const float angle = unit(rng) * 3.14159f, sinR = std::sin(angle), cosR = std::cos(angle);
    Mtx pos{};
    bool cross = false;
    int planeType = 0;
    float p[3];
    apply(cam, world, p);
    switch (kind) {
    case 0: // JPADrawBillboard
        pos[0][0] = sx; pos[0][3] = p[0];
        pos[1][1] = sy; pos[1][3] = p[1];
        pos[2][2] = 1.0f; pos[2][3] = p[2];
        break;
    case 1: // JPADrawRotBillboard
        pos[0][0] = cosR * sx; pos[0][1] = -sinR * sy; pos[0][3] = p[0];
        pos[1][0] = sinR * sx; pos[1][1] = cosR * sy; pos[1][3] = p[1];
        pos[2][2] = 1.0f; pos[2][3] = p[2];
        break;
    case 2: // JPADrawYBillboard (mYBBCamMtx from the camera's y axis)
    case 3: { // JPADrawRotYBillboard
        float v[3] = {0.0f, cam[1][1], cam[2][1]};
        normalize(v);
        const float y11 = v[1], y12 = -v[2], y21 = v[2], y22 = v[1];
        if (kind == 2) {
            pos[0][0] = sx; pos[0][3] = p[0];
            pos[1][1] = y11 * sy; pos[1][2] = y12; pos[1][3] = p[1];
            pos[2][1] = y21 * sy; pos[2][2] = y22; pos[2][3] = p[2];
        } else {
            pos[0][0] = cosR * sx; pos[0][1] = -sinR * sy; pos[0][3] = p[0];
            pos[1][0] = sinR * sx * y11; pos[1][1] = cosR * sy * y11; pos[1][2] = -y21; pos[1][3] = p[1];
            pos[2][0] = sinR * sx * y21; pos[2][1] = cosR * sy * y21; pos[2][2] = y11; pos[2][3] = p[2];
        }
        break;
    }
    case 4: // JPADrawDirection / JPADrawRotDirection, any plane type, cross or not
    case 5: {
        planeType = plane(rng);
        cross = unit(rng) > 0.0f;
        float axisY[3] = {unit(rng), unit(rng), unit(rng)}, baseAxis[3] = {unit(rng), unit(rng), unit(rng)}, axisZ[3];
        normalize(axisY);
        cross3(baseAxis, axisY, axisZ);
        normalize(axisZ);
        cross3(axisY, axisZ, baseAxis);
        normalize(baseAxis);
        Mtx frame = {{baseAxis[0], axisY[0], axisZ[0], world[0]},
                     {baseAxis[1], axisY[1], axisZ[1], world[1]},
                     {baseAxis[2], axisY[2], axisZ[2], world[2]}};
        Mtx local = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
        if (kind == 5) { // rotTypeY/X/Z/XYZ
            const int r = rotType(rng);
            const float s = sinR, c = cosR;
            if (r == 0) {
                const Mtx m = {{c, 0, -s, 0}, {0, 1, 0, 0}, {s, 0, c, 0}};
                std::copy(&m[0][0], &m[0][0] + 12, &local[0][0]);
            } else if (r == 1) {
                const Mtx m = {{1, 0, 0, 0}, {0, c, -s, 0}, {0, s, c, 0}};
                std::copy(&m[0][0], &m[0][0] + 12, &local[0][0]);
            } else if (r == 2) {
                const Mtx m = {{c, -s, 0, 0}, {s, c, 0, 0}, {0, 0, 1, 0}};
                std::copy(&m[0][0], &m[0][0] + 12, &local[0][0]);
            } else {
                float f31 = 0.33333298563957214f * (1.0f - c), f30 = 0.57735f * s;
                const float f29 = f31 + f30;
                f30 = f31 - f30;
                f31 += c;
                const Mtx m = {{f31, f30, f29, 0}, {f29, f31, f30, 0}, {f30, f29, f31, 0}};
                std::copy(&m[0][0], &m[0][0] + 12, &local[0][0]);
            }
        }
        // basePlaneTypeXY / XZ / X on the local matrix
        const int pt = cross ? 2 : planeType;
        for (int i = 0; i < 3; i++) {
            local[i][0] *= sx;
            if (pt == 0) {
                local[i][1] *= sy;
            } else if (pt == 1) {
                local[i][2] *= sy;
            } else {
                local[i][1] *= sy;
                local[i][2] *= sx;
            }
        }
        mul(frame, local, pos);
        mul(cam, pos, pos);
        break;
    }
    case 6: { // JPADrawRotation (rotation about the world axes, plane types)
        planeType = plane(rng);
        cross = unit(rng) > 0.0f;
        Mtx local = {{cosR, -sinR, 0, 0}, {sinR, cosR, 0, 0}, {0, 0, 1, 0}};
        const int pt = cross ? 2 : planeType;
        for (int i = 0; i < 3; i++) {
            local[i][0] *= sx;
            if (pt == 0) {
                local[i][1] *= sy;
            } else if (pt == 1) {
                local[i][2] *= sy;
            } else {
                local[i][1] *= sy;
                local[i][2] *= sx;
            }
        }
        local[0][3] = world[0];
        local[1][3] = world[1];
        local[2][3] = world[2];
        mul(cam, local, pos);
        break;
    }
    default: { // JPADrawDBillboard
        float d[3] = {unit(rng), unit(rng), unit(rng)}, axis[3] = {cam[2][0], cam[2][1], cam[2][2]};
        cross3(d, axis, d);
        normalize(d);
        applySR(cam, d, d);
        pos[0][0] = d[0] * sx; pos[0][1] = -d[1] * sy; pos[0][3] = p[0];
        pos[1][0] = d[1] * sx; pos[1][1] = d[0] * sy; pos[1][3] = p[1];
        pos[2][2] = 1.0f; pos[2][3] = p[2];
        break;
    }
    }
    // Direction and rotation shapes read the plane type (types 3 and 7);
    // the others the XY templates. Any of the nine scale centres.
    const Template t = makeTemplate(centre(rng), centre(rng), (kind >= 4 && !cross) ? (planeType == 1 ? 1 : 0) : 0, cross);
    Particle out{};
    out.count = t.count;
    for (int i = 0; i < t.count; i++) {
        apply(pos, t.v[i], out.corners[i]);
    }
    for (int i = 0; i < 3; i++) {
        out.centre[i] = p[i];
    }
    // The batch's radius: twice the largest template corner times the
    // larger of |global * particle| scale (JPAResource.cpp, offScreen).
    out.radius = t.radius * std::fmax(std::fabs(globalX * ptclX), std::fabs(globalY * ptclY));
    return out;
}

void project(const Mtx prj, const float v[3], float& s, float& t, float& q) {
    const float sq = prj[0][0] * v[0] + prj[0][1] * v[1] + prj[0][2] * v[2] + prj[0][3];
    const float tq = prj[1][0] * v[0] + prj[1][1] * v[1] + prj[1][2] * v[2] + prj[1][3];
    q = prj[2][0] * v[0] + prj[2][1] * v[1] + prj[2][2] * v[2] + prj[2][3];
    s = sq / q;
    t = tq / q;
}

// The loops the header's versions replaced: every plane in turn, both
// quotients of each end, and a search that knows every footprint beforehand.
bool referenceOutside(const jpa_native::CullPlanes& planes, const float centre[3], float radius) {
    for (const auto& plane : planes.plane) {
        if (plane[0] * centre[0] + plane[1] * centre[1] + plane[2] * centre[2] + plane[3] < -radius) {
            return true;
        }
    }
    return false;
}

bool referenceRect(const Mtx prj, const float centre[3], float radius, Rect& out) {
    float n[3], spread[3];
    for (int row = 0; row < 3; row++) {
        n[row] = prj[row][0] * centre[0] + prj[row][1] * centre[1] + prj[row][2] * centre[2] + prj[row][3];
        spread[row] = radius * std::sqrt(prj[row][0] * prj[row][0] + prj[row][1] * prj[row][1] + prj[row][2] * prj[row][2]);
    }
    const float qLow = n[2] - spread[2], qHigh = n[2] + spread[2];
    if (!(qLow > 1.0e-4f * (qHigh > 1.0f ? qHigh : 1.0f))) {
        return false;
    }
    float low[2], high[2];
    for (int axis = 0; axis < 2; axis++) {
        const float nLow = n[axis] - spread[axis], nHigh = n[axis] + spread[axis];
        const float a = nLow / qLow, b = nLow / qHigh, c = nHigh / qLow, d = nHigh / qHigh;
        low[axis] = a < b ? a : b;
        high[axis] = c > d ? c : d;
    }
    out = {low[0], low[1], high[0], high[1]};
    return true;
}

template <class Compatible>
unsigned referenceRun(jpa_native::RunCandidate* c, unsigned count, unsigned head, unsigned window, unsigned limit,
                      unsigned* members, Compatible compatible) {
    constexpr unsigned pendingLimit = 16;
    Rect pending[pendingLimit];
    unsigned pendingCount = 0, found = 1;
    members[0] = head;
    for (unsigned j = head + 1; j < count && j <= head + window && found < limit; j++) {
        jpa_native::RunCandidate& t = c[j];
        if (t.done || t.draws == jpa_native::RunCandidate::nothing) {
            continue;
        }
        if (t.draws == jpa_native::RunCandidate::runnable && compatible(head, j)) {
            bool meets = pendingCount != 0 && t.barrier;
            for (unsigned k = 0; k < pendingCount && !meets; k++) {
                meets = jpa_native::rectsMeet(t.rect, pending[k]);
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
            jpa_native::rectAdd(pending[pendingLimit - 1], t.rect);
        }
    }
    return found;
}

// The corner test of the draw: outside when every corner is beyond one side.
unsigned cornerSides(const Mtx m, const float p[3]) {
    const float q = m[2][0] * p[0] + m[2][1] * p[1] + m[2][2] * p[2] + m[2][3];
    const float sq = m[0][0] * p[0] + m[0][1] * p[1] + m[0][2] * p[2] + m[0][3];
    const float tq = m[1][0] * p[0] + m[1][1] * p[1] + m[1][2] * p[2] + m[1][3];
    return (q <= 0.0f ? 1u : 0u) | (sq < 0.0f ? 2u : 0u) | (sq > q ? 4u : 0u) | (tq < 0.0f ? 8u : 0u) | (tq > q ? 16u : 0u);
}

void testShapes() {
    std::mt19937 rng(1234);
    std::uniform_real_distribution<float> world(-2000.0f, 2000.0f);
    unsigned outside = 0, rects = 0, inside = 0, grazing = 0, flat = 0;
    for (int trial = 0; trial < 200000; trial++) {
        Mtx cam, prj;
        makeCamera(rng, cam);
        if (trial % 5 == 0) {
            makeOrtho(prj);
        } else {
            makePerspective(20.0f + float(trial % 60), 1.6667f, prj);
        }
        const float w[3] = {world(rng), world(rng), world(rng)};
        const Particle p = makeParticle(rng, cam, trial % 8, w);
        for (int i = 0; i < p.count; i++) {
            const float dx = p.corners[i][0] - p.centre[0], dy = p.corners[i][1] - p.centre[1], dz = p.corners[i][2] - p.centre[2];
            const float distance = std::sqrt(dx * dx + dy * dy + dz * dz);
            CHECK(distance <= p.radius * 1.0001f + 1e-4f, "shape %d corner %d at %g outside radius %g", trial % 8, i, distance, p.radius);
        }
        jpa_native::CullPlanes planes;
        jpa_native::makeCullPlanes(prj, planes);
        jpa_native::RowLengths rows;
        jpa_native::makeRowLengths(prj, rows);
        const jpa_native::Side side = jpa_native::sphereSide(planes, p.centre, p.radius);
        CHECK((side == jpa_native::Side::outside) == referenceOutside(planes, p.centre, p.radius),
              "shape %d: outside differs from the plane loop", trial % 8);
        flat += trial % 5 == 0 && side == jpa_native::Side::inside;
        // The same place with the largest sphere that is still judged inside:
        // the points where it comes nearest to each side pass the corner test
        // too, so the margin covers what the products lose.
        float scale = 1.0f;
        if (side != jpa_native::Side::outside) {
            float low = 0.0f, high = 4.0f;
            if (jpa_native::sphereSide(planes, p.centre, 0.0f) == jpa_native::Side::inside) {
                for (int step = 0; step < 24; step++) {
                    const float middle = 0.5f * (low + high);
                    (jpa_native::sphereSide(planes, p.centre, p.radius * middle) == jpa_native::Side::inside ? low : high) = middle;
                }
                scale = low;
                grazing++;
            }
        }
        for (const float factor : {1.0f, scale}) {
            if (jpa_native::sphereSide(planes, p.centre, p.radius * factor) != jpa_native::Side::inside) {
                continue;
            }
            inside++;
            for (int i = 0; i < p.count; i++) {
                const float corner[3] = {p.centre[0] + factor * (p.corners[i][0] - p.centre[0]),
                                         p.centre[1] + factor * (p.corners[i][1] - p.centre[1]),
                                         p.centre[2] + factor * (p.corners[i][2] - p.centre[2])};
                CHECK(cornerSides(prj, corner) == 0, "shape %d corner %d beyond side %x, sphere inside", trial % 8, i,
                      cornerSides(prj, corner));
            }
            for (const auto& plane : planes.plane) {
                const float reach = p.radius * factor;
                const float point[3] = {p.centre[0] - reach * plane[0], p.centre[1] - reach * plane[1], p.centre[2] - reach * plane[2]};
                CHECK(cornerSides(prj, point) == 0, "shape %d: a point of a sphere of radius %g inside is beyond side %x", trial % 8,
                      reach, cornerSides(prj, point));
            }
        }
        Rect rect, reference;
        const bool known = jpa_native::sphereRect(prj, rows, p.centre, p.radius, rect);
        CHECK(known == referenceRect(prj, p.centre, p.radius, reference) &&
                  (!known || (rect.s0 == reference.s0 && rect.t0 == reference.t0 && rect.s1 == reference.s1 && rect.t1 == reference.t1)),
              "shape %d: the footprint differs from the four quotients", trial % 8);
        if (side == jpa_native::Side::outside) {
            outside++;
            bool one = false;
            for (const auto& plane : planes.plane) {
                bool all = true;
                for (int i = 0; i < p.count && all; i++) {
                    all = plane[0] * p.corners[i][0] + plane[1] * p.corners[i][1] + plane[2] * p.corners[i][2] + plane[3] < 0.0f;
                }
                one = one || all;
            }
            CHECK(one, "shape %d culled with a corner inside every side", trial % 8);
            continue;
        }
        if (known) {
            rects++;
            for (int i = 0; i < p.count; i++) {
                float s, t, q;
                project(prj, p.corners[i], s, t, q);
                CHECK(q > 0.0f, "corner behind the eye inside a footprint");
                const float slack = 1e-4f * (1.0f + std::fabs(s) + std::fabs(t));
                CHECK(s >= rect.s0 - slack && s <= rect.s1 + slack && t >= rect.t0 - slack && t <= rect.t1 + slack,
                      "shape %d corner %d at %g,%g outside footprint %g..%g, %g..%g", trial % 8, i, s, t, rect.s0, rect.s1,
                      rect.t0, rect.t1);
            }
        }
    }
    CHECK(outside > 1000 && rects > 1000 && inside > 1000 && grazing > 1000 && flat > 20,
          "too few cases: outside %u footprints %u inside %u grazing %u inside a 2D group %u", outside, rects, inside, grazing, flat);
    std::printf("shapes: %u culled, %u footprints checked, %u inside (%u at the margin, %u whole in 2D groups)\n", outside,
                rects, inside, grazing, flat);
}

// --- End to end: list order against the run order --------------------------

constexpr int kWidth = 400, kHeight = 240;

struct Emitter {
    int resource;
    std::vector<Particle> particles;
    float colour[3];
    float alpha;
};

// Pixel centres inside a triangle (both windings), blended "over": the
// result depends on the order of the draws that cover a pixel.
void drawTriangle(std::vector<float>& image, const float a[2], const float b[2], const float c[2], const Emitter& e) {
    const float area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    if (area == 0.0f) {
        return;
    }
    const int x0 = std::max(0, int(std::floor(std::fmin(a[0], std::fmin(b[0], c[0])))));
    const int x1 = std::min(kWidth - 1, int(std::ceil(std::fmax(a[0], std::fmax(b[0], c[0])))));
    const int y0 = std::max(0, int(std::floor(std::fmin(a[1], std::fmin(b[1], c[1])))));
    const int y1 = std::min(kHeight - 1, int(std::ceil(std::fmax(a[1], std::fmax(b[1], c[1])))));
    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            const float px = x + 0.5f, py = y + 0.5f;
            const float w0 = (b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0]);
            const float w1 = (c[0] - b[0]) * (py - b[1]) - (c[1] - b[1]) * (px - b[0]);
            const float w2 = (a[0] - c[0]) * (py - c[1]) - (a[1] - c[1]) * (px - c[0]);
            const bool inside = area > 0.0f ? (w0 >= 0 && w1 >= 0 && w2 >= 0) : (w0 <= 0 && w1 <= 0 && w2 <= 0);
            if (inside) {
                float* pixel = &image[(y * kWidth + x) * 3];
                for (int k = 0; k < 3; k++) {
                    pixel[k] = e.alpha * e.colour[k] + (1.0f - e.alpha) * pixel[k];
                }
            }
        }
    }
}

void drawEmitter(std::vector<float>& image, const Mtx prj, const Emitter& e) {
    for (const Particle& p : e.particles) {
        float screen[8][2];
        bool front = true;
        for (int i = 0; i < p.count; i++) {
            float s, t, q;
            project(prj, p.corners[i], s, t, q);
            front = front && q > 1e-3f;
            screen[i][0] = s * kWidth;
            screen[i][1] = t * kHeight;
        }
        if (!front) {
            continue; // a barrier in the search: never reordered, same in both orders
        }
        for (int first = 0; first < p.count; first += 4) {
            drawTriangle(image, screen[first], screen[first + 1], screen[first + 2], e);
            drawTriangle(image, screen[first], screen[first + 2], screen[first + 3], e);
        }
    }
}

void testRunOrder() {
    std::mt19937 rng(99);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    unsigned merged = 0, runs = 0, scenes = 0, culledEmitters = 0, measured = 0, known = 0;
    for (int scene = 0; scene < 400; scene++) {
        Mtx cam = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}, prj;
        makePerspective(60.0f, 1.6667f, prj);
        const int count = 4 + int(unit(rng) * 40);
        const int resources = 1 + int(unit(rng) * 4);
        std::vector<Emitter> emitters(count);
        for (Emitter& e : emitters) {
            e.resource = int(unit(rng) * resources);
            // Emitters cluster around a spot (torches), some off screen,
            // some close to the eye.
            const float cx = (unit(rng) - 0.5f) * 3000.0f, cy = (unit(rng) - 0.5f) * 1500.0f;
            const float cz = -(unit(rng) < 0.05f ? 30.0f + unit(rng) * 50.0f : 300.0f + unit(rng) * 3000.0f);
            const int particles = 1 + int(unit(rng) * 8);
            for (int k = 0; k < particles; k++) {
                const float w[3] = {cx + (unit(rng) - 0.5f) * 120.0f, cy + (unit(rng) - 0.5f) * 120.0f, cz + (unit(rng) - 0.5f) * 60.0f};
                e.particles.push_back(makeParticle(rng, cam, int(unit(rng) * 8), w));
            }
            for (float& c : e.colour) {
                c = unit(rng);
            }
            e.alpha = 0.25f + 0.5f * unit(rng);
        }
        // The survey (JPAResource.cpp, native_survey) and the draw loop. The
        // reference search has every footprint; the game's asks for them.
        jpa_native::CullPlanes planes;
        jpa_native::makeCullPlanes(prj, planes);
        jpa_native::RowLengths rows;
        jpa_native::makeRowLengths(prj, rows);
        std::vector<jpa_native::RunCandidate> full(count), candidates(count);
        for (int i = 0; i < count; i++) {
            jpa_native::RunCandidate& c = full[i];
            c = {jpa_native::RunCandidate::nothing, false, false, jpa_native::emptyRect()};
            for (const Particle& p : emitters[i].particles) {
                if (jpa_native::sphereSide(planes, p.centre, p.radius) == jpa_native::Side::outside) {
                    continue;
                }
                c.draws = jpa_native::RunCandidate::runnable;
                Rect r;
                if (!c.barrier && jpa_native::sphereRect(prj, rows, p.centre, p.radius, r)) {
                    jpa_native::rectAdd(c.rect, r);
                } else {
                    c.barrier = true;
                }
            }
            // Some emitters draw at their place only (callbacks, stripes).
            if (c.draws == jpa_native::RunCandidate::runnable && unit(rng) < 0.1f) {
                c.draws = jpa_native::RunCandidate::own;
                c.barrier = c.barrier || unit(rng) < 0.5f;
            }
            // Unmeasured: a barrier the search must not believe.
            candidates[i] = {c.draws, true, false, {-9.0f, -9.0f, 9.0f, 9.0f}};
        }
        std::vector<bool> asked(count);
        std::vector<int> order;
        for (int i = 0; i < count; i++) {
            if (candidates[i].done) {
                continue;
            }
            candidates[i].done = true;
            if (candidates[i].draws == jpa_native::RunCandidate::nothing) {
                culledEmitters++;
                continue;
            }
            if (candidates[i].draws == jpa_native::RunCandidate::own) {
                order.push_back(i);
                continue;
            }
            unsigned members[32], expected[32];
            const auto compatible = [&](unsigned a, unsigned b) { return emitters[a].resource == emitters[b].resource; };
            // Small windows and limits too: both ends of the search.
            const unsigned window = scene % 3 == 0 ? 5 : 64, limit = scene % 5 == 0 ? 3 : 32;
            for (int k = 0; k < count; k++) {
                full[k].done = candidates[k].done;
            }
            const unsigned wanted = referenceRun(full.data(), unsigned(count), unsigned(i), window, limit, expected, compatible);
            const unsigned found = jpa_native::gatherRun(candidates.data(), unsigned(count), unsigned(i), window, limit, members,
                compatible, [&](unsigned j) {
                    candidates[j].barrier = full[j].barrier;
                    candidates[j].rect = full[j].rect;
                    asked[j] = true;
                });
            CHECK(found == wanted && std::equal(members, members + found, expected),
                  "scene %d emitter %d: the lazy search took %u, the full one %u", scene, i, found, wanted);
            for (unsigned k = 0; k < found; k++) {
                order.push_back(int(members[k]));
            }
            if (found > 1) {
                runs++;
                merged += found - 1;
            }
        }
        for (int i = 0; i < count; i++) {
            known += full[i].draws != jpa_native::RunCandidate::nothing;
            measured += asked[i];
        }
        std::vector<float> listImage(kWidth * kHeight * 3, 0.25f), runImage(kWidth * kHeight * 3, 0.25f);
        for (int i = 0; i < count; i++) {
            drawEmitter(listImage, prj, emitters[i]);
        }
        for (int i : order) {
            drawEmitter(runImage, prj, emitters[i]);
        }
        unsigned differing = 0;
        for (size_t k = 0; k < listImage.size(); k++) {
            differing += listImage[k] != runImage[k];
        }
        CHECK(differing == 0, "scene %d: %u values differ between list order and run order", scene, differing);
        scenes++;
    }
    CHECK(merged > 200, "the search merged only %u emitters", merged);
    CHECK(culledEmitters > 50, "only %u emitters left out", culledEmitters);
    CHECK(measured > 100 && measured < known, "%u of %u footprints measured", measured, known);
    std::printf("run order: %u scenes identical, %u runs carried %u extra emitters, %u emitters left out, %u of %u footprints measured\n",
                scenes, runs, merged, culledEmitters, measured, known);
}

void testTemplates() {
    unsigned planes[3] = {};
    for (int centre = 0; centre < 9; centre++) {
        for (int type = 0; type < 3; type++) {
            const Template t = makeTemplate(centre % 3, centre / 3, type == 2 ? 0 : type, type == 2);
            for (int first = 0; first < t.count; first += 4) {
                int zero = 0, axis = -1;
                for (int k = 0; k < 3; k++) {
                    if (t.v[first][k] == 0.0f && t.v[first + 1][k] == 0.0f && t.v[first + 2][k] == 0.0f && t.v[first + 3][k] == 0.0f) {
                        zero++;
                        axis = k;
                    }
                }
                CHECK(zero == 1, "template centre %d type %d quad %d is flat on %d axes", centre, type, first / 4, zero);
                planes[axis < 0 ? 0 : axis]++;
            }
        }
    }
    CHECK(planes[0] == 9 && planes[1] == 9 && planes[2] == 18, "quads per flat axis %u %u %u", planes[0], planes[1], planes[2]);
}

void testRects() {
    const Rect a = {0.1f, 0.1f, 0.2f, 0.2f}, b = {0.25f, 0.1f, 0.3f, 0.2f}, c = {0.21f, 0.1f, 0.3f, 0.2f};
    CHECK(!jpa_native::rectsMeet(a, b), "disjoint rectangles meet");
    CHECK(jpa_native::rectsMeet(a, c), "rectangles within the margin do not meet");
    CHECK(jpa_native::rectsMeet(c, a), "rectsMeet is not symmetric");
    CHECK(!jpa_native::rectsMeet(a, jpa_native::emptyRect()), "an empty rectangle meets");
}

void testPictureShare() {
    std::mt19937 rng(17);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    unsigned whole = 0, clipped = 0, none = 0;
    for (int trial = 0; trial < 1500; trial++) {
        // The console's picture is turned: x and y change places in it too.
        Mtx prj;
        makePerspective(60.0f, 1.6667f, prj);
        float x[4], y[4], w[4];
        for (int i = 0; i < 4; i++) {
            x[i] = 2.0f * prj[1][i] - prj[2][i];
            y[i] = 2.0f * prj[0][i] - prj[2][i];
            w[i] = prj[2][i];
        }
        const float depth = -200.0f - 100.0f * unit(rng), reach = trial % 3 == 0 ? 500.0f : 60.0f;
        const float centre[3] = {320.0f * unit(rng), 200.0f * unit(rng), depth};
        const float a[3] = {reach * unit(rng), reach * unit(rng), 40.0f * unit(rng)};
        const float b[3] = {reach * unit(rng), reach * unit(rng), 40.0f * unit(rng)};
        float corners[4][3], q[4], px[4], py[4];
        bool front = true;
        for (int k = 0; k < 4; k++) {
            const float u = k == 1 || k == 2 ? 1.0f : -1.0f, v = k >= 2 ? 1.0f : -1.0f;
            for (int i = 0; i < 3; i++) {
                corners[k][i] = centre[i] + u * a[i] + v * b[i];
            }
            const auto row = [&](const float* r) { return r[0] * corners[k][0] + r[1] * corners[k][1] + r[2] * corners[k][2] + r[3]; };
            q[k] = row(w);
            px[k] = row(x) / q[k];
            py[k] = row(y) / q[k];
            front = front && q[k] > 1.0f;
        }
        if (!front) {
            continue;
        }
        constexpr int grid = 200;
        unsigned in = 0;
        for (int j = 0; j < grid; j++) {
            for (int i = 0; i < grid; i++) {
                const float cx = (2 * i + 1) / float(grid) - 1.0f, cy = (2 * j + 1) / float(grid) - 1.0f;
                int left = 0, right = 0;
                for (int k = 0; k < 4; k++) {
                    const int n = (k + 1) & 3;
                    const float side = (px[n] - px[k]) * (cy - py[k]) - (py[n] - py[k]) * (cx - px[k]);
                    left += side >= 0.0f;
                    right += side <= 0.0f;
                }
                in += left == 4 || right == 4;
            }
        }
        float all;
        const float share = jpa_native::pictureShare(x, y, w, corners, 4, all), counted = in / float(grid * grid);
        CHECK(std::fabs(share - counted) < 0.02f, "trial %d covers %g of the picture, counted %g", trial, share, counted);
        CHECK(share <= all + 1.0e-4f, "trial %d covers %g of the picture, %g without its edges", trial, share, all);
        (share == 0.0f ? none : share < all * 0.999f ? clipped : whole)++;
    }
    CHECK(whole > 100 && clipped > 100 && none > 20, "quads whole %u, clipped %u, outside %u", whole, clipped, none);
    std::printf("picture shares: %u whole, %u clipped, %u outside\n", whole, clipped, none);
}

void testTwinRule() {
    std::mt19937 rng(23);
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    Mtx prj;
    makePerspective(60.0f, 1.6667f, prj);
    float x[4], y[4], w[4]; // turned, as on the console, and moved to one side as for one eye
    for (int i = 0; i < 4; i++) {
        x[i] = 2.0f * prj[1][i] - prj[2][i];
        y[i] = 2.0f * prj[0][i] - 1.06f * prj[2][i];
        w[i] = prj[2][i];
    }
    unsigned whole = 0, clipped = 0, none = 0;
    for (int trial = 0; trial < 60000; trial++) {
        const float centre[3] = {600.0f * unit(rng), 350.0f * unit(rng), trial % 50 ? -300.0f + 299.0f * unit(rng) : 5.0f};
        const float reach = trial % 3 == 0 ? 500.0f : 60.0f;
        const float half[2] = {reach * std::fabs(unit(rng)), reach * std::fabs(unit(rng))};
        float corners[4][3], all;
        for (int k = 0; k < 4; k++) {
            corners[k][0] = centre[0] + (k == 1 || k == 2 ? half[0] : -half[0]);
            corners[k][1] = centre[1] + (k >= 2 ? half[1] : -half[1]);
            corners[k][2] = centre[2];
        }
        const float share = jpa_native::pictureShare(x, y, w, corners, 4, all), told = jpa_native::facingShare(x, y, w, centre, half[0], half[1]);
        CHECK(std::fabs(told - share) < 2.0e-4f, "a facing rectangle covers %g, told %g", share, told);
        (share == 0.0f ? none : share < all * 0.999f ? clipped : whole)++;
    }
    CHECK(whole > 1000 && clipped > 1000 && none > 1000, "facing rectangles whole %u, clipped %u, outside %u", whole, clipped, none);

    for (int trial = 0; trial < 4000; trial++) {
        // Changes over a tenth of a life or more, as the disc's.
        jpa_native::Growth g{0.5f + 0.4f * unit(rng), 0.0f, {1.5f + 1.5f * unit(rng), 1.5f + 1.5f * unit(rng)},
                             {2.0f + 2.0f * unit(rng), 2.0f + 2.0f * unit(rng)}};
        g.fall = g.rise + (0.9f - g.rise) * (0.5f + 0.5f * unit(rng));
        const float part = trial % 4 == 0 ? 1.0f : 0.1f + 0.9f * (0.5f + 0.5f * unit(rng));
        constexpr int fine = 2048;
        std::vector<float> sums(1, 0.0f);
        for (int i = 0; i < fine; i++) {
            const float t = (i + 0.5f) / fine;
            float area = 1.0f;
            for (int k = 0; k < 2; k++) {
                area *= t < g.rise ? g.in[k] + (1.0f - g.in[k]) * t / g.rise : t > g.fall ? 1.0f + (g.out[k] - 1.0f) * (t - g.fall) / (1.0f - g.fall) : 1.0f;
            }
            sums.push_back(sums.back() + area);
        }
        const int width = std::clamp(int(part * fine), 1, fine);
        float most = 0.0f;
        for (int first = 0; first + width <= fine; first++) {
            most = std::max(most, (sums[first + width] - sums[first]) / float(width));
        }
        const float told = jpa_native::fullestGrowth(g, part);
        CHECK(told < most * 1.15f && told > most * 0.85f, "born in %g of a life they grow %g times, told %g", part, most, told);
    }
    const jpa_native::Growth still{0.0f, 1.0f, {1.0f, 1.0f}, {1.0f, 1.0f}};
    CHECK(jpa_native::fullestGrowth(still, 0.3f) == 1.0f, "without an animation %g", jpa_native::fullestGrowth(still, 0.3f));

    using jpa_native::thins;
    CHECK(!thins(11.9f, 15.9f, 15.9f) && thins(12.0f, 0.0f, 1.0f) && !thins(40.0f, 40.0f, 0.99f) && thins(0.0f, 16.0f, 1.0f) &&
              thins(0.0f, 0.0f, 16.0f) && !thins(0.0f, 0.0f, 0.0f), "the limits of the rule");
    for (unsigned r = 0; r < 256; r++) {
        const unsigned joined = jpa_native::joinedReference(r);
        CHECK(joined >= r && joined <= 255 && (r != 0 || joined == 0) && (r == 0 || joined >= jpa_native::joinedReference(r - 1)),
              "the alpha test at %u rises to %u", r, joined);
    }
    std::printf("twins: facing rectangles %u whole, %u clipped, %u outside\n", whole, clipped, none);
}

// A native combiner program as the PICA works it out: bytes between the stages,
// the buffer a stage behind (DMP: what stage i keeps, stage i + 2 reads).
struct Colour {
    float c[4];
};
Colour combine(const dusk::pica::NativeProgram& p, const Colour& primary, const Colour (&texture)[2], const Colour& live) {
    using namespace dusk::pica;
    const auto byte = [](float v) { return std::round(std::clamp(v, 0.0f, 1.0f) * 255.0f) / 255.0f; };
    Colour previous{}, buffer{}, pending{};
    for (unsigned i = 0; i < p.stageCount; i++) {
        const Stage& s = p.stages[i];
        Colour constant;
        for (unsigned k = 0; k < 4; k++) {
            constant.c[k] = s.constantBindings[k] ? live.c[s.constantBindings[k] - 1] : float(s.constant >> (8 * k) & 255) / 255.0f;
        }
        const auto source = [&](Source from) -> const Colour& {
            CHECK(from <= Source::texture1 || from >= Source::constant, "a third image");
            CHECK(from < Source::texture0 || from > Source::texture1 || (p.textureMask >> (unsigned(from) - 1) & 1), "an image without a unit");
            return from == Source::primary ? primary : from == Source::texture0 ? texture[0] : from == Source::texture1 ? texture[1]
                   : from == Source::constant ? constant : from == Source::previous ? previous : buffer;
        };
        const auto work = [&](Combine f, const float (&v)[3]) {
            switch (f) {
            case Combine::replace: return v[0];
            case Combine::modulate: return v[0] * v[1];
            case Combine::add: return v[0] + v[1];
            case Combine::addSigned: return v[0] + v[1] - 0.5f;
            case Combine::interpolate: return v[0] * v[2] + v[1] * (1.0f - v[2]);
            case Combine::multiplyAdd: return v[0] * v[1] + v[2];
            default: CHECK(false, "combiner function %u", unsigned(f)); return 0.0f;
            }
        };
        Colour out;
        for (unsigned k = 0; k < 4; k++) {
            float v[3];
            for (unsigned n = 0; n < 3; n++) {
                const Colour& from = source(k < 3 ? s.rgb[n] : s.alpha[n]);
                const unsigned operand = k < 3 ? unsigned(s.rgbOperand[n]) : unsigned(s.alphaOperand[n]);
                constexpr unsigned rgbChannel[5] = {4, 3, 0, 1, 2}, alphaChannel[4] = {3, 0, 1, 2};
                const unsigned channel = k < 3 ? rgbChannel[operand / 2] : alphaChannel[operand / 2];
                const float value = from.c[channel == 4 ? k : channel];
                v[n] = operand & 1 ? 1.0f - value : value;
            }
            out.c[k] = byte(work(k < 3 ? s.rgbFunction : s.alphaFunction, v));
        }
        buffer = pending;
        for (unsigned k = 0; k < 4; k++) {
            if ((k < 3 ? p.bufferRgbMask : p.bufferAlphaMask) >> i & 1) {
                pending.c[k] = out.c[k];
            }
        }
        previous = out;
    }
    return previous;
}

void testJoinedImages() {
    using namespace dusk::pica;
    std::mt19937 rng(31);
    const auto any = [&rng] { return float(rng() % 256) / 255.0f; };
    unsigned alone = 0, looks = 0;
    float farthest = 0.0f;
    for (int trial = 0; trial < 60000; trial++) {
        // The shapes JPANative.cpp's program() makes of the five colour formulas and of none.
        NativeProgram shape;
        Stage& s = shape.stages[0];
        const bool oneChannel = trial & 1, added = trial & 2;
        const unsigned formula = trial / 4 % 6;
        s.rgbFunction = formula == 1 ? Combine::modulate : formula == 2 || formula == 3 ? Combine::interpolate
                        : formula == 4 ? Combine::multiplyAdd : Combine::replace;
        constexpr Source P = Source::primary, T = Source::texture0, C = Source::constant;
        constexpr std::array<Source, 3> sources[6] = {{T, P, P}, {P, T, P}, {C, P, T}, {P, C, T}, {T, P, C}, {P, P, P}};
        s.rgb = sources[formula];
        if (formula == 3 || formula == 4) {
            s.constantBindings = {1, 2, 3, 0};
        }
        s.alphaFunction = Combine::modulate;
        s.alpha = {P, T, P};
        if (oneChannel) {
            s.alphaOperand[1] = AlphaOperand::red;
        }
        shape.textureMask = 1;
        NativeProgram joined = shape;
        particles::joinImages(joined, oneChannel, added);
        CHECK(joined.stageCount == 3 && joined.textureMask == 3, "%u stages, units %u", joined.stageCount, joined.textureMask);

        const Colour primary{{any(), any(), any(), any()}}, live{{any(), any(), any(), any()}};
        Colour image[2];
        float shows[2], alpha[2];
        for (unsigned n = 0; n < 2; n++) {
            image[n] = {{any(), any(), any(), any()}};
            shows[n] = trial % 5 == 0 && n == trial / 5 % 2 ? 0.0f : image[n].c[3];
            image[n].c[3] = shows[n];
            if (oneChannel) { // such an image has no alpha: the GPU reads one
                image[n] = {{shows[n], shows[n], shows[n], 1.0f}};
            }
            alpha[n] = primary.c[3] * shows[n];
        }
        const Colour got = combine(joined, primary, image, live);
        // The second image's part of the colour, then the shape's own program of that colour.
        const float part = std::clamp(0.5f + shows[1] - shows[0], 0.0f, 1.0f);
        Colour mixed[2]{};
        for (unsigned k = 0; k < 4; k++) {
            mixed[0].c[k] = image[1].c[k] * part + image[0].c[k] * (1.0f - part);
        }
        const Colour wanted = combine(shape, primary, mixed, live);
        const float left = added ? std::min(1.0f, alpha[0] + alpha[1]) : 1.0f - (1.0f - alpha[0]) * (1.0f - alpha[1]);
        for (unsigned k = 0; k < 3; k++) {
            CHECK(std::fabs(got.c[k] - wanted.c[k]) < 3.1f / 255.0f, "formula %u: colour %g, not %g", formula, got.c[k], wanted.c[k]);
            farthest = std::max(farthest, std::fabs(got.c[k] - wanted.c[k]));
        }
        CHECK(std::fabs(got.c[3] - left) < 2.1f / 255.0f, "formula %u added %d: alphas %g and %g join as %g, not %g", formula, added,
              alpha[0], alpha[1], got.c[3], left);
        // Where only one shows, and shows well, it is drawn as it would be by itself.
        for (unsigned n = 0; n < 2; n++) {
            if (shows[n] == 0.0f && shows[1 - n] > 0.51f) {
                const Colour one[2] = {image[1 - n], image[1 - n]};
                const Colour by = combine(shape, primary, one, live);
                for (unsigned k = 0; k < 4; k++) {
                    CHECK(std::fabs(got.c[k] - by.c[k]) < 2.1f / 255.0f, "formula %u: alone %g, joined %g", formula, by.c[k], got.c[k]);
                }
                alone++;
            }
        }
        looks++;
    }
    CHECK(alone > 1000, "one image alone %u times", alone);
    std::printf("two images in one draw: %u pixels, %u of one image alone, at most %.1f of 255 from the formula\n", looks, alone, farthest * 255.0f);
}

void testProjectedCoordinates() {
    // makeParticle's shapes as JPABaseShape::getType names them.
    constexpr unsigned types[8] = {2, 2, 10, 10, 3, 3, 7, 9};
    constexpr int faces[2][3] = {{0, 1, 2}, {0, 2, 3}};
    std::mt19937 rng(20261222);
    std::uniform_real_distribution<float> world(-300.0f, 300.0f), share(0.0f, 1.0f);
    unsigned points = 0, behind = 0, apart[8]{}, quads[8]{};
    float most = 0.0f, facing = 0.0f;
    for (int trial = 0; trial < 200000; trial++) {
        const int kind = trial % 8;
        Mtx cam, prj;
        makeCamera(rng, cam);
        for (int i = 0; i < 3; i++) {
            cam[i][3] = 0.5f * world(rng);
        }
        makePerspective(20.0f + float(trial % 60), 1.6667f, prj);
        const float w[3] = {world(rng), world(rng), world(rng)};
        const Particle p = makeParticle(rng, cam, kind, w);
        for (int first = 0; first < p.count; first += 4) {
            float uv[4][2], q[4], farthest = 0.0f;
            bool whole = true, eye = false;
            for (int i = 0; i < 4; i++) {
                project(prj, p.corners[first + i], uv[i][0], uv[i][1], q[i]);
                // Nearer than this the draw is clipped on the CPU (projected_particle.hpp).
                whole = whole && std::fabs(uv[i][0]) < 32767.0f && std::fabs(uv[i][1]) < 32767.0f;
                eye = eye || q[i] < 0.0f;
            }
            if (!whole) {
                continue;
            }
            quads[kind]++;
            for (int n = 0; n < 8; n++) {
                const int* face = faces[n & 1];
                float b[3] = {share(rng), share(rng), 0.0f};
                if (b[0] + b[1] > 1.0f) {
                    b[0] = 1.0f - b[0];
                    b[1] = 1.0f - b[1];
                }
                b[2] = 1.0f - b[0] - b[1];
                float at[3]{}, onSurface[2]{}, onScreen[2]{}, depth = 0.0f;
                for (int k = 0; k < 3; k++) {
                    const int i = face[k];
                    for (int c = 0; c < 3; c++) {
                        at[c] += b[k] * p.corners[first + i][c];
                    }
                    for (int c = 0; c < 2; c++) {
                        onSurface[c] += b[k] * uv[i][c];
                        onScreen[c] += b[k] * uv[i][c] * q[i];
                    }
                    depth += b[k] * q[i];
                }
                float s, t, qAt;
                project(prj, at, s, t, qAt);
                if (qAt < 1.0f || s < 0.0f || s > 1.0f || t < 0.0f || t > 1.0f) {
                    continue; // no pixel
                }
                points++;
                behind += eye;
                // Pixels of a 400 by 240 picture.
                const auto off = [&](float u, float v) { return std::fmax(400.0f * std::fabs(u - s), 240.0f * std::fabs(v - t)); };
                most = std::fmax(most, off(onScreen[0] / depth, onScreen[1] / depth));
                farthest = std::fmax(farthest, off(onSurface[0], onSurface[1]));
            }
            if (jpa_native::facesEye(types[kind])) {
                facing = std::fmax(facing, farthest);
            } else {
                apart[kind] += farthest > 1.0f;
            }
        }
    }
    CHECK(most < 0.1f, "straight on the screen: %g pixels from S/Q", most);
    CHECK(facing < 0.1f, "a shape that faces the eye: %g pixels from S/Q", facing);
    for (int kind = 0; kind < 8; kind++) {
        CHECK(jpa_native::facesEye(types[kind]) || apart[kind] * 20 > quads[kind], "shape %d: only %u of %u differ on the surface",
              kind, apart[kind], quads[kind]);
    }
    CHECK(points > 20000 && behind > 1000, "too few points: %u, %u of shapes with a corner behind the eye", points, behind);
    std::printf("projected coordinates: %u points (%u beside a corner behind the eye), at most %.1e pixels from S/Q; divided at the corners alone "
                "%.1e on shapes that face the eye, more than one on %u of %u others\n",
                points, behind, most, facing, apart[2] + apart[3] + apart[4] + apart[5] + apart[6],
                quads[2] + quads[3] + quads[4] + quads[5] + quads[6]);
}

void testFaintAlpha() {
    std::mt19937 rng(5);
    std::vector<unsigned> references = {0, 1, 2, 58, 127, 128, 254, 255};
    for (int i = 0; i < 12; i++) {
        references.push_back(rng() % 256);
    }
    unsigned rules = 0, below[3] = {};
    for (unsigned compare0 = 0; compare0 < 8; compare0++) {
        for (unsigned compare1 = 0; compare1 < 8; compare1++) {
            for (unsigned op = 0; op < 4; op++) {
                for (const unsigned reference0 : references) {
                    for (const unsigned reference1 : references) {
                        for (const bool zeroKeeps : {false, true}) {
                            int expected = 255;
                            for (int alpha = 255; alpha >= 0; alpha--) {
                                const bool pass[2] = {
                                    compare0 == 7 || (compare0 != 0 && ((compare0 & 1 && unsigned(alpha) < reference0) ||
                                        (compare0 & 2 && unsigned(alpha) == reference0) || (compare0 & 4 && unsigned(alpha) > reference0))),
                                    compare1 == 7 || (compare1 != 0 && ((compare1 & 1 && unsigned(alpha) < reference1) ||
                                        (compare1 & 2 && unsigned(alpha) == reference1) || (compare1 & 4 && unsigned(alpha) > reference1)))};
                                const bool passes = op == 0 ? pass[0] && pass[1] : op == 1 ? pass[0] || pass[1]
                                                                             : op == 2 ? pass[0] != pass[1] : pass[0] == pass[1];
                                if (passes && !(zeroKeeps && alpha == 0)) {
                                    expected = alpha - 1;
                                }
                            }
                            const int found = jpa_native::faintAlpha(compare0, reference0, op, compare1, reference1, zeroKeeps);
                            CHECK(found == expected, "test %u:%u %u %u:%u zero keeps %d: faint up to %d, not %d", compare0, reference0,
                                  op, compare1, reference1, zeroKeeps, expected, found);
                            rules++;
                            below[found < 0 ? 0 : found == 255 ? 2 : 1]++;
                        }
                    }
                }
            }
        }
    }
    CHECK(below[0] > 100 && below[1] > 100 && below[2] > 100, "rules by kind %u %u %u", below[0], below[1], below[2]);
    std::printf("faint particles: %u alpha rules, %u draw from zero on, %u never\n", rules, below[0], below[2]);
}

} // namespace

int main() {
    testRects();
    testFaintAlpha();
    testPictureShare();
    testTwinRule();
    testJoinedImages();
    testProjectedCoordinates();
    testTemplates();
    testShapes();
    testRunOrder();
    if (failures != 0) {
        std::printf("particle cull test: %d failures\n", failures);
        return 1;
    }
    std::printf("particle cull test: pass\n");
    return 0;
}
