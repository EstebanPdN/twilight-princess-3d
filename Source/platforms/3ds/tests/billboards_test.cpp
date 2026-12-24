// native/billboards.hpp against the original corners of the dark mist
// (d_kankyo_rain.cpp dKyr_evil_draw): centre + camMtx * (+-size, +-size, 0)
// in world space, then the view matrix (drawPass's position transform); and
// of the snow (dKyr_drawSnow), whose first and last corners lean by sp38:
// (size, size - sp38), (-size, size), (-size, -size), (size, -size - sp38);
// and quads with a width of their own and a third axis, as the spores that
// stand upright (kyrDrawSpores; test_repeated_work.py sporedraw draws those).
#include "../native/billboards.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>
using namespace dusk::pica;
using M34 = float[3][4];
static void rotation(M34 m, float yaw, float pitch, float roll, float tx, float ty, float tz) {
    const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
    const float r[3][3] = {{cy * cr + sy * sp * sr, -cy * sr + sy * sp * cr, sy * cp},
                           {cp * sr, cp * cr, -sp},
                           {-sy * cr + cy * sp * sr, sy * sr + cy * sp * cr, cy * cp}};
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) m[i][j] = r[i][j];
    }
    m[0][3] = tx;m[1][3] = ty;m[2][3] = tz;
}
static void multVec(const M34 m, const float v[3], float out[3]) {
    for (int r = 0; r < 3; ++r) out[r] = m[r][0] * v[0] + m[r][1] * v[1] + m[r][2] * v[2] + m[r][3];
}
int main() {
    std::mt19937 random(20261220);
    std::uniform_real_distribution<float> angle(-3.1f, 3.1f), place(-6000.f, 6000.f), half(0.5f, 900.f);
    std::uniform_int_distribution<int> byte(0, 255);
    double worst = 0;
    for (int trial = 0; trial < 200; ++trial) {
        M34 view, cam;
        rotation(view, angle(random), angle(random) * 0.4f, angle(random) * 0.1f, place(random), place(random) * 0.2f, place(random));
        // camMtx: the inverse view rotation turned about Z (no translation in
        // the game; a small one here proves it is carried).
        rotation(cam, angle(random), angle(random) * 0.4f, angle(random), trial % 3 ? 0.f : 3.f, 0.f, trial % 5 ? 0.f : -2.f);
        float axisX[3], axisY[3], axisZ[3], origin[3];
        for (int r = 0; r < 3; ++r) {
            axisX[r] = view[r][0] * cam[0][0] + view[r][1] * cam[1][0] + view[r][2] * cam[2][0];
            axisY[r] = view[r][0] * cam[0][1] + view[r][1] * cam[1][1] + view[r][2] * cam[2][1];
            axisZ[r] = view[r][0] * cam[0][2] + view[r][1] * cam[1][2] + view[r][2] * cam[2][2];
            origin[r] = view[r][0] * cam[0][3] + view[r][1] * cam[1][3] + view[r][2] * cam[2][3] + view[r][3];
        }
        BillboardFrame frame;
        for (int i = 0; i < 3; ++i) {frame.axisX[i] = axisX[i];frame.axisY[i] = axisY[i];frame.axisZ[i] = axisZ[i];}
        const bool snow = trial % 3 == 1, spore = trial % 3 == 2;
        const float mist[4][4] = {{-1, 1, 0, 0}, {1, 1, 0, 0}, {1, -1, 0, 0}, {-1, -1, 0, 0}},
                    flake[4][4] = {{1, 1, -1, 0}, {-1, 1, 0, 0}, {-1, -1, 0, 0}, {1, -1, -1, 0}},
                    standing[4][4] = {{-1, 0, -1, -1}, {1, 0, -1, -1}, {1, 0, 1, 1}, {-1, 0, 1, 1}};
        const auto& signs = snow ? flake : spore ? standing : mist;
        if (snow || spore) for (int k = 0; k < 4; ++k) frame.corner[k] = {signs[k][0], signs[k][1], signs[k][2], signs[k][3]};
        const float last = 255 / 256.f, st[4][2] = {{0, 0}, {last, 0}, {last, last}, {0, last}};
        const float scaleU = 0.75f, scaleV = 0.5f;
        for (int k = 0; k < 4; ++k) frame.uv[k][0] = {st[k][0] * scaleU, 1.f - st[k][1] * scaleV};
        assert(billboards::prepare(frame));
        const unsigned count = 1 + trial % 40;
        std::vector<Billboard> quads(count);
        std::vector<std::array<float, 3>> world(count);
        std::vector<float> sizes(count), leans(count), turns(count);
        for (unsigned q = 0; q < count; ++q) {
            world[q] = {place(random), place(random) * 0.3f, place(random)};
            sizes[q] = half(random);
            const auto& c = world[q];
            quads[q].centre = {view[0][0] * c[0] + view[0][1] * c[1] + view[0][2] * c[2] + origin[0],
                               view[1][0] * c[0] + view[1][1] * c[1] + view[1][2] * c[2] + origin[1],
                               view[2][0] * c[0] + view[2][1] * c[1] + view[2][2] * c[2] + origin[2]};
            quads[q].size = sizes[q];
            leans[q] = snow || spore ? half(random) * 0.5f : 0.f;
            quads[q].skew = leans[q];
            turns[q] = spore ? angle(random) * 100.f : 0.f;
            quads[q].turn = turns[q];
            quads[q].color = {std::uint8_t(byte(random)), std::uint8_t(byte(random)), std::uint8_t(byte(random)), std::uint8_t(byte(random))};
            assert(billboards::valid(frame, quads[q]));
        }
        assert(billboards::allValid(frame, reinterpret_cast<const std::byte*>(quads.data()), count));
        // keepValid leaves out only the quads without a place, in place and in order.
        {
            std::vector<Billboard> mixed = quads;
            assert(billboards::keepValid(frame, mixed.data(), count) == count &&
                   !std::memcmp(mixed.data(), quads.data(), count * sizeof(Billboard)));
            const float nowhere[] = {NAN, INFINITY, -INFINITY, 2e6f, -1e30f};
            std::vector<Billboard> kept;
            for (unsigned q = 0; q < count; ++q) {
                const unsigned kind = random() % 8;
                if (kind < 3) mixed[q].centre[kind] = nowhere[random() % 5];
                else if (kind == 3) mixed[q].size = nowhere[random() % 5];
                else if (kind == 4) mixed[q].skew = nowhere[random() % 3];
                else kept.push_back(mixed[q]);
            }
            assert(billboards::keepValid(frame, mixed.data(), count) == kept.size());
            assert(!std::memcmp(mixed.data(), kept.data(), kept.size() * sizeof(Billboard)));
            assert(billboards::allValid(frame, reinterpret_cast<const std::byte*>(mixed.data()), unsigned(kept.size())));
        }
        std::vector<Vertex> out(count * 4);
        std::vector<std::uint16_t> ix(count * 6);
        billboards::expand(frame, reinterpret_cast<const std::byte*>(quads.data()), count, out.data(), ix.data());
        GeometryInfo info;
        assert(inspectGeometry(out, ix, info) && info.vertices == count * 4 && info.rigidFirst);
        for (unsigned q = 0; q < count; ++q) {
            for (int k = 0; k < 4; ++k) {
                // The original: world corner, then the position transform.
                const float local[3] = {signs[k][0] * sizes[q], signs[k][1] * sizes[q] + signs[k][2] * leans[q], signs[k][3] * turns[q]};
                const float centre[3] = {world[q][0], world[q][1], world[q][2]};
                float offset[3], corner[3], expected[3];
                multVec(cam, local, offset);
                for (int i = 0; i < 3; ++i) corner[i] = centre[i] + offset[i];
                multVec(view, corner, expected);
                const Vertex& v = out[q * 4 + k];
                for (int i = 0; i < 3; ++i) {
                    const double error = std::fabs(double(v.position[i]) - expected[i]);
                    worst = std::max(worst, error);
                    // A few float steps of the largest term (positions to ~10^4).
                    assert(error < 0.02);
                }
                assert(v.uv[0][0] == frame.uv[k][0][0] && v.uv[0][1] == frame.uv[k][0][1]);
                assert(v.uv[1][0] == 0 && v.uv[2][1] == 0 && v.normal == (std::array<float, 3>{0, 0, 0}));
                assert(v.color == quads[q].color && v.weights == (std::array<std::uint8_t, 4>{255, 0, 0, 0}));
            }
            const std::uint16_t b = std::uint16_t(q * 4);
            const std::uint16_t want[6] = {b, std::uint16_t(b + 1), std::uint16_t(b + 2), b, std::uint16_t(b + 2), std::uint16_t(b + 3)};
            for (int i = 0; i < 6; ++i) assert(ix[q * 6 + i] == want[i]);
        }
        // The vertex unit's form (billboard.v.pica): its rows and corner()
        // give expand()'s corners (the sums in the program's order) and the
        // same coordinates.
        const auto rows = billboards::rows(frame);
        for (unsigned q = 0; q < count; ++q) {
            for (unsigned k = 0; k < 4; ++k) {
                const auto p = billboards::corner(rows, quads[q], k);
                for (int i = 0; i < 3; ++i) {
                    const double scale = std::fabs(quads[q].centre[i]) + std::fabs(rows.rows[k][i] * quads[q].size) + std::fabs(rows.rows[4 + k][i] * quads[q].skew) +
                                         std::fabs(rows.rows[16 + k][i] * quads[q].turn);
                    assert(std::fabs(double(billboards::settle(p[i])) - out[q * 4 + k].position[i]) <= 4e-7 * scale + 1e-30);
                }
                assert(rows.rows[8 + k] == (Row{frame.uv[k][0][0], frame.uv[k][0][1], 1, 0}));
                assert(rows.rows[12 + k] == (Row{frame.uv[k][1][0], frame.uv[k][1][1], 0, 0}));
                assert(rows.rows[20 + k] == (Row{frame.uv[k][2][0], frame.uv[k][2][1], 0, 0}));
            }
        }
    }
    // Bounds: what the renderer would refuse is refused before it is queued.
    BillboardFrame frame;
    frame.axisX = {1, 0, 0};frame.axisY = {0, 1, 0};
    assert(billboards::prepare(frame));
    Billboard b;b.centre = {1039000.f, 0, 0};b.size = 2000.f;
    assert(!billboards::valid(frame, b));
    b.size = 500.f;assert(billboards::valid(frame, b));
    b.centre[1] = std::nanf("");assert(!billboards::valid(frame, b));
    b.centre[1] = INFINITY;assert(!billboards::valid(frame, b));
    b.centre[1] = 0;b.size = INFINITY;assert(!billboards::valid(frame, b));
    // The lean moves along axisY only.
    b.centre = {0, 1039000.f, 0};b.size = 500.f;b.skew = 1000.f;assert(!billboards::valid(frame, b));
    b.skew = 400.f;assert(billboards::valid(frame, b));
    b.skew = NAN;assert(!billboards::valid(frame, b));
    // The turn along axisZ only.
    frame.axisZ = {0, 0, 1};
    b.skew = 0;b.centre = {0, 0, 1039000.f};b.turn = -1100.f;assert(!billboards::valid(frame, b));
    b.turn = -900.f;assert(billboards::valid(frame, b));
    b.turn = NAN;assert(!billboards::valid(frame, b));
    b.turn = 0;b.centre = {1039000.f, 0, 0};
    // allValid, which passes most records by the size of their words, against
    // valid: words around the limits of both, one odd record among good ones.
    {
        std::uniform_int_distribution<int> pick(0, 13), at(0, 6);
        const float words[14] = {0, -0.f, 1, -7.5f, 32767.f, -32768.f, 40000.f, 524287.f, -524288.f, 600000.f, 1039999.f, -1040001.f, INFINITY, NAN};
        unsigned good = 0, bad = 0;
        for (int trial = 0; trial < 40000; ++trial) {
            BillboardFrame f;
            const float reach = trial % 4 ? 1.f : 3.f;
            for (auto* axis : {&f.axisX, &f.axisY, &f.axisZ}) for (float& x : *axis) x = angle(random) / 3.1f * reach;
            Billboard quads[3];
            for (auto& q : quads) {q.centre = {place(random), place(random), place(random)};q.size = half(random);}
            float odd[6];
            std::memcpy(odd, &quads[trial % 3], sizeof odd);
            odd[at(random) % 6] = words[pick(random)];
            if (trial & 1) odd[at(random) % 6] = words[pick(random)];
            std::memcpy(static_cast<void*>(&quads[trial % 3]), odd, sizeof odd);
            const bool every = billboards::valid(f, quads[0]) && billboards::valid(f, quads[1]) && billboards::valid(f, quads[2]);
            assert(billboards::allValid(f, reinterpret_cast<const std::byte*>(quads), 3) == every);
            ++(every ? good : bad);
        }
        assert(good > 5000 && bad > 5000);
    }
    frame.corner[1][2] = 1.5f;assert(!billboards::prepare(frame));
    frame.corner[1][2] = 0;
    frame.uv[2][0] = {1e-30f, 40000.f};assert(!billboards::prepare(frame));
    frame.uv[2][0] = {1e-30f, 0.5f};assert(billboards::prepare(frame) && frame.uv[2][0][0] == 0.f);
    frame.axisX[2] = NAN;assert(!billboards::prepare(frame));
    // A corner whose sum lands under 2^-62 is written as zero (the renderer
    // refuses such words).
    frame.axisX = {1, 0, 0};frame.axisY = {0, 1, 0};frame.uv = {};
    assert(billboards::prepare(frame));
    b.centre = {1e-20f, 0, 0};b.size = 0;b.color = {1, 2, 3, 4};
    Vertex v[4];std::uint16_t i6[6];
    billboards::expand(frame, reinterpret_cast<const std::byte*>(&b), 1, v, i6);
    GeometryInfo info;
    assert(v[0].position[0] == 0.f && inspectGeometry({v, 4}, {i6, 6}, info));
    std::printf("PASS billboards: mist, leaning snow and turned corners within %.4g of the original view-space corners, indices, colours, bounds\n", worst);
}
