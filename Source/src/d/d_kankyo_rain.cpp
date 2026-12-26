#include "d/dolzel.h" // IWYU pragma: keep

#include "JSystem/JUtility/JUTTexture.h"
#include "SSystem/SComponent/c_counter.h"
#include "SSystem/SComponent/c_math.h"
#include "SSystem/SComponent/c_rad2s.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_demo.h"
#include "d/d_kankyo_rain.h"
#include "f_op/f_op_camera_mng.h"
#include "f_op/f_op_kankyo_mng.h"
#include "m_Do/m_Do_graphic.h"
#include "m_Do/m_Do_lib.h"
#include <cstring>
#include "helpers/platform_features.h"
#include "helpers/native_gx_free.h"
#if defined(DUSK_TARGET_3DS)
#if defined(DUSK_PICA_GAME_DRAW)
#include "d/d_native_fx.h"
#include "d/d_native_logic.h"
#include "../../platforms/3ds/runtime/side_job.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include "../../platforms/3ds/native/model_profile.hpp"
#endif
#else
#include "helpers/native_mist_batch.h"
#include "helpers/native_weather_quad.h"
#include "../../platforms/3ds/runtime/texture_resources.hpp"
#include "../../platforms/3ds/runtime/gx_state.hpp"
#include "../../platforms/3ds/runtime/gx_profile.hpp"
#include "../../platforms/3ds/runtime/gx_stream.hpp"
#include "../../platforms/3ds/runtime/perf_features.hpp"
#endif
#include <cmath>
#include <cstdio>
#if !defined(DUSK_PICA_GAME_DRAW)
// Raw stream bytes and the end of a primitive, in their place among the GX
// calls (the second painter: runtime/gx_front_wrap.cpp).
extern "C" void duskNativeStreamWrite(const void* data, unsigned size);
extern "C" void duskNativeStreamFinish(void);


static bool nativeMistBatches() {
    static const bool enabled = [] {
        if (auto* file = std::fopen("sdmc:/3ds/zeldatp/mist-batch-off.txt", "rb")) {
            std::fclose(file);
            return false;
        }
        return true;
    }();
    return enabled;
}

static void drawNativeSnowQuad(const cXyz (&corners)[4], GXColor color, f32 scale, const Vec& offset) {
    NativeWeatherQuad quad;
    quad.setTranslated(corners, color, {scale * offset.x, scale * offset.y, scale * offset.z});
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    duskNativeStreamWrite(&quad, sizeof(quad));
    GXEnd();
}

// features.txt `weatherbatch` (perf_features.hpp More::weatherBatch): the snow
// flakes of dKyr_drawSnow and the rain streaks of dKyr_drawRain are sent 32
// quads to a GX_QUADS list. Off: one list per quad, as before (snow:
// drawNativeSnowQuad; rain: GXBegin, twelve scalar vertex calls, GXEnd).
// Game thread only (the painter).
struct KyrWeatherBatch {
    const bool on;
    KyrWeatherBatch() : on(dusk::native::features::on(dusk::native::features::More::weatherBatch)) {}
    void draw(const cXyz (&corners)[4], GXColor color, f32 scale, const Vec& offset) {
        if (!on) {
            drawNativeSnowQuad(corners, color, scale, offset);
            return;
        }
        // The same corner sums as drawNativeSnowQuad.
        if (quads().add(corners, color, {scale * offset.x, scale * offset.y, scale * offset.z})) {
            flush();
        }
    }
    // Rain (switch on only): the corners moved by `offset`, as the scalar
    // calls write them (corner + offset, colour, texture corners 0/0xFF).
    void drawTranslated(const cXyz (&corners)[4], GXColor color, const Vec& offset) {
        if (quads().add(corners, color, offset)) {
            flush();
        }
    }
    void flush() {
        quads().flush([](const NativeWeatherQuad* batch, unsigned count) {
            GXBegin(GX_QUADS, GX_VTXFMT0, u16(4 * count));
            duskNativeStreamWrite(batch, unsigned(sizeof(NativeWeatherQuad) * count));
            GXEnd();
        });
    }
    // 2,560 bytes: kept off the game thread's stack.
    static NativeWeatherQuadBatch<32>& quads() {
        static NativeWeatherQuadBatch<32> batch;
        return batch;
    }
};
#endif

#if defined(DUSK_PICA_GAME_DRAW)
// The weather quads drawn natively: corners (plus an offset) with one vertex
// colour and the effects' texture corners 0/0xFF (8 fraction bits), sent 32
// quads to a draw with the effect's material.
// 384 corners per draw (game_draw.cpp drawFlat asserts that such a record
// fits its queue record), written in place (every build since
// 094). The same quads in the same order with the same material.
struct KyrNativeQuads {
    static constexpr u32 storeCorners = 384;
    const dnativefx::Effect& fx;
    u32 count = 0;
    const u32 limit = storeCorners;
    explicit KyrNativeQuads(const dnativefx::Effect& effect) : fx(effect) {}
    ~KyrNativeQuads() { flush(); }
    // `last`: the far texture coordinate (GXTexCoord2s16 with 8 fraction bits).
    void add(const cXyz (&c)[4], GXColor color, const Vec& offset, f32 last = 255 / 256.0f) {
        const f32 uv[4][2] = {{0, 0}, {last, 0}, {last, last}, {0, last}};
        const u32 rgba = (u32(color.r) << 24) | (u32(color.g) << 16) | (u32(color.b) << 8) | color.a;
        for (int i = 0; i < 4; i++) {
            corners()[count++] = {c[i].x + offset.x, c[i].y + offset.y, c[i].z + offset.z, rgba, uv[i][0], uv[i][1]};
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++dusk::pica::profile::weatherTimes.quads;
#endif
        if (count >= limit) {
            flush();
        }
    }
    void flush() {
        if (count != 0) {
#if defined(DUSK_GAME_DIAGNOSTICS)
            auto& w = dusk::pica::profile::weatherTimes;
            const std::uint64_t start = dusk::pica::profile::weatherTimers ? dusk::native::gxProfileTick() : 0;
#endif
            fx.draw(corners(), count, j2dnative::Primitive::quads);
            count = 0;
#if defined(DUSK_GAME_DIAGNOSTICS)
            ++w.draws;
            if (start != 0) {
                w.flush += dusk::native::gxProfileTick() - start;
            }
#endif
        }
    }
    static j2dnative::Corner* corners() {
        static j2dnative::Corner store[storeCorners];
        return store;
    }
};
extern void mDoExt_nativeWorldFog(dusk::pica::LinearFog& fog);
// KyrWeatherBatch's interface (snow) for the native quads.
struct KyrNativeWeatherBatch {
    const bool on = true;
    KyrNativeQuads quads;
    explicit KyrNativeWeatherBatch(const dnativefx::Effect& fx) : quads(fx) {}
    void draw(const cXyz (&corners)[4], GXColor color, f32 scale, const Vec& offset) {
        quads.add(corners, color, {scale * offset.x, scale * offset.y, scale * offset.z});
    }
    void flush() { quads.flush(); }
};
// The dark mist's quads (dKyr_evil_draw, dKyr_evil_draw2) as billboards
// (native/billboards.hpp). The original turns (+-size, +-size, 0) by camMtx
// into four world corners per quad and the transform unit takes them to view
// space. The same corners in view space are
//   view * centre + origin + size * (sx * axisX + sy * axisY)
// with axisX, axisY the view's rotation of camMtx's first two columns and
// origin its rotation of camMtx's translation: one product per quad here,
// a 28-byte record, and the corners written by the drawing side. The
// corner order, texture corners, colour, material and draw splits are the
// original quads'. A batch the native path refuses is drawn as corners.
// Measured (B of the A/B "weather"): the mist's flat draws 12.4 -> 2.8 ms
// a picture in 205, the game thread -9.6 ms (206 -4.2, 208 -1.4), the
// same pictures; every build since. The snow flakes lean (snow
// 7.6 -> 3.2 ms a picture in 167, the game thread -5.7 ms, 161 -4.4, 164
// -1.5, the same pictures; every build since). `on` false: the caller draws its
// corners as before. `corner`: each corner's (sx, sy, sk, st) in camMtx's
// space, the local corner (sx * size, sy * size + sk * skew, st * turn)
// (null: the mist's corners, no lean, no turn).
struct KyrNativeBillboards {
    static constexpr u32 capacity = 256;
    const dnativefx::Effect& fx;
    const bool on;
    const f32 (*const corner)[4];
    u32 count = 0;
    f32 axisX[3], axisY[3], axisZ[3], origin[3];
    KyrNativeBillboards(const dnativefx::Effect& effect, const Mtx camMtx, f32 last, bool wanted = true,
                        const f32 (*corners)[4] = nullptr)
        : fx(effect), on(wanted && effect.view != nullptr), corner(corners) {
        st[0][0] = 0.0f; st[0][1] = 0.0f;
        st[1][0] = last; st[1][1] = 0.0f;
        st[2][0] = last; st[2][1] = last;
        st[3][0] = 0.0f; st[3][1] = last;
        if (!on) {
            return;
        }
        const f32 (*m)[4] = fx.view;
        for (int r = 0; r < 3; r++) {
            axisX[r] = m[r][0] * camMtx[0][0] + m[r][1] * camMtx[1][0] + m[r][2] * camMtx[2][0];
            axisY[r] = m[r][0] * camMtx[0][1] + m[r][1] * camMtx[1][1] + m[r][2] * camMtx[2][1];
            axisZ[r] = m[r][0] * camMtx[0][2] + m[r][1] * camMtx[1][2] + m[r][2] * camMtx[2][2];
        }
        originOf(m, camMtx, origin);
    }
    // The view-space origin of the frame and a record, also for the mist's
    // particles prepared on core 3 (the same operations).
    static void originOf(const f32 (*m)[4], const Mtx camMtx, f32 (&origin)[3]) {
        for (int r = 0; r < 3; r++) {
            origin[r] = m[r][0] * camMtx[0][3] + m[r][1] * camMtx[1][3] + m[r][2] * camMtx[2][3] + m[r][3];
        }
    }
    static void fill(dusk::pica::Billboard& b, const f32 (*m)[4], const f32 (&origin)[3], const cXyz& c, f32 size,
                     GXColor color, f32 skew) {
        b.centre = {m[0][0] * c.x + m[0][1] * c.y + m[0][2] * c.z + origin[0],
                    m[1][0] * c.x + m[1][1] * c.y + m[1][2] * c.z + origin[1],
                    m[2][0] * c.x + m[2][1] * c.y + m[2][2] * c.z + origin[2]};
        b.size = size;
        b.skew = skew;
        b.turn = 0.0f;
        b.color = {color.r, color.g, color.b, color.a};
    }
    ~KyrNativeBillboards() { flush(); }
    // The candidate of the A/B "weather" (diagnostic builds; none elsewhere).
    static bool candidate() {
#if defined(DUSK_GAME_DIAGNOSTICS)
        return dusk::pica::profile::weatherCandidate;
#else
        return false;
#endif
    }
    void add(const cXyz& c, f32 size, GXColor color, f32 skew = 0.0f) {
        fill(store()[count++], fx.view, origin, c, size, color, skew);
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++dusk::pica::profile::weatherTimes.quads;
#endif
        if (count == capacity) {
            flush();
        }
    }
    // A record add() would have made (the mist's prepared particles).
    void addPrepared(const dusk::pica::Billboard& b) {
        store()[count++] = b;
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++dusk::pica::profile::weatherTimes.quads;
#endif
        if (count == capacity) {
            flush();
        }
    }
    void flush() {
        if (count == 0) {
            return;
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        auto& w = dusk::pica::profile::weatherTimes;
        const std::uint64_t start = dusk::pica::profile::weatherTimers ? dusk::native::gxProfileTick() : 0;
#endif
        if (!send() && (!drawable() || !send())) {
            corners();
        }
        count = 0;
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++w.draws;
        if (start != 0) {
            w.flush += dusk::native::gxProfileTick() - start;
        }
#endif
    }
    bool send() {
        return j2dnative::drawWorldBillboards(fx.program, axisX, axisY, axisZ, st, corner, store(), count, fx.fog);
    }
    // One quad without a place refuses its whole group (a flake of
    // D_MN11 R9 sent 256 others one by one, 800 draws and 12 ms a picture):
    // such quads, which no picture shows, are left out. False: the group had
    // none, so it was refused for another reason.
    bool drawable() {
        dusk::pica::BillboardFrame frame;
        frame.axisX = {axisX[0], axisX[1], axisX[2]};
        frame.axisY = {axisY[0], axisY[1], axisY[2]};
        frame.axisZ = {axisZ[0], axisZ[1], axisZ[2]};
        const u32 kept = dusk::pica::billboards::keepValid(frame, store(), count);
#if defined(DUSK_GAME_DIAGNOSTICS)
        dusk::pica::profile::weatherRefusals.leftOut += count - kept;
#endif
        const bool some = kept != count;
        count = kept;
        return some;
    }
    // Refused: the same quads as view-space corners through drawWorld (it
    // counts why it refuses them, if it does), as many to a draw as the
    // weather's other quads.
    void corners() {
        static const f32 identity[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
        static const f32 mist[4][4] = {{-1, 1, 0, 0}, {1, 1, 0, 0}, {1, -1, 0, 0}, {-1, -1, 0, 0}};
        const f32 (*signs)[4] = corner != nullptr ? corner : mist;
        // The store of KyrNativeQuads: no caller of the boards has quads there.
        j2dnative::Corner* const out = KyrNativeQuads::corners();
        u32 n = 0;
        for (u32 q = 0; q < count; q++) {
            const dusk::pica::Billboard& b = store()[q];
            const u32 rgba = (u32(b.color[0]) << 24) | (u32(b.color[1]) << 16) | (u32(b.color[2]) << 8) | b.color[3];
            for (int k = 0; k < 4; k++) {
                const f32 x = signs[k][0] * b.size, y = signs[k][1] * b.size + signs[k][2] * b.skew;
                const f32 z = signs[k][3] * b.turn;
                out[n++] = {b.centre[0] + x * axisX[0] + y * axisY[0] + z * axisZ[0],
                            b.centre[1] + x * axisX[1] + y * axisY[1] + z * axisZ[1],
                            b.centre[2] + x * axisX[2] + y * axisY[2] + z * axisZ[2], rgba, st[k][0], st[k][1]};
            }
            if (n == KyrNativeQuads::storeCorners || q + 1 == count) {
                j2dnative::drawWorld(fx.program, identity, out, n, j2dnative::Primitive::quads, fx.fog);
                n = 0;
            }
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        dusk::pica::profile::weatherRefusals.asCorners += count;
#endif
    }
    static dusk::pica::Billboard* store() {
        static dusk::pica::Billboard quads[capacity];
        return quads;
    }
    f32 st[4][2];
};
#endif

#endif

#if TARGET_PC
#include "dusk/game_clock.h"
#if !defined(DUSK_TARGET_3DS)
#include "dusk/interp/frame_interpolation.h"
#include "dusk/interp/samples.h"
#include "dusk/interp/user_interface.h"
#endif
#include "dusk/version.hpp"

#if !defined(DUSK_TARGET_3DS)
namespace {
dusk::interp::Samples<cXyz> s_rain;
dusk::interp::Samples<cXyz> s_snow_pos;
dusk::interp::Samples<cXyz> s_snow_base;
dusk::interp::Samples<cXyz> s_housi_world;
dusk::interp::Samples<cXyz> s_housi_scale;
dusk::interp::Samples<cXyz> s_cloud;
dusk::interp::Samples<cXyz> s_vrkumo;
}  // namespace

namespace dusk::interp {
void clear_weather_samples() {
    s_rain = {};
    s_snow_pos = {};
    s_snow_base = {};
    s_housi_world = {};
    s_housi_scale = {};
    s_cloud = {};
    s_vrkumo = {};
}
}  // namespace dusk::interp
#endif
#endif

#if defined(DUSK_TARGET_3DS)
// The control of the A/B "weatherwork" (diagnostic builds; none elsewhere): the former work.
static bool kyrFormerWeather() {
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
    return dusk::pica::profile::weatherFormer;
#else
    return false;
#endif
}
#endif

static void vectle_calc(DOUBLE_POS* i_pos, cXyz* o_out) {
    double s = sqrt(i_pos->x * i_pos->x + i_pos->y * i_pos->y + i_pos->z * i_pos->z);

    if (s != 0.0) {
        o_out->x = i_pos->x / s;
        o_out->y = i_pos->y / s;
        o_out->z = i_pos->z / s;
    } else {
        o_out->x = 0.0;
        o_out->y = 0.0;
        o_out->z = 0.0;
    }
}

static void get_vectle_calc(cXyz* i_vecA, cXyz* i_vecB, cXyz* o_out) {
    DOUBLE_POS pos;
    pos.x = i_vecB->x - i_vecA->x;
    pos.y = i_vecB->y - i_vecA->y;
    pos.z = i_vecB->z - i_vecA->z;

    vectle_calc(&pos, o_out);
}

void dKyr_get_vectle_calc(cXyz* i_vecA, cXyz* i_vecB, cXyz* o_out) {
    get_vectle_calc(i_vecA, i_vecB, o_out);
}

static void dKy_set_eyevect_calc(camera_class* i_camera, Vec* o_out, f32 param_2, f32 param_3) {
    cXyz calc;
    get_vectle_calc(&i_camera->view.lookat.eye, &i_camera->view.lookat.center, &calc);
    o_out->x = i_camera->view.lookat.eye.x + calc.x * param_2;
    o_out->y = (i_camera->view.lookat.eye.y + calc.y * param_3) - 200.0f;
    o_out->z = i_camera->view.lookat.eye.z + calc.z * param_2;
}

void dKy_set_eyevect_calc2(camera_class* i_camera, Vec* o_out, f32 param_2, f32 param_3) {
    cXyz calc;
    DOUBLE_POS pos;

    pos.x = i_camera->view.lookat.center.x - i_camera->view.lookat.eye.x;
    if (param_3 != 0.0f) {
        pos.y = i_camera->view.lookat.center.y - i_camera->view.lookat.eye.y;
    } else {
        pos.y = 0.0f;
    }
    pos.z = i_camera->view.lookat.center.z - i_camera->view.lookat.eye.z;

    vectle_calc(&pos, &calc);

    o_out->x = i_camera->view.lookat.eye.x + calc.x * param_2;
    o_out->y = i_camera->view.lookat.eye.y + calc.y * param_3;
    o_out->z = i_camera->view.lookat.eye.z + calc.z * param_2;

    if (param_3 == 0.0f) {
        o_out->y = 0.0f;
    }
}

#if !defined(DUSK_PICA_GAME_DRAW)
static void dKyr_set_btitex_common(TGXTexObj* i_obj, ResTIMG* i_img, GXTexMapID i_mapID) {
#ifdef TARGET_PC
    i_obj->reset();
#endif
    GXInitTexObj(i_obj, (&i_img->format + i_img->imageOffset), i_img->width, i_img->height,
                 (GXTexFmt)i_img->format, (GXTexWrapMode)i_img->wrapS, (GXTexWrapMode)i_img->wrapT,
                 (GXBool)(i_img->mipmapCount > 1));

    GXInitTexObjLOD(i_obj, (GXTexFilter)i_img->minFilter, (GXTexFilter)i_img->magFilter,
                    i_img->minLOD * 0.125f, i_img->maxLOD * 0.125f, i_img->LODBias * 0.01f,
                    (GXBool)i_img->biasClamp, (GXBool)i_img->doEdgeLOD,
                    (GXAnisotropy)i_img->maxAnisotropy);

#if defined(DUSK_TARGET_3DS)
    dusk::native::gx::Texture metadata;
    dusk::native::gx::queryTextureObject(i_obj,metadata);
    if(!dusk::native::retainArchiveTextureForLifetime(i_img,metadata.handle))
        OSPanic(__FILE__,__LINE__,"Native weather texture: %s",dusk::native::textureResourceFailure());
#endif
    GXLoadTexObj(i_obj, i_mapID);
}

static void dKyr_set_btitex(TGXTexObj* i_obj, ResTIMG* i_img) {
    dKyr_set_btitex_common(i_obj, i_img, GX_TEXMAP0);
}

#if TARGET_PC
template <int N>
struct CachedTexObjs {
    TGXTexObj texObj[N];
    ResTIMG* timg[N] = {};
};

template <int N>
static GXTexObj* load_cached_tex(CachedTexObjs<N>& cache, ResTIMG* img, GXTexMapID mapID) {
    for (int i = 0; i < N; i++) {
        if (img != nullptr && cache.timg[i] == img) {
#if defined(DUSK_TARGET_3DS)
            // Revalidate the archive lifetime and current BTI metadata even
            // if a later stage reuses an old archive's address.
            dKyr_set_btitex_common(&cache.texObj[i], img, mapID);
#else
            GXLoadTexObj(&cache.texObj[i], mapID);
#endif
            return &cache.texObj[i];
        }
    }

    int slot = 0;
    for (int i = 0; i < N; i++) {
        if (cache.timg[i] == nullptr) {
            slot = i;
            break;
        }
    }

    if (cache.timg[slot] != nullptr) {
        cache.texObj[slot].reset();
    }
    cache.timg[slot] = img;
    dKyr_set_btitex_common(&cache.texObj[slot], img, mapID);
    return &cache.texObj[slot];
}
#endif
#endif

#if TARGET_PC
static void dKyr_place_sun(camera_class* camera, cXyz* o_sunpos) {
    cXyz lightDir;
    u32 stage_type = dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());
    if (g_env_light.base_light.mColor.r == 0 && stage_type != ST_ROOM) {
        dKyr_get_vectle_calc(&camera->view.lookat.eye, &g_env_light.base_light.mPosition,
                             &lightDir);
    } else {
        dKyr_get_vectle_calc(&camera->view.lookat.eye, &g_env_light.sun_light_pos, &lightDir);
    }
    o_sunpos->x = camera->view.lookat.eye.x + 8000.0f * lightDir.x;
    o_sunpos->y = camera->view.lookat.eye.y + 8000.0f * lightDir.y;
    o_sunpos->z = camera->view.lookat.eye.z + 8000.0f * lightDir.z;
}

static void dKyr_place_lenzflare(camera_class* camera, cXyz* sunpos, cXyz* o_positions) {
    cXyz eyeVect;
    cXyz sunDirSmth;
    cXyz camFwd;

    dKy_set_eyevect_calc(camera, &eyeVect, 4000.0f, 4000.0f);
    dKyr_get_vectle_calc(&eyeVect, sunpos, &sunDirSmth);
    o_positions[0] = *sunpos;
    o_positions[1] = *sunpos;

    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camFwd);

    for (int i = 2; i < 8; i++) {
        if (i == 2) {
            f32 size = 250.0f + 600.0f * sunDirSmth.abs(camFwd);
            o_positions[i].x = sunpos->x - sunDirSmth.x * size * i;
            o_positions[i].y = sunpos->y - sunDirSmth.y * size * i;
            o_positions[i].z = sunpos->z - sunDirSmth.z * size * i;
        } else {
            f32 size = 250.0f + 110.0f * sunDirSmth.abs(camFwd);
            o_positions[i].x = sunpos->x - (4100.0f * sunDirSmth.x + sunDirSmth.x * size * i);
            o_positions[i].y = sunpos->y - (4100.0f * sunDirSmth.y + sunDirSmth.y * size * i);
            o_positions[i].z = sunpos->z - (4100.0f * sunDirSmth.z + sunDirSmth.z * size * i);
        }
    }
}
#endif

void dKyr_lenzflare_move() {
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    camera_process_class* camera = dComIfGp_getCamera(0);

#if !TARGET_PC
    cXyz eyeVect;
    cXyz field_0x3c;
    cXyz sunDirSmth;
    cXyz camFwd;
#endif

    if (sun_packet->mVisibility < 0.0001f) {
        return;
    }

#if TARGET_PC
    dKyr_place_lenzflare(camera, sun_packet->mPos, lenz_packet->mPositions);
#else
    dKy_set_eyevect_calc(camera, &eyeVect, 4000.0f, 4000.0f);
    dKyr_get_vectle_calc(&eyeVect, sun_packet->mPos, &sunDirSmth);
    lenz_packet->mPositions[0] = sun_packet->mPos[0];
    lenz_packet->mPositions[1] = sun_packet->mPos[0];
#endif

    cXyz vect;
    cXyz proj;
    cXyz center;
    mDoLib_project(lenz_packet->mPositions, &proj);

    center.x = FB_WIDTH / 2;
    center.y = FB_HEIGHT / 2;
    center.z = 0.0f;
    dKyr_get_vectle_calc(&center, &proj, &vect);

    lenz_packet->field_0x94 = cM_atan2s(vect.x, vect.y);
    lenz_packet->field_0x94 *= S2DEG_CONSTANT;  // convert from short angle to degrees
    lenz_packet->field_0x94 += 180.0f;

#if !TARGET_PC
    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camFwd);

    for (int i = 2; i < 8; i++) {
        if (i == 2) {
            f32 size = 250.0f + 600.0f * sunDirSmth.abs(camFwd);
            lenz_packet->mPositions[i].x = sun_packet->mPos[0].x - sunDirSmth.x * size * i;
            lenz_packet->mPositions[i].y = sun_packet->mPos[0].y - sunDirSmth.y * size * i;
            lenz_packet->mPositions[i].z = sun_packet->mPos[0].z - sunDirSmth.z * size * i;
        } else {
            f32 size = 250.0f + 110.0f * sunDirSmth.abs(camFwd);
            lenz_packet->mPositions[i].x = sun_packet->mPos[0].x - (4100.0f * sunDirSmth.x + sunDirSmth.x * size * i);
            lenz_packet->mPositions[i].y = sun_packet->mPos[0].y - (4100.0f * sunDirSmth.y + sunDirSmth.y * size * i);
            lenz_packet->mPositions[i].z = sun_packet->mPos[0].z - (4100.0f * sunDirSmth.z + sunDirSmth.z * size * i);
        }
    }
#endif
}

static BOOL dKyr_moon_arrival_check() {
    BOOL rv = FALSE;
    if (g_env_light.daytime > 285.0f || g_env_light.daytime < 67.5f) {
        rv = TRUE;
    }
    return rv;
}

void dKyr_sun_move() {
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    camera_process_class* camera_p2 = dComIfGp_getCamera(0);
    camera_process_class* camera = dComIfGp_getCamera(0);
    cXyz lightDir;

    f32 pulse_pos;
    f32 sun_parcent = 0.0f;

    static f32 S_parcent_bak = 0.0f;

    u8 numPointsVisible = 0;
    u8 numCenterPointsVisible = 0;
    s32 numPointsCulled = 0;

    u32 stage_type = dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());

#if TARGET_PC
    dKyr_place_sun(camera_p2, &sun_packet->mPos[0]);
    dKyr_get_vectle_calc(&camera_p2->view.lookat.eye, &sun_packet->mPos[0], &lightDir);
#else
    if (g_env_light.base_light.mColor.r == 0 && stage_type != ST_ROOM) {
        dKyr_get_vectle_calc(&camera_p2->view.lookat.eye, &g_env_light.base_light.mPosition,
                             &lightDir);
    } else {
        dKyr_get_vectle_calc(&camera_p2->view.lookat.eye, &g_env_light.sun_light_pos, &lightDir);
    }

    sun_packet->mPos[0].x = camera_p2->view.lookat.eye.x + 8000.0f * lightDir.x;
    sun_packet->mPos[0].y = camera_p2->view.lookat.eye.y + 8000.0f * lightDir.y;
    sun_packet->mPos[0].z = camera_p2->view.lookat.eye.z + 8000.0f * lightDir.z;
#endif

    f32 horizon_y = (sun_packet->mPos[0].y - camera_p2->view.lookat.eye.y) / 8000.0f;
    if (horizon_y < 0.0f) {
        horizon_y = 0.0f;
    }

    if (horizon_y >= 1.0f) {
        horizon_y = 1.0f;
    }

    horizon_y = 1.0f - horizon_y;
    horizon_y *= horizon_y;
    pulse_pos = 1.0f - horizon_y;

    if (dComIfGp_getStage()->getStagInfo() != NULL) {
        dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());
    }

    if (sun_packet->field_0x28) {
        sun_packet->field_0x28--;
    }

    sun_packet->field_0x29 = 0;

    if (g_env_light.daytime > 77.5f && g_env_light.daytime < 285.0f && dKy_rain_check() < 20 &&
        strcmp(dComIfGp_getStartStageName(), "F_SP200") != 0 &&
        strcmp(dComIfGp_getStartStageName(), "D_MN09B") != 0)
    {
        f32 border_y = 0.0f;
        cLib_addCalc(&sun_packet->mSunAlpha, 1.0f, 0.05f, 0.1f, 0.00001f);

        if (camera != NULL) {
            border_y = camera->mCamera.TrimHeight();
        }

        cXyz proj;
        mDoLib_project(sun_packet->mPos, &proj);

        for (int i = 0; i < 5; i++) {
            cXyz chkpnt = proj;

            static f32 const sun_chkpnt[5][2] = {
                {0.0f, 0.0f},
                {-10.0f, -20.0f},
                {10.0f, 20.0f},
                {-20.0f, 10.0f},
                {20.0f, -10.0f},
            };
            chkpnt.x -= sun_chkpnt[i][0];
            chkpnt.y -= sun_chkpnt[i][1];

            if (chkpnt.x > 0.0f && chkpnt.x < FB_WIDTH && chkpnt.y > border_y && chkpnt.y < 458.0f - border_y) {
                if (sun_packet->field_0x44[i] >= 0xFFFFFF) {
                    numPointsVisible++;
                    if (i == 0) {
                        numCenterPointsVisible++;
                    }
                }
                dComIfGd_peekZ(chkpnt.x, chkpnt.y, sun_packet->field_0x44 + i);
            } else {
                sun_packet->field_0x44[i] = 0;
                numPointsCulled++;
            }
        }

        if (numPointsCulled != 0 && numPointsVisible != 0 && numCenterPointsVisible != 0) {
            numCenterPointsVisible = 1;
            numPointsVisible = 5;
        }

        if (numPointsVisible != 0) {
            if (sun_packet->field_0x28 < 5) {
                sun_packet->field_0x28 += 2;
            }
            sun_packet->field_0x29 = 1;
        }

        lenz_packet->field_0x84 = lenz_packet->field_0x8c;
        lenz_packet->field_0x88 = lenz_packet->field_0x90;
        lenz_packet->field_0x8c = 1000000000.0f; // This is not G_CM3D_F_INF
        lenz_packet->field_0x90 = 0.0f;

        cXyz center;
        center.x = FB_WIDTH / 2;
        center.y = FB_HEIGHT / 2;
        center.z = 0.0f;

        lenz_packet->mDistFalloff = center.abs(proj);
        lenz_packet->mDistFalloff /= 450.0f;
        if (lenz_packet->mDistFalloff > 1.0f) {
            lenz_packet->mDistFalloff = 1.0f;
        }
        lenz_packet->mDistFalloff = 1.0f - lenz_packet->mDistFalloff;
        sun_parcent = lenz_packet->mDistFalloff * lenz_packet->mDistFalloff;
        lenz_packet->mDistFalloff = 1.0f - sun_parcent;
    } else {
        cLib_addCalc(&sun_packet->mSunAlpha, 0.0f, 0.1f, 0.05f, 0.001f);
        numPointsVisible = 0;
        sun_packet->field_0x28 = 0;
        sun_packet->field_0x29 = 0;
    }

    if (g_env_light.mColpatWeather != 0 || g_env_light.mSnowCount > 10) {
        numCenterPointsVisible = 0;
        numPointsVisible = 0;
    }

    if (stage_type == ST_ROOM) {
        numCenterPointsVisible = 0;
        numPointsVisible = 0;
    }

    if (numCenterPointsVisible != 0) {
        if (numPointsVisible == 4) {
            cLib_addCalc(&sun_packet->mVisibility, 1.0f, 0.5f, 0.5f, 0.01f);
        } else {
            cLib_addCalc(&sun_packet->mVisibility, 1.0f, 0.2f, 0.3f, 0.001f);
        }
    } else if (numPointsVisible < 1) {
        cLib_addCalc(&sun_packet->mVisibility, 0.0f, 0.5f, 0.5f, 0.001f);
    } else {
        cLib_addCalc(&sun_packet->mVisibility, 0.0f, 0.2f, 0.3f, 0.001f);
    }

#if defined(DUSK_TARGET_3DS)
    {
        // A/B trace: the sun's depth peeks drive the sky, fog and actor colour
        // ratios, so a different depth read changes the whole picture.
        static unsigned traceTick;
        if (++traceTick % 30 == 0 && sun_packet->mSunAlpha > 0.0f) {
            OSReport("Native sun peek: vis=%.4f alpha=%.3f points=%u/%u culled=%d z=%06x %06x %06x %06x %06x\n",
                     sun_packet->mVisibility, sun_packet->mSunAlpha, unsigned(numCenterPointsVisible),
                     unsigned(numPointsVisible), int(numPointsCulled), unsigned(sun_packet->field_0x44[0]),
                     unsigned(sun_packet->field_0x44[1]), unsigned(sun_packet->field_0x44[2]),
                     unsigned(sun_packet->field_0x44[3]), unsigned(sun_packet->field_0x44[4]));
        }
    }
#endif
    if (sun_packet->mVisibility <= 0.0f) {
        g_env_light.mpSunLenzPacket->mDrawLenzInSky = TRUE;
    } else {
        g_env_light.mpSunLenzPacket->mDrawLenzInSky = FALSE;
    }

    if (lightDir.y > 0.0f && !g_env_light.mpSunLenzPacket->mDrawLenzInSky) {
        if (dStage_stagInfo_GetArg0(dComIfGp_getStage()->getStagInfo()) != 0) {
            f32 var_f1_3;
            if (S_parcent_bak < sun_parcent) {
                var_f1_3 = sun_parcent - S_parcent_bak;
            } else {
                var_f1_3 = S_parcent_bak - sun_parcent;
            }

            if (var_f1_3 < 0.3f) {
                dKy_set_actcol_ratio(1.0f - sun_parcent * sun_packet->mVisibility);
                dKy_set_bgcol_ratio(1.0f - sun_parcent * sun_packet->mVisibility);
                dKy_set_fogcol_ratio(1.0f - pulse_pos * (sun_parcent * sun_packet->mVisibility));
                dKy_set_vrboxcol_ratio(1.0f - 0.8f * (pulse_pos * (sun_parcent * sun_packet->mVisibility)));
            }
            S_parcent_bak = sun_parcent;
        }
    }

    if (g_env_light.daytime < 255.0f && g_env_light.mColpatWeather == 0) {
        cLib_addCalc(&sun_packet->field_0x6c, 1.0f, 0.1f, 0.01f, 0.0001f);
    } else {
        cLib_addCalc(&sun_packet->field_0x6c, 0.0f, 0.5f, 0.1f, 0.001f);
    }

    static GXColor sun_color[3] = {
        {255, 255, 253, 255},
        {255, 255, 255, 255},
        {255, 255, 253, 255},
    };
    static GXColor sun_color2[3] = {
        {255, 110, 43, 255},
        {156, 121, 92, 255},
        {255, 78, 0, 255},
    };

    if (g_env_light.daytime < 180.0f) {
        f32 parcent;
        if (g_env_light.daytime < 90.0f) {
            parcent = 0.0f;
        } else if (g_env_light.daytime < 105.0f) {
            parcent = dKy_get_parcent(105.0f, 90.0f, g_env_light.daytime);
        } else {
            parcent = 1.0f;
        }

        sun_packet->mColor.r =
            (f32)sun_color[0].r + parcent * ((f32)sun_color[1].r - (f32)sun_color[0].r);
        sun_packet->mColor.g =
            (f32)sun_color[0].g + parcent * ((f32)sun_color[1].g - (f32)sun_color[0].g);
        sun_packet->mColor.b =
            (f32)sun_color[0].b + parcent * ((f32)sun_color[1].b - (f32)sun_color[0].b);

        sun_packet->field_0x74.r =
            (f32)sun_color2[0].r + parcent * ((f32)sun_color2[1].r - (f32)sun_color2[0].r);
        sun_packet->field_0x74.g =
            (f32)sun_color2[0].g + parcent * ((f32)sun_color2[1].g - (f32)sun_color2[0].g);
        sun_packet->field_0x74.b =
            (f32)sun_color2[0].b + parcent * ((f32)sun_color2[1].b - (f32)sun_color2[0].b);
    } else {
        f32 parcent;
        if (g_env_light.daytime < 247.5f) {
            parcent = 1.0f;
        } else if (g_env_light.daytime < 270.0f) {
            parcent = 1.0f - dKy_get_parcent(270.0f, 247.5f, g_env_light.daytime);
        } else {
            parcent = 0.0f;
        }

        sun_packet->mColor.r =
            (f32)sun_color[2].r + parcent * ((f32)sun_color[1].r - (f32)sun_color[2].r);
        sun_packet->mColor.g =
            (f32)sun_color[2].g + parcent * ((f32)sun_color[1].g - (f32)sun_color[2].g);
        sun_packet->mColor.b =
            (f32)sun_color[2].b + parcent * ((f32)sun_color[1].b - (f32)sun_color[2].b);

        sun_packet->field_0x74.r =
            (f32)sun_color2[2].r + parcent * ((f32)sun_color2[1].r - (f32)sun_color2[2].r);
        sun_packet->field_0x74.g =
            (f32)sun_color2[2].g + parcent * ((f32)sun_color2[1].g - (f32)sun_color2[2].g);
        sun_packet->field_0x74.b =
            (f32)sun_color2[2].b + parcent * ((f32)sun_color2[1].b - (f32)sun_color2[2].b);
    }

    if (dKyr_moon_arrival_check()) {
        f32 alpha = (sun_packet->mPos[0].y - camera_p2->view.lookat.eye.y) / -8000.0f;
        alpha *= alpha;
        alpha *= 6.0f;

        if (alpha > 1.0f) {
            alpha = 1.0f;
        }

        cLib_addCalc(&sun_packet->mMoonAlpha, alpha, 0.2f, 0.01f, 0.001f);
    } else {
        cLib_addCalc(&sun_packet->mMoonAlpha, 0.0f, 0.2f, 0.01f, 0.001f);
    }

    if (g_env_light.camera_water_in_status == 0 && g_env_light.daytime > 255.0f &&
        sun_packet->mSunAlpha >= 0.2f)
    {
        cXyz sp24;
        dKyr_get_vectle_calc(&camera_p2->view.lookat.eye, &g_env_light.sun_light_pos, &lightDir);
        sp24.x = camera_p2->view.lookat.eye.x + 30160.0f * lightDir.x;
        sp24.y = camera_p2->view.lookat.eye.y + 30160.0f * lightDir.y;
        sp24.z = camera_p2->view.lookat.eye.z + 30160.0f * lightDir.z;
        sp24.y -= 21678.0f;
        sun_packet->field_0x58 = dComIfGp_particle_set(sun_packet->field_0x58, 0x11C, &sp24, 0, 0);
    }
}

void dKyr_rain_init() {
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    g_env_light.mpRainPacket->mpTex = (u8*)dComIfG_getObjectRes("Always", 0x4a);
    g_env_light.mpRainPacket->mpTex2 = (u8*)dComIfG_getObjectRes("Always", 0x57);
    g_env_light.mpRainPacket->mCamEyePos = camera->view.lookat.eye;
    g_env_light.mpRainPacket->mCamCenterPos = camera->view.lookat.center;
    g_env_light.mpRainPacket->mCenterDeltaMul = 0.0f;
    g_env_light.mpRainPacket->field_0x3700 = 0.0f;
    g_env_light.mpRainPacket->mSibukiAlpha = 0.0f;
    g_env_light.mpRainPacket->mOverheadFade = 0.0f;
    g_env_light.mpRainPacket->mFwdFade1 = 0.0f;
    g_env_light.mpRainPacket->mFwdFade2 = 0.0f;
    g_env_light.mpRainPacket->mStatus = 0.0f;
    g_env_light.mpRainPacket->mCenterDelta.x = 0.0f;
    g_env_light.mpRainPacket->mCenterDelta.y = 0.0f;
    g_env_light.mpRainPacket->mCenterDelta.z = 0.0f;

    for (int i = 0; i < 250; i++) {
        g_env_light.mpRainPacket->mRainEff[i].mStatus = 0;
    }
    g_env_light.mpRainPacket->raincnt = 0;
    DUSK_DESKTOP_ONLY(s_rain.reset());
}

static void rain_bg_chk(dKankyo_rain_Packet* i_packet, int i_idx) {
    i_packet->mRainEff[i_idx].field_0x30 = dComIfGp_getCamera(0)->view.lookat.center.y + -800.0f;
}

static BOOL overhead_bg_chk() {
    camera_process_class* camera = dComIfGp_getCamera(0);
    BOOL chk = false;

    dBgS_ObjGndChk_All gndchk;
    dBgS_RoofChk roofchk;

    cXyz chkPos = camera->view.lookat.eye;
    chkPos.y += 50.0f;

    roofchk.SetPos(chkPos);
    if (dComIfG_Bgsp().RoofChk(&roofchk) != 1.0e9f) {
        chk = true;
        // Outside East Castle Town
        if (!strcmp(dComIfGp_getStartStageName(), "F_SP122") &&
            dStage_roomControl_c::getStayNo() == 17)
        {
            return false;
        }
    }

    chkPos.y += 10000.0f;
    gndchk.SetPos(&chkPos);
    if (dComIfG_Bgsp().GroundCross(&gndchk) > camera->view.lookat.eye.y + 50.0f) {
        chk = true;
    }

    return chk;
}

static BOOL forward_overhead_bg_chk(cXyz* ppos, f32 dist) {
    camera_process_class* camera = dComIfGp_getCamera(0);
    BOOL chk = FALSE;

    dBgS_ObjGndChk_All gndchk;
    dBgS_RoofChk roofchk;

    cXyz chk_pos;
    cXyz vectle;
    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &vectle);
    chk_pos.x = camera->view.lookat.eye.x + vectle.x * dist;
    chk_pos.y = camera->view.lookat.eye.y + vectle.y * dist;
    chk_pos.z = camera->view.lookat.eye.z + vectle.z * dist;
    chk_pos.y = 50.0f + camera->view.lookat.eye.y;
    *ppos = chk_pos;

    roofchk.SetPos(chk_pos);
    if (G_CM3D_F_INF != dComIfG_Bgsp().RoofChk(&roofchk)) {
        chk = TRUE;
        if (strcmp(dComIfGp_getStartStageName(), "F_SP122") == 0) {
            if (dStage_roomControl_c::getStayNo() == 17) {
                return FALSE;
            }
        }
    }

    chk_pos.y += 10000.0f;
    gndchk.SetPos(&chk_pos);

    if (dComIfG_Bgsp().GroundCross(&gndchk) > 50.0f + camera->view.lookat.eye.y) {
        chk = TRUE;
    }
    return chk;
}

void dKyr_rain_move() {
    dKankyo_rain_Packet* rain_packet;
    camera_class* camera;

    rain_packet = g_env_light.mpRainPacket;
    camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);
    cXyz spFC;
    cXyz spF0;
    cXyz spE4;
    cXyz spD8;
    cXyz spCC = dKyw_get_wind_vecpow();

    cXyz spC0;
    cXyz spB4;
    cXyz spA8;
    cXyz sp9C;
    cXyz sp90;

    cXyz* sp3C;
    f32 sp38;
    BOOL sp34;
    BOOL sp30;
    BOOL sp2C;
    u32 sp28;
    BOOL sp24 = 0;
    f32 sp20;
    BOOL sp1C = 0;

    f32 var_f31;
    f32 var_f30;
    f32 var_f29;
    f32 var_f28;

    sp28 = dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());

    spA8.x = 0.0f;
    spA8.y = -2.5f;
    spA8.z = 0.0f;

    if (rain_packet->raincnt <= g_env_light.raincnt) {
        rain_packet->raincnt = g_env_light.raincnt;
    }

    if (rain_packet->raincnt != 0) {
        dKyr_get_vectle_calc(&camera->view.lookat.center, &rain_packet->mCamCenterPos, &spB4);

        var_f30 = rain_packet->mCamEyePos.abs(camera->view.lookat.eye);

        if (var_f30 > 10.0f) {
            var_f30 = (var_f30 - 10.0f) / 50.0f;
            if (var_f30 > 1.0f) {
                var_f30 = 1.0f;
            }
        } else {
            var_f30 = 0.0f;
        }

        rain_packet->mCamEyePos.x = camera->view.lookat.eye.x;
        rain_packet->mCamEyePos.z = camera->view.lookat.eye.z;

        var_f28 = rain_packet->mCamEyePos.abs(camera->view.lookat.eye);
        var_f28 = var_f28 / 20.0f;
        if (var_f28 > 1.0f) {
            var_f28 = 1.0f;
        }

        spA8.y += -(var_f28 * 15.0f);
        rain_packet->mCamEyePos = camera->view.lookat.eye;

        var_f29 = rain_packet->mCamCenterPos.abs(camera->view.lookat.center);
        if (var_f29 > 10.0f) {
            var_f29 = (var_f29 - 10.0f) / 50.0f;
            if (var_f29 > 1.0f) {
                var_f29 = 1.0f;
            }
        } else {
            var_f29 = 0.0f;
        }

        cLib_addCalc(&rain_packet->mCenterDeltaMul, var_f30 * var_f29, 0.2f, 0.1f, 0.01f);
        if (rain_packet->mCenterDeltaMul > 0.3f) {
            rain_packet->mCenterDeltaMul = 0.3f;
        }

        cLib_addCalc(&rain_packet->mCenterDelta.x, spB4.x, 0.2f, 0.1f, 0.01f);
        cLib_addCalc(&rain_packet->mCenterDelta.y, spB4.y, 0.2f, 0.1f, 0.01f);
        cLib_addCalc(&rain_packet->mCenterDelta.z, spB4.z, 0.2f, 0.1f, 0.01f);
        rain_packet->mCamCenterPos = camera->view.lookat.center;

        dKy_set_eyevect_calc2(camera, &spFC, 700.0f, 600.0f);
        spD8.x = spD8.y = spD8.z = 0.0f;

        sp3C = dKyw_get_wind_vec();
        sp38 = dKyw_get_wind_pow();

        rain_packet->field_0x36cc = 0;
        rain_packet->field_0x36c8 = 0;
        rain_packet->mStatus = 0;

        sp34 = 0;
        sp30 = 0;
        sp2C = 0;

        if (strcmp(dComIfGp_getStartStageName(), "R_SP30") == 0) {
            if (dComIfGp_roomControl_getStayNo() == 0 || dComIfGp_roomControl_getStayNo() == 4) {
                sp1C = 1;
            }
        } else if (strcmp(dComIfGp_getStartStageName(), "R_SP107") == 0 &&
                   dComIfGp_roomControl_getStayNo() == 1)
        {
            sp1C = 2;
        } else if (strcmp(dComIfGp_getStartStageName(), "R_SP127") == 0) {
            sp1C = 3;
        }

        if (sp1C == 0) {
            sp34 = overhead_bg_chk();
            sp30 = forward_overhead_bg_chk(&sp9C, 700.0f);
            sp2C = forward_overhead_bg_chk(&sp90, 1400.0f);

            if (sp34) {
                rain_packet->mStatus |= (u8)1;
            } else if (sp30) {
                rain_packet->mStatus |= (u8)2;
            }
        } else {
            sp24 = 1;
            rain_packet->mStatus |= (u8)1;
            sp20 = 1200.0f;
        }

        if (sp34) {
            cLib_addCalc(&rain_packet->mOverheadFade, 0.0f, 0.5f, 0.2f, 0.01f);
        } else {
            cLib_addCalc(&rain_packet->mOverheadFade, 1.0f, 0.1f, 0.1f, 0.001f);
        }

        if (sp30) {
            cLib_addCalc(&rain_packet->mFwdFade1, 0.0f, 0.5f, 0.2f, 0.01f);
        } else {
            cLib_addCalc(&rain_packet->mFwdFade1, 1.0f, 0.1f, 0.1f, 0.001f);
        }

        if (sp2C) {
            cLib_addCalc(&rain_packet->mFwdFade2, 0.0f, 0.5f, 0.2f, 0.01f);
        } else {
            cLib_addCalc(&rain_packet->mFwdFade2, 1.0f, 0.1f, 0.1f, 0.001f);
        }

        for (int i = rain_packet->raincnt - 1; i >= 0; i--) {
            rain_packet->mRainEff[i].mBasePos.y = spFC.y;

            switch (rain_packet->mRainEff[i].mStatus) {
            case 0:
                rain_packet->mRainEff[i].field_0x24 = -(cM_rndF(10.0f) + 35.5f);
                rain_packet->mRainEff[i].mTimer = 0;
                rain_packet->mRainEff[i].mBasePos.x = spFC.x;
                rain_packet->mRainEff[i].mBasePos.y = spFC.y;
                rain_packet->mRainEff[i].mBasePos.z = spFC.z;
                rain_packet->mRainEff[i].mPosition.x = cM_rndFX(800.0f);
                rain_packet->mRainEff[i].mPosition.y = cM_rndF(600.0f);
                rain_packet->mRainEff[i].mPosition.z = cM_rndFX(800.0f);
                rain_packet->mRainEff[i].mAlpha = 1.0f;
                rain_packet->mRainEff[i].field_0x1c = cM_rndF(360.0f);
                rain_packet->mRainEff[i].field_0x20 = cM_rndF(360.0f);

                rain_bg_chk(rain_packet, i);
                rain_packet->mRainEff[i].mStatus++;
                break;
            case 1:
            case 2:
            case 3:
                cLib_addCalc(&rain_packet->mRainEff[i].field_0x24, rain_packet->mRainEff[i].field_0x24 - cM_rndFX(0.1f), 0.5f, 0.1f, 0.01f);

                rain_packet->mRainEff[i].mPosition.x +=
                    20.0f *
                    ((spCC.x + (10.0f * (rain_packet->mCenterDelta.x * rain_packet->mCenterDeltaMul))) +
                     (spA8.x + (0.08f * (f32)(i & 7))));

                rain_packet->mRainEff[i].mPosition.y +=
                    ((f32)(i & 7) * -2.0f) +
                    (20.0f *
                     (spA8.y +
                      (spCC.y + ((rain_packet->mCenterDelta.y * rain_packet->mCenterDeltaMul) * 10.0f))));

                rain_packet->mRainEff[i].mPosition.z +=
                    20.0f *
                    ((spCC.z + (10.0f * (rain_packet->mCenterDelta.z * rain_packet->mCenterDeltaMul))) +
                     (spA8.z + (0.08f * (f32)(i & 3))));

                spC0.x = rain_packet->mRainEff[i].mBasePos.x + rain_packet->mRainEff[i].mPosition.x;
                spC0.y = spFC.y;
                spC0.z = rain_packet->mRainEff[i].mBasePos.z + rain_packet->mRainEff[i].mPosition.z;

                f32 var_f1 = spC0.abs(spFC);

                if (rain_packet->mRainEff[i].mTimer == 0) {
                    if (var_f1 > 800.0f) {
                        rain_packet->mRainEff[i].mTimer = 10;
                        rain_packet->mRainEff[i].field_0x24 = -(cM_rndF(10.0f) + 35.5f);
                        rain_packet->mRainEff[i].mBasePos = spFC;

                        if (spC0.abs(spFC) > 850.0f) {
                            rain_packet->mRainEff[i].mPosition.x = cM_rndFX(800.0f);
                            rain_packet->mRainEff[i].mPosition.y = cM_rndFX(800.0f);
                            rain_packet->mRainEff[i].mPosition.z = cM_rndFX(800.0f);
                        } else {
                            var_f31 = cM_rndFX(40.0f);
                            get_vectle_calc(&spC0, &spFC, &spB4);

                            rain_packet->mRainEff[i].mPosition.x = spB4.x * (var_f31 + 800.0f);
                            rain_packet->mRainEff[i].mPosition.y = spB4.y * (var_f31 + 800.0f);
                            rain_packet->mRainEff[i].mPosition.z = spB4.z * (var_f31 + 800.0f);
                        }

                        rain_packet->mRainEff[i].mStatus = 1;
                        rain_bg_chk(rain_packet, i);
                    }

                    spC0.y = rain_packet->mRainEff[i].mBasePos.y + rain_packet->mRainEff[i].mPosition.y;
                    if (spC0.y < rain_packet->mRainEff[i].field_0x30 + 20.0f) {
                        rain_packet->mRainEff[i].mBasePos = spFC;
                        rain_packet->mRainEff[i].mPosition.x = cM_rndFX(800.0f);
                        rain_packet->mRainEff[i].mPosition.y = 200.0f;
                        rain_packet->mRainEff[i].mPosition.z = cM_rndFX(800.0f);
                        rain_bg_chk(rain_packet, i);
                        rain_packet->mRainEff[i].mTimer = 10;
                    }
                } else {
                    rain_packet->mRainEff[i].mTimer--;
                }
            }

            spC0.x = rain_packet->mRainEff[i].mBasePos.x + rain_packet->mRainEff[i].mPosition.x;
            spC0.y = rain_packet->mRainEff[i].mBasePos.y + rain_packet->mRainEff[i].mPosition.y;
            spC0.z = rain_packet->mRainEff[i].mBasePos.z + rain_packet->mRainEff[i].mPosition.z;

            if (i > g_env_light.raincnt - 1) {
                if (i == rain_packet->raincnt - 1) {
                    rain_packet->raincnt--;
                }
            }

            var_f31 = 1.0f;
            if (sp34 || rain_packet->mOverheadFade < 1.0f) {
                cXyz sp80;
                f32 sp10 = 800.0f;
                sp80 = spC0;
                sp80.y = camera->view.lookat.eye.y;

                if (camera->view.lookat.eye.abs(sp80) < sp10) {
                    var_f31 *= rain_packet->mOverheadFade * 1.0f;
                }
            }

            if (sp30 || rain_packet->mFwdFade1 < 1.0f) {
                cXyz sp74;
                f32 sp0C = 550.0f;
                sp74 = spC0;
                sp74.y = sp9C.y;

                if (sp9C.abs(sp74) < sp0C) {
                    var_f31 *= rain_packet->mFwdFade1;
                }
            }

            if (sp2C || rain_packet->mFwdFade2 < 1.0f) {
                cXyz sp68;
                f32 sp08 = 550.0f;
                sp68 = spC0;
                sp68.y = sp90.y;

                if (sp90.abs(sp68) < sp08) {
                    var_f31 *= rain_packet->mFwdFade2;
                }
            }

            if (sp24) {
                cXyz sp5C;
                if (strcmp(dComIfGp_getStartStageName(), "R_SP30") == 0) {
                    if (dComIfGp_roomControl_getStayNo() == 0) {
                        if (spC0.x > -2680.0f && spC0.z < 2200.0f) {
                            var_f31 = 0.0f;
                        }
                    } else if (dComIfGp_roomControl_getStayNo() == 4 && spC0.z > 1600.0f) {
                        var_f31 = 0.0f;
                    }
                } else if (sp1C == 2) {
                    cXyz sp50;
                    sp50.x = 27453.0f;
                    sp50.y = spC0.y;
                    sp50.z = 8528.0f;

                    if (spC0.y < 1300.0f || player->current.pos.y < 1100.0f) {
                        if (spC0.abs(sp50) > 80.0f) {
                            var_f31 = 0.0f;
                        }
                    } else {
                        if (spC0.abs(sp50) > 500.0f) {
                            var_f31 = 0.0f;
                        }
                    }
                } else if (sp1C == 3) {
                    cXyz sp44;
                    sp44.x = -228.0f;
                    sp44.y = spC0.y;
                    sp44.z = 795.0f;

                    if (spC0.abs(sp44) < 1500.0f) {
                        var_f31 = 0.0f;
                    }

                    if (camera->view.lookat.eye.y < 0.0f) {
                        var_f31 = 0.0f;
                    }
                } else {
                    sp5C = spC0;
                    sp5C.y = 0.0f;

                    if (sp5C.abs() < sp20) {
                        var_f31 = 0.0f;
                    }
                }
            } else if (strcmp(dComIfGp_getStartStageName(), "F_SP113") == 0 &&
                       dComIfGp_roomControl_getStayNo() == 1)
            {
                if (spC0.z < 5100.0f || (spC0.x < -3250.0f && spC0.y < -50.0f) ||
                    (spC0.x < -2700.0f && spC0.z > 15750.0f))
                {
                    var_f31 = 0.0f;
                    rain_packet->mStatus |= (u8)1;
                }
            } else if (strcmp(dComIfGp_getStartStageName(), "D_MN09") == 0 &&
                       dComIfGp_roomControl_getStayNo() == 9)
            {
                if (spC0.x < -3680.0f && spC0.z > -11975.0f && spC0.z < -10530.0f) {
                    var_f31 = 0.0f;
                    rain_packet->mStatus |= (u8)1;
                } else if (spC0.x > 3350.0f && spC0.z > -13027.0f && spC0.z < -11430.0f) {
                    var_f31 = 0.0f;
                    rain_packet->mStatus |= (u8)1;
                }
            } else if (strcmp(dComIfGp_getStartStageName(), "R_SP107") == 0 &&
                       dComIfGp_roomControl_getStayNo() == 2 && spC0.z > 36900.0f)
            {
                var_f31 = 0.0f;
                rain_packet->mStatus |= (u8)1;
            }

            rain_packet->mRainEff[i].mAlpha = var_f31 * (1.0f + cM_rndFX(0.5f));
        }
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_rain.capture(rain_packet->raincnt, [&](int i) {
        return rain_packet->mRainEff[i].mBasePos + rain_packet->mRainEff[i].mPosition;
    });
#endif
}

static BOOL d_krain_cut_turn_check() {
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    BOOL ret = FALSE;

    if (player != NULL && (player->getCutType() == daPy_py_c::CUT_TYPE_TURN_RIGHT ||
                              player->getCutType() == daPy_py_c::CUT_TYPE_TURN_LEFT ||
                              player->getCutType() == daPy_py_c::CUT_TYPE_LARGE_TURN_LEFT ||
                              player->getCutType() == daPy_py_c::CUT_TYPE_LARGE_TURN_RIGHT)) {
        ret = TRUE;
    }
    return ret;
}

#if defined(DUSK_TARGET_3DS)
// Native New 3DS: the tick of the spores that only drift (status 1, no point wind in the room, no
// speed left from one), which is nearly every spore of every tick. The operations of
// dKyr_housi_move on the same values in the same order, so every field gets the same bits
// (Tools/3ds/test_repeated_work.py spores). That loop makes anew for each of the 200 spores what the
// whole tick shares (the stage, the dark world, the wind times 2.5, the walk of the 30 point
// winds), and in the dark world an alpha it then replaces and the distance to the eye twice.
struct KyrSporeTick {
    cXyz wind;    // the wind of the tick times 2.5
    cXyz centre;  // of the sphere the spores live in
    cXyz eye;
    f32 target;   // the alpha a spore fades to
    f32 fade;     // and its factor under water
    bool dark;    // the alpha comes from the distance to the eye
    bool jumped;  // the sphere did: alpha 0
};

static inline f32 kyrSquareDistance(f32 x, f32 y, f32 z, const cXyz& to) {
    const f32 dx = x - to.x, dy = y - to.y, dz = z - to.z;
    return (dx * dx + dy * dy) + dz * dz;  // PSVECSquareDistance
}

// From spore `i` down to 0. Gives the first one the loop below has to make, with nothing of it
// written (-1: none): one to put back into the sphere, one with another status or some speed, or
// one with an angle that c_rad2s.h leaves to cM_rad2s. Its own function, so that the loop keeps the
// tick's values in registers.
__attribute__((noinline)) static int kyrSporesDrift(HOUSI_EFF* effects, int i, const KyrSporeTick& tick) {
    const f32 windX = tick.wind.x, windY = tick.wind.y, windZ = tick.wind.z;
    for (; i >= 0; i--) {
        HOUSI_EFF* const effect = &effects[i];
        u32 speed[3], angle[3];
        std::memcpy(speed, &effect->mSpeed, sizeof(speed));
        std::memcpy(angle, &effect->mScale, sizeof(angle));
        // Every speed is +0, every angle positive and below 2^20 (0x49800000).
        if (effect->mStatus != 1 || (speed[0] | speed[1] | speed[2]) != 0 ||
            (angle[0] | angle[1] | angle[2]) >= 0x49800000)
        {
            return i;
        }
        const u32 turnX = cM_radTurn(effect->mScale.x);
        const u32 turnY = cM_radTurn(effect->mScale.y);
        const u32 turnZ = cM_radTurn(effect->mScale.z);
        if (!(cM_radTurnClear(turnX) & cM_radTurnClear(turnY) & cM_radTurnClear(turnZ))) {
            return i;
        }
        const f32 pace = effect->field_0x34;
        const f32 x = (effect->mPosition.x + pace * windX) + cM_ssin(turnX >> 16) * pace;
        const f32 y = ((effect->mPosition.y + pace * windY) - pace * 0.6f) + pace * 0.5f * cM_ssin(turnY >> 16);
        const f32 z = (effect->mPosition.z + pace * windZ) + cM_ssin(turnZ >> 16) * pace;
        const f32 worldX = effect->mBasePos.x + x, worldY = effect->mBasePos.y + y, worldZ = effect->mBasePos.z + z;
        if (effect->field_0x3c != 0) {
            effect->field_0x3c--;
        } else if (kyrSquareDistance(worldX, worldY, worldZ, tick.centre) > 1000000.0f || worldY < -99979.9f) {
            // abs() > 1000: already the root of the next float after 1000000 rounds to more.
            return i;
        }
        const u16 phase = effect->field_0x4c + 600;
        effect->field_0x4c = phase;
        effect->mPosition.x = x;
        effect->mPosition.y = y;
        effect->mPosition.z = z;
        effect->mScale.x += 0.03f;
        effect->mScale.y += 0.02f;
        effect->mScale.z += 0.01f;

        const f32 distance = sqrtf(kyrSquareDistance(worldX, worldY, worldZ, tick.eye));
        const f32 part = distance / 2000.0f;
        effect->field_0x48 = 1.0f - (part * part);
        if (!tick.dark) {
            cLib_addCalc(&effect->mAlpha, phase > 30000 ? 0.0f : tick.target, 0.5f, 0.02f, 0.00001f);
            effect->mAlpha *= tick.fade;
            if (tick.jumped) {
                effect->mAlpha = 0.0f;
            }
        } else if (distance >= 800.0f) {
            const f32 alpha = (distance - 800.0f) / 825.0f;
            effect->mAlpha = alpha > 1.0f ? 1.0f : alpha;
        } else {
            effect->mAlpha = 0.0f;
        }
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
        ++dusk::pica::profile::weatherTimes.made;
#endif
    }
    return i;
}

// A point wind that may move the spores (dKyw_pntwind_get_vecpow asks those of kind 0).
static bool kyrPointWind() {
    for (int i = 0; i < (int)ARRAY_SIZEU(g_env_light.pntwind); i++) {
        if (g_env_light.pntwind[i] != NULL && g_env_light.pntwind[i]->field_0x29 == 0) {
            return true;
        }
    }
    return false;
}
#endif

void dKyr_housi_move() {
    dKankyo_housi_Packet* housi_packet = g_env_light.mpHousiPacket;
    HOUSI_EFF* effect;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);

    cXyz sp84;
    cXyz sp78 = dKyw_get_wind_vecpow();
    cXyz sp6C;
    cXyz sp60;

    dBgS_GndChk gndchk;
    bool var_r27 = 0;
    f32 var_f31 = 1.0f;

    dBgS_CamGndChk_Wtr cam_gndchk;
    f32 var_f30 = -100000000.0f;
    bool var_r24 = 0;

    cXyz sp54;

    if (strcmp(dComIfGp_getStartStageName(), "D_MN08") == 0) {
        var_r24 = 1;
    }

    if (g_env_light.field_0xea9 == 2) {
        sp54 = camera->view.lookat.eye;
        sp54.y += 100000.0f;

        cam_gndchk.SetPos(&sp54);
        var_f30 = dComIfG_Bgsp().GroundCross(&cam_gndchk);
    }

    if (dKy_darkworld_check() == true || var_r24 == 1) {
        sp78.x = 0.0f;
        sp78.y = 2.8f;
        sp78.z = 0.0f;
    }

    if (g_env_light.field_0xea9 == 1) {
        sp78.x = 0.0f;
        sp78.y = -0.55f;
        sp78.z = 0.0f;
    }

    if (g_env_light.mHousiCount != 0 ||
        (g_env_light.mHousiCount == 0 && housi_packet->field_0x5de8 <= 0.0f))
    {
        housi_packet->mHousiCount = g_env_light.mHousiCount;
    }

    if (g_env_light.mHousiCount != 0) {
        cLib_addCalc(&housi_packet->field_0x5de8, 1.0f, 0.2f, 0.05f, 0.01f);
    } else {
        cLib_addCalc(&housi_packet->field_0x5de8, 0.0f, 0.2f, 0.05f, 0.01f);
    }

    if (housi_packet->mHousiCount == 0) {
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        s_housi_world.reset();
        s_housi_scale.reset();
#endif
        return;
    }

    dKy_set_eyevect_calc2(camera, &sp84, 800.0f, 800.0f);

    if (sp84.abs(housi_packet->field_0x10) > 500.0f) {
        var_r27 = 1;
    }

    housi_packet->field_0x10 = sp84;
    dKyw_get_wind_pow();

    if (g_env_light.field_0xea9 == 1) {
        var_f31 = 0.0f;

        if (g_env_light.camera_water_in_status) {
            dBgS_CamGndChk_Wtr sp90;

            cXyz sp48;
            camera_process_class* cam_p = dComIfGp_getCamera(0);
            sp48 = cam_p->view.lookat.eye;
            sp48.y += 100000.0f;

            sp90.SetPos(&sp48);
            f32 gnd_cross = dComIfG_Bgsp().GroundCross(&sp90);
            if (gnd_cross > cam_p->view.lookat.eye.y) {
                var_f31 = (gnd_cross - cam_p->view.lookat.eye.y) / 700.0f;
                if (var_f31 < 0.0f) {
                    var_f31 = 0.0f;
                }

                if (var_f31 > 1.0f) {
                    var_f31 = 1.0f;
                }
            }
        }
    }

#if defined(DUSK_TARGET_3DS)
    KyrSporeTick tick;
    tick.wind = cXyz(sp78.x * 2.5f, sp78.y * 2.5f, sp78.z * 2.5f);
    tick.centre = sp84;
    tick.eye = camera->view.lookat.eye;
    tick.target = 0.4f * housi_packet->field_0x5de8;
    tick.fade = var_f31;
    tick.dark = dKy_darkworld_check() == true || var_r24 == 1;
    tick.jumped = var_r27 != 0;
    // The fishing hole's petals have a loop of their own below.
    const bool drift = g_env_light.field_0xea9 != 2 && !kyrPointWind() && !kyrFormerWeather();
#endif

    for (int i = housi_packet->mHousiCount - 1; i >= 0; i--) {
#if defined(DUSK_TARGET_3DS)
        if (drift && (i = kyrSporesDrift(housi_packet->mHousiEff, i, tick)) < 0) {
            break;
        }
#endif
        f32 var_f26 = 0.4f * housi_packet->field_0x5de8;
        effect = &housi_packet->mHousiEff[i];

        switch (housi_packet->mHousiEff[i].mStatus) {
        case 0:
            if (g_env_light.field_0xea9 == 1) {
                effect->field_0x34 = cM_rndF(0.5f) + 0.1f;
            } else {
                effect->field_0x34 = cM_rndF(1.5f) + 0.2f;
            }

            effect->field_0x3c = 0;
            // Through s32 as the original does: half of these phases are below zero, and ARM
            // turns a negative float into u16 0.
            effect->field_0x4c = (u16)(s32)cM_rndFX(65536.0f);
            effect->mBasePos.x = sp84.x;
            effect->mBasePos.y = sp84.y;
            effect->mBasePos.z = sp84.z;
            effect->mPosition.x = cM_rndFX(1000.0f);
            effect->mPosition.y = cM_rndFX(1000.0f);
            effect->mPosition.z = cM_rndFX(1000.0f);
            effect->mAlpha = 0.0f;
            effect->field_0x48 = 0.0f;
            effect->mScale.x = cM_rndF(360.0f);
            effect->mScale.y = cM_rndF(360.0f);
            effect->mScale.z = cM_rndF(360.0f);
            effect->mSpeed.x = 0.0f;
            effect->mSpeed.y = 0.0f;
            effect->mSpeed.z = 0.0f;

            if (effect->mBasePos.y + effect->mPosition.y < -100149.9f) {
                effect->mPosition.y = (-99999.9f - effect->mBasePos.y) + 10.0f;
            }

            effect->field_0x38 = 0.0f;
            effect->field_0x44 = 0.0f;
            effect->mStatus++;
            break;
        case 1:
        case 2:
        case 3:
        case 4:
            f32 var_f24 = 2.5f;

            if (effect->mStatus != 4) {
                f32 var_f23 = effect->field_0x34;
                if (effect->mStatus == 2) {
                    var_f23 *= 0.25f;
                }

                f32 temp_f0_5 = cM_fsin(effect->mScale.x);
                if (g_env_light.field_0xea9 == 2) {
                    var_f24 = 5.0f;
                }

                if (effect->mStatus != 3) {
                    effect->mPosition.y += var_f23 * (sp78.y * var_f24);
                    effect->mPosition.x += var_f23 * (sp78.x * var_f24);
                    effect->mPosition.y -= var_f23 * 0.6f;

                    if (g_env_light.field_0xea9 == 2) {
                        if (g_env_light.fishing_hole_season == 3) {
                            effect->mPosition.y -= var_f23 * 3.0f;
                        } else {
                            effect->mPosition.y -= var_f23 * 1.5f;
                        }
                    }

                    effect->mPosition.z += var_f23 * (sp78.z * var_f24);
                } else {
                    var_f23 *= 4.5f;

                    effect->mPosition.x += var_f23 * (sp78.x * var_f24);
                    effect->mPosition.y += (var_f23 * (sp78.y * var_f24)) * 0.75f;
                    effect->mPosition.y += var_f23 * 0.3f;
                    effect->mPosition.z += var_f23 * (sp78.z * var_f24);
                }

                effect->mPosition.x += temp_f0_5 * var_f23;
                effect->mPosition.y += var_f23 * 0.5f * cM_fsin(effect->mScale.y);
                effect->mPosition.z += cM_fsin(effect->mScale.z) * var_f23;
            } else if (d_krain_cut_turn_check()) {
                effect->mStatus = 3;
            }

            effect->mScale.x += 0.03f;
            effect->mScale.y += 0.02f;
            effect->mScale.z += 0.01f;

            sp6C.x = effect->mBasePos.x + effect->mPosition.x;
            sp6C.y = effect->mBasePos.y + effect->mPosition.y;
            sp6C.z = effect->mBasePos.z + effect->mPosition.z;

            if (g_env_light.field_0xea9 == 2) {
                cXyz sp3C(sp6C);

                if (sp6C.y <= var_f30) {
                    effect->mStatus = 2;
                }

                if (effect->mStatus == 2) {
                    effect->mPosition.y = var_f30 - effect->mBasePos.y;
                } else if (effect->mStatus != 3 && effect->mStatus != 4) {
                    sp3C.y = player->current.pos.y;

                    if (sp3C.abs(player->current.pos) < 300.0f) {
                        if (sp3C.z > 5600.0f && player->current.pos.y < 130.0f) {
                            if (sp6C.y < player->current.pos.y + 2.0f) {
                                effect->mPosition.y =
                                    (player->current.pos.y + 2.0f) - effect->mBasePos.y;
                                effect->mStatus = 4;
                            }
                        } else {
                            effect->mStatus = 3;
                        }
                    }
                } else {
                    if (effect->mStatus == 4) {
                        effect->mPosition.y =
                            (player->current.pos.y + 2.0f) - effect->mBasePos.y;
                    }

                    if (sp3C.abs(player->current.pos) > 400.0f) {
                        effect->mStatus = 1;
                    }
                }
            }

            sp60 = dKyw_pntwind_get_vecpow(&sp6C);

            if (effect->mSpeed.x < 30.0f) {
                effect->mSpeed.x += sp60.x * 9.0f;
            }

            if (effect->mSpeed.y < 30.0f) {
                effect->mSpeed.y += sp60.y * 9.0f;
            }

            if (effect->mSpeed.z < 30.0f) {
                effect->mSpeed.z += sp60.z * 9.0f;
            }

            cLib_addCalc(&effect->mSpeed.x, 0.0f, 0.2f, 0.1f, 0.00001f);
            cLib_addCalc(&effect->mSpeed.y, 0.0f, 0.2f, 0.1f, 0.00001f);
            cLib_addCalc(&effect->mSpeed.z, 0.0f, 0.2f, 0.1f, 0.00001f);

            effect->mPosition.x += effect->mSpeed.x;
            effect->mPosition.y += effect->mSpeed.y;
            effect->mPosition.z += effect->mSpeed.z;

            sp6C.x = effect->mBasePos.x + effect->mPosition.x;
            sp6C.y = effect->mBasePos.y + effect->mPosition.y;
            sp6C.z = effect->mBasePos.z + effect->mPosition.z;

            f32 var_f1_4 = sp6C.abs(sp84);

            if (effect->field_0x3c == 0) {
                if (var_f1_4 > 1000.0f || sp6C.y < -99979.9f) {
                    effect->field_0x3c = 10;
                    effect->mBasePos = sp84;

                    if (sp6C.abs(sp84) > 1050.0f) {
                        effect->mPosition.x = cM_rndFX(1000.0f);
                        effect->mPosition.y = cM_rndFX(1000.0f);
                        effect->mPosition.z = cM_rndFX(1000.0f);
                    } else {
                        f32 temp_f23 = cM_rndFX(50.0f);
                        get_vectle_calc(&sp6C, &sp84, &sp60);

                        effect->mPosition.x = sp60.x * (temp_f23 + 1000.0f);
                        effect->mPosition.y = sp60.y * (temp_f23 + 1000.0f);
                        effect->mPosition.z = sp60.z * (temp_f23 + 1000.0f);
                    }

                    sp6C.x = effect->mBasePos.x + effect->mPosition.x;
                    sp6C.y = effect->mBasePos.y + effect->mPosition.y;
                    sp6C.z = effect->mBasePos.z + effect->mPosition.z;

                    if (sp6C.y <= var_f30) {
                        effect->mPosition.y += 1000.0f;
                    }

                    effect->mSpeed.x = 0.0f;
                    effect->mSpeed.y = 0.0f;
                    effect->mSpeed.z = 0.0f;

                    if (g_env_light.field_0xea9 == 2) {
                        effect->mPosition.y += cM_rndF(3200.0f);
                        if (sp6C.y > 3200.0f) {
                            effect->mPosition.y = 3200.0f - effect->mBasePos.y;
                        }

                        if (g_env_light.fishing_hole_season == 1) {
                            if (sp6C.x > 600.0f || sp6C.z > 1600.0f) {
                                effect->mStatus = 1;
                            } else {
                                effect->mStatus = 2;
                            }
                        } else if (sp6C.x > 1700.0f || sp6C.z > 2800.0f) {
                            effect->mStatus = 1;
                        } else {
                            effect->mStatus = 2;
                        }
                    }
                }
            } else {
                effect->field_0x3c--;
            }
            break;
        }

        sp6C.x = effect->mBasePos.x + effect->mPosition.x;
        sp6C.y = effect->mBasePos.y + effect->mPosition.y;
        sp6C.z = effect->mBasePos.z + effect->mPosition.z;

        if (g_env_light.field_0xea9 != 2) {
            effect->field_0x4c += 600;
            if (effect->field_0x4c > 30000) {
                var_f26 = 0.0f;
            }
        } else {
            var_f26 = 1.0f;
        }

        cLib_addCalc(&effect->mAlpha, var_f26, 0.5f, 0.02f, 0.00001f);
        effect->mAlpha *= var_f31;

        if (var_r27 != 0) {
            effect->mAlpha = 0.0f;
        }

        if (dKy_darkworld_check() == true || var_r24 == 1) {
            f32 var_f1_6 = sp6C.abs(camera->view.lookat.eye);
            effect->field_0x48 = var_f1_6;

            f32 var_f1_7;
            if (var_f1_6 >= 800.0f) {
                var_f1_7 = (var_f1_6 - 800.0f) / 825.0f;
                if (var_f1_7 > 1.0f) {
                    var_f1_7 = 1.0f;
                }
            } else {
                var_f1_7 = 0.0f;
            }

            effect->mAlpha = var_f1_7;
        }

        f32 var_f1_8 = sp6C.abs(camera->view.lookat.eye);
        f32 temp_f25 = var_f1_8 / 2000.0f;
        effect->field_0x48 = 1.0f - (temp_f25 * temp_f25);
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_housi_world.capture(housi_packet->mHousiCount, [&](int i) {
        return housi_packet->mHousiEff[i].mBasePos + housi_packet->mHousiEff[i].mPosition;
    });
    s_housi_scale.capture(housi_packet->mHousiCount, [&](int i) {
        return housi_packet->mHousiEff[i].mScale;
    });
#endif
}

void dKyr_snow_init() {
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    g_env_light.mpSnowPacket = JKR_NEW_ARGS (32) dKankyo_snow_Packet;

    if (g_env_light.mpSnowPacket == NULL) {
        return;
    }

    g_env_light.mpSnowPacket->mpTex = (u8*)dComIfG_getObjectRes("Always", 0x56);

    for (int i = 0; i < 500; i++) {
        g_env_light.mpSnowPacket->mSnowEff[i].mStatus = 0;
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_snow_pos.reset();
    s_snow_base.reset();
#endif
    g_env_light.mpSnowPacket->field_0x6d88 = 0;
    g_env_light.mpSnowPacket->field_0x6d74 = camera->view.lookat.eye;
    g_env_light.mpSnowPacket->field_0x6d80 = 0.0f;
    g_env_light.mpSnowPacket->field_0x6d84 = 0.0f;
    g_env_light.mpSnowPacket->field_0x6d8a = 0;
    g_env_light.mpSnowPacket->field_0x6d8c = 0;
    g_env_light.mpSnowPacket->field_0x6d90 = 0;
    g_env_light.mpSnowPacket->field_0x6d91 = 0;
    g_env_light.mpSnowPacket->field_0x6d92 = 0;
    g_env_light.mpSnowPacket->field_0x6d93 = 0;
}

void dKyr_snow_move() {
    dKankyo_snow_Packet* snow_packet = g_env_light.mpSnowPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);

    DOUBLE_POS spC8;
    cXyz spB8;
    cXyz spAC;
    cXyz spA0;
    cXyz sp94 = dKyw_get_wind_vecpow();
    cXyz sp88 = dKyw_get_wind_vecpow();
    cXyz sp7C;
    cXyz sp70;

    dBgS_ObjGndChk_All spE0;
    cXyz sp64;

    if (snow_packet->field_0x6d88 <= g_env_light.mSnowCount) {
        snow_packet->field_0x6d88 = g_env_light.mSnowCount;
    }

    if (snow_packet->field_0x6d88 == 0) {
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
        s_snow_pos.reset();
        s_snow_base.reset();
#endif
        return;
    }

    sp64 = player->current.pos;
    sp64.y += 100.0f;
    spE0.SetPos(&sp64);
    f32 temp_f19 = dComIfG_Bgsp().GroundCross(&spE0);

    dKy_set_eyevect_calc2(camera, &spB8, 500.0f, 500.0f);
    dKy_set_eyevect_calc2(camera, &spAC, 1000.0f, 1000.0f);

    if (snow_packet->field_0x6d74.abs(camera->view.lookat.eye) > 1500.0f) {
        snow_packet->field_0x6d88 = 0;
    }

    snow_packet->field_0x6d74 = camera->view.lookat.eye;
    spA0.x = spA0.y = spA0.z = 0.0f;

    cXyz* temp_r21 = dKyw_get_wind_vec();
    f32 var_f20 = dKyw_get_wind_pow();
    if (g_env_light.field_0xe92 == 1) {
        var_f20 *= 1.2f;
    }

    if (strcmp(dComIfGp_getStartStageName(), "R_SP127") == 0) {
        sp94.x = 0.3f;
        sp94.y = 0.0f;
        sp94.z = 0.0f;
        var_f20 = 0.3f;
    }

    cXyz sp58;
    spC8.x = camera->view.lookat.center.x - camera->view.lookat.eye.x;
    spC8.y = 0.0f;
    spC8.z = camera->view.lookat.center.z - camera->view.lookat.eye.z;
    vectle_calc(&spC8, &sp58);

    snow_packet->field_0x6d84 =
        cM3d_VectorProduct2d(0.0f, 0.0f, -temp_r21->x, -temp_r21->z, sp58.x, sp58.z);

    f32 temp_f20_1 = fabsf((temp_r21->x * sp58.x) + (temp_r21->z * sp58.z));
    snow_packet->field_0x6d80 = ((1.0f - temp_f20_1) * var_f20) * (1.0f - fabsf(temp_r21->y + 0.3f));
    snow_packet->field_0x6d80 *= fabsf(snow_packet->field_0x6d84);

    for (int i = snow_packet->field_0x6d88 - 1; i >= 0; i--) {
        f32 gravity = -(2.0f + cM_rndF(6.5f));
        f32 speed = 2.0f * (5.0f + (f32)(i & 15));

        switch (snow_packet->mSnowEff[i].mStatus) {
        case 0:
            snow_packet->mSnowEff[i].mWindSpeed = speed;
            snow_packet->mSnowEff[i].mGravity = gravity;
            snow_packet->mSnowEff[i].mTimer = 0;
            snow_packet->mSnowEff[i].mBasePos.x = spAC.x + cM_rndFX(1100.0f);
            snow_packet->mSnowEff[i].mBasePos.y = spAC.y + 1100.0f;
            snow_packet->mSnowEff[i].mBasePos.z = spAC.z + cM_rndFX(1100.0f);
            snow_packet->mSnowEff[i].mPosition.x = spB8.x + cM_rndFX(550.0f);
            snow_packet->mSnowEff[i].mPosition.y = spB8.y + 550.0f;
            snow_packet->mSnowEff[i].mPosition.z = spB8.z + cM_rndFX(550.0f);
            snow_packet->mSnowEff[i].mScale = 0.0f;
            snow_packet->mSnowEff[i].mPosWaveX = cM_rndF(65536.0f);
            snow_packet->mSnowEff[i].mPosWaveZ = cM_rndF(65536.0f);
            snow_packet->mSnowEff[i].mStatus++;
            break;
        case 1:
            cLib_addCalc(&snow_packet->mSnowEff[i].mWindSpeed, snow_packet->mSnowEff[i].mWindSpeed - cM_rndFX(0.08f), 0.5f, 0.1f, 0.01f);

            cXyz sp4C;
            sp88 = sp94;
            if (camera->view.lookat.eye.abs(snow_packet->mSnowEff[i].mPosition) < 500.0f &&
                snow_packet->mSnowEff[i].mPosition.y < temp_f19 + 250.0f)
            {
                f32 var_f1_3 = ((temp_f19 + 250.0f) - snow_packet->mSnowEff[i].mPosition.y) / 250.0f;
                if (var_f1_3 > 1.0f) {
                    var_f1_3 = 1.0f;
                }

                sp88.y = var_f1_3 * 0.45f;
            }

            s16 wave_x = snow_packet->mSnowEff[i].mPosWaveX;
            s16 wave_z = snow_packet->mSnowEff[i].mPosWaveZ;

            sp4C.x = cM_scos(wave_x) * cM_ssin(wave_z);
            sp4C.y = cM_ssin(wave_x);
            sp4C.z = cM_scos(wave_x) * cM_scos(wave_z);

            snow_packet->mSnowEff[i].mPosition.x += sp88.x * snow_packet->mSnowEff[i].mWindSpeed;
            snow_packet->mSnowEff[i].mPosition.z += sp88.z * snow_packet->mSnowEff[i].mWindSpeed;
            snow_packet->mSnowEff[i].mPosition.y += snow_packet->mSnowEff[i].mGravity + (sp88.y * snow_packet->mSnowEff[i].mWindSpeed);

            snow_packet->mSnowEff[i].mPosition.x += sp4C.x * 5.3f;
            snow_packet->mSnowEff[i].mPosition.y += sp4C.y * 5.3f;
            snow_packet->mSnowEff[i].mPosition.z += sp4C.z * 5.3f;

            sp88 = sp94;
            if (camera->view.lookat.eye.abs(snow_packet->mSnowEff[i].mPosition) < 500.0f &&
                snow_packet->mSnowEff[i].mBasePos.y < temp_f19 + 250.0f)
            {
                f32 var_f1_5 = ((temp_f19 + 250.0f) - snow_packet->mSnowEff[i].mBasePos.y) / 250.0f;
                if (var_f1_5 > 1.0f) {
                    var_f1_5 = 1.0f;
                }

                sp88.y = var_f1_5 * 0.35f;
            }

            snow_packet->mSnowEff[i].mBasePos.x += sp88.x * snow_packet->mSnowEff[i].mWindSpeed;
            snow_packet->mSnowEff[i].mBasePos.z += sp88.z * snow_packet->mSnowEff[i].mWindSpeed;
            snow_packet->mSnowEff[i].mBasePos.y += snow_packet->mSnowEff[i].mGravity + (sp88.y * snow_packet->mSnowEff[i].mWindSpeed);

            snow_packet->mSnowEff[i].mBasePos.x += sp4C.x * 5.3f;
            snow_packet->mSnowEff[i].mBasePos.y += sp4C.y * 5.3f;
            snow_packet->mSnowEff[i].mBasePos.z += sp4C.z * 5.3f;

            cLib_addCalc(&snow_packet->mSnowEff[i].mPosWaveX, snow_packet->mSnowEff[i].mPosWaveX + cM_rndF(3000.0f), 0.25f,
                         1500.0f, 0.001f);
            cLib_addCalc(&snow_packet->mSnowEff[i].mPosWaveZ, snow_packet->mSnowEff[i].mPosWaveZ + cM_rndF(3000.0f), 0.25f,
                         1500.0f, 0.001f);

            sp7C = snow_packet->mSnowEff[i].mPosition;
            f32 var_f1_6 = sp7C.abs(spB8);

            if (snow_packet->mSnowEff[i].mTimer == 0) {
                if (var_f1_6 > 550.0f) {
                    snow_packet->mSnowEff[i].mTimer = 10;
                    snow_packet->mSnowEff[i].mWindSpeed = speed;
                    snow_packet->mSnowEff[i].mGravity = gravity;

                    if (sp7C.abs(spB8) > 600.0f) {
                        snow_packet->mSnowEff[i].mPosition.x = spB8.x + cM_rndFX(550.0f);
                        snow_packet->mSnowEff[i].mPosition.y = spB8.y + cM_rndFX(550.0f);
                        snow_packet->mSnowEff[i].mPosition.z = spB8.z + cM_rndFX(550.0f);
                    } else {
                        f32 temp_f26_2 = cM_rndFX(27.5f);
                        get_vectle_calc(&sp7C, &spB8, &sp70);

                        snow_packet->mSnowEff[i].mPosition.x = spB8.x + sp70.x * (temp_f26_2 + 550.0f);
                        snow_packet->mSnowEff[i].mPosition.y = spB8.y + sp70.y * (temp_f26_2 + 550.0f);
                        snow_packet->mSnowEff[i].mPosition.z = spB8.z + sp70.z * (temp_f26_2 + 550.0f);
                    }
                }
            } else {
                snow_packet->mSnowEff[i].mTimer--;
            }

            sp7C = snow_packet->mSnowEff[i].mBasePos;
            f32 sp18 = sp7C.abs(spAC);
            if (sp18 > 1100.0f) {
                if (sp7C.abs(spAC) > 1150.0f) {
                    snow_packet->mSnowEff[i].mBasePos.x = spAC.x + cM_rndFX(1100.0f);
                    snow_packet->mSnowEff[i].mBasePos.y = spAC.y + cM_rndFX(1100.0f);
                    snow_packet->mSnowEff[i].mBasePos.z = spAC.z + cM_rndFX(1100.0f);
                } else {
                    f32 temp_f26_3 = cM_rndFX(55.0f);
                    get_vectle_calc(&sp7C, &spAC, &sp70);

                    snow_packet->mSnowEff[i].mBasePos.x = spAC.x + sp70.x * (temp_f26_3 + 1100.0f);
                    snow_packet->mSnowEff[i].mBasePos.y = spAC.y + sp70.y * (temp_f26_3 + 1100.0f);
                    snow_packet->mSnowEff[i].mBasePos.z = spAC.z + sp70.z * (temp_f26_3 + 1100.0f);
                }
            }
        }

        sp7C = snow_packet->mSnowEff[i].mPosition;

        f32 var_f1_11 = sp7C.abs(camera->view.lookat.eye);
        f32 var_f26 = var_f1_11 / 100.0f;
        if (var_f26 > 1.0) {
            var_f26 = 1.0;
        }

        var_f26 *= 0.4f;

        var_f1_11 = sp7C.abs(spB8);
        if (var_f1_11 > 300.0f) {
            f32 var_f1_12 = (550.0f - var_f1_11) / 250.0f;
            if (var_f1_12 < 0.0f) {
                var_f1_12 = 0.0f;
            }

            var_f26 *= var_f1_12;
        }

        if (i > g_env_light.mSnowCount - 1) {
            var_f26 = 0.0f;
            cLib_addCalc(&snow_packet->mSnowEff[i].mScale, var_f26, 0.2f, 0.1f, 0.01f);
        } else {
            snow_packet->mSnowEff[i].mScale = var_f26;
        }

        if (i > g_env_light.mSnowCount - 1 && snow_packet->mSnowEff[i].mScale < 0.01f) {
            if (i == snow_packet->field_0x6d88 - 1) {
                snow_packet->field_0x6d88--;
            }
        }

        if (strcmp(dComIfGp_getStartStageName(), "R_SP127") == 0) {
            if (sp7C.z > -340.0f) {
                snow_packet->mSnowEff[i].mScale = 0.0f;
            }
        } else if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
            if (sp7C.z > 9800.0f) {
                snow_packet->mSnowEff[i].mScale = 0.0f;
            }
        }

        sp7C = snow_packet->mSnowEff[i].mBasePos;

        var_f1_11 = sp7C.abs(camera->view.lookat.eye);
        f32 temp_f29 = var_f1_11 / 100.0f;
        if (temp_f29 > 1.0) {
            temp_f29 = 1.0;
        }

        temp_f29 *= 0.38f;

        var_f1_11 = sp7C.abs(spAC);
        if (var_f1_11 > 850.0f) {
            f32 var_f1_15 = (1100.0f - var_f1_11) / 250.0f;
            if (var_f1_15 < 0.0f) {
                var_f1_15 = 0.0f;
            }

            temp_f29 *= var_f1_15;
        }

        if (i > g_env_light.mSnowCount - 1) {
            temp_f29 = 0.0f;
            cLib_addCalc(&snow_packet->mSnowEff[i].field_0x30, temp_f29, 0.2f, 0.1f, 0.01f);
        } else {
            snow_packet->mSnowEff[i].field_0x30 = temp_f29;
        }

        if (strcmp(dComIfGp_getStartStageName(), "R_SP127") == 0) {
            if (sp7C.z > -340.0f) {
                snow_packet->mSnowEff[i].field_0x30 = 0.0f;
            }
        } else if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
            if (sp7C.z > 9800.0f) {
                snow_packet->mSnowEff[i].field_0x30 = 0.0f;
            }
        }
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_snow_pos.capture(snow_packet->field_0x6d88, [&](int i) {
        return snow_packet->mSnowEff[i].mPosition;
    });
    s_snow_base.capture(snow_packet->field_0x6d88, [&](int i) {
        return snow_packet->mSnowEff[i].mBasePos;
    });
#endif
}

void dKyr_star_init() {
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    g_env_light.mpStarPacket = JKR_NEW_ARGS (32) dKankyo_star_Packet;

    if (g_env_light.mpStarPacket == NULL) {
        return;
    }

    g_env_light.mpStarPacket->mpTex = (u8*)dComIfG_getObjectRes("Always", 0x4a);
    g_env_light.mpStarPacket->mEffect[0].field_0x28 = 1.0f;
    g_env_light.mpStarPacket->mEffectNum = 0;
}


void dKyr_star_move() {
    dKankyo_star_Packet* packet = g_env_light.mpStarPacket;
    packet->mEffectNum = g_env_light.mStarCount;

    if (packet->mEffectNum != 0) {
        packet->mEffect[0].field_0x28 = 1.0f;
    }
}

void cloud_shadow_move() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_cloud_Packet* packet = g_env_light.mpCloudPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);

    Mtx camMtx;
    cXyz wind_vecpow = dKyw_get_wind_vecpow();
    cXyz* wind_vec = dKyw_get_wind_vec();
    cXyz center;
    cXyz spA0;
    cXyz sp94;
    cXyz sp88;
    cXyz sp7C;
    cXyz pos;
    cXyz sp64;
    cXyz sp58;

    f32 sp44 = 400.0f;
    f32 sp40;
    f32 sp3C = 1.0f;
    f32 wind_pow = dKyw_get_wind_pow();

    if (dComIfGd_getView() != NULL) {
        MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
    } else {
        return;
    }

    if (packet->mCount <= g_env_light.mMoyaCount) {
        packet->mCount = (s16)g_env_light.mMoyaCount;
    }

    if (packet->mCount != 0) {
        if (g_env_light.mMoyaMode == 8 || g_env_light.mMoyaMode == 10) {
            if ((g_Counter.mCounter0 & 128) == 0) {
                cLib_addCalc(&g_env_light.field_0xebc, 1.0f, 0.1f, 0.01f + cM_rndFX(0.005f), 0.000001f);
            } else {
                cLib_addCalc(&g_env_light.field_0xebc, 0.3f, 0.1f, 0.01f, 0.000001f);
            }

            if (g_env_light.wether >= 3) {
                cLib_addCalc(&g_env_light.field_0xebc, 1.0f, 0.5f, 0.1f, 0.000001f);
            }
        }

        if (g_env_light.mMoyaMode == 4 || g_env_light.mMoyaMode == 11) {
            wind_vecpow.x = wind_vec->x * (0.6f + (0.4f * dKyw_get_wind_pow()));
            wind_vecpow.y = wind_vec->y * (0.6f + (0.4f * dKyw_get_wind_pow()));
            wind_vecpow.z = wind_vec->z * (0.6f + (0.4f * dKyw_get_wind_pow()));
        }

        f32 sp28;
        if (dComIfGd_getView() != NULL) {
            sp28 = dComIfGd_getView()->fovy / 40.0f;
            if (sp28 >= 1.0f) {
                sp28 = 1.0f;
            }
        } else {
            sp28 = 1.0f;
        }

        sp40 = 1200.0f;
        f32 rnd_pos = 1400.0f;
        dKy_set_eyevect_calc2(camera, &center, sp40, sp40);

        for (int i = 0; i < packet->mCount; i++) {
            switch (packet->mCloudEff[i].mStatus) {
            case 0:
                packet->mCloudEff[i].mBasePos.x = center.x;
                packet->mCloudEff[i].mBasePos.y = center.y;
                if (g_env_light.mMoyaMode == 8) {
                    packet->mCloudEff[i].mBasePos.y = -300.0f;
                }
                packet->mCloudEff[i].mBasePos.z = center.z;

                packet->mCloudEff[i].mPosition.x = cM_rndFX(rnd_pos);
                packet->mCloudEff[i].mPosition.y = cM_rndFX(rnd_pos);
                packet->mCloudEff[i].mPosition.z = cM_rndFX(rnd_pos);

                packet->mCloudEff[i].field_0x28 = 0.5f + cM_rndF(0.5f);
                packet->mCloudEff[i].mAlpha = 0.0f;
                packet->mCloudEff[i].field_0x2c = cM_rndF(65535.0f);
                packet->mCloudEff[i].mPntWindSpeed.x = 0.0f;
                packet->mCloudEff[i].mPntWindSpeed.y = 0.0f;
                packet->mCloudEff[i].mPntWindSpeed.z = 0.0f;

                packet->mCloudEff[i].mStatus++;
                break;
            case 1:
            case 2: {
                pos.x = packet->mCloudEff[i].mBasePos.x + packet->mCloudEff[i].mPosition.x;
                pos.y = packet->mCloudEff[i].mBasePos.y + packet->mCloudEff[i].mPosition.y;
                pos.z = packet->mCloudEff[i].mBasePos.z + packet->mCloudEff[i].mPosition.z;

                f32 sp34 = (0.5f * (1.0f + cM_ssin(packet->mCloudEff[i].field_0x2c)));
                f32 sp30 = cM_scos(packet->mCloudEff[i].field_0x2c);
                packet->mCloudEff[i].field_0x2c += 100;
                f32 sp2C = (sp44 * packet->mCloudEff[i].field_0x28);

                if (g_env_light.mMoyaMode != 5) {
                    packet->mCloudEff[i].mPosition.x += (0.6f + (0.4f * sp34)) * (sp2C * (wind_vecpow.x * (wind_vecpow.x * wind_vecpow.x)));
                    packet->mCloudEff[i].mPosition.y += (0.6f * (sp2C * (wind_vecpow.y * (wind_vecpow.y * wind_vecpow.y)))) + (0.08f * sp2C * (sp30 * dKyw_get_wind_pow()));
                    packet->mCloudEff[i].mPosition.z += (0.6f + (0.4f * sp34)) * (sp2C * (wind_vecpow.z * (wind_vecpow.z * wind_vecpow.z)));
                } else {
                    packet->mCloudEff[i].mPosition.x += sp30;
                    packet->mCloudEff[i].mPosition.y += (0.6f * (0.027000003f * sp2C)) + (0.3f * sp30 * (0.08f * sp2C));
                    packet->mCloudEff[i].mPosition.z += sp30;
                }

                if (g_env_light.mMoyaMode == 6) {
                    packet->mCloudEff[i].mPosition.y += 23.0f * packet->mCloudEff[i].field_0x28;
                } else if (g_env_light.mMoyaMode == 8) {
                    if ((i & 1) == 0) {
                        packet->mCloudEff[i].mPosition.y += 20.0f * packet->mCloudEff[i].field_0x28;
                    }
                } else if (g_env_light.mMoyaMode == 10) {
                    packet->mCloudEff[i].mPosition.y += 20.0f * packet->mCloudEff[i].field_0x28 * dKyw_get_wind_pow();
                } else if (g_env_light.mMoyaMode == 11) {
                    packet->mCloudEff[i].mPosition.y += 120.0f * packet->mCloudEff[i].field_0x28 * dKyw_get_wind_pow();
                }

                pos.x = packet->mCloudEff[i].mBasePos.x + packet->mCloudEff[i].mPosition.x;
                pos.y = packet->mCloudEff[i].mBasePos.y + packet->mCloudEff[i].mPosition.y;
                pos.z = packet->mCloudEff[i].mBasePos.z + packet->mCloudEff[i].mPosition.z;

                if (pos.abs(center) > rnd_pos) {
                    packet->mCloudEff[i].mBasePos.x = center.x;
                    packet->mCloudEff[i].mBasePos.y = center.y;
                    if (g_env_light.mMoyaMode == 8) {
                        packet->mCloudEff[i].mBasePos.y = -300.0f;
                    }
                    packet->mCloudEff[i].mBasePos.z = center.z;

                    if (pos.abs(center) > rnd_pos + (0.1f * rnd_pos)) {
                        packet->mCloudEff[i].mPosition.x = cM_rndFX(rnd_pos);
                        packet->mCloudEff[i].mPosition.y = cM_rndFX(rnd_pos);
                        packet->mCloudEff[i].mPosition.z = cM_rndFX(rnd_pos);
                    } else {
                        cLib_addCalc(&packet->mCloudEff[i].mAlpha, 0.0f, 0.5f, 0.1f, 0.01f);
                        if (packet->mCloudEff[i].mAlpha < 0.01f) {
                            get_vectle_calc(&pos, &center, &sp64);
                            sp64.x += cM_rndF(0.5f);
                            sp64.y += cM_rndF(0.5f);
                            sp64.z += cM_rndF(0.5f);

                            packet->mCloudEff[i].mPosition.x = sp64.x * rnd_pos;
                            packet->mCloudEff[i].mPosition.y = sp64.y * rnd_pos;
                            packet->mCloudEff[i].mPosition.z = sp64.z * rnd_pos;
                        }
                    }

                    packet->mCloudEff[i].mAlpha = 0.0f;
                }
                break;
            }
            case 3:
                packet->mCloudEff[i].mStatus = 0;
                break;
            }

            pos.x = packet->mCloudEff[i].mBasePos.x + packet->mCloudEff[i].mPosition.x;
            pos.y = packet->mCloudEff[i].mBasePos.y + packet->mCloudEff[i].mPosition.y;
            pos.z = packet->mCloudEff[i].mBasePos.z + packet->mCloudEff[i].mPosition.z;
            
            f32 sp20 = 0.0f;
            f32 sp1C = 700.0f;
            f32 sp24 = pos.abs(camera->view.lookat.eye);

            f32 sp18 = (sp24 / rnd_pos);
            if (sp18 > 1.0f) {
                sp18 = 1.0f;
            }
            sp18 = sp18;

            f32 alpha_target;
            if (sp24 < sp1C) {
                if (sp24 < sp1C - 400.0f) {
                    alpha_target = 0.0f;
                } else {
                    alpha_target = (sp24 - (sp1C - 400.0f)) / (sp1C - (sp1C - 400.0f));
                    if (alpha_target < 0.0f) {
                        alpha_target = 0.0f;
                    } else if (alpha_target > 1.0f) {
                        alpha_target = 1.0f;
                    }
                }
            } else {
                f32 sp14 = 0.8f * (sp40 + rnd_pos);
                if (sp24 < 0.5f * sp14) {
                    alpha_target = 1.0f;
                } else {
                    alpha_target = (sp24 - (0.5f * sp14)) / (sp14 - (0.5f * sp14));
                    if (alpha_target < 0.0f) {
                        alpha_target = 0.0f;
                    } else if (alpha_target > 1.0f) {
                        alpha_target = 1.0f;
                    }
                    alpha_target = 1.0f - alpha_target;
                }
            }

            packet->mCloudEff[i].mSize = (44.0f + (408.0f * sp18)) * sp28;

            f32 alpha_max = 0.12f;
            if (g_env_light.mMoyaMode == 1 || g_env_light.mMoyaMode == 8) {
                alpha_max = 0.24f;
            } else if (g_env_light.mMoyaMode == 10) {
                alpha_max = 0.2f * dKyw_get_wind_pow();
            } else if (g_env_light.mMoyaMode == 11) {
                alpha_max = dKyw_get_wind_pow() * dKyw_get_wind_pow();
            } else if (g_env_light.mMoyaMode == 2) {
                alpha_max = 0.36f;
            } else if (g_env_light.mMoyaMode == 4) {
                alpha_max = 0.38f * dKyw_get_wind_pow();
            } else if (g_env_light.mMoyaMode == 50) {
                alpha_max = 0.25f * (envlight->senses_effect_strength * envlight->senses_effect_strength * envlight->senses_effect_strength);
                packet->mCloudEff[i].mAlpha = alpha_max * alpha_target;
            } else if (g_env_light.mMoyaMode == 5) {
                alpha_max = 0.09f;
            } else if (g_env_light.mMoyaMode == 6) {
                alpha_max = 0.13f;
            }

            if (g_env_light.field_0xe92 == 1) {
                alpha_max = 0.3f;
            }

            if (g_env_light.mMoyaMode == 9) {
                if (dKyw_get_wind_pow() > 0.7f) {
                    alpha_max = 0.36f;
                } else {
                    alpha_max = 0.1f;
                }
            }

            f32 sp10 = 1.0f;
            s8 sp8;
            sp10 = dKy_move_room_ratio(&player->tevStr, &sp8);
            packet->mCloudEff[i].mAlpha *= sp10;

            if (i > g_env_light.mMoyaCount - 1) {
                alpha_max = 0.0f;
                if (packet->mCloudEff[i].mAlpha < 0.001f && i == packet->mCount - 1) {
                    packet->mCount--;
                }
            }

            if (strcmp(dComIfGp_getStartStageName(), "D_MN05A") == 0) {
                dKankyo_mud_Packet* mud_packet = g_env_light.mpMudPacket;
                if (mud_packet != NULL) {
                    alpha_max *= mud_packet->field_0x1c3c;
                }
            }

            cLib_addCalc(&packet->mCloudEff[i].mAlpha, alpha_max * alpha_target, 0.1f, 0.1f, 0.001f);
        }
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_cloud.capture(packet->mCount, [&](int i) {
        return packet->mCloudEff[i].mBasePos + packet->mCloudEff[i].mPosition;
    });
#endif
}

void vrkumo_move() {
    cXyz wind_vecpow = dKyw_get_wind_vecpow();
    dKankyo_vrkumo_Packet* vrkumo_packet = g_env_light.mpVrkumoPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    cXyz sp80;

    f32 sp3C = 0.0f;
    cXyz* wind_vec = dKyw_get_wind_vec();

    f32 sp70, sp6C, sp68, sp64, sp60;
    f32 sp5C, sp58, sp54, sp50, sp4C;
    if (dKy_darkworld_check()) {
        sp70 = 80.0f;
        sp6C = 0.0f;
        sp68 = 0.0f;
        sp64 = 0.98f;
        sp60 = 0.75f;
        sp5C = sp70;
        sp58 = sp6C;
        sp54 = sp68;
        sp50 = sp64;
        sp4C = sp60;
    } else {
        sp70 = 10.0f;
        sp6C = 2500.0f;
        sp68 = 2500.0f;
        sp64 = 0.99f;
        sp60 = 1.0f;
        sp5C = 25.0f;
        sp58 = 1200.0f;
        sp54 = 1200.0f;
        sp50 = 0.95f;
        sp4C = 1.0f;
    }

    if (strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0) {
        sp58 = 4000.0f;
        sp54 = 2000.0f;
    }

    f32 strength = g_env_light.mVrkumoStrength;
    sp70 += strength * (sp5C - sp70);
    sp6C += strength * (sp58 - sp6C);
    sp68 += strength * (sp54 - sp68);
    sp64 += strength * (sp50 - sp64);
    sp60 += strength * (sp4C - sp60);

    int stage_type = dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());

    if (dComIfGd_getView() != NULL) {
        f32 sp2C = 0.0f;

        dStage_FileList_dt_c* filelist = NULL;
        if (dComIfGp_roomControl_getStayNo() >= 0) {
            filelist = dComIfGp_roomControl_getStatusRoomDt(dComIfGp_roomControl_getStayNo())->getFileListInfo();
        }

        if (filelist != NULL) {
            sp2C = dStage_FileList_dt_SeaLevel(filelist);
            #if DEBUG
            if (g_kankyoHIO.vrbox.field_0x14) {
                sp2C = g_kankyoHIO.vrbox.m_horizonHeight;
            } else {
                g_kankyoHIO.vrbox.m_horizonHeight = sp2C;
            }
            #endif
        }

        sp6C -= 0.09f * (camera->view.lookat.eye.y - sp2C);
    }

    for (int i = 0; i < 100; i++) {
        s16 sp8;
        f32 sp34;
        f32 var_f31;
        switch (vrkumo_packet->mVrkumoEff[i].mStatus) {
        case 0:
            sp8 = cM_rndF(65535.0f);
            sp34 = cM_rndF(18000.0f);
            if (sp34 > 15000.0f) {
                sp34 = 14000.0 + cM_rndF(1000.0f);
            }

            var_f31 = sp34 * cM_ssin(sp8);
            // @bug - parenthesis should not be on the condition
            if ((f32)fabs(var_f31 < 5000.0f)) {
                if (var_f31 > 0.0f) {
                    var_f31 += 5000.0f;
                } else {
                    var_f31 -= 5000.0f;
                }
            }
            vrkumo_packet->mVrkumoEff[i].mPosition.x = var_f31;

            vrkumo_packet->mVrkumoEff[i].mPosition.y = 0.0f;

            var_f31 = sp34 * cM_scos(sp8);
            // @bug - parenthesis should not be on the condition
            if ((f32)fabs(var_f31 < 5000.0f)) {
                if (var_f31 > 0.0f) {
                    var_f31 += 5000.0f;
                } else {
                    var_f31 -= 5000.0f;
                }
            }
            vrkumo_packet->mVrkumoEff[i].mPosition.z = var_f31;

            vrkumo_packet->mVrkumoEff[i].mHeight = 0.3f * cM_rndFX(0.3f);
            vrkumo_packet->mVrkumoEff[i].mAlpha = 0.0f;
            vrkumo_packet->mVrkumoEff[i].mSpeed = 0.4f + cM_rndF(2.0f);

            vrkumo_packet->mVrkumoEff[i].mStatus++;
            break;
        case 1:
            sp80 = vrkumo_packet->mVrkumoEff[i].mPosition;
            sp80.y = 0.0f;

            if (sp80.abs() > 15000.0f) {
                if (sp80.abs() > 15100.0f) {
                    sp8 = cM_rndF(65535.0f);
                    sp34 = cM_rndF(18000.0f);
                    if (sp34 > 15000.0f) {
                        sp34 = 14000.0 + cM_rndF(1000.0f);
                    }
                    var_f31 = sp34 * cM_ssin(sp8);

                    // @bug - parenthesis should not be on the condition
                    if ((f32)fabs(var_f31 < 5000.0f)) {
                        if (var_f31 > 0.0f) {
                            var_f31 += 5000.0f;
                        } else {
                            var_f31 -= 5000.0f;
                        }
                    }
                    vrkumo_packet->mVrkumoEff[i].mPosition.x = var_f31;

                    vrkumo_packet->mVrkumoEff[i].mPosition.y = 0.0f;

                    var_f31 = sp34 * cM_scos(sp8);

                    // @bug - parenthesis should not be on the condition
                    if ((f32)fabs(var_f31 < 5000.0f)) {
                        if (var_f31 > 0.0f) {
                            var_f31 += 5000.0f;
                        } else {
                            var_f31 -= 5000.0f;
                        }
                    }
                    vrkumo_packet->mVrkumoEff[i].mPosition.z = var_f31;
                } else {
                    vrkumo_packet->mVrkumoEff[i].mPosition.x = -vrkumo_packet->mVrkumoEff[i].mPosition.x;
                    vrkumo_packet->mVrkumoEff[i].mPosition.z = -vrkumo_packet->mVrkumoEff[i].mPosition.z;
                }
                vrkumo_packet->mVrkumoEff[i].mAlpha = 0.0f;
            }

            if (strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0) {
                wind_vecpow.x = -0.7f;
                wind_vecpow.z = 0.0f;
            } else if (strcmp(dComIfGp_getStartStageName(), "R_SP30") == 0) {
                wind_vecpow.x = (0.3f * wind_vec->x) + (0.5f * wind_vecpow.x);
                wind_vecpow.z = (0.3f * wind_vec->z) + (0.5f * wind_vecpow.z);
            }

            if (vrkumo_packet->mVrkumoEff[i].mAlpha <= 0.0f) {
                vrkumo_packet->mVrkumoEff[i].mPosition.x += wind_vecpow.x * (sp70 + ((i / 100.0f) * sp70));
                vrkumo_packet->mVrkumoEff[i].mPosition.z += wind_vecpow.z * (sp70 + ((i / 100.0f) * sp70));
            } else {
                vrkumo_packet->mVrkumoEff[i].mPosition.x += wind_vecpow.x * (sp70 * vrkumo_packet->mVrkumoEff[i].mSpeed) * vrkumo_packet->mVrkumoEff[i].mDistFalloff;
                vrkumo_packet->mVrkumoEff[i].mPosition.z += wind_vecpow.z * (sp70 * vrkumo_packet->mVrkumoEff[i].mSpeed) * vrkumo_packet->mVrkumoEff[i].mDistFalloff;
            }
            break;
        case 3:
            break;
        }

        cXyz sp74;
        sp74 = vrkumo_packet->mVrkumoEff[i].mPosition;
        sp74.y = 0.0f;

        f32 sp24 = sp74.abs();
        f32 sp20 = 1.0f - (sp24 / 15000.0f);
        if (sp20 < 0.0f) {
            sp20 = 0.0f;
        }

        f32 spC = 1.0f;

        f32 sp1C = i / 100.0f;
        f32 sp44 = 1.0f - sp20;
        sp44 = 1.0f - (sp44 * sp44 * sp44);
        vrkumo_packet->mVrkumoEff[i].mPosition.y = (500.0f * sp1C) + (sp6C + (sp68 * sp44));

        sp20 = sp24 / 15000.0f;
        if (sp20 > 1.0f) {
            sp20 = 1.0f;
        }
        sp20 = 1.0f - (0.6f * (sp20 * sp20 * sp20 * sp20));
        vrkumo_packet->mVrkumoEff[i].mDistFalloff = sp20;

        f32 max_alpha;
        f32 alpha_step = 0.025f;
        f32 sp10 = 1.0f;
        if (i >= g_env_light.mVrkumoCount) {
            alpha_step = 0.025f;
            max_alpha = 0.0f;
        } else if (vrkumo_packet->mVrkumoEff[i].mDistFalloff < 0.5f) {
            alpha_step = 0.025f;
            max_alpha = 0.0f;
        } else {
            max_alpha = sp10;
        }

        max_alpha *= spC;
        cLib_addCalc(&vrkumo_packet->mVrkumoEff[i].mAlpha, max_alpha, 0.5f, alpha_step, 0.001f);
    }

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    s_vrkumo.capture(100, [&](int i) {
        return vrkumo_packet->mVrkumoEff[i].mPosition;
    });
#endif
}

#if !defined(DUSK_PICA_GAME_DRAW)
static void dKr_cullVtx_Set(IF_DUSK(bool const vtxColor = false)) {
    GXSetCullMode(GX_CULL_NONE);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
#if TARGET_PC
    if (vtxColor) {
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    }
#endif
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
#if TARGET_PC
    if (vtxColor) {
        GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    }
#endif
}
#endif

// Native 3DS: a colour that changes per sprite travels in the vertices instead
// of a TEV register, so a whole loop of sprites shares one GX state and the
// merge scope of its packet (NativeImmediateMerge) makes it one draw.
#if defined(DUSK_TARGET_3DS)
#define KYR_3DS(x) x
#define KYR_NOT_3DS(x)
#define KYR_3DS_ELSE(a, b) a
#else
#define KYR_3DS(x)
#define KYR_NOT_3DS(x) x
#define KYR_3DS_ELSE(a, b) b
#endif
#if defined(DUSK_PICA_GAME_DRAW)
#define KYR_PICA_ELSE(a, b) a
#else
#define KYR_PICA_ELSE(a, b) b
#endif

#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
// Native 3DS: snow is drawn with GX clipping disabled, one quad per flake
// and pass (plus a reflection in some Snowpeak rooms). Quads that cannot
// produce a pixel are skipped before GXBegin: no GX encoding and no CPU-route
// vertices. The drawn quads keep their order and state: the same picture.
// - Behind the camera: every corner has z_eye > 1, so w = -z_eye < 0, and
//   with the projection's z row (p4 < 1, p5 <= 0) z_clip < -w: all four
//   corners lie outside the near plane. GX_CLIP_DISABLE sets XF 0x1005 bit 0
//   only (clipping detection); trivial rejection stays on and drops a
//   primitive wholly outside one plane. On the PICA every point of such a
//   quad has w < 0, outside its [-w, 0] depth slab: the clip-disabled routes
//   (PICA clipping, or the whole-draw behind-camera cull) draw none of it.
// - Beyond one scissor edge: every corner in front of the camera, projected
//   well inside the GX setup unit's coordinate range (no wrap) and past the
//   same edge of the scissor box. With w > 0 a quad covers only the convex
//   hull of its projected corners, and the scissor bounds every pixel on GX
//   and on PICA alike (the raster plan clips to the same box).
// Projection, viewport and scissor come from the GX registers in effect;
// anything missing or unusual turns the matching test off. The margins (16
// EFB pixels, depth relative to the size of the terms) are far above the
// float32/float24 rounding of the renderer's own transform of the corners.
struct KyrSnowCull {
    f32 eye[3][4];                   // position matrix the quads are drawn with
    f32 px, pxz, py, pyz;            // x_c = px*x + pxz*z, y_c = py*y + pyz*z, w = -z
    f32 cx, sx, cy, sy;              // GX screen = c + s * x_c / w, EFB pixels
    f32 left, right, top, bottom;    // scissor box, EFB pixels
    bool behindTest, lateral;
    u32 quads, behind, outside;
    static bool readXf(const dusk::native::gx::CommandRegisters& regs, unsigned address, f32& value) {
        if (!regs.xfValid[address]) {
            return false;
        }
        std::memcpy(&value, &regs.xf[address], sizeof(f32));
        return std::isfinite(value);
    }
    explicit KyrSnowCull(Mtx m) : behindTest(false), lateral(false), quads(0), behind(0), outside(0) {
        for (int r = 0; r < 3; r++) {
            for (int c = 0; c < 4; c++) {
                eye[r][c] = m[r][c];
            }
        }
        dusk::native::gx::CommandStream* stream = dusk::native::gx::commandStream();
        if (stream == NULL || !stream->idle()) {
            return;
        }
        const dusk::native::gx::CommandRegisters& regs = stream->registers();
        if (!regs.xfValid[0x1026] || regs.xf[0x1026] != 0) {
            return; // not perspective: w is not -z_eye
        }
        f32 pz, pzw;
        if (readXf(regs, 0x1024, pz) && readXf(regs, 0x1025, pzw)) {
            // (pz - 1) * z_eye + pzw < 0 for every z_eye > 1: outside the near plane.
            behindTest = pz < 1.0f && pzw <= 0.0f;
        }
        const unsigned needed[] = {0x1020, 0x1021, 0x1022, 0x1023, 0x101a, 0x101b, 0x101d, 0x101e};
        f32 value[8];
        for (int n = 0; n < 8; n++) {
            if (!readXf(regs, needed[n], value[n])) {
                return;
            }
        }
        // Default 342-pixel scissor offset only (the raster plan refuses others).
        if (!regs.bpValid[0x20] || !regs.bpValid[0x21] ||
            (regs.bpValid[0x59] && (regs.bp[0x59] & 0x3ffff) != (171u | (171u << 9)))) {
            return;
        }
        px = value[0]; pxz = value[1]; py = value[2]; pyz = value[3];
        sx = value[4]; sy = value[5]; cx = value[6] - 340.0f; cy = value[7] - 340.0f;
        left = f32(int((regs.bp[0x20] >> 12) & 2047) - 342);
        top = f32(int(regs.bp[0x20] & 2047) - 342);
        right = f32(int((regs.bp[0x21] >> 12) & 2047) - 341);
        bottom = f32(int(regs.bp[0x21] & 2047) - 341);
        lateral = sx != 0.0f && sy != 0.0f;
    }
    // The corners as drawn: pos[n] + scale * add. NaN or infinity never cull.
    bool skip(const cXyz* pos, f32 scale, const cXyz& add) {
        ++quads;
        if (!behindTest && !lateral) {
            return false;
        }
        // The first corner selects which proof is still possible. A quad
        // behind the eye cannot also satisfy a projected screen-edge test.
        bool depthOnly = !lateral;
        unsigned side = 15u;
        for (int n = 0; n < 4; n++) {
            const f32 x = pos[n].x + (scale * add.x), y = pos[n].y + (scale * add.y), z = pos[n].z + (scale * add.z);
            const auto eyeRow = [&](int r, f32& magnitude) {
                const f32 a = eye[r][0] * x, b = eye[r][1] * y, c = eye[r][2] * z;
                magnitude = std::fabs(a) + std::fabs(b) + std::fabs(c) + std::fabs(eye[r][3]);
                return a + b + c + eye[r][3];
            };
            f32 depthMagnitude;
            const f32 depth = eyeRow(2, depthMagnitude);
            if (n == 0 && depth > 0.0f) depthOnly = true;
            if (depthOnly) {
                if (!behindTest || !(depth > 1.0f + depthMagnitude * (1.0f / 1024.0f))) return false;
                continue;
            }

            f32 xMagnitude, yMagnitude;
            const f32 eyeX = eyeRow(0, xMagnitude), eyeY = eyeRow(1, yMagnitude);
            const f32 largest = std::fmax(xMagnitude, std::fmax(yMagnitude, depthMagnitude));
            const f32 w = -depth;
            if (!(w > 1.0f + largest * (1.0f / 128.0f))) return false;
            const f32 sxPos = cx + sx * ((px * eyeX + pxz * depth) / w);
            const f32 syPos = cy + sy * ((py * eyeY + pyz * depth) / w);
            if (!(sxPos > -256.0f && sxPos < 1536.0f && syPos > -256.0f && syPos < 1536.0f)) return false;
            const f32 mx = 16.0f + std::fabs(sxPos - cx) * (1.0f / 256.0f);
            const f32 my = 16.0f + std::fabs(syPos - cy) * (1.0f / 256.0f);
            side &= (sxPos > right + mx ? 1u : 0u) | (sxPos < left - mx ? 2u : 0u) |
                    (syPos > bottom + my ? 4u : 0u) | (syPos < top - my ? 8u : 0u);
            if (!side) return false;
        }
        if (depthOnly) ++behind;
        else ++outside;
        return true;
    }
};

// The GX stream draws a fixed-count primitive larger than its 64 KiB scratch
// in chunks (CommandStream split); the star list is still issued in
// primitives that fit (4,095 of the 16-byte star vertices), sized so that the
// 1,200 plain stars stay the one primitive they always were.
static const int kyrStarPrimitiveVertices = 3600;
#endif

#if defined(DUSK_PICA_GAME_DRAW)
// Native: a quad whose four corners are all behind the eye (clip w <= 0),
// or all above or all below the clip volume (y > w, y < -w, with 1 %
// slack), is left out by hand (1,972 of 2,000 flakes in 170,
// 11.4 ms of work a picture; the shots unchanged). Each test is one half-space
// of homogeneous clip space, so the whole quad lies in it and the PICA would
// clip it whole. The stereo left eye changes only the clip x row (the
// screen's horizontal), which is never tested; w and y are the same for
// both eyes. Corners as drawn: pos[n] + scale * add, in the world space of
// the view's projection-view matrix. NaN never culls.
struct KyrSnowCull {
    u32 quads = 0, behind = 0, outside = 0;
    bool behindTest = false, lateral = false;
    const Mtx44* clip = NULL;
    explicit KyrSnowCull(Mtx) {
        if (dComIfGd_getView() != NULL) {
            clip = dComIfGd_getProjViewMtx();
            behindTest = true;
        }
    }
    // The billboard form (every build): rows y and w of the
    // clip matrix times camMtx's first two columns and translation, so a
    // corner c + camMtx * (sx * size, sy * size + sk * skew, 0) needs two
    // products and no world corner. Same tests, same slack.
    f32 axisX[2], axisY[2], shift[2];
    void axes(const Mtx camMtx) {
        if (clip == NULL) {
            return;
        }
        const Mtx44& m = *clip;
        for (int i = 0; i < 2; i++) {
            const int r = i == 0 ? 1 : 3;
            axisX[i] = m[r][0] * camMtx[0][0] + m[r][1] * camMtx[1][0] + m[r][2] * camMtx[2][0];
            axisY[i] = m[r][0] * camMtx[0][1] + m[r][1] * camMtx[1][1] + m[r][2] * camMtx[2][1];
            shift[i] = m[r][0] * camMtx[0][3] + m[r][1] * camMtx[1][3] + m[r][2] * camMtx[2][3] + m[r][3];
        }
    }
    bool skipBoard(const cXyz& c, f32 size, f32 skew, const f32 (*corner)[4]) {
        ++quads;
        if (clip == NULL) {
            return false;
        }
        const Mtx44& m = *clip;
        const f32 centreY = m[1][0] * c.x + m[1][1] * c.y + m[1][2] * c.z + shift[0];
        const f32 centreW = m[3][0] * c.x + m[3][1] * c.y + m[3][2] * c.z + shift[1];
        u32 back = 0, above = 0, below = 0;
        for (int k = 0; k < 4; k++) {
            const f32 ox = corner[k][0] * size, oy = corner[k][1] * size + corner[k][2] * skew;
            const f32 cy = centreY + axisX[0] * ox + axisY[0] * oy;
            const f32 cw = centreW + axisX[1] * ox + axisY[1] * oy;
            const f32 slack = 0.01f * fabsf(cw) + 0.01f;
            back += cw <= 0.0f ? 1u : 0u;
            above += cy > cw + slack ? 1u : 0u;
            below += cy < -cw - slack ? 1u : 0u;
        }
        return counted(back, above, below);
    }
    bool counted(u32 back, u32 above, u32 below) {
        if (back == 4) {
            ++behind;
        } else if (above == 4 || below == 4) {
            ++outside;
        } else {
            return false;
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++dusk::pica::profile::weatherTimes.culled;
#endif
        return true;
    }
    bool skip(const cXyz* pos, f32 scale, const cXyz& add) {
        ++quads;
        if (clip == NULL) {
            return false;
        }
        const Mtx44& m = *clip;
        u32 back = 0, above = 0, below = 0;
        for (int k = 0; k < 4; k++) {
            const f32 x = pos[k].x + scale * add.x;
            const f32 y = pos[k].y + scale * add.y;
            const f32 z = pos[k].z + scale * add.z;
            const f32 cy = m[1][0] * x + m[1][1] * y + m[1][2] * z + m[1][3];
            const f32 cw = m[3][0] * x + m[3][1] * y + m[3][2] * z + m[3][3];
            const f32 slack = 0.01f * fabsf(cw) + 0.01f;
            back += cw <= 0.0f ? 1u : 0u;
            above += cy > cw + slack ? 1u : 0u;
            below += cy < -cw - slack ? 1u : 0u;
        }
        return counted(back, above, below);
    }
};
#endif
#if defined(DUSK_PICA_GAME_DRAW)
static void dKyr_draw_rev_moon(Mtx drawMtx, u8** tex);
// The moon and its halo as native draws: the stages, maps, colours and quads
// of dKyr_drawSun and dKyr_draw_rev_moon. camMtx arrives turned for the moon;
// the halo turns it again, as the original does. withReflection: the moon's
// reflection (F_SP127) is drawn after each of the two quads, as there.
static void dKyr_nativeMoon(Mtx drawMtx, u8** tex, int texidx, int weekday, f32 flipX, const cXyz& center,
                            Mtx camMtx, f32 size, bool withReflection) {
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    static const f32 dayscale[8] = {
        1.0f, 0.83f, 0.6f, 0.78f,
        1.0f, 0.78f, 0.6f, 0.83f,
    };
    GXColor color_reg0 = {0, 0, 0, u8(255.0f * sun_packet->mMoonAlpha)};
    GXColor color_reg1 = {0, 0, 0, 0xFF};
    dnativefx::Effect fx;
    fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
    fx.map(GX_TEXMAP1, (ResTIMG*)tex[1]);
    fx.map(GX_TEXMAP2, (ResTIMG*)tex[texidx + 2]);
    fx.noChannel();
    fx.texgens(3);
    fx.stages(3);
    fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    fx.colorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    fx.add(GX_TEVSTAGE0, true);
    fx.order(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    fx.colorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
    fx.alphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    fx.add(GX_TEVSTAGE1, false);
    fx.order(GX_TEVSTAGE2, GX_TEXCOORD2, GX_TEXMAP2, GX_COLOR_NULL);
    fx.colorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
    fx.alphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
    fx.add(GX_TEVSTAGE2, false);
    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
    fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    fx.zmode(true, GX_LEQUAL, false);
    fx.cull(GX_CULL_NONE);
    fx.position(drawMtx);
    for (int i = 0; i < 2; i++) {
        if (i == 1) {
            // The halo: one stage, the ball image, added light.
            fx.map(GX_TEXMAP0, (ResTIMG*)lenz_packet->mpResBall);
            fx.stages(1);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE0, true);
            fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
            size *= 2.3f;
            color_reg0.a = 40.0f * sun_packet->mMoonAlpha;
            color_reg0.r = 0xFF;
            color_reg0.g = 0xFF;
            color_reg0.b = 0xCF;
            color_reg1.r = 0xC5;
            color_reg1.g = 0x69;
            color_reg1.b = 0x23;
            Mtx rotMtx;
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(50.0f * flipX));
            MTXConcat(camMtx, rotMtx, camMtx);
        }
        fx.color(GX_TEVREG0, color_reg0);
        fx.color(GX_TEVREG1, color_reg1);
        const f32 corner[4][2] = {
            {-size * flipX, size},
            {size * flipX, size},
            {i == 0 ? size * flipX : (size * flipX) * dayscale[weekday], i == 0 ? -size : -size * dayscale[weekday]},
            {-size * flipX, -size},
        };
        cXyz pos[4];
        for (int k = 0; k < 4; k++) {
            Vec in = {corner[k][0], corner[k][1], 0.0f}, out;
            cMtx_multVec(camMtx, &in, &out);
            pos[k].x = center.x + out.x;
            pos[k].y = center.y + out.y;
            pos[k].z = center.z + out.z;
        }
        fx.quad(pos, 0, 0, 0xFF, 0xFF);
        if (withReflection) {
            dKyr_draw_rev_moon(drawMtx, tex);
        }
    }
}
#endif

static void dKyr_draw_rev_moon(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    cXyz pos[4];

    u16 date = dComIfGs_getDate();
    cXyz sp60 = camera->view.lookat.eye + g_env_light.moon_pos;
    sp60.y = camera->view.lookat.eye.y - g_env_light.moon_pos.y;

    cXyz moon_pos;
    moon_pos.x = sp60.x - camera->view.lookat.eye.x;
    moon_pos.y = sp60.y - camera->view.lookat.eye.y;
    moon_pos.z = sp60.z - camera->view.lookat.eye.z;

    Vec vp, lp;

    int weekday = date % 8;
    if (g_env_light.getDaytime() < 180.0f) {
        if (weekday != 0) {
            weekday--;
        } else {
            weekday = 7;
        }
    }

    if (weekday != 4) {
        int texidx;
        f32 flipX;
        switch (weekday) {
        case 0:
            texidx = 0;
            flipX = 1.0f;
            break;
        case 1:
            texidx = 1;
            flipX = 1.0f;
            break;
        case 2:
            texidx = 2;
            flipX = 1.0f;
            break;
        case 3:
            texidx = 3;
            flipX = 1.0f;
            break;
        case 4:
            texidx = 0;
            flipX = 1.0f;
            break;
        case 5:
            texidx = 3;
            flipX = -1.0f;
            break;
        case 6:
            texidx = 2;
            flipX = -1.0f;
            break;
        case 7:
        default:
            texidx = 1;
            flipX = -1.0f;
            break;
        }

        GXColor color_reg0;
        color_reg0.r = g_env_light.fog_col.r;
        color_reg0.g = g_env_light.fog_col.g;
        color_reg0.b = g_env_light.fog_col.b;
        color_reg0.a = 0xFF;

        GXColor color_reg1;
        color_reg1.r = 0;
        color_reg1.g = 0;
        color_reg1.b = 0;
        color_reg1.a = 0xFF;

        Mtx camMtx;
        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            if (sun_packet->field_0x28 < 5) {
                sun_packet->field_0x28 += 2;
            }
            sun_packet->field_0x29 = 1;
            return;
        }

#if defined(DUSK_PICA_GAME_DRAW)
        {
            cXyz camfwd;
            dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camfwd);
            f32 cam_theta = atan2f(camfwd.x, camfwd.z);
            f32 moon_theta = atan2f(moon_pos.x, moon_pos.z);
            f32 sp3C = (moon_theta - cam_theta) / -(M_PI * 2);
            f32 rot = -(45.0f + (360.0f * sp3C));
            Mtx rotMtx;
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            f32 size = 8000.0f;
            if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
                size = 11000.0f;
            }
            dKyr_nativeMoon(drawMtx, tex, texidx, weekday, flipX, sp60, camMtx, size, false);
            return;
        }
#else
#if TARGET_PC
        static CachedTexObjs<8> texobj;
        load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
        load_cached_tex(texobj, (ResTIMG*)tex[1], GX_TEXMAP1);
        load_cached_tex(texobj, (ResTIMG*)tex[texidx + 2], GX_TEXMAP2);
#else
        TGXTexObj texobj;
        dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
        dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[1], GX_TEXMAP1);
        dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[texidx + 2], GX_TEXMAP2);
#endif

        GXSetNumChans(0);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevColor(GX_TEVREG1, color_reg1);
        GXSetNumTexGens(3);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetTexCoordGen(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(3);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
        GXSetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD2, GX_TEXMAP2, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
        GXSetNumIndStages(0);
        GXSetCullMode(GX_CULL_NONE);

        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX2, GX_CLR_RGBA, GX_RGBA4, 8);
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX2, GX_DIRECT);

        cXyz camfwd;
        f32 dayscale[8] = {
            1.0f, 0.83f, 0.6f, 0.78f,
            1.0f, 0.78f, 0.6f, 0.83f,
        };
        
        dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camfwd);

        f32 cam_distXZ = JMAFastSqrt((camfwd.x * camfwd.x) + (camfwd.z * camfwd.z));
        f32 cam_theta = atan2f(camfwd.x, camfwd.z);
        f32 cam_phi = atan2f(camfwd.y, cam_distXZ);

        f32 moon_distXZ = JMAFastSqrt((moon_pos.x * moon_pos.x) + (moon_pos.z * moon_pos.z));
        f32 moon_theta = atan2f(moon_pos.x, moon_pos.z);
        f32 moon_phi = atan2f(moon_pos.y, moon_distXZ);

        f32 sp3C = (moon_theta - cam_theta) / -(M_PI * 2);
        f32 rot = -(45.0f + (360.0f * sp3C));

        Mtx rotMtx;
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);
        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
        GXSetCurrentMtx(GX_PNMTX0);

        color_reg0.r = 0;
        color_reg0.g = 0;
        color_reg0.b = 0;

        f32 size = 8000.0f;
        if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
            size = 11000.0f;
        }

        color_reg0.a = 255.0f * sun_packet->mMoonAlpha;
        GXSetTevColor(GX_TEVREG0, color_reg0);

        for (int i = 0; i < 2; i++) {
            if (i == 1) {
#if TARGET_PC
                load_cached_tex(texobj, (ResTIMG*)lenz_packet->mpResBall, GX_TEXMAP0);
#else
                dKyr_set_btitex(&texobj, (ResTIMG*)lenz_packet->mpResBall);
#endif
                GXClearVtxDesc();
                GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
                GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
                GXSetNumTevStages(1);
                GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
                GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
                GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
                GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);

                size *= 2.3f;
                color_reg0.a = 40.0f * sun_packet->mMoonAlpha;

                color_reg0.r = 0xFF;
                color_reg0.g = 0xFF;
                color_reg0.b = 0xCF;

                color_reg1.r = 0xC5;
                color_reg1.g = 0x69;
                color_reg1.b = 0x23;

                rot = (50.0f * flipX);
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                GXSetCurrentMtx(GX_PNMTX0);
            }

            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetTevColor(GX_TEVREG1, color_reg1);

            vp.x = -size * flipX;
            vp.y = size;
            vp.z = 0.0f;
            cMtx_multVec(camMtx, &vp, &lp);
            pos[0].x = sp60.x + lp.x;
            pos[0].y = sp60.y + lp.y;
            pos[0].z = sp60.z + lp.z;

            vp.x = size * flipX;
            vp.y = size;
            vp.z = 0.0f;
            cMtx_multVec(camMtx, &vp, &lp);
            pos[1].x = sp60.x + lp.x;
            pos[1].y = sp60.y + lp.y;
            pos[1].z = sp60.z + lp.z;

            if (i == 0) {
                vp.x = size * flipX;
                vp.y = -size;
            } else {
                vp.x = (size * flipX) * dayscale[weekday];
                vp.y = -size * dayscale[weekday];
            }

            vp.z = 0.0f;
            cMtx_multVec(camMtx, &vp, &lp);
            pos[2].x = sp60.x + lp.x;
            pos[2].y = sp60.y + lp.y;
            pos[2].z = sp60.z + lp.z;

            vp.x = -size * flipX;
            vp.y = -size;
            vp.z = 0.0f;
            cMtx_multVec(camMtx, &vp, &lp);
            pos[3].x = sp60.x + lp.x;
            pos[3].y = sp60.y + lp.y;
            pos[3].z = sp60.z + lp.z;

            GXBegin(GX_QUADS, GX_VTXFMT0, 4);
            GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
            GXTexCoord2s16(0, 0);
            if (i == 0) {
                GXTexCoord2s16(0, 0);
                GXTexCoord2s16(0, 0);
            }

            GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
            GXTexCoord2s16(0xFF, 0);
            if (i == 0) {
                GXTexCoord2s16(0xFF, 0);
                GXTexCoord2s16(0xFF, 0);
            }

            GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
            GXTexCoord2s16(0xFF, 0xFF);
            if (i == 0) {
                GXTexCoord2s16(0xFF, 0xFF);
                GXTexCoord2s16(0xFF, 0xFF);
            }

            GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
            GXTexCoord2s16(0, 0xFF);
            if (i == 0) {
                GXTexCoord2s16(0, 0xFF);
                GXTexCoord2s16(0, 0xFF);
            }

            GXEnd();
        }

        J3DShape::resetVcdVatCache();
#endif
    }
}

void dKyr_drawSun(Mtx drawMtx, cXyz* ppos, GXColor& unused, u8** tex) {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    cXyz pos[4];
    cXyz sunpos;
    cXyz spB4;
    cXyz moon_pos;
    cXyz sp9C;

    Vec sp90, sp84;

    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    f32 rot = 0.0f;

    u8 draw_moon = false;
    u8 draw_sun = false;
    u16 date = dComIfGs_getDate();

#if TARGET_PC || VERSION == VERSION_GCN_JPN
    IF_DUSK_BLOCK(dusk::version::isRegionJpn())
    if (g_env_light.hide_vrbox) {
        return;
    }
    IF_DUSK_BLOCK_END
#endif

    if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0) {
        sun_packet->mMoonAlpha = 1.0f;
        sun_packet->mSunAlpha = 0.0f;
    }

    if (sun_packet->mSunAlpha > 0.0f) {
        draw_sun = true;
    }

    if (sun_packet->mMoonAlpha > 0.0f) {
        draw_moon = true;
    }

    if ((draw_sun | draw_moon) != 0) {
        sunpos.x = ppos->x;
        sunpos.y = ppos->y;
        sunpos.z = ppos->z;

        IF_DUSK(dKyr_place_sun(camera, &sunpos));

        u32 stage_type = dStage_stagInfo_GetSTType(dComIfGp_getStage()->getStagInfo());
        if (g_env_light.base_light.mColor.r == 0 && stage_type != ST_ROOM) {
            if (g_env_light.daytime > 285.0f || g_env_light.daytime < 105.0f) {
                draw_moon = false;
            }

            spB4.x = DUSK_IF_ELSE(sunpos.x, ppos->x);
            spB4.y = DUSK_IF_ELSE(sunpos.y, ppos->y);
            spB4.z = DUSK_IF_ELSE(sunpos.z, ppos->z);
        } else {
            if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0 && dComIfG_play_c::getLayerNo(0) == 0) {
                spB4 = envlight->moon_pos;
                moon_pos = spB4;
            } else {
                spB4 = camera->view.lookat.eye + envlight->moon_pos;
                moon_pos.x = spB4.x - camera->view.lookat.eye.x;
                moon_pos.y = spB4.y - camera->view.lookat.eye.y;
                moon_pos.z = spB4.z - camera->view.lookat.eye.z;
            }
        }

        if (strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0 && dKy_daynight_check()) {
            spB4.x = 3900.0f + camera->view.lookat.eye.x;
            spB4.y = 8052.0f + camera->view.lookat.eye.y;
            spB4.z = -9072.0f + camera->view.lookat.eye.z;

            moon_pos.x = spB4.x - camera->view.lookat.eye.x;
            moon_pos.y = spB4.y - camera->view.lookat.eye.y;
            moon_pos.z = spB4.z - camera->view.lookat.eye.z;
        }

        int weekday = date % 8;
        if (g_env_light.getDaytime() < 180.0f) {
            if (weekday != 0) {
                weekday--;
            } else {
                weekday = 7;
            }
        }

        if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0) {
            if (g_env_light.getDaytime() < 180.0f) {
                weekday++;
                if (weekday >= 8) {
                    weekday = 0;
                }
            }

            if (weekday == 4) {
                weekday = 3;
            }
        }

        if (weekday != 4) {
            int texidx;
            f32 flipX;
            switch (weekday) {
            case 0:
                texidx = 0;
                flipX = 1.0f;
                break;
            case 1:
                texidx = 1;
                flipX = 1.0f;
                break;
            case 2:
                texidx = 2;
                flipX = 1.0f;
                break;
            case 3:
                texidx = 3;
                flipX = 1.0f;
                break;
            case 4:
                texidx = 0;
                flipX = 1.0f;
                break;
            case 5:
                texidx = 3;
                flipX = -1.0f;
                break;
            case 6:
                texidx = 2;
                flipX = -1.0f;
                break;
            case 7:
            default:
                texidx = 1;
                flipX = -1.0f;
                break;
            }

            GXColor color_reg0;
            color_reg0.r = g_env_light.fog_col.r;
            color_reg0.g = g_env_light.fog_col.g;
            color_reg0.b = g_env_light.fog_col.b;
            color_reg0.a = 0xFF;

            GXColor color_reg1;
            color_reg1.r = 0;
            color_reg1.g = 0;
            color_reg1.b = 0;
            color_reg1.a = 0xFF;

            Mtx camMtx;
            if (dComIfGd_getView() != NULL) {
                MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
            } else {
                if (sun_packet->field_0x28 < 5) {
                    sun_packet->field_0x28 += 2;
                }
                sun_packet->field_0x29 = 1;
                return;
            }

#if defined(DUSK_PICA_GAME_DRAW)
            if (draw_moon == true) {
                if (strcmp(dComIfGp_getStartStageName(), "F_SP200") != 0) {
                    cXyz camfwd;
                    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camfwd);
                    f32 cam_theta = atan2f(camfwd.x, camfwd.z);
                    f32 moon_theta = atan2f(moon_pos.x, moon_pos.z);
                    f32 sp3C = (moon_theta - cam_theta) / -(M_PI * 2);
                    rot = 45.0f + (360.0f * sp3C);
                }
                Mtx rotMtx;
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                f32 size = 8000.0f;
                if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
                    size = 11000.0f;
                } else if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0) {
                    size = 10000.0f;
                }
                if (strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0 && dKy_daynight_check()) {
                    size = 1200.0f;
                    dEvent_manager_c* eventMng = &dComIfGp_getEventManager();
                    if (eventMng != NULL) {
                        if (strcmp(eventMng->getRunEventName(), "APPEAR_HAWKER") == 0) {
                            size = 2400.0f;
                        }
                    }
                }
                dKyr_nativeMoon(drawMtx, tex, texidx, weekday, flipX, spB4, camMtx, size,
                                strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0);
            }
            return;
#else
#if TARGET_PC
            static CachedTexObjs<8> texobj;
            load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
            load_cached_tex(texobj, (ResTIMG*)tex[1], GX_TEXMAP1);
            load_cached_tex(texobj, (ResTIMG*)tex[texidx + 2], GX_TEXMAP2);
#else
            TGXTexObj texobj;
            dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
            dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[1], GX_TEXMAP1);
            dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[texidx + 2], GX_TEXMAP2);
#endif

            GXSetNumChans(0);
            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetTevColor(GX_TEVREG1, color_reg1);
            GXSetNumTexGens(3);
            GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetTexCoordGen(GX_TEXCOORD2, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetNumTevStages(3);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_TEXC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
            GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD2, GX_TEXMAP2, GX_COLOR_NULL);
            GXSetTevColorIn(GX_TEVSTAGE2, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
            GXSetNumIndStages(0);
            GXSetCullMode(GX_CULL_NONE);

            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX2, GX_CLR_RGBA, GX_RGBA4, 8);
            GXClearVtxDesc();
            GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX2, GX_DIRECT);

            if (draw_moon == true) {
                cXyz camfwd;
                f32 dayscale[8] = {
                    1.0f, 0.83f, 0.6f, 0.78f,
                    1.0f, 0.78f, 0.6f, 0.83f,
                };

                if (strcmp(dComIfGp_getStartStageName(), "F_SP200") != 0) {
                    dKyr_get_vectle_calc(&camera->view.lookat.eye,
                                         &camera->view.lookat.center, &camfwd);
                    f32 cam_distXZ = JMAFastSqrt((camfwd.x * camfwd.x) + (camfwd.z * camfwd.z));
                    f32 cam_theta = atan2f(camfwd.x, camfwd.z);
                    f32 cam_phi = atan2f(camfwd.y, cam_distXZ);

                    f32 moon_distXZ = JMAFastSqrt((moon_pos.x * moon_pos.x) + (moon_pos.z * moon_pos.z));
                    f32 moon_theta = atan2f(moon_pos.x, moon_pos.z);
                    f32 moon_phi = atan2f(moon_pos.y, moon_distXZ);

                    f32 sp3C = (moon_theta - cam_theta) / -(M_PI * 2);
                    rot = 45.0f + (360.0f * sp3C);
                }

                Mtx rotMtx;
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                GXSetCurrentMtx(GX_PNMTX0);

                color_reg0.r = 0;
                color_reg0.g = 0;
                color_reg0.b = 0;

                f32 size = 8000.0f;
                if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
                    size = 11000.0f;
                } else if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0) {
                    size = 10000.0f;
                }

                if (strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0 && dKy_daynight_check()) {
                    size = 1200.0f;
                    dEvent_manager_c* eventMng = &dComIfGp_getEventManager();
                    if (eventMng != NULL) {
                        if (strcmp(eventMng->getRunEventName(), "APPEAR_HAWKER") == 0) {
                            size = 2400.0f;
                        }
                    }
                }

                color_reg0.a = 255.0f * sun_packet->mMoonAlpha;
                GXSetTevColor(GX_TEVREG0, color_reg0);

                for (int i = 0; i < 2; i++) {
                    if (i == 1) {
#if TARGET_PC
                        load_cached_tex(texobj, (ResTIMG*)lenz_packet->mpResBall, GX_TEXMAP0);
#else
                        dKyr_set_btitex(&texobj, (ResTIMG*)lenz_packet->mpResBall);
#endif
                        GXClearVtxDesc();
                        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
                        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
                        GXSetNumTevStages(1);
                        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
                        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
                        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
                        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);

                        size *= 2.3f;
                        color_reg0.a = 40.0f * sun_packet->mMoonAlpha;

                        color_reg0.r = 0xFF;
                        color_reg0.g = 0xFF;
                        color_reg0.b = 0xCF;

                        color_reg1.r = 0xC5;
                        color_reg1.g = 0x69;
                        color_reg1.b = 0x23;

                        rot = (50.0f * flipX);
                        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                        MTXConcat(camMtx, rotMtx, camMtx);
                        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                        GXSetCurrentMtx(GX_PNMTX0);
                    }

                    GXSetTevColor(GX_TEVREG0, color_reg0);
                    GXSetTevColor(GX_TEVREG1, color_reg1);

                    sp90.x = -size * flipX;
                    sp90.y = size;
                    sp90.z = 0.0f;
                    cMtx_multVec(camMtx, &sp90, &sp84);
                    pos[0].x = spB4.x + sp84.x;
                    pos[0].y = spB4.y + sp84.y;
                    pos[0].z = spB4.z + sp84.z;

                    sp90.x = size * flipX;
                    sp90.y = size;
                    sp90.z = 0.0f;
                    cMtx_multVec(camMtx, &sp90, &sp84);
                    pos[1].x = spB4.x + sp84.x;
                    pos[1].y = spB4.y + sp84.y;
                    pos[1].z = spB4.z + sp84.z;

                    if (i == 0) {
                        sp90.x = size * flipX;
                        sp90.y = -size;
                    } else {
                        sp90.x = (size * flipX) * dayscale[weekday];
                        sp90.y = -size * dayscale[weekday];
                    }
                    sp90.z = 0.0f;
                    cMtx_multVec(camMtx, &sp90, &sp84);
                    pos[2].x = spB4.x + sp84.x;
                    pos[2].y = spB4.y + sp84.y;
                    pos[2].z = spB4.z + sp84.z;

                    sp90.x = -size * flipX;
                    sp90.y = -size;
                    sp90.z = 0.0f;
                    cMtx_multVec(camMtx, &sp90, &sp84);
                    pos[3].x = spB4.x + sp84.x;
                    pos[3].y = spB4.y + sp84.y;
                    pos[3].z = spB4.z + sp84.z;

                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                    GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                    GXTexCoord2s16(0, 0);
                    if (i == 0) {
                        GXTexCoord2s16(0, 0);
                        GXTexCoord2s16(0, 0);
                    }

                    GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                    GXTexCoord2s16(0xFF, 0);
                    if (i == 0) {
                        GXTexCoord2s16(0xFF, 0);
                        GXTexCoord2s16(0xFF, 0);
                    }

                    GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                    GXTexCoord2s16(0xFF, 0xFF);
                    if (i == 0) {
                        GXTexCoord2s16(0xFF, 0xFF);
                        GXTexCoord2s16(0xFF, 0xFF);
                    }

                    GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                    GXTexCoord2s16(0, 0xFF);
                    if (i == 0) {
                        GXTexCoord2s16(0, 0xFF);
                        GXTexCoord2s16(0, 0xFF);
                    }

                    GXEnd();

                    if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0) {
                        dKyr_draw_rev_moon(drawMtx, tex);
                    }
                }
            }

            J3DShape::resetVcdVatCache();
#endif
        }
    }
}

void dKyr_drawLenzflare(Mtx drawMtx, cXyz* ppos, GXColor& param_2, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

    static DUSK_IF_ELSE(f32, s16) S_rot_work1 = 0;
    static DUSK_IF_ELSE(f32, s16) S_rot_work2 = 0;

#if TARGET_PC || VERSION == VERSION_GCN_JPN
    IF_DUSK_BLOCK(dusk::version::isRegionJpn())
    if (g_env_light.hide_vrbox) {
        return;
    }
    IF_DUSK_BLOCK_END
#endif

    Mtx camMtx;
    Mtx rotMtx;

    cXyz pos[4];
    cXyz spFC;
    cXyz spF0;

    Vec spE4, spD8;

    s16 spC = 0;
    s16 spA = 0;

    f32 sun_visibility = sun_packet->mVisibility;
    f32 spAC = 1.0f - lenz_packet->mDistFalloff;
    f32 spA8 = sun_packet->mVisibility * sun_packet->mVisibility;

    if (!(sun_visibility < 0.1f)) {
#if TARGET_PC
        cXyz sunpos;
        cXyz positions[8];
        dKyr_place_sun(camera, &sunpos);
        dKyr_place_lenzflare(camera, &sunpos, positions);
        ppos = positions;
#endif
        dKy_set_eyevect_calc2(camera, &spFC, 8000.0f, 8000.0f);

        GXColor color_reg0;
#if defined(DUSK_TARGET_3DS)
        // The original never sets its alpha: the stack's leftover byte (0 or 1 in
        // the emulator runs, an invisible 1/255 at most where A0 is read). A defined
        // value keeps the register words the same whatever ran on the stack before.
        color_reg0.a = 0;
#endif
        color_reg0.r = sun_packet->mColor.r;
        color_reg0.g = sun_packet->mColor.g;
        color_reg0.b = sun_packet->mColor.b;

        GXColor color_reg1;
#if defined(DUSK_TARGET_3DS)
        // The original never sets its alpha before the first GXSetTevColor below,
        // whose stage reads only C1's colour: a defined value keeps the register
        // words the same whatever ran on this thread's stack before (garbage that
        // differs with the second painter's thread on or off).
        color_reg1.a = 0;
#endif
        color_reg1.r = sun_packet->field_0x74.r;
        color_reg1.g = sun_packet->field_0x74.g;
        color_reg1.b = sun_packet->field_0x74.b;

        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            return;
        }

#if defined(DUSK_PICA_GAME_DRAW)
        // The flare as native draws: the same stages and quads as below.
        dnativefx::Effect fx;
        fx.position(drawMtx);
        fx.cull(GX_CULL_NONE);
        fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        fx.zmode(false, GX_LEQUAL, false);
#else
        j3dSys.reinitGX();

#if TARGET_PC
        static CachedTexObjs<3> texobj;
        load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
        TGXTexObj texobj;
        dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif
        GXSetNumChans(0);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevColor(GX_TEVREG1, color_reg1);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, color_reg0);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetZCompLoc(GX_TRUE);
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
        GXSetNumIndStages(0);
        dKr_cullVtx_Set();
#endif

        MTXRotRad(rotMtx, 'Z', 0.0f);
        MTXConcat(camMtx, rotMtx, camMtx);
#if !defined(DUSK_PICA_GAME_DRAW)
        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
        GXSetCurrentMtx(GX_PNMTX0);
#endif

        if (sun_packet->field_0x6c > 0.0f) {
            spC = (s16)S_rot_work1 - 0x7F6;
            spA = (s16)S_rot_work2 + 0x416B;
            S_rot_work1 += 8 IF_DUSK(* dusk::game_clock::original_frames());
            S_rot_work2 -= 14 IF_DUSK(* dusk::game_clock::original_frames());

            if (dComIfGd_getView() != NULL) {
                MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
            }

            color_reg0.a = sun_packet->field_0x6c * (15.0f * (spA8 * spA8 * spA8));
#if defined(DUSK_PICA_GAME_DRAW)
            // The rays: the constant colour C0, no texture.
            fx.texgens(0);
            fx.stages(1);
            fx.noChannel();
            fx.color(GX_TEVREG0, color_reg0);
            fx.order(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR_NULL);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
            fx.add(GX_TEVSTAGE0, true);
            fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            j2dnative::Corner rays[16 * 3];
            u32 rayCount = 0;
#else
            GXSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
            GXSetNumTexGens(0);
            GXSetNumTevStages(1);

            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetClipMode(GX_CLIP_ENABLE);
            GXSetNumIndStages(0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
            GXClearVtxDesc();
            GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
            GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
            GXSetCurrentMtx(GX_PNMTX0);
#endif

            for (int i = 0; i < 16; i++) {
                f32 spA0;
                f32 sp9C;
                f32 sp98;
                f32 sp94;
                f32 sp90;
                f32 sp8C;
                f32 sp88;
                f32 sp84;
                f32 sp80;
                f32 sp7C;
                f32 sp78;
                f32 sp74;
                f32 sp70;
                f32 sp6C;
                f32 sp68;
                f32 sp64;

                if (i & 1) {
                    sp78 = spC;
                } else {
                    sp78 = spA;
                }

                sp6C = 0.4f + (0.6f * (sun_visibility * (spAC * spAC)));
                sp64 = 300.0f;
                sp68 = cM_ssin(34.0f * sp78);
                if (sp68 < 0.0f) {
                    sp68 = -sp68;
                }

                sp74 = 1000.0f * (0.5f + sp68);

                spA0 = sp64 * sp6C * cM_ssin(sp78 + sp74);
                sp9C = sp64 * sp6C * cM_scos(sp78 + sp74);
                sp90 = sp64 * sp6C * cM_ssin(sp78 - sp74);
                sp8C = sp64 * sp6C * cM_scos(sp78 - sp74);

                sp70 = (0.6f + (0.4f * sp68)) * (160.0f * sp6C * (2.9f + spAC));
                sp70 *= 1.5f * sun_visibility;

                if (i & 3) {
                    sp70 *= 0.86f;
                    if (i & 2) {
                        sp70 *= 2.46f;
                    }
                }

                sp98 = sp70 * cM_ssin(sp78);
                sp94 = sp70 * cM_scos(sp78);
                spC += 0x1000;
                spA += 0x1C71;

                spE4.x = sp98;
                spE4.y = sp94;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                spF0.x = ppos->x + spD8.x;
                spF0.y = ppos->y + spD8.y;
                spF0.z = ppos->z + spD8.z;

                sp7C = spFC.abs(spF0);
                if (sp7C < lenz_packet->field_0x8c) {
                    lenz_packet->field_0x8c = sp7C;
                } else if (sp7C > lenz_packet->field_0x90) {
                    lenz_packet->field_0x90 = sp7C;
                }

                sp88 = lenz_packet->field_0x88 - lenz_packet->field_0x84;
                if (sp88 > 0.0f) {
                    sp84 = 1.0f - ((sp7C - lenz_packet->field_0x84) / sp88);
                } else {
                    sp84 = 1.0f;
                }

                switch (i & 3) {
                case 0:
                    sp80 = 0.1f;
                    break;
                case 1:
                    sp80 = 1.1f;
                    break;
                case 2:
                    sp80 = 0.2f;
                    break;
                case 3:
                    sp80 = 0.4f;
                    break;
                }

                f32 spC4 = spA8;
                sp98 *= sun_visibility * (spC4 + sp80);
                sp94 *= sun_visibility * (spC4 + sp80);

                spE4.x = spA0;
                spE4.y = sp9C;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[0].x = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).x + spD8.x;
                pos[0].y = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).y + spD8.y;
                pos[0].z = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).z + spD8.z;

                spE4.x = sp98;
                spE4.y = sp94;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[1].x = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).x + spD8.x;
                pos[1].y = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).y + spD8.y;
                pos[1].z = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).z + spD8.z;

                spE4.x = sp90;
                spE4.y = sp8C;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[2].x = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).x + spD8.x;
                pos[2].y = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).y + spD8.y;
                pos[2].z = DUSK_IF_ELSE(sunpos, sun_packet->mPos[0]).z + spD8.z;

#if defined(DUSK_PICA_GAME_DRAW)
                for (int k = 0; k < 3; k++) {
                    rays[rayCount++] = {pos[k].x, pos[k].y, pos[k].z, 0xffffffff, 0.0f, 0.0f};
                }
#else
                GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
                GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                GXEnd();
#endif
            }
#if defined(DUSK_PICA_GAME_DRAW)
            fx.draw(rays, rayCount, j2dnative::Primitive::triangles);
#endif
        }

#if defined(DUSK_PICA_GAME_DRAW)
        // The flare discs: lerp(C1, C0, texture) and A0 times its alpha.
        fx.noChannel();
        fx.texgens(1);
        fx.stages(1);
        fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        fx.add(GX_TEVSTAGE0, true);
        fx.noFog();
        fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        fx.zmode(false, GX_LEQUAL, false);
        fx.cull(GX_CULL_NONE);
#else
        GXSetNumChans(0);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevColor(GX_TEVREG1, color_reg1);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, color_reg0);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetZCompLoc(GX_TRUE);
        GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
        GXSetNumIndStages(0);
        dKr_cullVtx_Set();
#endif

        static const f32 scale_dat[] = {
            8000.0f, 10500.0f, 3.2f, 1.8f, 1.8f, 6.2f, 1.2f, 4.0f
        };

        static const GXColor col_dat[] = {
            {0xB4, 0xC8, 0xFF, 0xFF},
            {0xC8, 0xC8, 0xFF, 0x50},
            {0xFF, 0x8C, 0x78, 0x5A},
            {0xFF, 0xB4, 0x78, 0x64},
            {0xB4, 0xB4, 0x78, 0x55},
            {0xB4, 0xC8, 0x64, 0x5A},
            {0xDC, 0xFF, 0xB4, 0x6E},
            {0xC8, 0xDC, 0xFF, 0x5A},
        };

        for (int i = 0; i < 8; i++) {
            if (!g_env_light.mpSunLenzPacket->mDrawLenzInSky || i == 0) {
                f32 spC4 = spA8;
                if (i < 2) {
                    if (i == 0) {
                        color_reg0.a = sun_packet->field_0x6c * (0.8f * (spC4 * col_dat[i].a));
                    } else {
                        color_reg0.a = sun_packet->field_0x6c * (0.2f * (spC4 * col_dat[i].a));
                    }
                } else if (i == 2) {
#if defined(DUSK_PICA_GAME_DRAW)
                    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
#else
                    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
#endif
                    GXColorS10 spD0;
                    spD0.r = 0.5f * sun_packet->mColor.r;
                    spD0.g = 0.5f * sun_packet->mColor.g;
                    spD0.b = 0.5f * sun_packet->mColor.b;

                    if (spD0.r > 0xFF) {
                        spD0.r = 0xFF;
                    }
                    if (spD0.g > 0xFF) {
                        spD0.g = 0xFF;
                    }
                    if (spD0.b > 0xFF) {
                        spD0.b = 0xFF;
                    }

                    GXColor sp60;
                    sp60.r = 0xFF;
                    sp60.g = 0xFF;
                    sp60.b = 0xFF;

                    f32 sp5C = 0.12f;
                    color_reg0.r = ((f32)spD0.r * (1.0f - sp5C)) + ((f32)sp60.r * sp5C);
                    color_reg0.g = ((f32)spD0.g * (1.0f - sp5C)) + ((f32)sp60.g * sp5C);
                    color_reg0.b = ((f32)spD0.b * (1.0f - sp5C)) + ((f32)sp60.b * sp5C);

                    spD0.r = 0.5f * sun_packet->field_0x74.r;
                    spD0.g = 0.5f * sun_packet->field_0x74.g;
                    spD0.b = 0.5f * sun_packet->field_0x74.b;

                    if (spD0.r > 0xFF) {
                        spD0.r = 0xFF;
                    }
                    if (spD0.g > 0xFF) {
                        spD0.g = 0xFF;
                    }
                    if (spD0.b > 0xFF) {
                        spD0.b = 0xFF;
                    }

                    color_reg1.r = spD0.r;
                    color_reg1.g = spD0.g;
                    color_reg1.b = spD0.b;

                    f32 sp58 = 1.0f - (spC4 * spAC);
                    sp58 = 1.0f - (sp58 * sp58 * sp58);
                    color_reg0.a = 140.0f * sp58;
                    color_reg1.a = 140.0f * sp58;
                } else {
                    color_reg0.r = col_dat[i].r;
                    color_reg0.g = col_dat[i].g;
                    color_reg0.b = col_dat[i].b;

                    color_reg1.r = col_dat[i].r;
                    color_reg1.g = col_dat[i].g;
                    color_reg1.b = col_dat[i].b;

                    color_reg0.a = spAC * (0.5f * (250.0f * spC4) * lenz_packet->mDistFalloff);
                    color_reg1.a = spAC * (0.5f * (250.0f * spC4) * lenz_packet->mDistFalloff);
                }

#if defined(DUSK_PICA_GAME_DRAW)
                fx.color(GX_TEVREG0, color_reg0);
                fx.color(GX_TEVREG1, color_reg1);
#else
                GXSetTevColor(GX_TEVREG0, color_reg0);
                GXSetTevColor(GX_TEVREG1, color_reg1);
#endif

                f32 var_f31;
                if (i < 2) {
                    var_f31 = (0.04f + (0.075f * sun_visibility)) * scale_dat[i];
                    if (i == 0) {
                        var_f31 += 0.2f * (sun_visibility * (scale_dat[i] - 5000.0f)) * (spAC * spAC);
                    } else {
                        var_f31 += 0.2f * (sun_visibility * scale_dat[i]) * (spAC * spAC);
                    }
                    var_f31 = 0.85f * var_f31;
                } else if (i == 2) {
                    var_f31 = 4000.0f;
                } else {
                    var_f31 = 60.0f * (sun_visibility * scale_dat[i]) * (1.0f - (lenz_packet->mDistFalloff * lenz_packet->mDistFalloff * lenz_packet->mDistFalloff));
                }

#if defined(DUSK_PICA_GAME_DRAW)
                fx.map(GX_TEXMAP0, (ResTIMG*)tex[i == 1 ? 2 : i == 2 ? 3 : 0]);
#else
                if (i == 1) {
#if TARGET_PC
                    load_cached_tex(texobj, (ResTIMG*)tex[2], GX_TEXMAP0);
#else
                    dKyr_set_btitex(&texobj, (ResTIMG*)tex[2]);
#endif
                } else if (i == 2) {
#if TARGET_PC
                    load_cached_tex(texobj, (ResTIMG*)tex[3], GX_TEXMAP0);
#else
                    dKyr_set_btitex(&texobj, (ResTIMG*)tex[3]);
#endif
                } else {
#if TARGET_PC
                    load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
                    dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif
                }
#endif

                spE4.x = -var_f31;
                spE4.y = var_f31;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[0].x = spD8.x + ppos[i].x;
                pos[0].y = spD8.y + ppos[i].y;
                pos[0].z = spD8.z + ppos[i].z;

                spE4.x = var_f31;
                spE4.y = var_f31;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[1].x = spD8.x + ppos[i].x;
                pos[1].y = spD8.y + ppos[i].y;
                pos[1].z = spD8.z + ppos[i].z;

                spE4.x = var_f31;
                spE4.y = -var_f31;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[2].x = spD8.x + ppos[i].x;
                pos[2].y = spD8.y + ppos[i].y;
                pos[2].z = spD8.z + ppos[i].z;

                spE4.x = -var_f31;
                spE4.y = -var_f31;
                spE4.z = 0.0f;
                cMtx_multVec(camMtx, &spE4, &spD8);
                pos[3].x = spD8.x + ppos[i].x;
                pos[3].y = spD8.y + ppos[i].y;
                pos[3].z = spD8.z + ppos[i].z;

                s16 sp8;
                if (i == 1) {
                    sp8 = 0x1FF;
                } else {
                    sp8 = 0xFF;
                }

#if defined(DUSK_PICA_GAME_DRAW)
                fx.quad(pos, 0, 0, sp8, sp8);
#else
                GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                GXTexCoord2s16(0, 0);
                GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                GXTexCoord2s16(sp8, 0);
                GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                GXTexCoord2s16(sp8, sp8);
                GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                GXTexCoord2s16(0, sp8);
                GXEnd();
#endif
            }
        }

#if !defined(DUSK_PICA_GAME_DRAW)
        dKy_GxFog_set();
        J3DShape::resetVcdVatCache();
#endif
    }
}

void dKyr_drawRain(Mtx drawMtx, u8** tex) {
    dKankyo_rain_Packet* rain_packet = g_env_light.mpRainPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    cXyz wind_vecpow = dKyw_get_wind_vecpow();

    static u32 rot = 0;

    Mtx camMtx;
    cXyz pos[4];

    Vec sp54, sp48;
    cXyz sp3C;
    cXyz sp30;

    if (g_env_light.mSnowCount == 0 && !g_env_light.camera_water_in_status) {
        sp30.x = 0.0f;
        sp30.y = -2.0f;
        sp30.z = 0.0f;

        if (rain_packet->raincnt != 0) {
            GXColor color_reg0;
#if defined(DUSK_TARGET_3DS)
            // The original never sets its alpha: the stack's leftover byte (0 or 1 in
            // the emulator runs, an invisible 1/255 at most where A0 is read). A defined
            // value keeps the register words the same whatever ran on the stack before.
            color_reg0.a = 0;
#endif
            color_reg0.r = 0xFF;
            color_reg0.g = 0xFF;
            color_reg0.b = 0xFF;

            if (dComIfGd_getView() != NULL) {
                MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
            } else {
                return;
            }

#if defined(DUSK_PICA_GAME_DRAW)
            // Native: one stage, texture times the vertex colour; the world fog.
            dnativefx::Effect fx;
            static dusk::pica::LinearFog rainFog;
            mDoExt_nativeWorldFog(rainFog);
            fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
            fx.channel(true, true, color_reg0);
            fx.texgens(1);
            fx.stages(1);
            fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE0, true);
            fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            fx.zmode(true, GX_LEQUAL, false);
            fx.cull(GX_CULL_NONE);
            fx.withFog(&rainFog);
            fx.position(drawMtx);
            Mtx rotMtx;
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            KyrNativeQuads rainBatch(fx);
#elif TARGET_PC
            static CachedTexObjs<1> texobj;
            load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
            TGXTexObj texobj;
            dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif
#if !defined(DUSK_PICA_GAME_DRAW)
#if defined(DUSK_TARGET_3DS)
            GXSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
#else
            GXSetNumChans(0);
            GXSetTevColor(GX_TEVREG0, color_reg0);
#endif
            GXSetNumTexGens(1);
            GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetNumTevStages(1);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, KYR_3DS_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, KYR_3DS_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, KYR_3DS_ELSE(GX_CA_RASA, GX_CA_A0), GX_CA_TEXA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
            GXSetClipMode(GX_CLIP_DISABLE);
            GXSetNumIndStages(0);
            dKr_cullVtx_Set(KYR_3DS(true));

            Mtx rotMtx;
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
            GXSetCurrentMtx(GX_PNMTX0);
#if defined(DUSK_TARGET_3DS)
            KyrWeatherBatch rainBatch;
#endif
#endif

            for (int i = 0; i < rain_packet->raincnt; i++) {
                f32 temp_f30 = -1.0f;

                if (!(rain_packet->mRainEff[i].mAlpha <= 0.0f)) {
                    if (dKy_darkworld_check()) {
                        color_reg0.a = 34.0f * rain_packet->mRainEff[i].mAlpha;
                    } else if (strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0) {
                        color_reg0.a = 9.0f * rain_packet->mRainEff[i].mAlpha;
                    } else {
                        color_reg0.a = 20.0f * rain_packet->mRainEff[i].mAlpha;
                    }

                    KYR_NOT_3DS(GXSetTevColor(GX_TEVREG0, color_reg0));
                    sp3C.x = rain_packet->mRainEff[i].mBasePos.x + rain_packet->mRainEff[i].mPosition.x;
                    sp3C.y = rain_packet->mRainEff[i].mBasePos.y + rain_packet->mRainEff[i].mPosition.y;
                    sp3C.z = rain_packet->mRainEff[i].mBasePos.z + rain_packet->mRainEff[i].mPosition.z;
                    DUSK_DESKTOP_ONLY(sp3C = s_rain.read(i, sp3C, 300.0f);)

                    f32 dist = 0.1f + (sp3C.abs(camera->view.lookat.eye) / 1500.0f);
                    if (dist > 1.0f) {
                        dist = 1.0f;
                    }

                    f32 temp_f31 = 1.5f;
                    cXyz tilt;
                    f32 speed = 5.0f + (70.0f * dist);

                    tilt.x = speed * (sp30.x + (0.08f * (i & 7)) + ((10.0f * (rain_packet->mCenterDelta.x * rain_packet->mCenterDeltaMul)) + (wind_vecpow.x * (1.0f + cM_rndF(0.25f)))));
                    tilt.y = speed * (sp30.y + ((rain_packet->mCenterDelta.y * rain_packet->mCenterDeltaMul) + (wind_vecpow.y * (1.0f + cM_rndF(0.25f)))));
                    tilt.z = speed * (sp30.z + (0.08f * (i & 3)) + ((10.0f * (rain_packet->mCenterDelta.z * rain_packet->mCenterDeltaMul)) + (wind_vecpow.z * (1.0f + cM_rndF(0.25f)))));

                    sp54.x = -temp_f31 * temp_f30;
                    sp54.y = 0.0f;
                    sp54.z = 0.0f;
                    cMtx_multVec(camMtx, &sp54, &sp48);
                    pos[0].x = (sp3C.x + sp48.x) - tilt.x;
                    pos[0].y = (sp3C.y + sp48.y) - tilt.y;
                    pos[0].z = (sp3C.z + sp48.z) - tilt.z;

                    sp54.x = temp_f31 * temp_f30;
                    sp54.y = 0.0f;
                    sp54.z = 0.0f;
                    cMtx_multVec(camMtx, &sp54, &sp48);
                    pos[1].x = (sp3C.x + sp48.x) - tilt.x;
                    pos[1].y = (sp3C.y + sp48.y) - tilt.y;
                    pos[1].z = (sp3C.z + sp48.z) - tilt.z;

                    sp54.x = temp_f31 * temp_f30;
                    sp54.y = 0.0f;
                    sp54.z = 0.0f;
                    cMtx_multVec(camMtx, &sp54, &sp48);
                    pos[2].x = sp3C.x + sp48.x;
                    pos[2].y = sp3C.y + sp48.y;
                    pos[2].z = sp3C.z + sp48.z;

                    sp54.x = -temp_f31 * temp_f30;
                    sp54.y = 0.0f;
                    sp54.z = 0.0f;
                    cMtx_multVec(camMtx, &sp54, &sp48);
                    pos[3].x = sp3C.x + sp48.x;
                    pos[3].y = sp3C.y + sp48.y;
                    pos[3].z = sp3C.z + sp48.z;

                    for (int j = 0; j < 4; j++) {
                        static cXyz add_table[] = {
                            cXyz(150.0f, 0.0f, 0.0f),
                            cXyz(0.0f, 150.0f, 150.0f),
                            cXyz(150.0f, 320.0f, 150.0f),
                            cXyz(45.0f, 480.0f, 45.0f),
                        };

#if defined(DUSK_PICA_GAME_DRAW)
                        rainBatch.add(pos, color_reg0, add_table[j]);
                        continue;
#else
#if defined(DUSK_TARGET_3DS)
                        if (rainBatch.on) {
                            rainBatch.drawTranslated(pos, color_reg0, add_table[j]);
                            continue;
                        }
#endif
                        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                        GXPosition3f32(pos[0].x + add_table[j].x, pos[0].y + add_table[j].y, pos[0].z + add_table[j].z);
                        KYR_3DS(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, 0);
                        GXPosition3f32(pos[1].x + add_table[j].x, pos[1].y + add_table[j].y, pos[1].z + add_table[j].z);
                        KYR_3DS(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0xFF, 0);
                        GXPosition3f32(pos[2].x + add_table[j].x, pos[2].y + add_table[j].y, pos[2].z + add_table[j].z);
                        KYR_3DS(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0xFF, 0xFF);
                        GXPosition3f32(pos[3].x + add_table[j].x, pos[3].y + add_table[j].y, pos[3].z + add_table[j].z);
                        KYR_3DS(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, 0xFF);
                        GXEnd();
#endif
                    }
                }
            }

#if defined(DUSK_PICA_GAME_DRAW)
            rainBatch.flush();
#else
#if defined(DUSK_TARGET_3DS)
            // weatherbatch: the last streaks, before the next GX call.
            rainBatch.flush();
#endif
            GXSetClipMode(GX_CLIP_ENABLE);
            J3DShape::resetVcdVatCache();
#endif
        }
    }
}

void dKyr_drawSibuki(Mtx drawMtx, u8** tex) {
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    dKankyo_rain_Packet* rain_packet = g_env_light.mpRainPacket;
    cXyz eyevect;
    cXyz sp38;    

    if (g_env_light.mSnowCount == 0 && g_env_light.camera_water_in_status == 0 && dComIfGd_getView() != NULL) {
        Mtx camMtx;
        MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);   
    } else {
        return;
    }

    if (strcmp(dComIfGp_getStartStageName(), "F_SP113") == 0 && dComIfGp_roomControl_getStayNo() == 1) {
        if ((camera->view.lookat.eye.z < 5100.0f || (camera->view.lookat.eye.x < -3250.0f && camera->view.lookat.eye.y < -50.0f)) ||
            (camera->view.lookat.eye.x < -2700.0f && camera->view.lookat.eye.z > 15750.0f))
        {
            return;
        }
    }

    f32 alpha = 255.0f;
    if (rain_packet->mStatus & 1) {
        alpha = 0.0f;
    } else if (rain_packet->mStatus & 2) {
        alpha = 200.0f;
    }

    DUSK_EACH_TICK DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(&rain_packet->mSibukiAlpha, alpha, 0.2f, 30.0f, 0.001f);
    dKy_set_eyevect_calc(camera, &eyevect, 7000.0f, 4000.0f);
    cXyz camdir;
    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &camdir);

    f32 alphaFade = 0.0f;
    if (camdir.y > alphaFade) {
        if (camdir.y < 0.5f) {
            alphaFade = 1.0f - (camdir.y / 0.5f);
        } else {
            alphaFade = 0.0f;
        }
    } else {
        alphaFade = 1.0f;
    }

    GXColor color;
    color.r = 0xB4;
    color.g = 0xC8;
    color.b = 0xC8;
    color.a = rain_packet->mSibukiAlpha * alphaFade;

#if defined(DUSK_PICA_GAME_DRAW)
    // Native: lerp(C1, C0, TEXC), A0 x TEXA, added on top; the world fog
    // (the GX pass kept the fog of the material drawn before it).
    dnativefx::Effect fx;
    static dusk::pica::LinearFog sibukiFog;
    mDoExt_nativeWorldFog(sibukiFog);
    fx.map(GX_TEXMAP0, (ResTIMG*)tex[1]);
    fx.noChannel();
    fx.color(GX_TEVREG0, color);
    fx.color(GX_TEVREG1, color);
    fx.texgens(1);
    fx.stages(1);
    fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    fx.add(GX_TEVSTAGE0, true);
    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
    fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    fx.zmode(true, GX_GEQUAL, false);
    fx.cull(GX_CULL_NONE);
    fx.withFog(&sibukiFog);
    fx.position(drawMtx);
    KyrNativeQuads sibukiBatch(fx);
    static const Vec noOffset = {0.0f, 0.0f, 0.0f};
#else
#if TARGET_PC
    static CachedTexObjs<1> texobj;
    load_cached_tex(texobj, (ResTIMG*)tex[1], GX_TEXMAP0);
#else
    TGXTexObj texobj;
    dKyr_set_btitex(&texobj, (ResTIMG*)tex[1]);
#endif
    GXSetNumChans(0);
    GXSetTevColor(GX_TEVREG0, color);
    GXSetTevColor(GX_TEVREG1, color);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetZMode(GX_TRUE, GX_GEQUAL, GX_FALSE);
    GXSetClipMode(GX_CLIP_DISABLE);
#if defined(DUSK_TARGET_3DS)
    // This pass samples TEXMAP0 directly even after an indirect material.
    GXSetTevDirect(GX_TEVSTAGE0);
#endif
    GXSetNumIndStages(0);
    dKr_cullVtx_Set();
    GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
#endif

    f32 scale;
    if (dComIfGd_getView() != NULL) {
        scale = dComIfGd_getView()->fovy / 45.0f;
        scale *= scale;
        if (scale >= 1.0f) {
            scale = 1.0f;
        }
    } else {
        scale = 0.2f;
    }

    for (int i = 0; i < g_env_light.raincnt >> 1; i++) {
        cXyz pos[4];
        f32 size = scale * (15.0f + cM_rndF(10.0f));
        cXyz sp20;

        f32 local_x = cM_rndFX(3600.0f);
        f32 local_y = cM_rndFX(1500.0f);
        f32 local_z = cM_rndFX(3600.0f);

        sp20.x = eyevect.x + local_x;
        sp20.y = eyevect.y + local_y;
        sp20.z = eyevect.z + local_z;

        pos[0].x = sp20.x - size;
        pos[0].y = sp20.y;
        pos[0].z = sp20.z - size;

        pos[1].x = sp20.x + size;
        pos[1].y = sp20.y;
        pos[1].z = sp20.z - size;

        pos[2].x = sp20.x + size;
        pos[2].y = sp20.y;
        pos[2].z = sp20.z + size;

        pos[3].x = sp20.x - size;
        pos[3].y = sp20.y;
        pos[3].z = sp20.z + size;

#if defined(DUSK_PICA_GAME_DRAW)
        sibukiBatch.add(pos, color, noOffset, 0x1FF / 256.0f);
#else
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
        GXTexCoord2s16(0, 0);

        GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
        GXTexCoord2s16(0x1FF, 0);

        GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
        GXTexCoord2s16(0x1FF, 0x1FF);

        GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
        GXTexCoord2s16(0, 0x1FF);
        GXEnd();
#endif
    }

#if !defined(DUSK_PICA_GAME_DRAW)
    GXSetClipMode(GX_CLIP_ENABLE);
    J3DShape::resetVcdVatCache();
#endif
}

#if defined(DUSK_PICA_GAME_DRAW)
// The spores as records whose corners the vertex unit builds (native/billboards.hpp). The GameCube's
// CPU turned a matrix and four corners for each of them and its transform unit took the corners to
// the screen; here that was also four 60-byte vertices, for every spore. Now a spore is one record,
// and none is made for one that no pixel comes from: a faded one (the alpha test stops it) or one
// whose corners all lie behind the eye, above or below the picture (KyrSnowCull's three half-spaces,
// for the sphere around them; never beside it, where the other eye of the 3D picture sees more).
// In the twilight and the palace they stand on their place and turn about the world's Y axis;
// elsewhere they face the camera and breathe in width and height. The petals of the fishing hole
// keep the loop below. False: nothing was drawn.
[[gnu::noinline]] static bool kyrDrawSpores(const dnativefx::Effect& fx, const Mtx camMtx, bool upright, GXColor color, f32 opacity) {
    static const Mtx standing = {{0, 1, 0, 0}, {1, 0, 0, 0}, {0, 0, 1, 0}};
    static const f32 standingCorners[4][4] = {{-1, 0, -1, -1}, {1, 0, -1, -1}, {1, 0, 1, 1}, {-1, 0, 1, 1}};
    static const f32 facingCorners[4][4] = {{1, 0, 1, 0}, {-1, 0, 1, 0}, {-1, 0, -1, 0}, {1, 0, -1, 0}};
    KyrNativeBillboards boards(fx, upright ? standing : camMtx, (upright ? 0xFA : 0x1FF) / 256.0f, true,
                               upright ? standingCorners : facingCorners);
    const Mtx44& p = dComIfGd_getView()->projMtx;
    if (!boards.on || p[1][0] != 0.0f || p[1][2] != 0.0f || p[1][3] != 0.0f || p[3][0] != 0.0f || p[3][1] != 0.0f ||
        p[3][2] != -1.0f || p[3][3] != 0.0f) {
        return false;
    }
    // How far a point lies above the picture's upper edge, or below its lower one: |y| p11 - w over
    // the length of the plane's normal, w = -z a thousandth larger for the GPU's rounding.
    const f32 normal = sqrtf(p[1][1] * p[1][1] + 1.0f);
    const f32 edgeY = fabsf(p[1][1]) / normal, edgeZ = 1.001f / normal;
    const f32 (*m)[4] = fx.view;
    const f32 (&origin)[3] = boards.origin;
    const f32 step = g_env_light.field_0xea9 == 1 ? 18.0f : 9.0f;
    const f32 turn = (f32)(g_Counter.mCounter0 * 600);
    f32 phase = 0.0f;  // j * 123, a whole number
    const int count = g_env_light.mpHousiPacket->mHousiCount;
#if defined(DUSK_GAME_DIAGNOSTICS)
    auto& counts = dusk::pica::profile::weatherTimes;
    counts.culled += count + counts.quads;
#endif
    for (int j = 0; j < count; j++, phase += 123.0f) {
        const HOUSI_EFF& spore = g_env_light.mpHousiPacket->mHousiEff[j];
        color.a = spore.mAlpha * opacity;
        if (color.a == 0) {
            continue;
        }
        const f32 x = spore.mBasePos.x + spore.mPosition.x;
        const f32 y = spore.mBasePos.y + spore.mPosition.y;
        const f32 z = spore.mBasePos.z + spore.mPosition.z;
        const f32 half = spore.field_0x48 * step;
        // The corners' reach: 1.81 of at most 10.4 upright, 1.70 of `half` facing the camera.
        const f32 radius = upright ? 20.0f : 1.0f + fabsf(half) * 1.75f;
        dusk::pica::Billboard b;
        b.centre[1] = m[1][0] * x + m[1][1] * y + m[1][2] * z + origin[1];
        b.centre[2] = m[2][0] * x + m[2][1] * y + m[2][2] * z + origin[2];
        if (b.centre[2] > radius || fabsf(b.centre[1]) * edgeY + b.centre[2] * edgeZ > radius) {
            continue;
        }
        b.centre[0] = m[0][0] * x + m[0][1] * y + m[0][2] * z + origin[0];
        if (upright) {
            const f32 wave = cM_ssin(phase + turn);
            const f32 scale = 8.0f * (1.0f + (wave * 0.3f));
            const s16 angle = wave * 65536.0f;
            // Half a size over the place: the corners are at -0.5 and 1.5.
            for (int i = 0; i < 3; i++) {
                b.centre[i] += 0.5f * scale * boards.axisX[i];
            }
            b.size = scale;
            b.skew = cM_scos(angle) * scale;
            b.turn = -cM_ssin(angle) * scale;
        } else {
            b.size = half - (half * 0.2f) * cM_fcos(spore.mScale.y * 6.0f);
            b.skew = half - (half * 0.2f) * cM_fsin(spore.mScale.x * 5.0f);
            b.turn = 0.0f;
        }
        b.color = {color.r, color.g, color.b, color.a};
        boards.addPrepared(b);
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    counts.culled -= counts.quads;
#endif
    return true;
}
#endif

void dKyr_drawHousi(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dKankyo_housi_Packet* housi_packet = g_env_light.mpHousiPacket;
    static f32 rot = 0.0f;

    Mtx camMtx;
    Mtx rotMtx;
    cXyz pos[4];
#if defined(DUSK_PICA_GAME_DRAW)
#elif TARGET_PC
    static CachedTexObjs<1> texobj;
#else
    TGXTexObj spDC;
#endif
    cXyz spD0;
    Vec spC4;
    Vec spB8;

    bool isPalaceOfTwilight = 0;
    if (housi_packet->mHousiCount != 0) {
        if (strcmp(dComIfGp_getStartStageName(), "D_MN08") == 0) {
            isPalaceOfTwilight = 1;
        }

        if (strcmp(dComIfGp_getStartStageName(), "D_MN08") != 0 ||
            dComIfGp_roomControl_getStayNo() == 0 || dComIfGp_roomControl_getStayNo() == 11)
        {
            DUSK_GX_ONLY(j3dSys.reinitGX());
            f32 var_f25 = 120.0f;

            if (g_env_light.field_0xea9 == 1) {
                var_f25 = 140.0f;
            } else if (g_env_light.camera_water_in_status != 0) {
                return;
            }

            GXColor color_reg0;
            color_reg0.r = 0xE5;
            color_reg0.g = 0xFF;
            color_reg0.b = 0xC8;
            color_reg0.a = var_f25;

            GXColor color_reg1;
            color_reg1.r = 0x43;
            color_reg1.g = 0xD2;
            color_reg1.b = 0xCA;
            color_reg1.a = 0xFF;

            if (dKy_darkworld_check() == 1 || isPalaceOfTwilight == 1) {
                color_reg0.r = 0;
                color_reg0.g = 0;
                color_reg0.b = 0;
                color_reg0.a = var_f25;

                color_reg1.r = 0;
                color_reg1.g = 0;
                color_reg1.b = 0;
                color_reg1.a = 0xFF;

                var_f25 = 255.0f;
            } else if (g_env_light.field_0xea9 == 1) {
                color_reg0.r = 0xFF;
                color_reg0.g = 0xFF;
                color_reg0.b = 0xFF;

                color_reg1.r = 0;
                color_reg1.g = 0x50;
                color_reg1.b = 0x50;
            } else if (g_env_light.field_0xea9 == 2 &&
                       (g_env_light.fishing_hole_season == 1 || g_env_light.fishing_hole_season == 3))
            {
                GXColor sp1C = {0x32, 0x32, 0x32, 0xFF};
                GXColor sp18 = {0xFF, 0xD7, 0xF0, 0xFF};

                camera_process_class* cam_p = dComIfGp_getCamera(0);
                if (g_env_light.fishing_hole_season == 3) {
                    sp1C.r = 0x78;
                    sp1C.g = 0x0A;
                    sp1C.b = 0x14;

                    sp18.r = 0x14;
                    sp18.g = 0x3C;
                    sp18.b = 0x00;
                }

                dKy_ParticleColor_get_bg(&cam_p->view.lookat.eye, NULL, &color_reg1, &color_reg0, &sp1C, &sp18,
                                         0.0f);
                var_f25 = 255.0f;
            }

            if (dComIfGd_getView() != NULL) {
                MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
            } else {
                return;
            }

            f32 temp_f26 = 1.2f;
            f32 temp_f24 = 6.5f;

            for (int i = 0; i < 1; i++) {
#if defined(DUSK_PICA_GAME_DRAW)
                // Native: lerp(C1, vertex colour, TEXC), vertex alpha x TEXA;
                // no fog (reinitGX turned it off in the GX pass).
                dnativefx::Effect fx;
                fx.map(GX_TEXMAP0, (ResTIMG*)*tex);
                fx.channel(true, true, color_reg0);
                fx.color(GX_TEVREG1, color_reg1);
                fx.texgens(1);
                fx.stages(1);
                fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
                fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
                fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
                fx.add(GX_TEVSTAGE0, true);
                if (strcmp(dComIfGp_getStartStageName(), "F_NW01") == 0 || g_env_light.field_0xea9 == 1) {
                    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
                } else {
                    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
                }
                fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
                fx.zmode(true, i == 1 ? GX_GEQUAL : GX_LEQUAL, false);
                fx.cull(GX_CULL_NONE);
                fx.noFog();
                fx.position(drawMtx);
                KyrNativeQuads housiBatch(fx);
                static const Vec noOffset = {0.0f, 0.0f, 0.0f};
                rot += 1.2f * dusk::game_clock::original_frames();
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                const bool upright = dKy_darkworld_check() == 1 || isPalaceOfTwilight == 1;
                if ((upright || g_env_light.field_0xea9 != 2) && !kyrFormerWeather() &&
                    kyrDrawSpores(fx, camMtx, upright, color_reg0, var_f25)) {
                    continue;
                }
#else
#if TARGET_PC
                load_cached_tex(texobj, (ResTIMG*)*tex, GX_TEXMAP0);
#else
                dKyr_set_btitex(&texobj, (ResTIMG*)*tex);
#endif
#if TARGET_PC
                GXSetNumChans(1);
                GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
#else
                GXSetNumChans(0);
                GXSetTevColor(GX_TEVREG0, color_reg0);
#endif
                GXSetTevColor(GX_TEVREG1, color_reg1);
                GXSetNumTexGens(1);
                GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
                GXSetNumTevStages(1);
                GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, DUSK_IF_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
                GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, DUSK_IF_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
                GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE,
                                GX_TEVPREV);
                GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, DUSK_IF_ELSE(GX_CA_RASA, GX_CA_CA), GX_CA_TEXA, GX_CA_ZERO);
                GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE,
                                GX_TEVPREV);

                if (strcmp(dComIfGp_getStartStageName(), "F_NW01") == 0 ||
                    g_env_light.field_0xea9 == 1)
                {
                    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
                } else {
                    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA,
                                    GX_LO_SET);
                }

                GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);

                if (i == 1) {
                    GXSetZMode(GX_TRUE, GX_GEQUAL, GX_FALSE);
                } else {
                    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
                }

                GXSetClipMode(GX_CLIP_DISABLE);
                GXSetNumIndStages(0);
                dKr_cullVtx_Set(IF_DUSK(true));

                rot += 1.2f IF_DUSK(* dusk::game_clock::original_frames());
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);

                GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                GXSetCurrentMtx(GX_PNMTX0);

#if TARGET_PC
                // Dusklight optimization: we submit a single large draw call, rather than hundreds.
                u32 vertCount = 4 * housi_packet->mHousiCount;
                GXBegin(GX_QUADS, GX_VTXFMT0, vertCount);
#endif
#endif

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
                f32 housi_counter = (f32)g_Counter.mCounter0;
                if (dusk::interp::is_enabled()) {
                    housi_counter += dusk::interp::get_interpolation_step() - 1.0f;
                }
#endif

                for (int j = 0; j < housi_packet->mHousiCount; j++) {
                    fopAc_ac_c* player = dComIfGp_getPlayer(0);

                    spD0.x =
                        housi_packet->mHousiEff[j].mBasePos.x + housi_packet->mHousiEff[j].mPosition.x;
                    spD0.y =
                        housi_packet->mHousiEff[j].mBasePos.y + housi_packet->mHousiEff[j].mPosition.y;
                    spD0.z =
                        housi_packet->mHousiEff[j].mBasePos.z + housi_packet->mHousiEff[j].mPosition.z;
                    DUSK_DESKTOP_ONLY(spD0 = s_housi_world.read(j, spD0, 300.0f);)

                    if (i == 1 && j == 0) {
#if TARGET_PC
                        // Never gets hit I think?
                        abort();
#endif
                        color_reg0.r = 0;
                        color_reg0.g = 0;
                        color_reg0.b = 0;

                        color_reg1.r = 0;
                        color_reg1.g = 0;
                        color_reg1.b = 0;

#if defined(DUSK_PICA_GAME_DRAW)
                        fx.color(GX_TEVREG1, color_reg1);
#else
                        GXSetTevColor(GX_TEVREG1, color_reg1);
#endif
                    }

                    if (i == 1) {
                        f32 temp_f4 = 100.0f;
                        if (!(spD0.y > player->current.pos.y + temp_f4)) {
                            if (!(spD0.y < player->current.pos.y - 20.0f)) {
                                if (!(housi_packet->mHousiEff[j].mAlpha <= 0.0f)) {
                                    color_reg0.a =
                                        housi_packet->mHousiEff[j].mAlpha * 40.0f *
                                        (1.0f - ((spD0.y - player->current.pos.y) / 100.0f));
                                    spD0.y = player->current.pos.y - 20.0f;
                                    goto block_14;  // probably fake match
                                }
                            }
                        }
                    } else {
                        color_reg0.a = housi_packet->mHousiEff[j].mAlpha * var_f25;

                    block_14:
#if !TARGET_PC // GXLoadTextObj does nothing, TEV colors replaced with vertex colors
                        GXLoadTexObj(&texobj, GX_TEXMAP0);
                        GXSetTevColor(GX_TEVREG0, color_reg0);
#endif

                        f32 var_f27 = housi_packet->mHousiEff[j].field_0x48 * 9.0f;
                        if (g_env_light.field_0xea9 == 1) {
                            var_f27 = housi_packet->mHousiEff[j].field_0x48 * 18.0f;
                        }

                        DUSK_DESKTOP_ONLY(cXyz scale = s_housi_scale.read(j, housi_packet->mHousiEff[j].mScale, 1.0f));
                        f32 temp_f28 = (var_f27 * 0.2f) * cM_fsin(DUSK_DESKTOP_ORIGINAL(scale.x, housi_packet->mHousiEff[j].mScale.x) * 5.0f);
                        f32 temp_f30 = (var_f27 * 0.2f) * cM_fcos(DUSK_DESKTOP_ORIGINAL(scale.y, housi_packet->mHousiEff[j].mScale.y) * 6.0f);

                        if (dKy_darkworld_check() == 1 || isPalaceOfTwilight == 1) {
                            cXyz sp7C[] = {
                                cXyz(-1.0f, -0.5f, 0.0f),
                                cXyz(-1.0f, 1.5f, 0.0f),
                                cXyz(1.0f, 1.5f, 0.0f),
                                cXyz(1.0f, -0.5f, 0.0f),
                            };

#if defined(DUSK_PICA_GAME_DRAW)
                            {
                                // The original rebuilt the same matrix for each
                                // corner (the angle depends on j only): built
                                // once, the same operations give the same corners
                                // (2.02 -> 1.81 ms a picture in 205).
                                const f32 temp_f26_2 = cM_ssin((f32)j * 123.0f + (f32)(g_Counter.mCounter0 * 600));
                                const f32 scale = 8.0f * (1.0f + (temp_f26_2 * 0.3f));
                                mDoMtx_stack_c::transS(spD0.x, spD0.y, spD0.z);
                                mDoMtx_stack_c::YrotM(temp_f26_2 * 65536.0f);
                                for (int k = 0; k < 4; k++) {
                                    cXyz spAC(sp7C[k].x * scale, sp7C[k].y * scale, sp7C[k].z * scale);
                                    mDoMtx_stack_c::multVec(&spAC, &pos[k]);
                                }
                            }
#else
                            for (int k = 0; k < 4; k++) {
                                cXyz spAC;
                                cXyz spA0;

                                f32 temp_f26_2 = cM_ssin((f32)j * 123.0f + DUSK_DESKTOP_ORIGINAL(housi_counter * 600.0f, (f32)(g_Counter.mCounter0 * 600)));

                                cXyz* temp_r3 = &sp7C[k];
                                spAC.x = temp_r3->x * (8.0f * (1.0f + (temp_f26_2 * 0.3f)));
                                spAC.y = temp_r3->y * (8.0f * (1.0f + (temp_f26_2 * 0.3f)));
                                spAC.z = temp_r3->z * (8.0f * (1.0f + (temp_f26_2 * 0.3f)));

                                mDoMtx_stack_c::transS(spD0.x, spD0.y, spD0.z);
                                mDoMtx_stack_c::YrotM(temp_f26_2 * 65536.0f);
                                mDoMtx_stack_c::multVec(&spAC, &spA0);
                                pos[k] = spA0;
                            }
#endif
                        } else if (g_env_light.field_0xea9 == 2) {
                            cXyz sp4C[] = {
                                cXyz(-1.0f, -0.9f, 0.0f),
                                cXyz(-1.0f, 1.1f, 0.0f),
                                cXyz(1.0f, 1.1f, 0.0f),
                                cXyz(1.0f, -0.9f, 0.0f),
                            };

                            // The wave and the size are the same for the four corners.
                            f32 var_f24;
                            if (housi_packet->mHousiEff[j].mStatus == 1 ||
                                housi_packet->mHousiEff[j].mStatus == 3)
                            {
                                var_f24 =
                                    0.2f +
                                    (housi_packet->mHousiEff[j].field_0x34 *
                                        (fabsf(cM_ssin((f32)j * 213.0f +
                                                    DUSK_DESKTOP_ORIGINAL(housi_counter * 330.0f, (f32)(g_Counter.mCounter0 * 330)))) *
                                        0.8f));
                            } else {
                                var_f24 = cM_ssin((f32)j * 123.0f +
                                                    DUSK_DESKTOP_ORIGINAL(housi_counter * 80.0f, (f32)(g_Counter.mCounter0 * 80)));
                            }

                            f32 var_f2;
                            if (g_env_light.fishing_hole_season == 3) {
                                var_f2 = 15.0f;

                                if (housi_packet->mHousiEff[j].mStatus == 1) {
                                    var_f24 =
                                        housi_packet->mHousiEff[j].field_0x34 *
                                        fabsf(cM_ssin((f32)j * 250.0f +
                                                        DUSK_DESKTOP_ORIGINAL(housi_counter * 88.0f, (f32)(g_Counter.mCounter0 * 88))));
                                } else {
                                    var_f24 = cM_ssin((f32)j * 685.0f +
                                                        DUSK_DESKTOP_ORIGINAL(housi_counter * 20.0f, (f32)(g_Counter.mCounter0 * 20)));
                                }
                            } else {
                                var_f2 = 6.0f;
                            }

                            // The original turns the leaf a step before each corner. A picture of
                            // several ticks makes the steps of the ticks it does not draw first
                            // (a tick is four corners), so that the drawn corners stay one step
                            // apart and the leaf keeps its shape.
                            const auto turn = [&]() {
                                if (housi_packet->mHousiEff[j].mStatus == 1 ||
                                    housi_packet->mHousiEff[j].mStatus == 3)
                                {
                                    housi_packet->mHousiEff[j].field_0x38 +=
                                        483.0f * (0.5f + (var_f24 * 0.5f)) DUSK_DESKTOP_ONLY(* dusk::game_clock::original_frames());

                                    housi_packet->mHousiEff[j].field_0x44 =
                                        (s16)housi_packet->mHousiEff[j].field_0x38;
                                    return;
                                }

                                if (housi_packet->mHousiEff[j].mStatus == 2) {
                                    if (g_env_light.fishing_hole_season == 3) {
                                        housi_packet->mHousiEff[j].field_0x38 += var_f24 * 30.0f DUSK_DESKTOP_ONLY(* dusk::game_clock::original_frames());
                                    } else {
                                        housi_packet->mHousiEff[j].field_0x38 +=
                                            var_f24 * 100.0f DUSK_DESKTOP_ONLY(* dusk::game_clock::original_frames());
                                    }
                                }

                                if (housi_packet->mHousiEff[j].field_0x38 > 32765.0f) {
                                    DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(
                                        &housi_packet->mHousiEff[j].field_0x44,
                                        -16384.0f, 0.1f, 500.0f, 0.0001f);
                                } else {
                                    DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(
                                        &housi_packet->mHousiEff[j].field_0x44,
                                        16384.0f, 0.1f, 500.0f, 0.0001f);
                                }
                            };
                            DUSK_EACH_UNDRAWN_TICK {
                                for (int k = 0; k < 4; k++) {
                                    turn();
                                }
                            }

                            for (int k = 0; k < 4; k++) {
                                cXyz sp94;
                                cXyz sp88;

                                cXyz* temp_r3_2 = &sp4C[k];
                                sp94.x = temp_r3_2->x * (var_f2 * (1.0f + (var_f24 * 0.3f)));
                                sp94.y = temp_r3_2->y * (var_f2 * (1.0f + (var_f24 * 0.3f)));
                                sp94.z = temp_r3_2->z * (var_f2 * (1.0f + (var_f24 * 0.3f)));
                                mDoMtx_stack_c::transS(spD0.x, spD0.y, spD0.z);

                                turn();
                                if (housi_packet->mHousiEff[j].mStatus == 1 ||
                                    housi_packet->mHousiEff[j].mStatus == 3)
                                {
                                    mDoMtx_stack_c::YrotM(housi_packet->mHousiEff[j].field_0x38);
                                    mDoMtx_stack_c::XrotM(housi_packet->mHousiEff[j].field_0x38);
                                    mDoMtx_stack_c::ZrotM(housi_packet->mHousiEff[j].field_0x38);
                                } else {
                                    mDoMtx_stack_c::YrotM(housi_packet->mHousiEff[j].field_0x38);
                                    mDoMtx_stack_c::XrotM(housi_packet->mHousiEff[j].field_0x44);
                                    mDoMtx_stack_c::ZrotM(housi_packet->mHousiEff[j].field_0x38);
                                }

                                mDoMtx_stack_c::multVec(&sp94, &sp88);
                                pos[k] = sp88;
                            }
                        } else {
                            spC4.x = var_f27 - temp_f30;
                            spC4.y = var_f27 - temp_f28;
                            spC4.z = 0.0f;
                            MTXMultVec(camMtx, &spC4, &spB8);
                            pos[0].x = spD0.x + spB8.x;
                            pos[0].y = spD0.y + spB8.y;
                            pos[0].z = spD0.z + spB8.z;

                            spC4.x = -var_f27 + temp_f30;
                            spC4.y = var_f27 - temp_f28;
                            spC4.z = 0.0f;
                            MTXMultVec(camMtx, &spC4, &spB8);
                            pos[1].x = spD0.x + spB8.x;
                            pos[1].y = spD0.y + spB8.y;
                            pos[1].z = spD0.z + spB8.z;

                            spC4.x = -var_f27 + temp_f30;
                            spC4.y = -var_f27 + temp_f28;
                            spC4.z = 0.0f;
                            MTXMultVec(camMtx, &spC4, &spB8);
                            pos[2].x = spD0.x + spB8.x;
                            pos[2].y = spD0.y + spB8.y;
                            pos[2].z = spD0.z + spB8.z;

                            spC4.x = var_f27 - temp_f30;
                            spC4.y = -var_f27 + temp_f28;
                            spC4.z = 0.0f;
                            MTXMultVec(camMtx, &spC4, &spB8);
                            pos[3].x = spD0.x + spB8.x;
                            pos[3].y = spD0.y + spB8.y;
                            pos[3].z = spD0.z + spB8.z;
                        }

                        s16 var_r17 = 0x1FF;
                        if (dKy_darkworld_check() == true || isPalaceOfTwilight == 1) {
                            var_r17 = 0xFA;
                        }
#if defined(DUSK_PICA_GAME_DRAW)
                        housiBatch.add(pos, color_reg0, noOffset, var_r17 / 256.0f);
#else
                        IF_NOT_DUSK(GXBegin(GX_QUADS, GX_VTXFMT0, 4));

                        GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, 0);
                        GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(var_r17, 0);
                        GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(var_r17, var_r17);
                        GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, var_r17);


                        IF_NOT_DUSK(GXEnd());
#endif
                    }
                }

#if TARGET_PC && !defined(DUSK_PICA_GAME_DRAW)
                GXEnd();
#endif
            }

#if !defined(DUSK_PICA_GAME_DRAW)
            GXSetClipMode(GX_CLIP_ENABLE);
            J3DShape::resetVcdVatCache();
#endif
        }
    }
}

#if defined(DUSK_PICA_GAME_DRAW)
// The flakes of dKyr_drawSnow as the records its loop makes, in its order (logic.txt snowdraw;
// I-LOGIC-43). The loop gives each copy of a flake and its reflection a colour, a size with a root
// and two divisions and a test of four corners, and most of them the picture never shows: 1,970 of
// 2,000 in case 170. Here a quad's centre is asked first. No quad is wider than kWidest or leans
// further than `lean`, so its centre alone nearly always says what KyrSnowCull::skipBoard would; one
// at the picture's upper or lower edge still asks it. What hangs on a flake's number alone (i & 15)
// is worked out once a picture, with the colours at the scale a falling flake keeps.
struct KyrSnowflakes {
    // What a copy of a flake has besides itself: nothing, its reflection, or a second quad in a storm.
    enum Second { none, mirror, storm };
    static constexpr u32 kMost = 4;  // quads of one flake: two copies, two of these
    static constexpr f32 kWidest = 18.01f;  // half a side: 4 + 14, and what the products round up
    static constexpr f32 kUsual = 0.5f;
    static constexpr u32 kEnd = 0x7F000000;  // a float from 0 to 2^127 has its bits below: no NaN does

    KyrNativeBillboards& boards;
    KyrSnowCull& cull;
    const f32 (*const corner)[4];
    const dKankyo_snow_Packet& snow;
    const cXyz eye;
    const int stay;
    const bool mirrors, twice;
    const bool passed;      // the loop passes over every flake
    const f32 zoom, ratio;  // dKyr_drawSnow's sp50 and S_fubuki_ratio
    const f32 lean;         // of a flake: its number / 500 times this
    f32 ground;             // the height that mirrors
    // A centre at height y and depth w of the clip volume is of a quad skipBoard keeps where
    // w - |y| >= inside, and of one it leaves out where w <= -behind or |y| - 1.0101 w >= outside.
    f32 inside, behind, outside;
    f32 whole;  // the square of the distance from which a flake has its whole size
    struct Kind {
        f32 glow, lift, size;
        f32 usual;     // the size at the usual scale, far from the eye
        u32 color[3];  // at the usual scale: of the two copies and of a reflection
    } kinds[16];
    // The rows y and w of the clip volume for a copy's centre and for its second quad's, summed as
    // skipBoard sums them.
    struct Centres {
        f32 y, w, y2, w2;
    };

    static u32 bitsOf(f32 value) {
        u32 bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return bits;
    }

    KyrSnowflakes(KyrNativeBillboards& i_boards, KyrSnowCull& i_cull, const f32 (*i_corner)[4], const cXyz& i_eye, GXColor i_light, bool i_twice,
                  f32 i_zoom, f32 i_ratio)
        : boards(i_boards), cull(i_cull), corner(i_corner), snow(*g_env_light.mpSnowPacket), eye(i_eye),
          stay(dComIfGp_roomControl_getStayNo()),
          mirrors(stay == 0 ? g_env_light.field_0xe90 != 0 : stay == 3 || stay == 6 || stay == 9 || stay == 13), twice(i_twice),
          passed(snow.field_0x6d88 != 0 && strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0),
          zoom(i_zoom), ratio(i_ratio), lean(2.0f * snow.field_0x6d80) {
        ground = stay == 0 || stay == 3 ? -24.0f : stay == 6 ? 952.0f : stay == 9 ? -52.0f : 2.0f;
        const f32 askew = fabsf(lean);
        // How far a corner lies from its centre, in depth and in height.
        const f32 deep = (fabsf(cull.axisX[1]) + fabsf(cull.axisY[1])) * kWidest + fabsf(cull.axisY[1]) * askew + 0.01f;
        const f32 high = (fabsf(cull.axisX[0]) + fabsf(cull.axisY[0])) * kWidest + fabsf(cull.axisY[0]) * askew;
        // The first and the third corner together lie askew below the centre: one of the two is no
        // further from it than half of that.
        inside = fabsf(cull.axisY[0]) * askew * 0.5f + deep;
        behind = deep;
        outside = high + 1.03f * deep + 0.1f;
        whole = (1000.0f / zoom) * (1000.0f / zoom) * 1.000001f;
        const f32 sine = cM_ssin(g_Counter.mCounter0);
        for (int n = 0; n < 16; n++) {
            Kind& kind = kinds[n];
            const f32 share = n / 15.0f;
            kind.lift = 1.5f + (share * sine);
            kind.glow = 0.3f * share;
            kind.size = 4.0f + (int)((g_env_light.field_0xe92 == 0 ? 10.0f : 14.0f) * share);
            kind.usual = ((kUsual - (kUsual * kUsual)) + kUsual) * kind.size;
            GXColor shade;
            shade.r = (255.0f * kind.glow) + (i_light.r * (1.0f - kind.glow));
            shade.g = (255.0f * kind.glow) + (i_light.g * (1.0f - kind.glow));
            shade.b = (255.0f * kind.glow) + (i_light.b * (1.0f - kind.glow));
            for (int k = 0; k < 3; k++) {
                shade.a = alpha(kind, k, kUsual);
                std::memcpy(&kind.color[k], &shade, sizeof(shade));
            }
        }
    }

    // Not usable: room 4 of the Snowpeak Ruins, which hides flakes by their place; a storm over a
    // floor that mirrors, which no place has; bounds that are no numbers.
    bool usable() const {
        return cull.clip != NULL && zoom > 0.0f && bitsOf(whole) < kEnd && bitsOf(inside) < kEnd && bitsOf(outside) < kEnd &&
               !(mirrors && twice) && !(stay == 4 && strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0);
    }
    void draw(int count) {
        u32 made = 0;
        for (int i = 0; i < count;) {
            const u32 n = make(i, count, KyrNativeBillboards::store() + boards.count, KyrNativeBillboards::capacity - boards.count);
            boards.count += n;
            made += n;
            if (i < count) {
                boards.flush();
            }
        }
        dNativeLogic::census.flakesDrawn += count;
        dNativeLogic::census.flakeQuads += made;
#if defined(DUSK_GAME_DIAGNOSTICS)
        // What is left out of all the quads the packet could have.
        auto& counts = dusk::pica::profile::weatherTimes;
        counts.quads += made;
        counts.trial += made;
        counts.culled = culledBefore + count * (mirrors || twice ? 4 : 2) - made;
#endif
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    const u32 culledBefore = dusk::pica::profile::weatherTimes.culled;
#endif
    // The records of the flakes from `io_flake` on, until `last` or until the next flake's may not
    // fit in `room`. Returns how many they are.
    u32 make(int& io_flake, int last, dusk::pica::Billboard* out, u32 room) {
        if (passed) {
            io_flake = last;
            return 0;
        }
        return (mirrors ? run<mirror>(io_flake, last, out, room) : twice ? run<storm>(io_flake, last, out, room) : run<none>(io_flake, last, out, room)) - out;
    }
    // Verify (snowdraw=2): around the loop's body for one flake, whose records it compares.
    struct Check {
        KyrSnowflakes& flakes;
        const int i;
        const bool on;
        u32 before;
        Check(KyrSnowflakes& i_flakes, int i_flake, bool i_on) : flakes(i_flakes), i(i_flake), on(i_on) {
            if (on && KyrNativeBillboards::capacity - flakes.boards.count <= kMost) {
                flakes.boards.flush();  // so that the body does not, between two of them
            }
            before = flakes.boards.count;
        }
        ~Check() {
            if (on) {
                dusk::pica::Billboard own[kMost];
                int next = i;
                const u32 n = flakes.make(next, i + 1, own, kMost);
                auto& census = dNativeLogic::census;
                ++census.flakeChecks;
                census.flakeMismatches += n != flakes.boards.count - before ||
                                          std::memcmp(own, KyrNativeBillboards::store() + before, n * sizeof(own[0])) != 0;
            }
        }
    };

private:
    template <Second second>
    [[gnu::noinline]] dusk::pica::Billboard* run(int& io_flake, int last, dusk::pica::Billboard* out, u32 room) {
        const Mtx44& clip = *cull.clip;
        const f32 xY = clip[1][0], yY = clip[1][1], zY = clip[1][2], shiftY = cull.shift[0];
        const f32 xW = clip[3][0], yW = clip[3][1], zW = clip[3][2], shiftW = cull.shift[1];
        // The two ways to be left out, read from the bits; neither holds of a NaN.
        const u32 back = bitsOf(-behind), backSpan = kEnd - bitsOf(behind);
        const u32 over = bitsOf(outside), overSpan = kEnd - bitsOf(outside);
        const dusk::pica::Billboard* const full = out + room - kMost;
        int i = io_flake;
        const SNOW_EFF* e = &snow.mSnowEff[i];
        for (; i < last && out <= full; i++, e++) {
            __builtin_prefetch(&e[4]);
            __builtin_prefetch(&e[4].mBasePos.z);
            if (e->mStatus == 0) {
                continue;
            }
            const auto y = [&](const cXyz& at) { return xY * at.x + yY * at.y + zY * at.z + shiftY; };
            const auto w = [&](const cXyz& at) { return xW * at.x + yW * at.y + zW * at.z + shiftW; };
            const cXyz &p = e->mPosition, &q = e->mBasePos;
            Centres a = {y(p), w(p)}, b = {y(q), w(q)};
            if (second != none) {
                const cXyz p2 = other<second>(p, i), q2 = other<second>(q, i);
                a.y2 = y(p2), a.w2 = w(p2), b.y2 = y(q2), b.w2 = w(q2);
            }
            u32 live = 0;
            const auto ask = [&](f32 y, f32 w, u32 bit) {
                if (bitsOf(w) - back >= backSpan && bitsOf(fabsf(y) - 1.0101f * w) - over >= overSpan) {
                    live |= bit;
                }
            };
            ask(a.y, a.w, 1), ask(b.y, b.w, 4);
            if (second != none) {
                ask(a.y2, a.w2, 2), ask(b.y2, b.w2, 8);
            }
            if (live != 0 || odd(*e)) {
                out = write<second>(*e, i, live, a, b, out);
            }
        }
        io_flake = i;
        return out;
    }
    // The bounds go by scales from 0 to 2.
    static bool odd(const SNOW_EFF& e) { return (bitsOf(e.mScale) | bitsOf(e.field_0x30)) >= 0x40000000; }
    template <Second second>
    cXyz other(const cXyz& at, int i) const {
        if (second == none) {
            return at;
        }
        if (second == mirror) {
            return cXyz(at.x, ground - (at.y - ground), at.z);
        }
        const f32 by = kinds[i & 15].lift * 50.0f;
        return cXyz(at.x + by, at.y + by, at.z + by);
    }
    // The records of one flake, whose quads `live` names may show: a copy, its second quad, the other
    // copy and its second one.
    template <Second second>
    [[gnu::noinline]] dusk::pica::Billboard* write(const SNOW_EFF& e, int i, u32 live, Centres a, Centres b, dusk::pica::Billboard* out) {
        const Kind& kind = kinds[i & 15];
        const f32 skew = (i / 500.0f) * lean;
        const cXyz &p = e.mPosition, &q = e.mBasePos;
        // Without a branch between them these sums wait for each other's results together.
        const f32 edge = inside;
        const f32 in = a.w - fabsf(a.y) - edge, in3 = b.w - fabsf(b.y) - edge;
        const f32 in2 = second == none ? 0.0f : a.w2 - fabsf(a.y2) - edge, in4 = second == none ? 0.0f : b.w2 - fabsf(b.y2) - edge;
        const f32 far = squareTo(p), far2 = squareTo(q);
        const f32 most = sizeAt(kind, e.mScale), most2 = sizeAt(kind, e.field_0x30);
        const auto unsure = [&](f32 sum, u32 bit) { return bitsOf(sum) < kEnd ? 0 : bit; };
        u32 left = live & (unsure(in, 1) | unsure(in2, 2) | unsure(in3, 4) | unsure(in4, 8));
        const f32 size = near(most, far), size2 = near(most2, far2);
        if (odd(e)) {
            live = left = second == none ? 5 : 15;
        }
        if (second == mirror && stay == 0) {  // its floor ends
            live &= (p.z < 3000.0f ? 15 : 13) & (q.z < 3000.0f ? 15 : 7);
        }
        const cXyz p2 = other<second>(p, i), q2 = other<second>(q, i);
        for (left &= live; left != 0; left &= left - 1) {
            const int n = __builtin_ctz(left);
            if (cull.skipBoard(n == 0 ? p : n == 1 ? p2 : n == 2 ? q : q2, n < 2 ? size : size2, skew, corner)) {
                live &= ~(1u << n);
            }
        }
        const auto put = [&](const cXyz& c, f32 half, u32 shade) __attribute__((always_inline)) {
            KyrNativeBillboards::fill(*out, boards.fx.view, boards.origin, c, half, GXColor(), skew);
            std::memcpy(out->color.data(), &shade, sizeof(shade));
            ++out;
        };
        if (live & 1) {
            put(p, size, color(kind, 0, e.mScale));
        }
        if (second != none && (live & 2)) {
            put(p2, size, second == mirror ? color(kind, 2, e.field_0x30) : color(kind, 0, e.mScale));
        }
        if (live & 4) {
            put(q, size2, color(kind, 1, e.field_0x30));
        }
        if (second != none && (live & 8)) {
            put(q2, size2, color(kind, second == mirror ? 2 : 1, e.field_0x30));
        }
        return out;
    }
    // cXyz::abs from the eye, before its root.
    f32 squareTo(const cXyz& at) const {
        const f32 x = eye.x - at.x, y = eye.y - at.y, z = eye.z - at.z;
        return (x * x + y * y) + z * z;
    }
    static f32 sizeAt(const Kind& kind, f32 scale) {
        return bitsOf(scale) == bitsOf(kUsual) ? kind.usual : ((scale - (scale * scale)) + scale) * kind.size;
    }
    // Near the eye a flake shrinks.
    f32 near(f32 size, f32 square) const {
        if (bitsOf(square) - bitsOf(whole) < kEnd - bitsOf(whole)) {
            return size;
        }
        const f32 close = zoom * (sqrtf(square) / 1000.0f);
        return (close > 1.0f ? 1.0f : close) * size;
    }
    // Of the first copy, the second one, and a reflection: both go by the second copy's scale.
    u32 color(const Kind& kind, int k, f32 scale) const {
        return bitsOf(scale) == bitsOf(kUsual) ? kind.color[k] : (kind.color[0] & 0xFFFFFF) | u32(alpha(kind, k, scale)) << 24;
    }
    u8 alpha(const Kind& kind, int k, f32 scale) const {
        return k == 0 ? 180.0f * ((scale * 0.8f) + kind.glow) :
               k == 1 ? ratio * (220.0f * ((0.8f * scale) + kind.glow)) :
                        255.0f * ((0.4f * scale) + kind.glow);
    }
};
#endif

void dKyr_drawSnow(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    dKankyo_snow_Packet* snow_packet = g_env_light.mpSnowPacket;

    static f32 rot = 0.0f;

    Mtx camMtx;
    cXyz pos[4];

    Vec sp94, sp88;
    cXyz sp7C;

    u8 spC = 1;
    GXColor color_reg0;
    GXColor color_reg1;

    GXColor sp64;
    GXColor sp60;
    GXColor sp5C = {0xFF, 0xFF, 0xFF, 0xFF};
    GXColor sp58 = {0xFF, 0xFF, 0xFF, 0xFF};
    int sp54;
    int sp4C = 0;

    static cXyz add_table[] = {
        cXyz(0.0f, 0.0f, 0.0f),
        cXyz(50.0f, 50.0f, 50.0f),
        cXyz(-50.0f, 20.0f, 50.0f),
        cXyz(-50.0f, -20.0f, -50.0f),
    };

    static f32 S_fubuki_ratio = 0.0f;

    if (camera != NULL) {
        DUSK_GX_ONLY(j3dSys.reinitGX());
        if (snow_packet->field_0x6d88 != 0 || g_env_light.field_0xe90 != 0) {
            if (snow_packet->field_0x6d88 == 0) {
                sp54 = g_env_light.field_0xe90 * 10;
                sp4C = 1;
            } else {
                sp54 = snow_packet->field_0x6d88;
            }
    
            if (!g_env_light.camera_water_in_status) {
                dKy_ParticleColor_get_bg(&camera->view.lookat.eye, NULL, &sp64, &sp60, &sp5C, &sp58, 0.0f);
                color_reg0.r = 178.5f + (0.3f * sp60.r);
                color_reg0.g = 178.5f + (0.3f * sp60.g);
                color_reg0.b = 178.5f + (0.3f * sp60.b);

                color_reg1.r = 127.5f + (0.5f * sp60.r);
                color_reg1.g = 127.5f + (0.5f * sp60.g);
                color_reg1.b = 127.5f + (0.5f * sp60.b);

                color_reg0.a = 120;
                color_reg1.a = 120;

                f32 sp6C = 4.0f;

                if (dComIfGd_getView() != NULL) {
                    MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
                } else {
                    return;
                }

                if (tex[0] != NULL) {
#if defined(DUSK_PICA_GAME_DRAW)
                    // Native: lerp(C1, vertex colour, texture), alpha vertex x
                    // texture, added light, no fog (reinitGX above turned it off).
                    dnativefx::Effect fx;
                    fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
                    fx.channel(true, true, color_reg0);
                    fx.color(GX_TEVREG1, color_reg1);
                    fx.texgens(1);
                    fx.stages(1);
                    fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
                    fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
                    fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
                    fx.add(GX_TEVSTAGE0, true);
                    fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
                    fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
                    fx.zmode(true, GX_LEQUAL, false);
                    fx.cull(GX_CULL_NONE);
                    fx.position(drawMtx);
#elif TARGET_PC
                    static CachedTexObjs<1> texobj;
                    load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
                    TGXTexObj texobj;
                    dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif
#if !defined(DUSK_PICA_GAME_DRAW)
#if TARGET_PC
                    // Dusklight optimization: enable draw call merging
                    // by using vertex color instead of GX_TEVREG0
                    GXSetNumChans(1);
                    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
#else
                    GXSetNumChans(0);
                    GXSetTevColor(GX_TEVREG0, color_reg0);
#endif
                    GXSetTevColor(GX_TEVREG1, color_reg1);
                    GXSetNumTexGens(1);
                    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
                    GXSetNumTevStages(1);
                    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, DUSK_IF_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
                    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, DUSK_IF_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
                    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, DUSK_IF_ELSE(GX_CA_RASA, GX_CA_CA), GX_CA_TEXA, GX_CA_ZERO);
                    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
                    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
                    GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
                    GXSetClipMode(GX_CLIP_DISABLE);
                    GXSetNumIndStages(0);
                    dKr_cullVtx_Set(IF_DUSK(true));
#endif

                    Mtx rotMtx;
                    MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));

                    rot += 5.0f DUSK_IF_ELSE(* dusk::game_clock::original_frames(), + cM_rndFX(2.0f));
                    if (rot > 719.0f) {
                        rot = 0.0f;
                    }

                    MTXConcat(camMtx, rotMtx, camMtx);
#if !defined(DUSK_PICA_GAME_DRAW)
                    GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                    GXSetCurrentMtx(GX_PNMTX0);
#endif
#if defined(DUSK_TARGET_3DS)
                    KyrSnowCull snowCull(drawMtx);
#if defined(DUSK_PICA_GAME_DRAW)
                    KyrNativeWeatherBatch snowBatch(fx);
                    // The flakes as billboards: their corners
                    // (sp44 = -1 below) lean by sp38 on the first and the
                    // last corner.
                    static const f32 snowCorners[4][4] = {{1, 1, -1, 0}, {-1, 1, 0, 0}, {-1, -1, 0, 0}, {1, -1, -1, 0}};
                    KyrNativeBillboards snowBoards(fx, camMtx, 255 / 256.0f, true, snowCorners);
                    // The cull reads the billboard and the four world corners
                    // are not built (snow -0.2 to -0.4 ms a picture
                    // in 161, 164, 167 and 170, the same quads culled).
                    const bool snowBoardCull = snowBoards.on;
                    if (snowBoardCull) {
                        snowCull.axes(camMtx);
                    }
#else
                    KyrWeatherBatch snowBatch;
#endif
                    // weatherbatch: the stage does not change while the flakes are drawn.
                    const bool snowStageMN11 = snowBatch.on && strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0;
#endif

                    if (g_env_light.field_0xe92 == 0 && sp4C == 0) {
                        DUSK_EACH_TICK DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(
                            &S_fubuki_ratio, 0.0f, 0.25f, 0.1f, 0.001f);
                        if (S_fubuki_ratio > 0.0f) {
                            spC = 2;
                        }
                    } else {
                        if (g_env_light.field_0xe92) {
                            spC = 2;
                        }
                        DUSK_EACH_TICK DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(
                            &S_fubuki_ratio, 1.0f, 0.25f, 0.1f, 0.001f);
                    }

                    f32 sp50;
                    if (dComIfGd_getView() != NULL) {
                        sp50 = dComIfGd_getView()->fovy / 45.0f;
                        if (sp50 >= 1.0f) {
                            sp50 = 1.0f;
                        }
                    } else {
                        sp50 = 1.0f;
                    }

#if defined(DUSK_PICA_GAME_DRAW)
                    KyrSnowflakes flakes(snowBoards, snowCull, snowCorners, camera->view.lookat.eye, sp60, spC == 2, sp50, S_fubuki_ratio);
                    const int snowDraw = snowBoardCull && flakes.usable() ? dNativeLogic::config().snowDraw : dNativeLogic::Off;
                    if (snowDraw == dNativeLogic::On) {
                        flakes.draw(sp54);
                        sp54 = 0;
                    }
#endif
                    for (int i = 0; i < sp54; i++) {
#if defined(DUSK_PICA_GAME_DRAW)
                        const KyrSnowflakes::Check check(flakes, i, snowDraw == dNativeLogic::Verify);
#endif
                        for (int j = 0; j < 2; j++) {
                            f32 sp44 = -1.0f;
                            if (g_env_light.mpSnowPacket->mSnowEff[i].mStatus != 0) {
                                f32 var_f30;
                                f32 temp_f29;
                                f32 temp_f31 = 1.5f + (((i & 15) / 15.0f) * cM_ssin(g_Counter.mCounter0));
                                temp_f29 = 0.3f * ((i & 15) / 15.0f);

                                color_reg0.r = (255.0f * temp_f29) + (sp60.r * (1.0f - temp_f29));
                                color_reg0.g = (255.0f * temp_f29) + (sp60.g * (1.0f - temp_f29));
                                color_reg0.b = (255.0f * temp_f29) + (sp60.b * (1.0f - temp_f29));

                                f32 sp40, sp3C;
                                if (j == 0) {
                                    sp7C = snow_packet->mSnowEff[i].mPosition;
                                    DUSK_DESKTOP_ONLY(sp7C = s_snow_pos.read(i, sp7C, 200.0f);)
                                    sp40 = snow_packet->mSnowEff[i].mScale * snow_packet->mSnowEff[i].mScale;
                                    sp3C = (snow_packet->mSnowEff[i].mScale - sp40) + snow_packet->mSnowEff[i].mScale;

                                    color_reg0.a = 180.0f * ((snow_packet->mSnowEff[i].mScale * 0.8f) + temp_f29);
                                } else {
                                    sp7C = snow_packet->mSnowEff[i].mBasePos;
                                    DUSK_DESKTOP_ONLY(sp7C = s_snow_base.read(i, sp7C, 300.0f);)
                                    sp40 = snow_packet->mSnowEff[i].field_0x30 * snow_packet->mSnowEff[i].field_0x30;
                                    sp3C = (snow_packet->mSnowEff[i].field_0x30 - sp40) + snow_packet->mSnowEff[i].field_0x30;

                                    color_reg0.a = S_fubuki_ratio * (220.0f * ((0.8f * (snow_packet->mSnowEff[i].field_0x30)) + temp_f29));
                                }

#if defined(DUSK_TARGET_3DS)
                                if (snowBatch.on ? snowStageMN11 : strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0) {
#else
                                if (strcmp(dComIfGp_getStartStageName(), "D_MN11") == 0) {
#endif
                                    if (dComIfGp_roomControl_getStayNo() == 4) {
                                        if ((sp7C.x > 2079.0f && sp7C.x < 3013.0f && sp7C.y < 864.0f && sp7C.z > -6000.0f && sp7C.z < -4145.0f) ||
                                            sp7C.x < -2960.0f || sp7C.z > -880.0f || sp7C.z < -6000.0f ||
                                            (sp7C.z < -4920.0f && sp7C.y < 864.0f && sp7C.x < -2000.0f))
                                        {
                                            continue;
                                        }
                                    } else if (snow_packet->field_0x6d88 != 0) {
                                        continue;
                                    }
                                }

                                IF_NOT_DUSK(GXSetTevColor(GX_TEVREG0, color_reg0));
                                f32 sp38 = 2.0f * (i / 500.0f) * snow_packet->field_0x6d80;
                                f32 sp68 = sp50 * (camera->view.lookat.eye.abs(sp7C) / 1000.0f);
                                if (sp68 > 1.0f) {
                                    sp68 = 1.0f;
                                }

                                if (g_env_light.field_0xe92 == 0) {
                                    var_f30 = sp68 * (sp3C * (sp6C + (int)(10.0f * ((i & 15) / 15.0f))));
                                } else {
                                    var_f30 = sp68 * (sp3C * (sp6C + (int)(14.0f * ((i & 15) / 15.0f))));
                                }

                                if (KYR_PICA_ELSE(!snowBoardCull, true)) {
                                sp94.x = -var_f30 * sp44;
                                sp94.y = var_f30 - sp38;
                                sp94.z = 0.0f;
                                cMtx_multVec(camMtx, &sp94, &sp88);
                                pos[0].x = sp7C.x + sp88.x;
                                pos[0].y = sp7C.y + sp88.y;
                                pos[0].z = sp7C.z + sp88.z;

                                sp94.x = var_f30 * sp44;
                                sp94.y = var_f30;
                                sp94.z = 0.0f;
                                cMtx_multVec(camMtx, &sp94, &sp88);
                                pos[1].x = sp7C.x + sp88.x;
                                pos[1].y = sp7C.y + sp88.y;
                                pos[1].z = sp7C.z + sp88.z;

                                sp94.x = var_f30 * sp44;
                                sp94.y = -var_f30;
                                sp94.z = 0.0f;
                                cMtx_multVec(camMtx, &sp94, &sp88);
                                pos[2].x = sp7C.x + sp88.x;
                                pos[2].y = sp7C.y + sp88.y;
                                pos[2].z = sp7C.z + sp88.z;

                                sp94.x = -var_f30 * sp44;
                                sp94.y = -var_f30 - sp38;
                                sp94.z = 0.0f;
                                cMtx_multVec(camMtx, &sp94, &sp88);
                                pos[3].x = sp7C.x + sp88.x;
                                pos[3].y = sp7C.y + sp88.y;
                                pos[3].z = sp7C.z + sp88.z;
                                }

                                for (int k = 0; k < spC; k++) {
#if defined(DUSK_PICA_GAME_DRAW)
                                    if (snowBoardCull) {
                                        const cXyz c(sp7C.x + temp_f31 * add_table[k].x, sp7C.y + temp_f31 * add_table[k].y,
                                                     sp7C.z + temp_f31 * add_table[k].z);
                                        if (!snowCull.skipBoard(c, var_f30, sp38, snowCorners)) {
                                            snowBoards.add(c, var_f30, color_reg0, sp38);
                                        }
                                        continue;
                                    }
#endif
#if defined(DUSK_TARGET_3DS)
                                    if (snowCull.skip(pos, temp_f31, add_table[k])) {
                                        continue;
                                    }
#if defined(DUSK_PICA_GAME_DRAW)
                                    if (snowBoards.on) {
                                        snowBoards.add(cXyz(sp7C.x + temp_f31 * add_table[k].x, sp7C.y + temp_f31 * add_table[k].y,
                                                            sp7C.z + temp_f31 * add_table[k].z),
                                                       var_f30, color_reg0, sp38);
                                        continue;
                                    }
#endif
                                    snowBatch.draw(pos, color_reg0, temp_f31, add_table[k]);
#else
                                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                                    GXPosition3f32(pos[0].x + (temp_f31 * add_table[k].x), pos[0].y + (temp_f31 * add_table[k].y), pos[0].z + (temp_f31 * add_table[k].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0, 0);
                                    GXPosition3f32(pos[1].x + (temp_f31 * add_table[k].x), pos[1].y + (temp_f31 * add_table[k].y), pos[1].z + (temp_f31 * add_table[k].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0xFF, 0);
                                    GXPosition3f32(pos[2].x + (temp_f31 * add_table[k].x), pos[2].y + (temp_f31 * add_table[k].y), pos[2].z + (temp_f31 * add_table[k].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0xFF, 0xFF);
                                    GXPosition3f32(pos[3].x + (temp_f31 * add_table[k].x), pos[3].y + (temp_f31 * add_table[k].y), pos[3].z + (temp_f31 * add_table[k].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0, 0xFF);
                                    GXEnd();
#endif
                                }

                                if ((g_env_light.field_0xe90 != 0 && dComIfGp_roomControl_getStayNo() == 0 && sp7C.z < 3000.0f) || dComIfGp_roomControl_getStayNo() == 3 || dComIfGp_roomControl_getStayNo() == 6 || dComIfGp_roomControl_getStayNo() == 9 || dComIfGp_roomControl_getStayNo() == 13) {
                                    color_reg0.a = 255.0f * ((0.4f * snow_packet->mSnowEff[i].field_0x30) + temp_f29);
                                    IF_NOT_DUSK(GXSetTevColor(GX_TEVREG0, color_reg0));

                                    f32 sp34;
                                    f32 sp30;
                                    if (dComIfGp_roomControl_getStayNo() == 0) {
                                        sp30 = -24.0f;
                                    } else if (dComIfGp_roomControl_getStayNo() == 6) {
                                        sp30 = 952.0f;
                                    } else if (dComIfGp_roomControl_getStayNo() == 3) {
                                        sp30 = -24.0f;
                                    } else if (dComIfGp_roomControl_getStayNo() == 9) {
                                        sp30 = -52.0f;
                                    } else if (dComIfGp_roomControl_getStayNo() == 13) {
                                        sp30 = 2.0f;
                                    } else {
                                        sp30 = 0.0f;
                                    }

                                    sp34 = sp7C.y - sp30;
                                    sp34 = sp30 - sp34;

#if defined(DUSK_PICA_GAME_DRAW)
                                    if (snowBoardCull) {
                                        const cXyz c(sp7C.x + temp_f31 * add_table[0].x, sp34 + temp_f31 * add_table[0].y,
                                                     sp7C.z + temp_f31 * add_table[0].z);
                                        if (!snowCull.skipBoard(c, var_f30, sp38, snowCorners)) {
                                            snowBoards.add(c, var_f30, color_reg0, sp38);
                                        }
                                        continue;
                                    }
#endif
                                    sp94.x = -var_f30 * sp44;
                                    sp94.y = var_f30 - sp38;
                                    sp94.z = 0.0f;
                                    cMtx_multVec(camMtx, &sp94, &sp88);
                                    pos[0].x = sp7C.x + sp88.x;
                                    pos[0].y = sp34 + sp88.y;
                                    pos[0].z = sp7C.z + sp88.z;

                                    sp94.x = (var_f30 * sp44);
                                    sp94.y = var_f30;
                                    sp94.z = 0.0f;
                                    cMtx_multVec(camMtx, &sp94, &sp88);
                                    pos[1].x = sp7C.x + sp88.x;
                                    pos[1].y = sp34 + sp88.y;
                                    pos[1].z = sp7C.z + sp88.z;

                                    sp94.x = (var_f30 * sp44);
                                    sp94.y = -var_f30;
                                    sp94.z = 0.0f;
                                    cMtx_multVec(camMtx, &sp94, &sp88);
                                    pos[2].x = sp7C.x + sp88.x;
                                    pos[2].y = sp34 + sp88.y;
                                    pos[2].z = sp7C.z + sp88.z;

                                    sp94.x = (-var_f30 * sp44);
                                    sp94.y = (-var_f30 - sp38);
                                    sp94.z = 0.0f;
                                    cMtx_multVec(camMtx, &sp94, &sp88);
                                    pos[3].x = sp7C.x + sp88.x;
                                    pos[3].y = sp34 + sp88.y;
                                    pos[3].z = sp7C.z + sp88.z;

#if defined(DUSK_TARGET_3DS)
                                    if (!snowCull.skip(pos, temp_f31, add_table[0])) {
#if defined(DUSK_PICA_GAME_DRAW)
                                        if (snowBoards.on) {
                                            snowBoards.add(cXyz(sp7C.x + temp_f31 * add_table[0].x, sp34 + temp_f31 * add_table[0].y,
                                                                sp7C.z + temp_f31 * add_table[0].z),
                                                           var_f30, color_reg0, sp38);
                                        } else
#endif
                                        snowBatch.draw(pos, color_reg0, temp_f31, add_table[0]);
                                    }
#else
                                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                                    int var_r27 = 0;
                                    GXPosition3f32(pos[0].x + (temp_f31 * add_table[var_r27].x), pos[0].y + (temp_f31 * add_table[var_r27].y), pos[0].z + (temp_f31 * add_table[var_r27].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0, 0);
                                    GXPosition3f32(pos[1].x + (temp_f31 * add_table[var_r27].x), pos[1].y + (temp_f31 * add_table[var_r27].y), pos[1].z + (temp_f31 * add_table[var_r27].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0xFF, 0);
                                    GXPosition3f32(pos[2].x + (temp_f31 * add_table[var_r27].x), pos[2].y + (temp_f31 * add_table[var_r27].y), pos[2].z + (temp_f31 * add_table[var_r27].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0xFF, 0xFF);
                                    GXPosition3f32(pos[3].x + (temp_f31 * add_table[var_r27].x), pos[3].y + (temp_f31 * add_table[var_r27].y), pos[3].z + (temp_f31 * add_table[var_r27].z));
                                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                                    GXTexCoord2s16(0, 0xFF);
                                    GXEnd();
#endif
                                }
                            }
                        }
                    }

#if defined(DUSK_TARGET_3DS)
                    // weatherbatch: the last quads, before the next GX call.
                    snowBatch.flush();
#if defined(DUSK_PICA_GAME_DRAW)
                    snowBoards.flush();
#endif
#endif
#if !defined(DUSK_PICA_GAME_DRAW)
                    GXSetClipMode(GX_CLIP_ENABLE);
                    J3DShape::resetVcdVatCache();
#endif
#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
                    // Profiled frame only: quads met, and quads left out
                    // behind the camera or beyond a scissor edge.
                    if (dusk::native::gxSparseVertexProfiling && snowCull.quads != 0) {
                        OSReport("Native snow quads=%lu skipped behind-camera=%lu off-screen=%lu (tests behind=%d lateral=%d)\n",
                                 static_cast<unsigned long>(snowCull.quads), static_cast<unsigned long>(snowCull.behind),
                                 static_cast<unsigned long>(snowCull.outside), int(snowCull.behindTest), int(snowCull.lateral));
                    }
#endif
                }
            }
        }
    }
}

#if defined(DUSK_TARGET_3DS)
#include "../../platforms/3ds/runtime/gx_target_extent.hpp"
#endif

namespace {
// The field always starts at the same angle and height, including on nights
// when only a prefix is drawn. The first 13 stars are the fixed constellations.
struct KyrStarSequence {
    u32 angle, step;
    f32 height;

    Vec next(int index) {
        const f32 radius = 1.0f - (0.004950495f * height);
        const s16 azimuth = s16(angle - 0x8000);
        const Vec offset = {radius * (300.0f * -cM_ssin(azimuth)), 45.0f + height,
                            radius * (300.0f * cM_scos(azimuth))};
        angle += step;
        step += 2250;
        f32 h = height / 200.0f;
        h *= h * h;
        height += 1.0f + (3.0f * h);
        if (height > 200.0f) {
            height = 20.0f * (index / 1200.0f);
        }
        return offset;
    }
};

#if defined(DUSK_TARGET_3DS)
// mDoLib_project's XY projection for the ordinary game viewport. Cache the
// lookup of the matrix and viewport per packet. The moon and mist tests use only XY.
struct KyrScreenProjection {
    const Mtx44& matrix;
    bool standard;
    f32 width, height, left;

    explicit KyrScreenProjection(const view_port_class& port)
        : matrix(*dComIfGd_getProjViewMtx()), standard(port.x_orig == 0 && port.y_orig == 0),
          width(mDoGph_gInf_c::getWidthF()), height(port.height), left(mDoGph_gInf_c::getMinXF()) {}

    void xy(Vec& point, Vec& screen) const {
        if (!standard) {
            mDoLib_project(&point, &screen);
            return;
        }
        standardXy(matrix, width, height, left, point, screen);
    }
    // The standard viewport's projection (also for the mist's particles
    // prepared on core 3, with a copy of the matrix).
    static void standardXy(const Mtx44& matrix, f32 width, f32 height, f32 left, Vec& point, Vec& screen) {
        Vec clip;
        cMtx_multVec(matrix, &point, &clip);
        const f32 w = point.x * matrix[3][0] + point.y * matrix[3][1] +
                      point.z * matrix[3][2] + matrix[3][3];
        // mDoLib_project projects even a point on or behind the eye. This
        // matters when only the reflected triangle is visible.
        const f32 scale = w <= 0.0f ? 500000.0f : 0.5f / w;
        screen.x = (0.5f + clip.x * scale) * width + left;
        screen.y = (0.5f + clip.y * -scale) * height;
    }
};

#endif
#if defined(DUSK_TARGET_3DS) && !defined(DUSK_PICA_GAME_DRAW)
// Only the small procedural stars use this test. The whole triangle must
// miss one homogeneous side of the actual PICA target, even after rounding
// both dot products of the compact, origin-relative vertex path.
struct KyrStarCull {
    const f32 (*view)[4];
    f32 px = 0.0f, py = 0.0f, slack = 0.0f, slackX = 0.0f, slackY = 0.0f;

    void setup(dusk::native::gx::CommandStream& stream, const Vec& eye,
               const cXyz (&corners)[4], f32 twinkle, f32 zoom) {
        if (!stream.idle() || stream.capturing() || stream.nativePendingRun()) {
            return;
        }
        const auto& r = stream.registers();
        const auto& target = dusk::native::gx::currentTargetExtent;
        if (!target.valid() || !r.xfValid[0x1026] || r.xf[0x1026] != GX_PERSPECTIVE) {
            return;
        }
        const unsigned addresses[] = {0x1020, 0x1021, 0x1022, 0x1023, 0x101a, 0x101b, 0x101d, 0x101e};
        f32 v[8];
        for (unsigned i = 0; i < 8; ++i) {
            const unsigned address = addresses[i];
            if (!r.xfValid[address]) {
                return;
            }
            std::memcpy(&v[i], &r.xf[address], sizeof(v[i]));
        }
        // For this viewport PICA's rotation just swaps the two clip tests.
        // Off-centre projections and alternate viewports keep the whole sky.
        if (v[1] != 0 || v[3] != 0 || !(v[0] > 0 && v[0] <= 16 && v[2] > 0 && v[2] <= 16) ||
            2 * v[4] != target.logicalWidth || -2 * v[5] != target.logicalHeight ||
            v[6] != 340.0f + v[4] || v[7] != 340.0f - v[5]) {
            return;
        }
        const f32 maxEye = std::max({std::fabs(eye.x), std::fabs(eye.y), std::fabs(eye.z)});
        if (!(maxEye <= 131072.0f && std::fabs(twinkle) <= 2.0f && zoom >= 0 && zoom <= 1)) {
            return;
        }
        for (unsigned i = 0; i < 3; ++i) {
            const auto& row = view[i];
            const f32 atEye = (row[0] * eye.x + row[1] * eye.y + row[2] * eye.z) + row[3];
            if (!(std::fabs(row[0]) + std::fabs(row[1]) + std::fabs(row[2]) <= 2 &&
                  std::fabs(atEye) <= 1 && std::fabs(corners[i].x - eye.x) <= 0.5f &&
                  std::fabs(corners[i].y - eye.y) <= 0.5f && std::fabs(corners[i].z - eye.z) <= 0.5f)) {
                return;
            }
        }
        // Regular offsets are <=300 per component. The first vertex, which
        // anchors the renderer's 256-unit rebase grid, can be a constellation
        // up to 32,200 units away. Each eye dot's absolute terms sum to at
        // most ~4*max(34,000, |eye|) with or without rebasing. Allow 64
        // float24 ulps at that scale, plus the eye residual and corner reach.
        slack = 8.0f + std::max(34000.0f, maxEye) * (1.0f / 1024.0f);
        px = v[0];
        py = v[2];
        slackX = slack * (1.0f + px);
        slackY = slack * (1.0f + py);
    }

    bool outside(const Vec& p, f32 y) const {
        const auto dot = [&](int row) {
            return view[row][0] * p.x + view[row][1] * y + view[row][2] * p.z;
        };
        const f32 depth = -dot(2);
        return depth < -slack || std::fabs(dot(0)) * px > depth + slackX ||
                                 std::fabs(dot(1)) * py > depth + slackY;
    }
};
#endif
}  // namespace

void dKyr_drawStar(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_star_Packet* star_packet = g_env_light.mpStarPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

    static f32 rot = 0.0f;

    cXyz pos[4];

    Mtx camMtx;
    cXyz spBC;
    cXyz moon_proj;
    cXyz star_proj;

    Vec sp98, sp8C;
    cXyz moon_pos;

    u8 gwolf_howl_stage = false;
    u8 draw_mirrored = false;
    BOOL sp38 = false;

    // Cassiopeia and Orion constellation positions
    static csXyz hokuto_position[] = {
        csXyz(15283, 31005, -17919),
        csXyz(13525, 28369, -22265),
        csXyz(8300, 31884, -20507),
        csXyz(3906, 31005, -23144),
        csXyz(-439, 30127, -17919),
        csXyz(-7421, 31005, 18798),
        csXyz(-10937, 28000, 15000),
        csXyz(-10000, 24902, 18400),
        csXyz(-9400, 22500, 15900),
        csXyz(-9179, 21300, 14300),
        csXyz(-10300, 22000, 21000),
        csXyz(-16000, 25500, 20000),
        csXyz(0, 30000, 19000),
    };

#if TARGET_PC || VERSION == VERSION_GCN_JPN
    IF_DUSK_BLOCK(dusk::version::isRegionJpn())
    if (g_env_light.hide_vrbox) {
        return;
    }
    IF_DUSK_BLOCK_END
#endif

    if (star_packet->mEffectNum != 0) {
        DUSK_DESKTOP_ONLY(GXPushDebugGroup("dKyr_drawStar"));

        if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0 && dComIfG_play_c::getLayerNo(0) == 0) {
            gwolf_howl_stage = true;
        } else if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0 ||
                   ((strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0) && dComIfGp_roomControl_getStayNo() == 0))
        {
            // draw stars on the opposite skybox hemisphere as well for water reflections
            draw_mirrored = true;
        }

        if (strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0 && dKy_daynight_check()) {
            sp38 = true;
        }

        GXColor color_reg0;
        color_reg0.r = 0xDC;
        color_reg0.g = 0xE6;
        color_reg0.b = 0xFF;
        color_reg0.a = 0xFF;

        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            return;
        }

        if (strcmp(dComIfGp_getStartStageName(), "F_SP200") == 0 && dComIfG_play_c::getLayerNo(0) == 0) {
            moon_pos = envlight->moon_pos;
        } else {
            moon_pos = camera->view.lookat.eye + envlight->moon_pos;
            if (sp38) {
                moon_pos.x = 3900.0f + camera->view.lookat.eye.x;
                moon_pos.y = 8052.0f + camera->view.lookat.eye.y;
                moon_pos.z = -9072.0f + camera->view.lookat.eye.z;
            }
        }

        mDoLib_project(&moon_pos, &moon_proj);

#if !defined(DUSK_PICA_GAME_DRAW)
        // Dusk optimization: we use vertex color rather than GX_TEVREG0 to set star color.
        // This allows us to merge all the stars into a single draw.
        GXSetNumChans(1);
        GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, DUSK_IF_ELSE(GX_SRC_VTX, GX_SRC_REG), GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
        GXSetNumTexGens(0);
        GXSetNumTevStages(1);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, DUSK_IF_ELSE(GX_CC_RASC, GX_CC_C0));
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, DUSK_IF_ELSE(GX_CA_RASA, GX_CA_A0));
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetNumIndStages(0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
        IF_DUSK(GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0));
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        IF_DUSK(GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT));

#endif
        Mtx rotMtx;
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);

#if !defined(DUSK_PICA_GAME_DRAW)
        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
        GXSetCurrentMtx(GX_PNMTX0);
#endif

        rot += 0.65f IF_DUSK(* dusk::game_clock::original_frames());
        if (rot > 719.0f) {
            rot = 0.0f;
        }

        spBC.x = camera->view.lookat.eye.x;
        spBC.y = camera->view.lookat.eye.y;
        spBC.z = camera->view.lookat.eye.z;

        f32 sp34 = -1.0f;
        int sp30 = 0;
        f32 var_f30 = 0.0f;

        if (dComIfGd_getView() != NULL) {
            var_f30 = dComIfGd_getView()->fovy / 45.0f;
            if (var_f30 >= 1.0f) {
                var_f30 = 1.0f;
            }
            var_f30 = 1.0f - var_f30;
        }
        f32 temp_f27 = 0.28f * (1.0f - var_f30);

        sp98.x = 0.0f;
        sp98.y = temp_f27;
        sp98.z = 0.0f;
        cMtx_multVec(camMtx, &sp98, &sp8C);
        pos[0].x = spBC.x + sp8C.x;
        pos[0].y = spBC.y + sp8C.y;
        pos[0].z = spBC.z + sp8C.z;

        sp98.x = temp_f27;
        sp98.y = -(0.5f * temp_f27);
        sp98.z = 0.0f;
        cMtx_multVec(camMtx, &sp98, &sp8C);
        pos[1].x = spBC.x + sp8C.x;
        pos[1].y = spBC.y + sp8C.y;
        pos[1].z = spBC.z + sp8C.z;

        sp98.x = -temp_f27;
        sp98.y = -(0.5f * temp_f27);
        sp98.z = 0.0f;
        cMtx_multVec(camMtx, &sp98, &sp8C);
        pos[2].x = spBC.x + sp8C.x;
        pos[2].y = spBC.y + sp8C.y;
        pos[2].z = spBC.z + sp8C.z;

        int weekday = dComIfGs_getDate() % 8;
        if (g_env_light.getDaytime() < 180.0f) {
            weekday = (weekday + 7) % 8;
        }
        f32 moon_threshold = (gwolf_howl_stage ? 180.0f : 80.0f) + (700.0f * (var_f30 * var_f30));
        if (weekday == 4 && !gwolf_howl_stage) {
            moon_threshold = 0.0f;
        }
        moon_proj.z = 0.0f;

#if defined(DUSK_PICA_GAME_DRAW)
        {
            // Native: the vertex colour only, no texture, no fog; the field in
            // blocks of 1,020 corners. A triangle every corner of which lies
            // outside one side of the clip volume is not sent (the GPU would
            // clip it whole); a star the moon hides has alpha 0 (alpha test).
            dnativefx::Effect fx;
            fx.channel(true, true, color_reg0);
            fx.texgens(0);
            fx.stages(1);
            fx.order(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
            fx.add(GX_TEVSTAGE0, true);
            fx.zmode(true, GX_LEQUAL, false);
            fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
            fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            fx.cull(GX_CULL_NONE);
            fx.noFog();
            fx.position(drawMtx);
            fx.program.skyAtInfinity = true;
            static j2dnative::Corner starCorners[1020];
            u32 used = 0;
            constexpr int nativeFieldLimit = 1200;
            static Vec nativeField[nativeFieldLimit - 13];
            static KyrStarSequence nativeTail;
            static int nativeFilled = 13;
            const int count = star_packet->mEffectNum;
            for (; nativeFilled < count && nativeFilled < nativeFieldLimit; ++nativeFilled) {
                nativeField[nativeFilled - 13] = nativeTail.next(nativeFilled);
            }
            KyrStarSequence nativeSequence = nativeTail;
            const Mtx44& clip = *dComIfGd_getProjViewMtx();
            const KyrScreenProjection project(*dComIfGd_getViewport());
            const auto outside = [&](const Vec* v) {
                u32 all = 0x3f;
                for (int c = 0; c < 3; c++) {
                    const f32 x = clip[0][0] * v[c].x + clip[0][1] * v[c].y + clip[0][2] * v[c].z + clip[0][3];
                    const f32 y = clip[1][0] * v[c].x + clip[1][1] * v[c].y + clip[1][2] * v[c].z + clip[1][3];
                    const f32 w = clip[3][0] * v[c].x + clip[3][1] * v[c].y + clip[3][2] * v[c].z + clip[3][3];
                    all &= u32(x > w) | (u32(x < -w) << 1) | (u32(y > w) << 2) | (u32(y < -w) << 3) |
                           (u32(w <= 0.0f) << 4);
                }
                return (all & 0x1f) != 0;
            };
            const auto put = [&](const Vec* v, const GXColor& col) {
                if (outside(v)) {
                    return;
                }
                const u32 rgba = (u32(col.r) << 24) | (u32(col.g) << 16) | (u32(col.b) << 8) | col.a;
                for (int c = 0; c < 3; c++) {
                    starCorners[used++] = {v[c].x, v[c].y, v[c].z, rgba, 0.0f, 0.0f};
                }
                if (used == 1020) {
                    fx.draw(starCorners, used, j2dnative::Primitive::triangles);
                    used = 0;
                }
            };
            for (int i = 0; i < count; i++) {
                f32 size;
                Vec star_pos;
                GXColor col;
                if (i < 13) {
                    star_pos.x = hokuto_position[i].x;
                    star_pos.y = hokuto_position[i].y;
                    star_pos.z = hokuto_position[i].z;
                    size = (i <= 4 ? 540.0f : 400.0f) + star_packet->mEffect[0].field_0x28;
                    size -= var_f30 * (0.5f * size);
                    col.r = 0xA0;
                    col.g = 0x8C;
                    col.b = 0x96;
                    col.a = 0xC3;
                } else {
                    size = 0.8f + (star_packet->mEffect[0].field_0x28 * (0.03125f * (i & 31)));
                    star_pos = i < nativeFieldLimit ? nativeField[i - 13] : nativeSequence.next(i);
                    static const GXColor star_col[] = {
                        {0xFF, 0xBE, 0xC8, 0xA0},
                        {0xC8, 0xFF, 0xBE, 0x78},
                        {0xC8, 0xBE, 0xFF, 0x50},
                        {0xFF, 0xFF, 0xFF, 0xC8},
                    };
                    col = star_col[i & 3];
                    col.a = 70.0f + ((i & 63) * 2);
                }
                Vec center;
                center.x = spBC.x + star_pos.x;
                center.y = spBC.y + star_pos.y;
                center.z = spBC.z + star_pos.z;
                project.xy(center, star_proj);
                star_proj.z = 0.0f;
                if (moon_proj.abs(star_proj) <= moon_threshold) {
                    continue;
                }
                Vec tri[3];
                for (int c = 0; c < 3; c++) {
                    tri[c].x = center.x + (size * (pos[c].x - spBC.x));
                    tri[c].y = center.y + (size * (pos[c].y - spBC.y));
                    tri[c].z = center.z + (size * (pos[c].z - spBC.z));
                }
                put(tri, col);
                if (draw_mirrored) {
                    center.y = spBC.y - star_pos.y;
                    for (int c = 0; c < 3; c++) {
                        tri[c].y = center.y + (size * (pos[c].y - spBC.y));
                    }
                    put(tri, col);
                }
            }
            if (used != 0) {
                fx.draw(starCorners, used, j2dnative::Primitive::triangles);
            }
        }
        return;
#else

        KyrStarSequence sequence = {};
#if TARGET_PC
#if defined(DUSK_TARGET_3DS)
        constexpr int fieldLimit = 1200;
        static Vec field[fieldLimit - 13];
        static KyrStarSequence tail;
        static int filled = 13;
        const int count = star_packet->mEffectNum;
        for (; filled < count && filled < fieldLimit; ++filled) {
            field[filled - 13] = tail.next(filled);
        }
        sequence = tail; // Continue normally if a caller supplies a longer field.
        const int chunkStars = kyrStarPrimitiveVertices / (draw_mirrored ? 6 : 3);
        u8 hemispheres[kyrStarPrimitiveVertices / 3];
        int chunkStart = 0, chunkEnd = 0;
        int starPrimitives = 0;
        unsigned submittedVertices = 0;
        // The corners of the stars go to the GX stream in blocks, the bytes
        // the vertex calls write (XYZ F32, RGBA8): 1,200 stars are 7,200
        // calls otherwise, each a call chain (the night sky of Ordon Spring
        // took 16 ms of a picture, 11 of them here).
        u8 starBytes[16 * 6 * 32];
        unsigned starUsed = 0;
        dusk::native::gx::CommandStream* const starStream = dusk::native::gx::commandStream();
        if (starStream == NULL) {
            OSPanic(__FILE__, __LINE__, "Native star stream unavailable");
        }
        const KyrScreenProjection project(*dComIfGd_getViewport());
        KyrStarCull cull{drawMtx};
        if (count > 13) {
            cull.setup(*starStream, spBC, pos, star_packet->mEffect[0].field_0x28, var_f30);
        }
        const auto starFlush = [&]() {
            // Through the second painter's front thread when it owns the
            // stream (the GXBegin before these bytes was written for it).
            if (starUsed != 0) {
                duskNativeStreamWrite(starBytes, starUsed);
            }
            starUsed = 0;
        };
        const auto starVertex = [&](f32 x, f32 y, f32 z, const GXColor& color) {
            const f32 position[3] = {x, y, z};
            for (int c = 0; c < 3; c++) {
                u32 bits;
                std::memcpy(&bits, &position[c], 4);
                bits = __builtin_bswap32(bits);
                std::memcpy(starBytes + starUsed + 4 * c, &bits, 4);
            }
            starBytes[starUsed + 12] = color.r;
            starBytes[starUsed + 13] = color.g;
            starBytes[starUsed + 14] = color.b;
            starBytes[starUsed + 15] = color.a;
            starUsed += 16;
        };
#else
        GXBegin(GX_TRIANGLES, GX_VTXFMT0, star_packet->mEffectNum * (draw_mirrored ? 6 : 3));
#endif
#endif

        for (int i = 0; i < star_packet->mEffectNum; i++) {
#if TARGET_PC && defined(DUSK_TARGET_3DS)
            if (i == chunkEnd) {
                if (i != 0) {
                    starFlush();
                    GXEnd();
                    // Smaller lists could now merge. Keep the original first
                    // vertex of each list as its compact GPU position origin.
                    duskNativeStreamFinish();
                }
                chunkStart = i;
                chunkEnd = std::min(i + chunkStars, count);
                unsigned vertices = 0;
                for (int n = i; n < chunkEnd; ++n) {
                    bool upper = true, lower = draw_mirrored;
                    if (cull.px != 0 && n >= 13 && n < fieldLimit && n != chunkStart) {
                        const Vec& offset = field[n - 13];
                        upper = !cull.outside(offset, offset.y);
                        lower = lower && !cull.outside(offset, -offset.y);
                    }
                    hemispheres[n - i] = unsigned(upper) | (unsigned(lower) << 1);
                    vertices += 3 * (unsigned(upper) + unsigned(lower));
                }
                GXBegin(GX_TRIANGLES, GX_VTXFMT0, vertices);
                submittedVertices += vertices;
                ++starPrimitives;
            }
            const u8 visible = hemispheres[i - chunkStart];
            if (visible == 0) {
                continue;
            }
#endif
            f32 var_f31;
            Vec star_pos;
            if (i < 13) {
                star_pos.x = hokuto_position[i].x;
                star_pos.y = hokuto_position[i].y;
                star_pos.z = hokuto_position[i].z;

                if (i <= 4) {
                    var_f31 = 540.0f + star_packet->mEffect[0].field_0x28;
                } else {
                    var_f31 = 400.0f + star_packet->mEffect[0].field_0x28;
                }
                var_f31 -= var_f30 * (0.5f * var_f31);

                color_reg0.r = 0xA0;
                color_reg0.g = 0x8C;
                color_reg0.b = 0x96;
                color_reg0.a = 0xC3;
            } else {
                var_f31 = 0.8f + (star_packet->mEffect[0].field_0x28 * (0.03125f * (i & 31)));
#if TARGET_PC && defined(DUSK_TARGET_3DS)
                star_pos = i < fieldLimit ? field[i - 13] : sequence.next(i);
#else
                star_pos = sequence.next(i);
#endif

                static const GXColor star_col[] = {
                    /* red   */ {0xFF, 0xBE, 0xC8, 0xA0},
                    /* green */ {0xC8, 0xFF, 0xBE, 0x78},
                    /* blue  */ {0xC8, 0xBE, 0xFF, 0x50},
                    /* white */ {0xFF, 0xFF, 0xFF, 0xC8},
                };

                color_reg0 = star_col[i & 3];
                color_reg0.a = 70.0f + ((i & 63) * 2);
            }

            IF_NOT_DUSK(GXSetTevColor(GX_TEVREG0, color_reg0));

            Vec sp68;
            Vec sp5C;
            sp68.x = spBC.x + star_pos.x;
            sp68.y = spBC.y + star_pos.y;
            sp68.z = spBC.z + star_pos.z;

#if TARGET_PC && defined(DUSK_TARGET_3DS)
            project.xy(sp68, star_proj);
#else
            mDoLib_project(&sp68, &star_proj);
#endif

            star_proj.z = 0.0f;
            f32 moon_dist_to_star = moon_proj.abs(star_proj);

            // if a star is too close to the moon then avoid drawing
#if TARGET_PC
            // Dusk optimization change: since we submit one large draw, we don't know the count of moon-hidden stars in advance.
            // So, just set those to have zero alpha.
            if (moon_dist_to_star <= moon_threshold) {
                color_reg0.a = 0;
            }

#if defined(DUSK_TARGET_3DS)
            if (starUsed + 16 * 6 > sizeof(starBytes)) {
                starFlush();
            }
            if (visible & 1) {
                for (int corner = 0; corner < 3; corner++) {
                    starVertex(sp68.x + (var_f31 * (pos[corner].x - spBC.x)), sp68.y + (var_f31 * (pos[corner].y - spBC.y)),
                               sp68.z + (var_f31 * (pos[corner].z - spBC.z)), color_reg0);
                }
            }
            if (visible & 2) {
                sp5C.x = spBC.x + star_pos.x;
                sp5C.y = spBC.y - star_pos.y;
                sp5C.z = spBC.z + star_pos.z;
                for (int corner = 0; corner < 3; corner++) {
                    starVertex(sp5C.x + (var_f31 * (pos[corner].x - spBC.x)), sp5C.y + (var_f31 * (pos[corner].y - spBC.y)),
                               sp5C.z + (var_f31 * (pos[corner].z - spBC.z)), color_reg0);
                }
            }
#else
            GXPosition3f32(sp68.x + (var_f31 * (pos[0].x - spBC.x)), sp68.y + (var_f31 * (pos[0].y - spBC.y)), sp68.z + (var_f31 * (pos[0].z - spBC.z)));
            GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);
            GXPosition3f32(sp68.x + (var_f31 * (pos[1].x - spBC.x)), sp68.y + (var_f31 * (pos[1].y - spBC.y)), sp68.z + (var_f31 * (pos[1].z - spBC.z)));
            GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);
            GXPosition3f32(sp68.x + (var_f31 * (pos[2].x - spBC.x)), sp68.y + (var_f31 * (pos[2].y - spBC.y)), sp68.z + (var_f31 * (pos[2].z - spBC.z)));
            GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);

            if (draw_mirrored) {
                sp5C.x = spBC.x + star_pos.x;
                sp5C.y = spBC.y - star_pos.y;
                sp5C.z = spBC.z + star_pos.z;

                GXPosition3f32(sp5C.x + (var_f31 * (pos[0].x - spBC.x)), sp5C.y + (var_f31 * (pos[0].y - spBC.y)), sp5C.z + (var_f31 * (pos[0].z - spBC.z)));
                GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);
                GXPosition3f32(sp5C.x + (var_f31 * (pos[1].x - spBC.x)), sp5C.y + (var_f31 * (pos[1].y - spBC.y)), sp5C.z + (var_f31 * (pos[1].z - spBC.z)));
                GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);
                GXPosition3f32(sp5C.x + (var_f31 * (pos[2].x - spBC.x)), sp5C.y + (var_f31 * (pos[2].y - spBC.y)), sp5C.z + (var_f31 * (pos[2].z - spBC.z)));
                GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a);
            }
#endif
#else
            if (moon_dist_to_star > moon_threshold) {
                GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
                GXPosition3f32(sp68.x + (var_f31 * (pos[0].x - spBC.x)), sp68.y + (var_f31 * (pos[0].y - spBC.y)), sp68.z + (var_f31 * (pos[0].z - spBC.z)));
                GXPosition3f32(sp68.x + (var_f31 * (pos[1].x - spBC.x)), sp68.y + (var_f31 * (pos[1].y - spBC.y)), sp68.z + (var_f31 * (pos[1].z - spBC.z)));
                GXPosition3f32(sp68.x + (var_f31 * (pos[2].x - spBC.x)), sp68.y + (var_f31 * (pos[2].y - spBC.y)), sp68.z + (var_f31 * (pos[2].z - spBC.z)));
                GXEnd();

                if (draw_mirrored) {
                    sp5C.x = spBC.x + star_pos.x;
                    sp5C.y = spBC.y - star_pos.y;
                    sp5C.z = spBC.z + star_pos.z;

                    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
                    GXPosition3f32(sp5C.x + (var_f31 * (pos[0].x - spBC.x)), sp5C.y + (var_f31 * (pos[0].y - spBC.y)), sp5C.z + (var_f31 * (pos[0].z - spBC.z)));
                    GXPosition3f32(sp5C.x + (var_f31 * (pos[1].x - spBC.x)), sp5C.y + (var_f31 * (pos[1].y - spBC.y)), sp5C.z + (var_f31 * (pos[1].z - spBC.z)));
                    GXPosition3f32(sp5C.x + (var_f31 * (pos[2].x - spBC.x)), sp5C.y + (var_f31 * (pos[2].y - spBC.y)), sp5C.z + (var_f31 * (pos[2].z - spBC.z)));
                    GXEnd();
                }
            }
#endif
        }

#if TARGET_PC
#if defined(DUSK_TARGET_3DS)
        starFlush();
#endif
        GXEnd();
        DUSK_DESKTOP_ONLY(GXPopDebugGroup());
#endif
#if TARGET_PC && defined(DUSK_TARGET_3DS)
        // The first split star list, then the profiled frames.
        static bool splitReported = false;
        if ((starPrimitives > 1 && !splitReported) || dusk::native::gxSparseVertexProfiling) {
            splitReported |= starPrimitives > 1;
            OSReport("Native star draw: stars=%d mirrored=%d primitives=%d vertices=%u\n", int(star_packet->mEffectNum),
                     int(draw_mirrored), starPrimitives, submittedVertices);
        }
#endif

        J3DShape::resetVcdVatCache();
#endif
    }
}

void drawCloudShadow(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_cloud_Packet* cloud_packet = g_env_light.mpCloudPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

    static f32 rot = 0.0f;

    Mtx camMtx;
    Mtx rotMtx;
    Mtx sp120;
    Mtx spF0;

    Vec sp74, sp68;
    cXyz sp5C;
    GXColor color_reg0;
#if defined(DUSK_TARGET_3DS)
    // The original never sets its alpha: the stack's leftover byte (0 or 1 in
    // the emulator runs, an invisible 1/255 at most where A0 is read). A defined
    // value keeps the register words the same whatever ran on the stack before.
    color_reg0.a = 0;
#endif
    GXColor color_reg1;
#if defined(DUSK_TARGET_3DS)
    // The original never sets its alpha before the first GXSetTevColor below,
    // whose stage reads only C1's colour: a defined value keeps the register
    // words the same whatever ran on this thread's stack before (garbage that
    // differs with the second painter's thread on or off).
    color_reg1.a = 0;
#endif
    GXColor sp48;
    GXColor sp44;
    GXColor sp40 = {0xFF, 0xFF, 0xFF, 0xFF};
    GXColor sp3C = {0xFF, 0xFF, 0xFF, 0xFF};
    GXColor sp38 = {0xFF, 0xFF, 0xFF, 0xFF};

    f32 var_f29 = 1.0f;

    if (cloud_packet->mCount > 0) {
        DUSK_GX_ONLY(j3dSys.reinitGX());
        
        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            OS_REPORT("\ndrawCloud ikinasi return!!");
            return;
        }

#if defined(DUSK_PICA_GAME_DRAW)
        if (g_env_light.mMoyaMode < 50) {
            // Native sheets: lerp(C1, vertex colour, TEXC), vertex alpha x
            // TEXA, the BG fog (dKy_GxFog_set), no depth test or write.
            dKy_ParticleColor_get_bg(&camera->view.lookat.eye, NULL, &sp48, &sp44, &sp40, &sp3C, 0.0f);
            const f32 temp_f30 = 0.4f;
            color_reg0.r = (sp38.r * temp_f30) + (sp44.r * (1.0f - temp_f30));
            color_reg0.g = (sp38.g * temp_f30) + (sp44.g * (1.0f - temp_f30));
            color_reg0.b = (sp38.b * temp_f30) + (sp44.b * (1.0f - temp_f30));
            color_reg1.r = (0.45f * sp38.r) + (0.55f * sp44.r);
            color_reg1.g = (0.45f * sp38.g) + (0.55f * sp44.g);
            color_reg1.b = (0.45f * sp38.b) + (0.55f * sp44.b);
            dnativefx::Effect fx;
            static dusk::pica::LinearFog cloudFog;
            mDoExt_nativeWorldFog(cloudFog);
            fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
            fx.channel(true, true, color_reg0);
            fx.color(GX_TEVREG1, color_reg1);
            fx.texgens(1);
            fx.stages(1);
            fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE0, true);
            const int mode = g_env_light.mMoyaMode;
            if (mode == 3 || mode == 4 || mode == 6 || mode == 10 || mode == 11) {
                fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
            } else {
                fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            }
            fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            fx.zmode(false, GX_LEQUAL, false);
            fx.cull(GX_CULL_NONE);
            fx.withFog(&cloudFog);
            fx.position(drawMtx);
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            rot -= 0.45f * dusk::game_clock::original_frames();
            if (rot < 0.0f) {
                rot = 719.0f;
            }
            if (mode == 7 || mode == 8 || mode == 10 || mode == 11) {
                var_f29 = g_env_light.field_0xebc;
            }
            KyrNativeQuads sheets(fx);
            static const Vec noOffset = {0.0f, 0.0f, 0.0f};
            for (int i = 0; i < cloud_packet->mCount; i++) {
                const CLOUD_EFF& eff = cloud_packet->mCloudEff[i];
                if (eff.mAlpha <= 0.01f) {
                    continue;
                }
                color_reg0.a = 255.0f * (eff.mAlpha * var_f29);
                sp5C.x = eff.mBasePos.x + eff.mPosition.x;
                sp5C.y = eff.mBasePos.y + eff.mPosition.y;
                sp5C.z = eff.mBasePos.z + eff.mPosition.z;
                const f32 size = eff.mSize;
                static const f32 corner[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
                cXyz pos[4];
                for (int k = 0; k < 4; k++) {
                    sp74.x = corner[k][0] * size;
                    sp74.y = corner[k][1] * size;
                    sp74.z = 0.0f;
                    cMtx_multVec(camMtx, &sp74, &sp68);
                    pos[k].x = sp5C.x + sp68.x;
                    pos[k].y = sp5C.y + sp68.y;
                    pos[k].z = sp5C.z + sp68.z;
                }
                sheets.add(pos, color_reg0, noOffset);
            }
            return;
        }
        {
            // Native moya mode >= 50: the frame snapshot projected from the
            // window camera (TEXMTX0 from the position), times C0 plus C1,
            // its alpha times the cloud image's alpha (A0 per sheet); no fog
            // (reinitGX), no alpha test, no depth.
            color_reg0.r = 0xFF;
            color_reg0.g = 0xFF;
            color_reg0.b = 0x73;
            color_reg1.r = 0x50;
            color_reg1.g = 0x32;
            color_reg1.b = 0;
            color_reg1.a = 0xFF;
            ResTIMG* fb_timg = mDoGph_gInf_c::getFrameBufferTimg();
            dDlst_window_c* window = dComIfGp_getWindow(0);
            camera_process_class* window_cam = dComIfGp_getCamera(window->getCameraID());
            f32 scale = 0.49f;
            C_MTXLightPerspective(sp120, window_cam->view.fovy, window_cam->view.aspect, scale, -scale, 0.5f, 0.5f);
            #if WIDESCREEN_SUPPORT
            mDoGph_gInf_c::setWideZoomLightProjection(sp120);
            #endif
            cMtx_concat(sp120, j3dSys.getViewMtx(), spF0);
            rot += 2.0f * dusk::game_clock::original_frames();
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            dnativefx::Effect fx;
            fx.map(GX_TEXMAP0, fb_timg);
            fx.map(GX_TEXMAP1, (ResTIMG*)tex[0]);
            fx.channel(false, false, color_reg0);
            fx.texgens(2);
            fx.program.generators[0] = {0, 0, spF0};  // GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0
            fx.stages(2);
            fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_C1);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE0, true);
            fx.order(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE1, false);
            fx.color(GX_TEVREG1, color_reg1);
            fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
            fx.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
            fx.zmode(false, GX_LEQUAL, false);
            fx.cull(GX_CULL_NONE);
            fx.position(drawMtx);
            static const f32 corner[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
            for (int i = 0; i < cloud_packet->mCount; i++) {
                const CLOUD_EFF& eff = cloud_packet->mCloudEff[i];
                if (eff.mAlpha <= 0.01f) {
                    continue;
                }
                color_reg0.a = 255.0f * (eff.mAlpha * var_f29);
                fx.color(GX_TEVREG0, color_reg0);
                sp5C.x = eff.mBasePos.x + eff.mPosition.x;
                sp5C.y = eff.mBasePos.y + eff.mPosition.y;
                sp5C.z = eff.mBasePos.z + eff.mPosition.z;
                cXyz pos[4];
                for (int k = 0; k < 4; k++) {
                    sp74.x = corner[k][0] * eff.mSize;
                    sp74.y = corner[k][1] * eff.mSize;
                    sp74.z = 0.0f;
                    cMtx_multVec(camMtx, &sp74, &sp68);
                    pos[k].x = sp5C.x + sp68.x;
                    pos[k].y = sp5C.y + sp68.y;
                    pos[k].z = sp5C.z + sp68.z;
                }
                fx.quad(pos, 0, 0, 0xFF, 0xFF);
            }
            return;
        }
#else
        GXSetClipMode(GX_CLIP_DISABLE);

#if TARGET_PC
        static CachedTexObjs<1> texobj;
        TGXTexObj fb_texobj;
#else
        TGXTexObj texobj, fb_texobj;
#endif
        if (g_env_light.mMoyaMode < 50) {
            dKy_ParticleColor_get_bg(&camera->view.lookat.eye, NULL, &sp48, &sp44, &sp40, &sp3C, 0.0f);
            f32 temp_f30 = 0.4f;
            
            color_reg0.r = (sp38.r * temp_f30) + (sp44.r * (1.0f - temp_f30));
            color_reg0.g = (sp38.g * temp_f30) + (sp44.g * (1.0f - temp_f30));
            color_reg0.b = (sp38.b * temp_f30) + (sp44.b * (1.0f - temp_f30));

            color_reg1.r = (0.45f * sp38.r) + (0.55f * sp44.r);
            color_reg1.g = (0.45f * sp38.g) + (0.55f * sp44.g);
            color_reg1.b = (0.45f * sp38.b) + (0.55f * sp44.b);

#if TARGET_PC
            load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
            dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif
            GXSetNumChans(KYR_3DS_ELSE(1, 0));
            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetTevColor(GX_TEVREG1, color_reg1);
            GXSetNumTexGens(1);
            GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetNumTevStages(1);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, KYR_3DS_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, KYR_3DS_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, KYR_3DS_ELSE(GX_CA_RASA, GX_CA_A0), GX_CA_TEXA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            dKy_GxFog_set();

            if (g_env_light.mMoyaMode == 3 || g_env_light.mMoyaMode == 4 || g_env_light.mMoyaMode == 6 || g_env_light.mMoyaMode == 10 || g_env_light.mMoyaMode == 11) {
                GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_ONE, GX_LO_COPY);
            } else {
                GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            }

            GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
            GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
            GXSetNumIndStages(0);
            dKr_cullVtx_Set(KYR_3DS(true));

            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);
            GXLoadPosMtxImm(drawMtx, GX_PNMTX0);

            rot -= 0.45f IF_DUSK(* dusk::game_clock::original_frames());
            if (rot < 0.0f) {
                rot = 719.0f;
            }

            GXSetCurrentMtx(GX_PNMTX0);
        } else {
            color_reg0.r = 0xFF;
            color_reg0.g = 0xFF;
            color_reg0.b = 0x73;

            color_reg1.r = 0x50;
            color_reg1.g = 0x32;
            color_reg1.b = 0;
            color_reg1.a = 0xFF;

#if TARGET_PC
            load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP1);
#else
            dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[0], GX_TEXMAP1);
#endif

            ResTIMG* fb_timg = mDoGph_gInf_c::getFrameBufferTimg();
            dDlst_window_c* window = dComIfGp_getWindow(0);
            camera_process_class* window_cam = dComIfGp_getCamera(window->getCameraID());
            dKyr_set_btitex_common(&fb_texobj, fb_timg, GX_TEXMAP0);

            f32 scale = 0.49f;
            C_MTXLightPerspective(sp120, window_cam->view.fovy, window_cam->view.aspect, scale, -scale, 0.5f, 0.5f);
            #if WIDESCREEN_SUPPORT
            mDoGph_gInf_c::setWideZoomLightProjection(sp120);
            #endif
            cMtx_concat(sp120, j3dSys.getViewMtx(), spF0);

            rot += 2.0f IF_DUSK(* dusk::game_clock::original_frames());
            MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
            MTXConcat(camMtx, rotMtx, camMtx);

            GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
            GXSetCurrentMtx(GX_PNMTX0);
            GXLoadTexMtxImm(spF0, GX_TEXMTX0, GX_MTX3x4);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
            GXClearVtxDesc();
            GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
            GXSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetTevColor(GX_TEVREG1, color_reg1);
            GXSetNumTexGens(2);
            GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0);
            GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
            GXSetNumTevStages(2);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_C0, GX_CC_C1);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
            GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
            GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
            GXSetZCompLoc(GX_TRUE);
            GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
            GXSetCullMode(GX_CULL_NONE);
            GXSetNumIndStages(0);
        }

        if (g_env_light.mMoyaMode == 7 || g_env_light.mMoyaMode == 8 || g_env_light.mMoyaMode == 10 || g_env_light.mMoyaMode == 11) {
            var_f29 = g_env_light.field_0xebc;
        }

#if defined(DUSK_TARGET_3DS)
        // The one-texture sheets share their blend and fog state. J3DSys
        // selects unlit vertex colour, so each quad can carry its own C0/A0.
        NativeWeatherQuad sheets[sizeof(cloud_packet->mCloudEff) / sizeof(CLOUD_EFF)];
        unsigned sheetCount = 0;
#endif
        for (int i = 0; i < cloud_packet->mCount; i++) {
            cXyz pos[4];
            f32 size = cloud_packet->mCloudEff[i].mSize;

            if (!(cloud_packet->mCloudEff[i].mAlpha <= 0.01f)) {
                color_reg0.a = 255.0f * (cloud_packet->mCloudEff[i].mAlpha * var_f29);
#if defined(DUSK_TARGET_3DS)
                if (g_env_light.mMoyaMode >= 50)
#endif
                {
                    GXSetTevColor(GX_TEVREG0, color_reg0);
                }

                sp5C.x = cloud_packet->mCloudEff[i].mBasePos.x + cloud_packet->mCloudEff[i].mPosition.x;
                sp5C.y = cloud_packet->mCloudEff[i].mBasePos.y + cloud_packet->mCloudEff[i].mPosition.y;
                sp5C.z = cloud_packet->mCloudEff[i].mBasePos.z + cloud_packet->mCloudEff[i].mPosition.z;
                DUSK_DESKTOP_ONLY(sp5C = s_cloud.read(i, sp5C, 300.0f);)

                sp74.x = -size;
                sp74.y = size;
                sp74.z = 0.0f;
                cMtx_multVec(camMtx, &sp74, &sp68);
                pos[0].x = sp5C.x + sp68.x;
                pos[0].y = sp5C.y + sp68.y;
                pos[0].z = sp5C.z + sp68.z;

                sp74.x = size;
                sp74.y = size;
                sp74.z = 0.0f;
                cMtx_multVec(camMtx, &sp74, &sp68);
                pos[1].x = sp5C.x + sp68.x;
                pos[1].y = sp5C.y + sp68.y;
                pos[1].z = sp5C.z + sp68.z;

                sp74.x = size;
                sp74.y = -size;
                sp74.z = 0.0f;
                cMtx_multVec(camMtx, &sp74, &sp68);
                pos[2].x = sp5C.x + sp68.x;
                pos[2].y = sp5C.y + sp68.y;
                pos[2].z = sp5C.z + sp68.z;

                sp74.x = -size;
                sp74.y = -size;
                sp74.z = 0.0f;
                cMtx_multVec(camMtx, &sp74, &sp68);
                pos[3].x = sp5C.x + sp68.x;
                pos[3].y = sp5C.y + sp68.y;
                pos[3].z = sp5C.z + sp68.z;

                if (g_env_light.mMoyaMode < 50) {
#if defined(DUSK_TARGET_3DS)
                    sheets[sheetCount++].set(pos, color_reg0);
#else
                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                    GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                    GXTexCoord2s16(0, 0);
                    GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                    GXTexCoord2s16(0xFF, 0);
                    GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                    GXTexCoord2s16(0, 0xFF);
                    GXEnd();
#endif
                } else {
                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                    GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                    GXTexCoord2s16(0, 0);
                    GXTexCoord2s16(0, 0);
                    GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                    GXTexCoord2s16(0xFF, 0);
                    GXTexCoord2s16(0xFF, 0);
                    GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                    GXTexCoord2s16(0, 0xFF);
                    GXTexCoord2s16(0, 0xFF);
                    GXEnd();
                }
            }
        }

#if defined(DUSK_TARGET_3DS)
        if (g_env_light.mMoyaMode < 50) {
            if (sheetCount) {
                GXBegin(GX_QUADS, GX_VTXFMT0, u16(sheetCount * 4));
                duskNativeStreamWrite(sheets, sheetCount * sizeof(sheets[0]));
                GXEnd();
            }
            GXSetTevColor(GX_TEVREG0, color_reg0);
            GXSetNumChans(0);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
            GXSetVtxDesc(GX_VA_CLR0, GX_NONE);
        }
#endif
        GXSetClipMode(GX_CLIP_ENABLE);
        J3DShape::resetVcdVatCache();
#endif
    }
}

#if defined(DUSK_PICA_GAME_DRAW)
#include "d/d_native_pica_view.h"
#include "../../platforms/3ds/native/sky.hpp"
// Native New 3DS: the clouds of drawVrkumo. The loop of the original asks the stage's name and the
// viewport, and a cloud's direction and colours, again in each of the three layers; and it makes the
// corners of all hundred clouds around the camera, with twelve sines and cosines and up to four
// projections a quad, to find that most of them lie outside the picture. Here what a picture or a
// cloud shares is worked out once, and a quad that can only lie outside is left before that. The
// quads are the original's, bit for bit and in its order.
extern "C" void sincosf(float, float*, float*);  // newlib's: the bits of its sinf and cosf, for one call
namespace {
// What shows lies in a cone around the view's direction. A corner `turn` away from that direction
// about the world's Y axis and at the elevation e has the cosine cos(e) level cos(turn) + sin(e) tilt
// to it, and does not show when that is less than `rim`, the cosine at the picture's corners.
struct KyrCloudCone {
    f32 rim, level, tilt;
    f32 lift;      // of all corners from the sphere around the eye, in its radiuses
    f32 reach[2];  // no corner turned further shows: [0] over the horizon, [1] under it

    void set(f32 i_rim, f32 i_level, f32 i_tilt, f32 i_lift) {
        rim = i_rim * (i_rim > 0.0f ? 1.0f - fabsf(i_lift) : 1.0f + fabsf(i_lift));
        level = i_level;
        tilt = i_tilt;
        lift = i_lift;
        for (int i = 0; i < 2; i++) {
            const f32 most = i == 0 ? tilt : -tilt;
            const f32 cosine = rim - lift * tilt - (most > 0.0f ? most : 0.0f);
            reach[i] = cosine <= 0.0f ? 2.0f * M_PI : cosine >= level ? 0.0f : acosf(cosine / level);
        }
    }
    // Whether a corner may show that is up to `wide` nearer than `turn`.
    bool holds(f32 turn, f32 wide, bool over, bool under) const {
        return (over && turn - wide <= reach[0]) || (under && turn - wide <= reach[1]);
    }
    bool holds(f32 turn, f32 wide, f32 sine, f32 cosine) const {
        const f32 rest = turn > wide ? (turn - wide) * (turn - wide) : 0.0f;
        const f32 most = 1.0f - rest * (0.5f - rest * (1.0f / 24.0f));  // no less than the cosine
        return cosine * level * most + (sine + lift) * tilt >= rim;
    }
};
struct KyrCloudView {
    static constexpr f32 radius = 100000.0f;
    const cXyz eye;
    const Mtx44& m;  // the projection times the view
    const bool cull;
    f32 xSize, xOffset, ySize, yOffset;  // the part of the screen mDoLib_project maps onto
    f32 yaw;
    KyrCloudCone cone, mirrored;  // of the clouds and of those the water mirrors, at -y

    KyrCloudView(const view_class& view, const view_port_class& port, const cXyz& i_eye)
        : eye(i_eye), m(view.projViewMtx), cull(view.fovy > 40.0f) {
        if (port.x_orig != 0.0f) {
            xOffset = (0.5f * ((2.0f * port.x_orig) + port.width)) - (int)(FB_WIDTH / 2);
            xSize = FB_WIDTH;
        } else {
            xOffset = mDoGph_gInf_c::getMinXF();
            xSize = mDoGph_gInf_c::getWidthF();
        }
        if (port.y_orig != 0.0f) {
            yOffset = (0.5f * ((2.0f * port.y_orig) + port.height)) - (int)(FB_HEIGHT / 2);
            ySize = FB_HEIGHT;
        } else {
            yOffset = port.y_orig;
            ySize = port.height;
        }

        // The cone through the corners of the picture and the 100 pixels around it, a little wider
        // for all the rounding. None (-2: all directions) for another projection than the game's or
        // a view that does not stand at the eye.
        const Mtx44& p = view.projMtx;
        bool plain = p[0][1] == 0.0f && p[0][2] == 0.0f && p[0][3] == 0.0f && p[1][0] == 0.0f && p[1][2] == 0.0f &&
                     p[1][3] == 0.0f && p[3][0] == 0.0f && p[3][1] == 0.0f && p[3][2] == -1.0f && p[3][3] == 0.0f;
        for (int i = 0; i < 4; i++) {
            plain = plain && (i == 2 || fabsf(m[i][0] * eye.x + m[i][1] * eye.y + m[i][2] * eye.z + m[i][3]) < 300.0f);
        }
        const f32 x = edge(xSize, xOffset, FB_WIDTH) / p[0][0], y = edge(ySize, yOffset, 458.0f) / p[1][1];
        const f32 rim = plain ? 1.0f / sqrtf(1.0f + x * x + y * y) - 0.02f : -2.0f;
        yaw = atan2f(m[3][0], m[3][2]);
        const f32 level = sqrtf(m[3][0] * m[3][0] + m[3][2] * m[3][2]);
        cone.set(rim, level, m[3][1], 0.0f);
        mirrored.set(rim, level, m[3][1], -2.0f * eye.y / radius);
    }
    // The furthest edge of the picture and the 100 pixels around it, from its middle, in halves of it.
    static f32 edge(f32 size, f32 offset, f32 last) {
        const f32 from = fabsf((-100.0f - offset) / size - 0.5f), to = fabsf((last + 100.0f - offset) / size - 0.5f);
        return 2.0f * (from > to ? from : to);
    }
    f32 turn(f32 azimuth) const {
        const f32 away = fabsf(azimuth - yaw);
        return away > (f32)M_PI ? fabsf(2.0f * (f32)M_PI - away) : away;
    }
    // mDoLib_project, and the limits of drawVrkumo for a corner of a quad that is drawn.
    bool shows(const std::array<f32, 3>& at) const {
        const f32 x = m[0][3] + ((m[0][2] * at[2]) + ((m[0][0] * at[0]) + (m[0][1] * at[1])));
        const f32 y = m[1][3] + ((m[1][2] * at[2]) + ((m[1][0] * at[0]) + (m[1][1] * at[1])));
        const f32 w = (at[0] * m[3][0]) + (at[1] * m[3][1]) + (at[2] * m[3][2]) + m[3][3];
        const f32 scale = w <= 0.0f ? 500000.0f : 0.5f / w;
        const f32 px = ((0.5f + (x * scale)) * xSize) + xOffset;
        const f32 py = ((0.5f + (y * (-scale))) * ySize) + yOffset;
        return px > -100.0f && px < (FB_WIDTH + 100.0f) && py > -100.0f && py < (458.0f + 100.0f);
    }
    bool shows(const std::array<std::array<f32, 3>, 4>& corners) const {
        return !cull || shows(corners[0]) || shows(corners[1]) || shows(corners[2]) || shows(corners[3]);
    }
};
struct KyrCloud {
    f32 alpha, falloff, height, azimuth, elevation;
    f32 up[3], across[3];  // the layers' places beside each other, in sizes of the cloud
    GXColor color;
    int index;
};
}  // namespace

[[gnu::noinline]] static void kyrDrawClouds(int pass, Mtx drawMtx, const cXyz& eye, f32& phase) {
    const dKankyo_vrkumo_Packet& packet = *g_env_light.mpVrkumoPacket;
    const GXColorS10 &top = g_env_light.vrbox_kumo_top_col, &bottom = g_env_light.vrbox_kumo_bottom_col;
    const KyrCloudView view(*dComIfGd_getView(), *dComIfGd_getViewport(), eye);
    const char* const stage = dComIfGp_getStartStageName();
    f32 size = 0.6f, cloudySize = 0.84f;
    if (dKy_darkworld_check()) {
        size = 0.8f;
        cloudySize = 0.8f;
    }
    if (strcmp(stage, "D_MN07A") == 0) {
        cloudySize = 0.65f;
    }
    size += g_env_light.mVrkumoStrength * (cloudySize - size);
    const bool mirrored = strcmp(stage, "F_SP127") == 0 || strcmp(stage, "D_MN07") == 0 || strcmp(stage, "D_MN08") == 0 ||
                          strcmp(stage, "D_MN07A") == 0 ||
                          (strcmp(stage, "F_SP103") == 0 && dComIfGp_roomControl_getStayNo() == 0);

    f32 sizes[16], steps[16];
    const f32 frames = dusk::game_clock::original_frames();
    for (int n = 0; n < 16; n++) {
        const f32 share = n / 16.0f;
        sizes[n] = (1.0f - (share * share * share)) * size;
        steps[n] = 1.5f * share * frames;
    }

    KyrCloud clouds[100];
    int count = 0;
    for (int k = 0; k < 100; k++) {
        const VRKUMO_EFF& effect = packet.mVrkumoEff[k];
        if (effect.mAlpha <= 0.0000000001f) {
            continue;
        }
        KyrCloud& cloud = clouds[count++];
        cloud.index = k;
        cloud.alpha = effect.mAlpha;
        cloud.falloff = effect.mDistFalloff;
        cloud.height = effect.mHeight;
        const cXyz& at = effect.mPosition;
        cloud.azimuth = atan2f(at.x, at.z);
        cloud.elevation = atan2f(at.y, JMAFastSqrt((at.x * at.x) + (at.z * at.z)));
        const f32 low = 0.2f + (0.2f * (k / 100.0f)), high = 0.55f + (0.3f * (k / 100.0f));
        static const s8 places[4][4] = {{1, 2, 2, 1}, {-1, 1, -2, 2}, {2, -1, 1, -2}, {-2, 2, -1, 1}};
        const f32 place[5] = {-high, -low, 0.0f, low, high};
        cloud.up[0] = cloud.across[0] = 0.0f;
        for (int j = 0; j < 2; j++) {
            cloud.up[j + 1] = place[places[k & 3][2 * j] + 2];
            cloud.across[j + 1] = place[places[k & 3][2 * j + 1] + 2];
        }
        const f32 far = 1.0f - effect.mDistFalloff;
        cloud.color.r = (f32)top.r + (far * ((f32)bottom.r - (f32)top.r));
        cloud.color.g = (f32)top.g + (far * ((f32)bottom.g - (f32)top.g));
        cloud.color.b = (f32)top.b + (far * ((f32)bottom.b - (f32)top.b));
        cloud.color.a = 255.0f * effect.mAlpha;
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    dusk::pica::profile::weatherTimes.made += count;
#endif

    for (; pass < 2; pass++) {
        for (int j = 0; j < 3; j++) {
            if (!dusk::pica::sky::begin(j, pass == 0, drawMtx)) {
                dusk::pica::game::leftOut("cloud layer");
                continue;
            }
            for (const KyrCloud *cloud = clouds, *end = clouds + count; cloud != end; cloud++) {
                if (pass == 0 && cloud->alpha < 0.45f) {
                    continue;
                }
                const int turn = (j + cloud->index) & 15;
                const f32 wave = cM_fsin(j + (0.0001f * phase)) * cloud->falloff;
                phase += steps[turn];
                if (cloud->alpha <= 0.000001f) {
                    continue;
                }
                f32 width = sizes[turn] * cloud->falloff;
                width += 0.05f * width * wave;
                const f32 height = width + (width * cloud->height);
                const f32 azimuth = cloud->azimuth + (width * cloud->across[j]);
                const f32 below = cloud->elevation + (width * cloud->up[j]);
                f32 rise = below / 1.9f;
                if (rise > 1.0f) {
                    rise = 1.0f;
                }
                rise *= rise * rise;
                const f32 wideAbove = 0.6f * width * (1.0f + (16.0f * rise));
                const f32 wideBelow = 0.6f * width * (1.0f + (2.0f * rise));
                f32 above = below + 0.9f * height * (1.0f + (-4.0f * rise));
                if (above > 1.21f) {
                    above = 1.21f;
                }

                bool shown = true, mirror = mirrored;
                const bool cull = view.cull && fabsf(below) < 1.57f && above > -1.57f;
                const f32 away = view.turn(azimuth), wide[2] = {fabsf(wideAbove), fabsf(wideBelow)};
                if (cull) {
                    const f32 widest = wide[0] > wide[1] ? wide[0] : wide[1];
                    const bool over = above >= 0.0f || below >= 0.0f, under = above < 0.0f || below < 0.0f;
                    shown = view.cone.holds(away, widest, over, under);
                    mirror = mirror && view.mirrored.holds(away, widest, under, over);
                    if (!shown && !mirror) {
                        continue;
                    }
                }
                f32 sinAbove, cosAbove, sinBelow, cosBelow;
                sincosf(above, &sinAbove, &cosAbove);
                sincosf(below, &sinBelow, &cosBelow);
                if (cull) {
                    shown = shown && (view.cone.holds(away, wide[0], sinAbove, cosAbove) ||
                                      view.cone.holds(away, wide[1], sinBelow, cosBelow));
                    mirror = mirror && (view.mirrored.holds(away, wide[0], -sinAbove, cosAbove) ||
                                        view.mirrored.holds(away, wide[1], -sinBelow, cosBelow));
                    if (!shown && !mirror) {
                        continue;
                    }
                }
                const f32 turns[4] = {azimuth + wideAbove, azimuth - wideAbove, azimuth - wideBelow, azimuth + wideBelow};
                std::array<std::array<f32, 3>, 4> corners;
                for (int i = 0; i < 4; i++) {
                    const f32 up = i < 2 ? sinAbove : sinBelow, out = i < 2 ? cosAbove : cosBelow;
                    f32 sine, cosine;
                    sincosf(turns[i], &sine, &cosine);
                    corners[i] = {(out * sine * view.radius) + view.eye.x, (up * view.radius) + view.eye.y,
                                  (out * cosine * view.radius) + view.eye.z};
                }

                std::array<u8, 4> color = {u8(bottom.r), u8(bottom.g), u8(bottom.b), 1};
                if (pass != 0) {
                    color = {cloud->color.r, cloud->color.g, cloud->color.b, cloud->color.a};
                    if (j != 0) {
                        const f32 shade = j == 1 ? 0.8f : 0.92f;
                        color = {u8(color[0] * shade), u8(color[1] * shade), u8(color[2] * shade), color[3]};
                    }
                }
                if (shown && view.shows(corners) && !dusk::pica::sky::append(corners, color)) {
                    dusk::pica::game::leftOut("cloud quad");
                }
                if (mirror) {
                    for (auto& corner : corners) {
                        corner[1] = -corner[1];
                    }
                    if (view.shows(corners) && !dusk::pica::sky::append(corners, color)) {
                        dusk::pica::game::leftOut("cloud quad");
                    }
                }
            }
            if (!dusk::pica::sky::end()) {
                dusk::pica::game::leftOut("cloud submission");
            }
        }
    }
}
#endif
void drawVrkumo(Mtx drawMtx, GXColor& color, u8** tex) {
    static f32 howa_loop_cnt = 0.0f;
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_vrkumo_Packet* vrkumo_packet = g_env_light.mpVrkumoPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    camera_process_class* camera2 = (camera_process_class*)dComIfGp_getCamera(0);

#if !defined(DUSK_PICA_GAME_DRAW)
    Mtx camMtx;
    Mtx rotMtx;

#if TARGET_PC
    static CachedTexObjs<3> texobj;
#else
    TGXTexObj texobj;
#endif
#endif
    cXyz proj;

    f32 rot;
    f32 spCC;
    int pass = 1;
    f32 spC4 = 0.0f;

#if TARGET_PC || VERSION == VERSION_GCN_JPN
    IF_DUSK_BLOCK(dusk::version::isRegionJpn())
    if (g_env_light.hide_vrbox) {
        return;
    }
    IF_DUSK_BLOCK_END
#endif

    cXyz sp15C;
    cXyz sp150;
    cXyz sp144;
    cXyz sp138;
    cXyz sp12C;
    cXyz sp120;
    cXyz sp114;
    cXyz sp108;
    cXyz spFC;

    f32 spC0;
    f32 spBC;
    f32 spB8;
    f32 spB4;
    f32 spB0;
    f32 spAC;
    f32 spA8;
    f32 spA4;
    f32 spA0;
    f32 sp9C;
    f32 sp98;
    f32 sp94;
    f32 sp90;
    f32 sp8C;

    int sp88;
    int sp84;
    int sp80 = 0;
#if !defined(DUSK_PICA_GAME_DRAW)
    GXColor color_reg1;
#if defined(DUSK_TARGET_3DS)
    // The original never sets its alpha before the first GXSetTevColor below,
    // whose stage reads only C1's colour: a defined value keeps the register
    // words the same whatever ran on this thread's stack before (garbage that
    // differs with the second painter's thread on or off).
    color_reg1.a = 0;
#endif

#endif
    int j, k;

    if (camera2 != NULL) {
        spC4 = camera2->mCamera.TrimHeight();
    }

    if (dComIfGd_getView() != NULL) {
#if !defined(DUSK_PICA_GAME_DRAW)
        MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
#endif
    } else {
        OS_REPORT("\ndrawCloud ikinasi return!!");
        return;
    }

#if !defined(DUSK_PICA_GAME_DRAW)
    rot = cAngle::s2d(fopCamM_GetBank(camera));

#endif
    sp88 = 0;
    spCC = 100000.0f;

    f32 unused;
    f32 y_pos;

    if (dComIfGd_getView() != NULL) {
        f32 sp70 = 0.0f;
        dStage_FileList_dt_c* filelist = NULL;
        if (dComIfGp_roomControl_getStayNo() >= 0) {
            filelist = dComIfGp_roomControl_getStatusRoomDt(dComIfGp_roomControl_getStayNo())->getFileListInfo();
        }

        if (filelist != NULL) {
            sp70 = dStage_FileList_dt_SeaLevel(filelist);
        }

#if DEBUG
        if (g_kankyoHIO.vrbox.field_0x14) {
            sp70 = g_kankyoHIO.vrbox.m_horizonHeight;
        } else {
            g_kankyoHIO.vrbox.m_horizonHeight = sp70;
        }
#endif

        unused = 1.0f - (0.09f * (camera->view.lookat.eye.y - sp70));
    }

    if (g_env_light.daytime > 105.0f && g_env_light.daytime < 240.0f && !dComIfGp_event_runCheck() && sun_packet != NULL && sun_packet->mSunAlpha > 0.0f) {
        mDoLib_project(&sun_packet->mPos[0], &proj);
        if (proj.x > 0.0f && proj.x < FB_WIDTH && proj.y > spC4 && proj.y < (458.0f - spC4)) {
            pass = 0;
        }
    }

#if defined(DUSK_PICA_GAME_DRAW)
    // Queued when the second core takes the pass (sky::drawQueued).
    bool queuedPass = false;
    if (!beginNativeWorldPass(&queuedPass)) {
        dusk::pica::game::leftOut("sky camera");
        return;
    }
    auto submitCloud=[&](const cXyz* pos, bool reflected) {
        std::array<std::array<float,3>,4> corners;
        for (unsigned i=0;i<4;++i)
            corners[i]={pos[i].x,reflected ? -pos[i].y : pos[i].y,pos[i].z};
        if (!dusk::pica::sky::append(corners,{color.r,color.g,color.b,color.a}))
            dusk::pica::game::leftOut("cloud quad");
    };
    if (!kyrFormerWeather()) {
        kyrDrawClouds(pass, drawMtx, camera->view.lookat.eye, howa_loop_cnt);
        pass = 2;
    }
#endif
    for (; pass < 2; pass++) {
#if !defined(DUSK_PICA_GAME_DRAW)
        if (pass == 0) {
            GXSetColorUpdate(GX_DISABLE);
            GXSetClipMode(GX_CLIP_DISABLE);
        } else {
            GXSetClipMode(GX_CLIP_ENABLE);
        }

#endif
        for (j = 0; j < 3; j++) {
            color.r = g_env_light.vrbox_kumo_bottom_col.r;
            color.g = g_env_light.vrbox_kumo_bottom_col.g;
            color.b = g_env_light.vrbox_kumo_bottom_col.b;

#if defined(DUSK_PICA_GAME_DRAW)
            if (!dusk::pica::sky::begin(j,pass==0,drawMtx)) {
                dusk::pica::game::leftOut("cloud layer");
                continue;
            }
#else
            color_reg1.r = 0;
            color_reg1.g = 0;
            color_reg1.b = 0;
#if TARGET_PC
            auto* loaded_texobj = load_cached_tex(texobj, (ResTIMG*)tex[j], GX_TEXMAP0);
#else
            dKyr_set_btitex(&texobj, (ResTIMG*)tex[j]);
#endif

#if defined(DUSK_TARGET_3DS)
            GXSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
#else
            GXSetNumChans(0);
            GXSetTevColor(GX_TEVREG0, color);
#endif
            GXSetTevColor(GX_TEVREG1, color_reg1);
            GXSetNumTexGens(1);
            GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
            GXSetNumTevStages(1);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, KYR_3DS_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, KYR_3DS_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, KYR_3DS_ELSE(GX_CA_RASA, GX_CA_A0), GX_CA_TEXA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetFog(GX_FOG_NONE, 0.0f, 1.0f, 0.1f, 1.0f, color);
            GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);

            if (pass == 0) {
                GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
                GXSetZCompLoc(GX_FALSE);
                GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_ENABLE);
            } else {
                GXSetAlphaCompare(GX_GREATER, 4, GX_AOP_OR, GX_GREATER, 4);
                GXSetZCompLoc(GX_TRUE);
                GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
            }

            GXSetNumIndStages(0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
            KYR_3DS(GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0));
            GXClearVtxDesc();
            GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            KYR_3DS(GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT));

            if (pass == 1 && j == 0) {
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
            }

            GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
            GXSetCurrentMtx(GX_PNMTX0);

#endif
            for (k = 0; k < 100; k++) {
                cXyz pos[4];

                if (!(vrkumo_packet->mVrkumoEff[k].mAlpha <= 0.0000000001f) && (pass != 0 || !(vrkumo_packet->mVrkumoEff[k].mAlpha < 0.45f))) {
                    f32 sp68;
                    f32 sp64;
                    f32 sp60;
                    f32 sp5C;

                    f32 sp58 = ((j + k) & 15) / 16.0f;
                    f32 sp54 = 1.0f - (sp58 * sp58 * sp58);
                    f32 sp50;

#if DEBUG
                    spAC = g_kankyoHIO.navy.cloud_sunny_size;
                    spA8 = g_kankyoHIO.navy.cloud_cloudy_size;
#else
                    spAC = 0.6f;
                    spA8 = 0.84f;
#endif

                    if (dKy_darkworld_check()) {
                        spAC = 0.8f;
                        spA8 = 0.8f;
                    }

                    if (strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0) {
                        spA8 = 0.65f;
                    }

                    spAC += g_env_light.mVrkumoStrength * (spA8 - spAC);
                    sp68 = sp54 * spAC * vrkumo_packet->mVrkumoEff[k].mDistFalloff;

                    sp50 = cM_fsin(j + (0.0001f * howa_loop_cnt));
                    sp50 *= vrkumo_packet->mVrkumoEff[k].mDistFalloff;
                    howa_loop_cnt += 1.5f * sp58 IF_DUSK(* dusk::game_clock::original_frames());

                    sp68 += (0.05f * sp68 * sp50);
                    sp64 = sp68 + (sp68 * vrkumo_packet->mVrkumoEff[k].mHeight);

                    if (pass == 0) {
                        color.a = 1;
                    } else {
                        f32 sp4C = 1.0f - vrkumo_packet->mVrkumoEff[k].mDistFalloff;

                        color.r = (f32)g_env_light.vrbox_kumo_top_col.r + (sp4C * ((f32)g_env_light.vrbox_kumo_bottom_col.r - (f32)g_env_light.vrbox_kumo_top_col.r));
                        color.g = (f32)g_env_light.vrbox_kumo_top_col.g + (sp4C * ((f32)g_env_light.vrbox_kumo_bottom_col.g - (f32)g_env_light.vrbox_kumo_top_col.g));
                        color.b = (f32)g_env_light.vrbox_kumo_top_col.b + (sp4C * ((f32)g_env_light.vrbox_kumo_bottom_col.b - (f32)g_env_light.vrbox_kumo_top_col.b));
                        color.a = 255.0f * vrkumo_packet->mVrkumoEff[k].mAlpha;

                        if (j == 1) {
                            color.r *= 0.8f;
                            color.g *= 0.8f;
                            color.b *= 0.8f;
                        } else if (j == 2) {
                            color.r *= 0.92f;
                            color.g *= 0.92f;
                            color.b *= 0.92f;
                        }
                    }

                    if (!(vrkumo_packet->mVrkumoEff[k].mAlpha <= 0.000001f)) {
#if defined(DUSK_TARGET_3DS)
                        // The layer's texture is already bound (loaded above for this j).
#elif TARGET_PC
                        GXLoadTexObj(loaded_texobj, GX_TEXMAP0);
#else
                        GXLoadTexObj(&texobj, GX_TEXMAP0);
#endif
                        KYR_NOT_3DS(GXSetTevColor(GX_TEVREG0, color));

                        sp60 = sp68 * (0.2f + (0.2f * (k / 100.0f)));
                        sp5C = sp68 * (0.55f + (0.3f * (k / 100.0f)));
                        spFC = vrkumo_packet->mVrkumoEff[k].mPosition;
                        DUSK_DESKTOP_ONLY(spFC = s_vrkumo.read(k, spFC, 1000.0f);)

                        spA4 = 0.0f;
                        spA0 = 0.0f;

                        if (j != 0) {
                            switch (k & 3) {
                            case 0:
                                if (j == 1) {
                                    spA4 = sp60;
                                    spA0 = sp5C;
                                } else if (j == 2) {
                                    spA4 = sp5C;
                                    spA0 = sp60;
                                }
                                break;
                            case 1:
                                if (j == 1) {
                                    spA4 = -sp60;
                                    spA0 = sp60;
                                } else if (j == 2) {
                                    spA4 = -sp5C;
                                    spA0 = sp5C;
                                }
                                break;
                            case 2:
                                if (j == 1) {
                                    spA4 = sp5C;
                                    spA0 = -sp60;
                                } else if (j == 2) {
                                    spA4 = sp60;
                                    spA0 = -sp5C;
                                }
                                break;
                            default:
                                if (j == 1) {
                                    spA4 = -sp5C;
                                    spA0 = sp5C;
                                } else if (j == 2) {
                                    spA4 = -sp60;
                                    spA0 = sp60;
                                }
                                break;
                            }
                        }

                        spC0 = JMAFastSqrt((spFC.x * spFC.x) + (spFC.z * spFC.z));
                        spB0 = atan2f(spFC.x, spFC.z);
                        spB4 = atan2f(spFC.y, spC0);
                        spB0 += spA0;
                        spB4 += spA4;

                        sp94 = spB4 / 1.9f;
                        if (sp94 > 1.0f) {
                            sp94 = 1.0f;
                        }
                        sp94 *= sp94 * sp94;

                        sp98 = 0.6f * sp68 * (1.0f + (16.0f * sp94));
                        sp9C = 0.9f * sp64 * (1.0f + (-4.0f * sp94));
                        sp8C = 0.6f * sp68 * (1.0f + (2.0f * sp94));
                        sp90 = 0.0f;
                        spB8 = spB0 + sp98;
                        spBC = spB4 + sp9C;
                        if (spBC > 1.21f) {
                            spBC = 1.21f;
                        }

                        sp144.x = cosf(spBC) * sinf(spB8);
                        sp144.y = sinf(spBC);
                        sp144.z = cosf(spBC) * cosf(spB8);
                        sp12C = sp144;

                        spB8 = spB0 - sp98;
                        spBC = spB4 + sp9C;
                        if (spBC > 1.21f) {
                            spBC = 1.21f;
                        }

                        sp144.x = cosf(spBC) * sinf(spB8);
                        sp144.y = sinf(spBC);
                        sp144.z = cosf(spBC) * cosf(spB8);
                        sp120 = sp144;

                        spB8 = spB0 - sp8C;
                        spBC = spB4 - sp90;

                        sp144.x = cosf(spBC) * sinf(spB8);
                        sp144.y = sinf(spBC);
                        sp144.z = cosf(spBC) * cosf(spB8);
                        sp114 = sp144;

                        spB8 = spB0 + sp8C;
                        spBC = spB4 - sp90;

                        sp144.x = cosf(spBC) * sinf(spB8);
                        sp144.y = sinf(spBC);
                        sp144.z = cosf(spBC) * cosf(spB8);
                        sp108 = sp144;

                        pos[0].x = sp12C.x * spCC;
                        pos[0].y = sp12C.y * spCC;
                        pos[0].z = sp12C.z * spCC;

                        pos[1].x = sp120.x * spCC;
                        pos[1].y = sp120.y * spCC;
                        pos[1].z = sp120.z * spCC;

                        pos[2].x = sp114.x * spCC;
                        pos[2].y = sp114.y * spCC;
                        pos[2].z = sp114.z * spCC;

                        pos[3].x = sp108.x * spCC;
                        pos[3].y = sp108.y * spCC;
                        pos[3].z = sp108.z * spCC;

                        pos[0] += camera->view.lookat.eye;
                        pos[1] += camera->view.lookat.eye;
                        pos[2] += camera->view.lookat.eye;
                        pos[3] += camera->view.lookat.eye;

                        sp84 = 0;
                        if (dComIfGd_getView()->fovy > 40.0f) {
                            cXyz spF0;

                            f32 x;
                            f32 y;
                            f32 z;
                            for (int sp3C = 0; sp3C < 4; sp3C++) {
                                spF0 = pos[sp3C];
                                x = 100.0f;
                                y = 100.0f;
                                z = 100.0f;
                                mDoLib_project(&spF0, &proj);

                                if (proj.x > -x && proj.x < (FB_WIDTH + x) && proj.y > -y && proj.y < (458.0f + z)) {
                                    break;
                                }

                                if (sp3C == 3) {
                                    sp84 = 1;
                                }
                            }
                        }

                        if (sp84 == 0) {
#if defined(DUSK_PICA_GAME_DRAW)
                            submitCloud(pos,false);
#else
                            GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                            GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                            KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                            GXTexCoord2s16(0, 0);
                            GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                            KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                            GXTexCoord2s16(0xFF, 0);
                            GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                            KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                            GXTexCoord2s16(0xFF, 0xFF);
                            GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                            KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                            GXTexCoord2s16(0, 0xFF);
                            GXEnd();
#endif
                        }

                        if (strcmp(dComIfGp_getStartStageName(), "F_SP127") == 0 ||
                            strcmp(dComIfGp_getStartStageName(), "D_MN07") == 0 ||
                            strcmp(dComIfGp_getStartStageName(), "D_MN08") == 0 ||
                            strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0 ||
                            strcmp(dComIfGp_getStartStageName(), "D_MN07A") == 0 ||
#if DEBUG
                            strcmp(dComIfGp_getStartStageName(), "MIYAGI") == 0 ||
                            strcmp(dComIfGp_getStartStageName(), "T_SASA0") == 0 ||
#endif
                            (strcmp(dComIfGp_getStartStageName(), "F_SP103") == 0 && dComIfGp_roomControl_getStayNo() == 0))
                        {
                            sp84 = 0;
                            if (dComIfGd_getView()->fovy > 40.0f) {
                                cXyz spE4;

                                f32 x;
                                f32 y;
                                f32 z;
                                for (int sp2C = 0; sp2C < 4; sp2C++) {
                                    spE4 = pos[sp2C];
                                    spE4.y = -pos[sp2C].y;

                                    x = 100.0f;
                                    y = 100.0f;
                                    z = 100.0f;
                                    mDoLib_project(&spE4, &proj);

                                    if (proj.x > -x && proj.x < (FB_WIDTH + x) && proj.y > -y && proj.y < (458.0f + z)) {
                                        break;
                                    }

                                    if (sp2C == 3) {
                                        sp84 = 1;
                                    }
                                }
                            }

                            if (sp84 == 0) {
#if defined(DUSK_PICA_GAME_DRAW)
                                submitCloud(pos,true);
#else
                                GXBegin(GX_QUADS, GX_VTXFMT0, 4);

                                y_pos = -pos[0].y;
                                GXPosition3f32(pos[0].x, y_pos, pos[0].z);
                                KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                                GXTexCoord2s16(0, 0);

                                y_pos = -pos[1].y;
                                GXPosition3f32(pos[1].x, y_pos, pos[1].z);
                                KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                                GXTexCoord2s16(0xFF, 0);

                                y_pos = -pos[2].y;
                                GXPosition3f32(pos[2].x, y_pos, pos[2].z);
                                KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                                GXTexCoord2s16(0xFF, 0xFF);

                                y_pos = -pos[3].y;
                                GXPosition3f32(pos[3].x, y_pos, pos[3].z);
                                KYR_3DS(GXColor4u8(color.r, color.g, color.b, color.a));
                                GXTexCoord2s16(0, 0xFF);
                                GXEnd();
#endif
                            }
                        }
                    }
                }
            }

#if defined(DUSK_PICA_GAME_DRAW)
            if (!dusk::pica::sky::end()) dusk::pica::game::leftOut("cloud submission");
#endif
            sp88 = 1;
        }

#if !defined(DUSK_PICA_GAME_DRAW)
        if (pass == 0) {
            GXSetColorUpdate(GX_ENABLE);
        }
#endif
    }

#if defined(DUSK_PICA_GAME_DRAW)
    endNativeWorldPass(queuedPass);
#else
    GXSetClipMode(GX_CLIP_ENABLE);
    dKy_GxFog_set();
    J3DShape::resetVcdVatCache();
#endif
}

void dKyr_thunder_init() {
    g_env_light.mThunderEff.mState = 0;
    g_env_light.mThunderEff.field_0x2 = 0;
}

void dKyr_thunder_move() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    EF_THUNDER* effect = &envlight->mThunderEff;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

    cXyz sp28;
    int sp10 = 0;

    if (memcmp(dComIfGp_getStartStageName(), "R_SP", 4) == 0) {
        sp10 = 1;
        if (strcmp(dComIfGp_getStartStageName(), "R_SP30") == 0 && dComIfGp_roomControl_getStayNo() == 4) {
            sp10 = 2;
        }
    }

    switch (effect->mState) {
    case 0:
        effect->mFlashTimer = 0.0f;
        effect->field_0xc = 0.0f;
        effect->field_0x10 = 0.0f;
        effect->field_0x14 = cM_rndFX(10000.0f);
        effect->field_0x18 = cM_rndFX(10000.0f);

        if (dDemo_c::getMode() != 0) {
            u8 sp8 = 0;
            u32 demo_frame = dDemo_c::getFrame();
            if (g_env_light.mThunderEff.field_0x2 != 0) {
                sp8 = 1;
                g_env_light.mThunderEff.field_0x2 = 0;
            }

            if (sp8 == 1) {
                effect->mLightInfluence.mPosition = camera->view.lookat.eye;
                effect->mLightInfluence.mColor.r = 0;
                effect->mLightInfluence.mColor.g = 0;
                effect->mLightInfluence.mColor.b = 0;
                effect->mLightInfluence.mPow = 90000.0f;
                effect->mLightInfluence.mFluctuation = 1.0f;
                dKy_efplight_set(&effect->mLightInfluence);
                effect->field_0x1c = 0.6f + cM_rndF(0.4f);
                fopKyM_create(fpcNm_KY_THUNDER_e, -1, NULL, NULL, NULL);
                effect->mState++;
            }
        } else if (strcmp(dComIfGp_getStartStageName(), "D_MN09B") == 0 && dComIfGp_event_runCheck()) {
            if (g_env_light.mThunderEff.field_0x2 != 0) {
                g_env_light.mThunderEff.field_0x2 = 0;

                effect->mLightInfluence.mPosition = camera->view.lookat.eye;
                effect->mLightInfluence.mColor.r = 0;
                effect->mLightInfluence.mColor.g = 0;
                effect->mLightInfluence.mColor.b = 0;
                effect->mLightInfluence.mPow = 90000.0f;
                effect->mLightInfluence.mFluctuation = 1.0f;
                dKy_efplight_set(&effect->mLightInfluence);
                effect->field_0x1c = 0.6f + cM_rndF(0.4f);
                fopKyM_create(fpcNm_KY_THUNDER_e, -1, NULL, NULL, NULL);
                effect->mState++;
            }
        } else if (cM_rndF(1.0f) < 0.007f) {
            effect->field_0x1c = 0.6f + cM_rndF(0.4f);
            effect->mState = 11;
            if (cM_rndF(1.0f) < 0.2f) {
                fopKyM_create(fpcNm_KY_THUNDER_e, -1, NULL, NULL, NULL);
            }
        } else if (cM_rndF(1.0f) < 0.005f && g_env_light.mThunderEff.mMode < 10 && sp10 != 1) {
            effect->mLightInfluence.mPosition = camera->view.lookat.eye;
            effect->mLightInfluence.mColor.r = 0;
            effect->mLightInfluence.mColor.g = 0;
            effect->mLightInfluence.mColor.b = 0;
            effect->mLightInfluence.mPow = 90000.0f;
            effect->mLightInfluence.mFluctuation = 1.0f;
            dKy_efplight_set(&effect->mLightInfluence);
            effect->field_0x1c = 0.6f + cM_rndF(0.4f);
            fopKyM_create(fpcNm_KY_THUNDER_e, -1, NULL, NULL, NULL);
            effect->mState++;
        }
        break;
    case 1:
    case 11:
        cLib_addCalc(&effect->mFlashTimer, 1.0f, 0.3f, 0.2f, 0.001f);
        if (effect->mFlashTimer >= effect->field_0x1c) {
            if (effect->mState < 10) {
                mDoAud_mEnvSe_startNearThunderSe();
            }
            effect->mState++;
        }
        break;
    case 2:
    case 12:
        cLib_addCalc(&effect->mFlashTimer, 0.0f, 0.1f, 0.05f, 0.001f);
        if (effect->mFlashTimer <= 0.0f) {
            if (effect->mState < 10) {
                dKy_efplight_cut(&effect->mLightInfluence);
            }

            effect->mState = 0;
            if (g_env_light.mThunderEff.mMode == 0) {
                g_env_light.mThunderEff.mStatus = 0;
            }
        } else if (effect->mFlashTimer <= 0.5f && effect->mFlashTimer > 0.4f && cM_rndF(1.0f) < 0.3f) {
            effect->field_0x1c = 0.6f + cM_rndF(0.4f);
            if (cM_rndF(1.0f) < 0.05f) {
                fopKyM_create(fpcNm_KY_THUNDER_e, -1, NULL, NULL, NULL);
            }
            effect->mState--;
        }
        break;
    }

    if (effect->mState != 0) {
        if (effect->mState < 10) {
            dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &sp28);
            effect->mLightInfluence.mPosition.x = camera->view.lookat.eye.x - (sp28.x * effect->field_0x14);
            effect->mLightInfluence.mPosition.y = camera->view.lookat.eye.y + 2000.0f;
            effect->mLightInfluence.mPosition.z = camera->view.lookat.eye.z - (sp28.z * effect->field_0x18);

            if (sp10 == 2) {
                effect->mLightInfluence.mPosition.x = 195520.0f;
                effect->mLightInfluence.mPosition.y = 4818.0f;
                effect->mLightInfluence.mPosition.z = 1385.0f;
            }

            effect->mLightInfluence.mColor.r = (u8)(effect->mFlashTimer * 75.0f);
            effect->mLightInfluence.mColor.g = (u8)(effect->mFlashTimer * 130.0f);
            effect->mLightInfluence.mColor.b = (u8)(effect->mFlashTimer * 150.0f);

            if (g_env_light.field_0x12d6 == 0) {
                if (sp10 == 0) {
                    dKyr_get_vectle_calc(&camera->view.lookat.eye, &camera->view.lookat.center, &sp28);

                    f32 temp_f31;
                    if (sp28.y < 0.2f) {
                        if (sp28.y > 0.0f) {
                            temp_f31 = 1.0f - (sp28.y / 0.2f);
                        } else {
                            temp_f31 = 0.0f;
                        }
                    } else {
                        temp_f31 = 1.0f;
                    }
                    temp_f31 = 0.75f;

                    f32 temp_f29 = 0.25f * (1.0f - temp_f31);
                    f32 temp_f30 = effect->mFlashTimer * effect->mFlashTimer * effect->mFlashTimer;

                    s16 sp60;
                    s16 sp58;
                    s16 sp50;
                    if (sp10 == 0) {
                        sp60 = -64.0f * temp_f31;
                        sp58 = -64.0f * temp_f31;
                        sp50 = -64.0f * temp_f31;
                        dKy_actor_addcol_amb_set(sp60, sp58, sp50, temp_f30);
                    }

                    sp60 = -64.0f * temp_f31;
                    sp58 = -64.0f * temp_f31;
                    sp50 = -64.0f * temp_f31;
                    dKy_bg_addcol_amb_set(sp60, sp58, sp50, temp_f30);

                    
                    s16 sp48 = -64.0f * temp_f31;
                    s16 sp40 = -64.0f * temp_f31;
                    s16 sp38 = -64.0f * temp_f31;
                    dKy_bg1_addcol_amb_set(sp48, sp40, sp38, 0.4f * temp_f30);
                }

                dKy_vrbox_addcol_sky0_set(75, 130, 150, 0.6f * effect->mFlashTimer);
                dKy_vrbox_addcol_kasumi_set(75, 130, 150, 0.5f * effect->mFlashTimer);

                if (1.0f == g_env_light.field_0x1210) {
                    dKy_addcol_fog_set(75, 130, 150, 0.4f * effect->mFlashTimer);
                }
            }
        } else {
            dKy_vrbox_addcol_sky0_set(75, 130, 150, 0.15f * effect->mFlashTimer);
            dKy_vrbox_addcol_kasumi_set(75, 130, 150, 0.35f * effect->mFlashTimer);

            if (1.0f == g_env_light.field_0x1210) {
                dKy_addcol_fog_set(75, 130, 150, 0.12f * effect->mFlashTimer);
            }
        }
    }
}

void dKyr_shstar_init() {}

void dKyr_shstar_move() {}

void dKyr_odour_init() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_odour_Packet* odour_packet = envlight->mOdourData.mpOdourPacket;

    for (int i = 0; i < 2000; i++) {
        odour_packet->mOdourEff[i].mStatus = 0;
        odour_packet->mOdourEff[i].field_0x28 = 0.0f;
        odour_packet->mOdourEff[i].field_0x2c = 0.0f;
        odour_packet->mOdourEff[i].field_0x24 = 0.0f;
    }
}

void dKyr_odour_move() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKy_Odour_Data* pOdourData = &envlight->mOdourData;
    dKankyo_odour_Packet* odour_packet = pOdourData->mpOdourPacket;
    
    Mtx camMtx;
    cXyz sp20(0.0f, 1.0f, 0.0f);
    cXyz sp14;

    if (dComIfGd_getView() != NULL) {
        MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
    } else {
        return;
    }

    odour_packet->field_0x17724 -= ((int)cM_rndF(150.0f) + 430);
    odour_packet->field_0x17726 -= ((int)cM_rndF(50.0f) + 200);

    for (int i = 0; i < 2000; i++) {
        EF_ODOUR_EFF* effect = &odour_packet->mOdourEff[i];
        switch (effect->mStatus) {
        case 0:
            break;
        case 1:
        case 11:
            if (cM_rndF(1.0f) < 0.1f) {
                effect->field_0x24 = 0.0f;
                effect->mStatus++;
            }
            break;
        case 2:
        case 12:
        case 3:
        case 13:
            f32 temp_f29 = odour_packet->field_0x17714.abs(effect->mBasePos);
            f32 temp_f31 = temp_f29 / 4000.0f;
            if (temp_f31 < 0.0f) {
                temp_f31 = 0.0f;
            } else if (temp_f31 > 1.0f) {
                temp_f31 = 1.0f;
            }
            temp_f31 = 0.3f;

            f32 temp_f30 = cM_scos(odour_packet->field_0x17724 + 38 * (s16)temp_f29);
            effect->mPosition.x = 60.0f * (temp_f30 * temp_f31);
            effect->mPosition.z = 60.0f * (temp_f30 * temp_f31);

            if (effect->mStatus < 10) {
                temp_f30 = cM_scos(odour_packet->field_0x17724 + ((s16)temp_f29 * 160));
                effect->mPosition.y = 90.0f * ((0.8f + temp_f30) * temp_f31);
                temp_f30 = cM_ssin(odour_packet->field_0x17726 + ((s16)temp_f29 * 45));
                effect->mPosition.y += 110.0f * ((0.8f + temp_f30) * temp_f31);
            } else {
                temp_f30 = cM_scos((int)(78.0f * temp_f29) + (int)(f32)odour_packet->field_0x17724);

                effect->mPosition.y = 0.0f;
                effect->mPosition.x = 150.0f * (temp_f30 * temp_f31);
                effect->mPosition.z = 140.0f * (temp_f30 * temp_f31);

                temp_f30 = cM_ssin(((s16)temp_f29 * 45) + (int)(f32)odour_packet->field_0x17726);
                effect->mPosition.x += 100.0f * (temp_f30 * temp_f31);
                effect->mPosition.z += 100.0f * (temp_f30 * temp_f31);
            }

            mDoMtx_stack_c::transS(0.0f, 0.0f, 0.0f);
            mDoMtx_stack_c::ZXYrotM(effect->mRotX, effect->mRotY, 0);
            mDoMtx_stack_c::multVec(&sp20, &sp14);

            effect->mBasePos.x += sp14.x * effect->field_0x20;
            effect->mBasePos.y += sp14.y * effect->field_0x20;
            effect->mBasePos.z += sp14.z * effect->field_0x20;

            if (effect->mStatus == 2 || effect->mStatus == 12) {
                cLib_addCalc(&effect->field_0x24, 1.0f, 0.1f, 0.2f, 0.001f);
                if (effect->field_0x24 >= 1.0f) {
                    effect->mStatus++;
                }
            } else if (effect->mStatus == 3 || effect->mStatus == 13) {
                cLib_addCalc(&effect->field_0x24, 0.0f, 0.1f, 0.06f, 0.001f);
                if (effect->field_0x24 <= 0.1f) {
                    effect->field_0x24 = 0.0f;
                    effect->mStatus = 0;
                }
            }
        }
    }
}

void dKyr_odour_draw(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_odour_Packet* odour_packet = envlight->mOdourData.mpOdourPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

    static f32 rot = 0.0f;

    Mtx camMtx;
    Mtx rotMtx;
    Mtx sp120;
    Mtx spF0;
    cXyz sp70;

    DUSK_GX_ONLY(j3dSys.reinitGX());

    if (dComIfGd_getView() != NULL) {
        MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
    } else {
        OS_REPORT("\nodour_draw return!!");
        return;
    }

    if (envlight->senses_effect_strength <= 0.0f || envlight->now_senses_effect != 1) {
        return;
    }

    DUSK_GX_ONLY(GXSetClipMode(GX_CLIP_DISABLE));

    GXColor color_reg0;
    GXColor color_reg1;

    #if AVOID_UB
    color_reg0 = {};
    color_reg1 = {};
    #endif

    switch (dComIfGs_getCollectSmell()) {
    case dItemNo_SMELL_YELIA_POUCH_e:
        color_reg0.r = 0xFF;
        color_reg0.g = 0xFF;
        color_reg0.b = 0xFF;

        color_reg1.r = 0xFF;
        color_reg1.g = 0x78;
        color_reg1.b = 0xA8;
        color_reg1.a = 0xFF;
        break;
    case dItemNo_SMELL_FISH_e:
        color_reg0.r = 0xFF;
        color_reg0.g = 0xA1;
        color_reg0.b = 0x3B;

        color_reg1.r = 0xD6;
        color_reg1.g = 0x60;
        color_reg1.b = 0x32;
        color_reg1.a = 0xFF;
        break;
    case dItemNo_SMELL_CHILDREN_e:
        color_reg0.r = 0xFF;
        color_reg0.g = 0xDB;
        color_reg0.b = 0xFF;

        color_reg1.r = 0xE4;
        color_reg1.g = 0xAC;
        color_reg1.b = 0x52;
        color_reg1.a = 0xFF;
        break;
    case dItemNo_SMELL_MEDICINE_e:
        color_reg0.r = 0xD5;
        color_reg0.g = 0xCE;
        color_reg0.b = 0xA7;

        color_reg1.r = 0x55;
        color_reg1.g = 0x78;
        color_reg1.b = 0x27;
        color_reg1.a = 0xFF;
        break;
    case dItemNo_SMELL_POH_e:
        color_reg0.r = 0xFF;
        color_reg0.g = 0xC8;
        color_reg0.b = 0xFF;

        color_reg1.r = 0x44;
        color_reg1.g = 0x1A;
        color_reg1.b = 0x6B;
        color_reg1.a = 0xFF;
        break;
    }

#if defined(DUSK_PICA_GAME_DRAW)
    {
        // Native: the frame snapshot projected from the window camera
        // (TEXMTX0 from the position) times the vertex colour plus C1, its
        // alpha times the scent image's alpha and the vertex alpha; no fog
        // (reinitGX), no alpha test, depth test without update.
        ResTIMG* fb_timg = mDoGph_gInf_c::getFrameBufferTimg();
        dDlst_window_c* window = dComIfGp_getWindow(0);
        camera_process_class* window_cam = dComIfGp_getCamera(window->getCameraID());
        f32 scale = 0.49f;
        C_MTXLightPerspective(sp120, window_cam->view.fovy, window_cam->view.aspect, scale, -scale, 0.5f, 0.5f);
        cMtx_concat(sp120, j3dSys.getViewMtx(), spF0);
        rot += 2.0f * dusk::game_clock::original_frames();
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);
        dnativefx::Effect fx;
        fx.map(GX_TEXMAP0, fb_timg);
        fx.map(GX_TEXMAP1, (ResTIMG*)tex[0]);
        fx.channel(true, true, color_reg0);
        fx.color(GX_TEVREG1, color_reg1);
        fx.texgens(2);
        fx.program.generators[0] = {0, 0, spF0};  // GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0
        fx.stages(2);
        fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        fx.colorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_RASC, GX_CC_C1);
        fx.alphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        fx.add(GX_TEVSTAGE0, true);
        fx.order(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
        fx.colorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
        fx.alphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
        fx.add(GX_TEVSTAGE1, false);
        fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
        fx.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
        fx.zmode(true, GX_LEQUAL, false);
        fx.cull(GX_CULL_NONE);
        fx.position(drawMtx);
        KyrNativeQuads quads(fx);
        static const Vec noOffset = {0.0f, 0.0f, 0.0f};
        static const f32 corner[4][2] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
        for (int i = 0; i < 2000; i++) {
            EF_ODOUR_EFF* effect = &odour_packet->mOdourEff[i];
            if (effect->mStatus == 0 || effect->mStatus == 1 || effect->mStatus == 11) {
                continue;
            }
            const f32 size = effect->field_0x2c;
            const cXyz sp4C = effect->mBasePos + effect->mPosition;
            f32 var_f31 = camera->view.lookat.eye.abs(sp4C);
            if (var_f31 < 250.0f) {
                if (var_f31 < 150.0f) {
                    var_f31 = 0.0f;
                } else {
                    var_f31 = (var_f31 - 150.0f) / 150.0f;
                    if (var_f31 < 0.0f) {
                        var_f31 = 0.0f;
                    } else if (var_f31 > 1.0f) {
                        var_f31 = 1.0f;
                    }
                }
            } else {
                var_f31 = 1.0f;
            }
            const f32 temp_f29 = var_f31 * (effect->field_0x28 * (effect->field_0x24 * (envlight->senses_effect_strength * envlight->senses_effect_strength * envlight->senses_effect_strength)));
            if (temp_f29 <= 0.000001f) {
                continue;
            }
            color_reg0.a = 255.0f * temp_f29;
            cXyz pos[4];
            for (int k = 0; k < 4; k++) {
                Vec sp64 = {corner[k][0] * size, corner[k][1] * size, 0.0f}, sp58;
                cMtx_multVec(camMtx, &sp64, &sp58);
                pos[k].x = sp4C.x + sp58.x;
                pos[k].y = sp4C.y + sp58.y;
                pos[k].z = sp4C.z + sp58.z;
            }
            quads.add(pos, color_reg0, noOffset);
        }
    }
#else
#if TARGET_PC
    static CachedTexObjs<1> texobj;
    TGXTexObj fb_texobj;
    load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP1);
#else
    TGXTexObj texobj, fb_texobj;
    dKyr_set_btitex_common(&texobj, (ResTIMG*)tex[0], GX_TEXMAP1);
#endif

    ResTIMG* fb_timg = mDoGph_gInf_c::getFrameBufferTimg();
    dDlst_window_c* window = dComIfGp_getWindow(0);
    camera_process_class* window_cam = dComIfGp_getCamera(window->getCameraID());
    dKyr_set_btitex_common(&fb_texobj, fb_timg, GX_TEXMAP0);

    f32 scale = 0.49f;
    C_MTXLightPerspective(sp120, window_cam->view.fovy, window_cam->view.aspect, scale, -scale, 0.5f, 0.5f);
    cMtx_concat(sp120, j3dSys.getViewMtx(), spF0);

    rot += 2.0f IF_DUSK(* dusk::game_clock::original_frames());
    MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
    MTXConcat(camMtx, rotMtx, camMtx);

    // Dusklight opt: enable draw call merging
    // by using vertex color instead of GX_TEVREG0

    GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXLoadTexMtxImm(spF0, GX_TEXMTX0, GX_MTX3x4);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
    IF_DUSK(GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0));
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
    IF_DUSK(GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT));
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, GX_DISABLE, GX_SRC_REG, DUSK_IF_ELSE(GX_SRC_VTX, GX_SRC_REG), GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetTevColor(GX_TEVREG0, color_reg0);
    GXSetTevColor(GX_TEVREG1, color_reg1);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, DUSK_IF_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_C1);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_TEXA, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_CPREV, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, DUSK_IF_ELSE(GX_CA_RASA, GX_CA_A0), GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetZCompLoc(GX_TRUE);
    GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_DISABLE);
    GXSetNumIndStages(0);

    for (int i = 0; i < 2000; i++) {
        EF_ODOUR_EFF* effect = &odour_packet->mOdourEff[i];
        camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
        cXyz pos[4];
        Vec sp64, sp58;
        cXyz sp4C;

        f32 size = effect->field_0x2c;
        if (effect->mStatus != 0 && effect->mStatus != 1 && effect->mStatus != 11) {
            sp4C = effect->mBasePos + effect->mPosition;

            f32 var_f31 = camera->view.lookat.eye.abs(sp4C);
            if (var_f31 < 250.0f) {
                if (var_f31 < 150.0f) {
                    var_f31 = 0.0f;
                } else {
                    var_f31 = (var_f31 - 150.0f) / 150.0f;
                    if (var_f31 < 0.0f) {
                        var_f31 = 0.0f;
                    } else if (var_f31 > 1.0f) {
                        var_f31 = 1.0f;
                    }
                }
            } else {
                var_f31 = 1.0f;
            }

            f32 temp_f29 = var_f31 * (effect->field_0x28 * (effect->field_0x24 * (envlight->senses_effect_strength * envlight->senses_effect_strength * envlight->senses_effect_strength)));

            if (effect->mStatus != 0) {
                if (!(temp_f29 <= 0.000001f)) {
                    color_reg0.a = 255.0f * temp_f29;
                    IF_NOT_DUSK(GXSetTevColor(GX_TEVREG0, color_reg0));

                    sp70 = sp4C;

                    sp64.x = -size;
                    sp64.y = size;
                    sp64.z = 0.0f;
                    cMtx_multVec(camMtx, &sp64, &sp58);
                    pos[0].x = sp70.x + sp58.x;
                    pos[0].y = sp70.y + sp58.y;
                    pos[0].z = sp70.z + sp58.z;

                    sp64.x = size;
                    sp64.y = size;
                    sp64.z = 0.0f;
                    cMtx_multVec(camMtx, &sp64, &sp58);
                    pos[1].x = sp70.x + sp58.x;
                    pos[1].y = sp70.y + sp58.y;
                    pos[1].z = sp70.z + sp58.z;

                    sp64.x = size;
                    sp64.y = -size;
                    sp64.z = 0.0f;
                    cMtx_multVec(camMtx, &sp64, &sp58);
                    pos[2].x = sp70.x + sp58.x;
                    pos[2].y = sp70.y + sp58.y;
                    pos[2].z = sp70.z + sp58.z;

                    sp64.x = -size;
                    sp64.y = -size;
                    sp64.z = 0.0f;
                    cMtx_multVec(camMtx, &sp64, &sp58);
                    pos[3].x = sp70.x + sp58.x;
                    pos[3].y = sp70.y + sp58.y;
                    pos[3].z = sp70.z + sp58.z;

                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                    GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                    GXTexCoord2s16(0, 0);
                    GXTexCoord2s16(0, 0);
                    GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                    GXTexCoord2s16(0xFF, 0);
                    GXTexCoord2s16(0xFF, 0);
                    GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                    IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                    GXTexCoord2s16(0, 0xFF);
                    GXTexCoord2s16(0, 0xFF);
                    GXEnd();
                }
            }
        }
    }

    GXSetClipMode(GX_CLIP_ENABLE);
    J3DShape::resetVcdVatCache();
#endif
}

void dKyr_mud_init() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    envlight->mpMudPacket->mpMoyaRes = (u8*)dComIfG_getObjectRes("Always", 0x53);

    for (int i = 0; i < 100; i++) {
        envlight->mpMudPacket->mEffect[i].mStatus = 0;
    }

    envlight->mpMudPacket->mEffectNum = 0;

    if (!dComIfGs_isStageBossEnemy()) {
        envlight->mpMudPacket->field_0x1c3c = 1.0f;
    } else {
        envlight->mpMudPacket->field_0x1c3c = 0.0f;
    }
}

void dKyr_mud_move() {
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_mud_Packet* mud_packet = g_env_light.mpMudPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    fopAc_ac_c* player = dComIfGp_getPlayer(0);

    cXyz spA4;
    cXyz sp98;
    cXyz sp8C;
    cXyz sp80;
    cXyz wind_vecpow = dKyw_get_wind_vecpow();
    cXyz sp68;
    cXyz sp5C;

    dBgS_GndChk gndchk;
    f32 sp34 = 800.0f;
    f32 temp_f31 = 700.0f;
    f32 sp30 = 0.0f;
    f32 sp2C = 0.0f;

    if (g_env_light.field_0x1048 != 0 || (g_env_light.field_0x1048 == 0 && mud_packet->field_0x1c3c <= 0.0f)) {
        mud_packet->mEffectNum = (s16)g_env_light.field_0x1048;
    }

    if (g_env_light.field_0x1048 != 0) {
        if (strcmp(dComIfGp_getStartStageName(), "D_MN05A") == 0 && g_env_light.wether_pat1 == 6) {
            dComIfGs_PolyDamageOff_Set(1);
            cLib_addCalc(&mud_packet->field_0x1c3c, 0.0f, 0.1f, 0.001f, 0.000001f);
        } else {
            cLib_addCalc(&mud_packet->field_0x1c3c, 1.0f, 0.2f, 0.05f, 0.01f);
        }
    } else {
        cLib_addCalc(&mud_packet->field_0x1c3c, 0.0f, 0.2f, 0.05f, 0.01f);
    }

    if (mud_packet->mEffectNum == 0) {
        return;
    }

    dKy_set_eyevect_calc2(camera, &spA4, sp34, sp30);
    f32 sp3C = dKyw_get_wind_pow();
    f32 sp38 = -99999.898f;

    u8 sp8;
    for (int i = mud_packet->mEffectNum - 1; i >= 0; i--) {
        sp8 = 0;

        switch (mud_packet->mEffect[i].mStatus) {
        case 0:
            mud_packet->mEffect[i].field_0x34 = 2.5f * (0.5f + cM_rndF(0.5f));
            mud_packet->mEffect[i].field_0x40 = 0;
            mud_packet->mEffect[i].field_0x42 = cM_rndFX(65536.0f);
            mud_packet->mEffect[i].mBasePos.x = spA4.x;
            mud_packet->mEffect[i].mBasePos.y = 0.0f;
            mud_packet->mEffect[i].mBasePos.z = spA4.z;
            mud_packet->mEffect[i].mPosition.x = cM_rndFX(temp_f31);
            mud_packet->mEffect[i].mPosition.y = 0.0f;
            mud_packet->mEffect[i].mPosition.z = cM_rndFX(temp_f31);
            mud_packet->mEffect[i].field_0x38 = 0.0f;
            mud_packet->mEffect[i].field_0x3c = 0.0f;
            mud_packet->mEffect[i].field_0x28 = cM_rndF(360.0f);
            mud_packet->mEffect[i].field_0x2c = cM_rndF(360.0f);
            mud_packet->mEffect[i].field_0x30 = cM_rndF(360.0f);

            mud_packet->mEffect[i].mStatus++;
            break;
        case 1:
        case 2:
        case 3:
            if (mud_packet->mEffect[i].mStatus == 1) {
                f32 sp24 = 4.0f;
                f32 sp28 = cM_fsin(mud_packet->mEffect[i].field_0x28);

                mud_packet->mEffect[i].mPosition.x += sp28 * mud_packet->mEffect[i].field_0x34;
                mud_packet->mEffect[i].mPosition.z += mud_packet->mEffect[i].field_0x34 * cM_fsin(mud_packet->mEffect[i].field_0x30);
                mud_packet->mEffect[i].field_0x28 += 0.03f;
                mud_packet->mEffect[i].field_0x2c += 0.02f;
                mud_packet->mEffect[i].field_0x30 += 0.01f;
            }

            cXyz sp50;
            sp68.x = mud_packet->mEffect[i].mBasePos.x + mud_packet->mEffect[i].mPosition.x;
            sp68.y = 0.0f;
            sp68.z = mud_packet->mEffect[i].mBasePos.z + mud_packet->mEffect[i].mPosition.z;

            sp50 = spA4;
            sp50.y = sp68.y;

            f32 sp20 = sp68.abs(sp50);
            if (sp20 > temp_f31) {
                sp8 = 1;
                if (mud_packet->mEffect[i].field_0x38 < 0.01f) {
                    mud_packet->mEffect[i].mBasePos = sp50;

                    if (sp68.abs(sp50) > temp_f31 + (0.1f * temp_f31)) {
                        mud_packet->mEffect[i].mPosition.x = cM_rndFX(temp_f31);
                        mud_packet->mEffect[i].mPosition.y = 0.0f;
                        mud_packet->mEffect[i].mPosition.z = cM_rndFX(temp_f31);
                    } else {
                        get_vectle_calc(&sp68, &sp50, &sp5C);
                        sp5C.x += cM_rndFX(0.2f);
                        sp5C.y = 0.0f;
                        sp5C.z += cM_rndFX(0.2f);

                        mud_packet->mEffect[i].mPosition.x = sp5C.x * temp_f31;
                        mud_packet->mEffect[i].mPosition.y = 0.0f;
                        mud_packet->mEffect[i].mPosition.z = sp5C.z * temp_f31;
                    }
                }
            }
        }

        f32 sp1C = 0.05f;
        f32 sp18 = 1.0f;
        f32 sp14 = 0.0f;

        mud_packet->mEffect[i].mBasePos.y = 0.0f;
        mud_packet->mEffect[i].mPosition.y = sp14 - (1.0f + (f32)i);

        f32 sp10 = 1.0f;
        if (sp8 != 0) {
            sp10 = 0.0f;
        }

        cLib_addCalc(&mud_packet->mEffect[i].field_0x38, sp10 * mud_packet->field_0x1c3c, 0.25f, sp1C, 0.000001f);

        sp68.x = mud_packet->mEffect[i].mBasePos.x + mud_packet->mEffect[i].mPosition.x;
        sp68.y = camera->view.lookat.eye.y;
        sp68.z = mud_packet->mEffect[i].mBasePos.z + mud_packet->mEffect[i].mPosition.z;

        f32 spC = sp68.abs(camera->view.lookat.eye);
        f32 var_f30 = spC / 400.0f;
        if (var_f30 > 1.0f) {
            var_f30 = 1.0f;
        }

        mud_packet->mEffect[i].field_0x3c = var_f30;
    }
}

void dKyr_mud_draw(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dKankyo_mud_Packet* mud_packet = g_env_light.mpMudPacket;
    dKankyo_sun_Packet* sun_packet = g_env_light.mpSunPacket;

    static f32 rot = 0.0f;

    Mtx camMtx;
    Mtx rotMtx;
    cXyz pos[4];
    cXyz sp70;
    Vec sp64;

    GXColorS10 sp50;
    GXColor color_reg0;
    GXColor color_reg1;

    camera_class* sp34 = (camera_class*)dComIfGp_getCamera(0);
    s16 spC = g_env_light.bg_amb_col[1].a;
    dKankyo_sunlenz_Packet* lenz_packet = g_env_light.mpSunLenzPacket;

    if (mud_packet->mEffectNum != 0) {
        DUSK_GX_ONLY(j3dSys.reinitGX());
        f32 var_f31 = 255.0f;

        if (g_env_light.field_0x1300 != -1) {
            spC = g_env_light.field_0x1300;
        }
    
        sp50.r = 1.3f * g_env_light.bg_amb_col[1].r;
        sp50.g = 1.3f * g_env_light.bg_amb_col[1].g;
        sp50.b = 1.3f * g_env_light.bg_amb_col[1].b;

        if (sp50.r >= 0xFF) {
            sp50.r = 0xFF;
        }
        if (sp50.g >= 0xFF) {
            sp50.g = 0xFF;
        }
        if (sp50.b >= 0xFF) {
            sp50.b = 0xFF;
        }

        color_reg0.r = sp50.r;
        color_reg0.g = sp50.g;
        color_reg0.b = sp50.b;
        color_reg0.a = 0xFF;

        var_f31 = spC;
        var_f31 *= spC / 255.0f;
        var_f31 *= 0.25f + (0.75f * (g_env_light.field_0x1302 / 255.0f));

        if (lenz_packet != NULL && sun_packet->mVisibility > 0.000001f) {
            var_f31 = (u8)(var_f31 * (1.0f - (sun_packet->mVisibility * (1.0f - (lenz_packet->mDistFalloff * lenz_packet->mDistFalloff * lenz_packet->mDistFalloff)))));
        }

        color_reg1.r = 0.5f * g_env_light.bg_amb_col[1].r;
        color_reg1.g = 0.5f * g_env_light.bg_amb_col[1].g;
        color_reg1.b = 0.5f * g_env_light.bg_amb_col[1].b;
        color_reg1.a = 0xFF;

        if (strcmp(dComIfGp_getStartStageName(), "D_MN05A") == 0) {
            f32 temp_f29 = 1.0f - mud_packet->field_0x1c3c;

            color_reg0.r = 0x60;
            color_reg0.g = 0x41;
            color_reg0.b = 0x45;
            color_reg0.a = 0x64;

            var_f31 = 100.0f;

            color_reg1.r = 0xD1;
            color_reg1.g = 0xEF;
            color_reg1.b = 0;

            color_reg0.r = (u8)(color_reg0.r + (s16)((20.0f - color_reg0.r) * temp_f29));
            color_reg0.g = (u8)(color_reg0.g + (s16)((100.0f - color_reg0.g) * temp_f29));
            color_reg0.b = (u8)(color_reg0.b + (s16)((120.0f - color_reg0.b) * temp_f29));
            color_reg0.a = (u8)(color_reg0.a + (s16)(-(f32)color_reg0.b * temp_f29));

            var_f31 = color_reg0.a;

            color_reg1.r = (u8)(color_reg1.r + (s16)((20.0f - color_reg1.r) * temp_f29));
            color_reg1.g = (u8)(color_reg1.g + (s16)((100.0f - color_reg1.g) * temp_f29));
            color_reg1.b = (u8)(color_reg1.b + (s16)((120.0f - color_reg1.b) * temp_f29));
        }

        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            return;
        }
    
        if (g_env_light.camera_water_in_status == 0) {
#if defined(DUSK_PICA_GAME_DRAW)
            {
                // Native: lerp(C1, vertex colour, TEXC), vertex alpha x TEXA,
                // no fog (reinitGX), depth test without update.
                dnativefx::Effect fx;
                fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
                fx.channel(true, true, color_reg0);
                fx.color(GX_TEVREG1, color_reg1);
                fx.texgens(1);
                fx.stages(1);
                fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
                fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
                fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_RASA, GX_CA_TEXA, GX_CA_ZERO);
                fx.add(GX_TEVSTAGE0, true);
                fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
                fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
                fx.zmode(true, GX_LEQUAL, false);
                fx.cull(GX_CULL_NONE);
                fx.position(drawMtx);
                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                KyrNativeQuads quads(fx);
                static const Vec noOffset = {0.0f, 0.0f, 0.0f};
                for (int j = 0; j < mud_packet->mEffectNum; ++j) {
                    color_reg0.a = mud_packet->mEffect[j].field_0x38 * var_f31;
                    if (color_reg0.a == 0) continue;
                    sp70.x = mud_packet->mEffect[j].mBasePos.x + mud_packet->mEffect[j].mPosition.x;
                    sp70.y = mud_packet->mEffect[j].mBasePos.y + mud_packet->mEffect[j].mPosition.y;
                    sp70.z = mud_packet->mEffect[j].mBasePos.z + mud_packet->mEffect[j].mPosition.z;
                    f32 sp30 = 1.0f;
                    f32 temp_f26 = 45.0f * (12.0f * sp30 * mud_packet->mEffect[j].field_0x3c);
                    temp_f26 *= 0.25f;
                    f32 temp_f30 = temp_f26;
                    f32 temp_f28 = mud_packet->mEffect[j].field_0x3c * cM_fsin(mud_packet->mEffect[j].field_0x28 * (5.0f * mud_packet->mEffect[j].field_0x3c));
                    f32 temp_f27 = mud_packet->mEffect[j].field_0x3c * cM_fcos(mud_packet->mEffect[j].field_0x2c * (5.0f * mud_packet->mEffect[j].field_0x3c));
                    const f32 dx[4] = {temp_f30 - temp_f27, -temp_f30 - temp_f27, -temp_f30 - temp_f27, temp_f30 - temp_f27};
                    const f32 dz[4] = {temp_f30 - temp_f28, temp_f30 - temp_f28, -temp_f30 - temp_f28, -temp_f30 - temp_f28};
                    for (int k = 0; k < 4; k++) {
                        pos[k].x = sp70.x + dx[k];
                        pos[k].y = sp70.y + 0.0f;
                        pos[k].z = sp70.z + dz[k];
                    }
                    quads.add(pos, color_reg0, noOffset);
                }
            }
#else
            for (int i = 0; i < 1; i++) {
#if TARGET_PC
                static CachedTexObjs<1> texobj_cache;
                [[maybe_unused]] auto* texobj = load_cached_tex(texobj_cache, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
                TGXTexObj texobj;
                dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif

                GXSetNumChans(KYR_3DS_ELSE(1, 0));
                GXSetTevColor(GX_TEVREG0, color_reg0);
                GXSetTevColor(GX_TEVREG1, color_reg1);
                GXSetNumTexGens(1);
                GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
                GXSetNumTevStages(1);
                GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, KYR_3DS_ELSE(GX_COLOR0A0, GX_COLOR_NULL));
                GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, KYR_3DS_ELSE(GX_CC_RASC, GX_CC_C0), GX_CC_TEXC, GX_CC_ZERO);
                GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, KYR_3DS_ELSE(GX_CA_RASA, GX_CA_A0), GX_CA_TEXA, GX_CA_ZERO);
                GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
                GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
                GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);

                if (g_env_light.camera_water_in_status != 0) {
                    GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_ENABLE);
                } else {
                    GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
                }

                GXSetClipMode(GX_CLIP_ENABLE);
                GXSetNumIndStages(0);
                dKr_cullVtx_Set(KYR_3DS(true));

                MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
                MTXConcat(camMtx, rotMtx, camMtx);
                GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
                GXSetCurrentMtx(GX_PNMTX0);

#if defined(DUSK_TARGET_3DS)
                NativeWeatherQuad quads[sizeof(mud_packet->mEffect) / sizeof(mud_packet->mEffect[0])];
                unsigned visible = 0;
#endif
                for (int j = 0; j < mud_packet->mEffectNum; ++j) {
                    color_reg0.a = mud_packet->mEffect[j].field_0x38 * var_f31;
#if defined(DUSK_TARGET_3DS)
                    if (color_reg0.a == 0) continue;
#else
#if TARGET_PC
                    GXLoadTexObj(texobj, GX_TEXMAP0);
#else
                    GXLoadTexObj(&texobj, GX_TEXMAP0);
#endif
                    GXSetTevColor(GX_TEVREG0, color_reg0);
                    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
#endif
                    sp70.x = mud_packet->mEffect[j].mBasePos.x + mud_packet->mEffect[j].mPosition.x;
                    sp70.y = mud_packet->mEffect[j].mBasePos.y + mud_packet->mEffect[j].mPosition.y;
                    sp70.z = mud_packet->mEffect[j].mBasePos.z + mud_packet->mEffect[j].mPosition.z;

                    f32 sp30 = 1.0f;

                    f32 temp_f26 = 45.0f * (12.0f * sp30 * mud_packet->mEffect[j].field_0x3c);
                    temp_f26 *= 0.25f;
                    f32 temp_f30 = temp_f26;

                    f32 temp_f28 = mud_packet->mEffect[j].field_0x3c * cM_fsin(mud_packet->mEffect[j].field_0x28 * (5.0f * mud_packet->mEffect[j].field_0x3c));
                    f32 temp_f27 = mud_packet->mEffect[j].field_0x3c * cM_fcos(mud_packet->mEffect[j].field_0x2c * (5.0f * mud_packet->mEffect[j].field_0x3c));

                    sp64.x = temp_f30 - temp_f27;
                    sp64.y = 0.0f;
                    sp64.z = temp_f30 - temp_f28;
                    pos[0].x = sp70.x + sp64.x;
                    pos[0].y = sp70.y + sp64.y;
                    pos[0].z = sp70.z + sp64.z;

                    sp64.x = -temp_f30 - temp_f27;
                    sp64.y = 0.0f;
                    sp64.z = temp_f30 - temp_f28;
                    pos[1].x = sp70.x + sp64.x;
                    pos[1].y = sp70.y + sp64.y;
                    pos[1].z = sp70.z + sp64.z;

                    sp64.x = -temp_f30 - temp_f27;
                    sp64.y = 0.0f;
                    sp64.z = -temp_f30 - temp_f28;
                    pos[2].x = sp70.x + sp64.x;
                    pos[2].y = sp70.y + sp64.y;
                    pos[2].z = sp70.z + sp64.z;

                    sp64.x = temp_f30 - temp_f27;
                    sp64.y = 0.0f;
                    sp64.z = -temp_f30 - temp_f28;
                    pos[3].x = sp70.x + sp64.x;
                    pos[3].y = sp70.y + sp64.y;
                    pos[3].z = sp70.z + sp64.z;

#if defined(DUSK_TARGET_3DS)
                    quads[visible++].set(pos, color_reg0);
#else
                    GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                    GXTexCoord2s16(0, 0);
                    GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                    GXTexCoord2s16(0xFF, 0);
                    GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                    GXTexCoord2s16(0xFF, 0xFF);
                    GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                    GXTexCoord2s16(0, 0xFF);
                    GXEnd();
#endif
                }
#if defined(DUSK_TARGET_3DS)
                // Lighting is off and all four vertices carry the same RGBA8.
                // Source alpha and blending order are preserved for every sheet.
                if (visible) {
                    GXBegin(GX_QUADS, GX_VTXFMT0, u16(4 * visible));
                    duskNativeStreamWrite(quads, visible * sizeof(quads[0]));
                    GXEnd();
                }
                GXSetTevColor(GX_TEVREG0, color_reg0);
                GXSetNumChans(0);
                GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
                GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
                GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
                GXSetVtxDesc(GX_VA_CLR0, GX_NONE);
#endif
            }

            GXSetClipMode(GX_CLIP_ENABLE);
            J3DShape::resetVcdVatCache();
#endif
        }
    }
}

void dKyr_evil_init() {
    if (g_env_light.mpEvilPacket != NULL) {
        g_env_light.mpEvilPacket->mpMoyaRes = (u8*)dComIfG_getObjectRes("Always", 0x53);
        g_env_light.mpEvilPacket->mpKumoLightRes = (u8*)dComIfG_getStageRes("F_kumolight_01.bti");

        if (g_env_light.mpEvilPacket->mpKumoLightRes == NULL) {
            g_env_light.mpEvilPacket->mpKumoLightRes = (u8*)dComIfG_getObjectRes("Always", 0x53);
        }

        for (int i = 0; i < 2000; i++) {
            g_env_light.mpEvilPacket->mEffect[i].mStatus = 0;
        }

        g_env_light.mpEvilPacket->mEffectNum = 0;
    }
}

void dKyr_evil_move() {
    dKankyo_evil_Packet* evil_packet = g_env_light.mpEvilPacket;
    cXyz vec = dKyw_get_wind_vecpow();

    dBgS_GndChk gndchk;
    for (int i = 0; i < evil_packet->mEffectNum; i++) {}
}

#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
// The dark mist's particles prepared on core 3 (side_job.hpp).
// 0 off (the passes run here), 1 verify (the passes run here and are
// compared with core 3's records: diagnostic A/B), 2 replay (the draws take
// core 3's records: every build unless mist-job-off.txt).
// Set at start-up (main.cpp) and by the A/Bs "mistjob" and "mistverify".
int g_kyrEvilJobMode = 0;
// The mode main.cpp chose (the A/B gives it back when a case ends).
int g_kyrEvilJobBootMode = 0;
// The two passes' turns (each draw's own `rot` before; one place each so
// that the job reads them).
static f32 kyrEvilRotFirst = 0.0f;
static f32 kyrEvilRotSecond = 0.0f;
struct KyrEvilJob;
// The job whose second pass dKyr_evil_draw2 replays or verifies, during
// that call only.
static KyrEvilJob* kyrEvilSecondJob = nullptr;
static void kyrEvilReplaySecond(KyrEvilJob& job, KyrNativeBillboards& boards);
static void kyrEvilVerifySecond(KyrEvilJob& job, const KyrNativeBillboards& boards, const cXyz& centre, f32 size,
                                GXColor color);
#endif

static void dKyr_evil_draw2(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_evil_Packet* evil_packet = envlight->mpEvilPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
    f32& rot = kyrEvilRotSecond;
#else
    static f32 rot = 0.0f;
#endif

    Mtx camMtx;
    Mtx rotMtx;
    cXyz spA0;
    f32 sp48 = fabsf(cM_ssin(g_Counter.mCounter0 * 40));
    fopAc_ac_c* player = dComIfGp_getPlayer(0);

    if (evil_packet != NULL) {
        DUSK_DESKTOP_ONLY(GXPushDebugGroup("dKyr_evil_draw2"));

        DUSK_GX_ONLY(j3dSys.reinitGX());
        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            OS_REPORT("\nevil_draw return!!");
            return;
        }
    
        GXColor color_reg0;
        GXColor color_reg1;

        color_reg1.r = 255.0f * sp48;
        color_reg1.g = 120.0f * sp48;
        color_reg1.b = 0;
        color_reg1.a = 0xFF;
        
        color_reg0.r = 0xFF;
        color_reg0.g = 0x9F;
        color_reg0.b = 0x87;
        color_reg0.a = 0xFF;

#if defined(DUSK_PICA_GAME_DRAW)
        // Native: the reference's batched look. Outside the wolf power-up
        // lerp(K0, 1, TEXC) x vertex colour (C0), alpha TEXA x vertex alpha
        // (C1 = C0 x K0, see the GX branch); in it lerp(C1, vertex colour,
        // TEXC), alpha TEXA x vertex alpha (C0 per quad, C1 fixed). No fog
        // (reinitGX), depth test without update.
        rot += 0.7f * dusk::game_clock::original_frames();
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);
        const bool evilBatch2 = !daPy_py_c::checkNowWolfPowerUp();
        dnativefx::Effect fx;
        fx.map(GX_TEXMAP0, (ResTIMG*)tex[1]);
        fx.channel(true, true, color_reg0);
        fx.texgens(1);
        fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        if (evilBatch2) {
            fx.program.combiner.konst[0] = {0xFF, 0xC0, 0x17, 0xFF};
            fx.program.combiner.konstValid |= 1;
            fx.program.combiner.stages[0].konstColor = GX_TEV_KCSEL_K0;
            fx.stages(2);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_KONST, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
            fx.add(GX_TEVSTAGE0, true);
            fx.order(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            fx.colorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_CPREV, GX_CC_RASC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_APREV, GX_CA_RASA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE1, true);
        } else {
            const GXColor wolfC1 = {0x1E, 0, 0, 0x28};
            fx.color(GX_TEVREG1, wolfC1);
            fx.stages(1);
            fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
            fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
            fx.add(GX_TEVSTAGE0, true);
        }
        fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
        fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        fx.zmode(true, GX_LEQUAL, false);
        fx.cull(GX_CULL_NONE);
        fx.position(drawMtx);
        KyrNativeQuads evil2Quads(fx);
        KyrNativeBillboards evil2Boards(fx, camMtx, 255 / 256.0f);
        // Per picture, not per particle (each particle read the same
        // values): the stage, the room, the wolf's power-up, the camera's
        // field of view, and mDoLib_project's matrix (KyrScreenProjection,
        // as dKyr_evil_draw).
        const bool evil2NotMN08 = strcmp(dComIfGp_getStartStageName(), "D_MN08") != 0;
        const int evil2Room = dComIfGp_roomControl_getStayNo();
        const bool evil2WolfPower = daPy_py_c::checkNowWolfPowerUp();
        const bool evil2Wide = dComIfGd_getView()->fovy > 40.0f;
        const KyrScreenProjection evil2Projection(*dComIfGd_getViewport());
        static const Vec noOffset = {0.0f, 0.0f, 0.0f};
        // Candidate of the A/B "weather": no camera distance
        // past the fade's far end (dKyr_evil_draw's note).
        const bool evil2Once = KyrNativeBillboards::candidate();
#else
#if TARGET_PC
        static CachedTexObjs<1> texobj;
        load_cached_tex(texobj, (ResTIMG*)tex[1], GX_TEXMAP0);
#else
        TGXTexObj texobj;
        dKyr_set_btitex(&texobj, (ResTIMG*)tex[1]);
#endif

        rot += 0.7f IF_DUSK(* dusk::game_clock::original_frames());
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);

        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
        GXSetCurrentMtx(GX_PNMTX0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetNumChans(0);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevColor(GX_TEVREG1, color_reg1);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_COPY);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetZCompLoc(GX_TRUE);
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
        GXSetCullMode(GX_CULL_NONE);
        GXSetClipMode(GX_CLIP_DISABLE);
        GXSetNumIndStages(0);

#if defined(DUSK_TARGET_3DS)
        // Each quad set both TEV colours and drew alone: up to ~1000 draws a
        // picture at about 0.2 ms each on the 3DS (D_MN08 r0: 660 immediate
        // draws, 181 ms in the translucent BG list). Outside the wolf power-up
        // both colours follow one value t per quad:
        //   C0 = (255t, 159t^2, 135t^2), C1 = (255t, 120t^2, 20t^3),
        // so C1 = C0 * K with K = (1, 120/159, ~0.09): red and green exact,
        // blue (at most 20/255 in C1) within 8/255. C0 rides in the vertex
        // colour and K in a konst colour, and every quad goes into one draw:
        //   stage 0: lerp(K, 1, TEXC); stage 1: PREV * RASC; alpha TEXA * A0
        // (A0 is 255 for every quad here).
        const bool evilBatch2 = !daPy_py_c::checkNowWolfPowerUp();
        static NativeWeatherQuad evil2Batch[128];
        int evil2Count = 0;
        auto evil2Flush = [&]() {
            if (evil2Count == 0) {
                return;
            }
            GXBegin(GX_QUADS, GX_VTXFMT0, u16(evil2Count * 4));
            duskNativeStreamWrite(evil2Batch, evil2Count * sizeof(evil2Batch[0]));
            GXEnd();
            evil2Count = 0;
        };
        if (evilBatch2) {
            const GXColor k0 = {0xFF, 0xC0, 0x17, 0xFF};
            GXSetTevKColor(GX_KCOLOR0, k0);
            GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
            GXClearVtxDesc();
            GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
            GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
            GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
            GXSetNumChans(1);
            GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
            GXSetNumTevStages(2);
            GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GXSetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_K0);
            GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_KONST, GX_CC_ONE, GX_CC_TEXC, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
            GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_CPREV, GX_CC_RASC, GX_CC_ZERO);
            GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
            GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_APREV, GX_CA_RASA, GX_CA_ZERO);
            GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        }
#endif
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
        if (kyrEvilSecondJob != nullptr && g_kyrEvilJobMode == 2 && evil2Boards.on) {
            kyrEvilReplaySecond(*kyrEvilSecondJob, evil2Boards);
        } else
#endif
        for (int i = 0; i < g_env_light.field_0x1054; i++) {
            EF_EVIL_EFF* effect = &evil_packet->mEffect[i];
            camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

            cXyz pos[4];
            Vec sp94, sp88;
            cXyz sp7C;
            f32 var_f31 = effect->field_0x38;

            if (effect->mStatus != 0 && (i & 1)) {
                f32 temp_f30 = 0.2f + (0.8f * fabsf(cM_ssin(effect->field_0x3c)));
                sp7C = effect->mBasePos + effect->mPosition;

                if ((KYR_PICA_ELSE(evil2NotMN08, strcmp(dComIfGp_getStartStageName(), "D_MN08") != 0) ||
                     KYR_PICA_ELSE(evil2Room, dComIfGp_roomControl_getStayNo()) != 1 || i < 1600 ||
                     !(camera->view.lookat.eye.x >= -5000.0f)) && !(var_f31 > 9000.0f)) {
                    if (KYR_PICA_ELSE(evil2Wide, dComIfGd_getView()->fovy > 40.0f)) {
                        cXyz proj;
                        Vec sp34;
                        sp34.x = 80.0f;
                        sp34.y = 80.0f;
                        sp34.z = 80.0f;
#if defined(DUSK_PICA_GAME_DRAW)
                        evil2Projection.xy(sp7C, proj);
#else
                        mDoLib_project(&sp7C, &proj);
#endif
#if TARGET_PC
                        f32 cullMinX = mDoGph_gInf_c::getSafeMinXF() - sp34.x;
                        f32 cullMaxX = mDoGph_gInf_c::getSafeMinXF() + mDoGph_gInf_c::getSafeWidthF() + sp34.x;
#else
                        f32 cullMinX = -sp34.x;
                        f32 cullMaxX = FB_WIDTH + sp34.x;
#endif
                        if (!(proj.x > cullMinX) || !(proj.x < cullMaxX) ||
                            !(proj.y > -sp34.y) || !(proj.y < (458.0f + sp34.z)))
                        {
                            continue;
                        }

                    }

                    f32 sp40;
                    f32 sp3C = 150.0f;
                    f32 sp38 = 250.0f;
#if defined(DUSK_PICA_GAME_DRAW)
                    // Past 250 (the square at or past 62,500, or NaN) the
                    // original's root is not under 250 either: 1, unrooted.
                    const f32 evil2Square = evil2Once ? camera->view.lookat.eye.abs2(sp7C) : 0.0f;
                    f32 var_f29 = evil2Once && !(evil2Square < sp38 * sp38) ? sp38
                                                                            : camera->view.lookat.eye.abs(sp7C);
#else
                    f32 var_f29 = camera->view.lookat.eye.abs(sp7C);
#endif
                    if (var_f29 < sp38) {
                        if (var_f29 < sp3C) {
                            var_f29 = 0.0f;
                        } else {
                            var_f29 = (var_f29 - sp3C) / (sp38 - sp3C);
                            if (var_f29 < 0.0f) {
                                var_f29 = 0.0f;
                            } else if (var_f29 > 1.0f) {
                                var_f29 = 1.0f;
                            }
                        }
                    } else {
                        var_f29 = 1.0f;
                    }

                    sp40 = effect->field_0x24 * var_f29;
                    var_f31 *= 0.5f + (0.5f * var_f29);
                    var_f31 *= 0.2f + (0.4f * temp_f30);
                    if (KYR_PICA_ELSE(evil2Room, dComIfGp_roomControl_getStayNo()) == 0) {
                        var_f31 = 100.0f;
                    }

                    if (!(sp40 <= 0.000001f)) {
                        color_reg0.a = 255.0f * sp40;

                        if (KYR_PICA_ELSE(evil2WolfPower, daPy_py_c::checkNowWolfPowerUp())) {
                            color_reg0.r = 80.0f * temp_f30;
                            color_reg0.g = 0;
                            color_reg0.b = 0;
                            color_reg0.a = 0x28;

                            color_reg1.r = 0x1E;
                            color_reg1.g = 0;
                            color_reg1.b = 0;
                            color_reg1.a = 0x28;
                        } else {
                            color_reg1.r = 255.0f * temp_f30;
                            color_reg1.g = 120.0f * (temp_f30 * temp_f30);
                            color_reg1.b = 20.0f * (temp_f30 * temp_f30 * temp_f30);

                            color_reg0.r = 255.0f * temp_f30;
                            color_reg0.g = 159.0f * (temp_f30 * temp_f30);
                            color_reg0.b = 135.0f * (temp_f30 * temp_f30);
                        }

                        color_reg0.a = 0xFF;
#if defined(DUSK_PICA_GAME_DRAW)
#elif defined(DUSK_TARGET_3DS)
                        if (!evilBatch2) {
                            GXSetTevColor(GX_TEVREG0, color_reg0);
                            GXSetTevColor(GX_TEVREG1, color_reg1);
                        }
#else
                        GXSetTevColor(GX_TEVREG0, color_reg0);
                        GXSetTevColor(GX_TEVREG1, color_reg1);
#endif

#if defined(DUSK_PICA_GAME_DRAW)
                        if (evil2Boards.on) {
#if defined(__3DS__)
                            if (kyrEvilSecondJob != nullptr) {
                                kyrEvilVerifySecond(*kyrEvilSecondJob, evil2Boards, sp7C, var_f31, color_reg0);
                            }
#endif
                            evil2Boards.add(sp7C, var_f31, color_reg0);
                            continue;
                        }
#endif
                        spA0 = sp7C;

                        sp94.x = -var_f31;
                        sp94.y = var_f31;
                        sp94.z = 0.0f;
                        cMtx_multVec(camMtx, &sp94, &sp88);
                        pos[0].x = spA0.x + sp88.x;
                        pos[0].y = spA0.y + sp88.y;
                        pos[0].z = spA0.z + sp88.z;

                        sp94.x = var_f31;
                        sp94.y = var_f31;
                        sp94.z = 0.0f;
                        cMtx_multVec(camMtx, &sp94, &sp88);
                        pos[1].x = spA0.x + sp88.x;
                        pos[1].y = spA0.y + sp88.y;
                        pos[1].z = spA0.z + sp88.z;

                        sp94.x = var_f31;
                        sp94.y = -var_f31;
                        sp94.z = 0.0f;
                        cMtx_multVec(camMtx, &sp94, &sp88);
                        pos[2].x = spA0.x + sp88.x;
                        pos[2].y = spA0.y + sp88.y;
                        pos[2].z = spA0.z + sp88.z;

                        sp94.x = -var_f31;
                        sp94.y = -var_f31;
                        sp94.z = 0.0f;
                        cMtx_multVec(camMtx, &sp94, &sp88);
                        pos[3].x = spA0.x + sp88.x;
                        pos[3].y = spA0.y + sp88.y;
                        pos[3].z = spA0.z + sp88.z;

#if defined(DUSK_PICA_GAME_DRAW)
                        evil2Quads.add(pos, color_reg0, noOffset);
                        continue;
#else
#if defined(DUSK_TARGET_3DS)
                        if (evilBatch2) {
                            evil2Batch[evil2Count].set(pos, color_reg0);
                            if (++evil2Count == 128) {
                                evil2Flush();
                            }
                            continue;
                        }
#endif
                        for (int j = 0; j < 1; j++) {
                            GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                            GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                            GXTexCoord2s16(0, 0);
                            GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                            GXTexCoord2s16(0xFF, 0);
                            GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                            GXTexCoord2s16(0xFF, 0xFF);
                            GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                            GXTexCoord2s16(0, 0xFF);
                            GXEnd();
                        }
#endif
                    }
                }
            }
        }

#if defined(DUSK_PICA_GAME_DRAW)
        evil2Quads.flush();
        evil2Boards.flush();
#else
#if defined(DUSK_TARGET_3DS)
        evil2Flush();
#endif
        DUSK_DESKTOP_ONLY(GXPopDebugGroup());

        GXSetClipMode(GX_CLIP_ENABLE);
        J3DShape::resetVcdVatCache();
#endif
    }
}

static f32 dKyr_near_bosslight_check(cXyz pos) {
    f32 nearest_dist = 10000000.0f;
    dScnKy_env_light_c* envlight = dKy_getEnvlight();

    for (int i = 0; i < 6; i++) {
        if (envlight->field_0x0c18[i].field_0x26 == 1) {
            if (envlight->field_0x0c18[i].mPos.abs(pos) < nearest_dist) {
                nearest_dist = envlight->field_0x0c18[i].mPos.abs(pos);
            }
        }
    }

    return nearest_dist;
}

#if defined(DUSK_TARGET_3DS)
// dKyr_near_bosslight_check for every particle of one mist picture: the
// active lights are found once (the draw does not change them) and each
// distance is taken once (the original computes the same value twice).
struct KyrBossLights {
    cXyz pos[6];
    int count = 0;
    // From positions read on the game thread (the mist's particles on core 3).
    KyrBossLights(const f32 (*copied)[3], int copiedCount) : count(copiedCount) {
        for (int i = 0; i < count; i++) {
            pos[i].set(copied[i][0], copied[i][1], copied[i][2]);
        }
    }
    KyrBossLights() {
        dScnKy_env_light_c* envlight = dKy_getEnvlight();
        for (int i = 0; i < 6; i++) {
            if (envlight->field_0x0c18[i].field_0x26 == 1) {
                pos[count++] = envlight->field_0x0c18[i].mPos;
            }
        }
    }
    f32 nearest(const cXyz& at) const {
        f32 nearest_dist = 10000000.0f;
        for (int i = 0; i < count; i++) {
            const f32 dist = pos[i].abs(at);
            if (dist < nearest_dist) {
                nearest_dist = dist;
            }
        }
        return nearest_dist;
    }
    // The same value with one square root: cXyz::abs is sqrtf(abs2), and
    // sqrtf is correctly rounded and never decreasing, so the smallest root
    // is the root of the smallest square (ties give the same root; a NaN
    // square is skipped as the original skips a NaN root). Past 10^7, or
    // with no light, the original keeps its start value; so does this.
    f32 nearestOnce(const cXyz& at) const {
        f32 least = HUGE_VALF;
        for (int i = 0; i < count; i++) {
            const f32 square = pos[i].abs2(at);
            if (square < least) {
                least = square;
            }
        }
        const f32 dist = sqrtf(least);
        return dist < 10000000.0f ? dist : 10000000.0f;
    }
};
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
// ---- The dark mist prepared on core 3 ----
// How the original draws it (dKyr_evil_draw, dKyr_evil_draw2): for each of
// up to 2,000 particles the game's CPU tests the centre against the screen,
// fades by the camera distance, eases the boss lights' glow
// (cLib_addCalc), works out two colours, and writes four corners; the
// GameCube's transform unit and TEV did the rest. Here the vertex unit
// already builds the corners; what is left is the particles'
// arithmetic, about 4 ms a picture of the game thread in the Palace (probe
// 123: 2.7 ms in the first pass, 1.5 in the second, besides their draws).
// None of it touches the renderer: core 3 does it from a copy of what the
// passes read, while the game thread paints the opaque lists, and the draw
// takes the same records in the same order. The draw reads those inputs
// again and uses the records only when every one is equal (else it runs the
// passes itself); the eased glow is written back only then, so a draw that
// runs the passes itself eases it once, as the original.
struct KyrEvilInputs {
    const EF_EVIL_EFF* effects;
    s32 count;
    u32 counter;
    f32 frames;
    s32 ticks;
    f32 rotFirst, rotSecond;
    Mtx viewNoTrans;
    Mtx draw;
    Mtx44 projView;
    f32 width, height, left;
    f32 cullMinX, cullMaxX;
    f32 eye[3];
    f32 lights[6][3];
    s32 lightCount;
    s32 room;
    u8 wide, lantern, wolfPower, notMN08;
};
struct KyrEvilJob {
    KyrEvilInputs inputs;
    // Set by the job: the first pass's records and the C1 each was drawn
    // with, the second pass's records (no wolf power-up only), each
    // particle's eased glow and whether the first pass eased it.
    u32 firstCount, secondCount;
    dusk::pica::Billboard first[2000];
    GXColor firstC1[2000];
    dusk::pica::Billboard second[1000];
    f32 glow[2000];
    u8 eased[2000];
    // Game thread: posted this picture and not yet taken.
    bool posted;
    // Verify mode: records compared so far, and those that differed.
    u32 firstChecked, secondChecked, differed;
};
static KyrEvilJob kyrEvilJob;

#if defined(DUSK_GAME_DIAGNOSTICS)
struct KyrEvilJobStats {
    u32 posted, used, fallback, verified, differed;
    u64 waited;
};
KyrEvilJobStats g_kyrEvilJobStats;
// dev_console.cpp (A/B "mistjob", DLMISTJOB): the counts since the last call.
void dKyr_evil_jobTake(unsigned& posted, unsigned& used, unsigned& fallback, unsigned& verified, unsigned& differed,
                       unsigned long long& waited) {
    const KyrEvilJobStats s = g_kyrEvilJobStats;
    g_kyrEvilJobStats = {};
    posted = s.posted;
    used = s.used;
    fallback = s.fallback;
    verified = s.verified;
    differed = s.differed;
    waited = s.waited;
}
#endif

// What both passes read, on the game thread. False: nothing for core 3 (no
// mist, no view, a viewport the job cannot project).
static bool kyrEvilCapture(KyrEvilInputs& in) {
    std::memset(&in, 0, sizeof in);
    dKankyo_evil_Packet* packet = g_env_light.mpEvilPacket;
    view_class* view = dComIfGd_getView();
    view_port_class* port = dComIfGd_getViewport();
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
    if (packet == NULL || view == NULL || port == NULL || camera == NULL || dComIfGd_getProjViewMtx() == NULL) {
        return false;
    }
    in.effects = packet->mEffect;
    in.count = g_env_light.field_0x1054;
    if (in.count <= 0 || in.count > 2000) {
        return false;
    }
    const KyrScreenProjection projection(*port);
    if (!projection.standard) {
        return false;
    }
    in.counter = g_Counter.mCounter0;
    in.frames = dusk::game_clock::original_frames();
    in.ticks = dusk::game_clock::draw_ticks();
    in.rotFirst = kyrEvilRotFirst;
    in.rotSecond = kyrEvilRotSecond;
    MTXCopy(view->viewMtxNoTrans, in.viewNoTrans);
    MTXCopy(j3dSys.getViewMtx(), in.draw);
    std::memcpy(in.projView, projection.matrix, sizeof in.projView);
    in.width = projection.width;
    in.height = projection.height;
    in.left = projection.left;
    in.cullMinX = mDoGph_gInf_c::getSafeMinXF() - 80.0f;
    in.cullMaxX = mDoGph_gInf_c::getSafeMinXF() + mDoGph_gInf_c::getSafeWidthF() + 80.0f;
    const cXyz& eye = camera->view.lookat.eye;
    in.eye[0] = eye.x;
    in.eye[1] = eye.y;
    in.eye[2] = eye.z;
    const KyrBossLights lights;
    in.lightCount = lights.count;
    for (int i = 0; i < lights.count; i++) {
        in.lights[i][0] = lights.pos[i].x;
        in.lights[i][1] = lights.pos[i].y;
        in.lights[i][2] = lights.pos[i].z;
    }
    in.room = dComIfGp_roomControl_getStayNo();
    daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
    in.wide = view->fovy > 40.0f;
    in.lantern = player != NULL && player->getKandelaarFlamePos() != NULL;
    in.wolfPower = daPy_py_c::checkNowWolfPowerUp();
    in.notMN08 = strcmp(dComIfGp_getStartStageName(), "D_MN08") != 0;
    return true;
}

// Core 3: both passes' particles, operation for operation as the draws do
// them (dKyr_evil_draw's and dKyr_evil_draw2's DUSK_PICA_GAME_DRAW paths
// with billboards), from the copied inputs only.
static void kyrEvilCompute(void* argument) {
    KyrEvilJob& job = *static_cast<KyrEvilJob*>(argument);
    const KyrEvilInputs& in = job.inputs;
    const cXyz eye(in.eye[0], in.eye[1], in.eye[2]);
    const KyrBossLights lights(in.lights, in.lightCount);
    job.firstCount = 0;
    job.secondCount = 0;
    // The first pass (dKyr_evil_draw).
    {
        f32 sp64 = fabsf(cM_ssin(in.counter * 40));
        GXColor color_reg0;
        GXColor color_reg1;
        color_reg0.r = 69.0f * sp64;
        color_reg0.g = 45.0f * sp64;
        color_reg0.b = 137.0f * sp64;
        color_reg0.a = 0;
        color_reg1.r = 10;
        color_reg1.g = 0;
        color_reg1.b = 10;
        color_reg1.a = 255;
        Mtx camMtx, rotMtx;
        MTXInverse(in.viewNoTrans, camMtx);
        f32 rot = in.rotFirst;
        rot += 1.0f * in.frames;
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);
        f32 origin[3];
        KyrNativeBillboards::originOf(in.draw, camMtx, origin);
        for (int i = 0; i < in.count; i++) {
            const EF_EVIL_EFF* effect = &in.effects[i];
            job.eased[i] = 0;
            f32 temp_f30 = effect->field_0x38;
            if (effect->mStatus == 0) {
                continue;
            }
            cXyz spA4 = effect->mBasePos + effect->mPosition;
            if (temp_f30 > 9000.0f) {
                continue;
            }
            if (in.wide) {
                Vec proj;
                KyrScreenProjection::standardXy(in.projView, in.width, in.height, in.left, spA4, proj);
                if (!(proj.x > in.cullMinX) || !(proj.x < in.cullMaxX) || !(proj.y > -80.0f) ||
                    !(proj.y < 458.0f + 80.0f)) {
                    continue;
                }
            }
            f32 sp5C;
            f32 sp50 = 50.0f;
            f32 sp4C = 800.0f;
            f32 var_f31 = eye.abs(spA4);
            if (var_f31 < sp4C) {
                if (var_f31 < sp50) {
                    var_f31 = 0.0f;
                } else {
                    var_f31 = (var_f31 - sp50) / (sp4C - sp50);
                    if (var_f31 < 0.0f) {
                        var_f31 = 0.0f;
                    } else if (var_f31 > 1.0f) {
                        var_f31 = 1.0f;
                    }
                    var_f31 = 1.0f - var_f31;
                    var_f31 *= var_f31;
                    var_f31 = 1.0f - var_f31;
                }
            } else {
                var_f31 = 1.0f;
            }
            f32 sp54 = effect->field_0x24 * var_f31;
            temp_f30 *= var_f31;
            temp_f30 = 1.8f * temp_f30;
            if (sp54 <= 0.000001f) {
                continue;
            }
            color_reg0.a = 255.0f * sp54;
            f32 bosslight_dist = lights.nearest(spA4);
            if (bosslight_dist < 5000.0f) {
                f32 sp34 = (1.0f - (bosslight_dist / 5000.0f));
                sp5C = 0.1f + (0.9f * sp34 * fabsf(cM_ssin(in.counter * ((i & 7) + 601))));
            } else {
                sp5C = 0.0f;
            }
            f32 glow = effect->field_0x2c;
            for (int tick = in.ticks; tick > 0; tick--) {
                cLib_addCalc(&glow, sp5C, 0.5f, 0.1f, 0.01f);
            }
            job.glow[i] = glow;
            job.eased[i] = 1;
            if (in.lantern) {
                color_reg1.r = 120.0f * glow;
                color_reg1.g = 140.0f * glow;
                color_reg1.b = 165.0f * glow;
            } else {
                color_reg1.r = 80.0f * glow;
                color_reg1.g = 130.0f * glow;
                color_reg1.b = 155.0f * glow;
            }
            if (in.room == 0 && effect->mBasePos.y < 0.0f) {
                f32 sp48 = (1.0f - effect->mBasePos.y / -3000.0f);
                if (sp48 > 1.0f) {
                    sp48 = 1.0f;
                } else if (sp48 < 0.0f) {
                    sp48 = 0.0f;
                }
                color_reg0.a = 255.0f * sp48;
            }
            f32 sp2C = (f32)i / (f32)in.count;
            sp2C = (i & 15) / 15.0f;
            if (in.wolfPower) {
                color_reg0.r = (int)(127.0f * fabsf(sp2C - sp64)) + 0x80;
                color_reg0.g = 0x80;
                color_reg0.b = (int)(127.0f * fabsf(sp2C - sp64)) + 0x80;
                color_reg0.a = 0x23;
            } else {
                f32 sp28 = 0.0f;
                if (effect->mStatus == 2) {
                    sp28 = 1.0f - effect->field_0x24;
                }
                color_reg0.r = (50.0f * sp28) + (15.0f * fabsf(sp2C - sp64));
                color_reg0.g = 100.0f * sp28;
                color_reg0.b = (115.0f * sp28) + (15.0f * fabsf(sp2C - sp64));
            }
            job.firstC1[job.firstCount] = color_reg1;
            KyrNativeBillboards::fill(job.first[job.firstCount++], in.draw, origin, spA4, temp_f30, color_reg0, 0.0f);
        }
    }
    // The second pass (dKyr_evil_draw2), drawn only without the wolf's
    // power-up, and then with the batched look.
    if (!in.wolfPower) {
        GXColor color_reg0;
        color_reg0.r = 0xFF;
        color_reg0.g = 0x9F;
        color_reg0.b = 0x87;
        color_reg0.a = 0xFF;
        Mtx camMtx, rotMtx;
        MTXInverse(in.viewNoTrans, camMtx);
        f32 rot = in.rotSecond;
        rot += 0.7f * in.frames;
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);
        f32 origin[3];
        KyrNativeBillboards::originOf(in.draw, camMtx, origin);
        for (int i = 0; i < in.count; i++) {
            const EF_EVIL_EFF* effect = &in.effects[i];
            f32 var_f31 = effect->field_0x38;
            if (effect->mStatus != 0 && (i & 1)) {
                f32 temp_f30 = 0.2f + (0.8f * fabsf(cM_ssin(effect->field_0x3c)));
                cXyz sp7C = effect->mBasePos + effect->mPosition;
                if ((in.notMN08 || in.room != 1 || i < 1600 || !(eye.x >= -5000.0f)) && !(var_f31 > 9000.0f)) {
                    if (in.wide) {
                        Vec proj;
                        KyrScreenProjection::standardXy(in.projView, in.width, in.height, in.left, sp7C, proj);
                        if (!(proj.x > in.cullMinX) || !(proj.x < in.cullMaxX) || !(proj.y > -80.0f) ||
                            !(proj.y < (458.0f + 80.0f))) {
                            continue;
                        }
                    }
                    f32 sp40;
                    f32 sp3C = 150.0f;
                    f32 sp38 = 250.0f;
                    f32 var_f29 = eye.abs(sp7C);
                    if (var_f29 < sp38) {
                        if (var_f29 < sp3C) {
                            var_f29 = 0.0f;
                        } else {
                            var_f29 = (var_f29 - sp3C) / (sp38 - sp3C);
                            if (var_f29 < 0.0f) {
                                var_f29 = 0.0f;
                            } else if (var_f29 > 1.0f) {
                                var_f29 = 1.0f;
                            }
                        }
                    } else {
                        var_f29 = 1.0f;
                    }
                    sp40 = effect->field_0x24 * var_f29;
                    var_f31 *= 0.5f + (0.5f * var_f29);
                    var_f31 *= 0.2f + (0.4f * temp_f30);
                    if (in.room == 0) {
                        var_f31 = 100.0f;
                    }
                    if (!(sp40 <= 0.000001f)) {
                        color_reg0.r = 255.0f * temp_f30;
                        color_reg0.g = 159.0f * (temp_f30 * temp_f30);
                        color_reg0.b = 135.0f * (temp_f30 * temp_f30);
                        color_reg0.a = 0xFF;
                        KyrNativeBillboards::fill(job.second[job.secondCount++], in.draw, origin, sp7C, var_f31,
                                                  color_reg0, 0.0f);
                    }
                }
            }
        }
    }
}

// The painter's start (m_Do_graphic.cpp, once the camera and the lights of
// the picture are set): hand both passes to core 3.
void dKyr_evil_prepare() {
    KyrEvilJob& job = kyrEvilJob;
    job.posted = false;
    // A job of an earlier picture that no draw took may still read the
    // inputs: this picture's passes then run on the game thread.
    if (g_kyrEvilJobMode == 0 || !dusk::native::side::ready() || dusk::native::side::busy() ||
        !kyrEvilCapture(job.inputs)) {
        return;
    }
    job.posted = dusk::native::side::post(kyrEvilCompute, &job);
#if defined(DUSK_GAME_DIAGNOSTICS)
    g_kyrEvilJobStats.posted += job.posted;
#endif
}

// The draw: core 3's records when this picture's job read what the passes
// read now; null otherwise (the passes run here).
static KyrEvilJob* kyrEvilTake() {
    KyrEvilJob& job = kyrEvilJob;
    if (!job.posted) {
        return nullptr;
    }
    job.posted = false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    dusk::native::side::wait(&g_kyrEvilJobStats.waited);
#else
    dusk::native::side::wait();
#endif
    KyrEvilInputs now;
    if (!kyrEvilCapture(now) || std::memcmp(&now, &job.inputs, sizeof now) != 0) {
#if defined(DUSK_GAME_DIAGNOSTICS)
        ++g_kyrEvilJobStats.fallback;
#endif
        return nullptr;
    }
    job.firstChecked = job.secondChecked = job.differed = 0;
    return &job;
}

// The first pass from core 3's records: the same flat draws, split where C1
// changes (runC1 starts as the draw's) and at the batch capacity, and each
// eased glow written back.
static void kyrEvilReplayFirst(KyrEvilJob& job, dnativefx::Effect& fx, GXColor& runC1, KyrNativeQuads& quads,
                               KyrNativeBillboards& boards) {
    for (u32 k = 0; k < job.firstCount; k++) {
        const GXColor c1 = job.firstC1[k];
        if (c1.r != runC1.r || c1.g != runC1.g || c1.b != runC1.b || c1.a != runC1.a) {
#if defined(DUSK_GAME_DIAGNOSTICS)
            ++dusk::pica::profile::weatherTimes.evilRuns;
#endif
            quads.flush();
            boards.flush();
            runC1 = c1;
            fx.color(GX_TEVREG1, runC1);
        }
        boards.addPrepared(job.first[k]);
    }
    EF_EVIL_EFF* effects = g_env_light.mpEvilPacket->mEffect;
    for (int i = 0; i < job.inputs.count; i++) {
        if (job.eased[i]) {
            effects[i].field_0x2c = job.glow[i];
        }
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    ++g_kyrEvilJobStats.used;
#endif
}

static void kyrEvilReplaySecond(KyrEvilJob& job, KyrNativeBillboards& boards) {
    for (u32 k = 0; k < job.secondCount; k++) {
        boards.addPrepared(job.second[k]);
    }
}

// Verify mode: the record the pass draws now against core 3's.
static bool kyrEvilSame(const dusk::pica::Billboard& a, const dusk::pica::Billboard& b) {
    return std::memcmp(&a, &b, sizeof a) == 0;
}
static void kyrEvilVerifyFirst(KyrEvilJob& job, const KyrNativeBillboards& boards, const cXyz& centre, f32 size,
                               GXColor color, GXColor c1, int i, f32 glow) {
    dusk::pica::Billboard b;
    KyrNativeBillboards::fill(b, boards.fx.view, boards.origin, centre, size, color, 0.0f);
    const u32 k = job.firstChecked++;
    const GXColor j = k < job.firstCount ? job.firstC1[k] : GXColor{};
    if (k >= job.firstCount || !kyrEvilSame(b, job.first[k]) || j.r != c1.r || j.g != c1.g || j.b != c1.b ||
        j.a != c1.a || !job.eased[i] || job.glow[i] != glow) {
        ++job.differed;
    }
}
static void kyrEvilVerifySecond(KyrEvilJob& job, const KyrNativeBillboards& boards, const cXyz& centre, f32 size,
                                GXColor color) {
    dusk::pica::Billboard b;
    KyrNativeBillboards::fill(b, boards.fx.view, boards.origin, centre, size, color, 0.0f);
    const u32 k = job.secondChecked++;
    if (k >= job.secondCount || !kyrEvilSame(b, job.second[k])) {
        ++job.differed;
    }
}
// Verify mode, after both passes: every record seen, none different.
static void kyrEvilVerifyEnd(KyrEvilJob& job, bool second) {
#if defined(DUSK_GAME_DIAGNOSTICS)
    if (job.firstChecked != job.firstCount || (second && job.secondChecked != job.secondCount)) {
        ++job.differed;
    }
    ++g_kyrEvilJobStats.verified;
    g_kyrEvilJobStats.differed += job.differed;
#else
    (void)job;
    (void)second;
#endif
}
#endif
void dKyr_evil_draw(Mtx drawMtx, u8** tex) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dScnKy_env_light_c* envlight = dKy_getEnvlight();
    dKankyo_evil_Packet* evil_packet = envlight->mpEvilPacket;
    camera_class* camera = (camera_class*)dComIfGp_getCamera(0);
#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
    f32& rot = kyrEvilRotFirst;
#else
    static f32 rot = 0.0f;
#endif

    Mtx camMtx;
    Mtx rotMtx;
    cXyz spC8;

    GXColor color_reg0;
    GXColor color_reg1;
    f32 sp64 = fabsf(cM_ssin(g_Counter.mCounter0 * 40));
    f32 sp60 = fabsf(cM_ssin(g_Counter.mCounter0 * 215));

    if (evil_packet != NULL) {
        DUSK_DESKTOP_ONLY(GXPushDebugGroup("dKyr_evil_draw"));

        DUSK_GX_ONLY(j3dSys.reinitGX());
        if (dComIfGd_getView() != NULL) {
            MTXInverse(dComIfGd_getView()->viewMtxNoTrans, camMtx);
        } else {
            OS_REPORT("\nevil_draw return!!");
            return;
        }
#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
        // Core 3's records of this picture, when it read what the passes
        // read now (before this draw turns `rot`).
        KyrEvilJob* const evilJob = g_kyrEvilJobMode != 0 ? kyrEvilTake() : nullptr;
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
        const std::uint64_t evilStart =
            dusk::pica::profile::weatherTimers ? dusk::native::gxProfileTick() : 0;
        const std::uint64_t evilFlushStart = dusk::pica::profile::weatherTimes.flush;
        const unsigned evilQuadsStart = dusk::pica::profile::weatherTimes.quads;
#endif
        color_reg0.r = 69.0f * sp64;
        color_reg0.g = 45.0f * sp64;
        color_reg0.b = 137.0f * sp64;
        color_reg0.a = 0;

        color_reg1.r = 10;
        color_reg1.g = 0;
        color_reg1.b = 10;
        color_reg1.a = 255;

#if defined(DUSK_PICA_GAME_DRAW)
#elif TARGET_PC
        static CachedTexObjs<1> texobj;
        load_cached_tex(texobj, (ResTIMG*)tex[0], GX_TEXMAP0);
#else
        TGXTexObj texobj;
        dKyr_set_btitex(&texobj, (ResTIMG*)tex[0]);
#endif

        rot += 1.0f IF_DUSK(* dusk::game_clock::original_frames());
        MTXRotRad(rotMtx, 'Z', DEG_TO_RAD(rot));
        MTXConcat(camMtx, rotMtx, camMtx);

#if defined(DUSK_PICA_GAME_DRAW)
        // Native: lerp(C1, vertex colour, TEXC), alpha TEXA x vertex alpha;
        // C1 changes per quad, so each run of one C1 is a draw. No fog
        // (reinitGX), depth test without update.
        dnativefx::Effect fx;
        fx.map(GX_TEXMAP0, (ResTIMG*)tex[0]);
        fx.channel(true, true, color_reg0);
        fx.color(GX_TEVREG1, color_reg1);
        fx.texgens(1);
        fx.stages(1);
        fx.order(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        fx.colorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
        fx.alphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        fx.add(GX_TEVSTAGE0, true);
        fx.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        fx.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        fx.zmode(true, GX_LEQUAL, false);
        fx.cull(GX_CULL_NONE);
        fx.position(drawMtx);
#else
        GXLoadPosMtxImm(drawMtx, GX_PNMTX0);
        GXSetCurrentMtx(GX_PNMTX0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_RGBA4, 8);
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetNumChans(0);
        GXSetTevColor(GX_TEVREG0, color_reg0);
        GXSetTevColor(GX_TEVREG1, color_reg1);
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetNumTevStages(1);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A0, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        GXSetZCompLoc(GX_TRUE);
        GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
        GXSetCullMode(GX_CULL_NONE);
        GXSetClipMode(GX_CLIP_DISABLE);
        GXSetNumIndStages(0);

#if TARGET_PC
        // move color_reg0 to vtx for perf
        GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
        GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
        GXSetNumChans(1);
        GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
#endif
#endif

        dComIfG_Ccsp()->PrepareMass();

#if defined(DUSK_PICA_GAME_DRAW)
        const KyrScreenProjection projection(*dComIfGd_getViewport());
        const bool cullScreen = dComIfGd_getView()->fovy > 40.0f;
        const f32 cullMinX = mDoGph_gInf_c::getSafeMinXF() - 80.0f;
        const f32 cullMaxX = mDoGph_gInf_c::getSafeMinXF() + mDoGph_gInf_c::getSafeWidthF() + 80.0f;
        GXColor runC1 = color_reg1;
        // Per picture, not per particle: the lantern, the wolf's power-up,
        // the room and the boss lights do not change while the mist is
        // drawn (each particle read the same values).
        daPy_py_c* const evilPlayer = (daPy_py_c*)dComIfGp_getPlayer(0);
        const bool evilLantern = evilPlayer != NULL && evilPlayer->getKandelaarFlamePos() != NULL;
        const bool evilWolfPower = daPy_py_c::checkNowWolfPowerUp();
        const int evilRoom = dComIfGp_roomControl_getStayNo();
        const KyrBossLights bossLights;
        // Candidate of the A/B "weather": the same values with
        // fewer square roots (KyrBossLights::nearestOnce, and no camera
        // distance past the fade's far end).
        const bool evilOnce = KyrNativeBillboards::candidate();
        KyrNativeQuads evilQuads(fx);
        KyrNativeBillboards evilBoards(fx, camMtx, 255 / 256.0f);
        static const Vec noOffset = {0.0f, 0.0f, 0.0f};
#elif defined(DUSK_TARGET_3DS)
        namespace mist = dusk::native::mist;
        const KyrScreenProjection projection(*dComIfGd_getViewport());
        const bool cullScreen = dComIfGd_getView()->fovy > 40.0f;
        const f32 cullMinX = mDoGph_gInf_c::getSafeMinXF() - 80.0f;
        const f32 cullMaxX = mDoGph_gInf_c::getSafeMinXF() + mDoGph_gInf_c::getSafeWidthF() + 80.0f;
        const bool usePalette = nativeMistBatches();
        static mist::Batch evilBatch;
        auto& evilCount = evilBatch.count;
        evilCount = 0;
        GXColor evilReg1 = color_reg1;
        auto drawRun = [&](unsigned first, unsigned count) {
            if (!count) return;
            GXBegin(GX_QUADS, GX_VTXFMT0, u16(count * 4));
            duskNativeStreamWrite(&evilBatch.quads[first], count * sizeof(NativeWeatherQuad));
            GXEnd();
        };
        auto setEndpoint = [&](GXColor color) {
            if (!mist::sameColor(color, evilReg1)) {
                GXSetTevColor(GX_TEVREG1, color);
                evilReg1 = color;
            }
        };
        auto flushPalette = [&](unsigned end) {
            const unsigned total = evilCount;
            evilCount = end;
            if (mist::queue(evilBatch)) {
                // The copied draw has the palette only while it runs on the
                // renderer. Leave the original register value to later GX.
                setEndpoint(evilBatch.colors[end - 1]);
            } else {
                for (unsigned first = 0, next; first < end; first = next) {
                    auto color = evilBatch.colors[first];
                    for (next = first + 1; next < end && mist::sameColor(evilBatch.colors[next], color); ++next) {}
                    setEndpoint(color);
                    drawRun(first, next - first);
                }
            }
            evilCount = total - end;
            if (evilCount) {
                std::memmove(evilBatch.quads.data(), evilBatch.quads.data() + end, evilCount * sizeof(NativeWeatherQuad));
                std::memmove(evilBatch.colors.data(), evilBatch.colors.data() + end, evilCount * sizeof(GXColor));
                std::memmove(evilBatch.selectors.data(), evilBatch.selectors.data() + end, evilCount * sizeof(u16));
            }
        };
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
        if (evilJob != nullptr && g_kyrEvilJobMode == 2 && evilBoards.on) {
            kyrEvilReplayFirst(*evilJob, fx, runC1, evilQuads, evilBoards);
        } else
#endif
        for (int i = 0; i < g_env_light.field_0x1054; i++) {
            EF_EVIL_EFF* effect = &evil_packet->mEffect[i];
            camera_class* camera = (camera_class*)dComIfGp_getCamera(0);

            cXyz pos[4];
            Vec spBC, spB0;
            cXyz spA4;

            f32 temp_f30 = effect->field_0x38;

            if (effect->mStatus != 0) {
                spA4 = effect->mBasePos + effect->mPosition;

                if (!(temp_f30 > 9000.0f)) {
                    if (KYR_3DS_ELSE(cullScreen, dComIfGd_getView()->fovy > 40.0f)) {
                        Vec proj;
#if defined(DUSK_TARGET_3DS)
                        projection.xy(spA4, proj);
#else
                        mDoLib_project(&spA4, &proj);
#if TARGET_PC
                        const f32 cullMinX = mDoGph_gInf_c::getSafeMinXF() - 80.0f;
                        const f32 cullMaxX = mDoGph_gInf_c::getSafeMinXF() + mDoGph_gInf_c::getSafeWidthF() + 80.0f;
#else
                        const f32 cullMinX = -80.0f;
                        const f32 cullMaxX = FB_WIDTH + 80.0f;
#endif
#endif
                        if (!(proj.x > cullMinX) || !(proj.x < cullMaxX) ||
                            !(proj.y > -80.0f) || !(proj.y < 458.0f + 80.0f)) {
                            continue;
                        }
                    }

                    f32 sp5C;
                    f32 sp50 = 50.0f;
                    f32 sp4C = 800.0f;
#if defined(DUSK_PICA_GAME_DRAW)
                    // Past 800 (the square at or past 640,000, or NaN) the
                    // original's root is not under 800 either: 1, unrooted.
                    const f32 evilSquare = evilOnce ? camera->view.lookat.eye.abs2(spA4) : 0.0f;
                    f32 var_f31 = evilOnce && !(evilSquare < sp4C * sp4C) ? sp4C
                                                                          : camera->view.lookat.eye.abs(spA4);
#else
                    f32 var_f31 = camera->view.lookat.eye.abs(spA4);
#endif
                    if (var_f31 < sp4C) {
                        if (var_f31 < sp50) {
                            var_f31 = 0.0f;
                        } else {
                            var_f31 = (var_f31 - sp50) / (sp4C - sp50);
                            if (var_f31 < 0.0f) {
                                var_f31 = 0.0f;
                            } else if (var_f31 > 1.0f) {
                                var_f31 = 1.0f;
                            }
                            var_f31 = 1.0f - var_f31;
                            var_f31 *= var_f31;
                            var_f31 = 1.0f - var_f31;
                        }
                    } else {
                        var_f31 = 1.0f;
                    }

                    f32 sp54 = effect->field_0x24 * var_f31;
                    temp_f30 *= var_f31;
                    temp_f30 = 1.8f * temp_f30;

                    if (!(sp54 <= 0.000001f)) {
                        color_reg0.a = 255.0f * sp54;

#if defined(DUSK_PICA_GAME_DRAW)
                        f32 bosslight_dist = evilOnce ? bossLights.nearestOnce(spA4) : bossLights.nearest(spA4);
#else
                        f32 bosslight_dist = dKyr_near_bosslight_check(spA4);
#endif
                        if (bosslight_dist < 5000.0f) {
                            f32 sp34 = (1.0f - (bosslight_dist / 5000.0f));
                            sp5C = 0.1f + (0.9f * sp34 * fabsf(cM_ssin(g_Counter.mCounter0 * ((i & 7) + 601))));
                        } else {
                            sp5C = 0.0f;
                        }
                        DUSK_EACH_TICK DUSK_DESKTOP_ORIGINAL(dusk::vdt::present_addCalc, cLib_addCalc)(
                            &effect->field_0x2c, sp5C, 0.5f, 0.1f, 0.01f);

#if defined(DUSK_PICA_GAME_DRAW)
                        const bool lantern = evilLantern;
#else
                        daPy_py_c* player = (daPy_py_c*)dComIfGp_getPlayer(0);
                        const bool lantern = player != NULL && player->getKandelaarFlamePos() != NULL;
#endif
                        if (lantern) {
                            color_reg1.r = 120.0f * effect->field_0x2c;
                            color_reg1.g = 140.0f * effect->field_0x2c;
                            color_reg1.b = 165.0f * effect->field_0x2c;
                        } else {
                            color_reg1.r = 80.0f * effect->field_0x2c;
                            color_reg1.g = 130.0f * effect->field_0x2c;
                            color_reg1.b = 155.0f * effect->field_0x2c;
                        }

                        if (KYR_PICA_ELSE(evilRoom, dComIfGp_roomControl_getStayNo()) == 0 && effect->mBasePos.y < 0.0f) {
                            f32 sp48 = (1.0f - effect->mBasePos.y / -3000.0f);
                            if (sp48 > 1.0f) {
                                sp48 = 1.0f;
                            } else if (sp48 < 0.0f) {
                                sp48 = 0.0f;
                            }

                            color_reg0.a = 255.0f * sp48;
                        }

                        f32 sp2C = (f32)i / (f32)g_env_light.field_0x1054;
                        sp2C = (i & 15) / 15.0f;

                        if (KYR_PICA_ELSE(evilWolfPower, daPy_py_c::checkNowWolfPowerUp())) {
                            color_reg0.r = (int)(127.0f * fabsf(sp2C - sp64)) + 0x80;
                            color_reg0.g = 0x80;
                            color_reg0.b = (int)(127.0f * fabsf(sp2C - sp64)) + 0x80;
                            color_reg0.a = 0x23;
                        } else {
                            f32 sp28 = 0.0f;
                            if (effect->mStatus == 2) {
                                sp28 = 1.0f - effect->field_0x24;
                            }

                            color_reg0.r = (50.0f * sp28) + (15.0f * fabsf(sp2C - sp64));
                            color_reg0.g = 100.0f * sp28;
                            color_reg0.b = (115.0f * sp28) + (15.0f * fabsf(sp2C - sp64));
                        }

                        IF_NOT_DUSK(GXSetTevColor(GX_TEVREG0, color_reg0));
#if defined(DUSK_PICA_GAME_DRAW)
                        if (color_reg1.r != runC1.r || color_reg1.g != runC1.g || color_reg1.b != runC1.b ||
                            color_reg1.a != runC1.a) {
#if defined(DUSK_GAME_DIAGNOSTICS)
                            ++dusk::pica::profile::weatherTimes.evilRuns;
#endif
                            evilQuads.flush();
                            evilBoards.flush();
                            runC1 = color_reg1;
                            fx.color(GX_TEVREG1, runC1);
                        }
#elif defined(DUSK_TARGET_3DS)
                        if (usePalette && evilCount == mist::capacity) {
                            // The palette carries C1 per quad, including black.
                            // Keep the translucent order and avoid splitting an
                            // equal-color run when the queue needs the GX fallback.
                            unsigned split = evilCount;
                            while (split && mist::sameColor(evilBatch.colors[split - 1], color_reg1)) --split;
                            flushPalette(split ? split : evilCount);
                        } else if (!usePalette && !mist::sameColor(color_reg1, evilReg1)) {
                            drawRun(0, evilCount);
                            evilCount = 0;
                            setEndpoint(color_reg1);
                        }
#else
                        GXSetTevColor(GX_TEVREG1, color_reg1);
#endif

#if defined(DUSK_PICA_GAME_DRAW)
                        if (evilBoards.on) {
#if defined(__3DS__)
                            if (evilJob != nullptr) {
                                kyrEvilVerifyFirst(*evilJob, evilBoards, spA4, temp_f30, color_reg0, color_reg1, i,
                                                   effect->field_0x2c);
                            }
#endif
                            evilBoards.add(spA4, temp_f30, color_reg0);
                            continue;
                        }
#endif
                        spC8 = spA4;

                        spBC.x = -temp_f30;
                        spBC.y = temp_f30;
                        spBC.z = 0.0f;
                        cMtx_multVec(camMtx, &spBC, &spB0);
                        pos[0].x = spC8.x + spB0.x;
                        pos[0].y = spC8.y + spB0.y;
                        pos[0].z = spC8.z + spB0.z;

                        spBC.x = temp_f30;
                        spBC.y = temp_f30;
                        spBC.z = 0.0f;
                        cMtx_multVec(camMtx, &spBC, &spB0);
                        pos[1].x = spC8.x + spB0.x;
                        pos[1].y = spC8.y + spB0.y;
                        pos[1].z = spC8.z + spB0.z;

                        spBC.x = temp_f30;
                        spBC.y = -temp_f30;
                        spBC.z = 0.0f;
                        cMtx_multVec(camMtx, &spBC, &spB0);
                        pos[2].x = spC8.x + spB0.x;
                        pos[2].y = spC8.y + spB0.y;
                        pos[2].z = spC8.z + spB0.z;

                        spBC.x = -temp_f30;
                        spBC.y = -temp_f30;
                        spBC.z = 0.0f;
                        cMtx_multVec(camMtx, &spBC, &spB0);
                        pos[3].x = spC8.x + spB0.x;
                        pos[3].y = spC8.y + spB0.y;
                        pos[3].z = spC8.z + spB0.z;

#if defined(DUSK_PICA_GAME_DRAW)
                        evilQuads.add(pos, color_reg0, noOffset);
                        continue;
#elif defined(DUSK_TARGET_3DS)
                        evilBatch.quads[evilCount].set(pos, color_reg0);
                        if (usePalette) {
                            evilBatch.colors[evilCount] = color_reg1;
                            evilBatch.selectors[evilCount++] = lantern;
                        } else if (++evilCount == mist::capacity) {
                            drawRun(0, evilCount);
                            evilCount = 0;
                        }
                        continue;
#endif
#if !defined(DUSK_PICA_GAME_DRAW)
                        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
                        GXPosition3f32(pos[0].x, pos[0].y, pos[0].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, 0);
                        GXPosition3f32(pos[1].x, pos[1].y, pos[1].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0xFF, 0);
                        GXPosition3f32(pos[2].x, pos[2].y, pos[2].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0xFF, 0xFF);
                        GXPosition3f32(pos[3].x, pos[3].y, pos[3].z);
                        IF_DUSK(GXColor4u8(color_reg0.r, color_reg0.g, color_reg0.b, color_reg0.a));
                        GXTexCoord2s16(0, 0xFF);
                        GXEnd();
#endif
                    }
                }
            }
        }

#if defined(DUSK_PICA_GAME_DRAW)
        evilQuads.flush();
        evilBoards.flush();
#else
#if defined(DUSK_TARGET_3DS)
        if (usePalette && evilCount) flushPalette(evilCount);
        else drawRun(0, evilCount);
#endif
        DUSK_DESKTOP_ONLY(GXPopDebugGroup());

        J3DShape::resetVcdVatCache();
        GXSetClipMode(GX_CLIP_ENABLE);
#endif

#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
        // DLMIST: each pass's own time and its flat draws'.
        auto& mistTimes = dusk::pica::profile::weatherTimes;
        const bool mistTimed = dusk::pica::profile::weatherTimers;
        const std::uint64_t mistSecond = mistTimed ? dusk::native::gxProfileTick() : 0;
        if (mistTimed) {
            mistTimes.evilFirst += mistSecond - evilStart;
            mistTimes.evilFlushFirst += mistTimes.flush - evilFlushStart;
            mistTimes.evilFirstQuads += mistTimes.quads - evilQuadsStart;
        }
        const std::uint64_t mistFlushSecond = mistTimes.flush;
        const unsigned mistQuadsSecond = mistTimes.quads;
#endif
#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
        kyrEvilSecondJob = evilJob;
#endif
        if (!daPy_py_c::checkNowWolfPowerUp()) {
            dKyr_evil_draw2(drawMtx, tex);
        }
#if defined(DUSK_PICA_GAME_DRAW) && defined(__3DS__)
        kyrEvilSecondJob = nullptr;
        if (evilJob != nullptr && g_kyrEvilJobMode == 1) {
            kyrEvilVerifyEnd(*evilJob, !daPy_py_c::checkNowWolfPowerUp());
        }
#endif
#if defined(DUSK_PICA_GAME_DRAW) && defined(DUSK_GAME_DIAGNOSTICS)
        if (mistTimed) {
            mistTimes.evilSecond += dusk::native::gxProfileTick() - mistSecond;
            mistTimes.evilFlushSecond += mistTimes.flush - mistFlushSecond;
            mistTimes.evilSecondQuads += mistTimes.quads - mistQuadsSecond;
        }
#endif
    }
}
