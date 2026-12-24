// The drawing of the snow (d_kankyo_rain.cpp dKyr_drawSnow): flakes asked by their centre first
// (KyrSnowflakes, logic.txt snowdraw) against the loop that works every quad out and tests its four
// corners. The function's own text draws each random world with the rule off, on and in verify mode:
// rooms with and without a floor that mirrors, snow that blows, falls and storms, flakes put where the
// two ways could part (the picture's edges, behind the eye, where the floor ends, the distance that
// gives a flake its whole size), scales and places no snow should have. The records must be the same to
// the last bit and in the same order. Then a flake's size at each distance next to that one, and what
// verify mode must see.
//   repeated_work_snowdraw_test RUNS
#include "repeated_work.hpp"
#include <array>
#include <cmath>
#include "d/d_native_fx.h"
#include "d/d_native_logic.h"
#include "helpers/platform_features.h"
#include "helpers/native_gx_free.h"
#include "helpers/math.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "../native/billboards.hpp"

#include "cut_types.inc"
struct dKankyo_snow_Packet {
    SNOW_EFF mSnowEff[500];
    f32 field_0x6d80;
    s16 field_0x6d88;
};
SNOW_EFF::SNOW_EFF() {}
SNOW_EFF::~SNOW_EFF() {}

namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic

namespace {
u32 word(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}
// What reached the renderer, in order, as words: a billboard, or a corner of a group it refused. A zero
// has no sign here (a coordinate of -0 counts as 0) and what is no number is one of its kind.
using Words = std::array<u32, 7>;
std::vector<Words> g_sent;
bool g_picky;  // the renderer asks its own test of the records
unsigned g_draws, g_refused;
unsigned long long g_asked;  // quads whose corners were tested
void send(const void* record, unsigned size) {
    Words words{};
    std::memcpy(words.data(), record, size);
    for (u32& w : words) {
        w = w == 0x80000000 ? 0 : (w << 1) > 0xFF000000 ? 0x7FC00000 : w;
    }
    g_sent.push_back(words);
}
}  // namespace

namespace j2dnative {
bool drawWorld(const Program&, const f32 (*)[4], const Corner* corners, u32 count, Primitive, const dusk::pica::LinearFog*) {
    for (u32 n = 0; n < count; n++) send(&corners[n], sizeof(corners[n]));
    return true;
}
bool drawWorldBillboards(const Program&, const f32* axisX, const f32* axisY, const f32* axisZ, const f32 (*)[2], const f32 (*corner)[4],
                         const dusk::pica::Billboard* quads, u32 count, const dusk::pica::LinearFog*) {
    expect(count <= 256, "a store that runs over", 0, count);
    dusk::pica::BillboardFrame frame;
    frame.axisX = {axisX[0], axisX[1], axisX[2]}, frame.axisY = {axisY[0], axisY[1], axisY[2]}, frame.axisZ = {axisZ[0], axisZ[1], axisZ[2]};
    for (int k = 0; k < 4; k++) frame.corner[k] = {corner[k][0], corner[k][1], corner[k][2], corner[k][3]};
    if (g_picky && !(dusk::pica::billboards::prepare(frame) &&
                     dusk::pica::billboards::allValid(frame, reinterpret_cast<const std::byte*>(quads), count))) {
        g_refused++;
        return false;
    }
    g_draws++;
    for (u32 n = 0; n < count; n++) send(&quads[n], sizeof(quads[n]));
    return true;
}
}  // namespace j2dnative

namespace dusk::game_clock {
f32 original_frames() { return 1.0f; }
int draw_ticks() { return 1; }
}  // namespace dusk::game_clock

namespace {
struct view_class {
    Mtx viewMtxNoTrans;
    f32 fovy;
} g_view;
struct camera_class {
    struct {
        struct {
            cXyz eye;
        } lookat;
    } view;
} g_camera;
struct {
    dKankyo_snow_Packet* mpSnowPacket;
    u16 field_0xe90;
    u8 field_0xe92, camera_water_in_status;
} g_env_light;
struct {
    u32 mCounter0;
} g_Counter;
Mtx44 g_clip;
GXColor g_light;
const char* g_stage;
int g_stay;

view_class* dComIfGd_getView() { return &g_view; }
const Mtx44* dComIfGd_getProjViewMtx() { return &g_clip; }
camera_class* dComIfGp_getCamera(int) { return &g_camera; }
const char* dComIfGp_getStartStageName() { return g_stage; }
int dComIfGp_roomControl_getStayNo() { return g_stay; }
void dKy_ParticleColor_get_bg(cXyz*, void*, GXColor*, GXColor* color, GXColor*, GXColor*, f32) { *color = g_light; }
void cMtx_multVec(const Mtx m, const Vec* from, Vec* to) { MTXMultVec(m, from, to); }
f32 cM_ssin(s16 a) { return JMASSin(a); }
#include "cut_calc.inc"
#include "cut_draw.inc"

struct {
    unsigned long long flakes, sent, lost, asked, before, taken, checked, mirrored, stormy, odd, refused, groups, corners;
} totals;

// A camera at a place, turned about Y and then X, as the game has its matrices.
struct Camera {
    f32 turn[3][3], cotangent;
    Mtx view;
    Camera(const cXyz& eye, f32 yaw, f32 pitch, f32 fovy) {
        const f32 cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
        const f32 rows[3][3] = {{cy, 0, -sy}, {sp * sy, cp, sp * cy}, {cp * sy, -sp, cp * cy}};
        cotangent = 1.0f / std::tan(fovy * 0.5f * 3.14159265f / 180.0f);
        std::memcpy(turn, rows, sizeof(turn));
        g_camera.view.lookat.eye = eye;
        g_view.fovy = fovy;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) view[i][j] = g_view.viewMtxNoTrans[i][j] = turn[i][j];
            g_view.viewMtxNoTrans[i][3] = 0.0f;
            view[i][3] = -(turn[i][0] * eye.x + turn[i][1] * eye.y + turn[i][2] * eye.z);
        }
        for (int j = 0; j < 4; j++) {
            g_clip[0][j] = cotangent * 0.7f * view[0][j], g_clip[1][j] = cotangent * view[1][j];
            g_clip[2][j] = -0.0001f * view[2][j], g_clip[3][j] = -view[2][j];
        }
        g_clip[2][3] -= 1.0f;
    }
    // The place so far to the right, up and ahead of the eye.
    cXyz place(f32 right, f32 up, f32 ahead) const {
        const cXyz& eye = g_camera.view.lookat.eye;
        return cXyz(eye.x + right * turn[0][0] + up * turn[1][0] - ahead * turn[2][0], eye.y + right * turn[0][1] + up * turn[1][1] - ahead * turn[2][1],
                    eye.z + right * turn[0][2] + up * turn[1][2] - ahead * turn[2][2]);
    }
};

void world(unsigned long long seed) {
    Random r(seed);
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
    static const f32 strange[] = {NAN, INFINITY, -INFINITY, 1e12f, -3e6f, 3e38f, -3e38f, -0.0f, -0.2f, 2.5f, 1e-40f, -700.0f};
    const auto odd = [&] { return strange[r.below(12)]; };
    static const struct {
        const char* stage;
        int stay;
    } rooms[] = {{"D_MN11", 0}, {"D_MN11", 0}, {"D_MN11", 3}, {"D_MN11", 4}, {"D_MN11", 5}, {"D_MN11", 6}, {"D_MN11", 9}, {"D_MN11", 13},
                 {"F_SP114", 0}, {"F_SP114", 1}, {"F_SP114", 2}, {"F_SP108", 3}};
    static dKankyo_snow_Packet packet;
    g_env_light = {&packet, 0, 0, 0};
    const auto& room = rooms[r.below(12)];
    g_stage = room.stage, g_stay = room.stay;
    // In the ruins snow blows, elsewhere it falls, often in a storm; one world in ten has it otherwise.
    const bool blows = (room.stage == rooms[0].stage) != (r.below(10) == 0);
    const int most = r.below(3) ? 500 : 1 + r.below(500);
    packet.field_0x6d88 = blows ? 0 : most;
    g_env_light.field_0xe90 = blows || r.below(4) == 0 ? (most + 9) / 10 : 0;
    g_env_light.field_0xe92 = r.below(blows ? 12 : 2) == 0;
    const int count = blows ? g_env_light.field_0xe90 * 10 : most;
    packet.field_0x6d80 = r.below(2) ? 0.0f : r.below(2) ? real(-1.2f, 1.2f) : real(-60, 60);
    g_Counter.mCounter0 = u32(r.next());
    g_light = {u8(r.next()), u8(r.next()), u8(r.next()), 255};

    const f32 ground = g_stay == 0 || g_stay == 3 ? -24.0f : g_stay == 6 ? 952.0f : g_stay == 9 ? -52.0f : 2.0f;
    const cXyz eye(real(-9000, 9000), ground + real(20, 900), r.below(2) ? 3000.0f + real(-900, 900) : real(-9000, 9000));
    const f32 fovy = r.below(2) ? 60.0f : real(20, 80);
    const Camera facing(eye, real(-3.1f, 3.1f), real(-1.2f, 1.2f), fovy);
    const view_class faced = g_view;
    // The flakes stand parallel to the picture, but for one world in four.
    const bool aslant = r.below(4) == 0;
    const Camera camera = aslant ? Camera(eye, real(-3.1f, 3.1f), real(-1.2f, 1.2f), fovy) : facing;
    if (aslant && r.below(2)) packet.field_0x6d80 = real(-60, 60);
    g_view = faced;
    const f32 zoom = std::fmin(g_view.fovy / 45.0f, 1.0f);
    const f32 loose = 30.0f + 3.0f * std::fabs(packet.field_0x6d80);  // further than a corner is from its centre
    for (int i = 0; i < 500; i++) {
        SNOW_EFF& e = packet.mSnowEff[i];
        std::memset(static_cast<void*>(&e), 0, sizeof(e));
        e.mStatus = s8(r.below(6) ? 1 + r.below(2) : r.below(3) ? 0 : r.next());
        for (int copy = 0; copy < 2; copy++) {
            cXyz& at = copy ? e.mBasePos : e.mPosition;
            const unsigned what = r.below(12);
            if (what < 4) {
                at = camera.place(real(-700, 700), real(-700, 700), real(-700, 700));
            } else if (what < 9) {  // at the picture's upper or lower edge
                const f32 ahead = real(0, r.below(2) ? 150 : 1500), over = r.below(2) ? real(-loose, loose) : real(-20, 20);
                at = camera.place(real(-300, 300), (r.below(2) ? ahead : -ahead) / camera.cotangent + over, ahead);
            } else if (what < 10) {  // beside the eye
                at = camera.place(real(-200, 200), real(-loose, loose), real(-loose, loose));
            } else {  // where a flake has its whole size, or nearly
                cXyz to(real(-0.5f, 0.5f), real(-0.4f, 0.4f), 1.0f);
                to *= (1000.0f / zoom + (r.below(2) ? 0.0f : real(-0.01f, 0.01f))) / std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z);
                at = camera.place(to.x, to.y, to.z);
            }
            if (r.below(3) == 0) {  // so is not the copy itself, but its reflection or its second quad
                const f32 lift = 50.0f * (1.5f + (i & 15) / 15.0f * cM_ssin(s16(g_Counter.mCounter0)));
                if (g_env_light.field_0xe92) at.x -= lift, at.y -= lift, at.z -= lift;
                else at.y = 2.0f * ground - at.y;
            }
            if (g_stay == 0 && r.below(6) == 0) at.z = r.below(3) ? 3000.0f : 3000.0f + real(-0.001f, 0.001f);
            const unsigned size = r.below(32);
            (copy ? e.field_0x30 : e.mScale) = size < 20 ? 0.5f : size < 28 ? real(0, 1) : size == 28 ? 1.0f : size == 29 ? real(0, 2) :
                                               size == 30 ? (r.below(2) ? 2.0f : 1.9999999f) : odd();
        }
    }
    if (r.below(5) == 0) {  // flakes without a place
        for (unsigned n = 1 + r.below(5); n != 0; n--) {
            SNOW_EFF& e = packet.mSnowEff[r.below(count)];
            (&(r.below(2) ? e.mPosition : e.mBasePos).x)[r.below(3)] = odd();
        }
    }
    switch (r.below(40)) {  // a view, a lean or an angle no camera has
    case 0: g_clip[1 + 2 * r.below(2)][r.below(4)] = odd(); break;
    case 1: g_view.fovy = odd(); break;
    case 2: packet.field_0x6d80 = odd(); break;
    case 3: g_view.fovy = 0.0f; break;
    }

    g_picky = r.below(3) == 0;
    const f32 share = r.below(3) == 0 ? real(0, 1) : f32(r.below(2)), angle = 1.2f * f32(seed % 600);
    static ResTIMG texture;
    u8* images[1] = {reinterpret_cast<u8*>(&texture)};
    static std::vector<Words> loop, way;
    f32 after[3][2];
    unsigned long long before = 0;
    for (int mode : {0, 1, 2}) {
        dNativeLogic::l_config.snowDraw = mode;
        dNativeLogic::census = {};
        g_sent.clear();
        g_draws = g_refused = 0;
        g_asked = 0;
        rot = angle, S_fubuki_ratio = share;
        dKyr_drawSnow(const_cast<MtxPtr>(facing.view), images);
        after[mode][0] = rot, after[mode][1] = S_fubuki_ratio;
        const auto& c = dNativeLogic::census;
        if (mode == 0) {
            loop.swap(g_sent);
            before = g_asked;
            totals.sent += loop.size(), totals.flakes += count, totals.refused += g_refused;
            continue;
        }
        const std::size_t n = std::min(loop.size(), g_sent.size());
        const std::size_t at = std::size_t(std::mismatch(loop.begin(), loop.begin() + n, g_sent.begin()).first - loop.begin());
        expect(at == loop.size() && at == g_sent.size(), mode == 1 ? "a record" : "a record in verify mode", seed, at, (long long)g_sent.size() - (long long)loop.size());
        expect(!std::memcmp(after[mode], after[0], sizeof(after[0])), "what the next picture starts from", seed, mode);
        if (mode == 1) {
            expect(c.flakesDrawn == 0 || c.flakesDrawn == u32(count), "the flakes counted", seed, c.flakesDrawn, count);
            expect(c.flakesDrawn == 0 || g_refused != 0 || c.flakeQuads == g_sent.size(), "the quads counted", seed, c.flakeQuads, g_sent.size());
            const bool mirror = c.flakesDrawn && (g_stay == 0 ? g_env_light.field_0xe90 != 0 : g_stay == 3 || g_stay == 6 || g_stay == 9 || g_stay == 13);
            if (c.flakesDrawn) {
                totals.taken += count, totals.asked += g_asked, totals.before += before;
                totals.groups += g_draws > 1, totals.mirrored += mirror, totals.stormy += g_env_light.field_0xe92;
            }
        } else {
            expect(c.flakeMismatches == 0, "the rule's own check", seed, c.flakeMismatches);
            totals.checked += c.flakeChecks;
        }
    }
}

// The parts of the drawing, by themselves: an eye that looks along Z at 500 flakes before it.
struct Bench {
    static inline dKankyo_snow_Packet packet;
    Camera camera{cXyz(10, 20, 30), 0.0f, 0.0f, 60.0f};
    Mtx turn;
    dnativefx::Effect fx;
    f32 corner[4][4] = {{1, 1, -1, 0}, {-1, 1, 0, 0}, {-1, -1, 0, 0}, {1, -1, -1, 0}};
    KyrNativeBillboards boards;
    KyrSnowCull cull;
    KyrSnowflakes flakes;
    static const Mtx& turned(Camera& camera, Mtx& turn, dnativefx::Effect& fx) {
        MTXInverse(g_view.viewMtxNoTrans, turn);
        fx.position(camera.view);
        g_stage = "F_SP114", g_stay = 1;
        g_env_light = {&packet, 0, 0, 0};
        packet.field_0x6d80 = 0.3f, packet.field_0x6d88 = 500;
        for (int i = 0; i < 500; i++) {
            SNOW_EFF& e = packet.mSnowEff[i];
            e.mStatus = 1, e.mScale = e.field_0x30 = 0.5f;
            e.mPosition = camera.place(i % 20, i / 25, 400), e.mBasePos = camera.place(-(i % 20), i / 25, 300);
        }
        return turn;
    }
    explicit Bench(f32 zoom) : boards(fx, turned(camera, turn, fx), 255 / 256.0f, true, corner), cull(camera.view),
                               flakes(boards, (cull.axes(turn), cull), corner, g_camera.view.lookat.eye, g_light, false, zoom, 1.0f) {}
};

// A flake's size at the distances on either side of the one from which it is whole.
void distances() {
    for (int fovy = 5; fovy <= 50; fovy++) {
        Bench bench(std::fmin(fovy / 45.0f, 1.0f));
        const u32 middle = word(bench.flakes.whole);
        for (u32 bits = middle - 4000; bits != middle + 4000; bits++) {
            f32 square;
            std::memcpy(&square, &bits, sizeof(square));
            const f32 close = bench.flakes.zoom * (std::sqrt(square) / 1000.0f);
            expect(bench.flakes.near(8.25f, square) == (close > 1.0f ? 1.0f : close) * 8.25f, "a flake's size by its distance", 0, fovy, bits);
        }
    }
}

// Verify mode must see a record that is not the loop's in any byte, one too many and one too few.
void eyes() {
    Bench bench(1.0f);
    KyrNativeBillboards& boards = bench.boards;
    const auto sees = [&](int flake, int byte, int more) {
        dNativeLogic::census = {};
        {
            const KyrSnowflakes::Check check(bench.flakes, flake, true);
            dusk::pica::Billboard* const out = KyrNativeBillboards::store() + boards.count;
            int next = flake;
            const u32 made = bench.flakes.make(next, flake + 1, out, 4);
            expect(made == 2, "the quads of a flake before the eye", 0, made);
            if (byte >= 0) reinterpret_cast<u8*>(out)[byte] ^= 1;
            boards.count += made + more;
        }
        expect(dNativeLogic::census.flakeChecks == 1, "a flake checked", 0);
        return dNativeLogic::census.flakeMismatches != 0;
    };
    for (int flake = 0; flake < 500; flake++) expect(!sees(flake, -1, 0), "a mismatch where there is none", 0, flake);
    for (int byte = 0; byte < int(2 * sizeof(dusk::pica::Billboard)); byte++) expect(sees(7, byte, 0), "a record otherwise", 0, byte);
    expect(sees(7, -1, 1) && sees(7, -1, -1), "a record too many or too few", 0);
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long pictures = 50 * (argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200);
    distances();
    eyes();
    for (unsigned long long seed = 1; seed <= pictures && failures == 0; seed++) world(seed);
    std::printf("snowdraw: %llu flakes in %llu pictures, %llu records the same, %llu flakes the new way and %llu checked; corners of %llu quads tested, before of %llu; "
                "%llu pictures with a floor that mirrors, %llu with a storm, %llu in more than one draw, %llu groups refused\n",
                totals.flakes, pictures, totals.sent, totals.taken, totals.checked, totals.asked, totals.before, totals.mirrored, totals.stormy, totals.groups, totals.refused);
    expect(totals.taken > totals.flakes / 2 && totals.taken == totals.checked && totals.mirrored > pictures / 5 && totals.stormy > pictures / 20 && totals.groups > pictures / 5 && totals.refused > pictures / 5,
           "worlds of every kind", 0, (long long)totals.taken, (long long)totals.mirrored);
    expect(totals.asked * 4 < totals.before, "more corners tested than need be", 0, (long long)totals.asked, (long long)totals.before);
    return finish();
}
