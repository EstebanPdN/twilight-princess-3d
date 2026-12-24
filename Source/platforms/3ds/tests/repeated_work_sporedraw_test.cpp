// The drawing of the spores (d_kankyo_rain.cpp dKyr_drawHousi) as records the vertex unit builds the
// corners of (kyrDrawSpores, native/billboards.hpp) against the loop that made four corners for each.
// Random spores before random cameras are drawn both ways: every quad of the records must have the
// loop's corners, coordinates and colour, in the loop's order, and one that is left out must be one
// no pixel comes from (no alpha, or all its corners behind the eye, above or below the picture).
// Some spores have no place (a number no picture can show): only they are left out of their group,
// and a group refused for another reason goes as a few large draws, never quad by quad.
//   repeated_work_sporedraw_test RUNS
#include "repeated_work.hpp"
#include <cmath>
#include "d/d_native_fx.h"
#include "helpers/platform_features.h"
#include "helpers/native_gx_free.h"
#include "helpers/math.h"
#include "SSystem/SComponent/c_rad2s.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "../native/billboards.hpp"

#include "cut_types.inc"
struct dKankyo_housi_Packet {
    HOUSI_EFF mHousiEff[300];
    s16 mHousiCount;
};
HOUSI_EFF::HOUSI_EFF() {}
HOUSI_EFF::~HOUSI_EFF() {}

namespace {
struct Quad {
    f32 corner[4][3], st[4][2];
    u32 rgba;
};
std::vector<Quad> g_quads;
bool g_former, g_refuse, g_lost;
unsigned g_calls;
unsigned long long g_records, g_refused;
}  // namespace

namespace j2dnative {
bool drawWorld(const Program&, const f32 (*view)[4], const Corner* corners, u32 count, Primitive, const dusk::pica::LinearFog*) {
    g_calls++;
    for (u32 n = 0; n < count; n += 4) {
        Quad q;
        for (int k = 0; k < 4; k++) {
            const Corner& c = corners[n + k];
            for (int i = 0; i < 3; i++) q.corner[k][i] = view[i][0] * c.x + view[i][1] * c.y + view[i][2] * c.z + view[i][3];
            q.st[k][0] = c.s;
            q.st[k][1] = c.t;
            q.rgba = c.color;
        }
        g_quads.push_back(q);
    }
    return true;
}
bool drawWorldBillboards(const Program&, const f32* axisX, const f32* axisY, const f32* axisZ, const f32 (*st)[2],
                         const f32 (*corner)[4], const dusk::pica::Billboard* quads, u32 count, const dusk::pica::LinearFog*) {
    dusk::pica::BillboardFrame frame;
    for (int i = 0; i < 3; i++) {
        frame.axisX[i] = axisX[i];
        frame.axisY[i] = axisY[i];
        frame.axisZ[i] = axisZ[i];
    }
    for (int k = 0; k < 4; k++) frame.corner[k] = {corner[k][0], corner[k][1], corner[k][2], corner[k][3]};
    const bool fits = dusk::pica::billboards::prepare(frame) &&
                      dusk::pica::billboards::allValid(frame, reinterpret_cast<const std::byte*>(quads), count);
    if (!fits && !g_lost) {
        std::printf("a record outside the renderer's bounds\n");
        std::exit(1);
    }
    if (g_refuse || !fits) {
        g_refused += count;
        return false;
    }
    g_records += count;
    const auto rows = dusk::pica::billboards::rows(frame);
    for (u32 n = 0; n < count; n++) {
        Quad q;
        for (int k = 0; k < 4; k++) {
            const auto p = dusk::pica::billboards::corner(rows, quads[n], k);
            for (int i = 0; i < 3; i++) q.corner[k][i] = p[i];
            q.st[k][0] = st[k][0];
            q.st[k][1] = st[k][1];
        }
        const auto& c = quads[n].color;
        q.rgba = (u32(c[0]) << 24) | (u32(c[1]) << 16) | (u32(c[2]) << 8) | c[3];
        g_quads.push_back(q);
    }
    return true;
}
}  // namespace j2dnative

namespace dusk::game_clock {
f32 original_frames() { return 1.0f; }
int draw_ticks() { return 1; }
}  // namespace dusk::game_clock

namespace {
struct view_class {
    Mtx44 projMtx;
    Mtx viewMtxNoTrans;
} g_view;
struct {
    struct {
        struct {
            cXyz eye;
        } lookat;
    } view;
} g_camera;
using camera_process_class = decltype(g_camera);
struct fopAc_ac_c {
    struct {
        cXyz pos;
    } current;
} g_player;
struct {
    dKankyo_housi_Packet* mpHousiPacket;
    u8 field_0xea9, camera_water_in_status, fishing_hole_season;
} g_env_light;
struct {
    u32 mCounter0;
} g_Counter;
const char* g_stage;
bool g_dark;

view_class* dComIfGd_getView() { return &g_view; }
camera_process_class* dComIfGp_getCamera(int) { return &g_camera; }
fopAc_ac_c* dComIfGp_getPlayer(int) { return &g_player; }
const char* dComIfGp_getStartStageName() { return g_stage; }
int dComIfGp_roomControl_getStayNo() { return 11; }
u8 dKy_darkworld_check() { return g_dark; }
void dKy_ParticleColor_get_bg(cXyz*, void*, GXColor*, GXColor*, GXColor*, GXColor*, f32) {}
bool kyrFormerWeather() { return g_former; }
f32 cLib_addCalc(f32* value, f32, f32, f32, f32) { return *value; }
f32 cM_ssin(s16 a) { return JMASSin(a); }
f32 cM_scos(s16 a) { return JMASCos(a); }
#include "cut_rad2s.inc"
f32 cM_fsin(f32 x) { return JMASSin(cM_rad2s(x)); }
f32 cM_fcos(f32 x) { return JMASCos(cM_rad2s(x)); }
#include "cut_turn.inc"
struct mDoMtx_stack_c {
    static inline Mtx now;
    static void transS(f32 x, f32 y, f32 z) { MTXTrans(now, x, y, z); }
    static void YrotM(s16 a) { mDoMtx_YrotM(now, a); }
    static void XrotM(s16) {}
    static void ZrotM(s16) {}
    static void multVec(const Vec* in, Vec* out) { MTXMultVec(now, in, out); }
};
#include "cut_draw.inc"

struct {
    unsigned long long drawn, upright, unseen, faded, lost;
} totals;

void world(unsigned long long seed) {
    Random r(seed);
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
    static const char* const stages[] = {"D_MN08", "F_SP108", "F_SP127", "F_NW01"};
    static dKankyo_housi_Packet packet;
    g_stage = stages[r.below(4)];
    g_dark = r.below(2) == 0;
    const bool upright = g_dark || g_stage == stages[0];
    g_env_light = {&packet, u8(r.below(upright ? 3 : 2)), 0, 1};
    g_Counter.mCounter0 = r.below(r.below(2) ? 1000 : 3000000);
    const f32 far = r.below(4) == 0 ? 90000.0f : 5000.0f;
    const cXyz eye(real(-far, far), real(-200, 3000), real(-far, far));
    // The view: a turn about Y and then X, and the eye at its origin.
    const f32 yaw = real(-3.1f, 3.1f), pitch = real(-1.2f, 1.2f);
    const f32 cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
    const f32 turn[3][3] = {{cy, 0, -sy}, {sp * sy, cp, sp * cy}, {cp * sy, -sp, cp * cy}};
    Mtx view;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) view[i][j] = g_view.viewMtxNoTrans[i][j] = turn[i][j];
        g_view.viewMtxNoTrans[i][3] = 0.0f;
        view[i][3] = -(turn[i][0] * eye.x + turn[i][1] * eye.y + turn[i][2] * eye.z);
    }
    std::memset(g_view.projMtx, 0, sizeof(g_view.projMtx));
    const f32 cotangent = 1.0f / std::tan(real(20, 80) * 0.5f * 3.14159265f / 180.0f);
    g_view.projMtx[0][0] = cotangent / real(1.2f, 1.8f);
    g_view.projMtx[1][1] = cotangent;
    g_view.projMtx[2][2] = -0.0001f;
    g_view.projMtx[2][3] = -1.0f;
    g_view.projMtx[3][2] = -1.0f;
    packet.mHousiCount = r.below(4) == 0 ? 300 : 200;
    for (HOUSI_EFF& spore : packet.mHousiEff) {
        std::memset(static_cast<void*>(&spore), 0, sizeof(spore));
        const f32 reach = r.below(8) == 0 ? 40.0f : 700.0f;
        spore.mBasePos = cXyz(eye.x + real(-reach, reach), eye.y + real(-reach, reach), eye.z + real(-reach, reach));
        spore.mPosition = cXyz(real(-100, 100), real(-100, 100), real(-100, 100));
        spore.mScale = cXyz(real(-60, 60), real(-60, 60), real(-60, 60));
        spore.mAlpha = r.below(4) == 0 ? 0.0f : r.below(10) == 0 ? real(0, 0.01f) : real(0, 1);
        spore.field_0x48 = real(0.1f, 1.5f);
    }
    g_lost = r.below(6) == 0;
    if (g_lost) {
        static const f32 nowhere[] = {NAN, INFINITY, -INFINITY, 1e12f, -3e6f, 3e38f};
        for (unsigned n = 1 + r.below(5); n != 0; n--) {
            cXyz& place = packet.mHousiEff[r.below(packet.mHousiCount)].mBasePos;
            (r.below(2) ? place.x : place.z) = nowhere[r.below(6)];
        }
    }
    u8 texture[1];
    u8* images[1] = {nullptr};
    (void)texture;
    // Both start from the same turn of the camera-facing spores (dKyr_drawHousi's `rot`).
    static std::vector<Quad> theirs, ours;
    g_quads.clear();
    g_former = true;
    rot = 1.2f * f32(seed % 300);
    dKyr_drawHousi(view, images);
    theirs.swap(g_quads);
    g_quads.clear();
    g_former = false;
    g_refuse = r.below(5) == 0;
    g_calls = 0;
    rot = 1.2f * f32(seed % 300);
    dKyr_drawHousi(view, images);
    ours.swap(g_quads);
    // 96 quads to a draw, the last draw of each group of 256 shorter.
    expect(g_calls <= (g_refuse ? 4u : 0u), "draws of a refused group", seed, g_calls);

    expect(theirs.size() == std::size_t(packet.mHousiCount), "the loop's quads", seed, theirs.size());
    // The steps of the largest term of a corner in world space, and those of the view's product.
    const f32 close = 1e-6f * (std::fabs(eye.x) + std::fabs(eye.y) + std::fabs(eye.z)) + 2e-3f;
    std::size_t at = 0;
    for (std::size_t n = 0; n < theirs.size(); n++) {
        const Quad& a = theirs[n];
        bool same = at < ours.size() && ours[at].rgba == a.rgba && !std::memcmp(ours[at].st, a.st, sizeof(a.st));
        for (int k = 0; same && k < 4; k++) {
            for (int i = 0; i < 3; i++) same = same && std::fabs(ours[at].corner[k][i] - a.corner[k][i]) <= close;
        }
        if (same) {
            at++;
            for (const f32 (&c)[3] : a.corner) {
                for (const f32 x : c) expect(std::fabs(x) < dusk::pica::billboards::reach, "a spore without a place drawn", seed, n);
            }
            totals.drawn++;
            totals.upright += upright;
            continue;
        }
        int behind = 0, above = 0, below = 0;
        bool lost = false;
        for (const f32 (&c)[3] : a.corner) {
            for (const f32 x : c) lost = lost || !(std::fabs(x) < dusk::pica::billboards::reach);
            behind += c[2] >= 0.0f;
            above += c[1] * cotangent > -c[2];
            below += c[1] * cotangent < c[2];
        }
        const bool faded = (a.rgba & 255) == 0, outside = behind == 4 || above == 4 || below == 4;
        expect(faded || outside || lost, "a spore left out or drawn otherwise", seed, n, at);
        (faded ? totals.faded : lost ? totals.lost : totals.unseen)++;
    }
    expect(at == ours.size(), "a record of no spore", seed, at, ours.size());
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long runs = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    for (unsigned long long seed = 1; seed <= runs * 20 && failures == 0; seed++) world(seed);
    std::printf("sporedraw: %llu spores drawn the same (%llu upright, %llu through the way for refused records), %llu faded, %llu out of the picture and %llu without a place left out\n",
                totals.drawn, totals.upright, g_refused, totals.faded, totals.unseen, totals.lost);
    if (!totals.upright || totals.upright == totals.drawn || !g_refused || !g_records || !totals.unseen || !totals.lost) return 1;
    return finish();
}
