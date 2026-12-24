// The clouds of the sky (d_kankyo_rain.cpp drawVrkumo) with a picture's and a cloud's share worked
// out once and the quads around the camera left before their corners are made (kyrDrawClouds),
// against the loop that makes all of them, on random skies, cameras, stages and times of day: every
// layer that is begun, every quad with its corners and its colour, and their order must be the
// same, bit for bit, and so must the clock of the clouds' breath from one picture to the next.
//   repeated_work_clouds_test RUNS
#include "repeated_work.hpp"
#include <array>
#include <cmath>
#include <dolphin/gx.h>
#include "helpers/platform_features.h"
#include "helpers/native_gx_free.h"
#include "SSystem/SComponent/c_rad2s.h"
#include "SSystem/SComponent/c_xyz.h"
#include "JSystem/JMath/JMATrigonometric.h"
#include "JSystem/JMath/JMath.h"

#undef OSPanic
#define OSPanic(...) (std::printf("OSPanic %d\n", __LINE__), std::exit(1))
#undef OS_REPORT
#define OS_REPORT(...)
#define KYR_NOT_3DS(x)

namespace {
unsigned long long g_turns;
}
// newlib's gives the bits of its own sinf and cosf. Under another name: clang knows this one.
#define sincosf countedSincosf
extern "C" void sincosf(float x, float* sine, float* cosine) {
    g_turns++;
    *sine = sinf(x);
    *cosine = cosf(x);
}

#include "cut_types.inc"
struct dKankyo_vrkumo_Packet {
    VRKUMO_EFF mVrkumoEff[100];
};
VRKUMO_EFF::VRKUMO_EFF() {}
VRKUMO_EFF::~VRKUMO_EFF() {}

namespace {
struct Event {
    int kind;  // -1 a layer begins, -2 it ends, else a quad
    u32 bits[13];
    bool operator==(const Event&) const = default;
};
std::vector<Event> g_events;
bool g_former;
}  // namespace

namespace dusk {
namespace game_clock {
f32 g_frames;
f32 original_frames() { return g_frames; }
}  // namespace game_clock
namespace version {
bool isRegionJpn() { return false; }
}
namespace pica::game { void leftOut(const char* what) { std::printf("left out: %s\n", what), std::exit(1); } }
namespace pica::sky {
bool begin(unsigned layer, bool depthOnly, const float (*)[4]) {
    g_events.push_back({-1, {layer, depthOnly}});
    return true;
}
bool append(const std::array<std::array<float, 3>, 4>& corners, std::array<std::uint8_t, 4> color) {
    Event e{1, {}};
    std::memcpy(e.bits, corners.data(), 48);
    std::memcpy(e.bits + 12, color.data(), 4);
    g_events.push_back(e);
    return true;
}
bool end() {
    g_events.push_back({-2, {}});
    return true;
}
}  // namespace pica::sky
}  // namespace dusk

namespace {
struct view_port_class {
    f32 x_orig, y_orig, width, height;
} g_port;
struct lookat_class {
    cXyz eye;
};
struct view_class {
    f32 fovy;
    lookat_class lookat;
    Mtx44 projMtx;
    Mtx viewMtx;
    Mtx44 projViewMtx;
};
struct camera_class {
    view_class view;
    struct {
        f32 TrimHeight() { return 0.0f; }
    } mCamera;
} g_camera;
using camera_process_class = camera_class;
struct dKankyo_sun_Packet {
    cXyz mPos[1];
    f32 mSunAlpha;
};
struct dScnKy_env_light_c {
    dKankyo_sun_Packet* mpSunPacket;
    dKankyo_vrkumo_Packet* mpVrkumoPacket;
    f32 daytime, mVrkumoStrength;
    u8 hide_vrbox;
    GXColorS10 vrbox_kumo_top_col, vrbox_kumo_bottom_col;
} g_env_light;
struct dStage_FileList_dt_c {};
struct {
    dStage_FileList_dt_c* getFileListInfo() { return nullptr; }
} g_room;
struct mDoGph_gInf_c {
    static inline f32 minX, width;
    static f32 getMinXF() { return minX; }
    static f32 getWidthF() { return width; }
};
const char* g_stage;
bool g_dark, g_event;
int g_stay;

dScnKy_env_light_c* dKy_getEnvlight() { return &g_env_light; }
camera_class* dComIfGp_getCamera(int) { return &g_camera; }
view_class* dComIfGd_getView() { return &g_camera.view; }
view_port_class* dComIfGd_getViewport() { return &g_port; }
Mtx44* dComIfGd_getProjViewMtx() { return &g_camera.view.projViewMtx; }
const char* dComIfGp_getStartStageName() { return g_stage; }
int dComIfGp_roomControl_getStayNo() { return g_stay; }
auto* dComIfGp_roomControl_getStatusRoomDt(int) { return &g_room; }
f32 dStage_FileList_dt_SeaLevel(dStage_FileList_dt_c*) { return 0.0f; }
BOOL dComIfGp_event_runCheck() { return g_event; }
u8 dKy_darkworld_check() { return g_dark; }
bool kyrFormerWeather() { return g_former; }
bool beginNativeWorldPass(bool* queued) { return *queued = true; }
void endNativeWorldPass(bool) {}
void cMtx_multVec(const Mtx m, const Vec* in, Vec* out) { MTXMultVec(m, in, out); }
#define FB_WIDTH (608)
#define FB_HEIGHT (448)
#include "cut_project.inc"
#include "cut_rad2s.inc"
f32 cM_fsin(f32 x) { return JMASSin(cM_rad2s(x)); }
#include "cut_clouds.inc"

struct {
    unsigned long long drawn, clouds, turns, depth, mirrored;
} totals;

void world(unsigned long long seed) {
    Random r(seed);
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
    static const char* const stages[] = {"D_MN08", "F_SP121", "F_SP127", "D_MN07A", "F_SP103", "D_MN07", "F_SP122"};
    static dKankyo_vrkumo_Packet packet;
    dKankyo_sun_Packet sun;
    g_stage = stages[r.below(7)];
    g_stay = r.below(2);
    g_dark = r.below(3) == 0;
    g_event = r.below(4) == 0;
    dusk::game_clock::g_frames = r.below(3) == 0 ? real(0.5f, 2.0f) : 1.0f;
    g_env_light = {&sun, &packet, real(0, 360), r.below(3) == 0 ? 0.0f : real(0, 1), 0,
                   {s16(r.below(256)), s16(r.below(256)), s16(r.below(256)), 255},
                   {s16(r.below(256)), s16(r.below(256)), s16(r.below(256)), 255}};

    view_class& view = g_camera.view;
    const f32 far = r.below(4) == 0 ? 90000.0f : 5000.0f;
    const cXyz eye(real(-far, far), real(-200, 6000), real(-far, far));
    view.lookat.eye = eye;
    // Now and then the view stands beside the camera's eye.
    cXyz stand = eye;
    if (r.below(6) == 0) stand.x += real(-9000, 9000);
    // The view: turns about Y, X and Z, and the eye at its origin.
    const f32 yaw = real(-3.1416f, 3.1416f), pitch = r.below(4) == 0 ? real(-1.57f, 1.57f) : real(-0.5f, 0.3f);
    const f32 roll = r.below(4) == 0 ? real(-0.5f, 0.5f) : 0.0f;
    const f32 cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch), cr = std::cos(roll), sr = std::sin(roll);
    const f32 flat[3][3] = {{cy, 0, -sy}, {sp * sy, cp, sp * cy}, {cp * sy, -sp, cp * cy}};
    for (int j = 0; j < 3; j++) {
        view.viewMtx[0][j] = cr * flat[0][j] - sr * flat[1][j];
        view.viewMtx[1][j] = sr * flat[0][j] + cr * flat[1][j];
        view.viewMtx[2][j] = flat[2][j];
    }
    for (auto& row : view.viewMtx) row[3] = -(row[0] * stand.x + row[1] * stand.y + row[2] * stand.z);
    view.fovy = r.below(10) == 0 ? real(10, 45) : real(41, 100);
    std::memset(view.projMtx, 0, sizeof(view.projMtx));
    const f32 cotangent = 1.0f / std::tan(view.fovy * 0.5f * 3.14159265f / 180.0f);
    view.projMtx[0][0] = cotangent / real(1.2f, 1.8f);
    view.projMtx[1][1] = cotangent;
    if (r.below(10) == 0) view.projMtx[0][2] = real(-0.3f, 0.3f);
    view.projMtx[2][2] = -0.0001f;
    view.projMtx[2][3] = -1.0f;
    view.projMtx[3][2] = -1.0f;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            f32 sum = j == 3 ? view.projMtx[i][3] : 0.0f;
            for (int k = 0; k < 3; k++) sum += view.projMtx[i][k] * view.viewMtx[k][j];
            view.projViewMtx[i][j] = sum;
        }
    }
    g_port = {0, 0, 608, 448};
    if (r.below(5) == 0) g_port = {real(-40, 40), real(-30, 30), real(400, 608), real(300, 448)};
    mDoGph_gInf_c::width = r.below(2) ? 746.67f : 608.0f;
    mDoGph_gInf_c::minX = (608.0f - mDoGph_gInf_c::width) * 0.5f;
    // The sun before the camera half the time: the clouds are first drawn into the depth buffer.
    const f32 ahead = r.below(2) ? -8000.0f : 8000.0f;
    for (int i = 0; i < 3; i++) (&sun.mPos[0].x)[i] = (&eye.x)[i] + ahead * view.viewMtx[2][i];
    sun.mSunAlpha = real(-0.2f, 1);

    const f32 ground = real(-7000, 2500), rise = real(0, 2500);
    const bool sparse = r.below(3) == 0;
    for (int k = 0; k < 100; k++) {
        VRKUMO_EFF& cloud = packet.mVrkumoEff[k];
        const f32 angle = real(-3.1416f, 3.1416f), reach = r.below(20) == 0 ? real(0, 300) : real(3000, 18000);
        const f32 share = std::min(reach / 15000.0f, 1.0f);
        cloud.mPosition = cXyz(reach * std::sin(angle), 5.0f * k + ground + rise * (1.0f - share * share * share), reach * std::cos(angle));
        cloud.mDistFalloff = 1.0f - 0.6f * share * share * share * share;
        cloud.mHeight = 0.3f * real(-0.3f, 0.3f);
        const unsigned kind = r.below(12);
        cloud.mAlpha = sparse && k > 40 ? 0.0f : kind == 0 ? 0.0f : kind == 1 ? real(0, 2e-6f) : kind == 2 ? real(0, 2e-10f) : real(0, 1);
    }

    static f32 clock[2];
    static std::vector<Event> theirs, ours;
    GXColor color = {};
    g_events.clear();
    g_former = true;
    howa_loop_cnt = clock[0];
    drawVrkumo(view.viewMtx, color, nullptr);
    clock[0] = howa_loop_cnt;
    theirs.swap(g_events);
    g_events.clear();
    g_former = false;
    howa_loop_cnt = clock[1];
    const auto turns = g_turns;
    drawVrkumo(view.viewMtx, color, nullptr);
    clock[1] = howa_loop_cnt;
    ours.swap(g_events);

    expect(!std::memcmp(&clock[0], &clock[1], 4), "the clouds' clock", seed);
    expect(theirs.size() == ours.size(), "how many layers and quads", seed, theirs.size(), ours.size());
    for (std::size_t n = 0; n < theirs.size() && n < ours.size(); n++) {
        if (theirs[n] == ours[n]) continue;
        expect(false, "a layer or a quad", seed, n, theirs[n].kind);
        break;
    }
    unsigned layers = 0;
    for (const Event& e : ours) {
        layers += e.kind == -1;
        totals.depth += e.kind == -1 && e.bits[1];
        totals.drawn += e.kind == 1;
    }
    for (const VRKUMO_EFF& cloud : packet.mVrkumoEff) totals.clouds += cloud.mAlpha > 0.000001f ? layers : 0;
    totals.turns += g_turns - turns;
    totals.mirrored += !std::strcmp(g_stage, "D_MN08");
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long runs = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    for (unsigned long long seed = 1; seed <= runs * 20 && failures == 0; seed++) world(seed);
    std::printf("clouds: %llu quads the same in %llu skies; %llu angles turned for %llu clouds of a layer\n",
                totals.drawn, runs * 20, totals.turns, totals.clouds);
    // All the corners of a cloud take six.
    if (!totals.drawn || !totals.depth || !totals.mirrored || totals.turns * 2 > totals.clouds * 9) return 1;
    return finish();
}
