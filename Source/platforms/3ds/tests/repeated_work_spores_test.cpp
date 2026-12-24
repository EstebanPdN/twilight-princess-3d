// The spores of the twilight and the palace (d_kankyo_rain.cpp dKyr_housi_move): the text as the 3DS
// compiles it, with the quick tick of those that only drift, against the original's, and cM_rad2s
// (c_math.cpp) with it. Both move their spores through the same random stages (the palace, the
// twilight, a spring, under water, the fishing hole and its petals) with the same camera, winds,
// point winds, falls of the water and random numbers; after every tick every field of every spore,
// what the packet keeps and the random numbers drawn must be the same, bit for bit.
//   repeated_work_spores_test RUNS
#include "repeated_work.hpp"
#include <cmath>
#include "SSystem/SComponent/c_xyz.h"
#include "SSystem/SComponent/c_rad2s.h"
#include "JSystem/JMath/JMATrigonometric.h"

#include "cut_types.inc"
struct dKankyo_housi_Packet {
    cXyz field_0x10;
    HOUSI_EFF mHousiEff[300];
    f32 field_0x5de8;
    s16 mHousiCount;
};
HOUSI_EFF::HOUSI_EFF() {}
HOUSI_EFF::~HOUSI_EFF() {}

namespace {
struct View {
    struct {
        cXyz eye, center;
    } lookat;
};
struct camera_class {
    View view;
};
using camera_process_class = camera_class;
struct fopAc_ac_c {
    struct {
        cXyz pos;
    } current;
};
struct {
    WIND_INFLUENCE* pntwind[30];
    dKankyo_housi_Packet* mpHousiPacket;
    int mHousiCount;
    u8 field_0xea9, camera_water_in_status, fishing_hole_season;
} g_env_light;
camera_class g_camera;
fopAc_ac_c g_player;
cXyz g_wind;
const char* g_stage;
bool g_dark, g_cutTurn;
f32 g_ground;
unsigned g_random, g_drawn;

camera_class* dComIfGp_getCamera(int) { return &g_camera; }
fopAc_ac_c* dComIfGp_getPlayer(int) { return &g_player; }
const char* dComIfGp_getStartStageName() { return g_stage; }
u8 dKy_darkworld_check() { return g_dark; }
BOOL d_krain_cut_turn_check() { return g_cutTurn; }
bool kyrFormerWeather() { return false; }
cXyz dKyw_get_wind_vecpow() { return g_wind; }
f32 dKyw_get_wind_pow() { return 0.3f; }
struct dBgS_GndChk {
    void SetPos(const cXyz*) {}
};
using dBgS_CamGndChk_Wtr = dBgS_GndChk;
struct {
    f32 GroundCross(dBgS_GndChk*) { return g_ground; }
} g_bgs;
auto& dComIfG_Bgsp() { return g_bgs; }
f32 cM_rnd() {
    g_drawn++;
    g_random = g_random * 1664525u + 1013904223u;
    return f32(g_random >> 8) / 16777216.0f;
}
f32 cM_rndF(f32 max) { return cM_rnd() * max; }
f32 cM_rndFX(f32 max) { return max * (cM_rnd() - 0.5f) * 2.0f; }
struct DOUBLE_POS {
    double x, y, z;
};
f32 cM_ssin(s16 a) { return JMASSin(a); }
#include "cut_calc.inc"

namespace console {
#include "cut_rad2s.inc"
f32 cM_fsin(f32 x) { return JMASSin(cM_rad2s(x)); }
#include "cut_winds.inc"
#include "cut_spores.inc"
}  // namespace console

#pragma push_macro("DUSK_TARGET_3DS")
#pragma push_macro("TARGET_PC")
#undef DUSK_TARGET_3DS
#undef TARGET_PC
namespace original {
#include "cut_rad2s.inc"
f32 cM_fsin(f32 x) { return JMASSin(cM_rad2s(x)); }
#include "cut_winds.inc"
#include "cut_spores.inc"
}  // namespace original
#pragma pop_macro("TARGET_PC")
#pragma pop_macro("DUSK_TARGET_3DS")

struct {
    unsigned long long spores, ticks, back, winds, petals, dark;
} totals;

void world(unsigned long long seed) {
    Random r(seed);
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; };
    static const char* const stages[] = {"D_MN08", "F_SP108", "F_SP127", "F_NW01"};
    static dKankyo_housi_Packet ours, theirs;
    std::memset(static_cast<void*>(&ours), 0, sizeof(ours));
    std::memset(static_cast<void*>(&theirs), 0, sizeof(theirs));
    g_stage = stages[r.below(4)];
    g_dark = r.below(3) == 0;
    g_env_light = {};
    g_env_light.field_0xea9 = g_dark ? 0 : r.below(3);
    g_env_light.fishing_hole_season = 1 + r.below(4);
    g_env_light.mHousiCount = r.below(5) == 0 ? 300 : 200;
    g_env_light.camera_water_in_status = r.below(2);
    g_wind = cXyz(real(-1, 1), r.below(2) ? 0.0f : real(-1, 1), real(-1, 1));
    g_random = unsigned(r.next());
    const f32 far = r.below(4) == 0 ? 100000.0f : 5000.0f;
    cXyz eye(real(-far, far), real(-200, 3000), real(-far, far));
    f32 yaw = real(-3, 3);
    WIND_INFLUENCE winds[4] = {};
    unsigned windTicks = 0;
    for (unsigned tick = 0; tick < 400; tick++) {
        // The camera stands, walks, runs or is somewhere else.
        const unsigned step = r.below(100);
        const f32 pace = step < 50 ? 0.0f : step < 80 ? 12.0f : 60.0f;
        yaw += real(-0.05f, 0.05f);
        eye.x += std::sin(yaw) * pace;
        eye.z += std::cos(yaw) * pace;
        if (r.below(150) == 0) eye.x += 3000.0f;
        g_camera.view.lookat.eye = eye;
        g_camera.view.lookat.center = cXyz(eye.x + std::sin(yaw) * 300.0f, eye.y + real(-90, 90), eye.z + std::cos(yaw) * 300.0f);
        if (r.below(200) == 0) g_camera.view.lookat.center = eye;
        g_player.current.pos = cXyz(eye.x + real(-300, 300), eye.y - 150.0f, eye.z + real(-300, 300));
        g_ground = eye.y + real(-900, 900);
        g_cutTurn = r.below(20) == 0;
        if (r.below(120) == 0) g_env_light.mHousiCount = g_env_light.mHousiCount ? 0 : 200;
        // A point wind for a while, near the spores or not, and one of the kind they do not feel.
        if (windTicks == 0 && r.below(60) == 0) windTicks = 1 + r.below(40);
        std::memset(g_env_light.pntwind, 0, sizeof(g_env_light.pntwind));
        for (unsigned w = 0; w < 4; w++) {
            WIND_INFLUENCE& wind = winds[w];
            wind.position = cXyz(eye.x + real(-900, 900), eye.y + real(-300, 300), eye.z + real(-900, 900));
            wind.mDirection = cXyz(real(-1, 1), real(-1, 1), real(-1, 1));
            wind.mRadius = real(0, 1500);
            wind.mStrength = real(-0.2f, 3);
            wind.mConstant = r.below(2);
            wind.field_0x29 = w == 3;
            if (w == 3 || (windTicks != 0 && r.below(2))) g_env_light.pntwind[r.below(30)] = &wind;
        }
        if (windTicks != 0) windTicks--;

        const unsigned before = g_random;
        g_drawn = 0;
        g_env_light.mpHousiPacket = &theirs;
        original::dKyr_housi_move();
        const unsigned after = g_random, drawn = g_drawn;
        g_random = before;
        g_env_light.mpHousiPacket = &ours;
        console::dKyr_housi_move();
        expect(g_random == after, "random numbers drawn", seed, tick);
        expect(!std::memcmp(&ours, &theirs, offsetof(dKankyo_housi_Packet, mHousiEff)), "the sphere's centre", seed, tick);
        expect(!std::memcmp(&ours.field_0x5de8, &theirs.field_0x5de8, sizeof(f32)) && ours.mHousiCount == theirs.mHousiCount,
               "what the packet keeps", seed, tick);
        for (int i = 0; i < 300; i++) {
            expect(!std::memcmp(static_cast<void*>(&ours.mHousiEff[i]), static_cast<void*>(&theirs.mHousiEff[i]), sizeof(HOUSI_EFF)), "a spore",
                   seed, tick, i);
        }
        if (failures) return;
        totals.ticks++;
        totals.spores += ours.mHousiCount;
        totals.back += drawn / 3;
        totals.winds += windTicks != 0;
        totals.petals += g_env_light.field_0xea9 == 2;
        totals.dark += g_dark;
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long runs = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    for (unsigned long long seed = 1; seed <= runs && failures == 0; seed++) world(seed);
    std::printf("spores: %llu ticks of %llu spores the same (%llu with point winds, %llu in the twilight, %llu of petals, %llu spores put back)\n",
                totals.ticks, totals.spores, totals.winds, totals.dark, totals.petals, totals.back);
    if (!totals.winds || !totals.dark || !totals.petals || !totals.back) return 1;
    return finish();
}
