#include "d/dolzel.h" // IWYU pragma: keep
#include "d/d_tick_profile.h"

#include "JSystem/J2DGraph/J2DAnimation.h"
#include "JSystem/J2DGraph/J2DGrafContext.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include "JSystem/J3DGraphBase/J3DDrawBuffer.h"
#include "SSystem/SComponent/c_bg_s_shdw_draw.h"
#include "SSystem/SComponent/c_math.h"
#include "d/d_com_inf_game.h"
#include "d/d_drawlist.h"
#include "d/d_s_play.h"
#include "m_Do/m_Do_graphic.h"
#include "m_Do/m_Do_lib.h"
#include "m_Do/m_Do_mtx.h"
#include "helpers/native_texobj.h"
#include "helpers/native_gx_free.h"
#if defined(DUSK_TARGET_3DS)
#include "../../platforms/3ds/runtime/gx_framebuffer.hpp"
#include "../../platforms/3ds/runtime/gx_copy_images.hpp"
#include "../../platforms/3ds/runtime/shadow_casters.hpp"
#include "../../platforms/3ds/runtime/shadow_floor_wire.hpp"
#include "../../platforms/3ds/runtime/kept_work.hpp"
#include "../../platforms/3ds/runtime/shadow_reuse.hpp"
extern "C" bool duskNativeCanBatchShadowFloor();
extern "C" void duskNativeStreamWrite(const void* data, unsigned size);
#include "../../platforms/3ds/runtime/perf_features.hpp"
#include "../../platforms/3ds/runtime/gx_profile.hpp"
#include "../../platforms/3ds/runtime/gpu_sync.hpp"
#include "d/actor/d_a_alink.h"
#include "helpers/native_effects.h"
#include "f_op/f_op_actor_mng.h"
#include "d/d_native_lod.h"
#include "f_pc/f_pc_name.h"
#include "JSystem/JUtility/JUTTexture.h"
#include <dolphin/gx/GXAurora.h>
#if defined(DUSK_PICA_GAME_DRAW)
#include "../../platforms/3ds/native/game_draw_api.hpp"
#include "../../platforms/3ds/runtime/presentation.hpp"
#include "../../platforms/3ds/native/image_cache.hpp"
#include "../../platforms/3ds/native/image_pack.hpp"
#include "../../platforms/3ds/native/solid_shapes.hpp"
#include "../../platforms/3ds/native/model_profile.hpp"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/J2DGraph/J2DNativeLook.h"
void mDoExt_nativeWorldFog(dusk::pica::LinearFog& fog);
#endif
#include <cstdlib>
#include <cstring>
#endif

#if TARGET_PC
#include "dusk/game_clock.h"
#include "dusk/interp/frame_interpolation.h"
#if !defined(DUSK_TARGET_3DS)
#include "dusk/logging.h"
#endif
#include "helpers/gx_helper.h"

#include "d/d_menu_collect.h"

#include "JSystem/JKernel/JKRHeap.h"

#if !defined(DUSK_TARGET_3DS)
#include <absl/container/flat_hash_map.h>
#endif
#if !defined(DUSK_TARGET_3DS)
#include <tracy/Tracy.hpp>
#endif

#if !defined(DUSK_TARGET_3DS)
#include <typeindex>
#endif

static const void* getInterpKey(const void* base, int idx) {
    return reinterpret_cast<const void*>(reinterpret_cast<uintptr_t>(base) ^ idx);
}
#endif

class dDlst_2Dm_c {
public:
    virtual void draw();

    /* 0x04 */ s16 field_0x4;
    /* 0x06 */ s16 field_0x6;
    /* 0x08 */ s16 field_0x8;
    /* 0x0A */ s16 field_0xa;
    /* 0x0C */ f32 field_0xc;
    /* 0x10 */ f32 field_0x10;
    /* 0x14 */ GXColor field_0x14;
    /* 0x18 */ GXColor field_0x18;
    /* 0x1C */ TGXTexObj field_0x1c;
    /* 0x3C */ TGXTlutObj field_0x3c;
    /* 0x48 */ s16 field_0x48;
    /* 0x4A */ s16 field_0x4a;
    /* 0x4C */ u8 field_0x4c;
    /* 0x50 */ TGXTexObj field_0x50;
    /* 0x70 */ TGXTlutObj field_0x70;
    /* 0x7C */ s16 field_0x7c;
    /* 0x7E */ s16 field_0x7e;
    /* 0x80 */ u8 field_0x80;
};

class dDlst_2DTri_c {
public:
    virtual void draw();

    /* 0x04 */ s16 field_0x4;
    /* 0x06 */ s16 field_0x6;
    /* 0x08 */ GXColor field_0x8;
    /* 0x0C */ s16 field_0xc;
    /* 0x10 */ f32 field_0x10;
    /* 0x14 */ f32 field_0x14;
};

class dDlst_2DT_c : public dDlst_base_c {
public:
    dDlst_2DT_c() {}
    virtual void draw();

    /* 0x04 */ u8* field_0x4;
    /* 0x08 */ u32 field_0x8;
    /* 0x0C */ u8 field_0xc;
    /* 0x0D */ u8 field_0xd;
    /* 0x0E */ u16 field_0xe;
    /* 0x10 */ u16 field_0x10;
    /* 0x12 */ s16 field_0x12;
    /* 0x14 */ s16 field_0x14;
    /* 0x16 */ s16 field_0x16;
    /* 0x18 */ s16 field_0x18;
    /* 0x1C */ f32 field_0x1c;
    /* 0x20 */ f32 field_0x20;
    /* 0x24 */ f32 field_0x24;
    /* 0x28 */ f32 field_0x28;
};

class dDlst_2DPoint_c {
public:
    virtual void draw();

    /* 0x04 */ s16 field_0x4;
    /* 0x06 */ s16 field_0x6;
    /* 0x08 */ GXColor field_0x8;
    /* 0x0C */ u8 field_0xc;
};

class dDlst_2DMt_tex_c {
public:
    u8 check() { return field_0x0; }
    int getCI() { return mCI; }
    TGXTexObj* getTexObj() { return &mTexObj; }
    TGXTlutObj* getTlutObj() { return &mTlutObj; }
    GXColor* getColor() { return &mColor; }
    f32 getS() { return mS; }
    f32 getT() { return mT; }
    f32 getSw() { return mSw; }
    f32 getTw() { return mTw; }

    /* 0x00 */ u8 field_0x0;
    /* 0x01 */ u8 mCI;
    /* 0x04 */ TGXTexObj mTexObj;
    /* 0x24 */ TGXTlutObj mTlutObj;
    /* 0x30 */ GXColor mColor;
    /* 0x34 */ f32 mS;
    /* 0x38 */ f32 mT;
    /* 0x3C */ f32 mSw;
    /* 0x40 */ f32 mTw;
};

class dDlst_2DMt_c {
public:
    virtual void draw();

    /* 0x04 */ u8 field_0x4;
    /* 0x08 */ dDlst_2DMt_tex_c* field_0x8;
    /* 0x0C */ s16 field_0xc;
    /* 0x0E */ s16 field_0xe;
    /* 0x10 */ s16 field_0x10;
    /* 0x12 */ s16 field_0x12;
};

class dDlst_2DM_c {
public:
    virtual void draw();

    /* 0x04 */ s16 field_0x4;
    /* 0x06 */ s16 field_0x6;
    /* 0x08 */ s16 field_0x8;
    /* 0x0A */ s16 field_0xa;
    /* 0x0C */ u8 field_0xc;
    /* 0x0D */ GXColor field_0xd;
    /* 0x11 */ GXColor field_0x11;
    /* 0x18 */ void* field_0x18;
    /* 0x1C */ u8 field_0x1c;
    /* 0x1E */ u16 field_0x1e;
    /* 0x20 */ u16 field_0x20;
    /* 0x22 */ s16 field_0x22;
    /* 0x24 */ s16 field_0x24;
    /* 0x28 */ void* field_0x28;
    /* 0x2C */ u8 field_0x2c;
    /* 0x2E */ u16 field_0x2e;
    /* 0x30 */ u16 field_0x30;
    /* 0x32 */ s16 field_0x32;
    /* 0x34 */ s16 field_0x34;
};

class ShdwDrawPoly_c : public cBgS_ShdwDraw {
public:
    virtual ~ShdwDrawPoly_c() {}

    void setCenter(cXyz* center) { mCenter = center; }
    cXyz* getCenter() { return mCenter; }
    void setLightVec(cXyz* lightVec) { mLightVec = lightVec; }
    cXyz* getLightVec() { return mLightVec; }
    void setPoly(dDlst_shadowPoly_c* poly) { mPoly = poly; }
    dDlst_shadowPoly_c* getPoly() { return mPoly; }

    /* 0x34 */ cXyz* mCenter;
    /* 0x38 */ cXyz* mLightVec;
    /* 0x3c */ dDlst_shadowPoly_c* mPoly;
};

#if defined(DUSK_PICA_GAME_DRAW)
namespace {
// The two-texture 2D draws (dDlst_2DM_c, dDlst_2Dm_c, dDlst_2DMt_c) send one
// coordinate per texture with each corner. A corner carries one coordinate
// here, so each texture's coordinate is generated from the corner's unit
// position (0 or 1 along each side) by a 2x4 matrix: on these axis-aligned
// quads every coordinate is a + u * b, exactly the values the original sent.
struct UnitCoordinates {
    f32 rows[2][4];
    void set(f32 s0, f32 t0, f32 s1, f32 t1) {
        rows[0][0] = s1 - s0; rows[0][1] = 0.0f; rows[0][2] = 0.0f; rows[0][3] = s0;
        rows[1][0] = 0.0f; rows[1][1] = t1 - t0; rows[1][2] = 0.0f; rows[1][3] = t0;
    }
};
// The quad's corners in the original's order, with unit coordinates.
void unitQuad(j2dnative::Mesh<4>& mesh, f32 x0, f32 y0, f32 x1, f32 y1) {
    mesh.clear();
    mesh.pos(x0, y0);
    mesh.st(0.0f, 0.0f);
    mesh.pos(x1, y0);
    mesh.st(1.0f, 0.0f);
    mesh.pos(x1, y1);
    mesh.st(1.0f, 1.0f);
    mesh.pos(x0, y1);
    mesh.st(0.0f, 1.0f);
}
}  // namespace
#endif

void dDlst_window_c::setViewPort(f32 xOrig, f32 yOrig, f32 width, f32 height, f32 nearZ, f32 farZ) {
    mViewport.x_orig = xOrig;
    mViewport.y_orig = yOrig;
    mViewport.width = width;
    mViewport.height = height;
    mViewport.near_z = nearZ;
    mViewport.far_z = farZ;
}

void dDlst_window_c::setScissor(f32 xOrig, f32 yOrig, f32 width, f32 height) {
    mViewport.scissor.x_orig = xOrig;
    mViewport.scissor.y_orig = yOrig;
    mViewport.scissor.width = width;
    mViewport.scissor.height = height;
}

void dDlst_2DTri_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    f32 f4;
    f32 f5;
    f32 f2 = cM_scos(field_0xc);
    f32 f3 = cM_ssin(field_0xc);
    s16 x[3];
    s16 y[3];
    int r8 = 0;
    for (int i = 0; i < 3; i++) {
        f4 = field_0x10 * cM_ssin(r8);
        f5 = field_0x14 * cM_scos(r8);
        x[i] = field_0x4 + s16(f4 * f2 + f5 * f3);
        y[i] = field_0x6 + s16(f5 * f2 - f4 * f3);
        r8 -= 0x5555;
    }
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // Material colour, PASSCLR, blended, through the identity position.
        j2dnative::Look look;
        look.channel(false, false, field_0x8);
        look.stages(1);
        look.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        look.tevOp(0, GX_PASSCLR);
        look.panePixel();
        look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        j2dnative::Mesh<3> mesh;
        for (int i = 0; i < 3; i++) {
            mesh.pos(x[i], y[i]);
        }
        mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::triangles);
    }
#else
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetChanMatColor(GX_COLOR0A0, field_0x8);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3s16(x[0], y[0], 0);
    GXPosition3s16(x[1], y[1], 0);
    GXPosition3s16(x[2], y[2], 0);
    GXEnd();
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}

void dDlst_2DQuad_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // Material colour, PASSCLR, blended; GX_S16 positions.
        j2dnative::Look look;
        look.channel(false, false, mColor);
        look.stages(1);
        look.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        look.tevOp(0, GX_PASSCLR);
        look.panePixel();
        look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        j2dnative::Mesh<4> mesh;
        mesh.pos(s16((s32)mPosX), s16((s32)mPosY));
        mesh.pos(s16((s32)mSizeX), s16((s32)mPosY));
        mesh.pos(s16((s32)mSizeX), s16((s32)mSizeY));
        mesh.pos(s16((s32)mPosX), s16((s32)mSizeY));
        mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
    }
#else
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetChanMatColor(GX_COLOR0A0, mColor);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3s16((s32)mPosX, (s32)mPosY, 0);
    GXPosition3s16((s32)mSizeX, (s32)mPosY, 0);
    GXPosition3s16((s32)mSizeX, (s32)mSizeY, 0);
    GXPosition3s16((s32)mPosX, (s32)mSizeY, 0);
    GXEnd();
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}

void dDlst_2DPoint_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // The PICA has no points: the point as the square it covers
        // (GXSetPointSize is in sixths of a pixel; 2D units are pixels).
        j2dnative::Look look;
        look.channel(false, false, field_0x8);
        look.stages(1);
        look.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        look.tevOp(0, GX_PASSCLR);
        look.panePixel();
        look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        const f32 half = field_0xc / 12.0f;
        const f32 x = field_0x4, y = field_0x6;
        j2dnative::Mesh<4> mesh;
        mesh.pos(x - half, y - half);
        mesh.pos(x + half, y - half);
        mesh.pos(x + half, y + half);
        mesh.pos(x - half, y + half);
        mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
    }
#else
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSetChanMatColor(GX_COLOR0A0, field_0x8);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
    GXSetPointSize(field_0xc, GX_TO_ZERO);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);
    GXBegin(GX_POINTS, GX_VTXFMT0, 1);
    GXPosition3s16(field_0x4, field_0x6, 0);
    GXEnd();
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}

void dDlst_2DT_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    static GXColor l_color = {0xFF, 0xFF, 0xFF, 0xE0};
    f32 var5 = field_0xe;
    f32 var6 = field_0x10;
    f32 var11 = (field_0x16 - field_0x12) * 0.5f / field_0x24;
    f32 var12 = (field_0x18 - field_0x14) * 0.5f / field_0x28;
    u16 var1 = (field_0x1c - var11) / var5 * 32768.0f;
    u16 var2 = (field_0x20 - var12) / var6 * 32768.0f;
    u16 var3 = (field_0x1c + var11) / var5 * 32768.0f;
    u16 var4 = (field_0x20 + var12) / var6 * 32768.0f;

#if defined(DUSK_PICA_GAME_DRAW)
    {
        // One MODULATE stage of the image and the material colour (white,
        // alpha field_0xd); no blend, no depth, alpha always, no fog.
        GXTexObj tex;
        dtexobj::init(&tex, field_0x4, field_0xe, field_0x10, field_0xc, GX_CLAMP, GX_CLAMP, GX_FALSE);
        dtexobj::initLOD(&tex, GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        const GXColor color = {0xFF, 0xFF, 0xFF, field_0xd};
        j2dnative::Look look;
        look.channel(false, false, color);
        look.texgens(1);
        look.map(0, &tex);
        look.stages(1);
        look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        look.tevOp(0, GX_MODULATE);
        look.panePixel();
        look.zmode(false, GX_ALWAYS, false);
        look.blend(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_SET);
        look.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
        look.cull(GX_CULL_NONE);
        const f32 k = 1.0f / 32768.0f;  // GX_U16, 15 fraction bits
        j2dnative::Mesh<4> mesh;
        mesh.pos(field_0x12, field_0x14);
        mesh.st(var1 * k, var2 * k);
        mesh.pos(field_0x16, field_0x14);
        mesh.st(var3 * k, var2 * k);
        mesh.pos(field_0x16, field_0x18);
        mesh.st(var3 * k, var4 * k);
        mesh.pos(field_0x12, field_0x18);
        mesh.st(var1 * k, var4 * k);
        mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
    }
#else
    TGXTexObj tex;
    GXInitTexObj(&tex, field_0x4, field_0xe, field_0x10, (GXTexFmt)field_0xc, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&tex, GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, 0, 0, GX_ANISO_1);
    GXLoadTexObj(&tex, GX_TEXMAP0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBX8, 0xf);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    l_color.a = field_0xd;
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetZCompLoc(GX_FALSE);
    GXSetZMode(GX_DISABLE, GX_ALWAYS, GX_DISABLE);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ZERO, GX_BL_ZERO, GX_LO_SET);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, g_clearColor);
    GXSetCullMode(GX_CULL_NONE);
    GXSetDither(GX_TRUE);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetChanMatColor(GX_COLOR0A0, l_color);
    GXSetClipMode(GX_CLIP_DISABLE);
    GXSetCurrentMtx(GX_PNMTX0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3s16((s32)field_0x12, (s32)field_0x14, 0);
    GXColor1u32(0xffffffff);
    GXTexCoord2u16(var1, var2);
    GXPosition3s16((s32)field_0x16, (s32)field_0x14, 0);
    GXColor1u32(0xffffffff);
    GXTexCoord2u16(var3, var2);
    GXPosition3s16((s32)field_0x16, (s32)field_0x18, 0);
    GXColor1u32(0xffffffff);
    GXTexCoord2u16(var3, var4);
    GXPosition3s16((s32)field_0x12, (s32)field_0x18, 0);
    GXColor1u32(0xffffffff);
    GXTexCoord2u16(var1, var4);
    GXEnd();
    GXSetClipMode(GX_CLIP_ENABLE);
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}

void dDlst_2DT2_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    // No channel; C1..C0 by the texture (alpha A0, or A1..A0 by its alpha);
    // blended, no depth, alpha > 0, no fog, no culling.
    j2dnative::Look look;
    look.noChannel();
    look.color(GX_TEVREG0, field_0x3c);
    look.color(GX_TEVREG1, field_0x40);
    look.texgens(1);
    look.map(0, mDoLib_nativeTexObjImage(&mTexObj));
    look.stages(1);
    look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    look.colorIn(0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    if (field_0x46) {
        look.alphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    } else {
        look.alphaIn(0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    }
    look.add(0);
    look.panePixel();
    look.zmode(false, GX_ALWAYS, false);
    look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    look.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    look.cull(GX_CULL_NONE);
    j2dnative::Mesh<16> mesh;
#define D2T2_BEGIN(count) mesh.clear()
#define D2T2_POS(x, y) mesh.pos(x, y)
#define D2T2_ST(s, t) mesh.st(s, t)
#define D2T2_END() mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads)
#else
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XY, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA6, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXLoadTexObj(&mTexObj, GX_TEXMAP0);
    GXSetNumChans(0);
    GXSetTevColor(GX_TEVREG0, field_0x3c);
    GXSetTevColor(GX_TEVREG1, field_0x40);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumTevStages(1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    if (field_0x46) {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    } else {
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    }
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetZCompLoc(GX_FALSE);
    GXSetZMode(GX_DISABLE, GX_ALWAYS, GX_DISABLE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, g_clearColor);
    GXSetCullMode(GX_CULL_NONE);
    GXSetDither(GX_TRUE);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetClipMode(GX_CLIP_DISABLE);
    GXSetCurrentMtx(GX_PNMTX0);
#define D2T2_BEGIN(count) GXBegin(GX_QUADS, GX_VTXFMT0, count)
#define D2T2_POS(x, y) GXPosition2f32(x, y)
#define D2T2_ST(s, t) GXTexCoord2f32(s, t)
#define D2T2_END() GXEnd()
#endif
    f32 f31 = field_0x24 + field_0x2c;
    f32 f30 = field_0x28 + field_0x30;
    if (field_0x44 && field_0x45) {
        f32 f29 = field_0x24 + field_0x2c * 0.5f;
        f32 f28 = field_0x28 + field_0x30 * 0.5f;
        f32 f27;
        f32 f26;
        if (mScaleX == 0.0f) {
            f27 = 0.0f;
            f26 = 0.0f;
        } else {
            f27 = 1.0f - 1.0f / mScaleX;
            f26 = 1.0f;
        }
        f32 f25;
        f32 f24;
        if (mScaleY == 0.0f) {
            f25 = 0.0f;
            f24 = 0.0f;
        } else {
            f25 = 1.0f - 1.0f / mScaleY;
            f24 = 1.0f;
        }
        D2T2_BEGIN(16);
        D2T2_POS(field_0x24, field_0x28);
        D2T2_ST(f27, f25);
        D2T2_POS(f29, field_0x28);
        D2T2_ST(f26, f25);
        D2T2_POS(f29, f28);
        D2T2_ST(f26, f24);
        D2T2_POS(field_0x24, f28);
        D2T2_ST(f27, f24);
        D2T2_POS(f29, field_0x28);
        D2T2_ST(f26, f25);
        D2T2_POS(f31, field_0x28);
        D2T2_ST(f27, f25);
        D2T2_POS(f31, f28);
        D2T2_ST(f27, f24);
        D2T2_POS(f29, f28);
        D2T2_ST(f26, f24);
        D2T2_POS(field_0x24, f28);
        D2T2_ST(f27, f24);
        D2T2_POS(f29, f28);
        D2T2_ST(f26, f24);
        D2T2_POS(f29, f30);
        D2T2_ST(f26, f25);
        D2T2_POS(field_0x24, f30);
        D2T2_ST(f27, f25);
        D2T2_POS(f29, f28);
        D2T2_ST(f26, f24);
        D2T2_POS(f31, f28);
        D2T2_ST(f27, f24);
        D2T2_POS(f31, f30);
        D2T2_ST(f27, f25);
        D2T2_POS(f29, f30);
        D2T2_ST(f26, f25);
        D2T2_END();
    } else if (field_0x44) {
        f32 f28 = field_0x24 + field_0x2c * 0.5f;
        f32 f29;
        f32 f27;
        if (mScaleX == 0.0f) {
            f29 = 0.0f;
            f27 = 0.0f;
        } else {
            f29 = 1.0f - 1.0f / mScaleX;
            f27 = 1.0f;
        }
        f32 f24;
        f32 stack_38;
        if (mScaleY == 0.0f) {
            f24 = 1.0f;
            stack_38 = 1.0f;
        } else {
            f24 = 0.5f - (1.0f / mScaleY) * 0.5f;
            stack_38 = (1.0f / mScaleY) * 0.5f + 0.5f;
        }
        D2T2_BEGIN(8);
        D2T2_POS(field_0x24, field_0x28);
        D2T2_ST(f29, f24);
        D2T2_POS(f28, field_0x28);
        D2T2_ST(f27, f24);
        D2T2_POS(f28, f30);
        D2T2_ST(f27, 1.0f);
        D2T2_POS(field_0x24, f30);
        D2T2_ST(f29, 1.0f);
        D2T2_POS(f28, field_0x28);
        D2T2_ST(f27, f24);
        D2T2_POS(f31, field_0x28);
        D2T2_ST(f29, f24);
        D2T2_POS(f31, f30);
        D2T2_ST(f29, 1.0f);
        D2T2_POS(f28, f30);
        D2T2_ST(f27, 1.0f);
        D2T2_END();
    } else if (field_0x45) {
        f32 f24 = field_0x28 + 0.5f * field_0x30;
        f32 f25;
        f32 f26;
        if (mScaleX == 0.0f) {
            f25 = 1.0f;
            f26 = 1.0f;
        } else {
            f25 = 0.5f - (1.0f / mScaleX * 0.5f);
            f26 = 0.5f + (1.0f / mScaleX * 0.5f);
        }
        f32 f27;
        f32 f28;
        if (mScaleY == 0.0f) {
            f27 = 0.0f;
            f28 = 0.0f;
        } else {
            f27 = 1.0f - 1.0f / mScaleY;
            f28 = 1.0f;
        }
        D2T2_BEGIN(8);
        D2T2_POS(field_0x24, field_0x28);
        D2T2_ST(f25, f27);
        D2T2_POS(f31, field_0x28);
        D2T2_ST(f26, f27);
        D2T2_POS(f31, f24);
        D2T2_ST(f26, f28);
        D2T2_POS(field_0x24, f24);
        D2T2_ST(f25, f28);
        D2T2_POS(field_0x24, f24);
        D2T2_ST(f25, f28);
        D2T2_POS(f31, f24);
        D2T2_ST(f26, f28);
        D2T2_POS(f31, f30);
        D2T2_ST(f26, f27);
        D2T2_POS(field_0x24, f30);
        D2T2_ST(f25, f27);
        D2T2_END();
    } else {
        f32 f24;
        f32 f25;
        if (mScaleX == 0.0f) {
            f24 = 0.0f;
            f25 = 0.0f;
        } else {
            f24 = 0.5f - (1.0f / mScaleX * 0.5f);
            f25 = 0.5f + (1.0f / mScaleX * 0.5f);
        }
        f32 f26;
        f32 f27;
        if (mScaleY == 0.0f) {
            f26 = 0.0f;
            f27 = 0.0f;
        } else {
            f26 = 0.5f - (1.0f / mScaleY * 0.5f);
            f27 = 0.5f + (1.0f / mScaleY * 0.5f);
        }
        D2T2_BEGIN(4);
        D2T2_POS(field_0x24, field_0x28);
        D2T2_ST(f24, f26);
        D2T2_POS(f31, field_0x28);
        D2T2_ST(f25, f26);
        D2T2_POS(f31, f30);
        D2T2_ST(f25, f27);
        D2T2_POS(field_0x24, f30);
        D2T2_ST(f24, f27);
        D2T2_END();
    }
#undef D2T2_BEGIN
#undef D2T2_POS
#undef D2T2_ST
#undef D2T2_END
    DUSK_GX_ONLY(GXSetClipMode(GX_CLIP_ENABLE));
    dComIfGp_getCurrentGrafPort()->setup2D();
}

ATTRIBUTE_ALIGN(32) static u8 l_frontZMat[] = {
    0x61, 0x40, 0x00, 0x00, 0x07, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x40, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_frontNoZSubMat[] = {
    0x61, 0x40, 0x00, 0x00, 0x06, 0x61, 0x41, 0x00, 0x09, 0x35, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static Vec l_shadowVolPos[] = {
    {-1.0f, -1.0f, 0.0f}, {-1.0f, -1.0f, -300.0f}, {-1.0f, 1.0f, 0.0f}, {-1.0f, 1.0f, -300.0f},
    {1.0f, -1.0f, 0.0f},  {1.0f, -1.0f, -300.0f},  {1.0f, 1.0f, 0.0f},  {1.0f, 1.0f, -300.0f},
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowVolDL[] = {
    0x80, 0x00, 0x18, 0x06, 0x02, 0x03, 0x07, 0x00, 0x04, 0x05, 0x01, 0x06, 0x04, 0x00, 0x02,
    0x07, 0x05, 0x04, 0x06, 0x03, 0x01, 0x05, 0x07, 0x02, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowProjMat[] = {
    0x61, 0x28, 0x38, 0x03, 0xC0, 0x61, 0xC0, 0x08, 0xFF, 0xFF, 0x61, 0xC1, 0x08, 0xE6, 0x70,
    0x61, 0x43, 0x00, 0x00, 0x01, 0x61, 0x40, 0x00, 0x00, 0x07, 0x61, 0x41, 0x00, 0x04, 0xAD,
    0x61, 0xF3, 0x64, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x01, 0x10,
    0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x00, 0x61, 0x00, 0x00, 0x40, 0x01, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowVolMat[] = {
    0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xFC, 0x61, 0xC1, 0x08, 0xFF, 0x90,
    0x61, 0x43, 0x00, 0x00, 0x41, 0x61, 0x40, 0x00, 0x00, 0x0D, 0x61, 0x41, 0x00, 0x01, 0x35,
    0x61, 0xF3, 0x7F, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x80, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_clearMat[] = {
    0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xFF, 0x61, 0xC1, 0x08, 0xFF, 0xA0,
    0x61, 0x40, 0x00, 0x00, 0x06, 0x61, 0x41, 0x00, 0x00, 0x14, 0x61, 0xF3, 0x7F, 0x00, 0x00,
    0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x09, 0x00,
    0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_frontMat[] = {
    0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xFF, 0x61, 0xC1, 0x08, 0xFF, 0x90,
    0x61, 0x43, 0x00, 0x00, 0x41, 0x61, 0x40, 0x00, 0x00, 0x07, 0x61, 0x41, 0x00, 0x01, 0x15,
    0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x09, 0x00,
    0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x40, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_backSubMat[] = {
    0x61, 0x41, 0x00, 0x09, 0x35, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10,
    0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x80, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static Vec l_simpleShadowPos[] = {
    {0.0f, -1.0f, 0.0f},   {0.0f, 0.0f, 0.0f},   {1.0f, -1.0f, -1.0f}, {1.0f, 0.0f, -1.0f},
    {-1.0f, -1.0f, -1.0f}, {-1.0f, 0.0f, -1.0f}, {-1.0f, -1.0f, 1.0f}, {-1.0f, 0.0f, 1.0f},
    {1.0f, -1.0f, 1.0f},   {1.0f, 0.0f, 1.0f},   {-1.0f, 1.0f, -1.0f}, {1.0f, 1.0f, -1.0f},
    {1.0f, 1.0f, 1.0f},    {-1.0f, 1.0f, 1.0f},
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowVolumeDL[] = {
    0x98, 0x00, 0x05, 0x03, 0x09, 0x01, 0x07, 0x05, 0x98, 0x00, 0x05, 0x04, 0x06, 0x00, 0x08,
    0x02, 0x98, 0x00, 0x04, 0x04, 0x05, 0x06, 0x07, 0x98, 0x00, 0x04, 0x02, 0x03, 0x04, 0x05,
    0x98, 0x00, 0x04, 0x08, 0x09, 0x02, 0x03, 0x98, 0x00, 0x04, 0x06, 0x07, 0x08, 0x09, 0x98,
    0x00, 0x03, 0x01, 0x05, 0x03, 0x98, 0x00, 0x03, 0x00, 0x02, 0x04, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowSealTexDL[] = {
    0x61, 0x28, 0x38, 0x03, 0xC0, 0x61, 0x40, 0x00, 0x00, 0x06, 0x61, 0x41, 0x00, 0x06, 0x15,
    0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x10, 0x09, 0x00,
    0x00, 0x00, 0x00, 0x61, 0x00, 0x00, 0x40, 0x01, 0x80, 0x00, 0x04, 0x0A, 0x00, 0x00, 0x0B,
    0x01, 0x00, 0x0C, 0x01, 0x01, 0x0D, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowSealTex2DL[] = {
    0x61, 0x28, 0x38, 0x03, 0xC0, 0x61, 0x40, 0x00, 0x00, 0x06, 0x61, 0x41, 0x00, 0x06, 0x15,
    0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x10, 0x09, 0x00,
    0x00, 0x00, 0x00, 0x61, 0x00, 0x00, 0x40, 0x01, 0x80, 0x00, 0x04, 0x0A, 0x00, 0x00, 0x0B,
    0x02, 0x00, 0x0C, 0x02, 0x01, 0x0D, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

ATTRIBUTE_ALIGN(32) static u8 l_shadowSealDL[] = {
    0x10, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00, 0x05, 0x00, 0x10, 0x00, 0x00, 0x10, 0x10, 0x00,
    0x00, 0x05, 0x00, 0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xFF, 0x61, 0xC1,
    0x08, 0xFF, 0xB0, 0x61, 0x40, 0x00, 0x00, 0x06, 0x61, 0x41, 0x00, 0x06, 0xED, 0x10, 0x00,
    0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10, 0x09, 0x00, 0x00, 0x00,
    0x01, 0x61, 0x00, 0x00, 0x40, 0x10, 0x80, 0x00, 0x04, 0x0A, 0x0B, 0x0C, 0x0D, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

dDlst_2DT2_c::dDlst_2DT2_c() {
    field_0x40 = COMPOUND_LITERAL(GXColor){0, 0, 0, 0};
}

void dDlst_2DT2_c::init(ResTIMG* i_timg, f32 param_1, f32 param_2, f32 param_3, f32 param_4,
                        u8 param_5, u8 param_6, u8 param_7, f32 i_scaleX, f32 i_scaleY) {
    mDoLib_setResTimgObj(i_timg, &mTexObj, 0, NULL);
    field_0x24 = param_1;
    field_0x28 = param_2;
    field_0x2c = param_3;
    field_0x30 = param_4;
    mScaleX = i_scaleX;
    mScaleY = i_scaleY;
    field_0x3c = COMPOUND_LITERAL(GXColor){0, 0, 0, 255};

    field_0x44 = param_6;
    // The object's wrap modes are the image's (mDoLib_setResTimgObj).
    if (field_0x44 != 0 && DUSK_GX_PORT(GXGetTexObjWrapS(&mTexObj), i_timg->wrapS) == 2) {
        field_0x44 = 0;
    }

    field_0x45 = param_7;
    if (field_0x45 != 0 && DUSK_GX_PORT(GXGetTexObjWrapT(&mTexObj), i_timg->wrapT) == 2) {
        field_0x45 = 0;
    }

    field_0x46 = param_5;
}

void dDlst_2DM_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    s16 r31 = field_0x22;
    s16 r30 = field_0x24;
    int r29 = field_0x22 + 256.0f;
    int r28 = field_0x24 + 256.0f;
    f32 f4 = 256.0f / field_0x2e;
    f32 f3 = 256.0f / field_0x30;
    int r27 = field_0x32 * f4;
    int r26 = field_0x34 * f3;
    s16 r25 = r27 + s16(field_0x1e * f4);
    s16 r24 = r26 + s16(field_0x20 * f3);
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // C1..C0 by texture 0, times texture 1 (alpha likewise); no channel;
        // blended. GX_S16 coordinates with 8 fraction bits.
        GXTexObj tex[2];
        dtexobj::init(&tex[0], field_0x18, field_0x1e, field_0x20, field_0x1c, GX_CLAMP, GX_CLAMP, GX_FALSE);
        dtexobj::initLOD(&tex[0], GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        const GXTexWrapMode wrap = field_0xc ? GX_REPEAT : GX_CLAMP;
        dtexobj::init(&tex[1], field_0x28, field_0x2e, field_0x30, field_0x2c, wrap, wrap, GX_FALSE);
        dtexobj::initLOD(&tex[1], GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, GX_FALSE, GX_FALSE, GX_ANISO_1);
        const f32 k = 1.0f / 256.0f;
        UnitCoordinates coord[2];
        coord[0].set(r31 * k, r30 * k, s16(r29) * k, s16(r28) * k);
        coord[1].set(s16(r27) * k, s16(r26) * k, r25 * k, r24 * k);
        j2dnative::Look look;
        look.noChannel();
        look.color(GX_TEVREG0, field_0xd);
        look.color(GX_TEVREG1, field_0x11);
        look.texgen(0, GX_TG_MTX2x4, GX_TG_TEX0, coord[0].rows);
        look.texgen(1, GX_TG_MTX2x4, GX_TG_TEX0, coord[1].rows);
        look.map(0, &tex[0]);
        look.map(1, &tex[1]);
        look.stages(2);
        look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        look.colorIn(0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        look.alphaIn(0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        look.add(0);
        look.order(1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
        look.colorIn(1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
        look.alphaIn(1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
        look.add(1);
        look.panePixel();
        look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        j2dnative::Mesh<4> mesh;
        unitQuad(mesh, field_0x4, field_0x6, field_0x8, field_0xa);
        // The position matrix the 2D context left loaded (setup2D).
        mesh.draw(look, j2dnative::position(), j2dnative::Primitive::quads);
    }
#else
    TGXTexObj tex[2];
    void** stack_1c = &field_0x18;
    GXInitTexObj(&tex[0], field_0x18, field_0x1e, field_0x20, GXTexFmt(field_0x1c), GX_CLAMP, GX_CLAMP, 0);
    GXInitTexObjLOD(&tex[0], GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, 0, 0, GX_ANISO_1);
    GXTexWrapMode wrap = field_0xc ? GX_REPEAT : GX_CLAMP;
    GXInitTexObj(&tex[1], field_0x28, field_0x2e, field_0x30, GXTexFmt(field_0x2c), wrap, wrap, 0);
    GXInitTexObjLOD(&tex[1], GX_LINEAR, GX_LINEAR, 0.0, 0.0, 0.0, 0, 0, GX_ANISO_1);
    GXLoadTexObj(&tex[0], GX_TEXMAP0);
    GXLoadTexObj(&tex[1], GX_TEXMAP1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
    GXSetNumChans(0);
    GXSetTevColor(GX_TEVREG0, field_0xd);
    GXSetTevColor(GX_TEVREG1, field_0x11);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3s16((s32)field_0x4, (s32)field_0x6, 0);
    GXTexCoord2s16(r31, r30);
    GXTexCoord2s16(r27, r26);
    GXPosition3s16((s32)field_0x8, (s32)field_0x6, 0);
    GXTexCoord2s16(r29, r30);
    GXTexCoord2s16(r25, r26);
    GXPosition3s16((s32)field_0x8, (s32)field_0xa, 0);
    GXTexCoord2s16(r29, r28);
    GXTexCoord2s16(r25, r24);
    GXPosition3s16((s32)field_0x4, (s32)field_0xa, 0);
    GXTexCoord2s16(r31, r28);
    GXTexCoord2s16(r27, r24);
    GXEnd();
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}


void dDlst_2Dm_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    s16 r31 = field_0x48;
    s16 r30 = field_0x4a;
    int r29 = field_0x48 + 256.0f;
    int r28 = field_0x4a + 256.0f;
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // As dDlst_2DM_c with texture records (dtexobj). This class is never
        // constructed in this game; indexed images with their own TLUT record
        // have no native map here and are refused.
        if (field_0x4c || field_0x80) {
            return;
        }
        f32 f31 = field_0xc * 256.0f / dtexobj::width(&field_0x50);
        f32 f30 = field_0x10 * 256.0f / dtexobj::height(&field_0x50);
        int r27 = field_0x7c * f31;
        int r26 = field_0x7e * f30;
        s16 r25 = r27 + s16(f31 * dtexobj::width(&field_0x1c));
        s16 r24 = r26 + s16(f30 * dtexobj::height(&field_0x1c));
        const f32 k = 1.0f / 256.0f;
        UnitCoordinates coord[2];
        coord[0].set(r31 * k, r30 * k, s16(r29) * k, s16(r28) * k);
        coord[1].set(s16(r27) * k, s16(r26) * k, r25 * k, r24 * k);
        j2dnative::Look look;
        look.noChannel();
        look.color(GX_TEVREG0, field_0x14);
        look.color(GX_TEVREG1, field_0x18);
        look.texgen(0, GX_TG_MTX2x4, GX_TG_TEX0, coord[0].rows);
        look.texgen(1, GX_TG_MTX2x4, GX_TG_TEX0, coord[1].rows);
        look.map(0, &field_0x1c);
        look.map(1, &field_0x50);
        look.stages(2);
        look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
        look.colorIn(0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
        look.alphaIn(0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
        look.add(0);
        look.order(1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
        look.colorIn(1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
        look.alphaIn(1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
        look.add(1);
        look.panePixel();
        look.alphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
        look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        j2dnative::Mesh<4> mesh;
        unitQuad(mesh, field_0x4, field_0x6, field_0x8, field_0xa);
        mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
    }
#else
    f32 f31 = field_0xc * 256.0f / GXGetTexObjWidth(&field_0x50);
    f32 f30 = field_0x10 * 256.0f / GXGetTexObjHeight(&field_0x50);
    int r27 = field_0x7c * f31;
    int r26 = field_0x7e * f30;
    s16 r25 = r27 + s16(f31 * GXGetTexObjWidth(&field_0x1c));
    s16 r24 = r26 + s16(f30 * GXGetTexObjHeight(&field_0x1c));
    TGXTexObj* stack_18 = &field_0x1c;
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBA4, 8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBA4, 8);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX1, GX_DIRECT);
    GXLoadTexObj(&field_0x1c, GX_TEXMAP0);
    if (field_0x4c) {
        GXLoadTlut(&field_0x3c, GXGetTexObjTlut(&field_0x1c));
    }
    GXLoadTexObj(&field_0x50, GX_TEXMAP1);
    if (field_0x80) {
        GXLoadTlut(&field_0x70, GXGetTexObjTlut(&field_0x50));
    }
    GXSetNumChans(0);
    GXSetTevColor(GX_TEVREG0, field_0x14);
    GXSetTevColor(GX_TEVREG1, field_0x18);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX1, GX_IDENTITY);
    GXSetNumTevStages(2);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_C1, GX_CC_C0, GX_CC_TEXC, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_A1, GX_CA_A0, GX_CA_TEXA, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    GXSetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_CPREV, GX_CC_ZERO);
    GXSetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_TEXA, GX_CA_APREV, GX_CA_ZERO);
    GXSetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
    GXLoadPosMtxImm(cMtx_getIdentity(), GX_PNMTX0);
    GXSetCurrentMtx(0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3s16((s32)field_0x4, (s32)field_0x6, 0);
    GXTexCoord2s16(r31, r30);
    GXTexCoord2s16(r27, r26);
    GXPosition3s16((s32)field_0x8, (s32)field_0x6, 0);
    GXTexCoord2s16(r29, r30);
    GXTexCoord2s16(r25, r26);
    GXPosition3s16((s32)field_0x8, (s32)field_0xa, 0);
    GXTexCoord2s16(r29, r28);
    GXTexCoord2s16(r25, r24);
    GXPosition3s16((s32)field_0x4, (s32)field_0xa, 0);
    GXTexCoord2s16(r31, r28);
    GXTexCoord2s16(r27, r24);
    GXEnd();
#endif
    dComIfGp_getCurrentGrafPort()->setup2D();
}


void dDlst_2DMt_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        // Up to three textures, each times its colour register, summed; no
        // channel; blended. This class is never constructed in this game;
        // indexed images with their own TLUT record are refused.
        j2dnative::Look look;
        look.noChannel();
        UnitCoordinates coord[3];
        dDlst_2DMt_tex_c* tex = field_0x8;
        int n = 0;
        for (int i = 0; i < field_0x4; i++, tex++) {
            if (!tex->check()) {
                continue;
            }
            if (tex->getCI()) {
                return;
            }
            coord[n].set(tex->getS(), tex->getT(), tex->getS() + tex->getSw(), tex->getT() + tex->getTw());
            look.map(n, tex->getTexObj());
            look.color(GX_TEVREG0 + n, *tex->getColor());
            look.texgen(n, GX_TG_MTX2x4, GX_TG_TEX0, coord[n].rows);
            look.order(n, n, n, GX_COLOR_NULL);
            look.colorIn(n, GX_CC_ZERO, GX_CC_C0 + n * 2, GX_CC_TEXC, n ? GX_CC_CPREV : GX_CC_ZERO);
            look.alphaIn(n, GX_CA_ZERO, GX_CA_A0 + n, GX_CA_TEXA, n ? GX_CA_APREV : GX_CA_ZERO);
            look.add(n);
            if (++n >= 3) {
                break;
            }
        }
        if (n != 0) {
            look.stages(n);
            look.panePixel();
            look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
            j2dnative::Mesh<4> mesh;
            unitQuad(mesh, field_0xc, field_0xe, field_0x10, field_0x12);
            mesh.draw(look, j2dnative::position(), j2dnative::Primitive::quads);
            dComIfGp_getCurrentGrafPort()->setup2D();
        }
        return;
    }
#else
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_S16, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    dDlst_2DMt_tex_c* r27 = field_0x8;
    int r28 = 0;
    for (int i = 0; i < field_0x4; i++) {
        if (r27->check()) {
            if (r27->getCI()) {
                GXLoadTlut(r27->getTlutObj(), i);
            }
            GXLoadTexObj(r27->getTexObj(), GXTexMapID(r28));
            GXSetVtxAttrFmt(GX_VTXFMT0, GXAttr(GX_VA_TEX0 + r28), GX_CLR_RGBA, GX_RGBA6, 0);
            GXSetVtxDesc(GXAttr(GX_VA_TEX0 + r28), GX_DIRECT);
            GXSetTevColor(GXTevRegID(GX_TEVREG0 + r28), *r27->getColor());
            GXSetTexCoordGen(GXTexCoordID(r28), GX_TG_MTX2x4, GXTexGenSrc(GX_TG_TEX0 + r28), GX_IDENTITY);
            GXSetTevOrder(GXTevStageID(r28), GXTexCoordID(r28), GXTexMapID(r28), GX_COLOR_NULL);
            GXSetTevColorIn(GXTevStageID(r28), GX_CC_ZERO, GXTevColorArg(GX_CC_C0 + r28*2), GX_CC_TEXC, r28 ? GX_CC_CPREV : GX_CC_ZERO);
            GXSetTevColorOp(GXTevStageID(r28), GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
            GXSetTevAlphaIn(GXTevStageID(r28), GX_CA_ZERO, GXTevAlphaArg(GX_CA_A0 + r28), GX_CA_TEXA, r28 ? GX_CA_APREV : GX_CA_ZERO);
            GXSetTevAlphaOp(GXTevStageID(r28), GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
            r28++;
            if (r28 >= 3) {
                break;
            }
        }
        r27++;
    }
    if (r28) {
        GXSetNumChans(0);
        GXSetNumTexGens(r28);
        GXSetNumTevStages(r28);
        GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_SET);
        GXBegin(GX_QUADS, GX_VTXFMT0, 4);
        GXPosition3s16(field_0xc, field_0xe, 0);
        r27 = field_0x8;
        for (int i = 0; i < field_0x4; i++) {
            if (r27->check()) {
                GXTexCoord2f32(r27->getS(), r27->getT());
            }
            r27++;
        }
        GXPosition3s16(field_0x10, field_0xe, 0);
        r27 = field_0x8;
        for (int i = 0; i < field_0x4; i++) {
            if (r27->check()) {
                GXTexCoord2f32(r27->getS() + r27->getSw(), r27->getT());
            }
            r27++;
        }
        GXPosition3s16(field_0x10, field_0x12, 0);
        r27 = field_0x8;
        for (int i = 0; i < field_0x4; i++) {
            if (r27->check()) {
                GXTexCoord2f32(r27->getS() + r27->getSw(), r27->getT() + r27->getTw());
            }
            r27++;
        }
        GXPosition3s16(field_0xc, field_0x12, 0);
        r27 = field_0x8;
        for (int i = 0; i < field_0x4; i++) {
            if (r27->check()) {
                GXTexCoord2f32(r27->getS(), r27->getT() + r27->getTw());
            }
            r27++;
        }
        GXEnd();
        dComIfGp_getCurrentGrafPort()->setup2D();
    }
#endif
}

// stand-in for a stripped function that calls J2DPicture::getTexture
JUTTexture* dummy_getTexture(J2DPicture* picture) {
    return picture->getTexture(0);
}

dDlst_2D_c::dDlst_2D_c(ResTIMG* i_timg, s16 i_posX, s16 i_posY, s16 i_sizeX, s16 i_sizeY,
                       u8 i_alpha) {
    mpPicture.initiate(i_timg, NULL);
    mPosX = i_posX;
    mPosY = i_posY;
    mSizeX = i_sizeX;
    mSizeY = i_sizeY;
    mAlpha = i_alpha;
}

void dDlst_2D_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    static int s2DDrawLogCount = 0;
    if (s2DDrawLogCount < 10) {
        DuskLog.debug("dDlst_2D_c::draw: pos=({},{}) size=({},{}) alpha={}",
               mPosX, mPosY, mSizeX, mSizeY, mAlpha);
        s2DDrawLogCount++;
    }
#endif
    mpPicture.setAlpha(mAlpha);
    mpPicture.draw(mPosX, mPosY, mSizeX, mSizeY, false, false, false);
}

void dDlst_blo_c::draw() {
    mScreen.draw(field_0x120, field_0x124, dComIfGp_getCurrentGrafPort());
}

// stand-in for a function that pulls in a bunch of inline functions but was presumably stripped
static void dummy_misc(J2DAnmBase* anmBase, J2DPicture* picture, J2DPane* pane, J2DScreen* screen) {
    JKR_DELETE(anmBase);
    picture->setBlack(JUtility::TColor(0, 0, 0, 0));
    picture->setWhite(JUtility::TColor(0, 0, 0, 0));
    pane->getTypeID();
    pane->makeMatrix(0.0f, 0.0f);
    pane->calcMtx();
    screen->clearAnmTransform();
}

void cM_rnd_c::init(int s0, int s1, int s2) {
    seed0 = s0;
    seed1 = s1;
    seed2 = s2;
}

f32 cM_rnd_c::get() {
    seed0 = seed0 * 171 % 30269;
    seed1 = seed1 * 172 % 30307;
    seed2 = seed2 * 170 % 30323;
    f32 newSeed = (seed0 / 30269.0f) + (seed1 / 30307.0f) + (seed2 / 30323.0f);

    return fabsf(fmodf(newSeed, 1.0));
}

f32 cM_rnd_c::getF(f32 param_0) {
    return get() * param_0;
}

f32 cM_rnd_c::getFX(f32 param_0) {
    return ((get() - 0.5f) * param_0) * 2.0f;
}

f32 cM_rnd_c::getValue(f32 param_0, f32 param_1) {
    return param_0 + getF(param_1);
}

void dDlst_effectLine_c::draw() {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    // The colour register C0 alone; blended, no depth, alpha always, no
    // culling. The original's points go through the view matrix under the 2D
    // list's orthographic projection, so they are the view-space points made
    // here; each GX line (width in sixths of a 2D unit) is the quad it covers.
    j2dnative::Look look;
    look.channel(false, false);
    look.color(GX_TEVREG0, mLineColor);
    look.stages(1);
    look.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    look.colorIn(0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    look.alphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    look.add(0);
    look.panePixel();
    look.zmode(false, GX_LEQUAL, false);
    look.blend(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    look.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    look.cull(GX_CULL_NONE);
    j2dnative::Mesh<256> mesh;
#endif
#if !defined(DUSK_PICA_GAME_DRAW)
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0, 0, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_CLAMP, GX_AF_NONE);
    GXSetNumTexGens(0);
    GXSetNumTevStages(1);
    GXSetTevColor(GX_TEVREG0, mLineColor);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_C0);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_A0);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, 1, GX_TEVPREV);
    GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXLoadPosMtxImm(j3dSys.getViewMtx(), GX_PNMTX0);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetCurrentMtx(0);
#endif
    int r31 = getRndValue(field_0x20, field_0x22);
    cXyz local_68;
    cXyz local_74;
    for (int i = 0; i < r31; i++) {
        int r23 = getRndFX(32767.0f);
        float tmp = getRndValue(field_0x28, field_0x2c);
        local_68.x = field_0x10.x + tmp * cM_ssin(r23);
        local_68.y = field_0x10.y + tmp * cM_scos(r23);
        local_68.z = field_0x10.z;
        tmp = getRndValue(field_0x30, field_0x34);
        local_74.x = local_68.x + tmp * cM_ssin(r23);
        local_74.y = local_68.y + tmp * cM_scos(r23);
        local_74.z = field_0x10.z;
#if defined(DUSK_PICA_GAME_DRAW)
        tmp = getRndValue(field_0x24, field_0x26);
        {
            f32 dx = local_74.x - local_68.x, dy = local_74.y - local_68.y;
            const f32 length = JMAFastSqrt(dx * dx + dy * dy);
            if (length > 0.0f) {
                const f32 half = tmp / 12.0f / length;
                const f32 nx = -dy * half, ny = dx * half;
                if (mesh.count + 4 > 256) {
                    mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
                    mesh.clear();
                }
                mesh.pos(local_68.x + nx, local_68.y + ny, local_68.z);
                mesh.pos(local_74.x + nx, local_74.y + ny, local_74.z);
                mesh.pos(local_74.x - nx, local_74.y - ny, local_74.z);
                mesh.pos(local_68.x - nx, local_68.y - ny, local_68.z);
            }
        }
#else
        cMtx_multVec(dComIfGd_getInvViewMtx(), &local_68, &local_68);
        cMtx_multVec(dComIfGd_getInvViewMtx(), &local_74, &local_74);
        tmp = getRndValue(field_0x24, field_0x26);
        GXSetLineWidth(tmp, GX_TO_ZERO);
        GXBegin(GX_LINES, GX_VTXFMT0, 2);
        GXPosition3f32(local_68.x, local_68.y, local_68.z);
        GXPosition3f32(local_74.x, local_74.y, local_74.z);
        GXEnd();
#endif
    }
#if defined(DUSK_PICA_GAME_DRAW)
    mesh.draw(look, cMtx_getIdentity(), j2dnative::Primitive::quads);
#endif
}

void dDlst_effectLine_c::update(cXyz& param_0, GXColor& i_lineColor, u16 param_2, u16 param_3,
                                u16 param_4, u16 param_5, f32 param_6, f32 param_7, f32 param_8,
                                f32 param_9) {
    field_0x10 = param_0;
    mLineColor = i_lineColor;
    field_0x20 = param_2;
    field_0x22 = param_3;
    field_0x24 = param_4;
    field_0x26 = param_5;
    field_0x28 = param_6;
    field_0x2c = param_7;
    field_0x30 = param_8;
    field_0x34 = param_9;

    dComIfGd_set2DOpa(this);
}

#if defined(DUSK_TARGET_3DS)
// Native New 3DS: every triangle of a caster is lifted by the same vector,
// towards the light. The original lifts each one along its own normal: two
// that share a side part there, and light lines cross a shadow on a rock. A
// lift along the light keeps the shadow in its place, and what shared a corner
// still does. A slanting triangle takes its place from the end of the array and
// gives it to the first other one that finds none.
int dDlst_shadowPoly_c::set(const cBgD_Vtx_t* i_vtx, int i_a, int i_b, int i_c, const cXyz& i_lift, bool i_slanting) {
    const int max = getTriMax();
    if (mCount + mSlanting >= max) {
        if (i_slanting) {
            return 1;
        }
        if (mSlanting == 0) {
            return 0;
        }
        mSlanting--;
    }
    dDlst_shadowTri_c* dst = getTri() + (i_slanting ? max - ++mSlanting : mCount++);
    const int corner[3] = {i_a, i_b, i_c};
    for (int i = 0; i < 3; i++) {
        const cBgD_Vtx_t& at = i_vtx[corner[i]];
        dst->mPos[i].set(at.x + i_lift.x, at.y + i_lift.y, at.z + i_lift.z);
    }
    return 1;
}

// The slanting triangles behind the others: one list again.
void dDlst_shadowPoly_c::close() {
    if (mSlanting != 0) {
        std::memmove(getTri() + mCount, getTri() + getTriMax() - mSlanting, sizeof(dDlst_shadowTri_c) * mSlanting);
        mCount += mSlanting;
        mSlanting = 0;
    }
}
#else
int dDlst_shadowPoly_c::set(cBgD_Vtx_t* i_vtx, u16 param_1, u16 param_2, u16 param_3,
                            cM3dGPla* i_plane) {
    if (mCount >= getTriMax()) {
        return 0;
    }

    dDlst_shadowTri_c* dst = getTri() + mCount;

    cBgD_Vtx_t* vtx = i_vtx;
    cXyz b(*i_plane->GetNP());
    f32 temp_f3 = (1.0f - fabsf(b.y));
    temp_f3 *= temp_f3;

    b.x *= temp_f3;
    b.z *= temp_f3;
    b *= 2.0f;

#if TARGET_LITTLE_ENDIAN
    Vec copy1 = vtx[param_1];
    Vec copy2 = vtx[param_2];
    Vec copy3 = vtx[param_3];
    PSVECAdd(&copy1, &b, &dst->mPos[0]);
    PSVECAdd(&copy2, &b, &dst->mPos[1]);
    PSVECAdd(&copy3, &b, &dst->mPos[2]);
#else
    PSVECAdd(&vtx[param_1], &b, &dst->mPos[0]);
    PSVECAdd(&vtx[param_2], &b, &dst->mPos[1]);
    PSVECAdd(&vtx[param_3], &b, &dst->mPos[2]);
#endif
    mCount++;
    return 1;
}
#endif


void dDlst_shadowPoly_c::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native build: the floor triangles are drawn by dDlst_shadowControl_c::draw
    // (native shadow image and flat draws); this GX sequence is never reached.
#else
#if TARGET_PC
    if (mCount == 0)
        return;
#endif

#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    dDlst_shadowTri_c* tri = getTri();

    GXBegin(GX_TRIANGLES, GX_VTXFMT0, mCount * 3);
    for (int i = 0; i < mCount; i++) {
        GXPosition3f32(tri->mPos[2].x, tri->mPos[2].y, tri->mPos[2].z);
        GXPosition3f32(tri->mPos[1].x, tri->mPos[1].y, tri->mPos[1].z);
        GXPosition3f32(tri->mPos[0].x, tri->mPos[0].y, tri->mPos[0].z);
        tri++;
    }

    GXEnd();
#endif
}

static J3DDrawBuffer* J3DDrawBuffer__create(u32 size) {
    J3DDrawBuffer* buffer = JKR_NEW J3DDrawBuffer();

    if (buffer) {
        int error = buffer->allocBuffer(size);
        if (error == kJ3DError_Success) {
            return buffer;
        }
        JKR_DELETE(buffer);
    }
    return NULL;
}

void dDlst_shadowReal_c::reset() {
    mState = 0;
    mModelNum = 0;
}

void dDlst_shadowReal_c::imageDraw(Mtx param_0) {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native build: casters are replayed into the native shadow image
    // (dDlst_shadowControl_c::imageDraw/draw); this GX sequence is never reached.
#else
#ifdef TARGET_PC
    Mtx render_proj_mtx;
    if (dusk::interp::lookup_replacement(getInterpKey(mpModels[0], 2), render_proj_mtx)) {
        GXSetProjection(render_proj_mtx, GX_ORTHOGRAPHIC);
    } else
#endif
    {
        GXSetProjection(mRenderProjMtx, GX_ORTHOGRAPHIC);
    }
    JUT_ASSERT(1916, mModelNum);
    J3DModelData* model_data;
    J3DModel** models = mpModels;
    J3DShapePacket* shape_pkt;

    for (u8 i = 0; i < mModelNum; i++) {
        model_data = (*models)->getModelData();
        model_data->getShapeNodePointer(0)->loadPreDrawSetting();

        for (u16 j = 0; j < model_data->getShapeNum(); j++) {
            if (!model_data->getShapeNodePointer(j)->checkFlag(1)) {
                shape_pkt = (*models)->getShapePacket(j);
#ifdef TARGET_PC
                Mtx view_mtx;
                if (dusk::interp::lookup_replacement(getInterpKey(mpModels[0], 1), view_mtx)) {
                    shape_pkt->setBaseMtxPtr(&view_mtx);
                } else
#endif
                {
                    shape_pkt->setBaseMtxPtr(&mViewMtx);
                }
                shape_pkt->drawFast();
                shape_pkt->setBaseMtxPtr((Mtx*)param_0);
            }
        }

        models++;
    }
#endif
}

void dDlst_shadowReal_c::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native build: drawn by dDlst_shadowControl_c::draw (native); never reached.
#else
    static GXColor l_color = {0, 0, 0, 64};
    l_color.a = field_0x1;

    GXSetTevColor(GX_TEVREG0, l_color);
    GXCallDisplayList(l_shadowProjMat, 0x40);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetCurrentMtx(GX_PNMTX0);
#ifdef TARGET_PC
    Mtx view_mtx, recv_proj_mtx;
    const auto have_view_mtx = dusk::interp::lookup_replacement(getInterpKey(mpModels[0], 1), view_mtx);
    const auto have_recv_proj_mtx = dusk::interp::lookup_replacement(getInterpKey(mpModels[0], 3), recv_proj_mtx);
    if (have_view_mtx && have_recv_proj_mtx) {
        cMtx_concat(recv_proj_mtx, view_mtx, recv_proj_mtx);
        GXLoadTexMtxImm(recv_proj_mtx, GX_TEXMTX0, GX_MTX3x4);
    } else
#endif
    {
        GXLoadTexMtxImm(mReceiverProjMtx, GX_TEXMTX0, GX_MTX3x4);
    }
    mShadowRealPoly.draw();
#endif
}

#if defined(DUSK_TARGET_3DS)
static unsigned l_realPolygonCalls;

// Native New 3DS: the floor search of a model shadow (realPolygonCheck)
// walks every collision polygon of the box under the caster, 3,600 in
// Rusl's house (R_SP01 room 5) for 6.4 ms a picture on the console, and
// gives the same triangles while the caster, its light and the collision
// around it do not change (a talk, a menu, Link standing). A search is kept
// with the exact inputs and the collision clock, as the CrrPos skip keeps
// its calls (d_bg_s_acch.cpp): the same inputs with no collision object of
// the column changed since that clock give back the kept triangles.
namespace {
struct RealPolyKept {
    cXyz center, light;
    f32 size, height;
    u32 clock, lastUse;
    u32 mask[8];
    int end;
    u16 count;
    bool valid;
};
// Room for the eight casters a picture shows (SHADOW_REAL_LIMIT), those whose
// shadow the picture does not reach after their search, and the old searches
// of casters that walk: with fewer slots than casters at rest, each pushes out
// the search the next one is about to ask for.
const int kRealPolyKept = 12;
RealPolyKept l_realPolyKept[kRealPolyKept];
dDlst_shadowTri_c* l_realPolyKeptTris;  // kRealPolyKept x 256, C heap, first use
u32 l_realPolyKeptUse, l_realPolyKeptHits, l_realPolyKeptSearches;

// The receivers of a caster that moved under 1/8 of the box's reach across
// (40 units for Link) and 3 up or down, whose box grew or shrank under 1 % and whose light turned under 1
// degree (runtime/shadow_reuse.hpp, tests/shadow_reuse_property_test.cpp).
// An idling Link breathes and a lamp flickers every picture; a walking Link
// moves 5 to 20 units. The search box reaches 0.4 x the shadow size (320 units for Link) past the caster on every side while the shadow
// image stays near its middle, so the triangles that enter or leave the box
// over 40 units lie where the image is empty. The receiver matrix is still
// made every picture: the shadow follows the caster.
bool realPolySameInputs(const RealPolyKept& e, const cXyz& center, f32 size, f32 height, const cXyz& light) {
    if (!e.valid) {
        return false;
    }
    return dusk::native::shadowSearchInputsClose(
        {e.center.x, e.center.y, e.center.z, e.size, e.height, e.light.x, e.light.y, e.light.z},
        {center.x, center.y, center.z, size, height, light.x, light.y, light.z});
}
}  // namespace
#endif
#if defined(DUSK_TARGET_3DS)
// What psdRealCallBack asks of the polygon's plane. The original leaves out the
// polygons less than 0.2 towards the light: a hole in the shadow on a rock,
// where one face of many falls just short. Here they fade (nativeShadowSlant).
static bool psdRealPlaneCheck(cBgS_ShdwDraw* param_0, cM3dGPla* param_5) {
    ShdwDrawPoly_c* shdwDrawPoly = (ShdwDrawPoly_c*)param_0;
    const cXyz* normal = param_5->GetNP();
    if (shdwDrawPoly->getLightVec()->inprod(*normal) < 0.0f) {
        cXyz* center = shdwDrawPoly->getCenter();
        if (normal->x * center->x + normal->y * center->y + normal->z * center->z + param_5->GetD() > -90.f) {
            return true;
        }
    }
    ++l_realPolygonCalls;
    return false;
}
#endif

static int psdRealCallBack(cBgS_ShdwDraw* param_0, cBgD_Vtx_t* param_1, int param_2,
                               int param_3, int param_4, cM3dGPla* param_5) {
#if defined(DUSK_TARGET_3DS)
    ++l_realPolygonCalls;
#endif
    ShdwDrawPoly_c* shdwDrawPoly = (ShdwDrawPoly_c*)param_0;
    const cXyz* normal = param_5->GetNP();
#if defined(DUSK_TARGET_3DS)
    const f32 towards = shdwDrawPoly->getLightVec()->inprod(*normal);
    if (towards < 0.0f) {
#else
    if (shdwDrawPoly->getLightVec()->inprod(*normal) < -0.2f) {
#endif
        cXyz* center = shdwDrawPoly->getCenter();
        if (normal->x * center->x + normal->y * center->y + normal->z * center->z + param_5->GetD() > -90.f) {
            const cXyz* min = shdwDrawPoly->GetBndP()->GetMinP();
            const cXyz* max = shdwDrawPoly->GetBndP()->GetMaxP();
            cBgD_Vtx_t* vert1 = param_1 + param_2;
            cBgD_Vtx_t* vert2 = param_1 + param_3;
            cBgD_Vtx_t* vert3 = param_1 + param_4;
            if ((vert1->y < min->y && vert2->y < min->y && vert3->y < min->y)
            || (vert1->y > max->y && vert2->y > max->y && vert3->y > max->y)
            || (vert1->x < min->x && vert2->x < min->x && vert3->x < min->x)
            || (vert1->x > max->x && vert2->x > max->x && vert3->x > max->x)
            || (vert1->z < min->z && vert2->z < min->z && vert3->z < min->z)
            || (vert1->z > max->z && vert2->z > max->z && vert3->z > max->z)) {
                return 1;
            } else {
#if defined(DUSK_TARGET_3DS)
                // Two units up, as the original's floor.
                const cXyz lift = *shdwDrawPoly->getLightVec() * (-2.0f / std::max(-shdwDrawPoly->getLightVec()->y, 0.5f));
                return shdwDrawPoly->getPoly()->set(param_1, param_2, param_3, param_4, lift, towards >= -0.2f);
#else
                return shdwDrawPoly->getPoly()->set(param_1, param_2, param_3, param_4, param_5);
#endif
            }
        }
    }
    return 1;
}

static BOOL realPolygonCheck(cXyz* param_0, f32 param_1, f32 param_2, cXyz* param_3,
                                 dDlst_shadowPoly_c* param_4) {
    ShdwDrawPoly_c shdwDrawPoly;
    cXyz local_8c;
    cXyz local_98;
    f32 f31 = param_1 * param_1 * 0.002f;
    f31 = cLib_maxLimit(f31, 120.0f);
    f31 = param_1 + param_2 - f31;
    local_8c.y = param_0->y - f31;
    local_98.y = param_0->y + param_1 * 0.15f;
    local_98.x = param_0->x + param_3->x * f31;
    if (local_98.x < param_0->x) {
        local_8c.x = local_98.x;
        local_98.x = param_0->x;
    } else {
        local_8c.x = param_0->x;
    }
    local_8c.x -= param_1;
    local_98.x += param_1;
    local_98.z = param_0->z + param_3->z * f31;
    if (local_98.z < param_0->z) {
        local_8c.z = local_98.z;
        local_98.z = param_0->z;
    } else {
        local_8c.z = param_0->z;
    }
    local_8c.z -= param_1;
    local_98.z += param_1;
    mDoLib_clipper::changeFar(mDoLib_clipper::getFovyRate() * 10000.0f);
    s32 clip = mDoLib_clipper::clip(j3dSys.getViewMtx(), &local_98, &local_8c);
    mDoLib_clipper::resetFar();
    if (clip) {
        return FALSE;
    }
    shdwDrawPoly.Set(local_8c, local_98);
    shdwDrawPoly.SetCallback(psdRealCallBack);
    shdwDrawPoly.setCenter(param_0);
    shdwDrawPoly.setLightVec(param_3);
    shdwDrawPoly.setPoly(param_4);
#if defined(DUSK_TARGET_3DS)
    shdwDrawPoly.mNativePlaneCheck = psdRealPlaneCheck;
    l_realPolygonCalls = 0;
    if (l_realPolyKeptTris == NULL) {
        l_realPolyKeptTris = static_cast<dDlst_shadowTri_c*>(
            std::malloc(sizeof(dDlst_shadowTri_c) * 256 * kRealPolyKept));
    }
    const int triMax = param_4->getTriMax();
    const dBgS_NativeColumn column = {local_8c.x, local_98.x, local_8c.z, local_98.z};
    if (l_realPolyKeptTris != NULL && triMax <= 256 && param_4->mCount == 0) {
        for (int k = 0; k < kRealPolyKept; k++) {
            RealPolyKept& e = l_realPolyKept[k];
            if (!realPolySameInputs(e, *param_0, param_1, param_2, *param_3)) {
                continue;
            }
            int blocker = -1;
            if (!dBgS_NativeUnchanged(dComIfG_Bgsp(), e.clock, e.mask, e.end, column, &blocker)) {
                e.valid = false;
                break;
            }
            std::memcpy(param_4->getTri(), l_realPolyKeptTris + 256 * k, sizeof(dDlst_shadowTri_c) * e.count);
            param_4->mCount = e.count;
            e.lastUse = ++l_realPolyKeptUse;
            l_realPolyKeptHits++;
            return TRUE;
        }
    }
    const u32 clockBefore = dBgS_NativeClock();
    const u16 countBefore = param_4->mCount;
#endif
    dComIfG_Bgsp().ShdwDraw(&shdwDrawPoly);
#if defined(DUSK_TARGET_3DS)
    param_4->close();
    // Kept only from an empty list and when the world did not change during the walk.
    if (l_realPolyKeptTris != NULL && triMax <= 256 && countBefore == 0 && dBgS_NativeClock() == clockBefore) {
        // An empty slot, else the one used longest ago.
        int slot = 0;
        for (int k = 0; k < kRealPolyKept; k++) {
            if (!l_realPolyKept[k].valid) {
                slot = k;
                break;
            }
            if (l_realPolyKept[k].lastUse < l_realPolyKept[slot].lastUse) {
                slot = k;
            }
        }
        RealPolyKept& e = l_realPolyKept[slot];
        e.center = *param_0;
        e.light = *param_3;
        e.size = param_1;
        e.height = param_2;
        e.clock = clockBefore;
        e.count = param_4->mCount;
        e.lastUse = ++l_realPolyKeptUse;
        dBgS_NativeTouchMask(dComIfG_Bgsp(), column, e.mask, &e.end);
        std::memcpy(l_realPolyKeptTris + 256 * slot, param_4->getTri(), sizeof(dDlst_shadowTri_c) * e.count);
        e.valid = true;
    }
    if (++l_realPolyKeptSearches % 300 == 0 && dNativeLod::reportPeriod != 0) {
        OSReport("Native real shadow search kept: %u reused beside the last 300 searches\n", l_realPolyKeptHits);
        l_realPolyKeptHits = 0;
    }
#endif
#if defined(DUSK_TARGET_3DS)
    if (dusk::native::gxSparseVertexProfiling) {
        OSReport("Native real shadow search: size=%.0f height=%.0f box=%.0f x %.0f x %.0f polygons-visited=%u\n", param_1, param_2,
                 local_98.x - local_8c.x, local_98.y - local_8c.y, local_98.z - local_8c.z, l_realPolygonCalls);
    }
#endif
    return TRUE;
}

static void setkankyoShadow(dKy_tevstr_c* param_0, f32* param_1) {
    dScnKy_env_light_c* env_light = dKy_getEnvlight();

    if (param_0 != NULL) {
        *param_1 *= param_0->field_0x344;
    } else {
        *param_1 *= env_light->field_0x1238;
    }

    if ((env_light->shadow_mode & 4) && param_0 != NULL) {
        *param_1 *= param_0->field_0x344;
    }

    if (env_light->mThunderEff.mState != 0 && env_light->mThunderEff.mState < 10) {
        *param_1 += env_light->mThunderEff.mFlashTimer;
    }

    if (g_env_light.eflight.mState == 2) {
        f32 fvar1 = g_env_light.eflight.mFrame / 15.0f;
        if (fvar1 > 1.0f) {
            fvar1 = 1.0f;
        }

        *param_1 += (1.0f - fvar1) * (0.65f - *param_1);
    }

    if (*param_1 > 1.0f) {
        *param_1 = 1.0f;
    }
}

u8 dDlst_shadowReal_c::setShadowRealMtx(cXyz* param_0, cXyz* param_1, f32 param_2, f32 param_3,
                                            f32 param_4, dKy_tevstr_c* param_5) {
    mShadowRealPoly.reset();
    setkankyoShadow(param_5, &param_4);
    int r29 = g_envHIO.mOther.mShadowDensity * param_4;
    cXyz local_64 = *param_0 - *param_1;
    u8 r28 = 0;
    if (param_5) {
        DUSK_EACH_TICK cLib_chaseUC(&param_5->field_0x385, param_3 > 50.0f ? 0 : 0xff, 60);
        r28 = param_5->field_0x385;
    }
    f32 f29 = local_64.abs2();
    if (!cM3d_IsZero(f29)) {
        f32 tmp = JMAFastSqrt(f29);
        if (local_64.y / tmp < 0.8f) {
            local_64.y = tmp * 0.8f;
            f32 tmp2 = local_64.abs2XZ();
            if (!cM3d_IsZero(tmp2)) {
                f32 tmp3 = JMAFastSqrt((f29 - local_64.y * local_64.y) / tmp2);
                local_64.x *= tmp3;
                local_64.z *= tmp3;
            }
        }
        if (r28 == 0) {
            local_64.x = 0.0f;
            local_64.z = 0.0f;
        } else if (r28 < 0xff) {
            f32 tmp4 = r28 / 255.0f;
            local_64.x *= tmp4;
            local_64.z *= tmp4;
        }
        f29 = local_64.abs();
        if (!cM3d_IsZero(f29)) {
            f29 = (param_2 * 0.5f) / f29;
        }
    }
    local_64 *= f29;
    local_64 += *param_1;
    param_2 = param_2 * 0.4f;
    cXyz local_70 = *param_1 - local_64;
    if (local_70.isZero()) {
        local_70.y = -1.0f;
        local_64.y = param_1->y + 1.0f;
    } else {
        local_70.normalize();
    }
    if (!realPolygonCheck(param_1, param_2, param_3, &local_70, &mShadowRealPoly)) {
        return 0;
    }
    cMtx_lookAt(mViewMtx, &local_64, param_1, 0);
    C_MTXOrtho(mRenderProjMtx, param_2, -param_2, -param_2, param_2, 1.0f, 10000.0f);
    C_MTXLightOrtho(mReceiverProjMtx, param_2, -param_2, -param_2, param_2, 0.5f, -0.5f, 0.5f, 0.5f);
    
#ifdef TARGET_PC
    const auto keybase = mpModels[0];
    dusk::interp::record_final_mtx(mViewMtx, getInterpKey(keybase, 1));
    dusk::interp::record_final_mtx(mRenderProjMtx, getInterpKey(keybase, 2));
    dusk::interp::record_final_mtx(mReceiverProjMtx, getInterpKey(keybase, 3));
#endif
    cMtx_concat(mReceiverProjMtx, mViewMtx, mReceiverProjMtx);
    return r29;
}

u32 dDlst_shadowReal_c::set(u32 i_key, J3DModel* i_model, cXyz* param_2, f32 param_3, f32 param_4,
                            dKy_tevstr_c* param_5, f32 i_cameraZ, f32 param_7) {
    dScnKy_env_light_c* env_light = dKy_getEnvlight();

    if (mModelNum == 0) {
        cXyz sp60;

        if (param_5 != NULL) {
            sp60 = param_5->mLightPosWorld;
        } else {
            sp60 = dKy_plight_near_pos();

            if (!(env_light->shadow_mode & 4) &&
                ((env_light->shadow_mode & 1) || (env_light->shadow_mode & 2)))
            {
                sp60 = g_env_light.field_0x10a0;
                param_5->mLightPosWorld = g_env_light.field_0x10a0;
            }
        }

#ifdef TARGET_PC
        // provide a stable key for interpolation
        mpModels[0] = i_model;
#endif
        field_0x1 = setShadowRealMtx(&sp60, param_2, param_3, param_4, param_7, param_5);

        if (!field_0x1) {
            return 0;
        }

        mState = 1;
#if defined(DUSK_TARGET_3DS)
        field_0x3 = 0xff; // no image tile until imageDraw assigns one
#endif
        mKey = i_key;
        mModelNum = 0;
        mCameraZ = i_cameraZ;
        mZsortPre = NULL;
        mZsortNext = NULL;
    }

    u8 last_model_num = mModelNum;
    mModelNum++;
    mpModels[last_model_num] = i_model;
    return mKey;
}

bool dDlst_shadowReal_c::add(J3DModel* i_model) {
    u8 cur_model_num = mModelNum;

    if (cur_model_num == 0 || i_model == NULL) {
        return false;
    }

    mModelNum++;
    mpModels[cur_model_num] = i_model;
    return true;
}

#if TARGET_PC
static MtxP get_simple_shadow_mtx(Mtx worldMtx, const void* key, Mtx storage) {
    if (!dusk::interp::lookup_replacement(key, storage)) {
        cMtx_copy(worldMtx, storage);
    }
    cMtx_concat(j3dSys.getViewMtx(), storage, storage);
    return storage;
}
#endif

void dDlst_shadowSimple_c::draw() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native build: blob shadows are drawn by dDlst_shadowControl_c::draw
    // (native quads); this GX volume sequence is never reached.
#else
    static GXColor l_color = {0, 0, 0, 64};
    l_color.a = mAlpha;

    GXSetTevColor(GX_TEVREG0, l_color);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
#if TARGET_PC
    Mtx volumeMtx;
    GXLoadPosMtxImm(get_simple_shadow_mtx(mVolumeMtx, mVolumeMtxKey, volumeMtx), GX_PNMTX0);
#else
    GXLoadPosMtxImm(mVolumeMtx, GX_PNMTX0);
#endif
    GXSetCurrentMtx(GX_PNMTX0);
    GXCallDisplayList(l_frontMat, 0x40);
    GXCallDisplayList(l_shadowVolumeDL, 0x40);
    GXCallDisplayList(l_backSubMat, 0x20);
    GXCallDisplayList(l_shadowVolumeDL, 0x40);
#if TARGET_PC
    Mtx shadowMtx;
    GXLoadPosMtxImm(get_simple_shadow_mtx(mMtx, mMtxKey, shadowMtx), GX_PNMTX1);
#else
    GXLoadPosMtxImm(mMtx, GX_PNMTX1);
#endif
    GXSetCurrentMtx(GX_PNMTX1);

    if (mpTexObj != NULL) {
        GXLoadTexObj(mpTexObj, GX_TEXMAP0);
        GXClearVtxDesc();
        GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
        GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
        GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
        GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_A2, GX_CA_ZERO);
        GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

        if (GXGetTexObjWidth(mpTexObj) == GXGetTexObjHeight(mpTexObj)) {
            GXCallDisplayList(l_shadowSealTexDL, 0x40);
        } else {
            GXCallDisplayList(l_shadowSealTex2DL, 0x40);
        }
    }

    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXCallDisplayList(l_shadowSealDL, 0x60);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_INDEX8);
    GXSetCurrentMtx(GX_PNMTX0);
    GXCallDisplayList(l_clearMat, 0x40);
    GXCallDisplayList(l_shadowVolumeDL, 0x40);
#endif
}

void dDlst_shadowSimple_c::set(cXyz* param_0, f32 param_1, f32 param_2, cXyz* param_3,
                                   s16 param_4, f32 param_5, TGXTexObj* param_6) {
    if (param_5 < 0.0f) {
        mAlpha = param_5 * -255.0f;
        param_5 = 1.0f;
    } else {
        float local_a4 = 1.0f - (param_0->y - param_1) * 0.0007f;
        if (local_a4 < 0.0f) {
            local_a4 = 0.0f;
        } else if (local_a4 > 1.0f) {
            local_a4 = 1.0f;
        }
        setkankyoShadow(NULL, &local_a4);
        local_a4 *= 1.4f;
        if (local_a4 > 1.0f) {
            local_a4 = 1.0f;
        }
        mAlpha = g_envHIO.mOther.mShadowDensity * local_a4;
    }
    f32 f30 = param_2 * 16.0f * (1.0f - param_3->y) + 2.0f;
    mDoMtx_stack_c::transS(param_0->x, param_1 + f30, param_0->z);
    mDoMtx_stack_c::YrotM(param_4);
    mDoMtx_stack_c::scaleM(param_2, f30 + f30 + 16.0f, param_2 * param_5);
#if TARGET_PC
    mVolumeMtxKey = getInterpKey(param_0, 0x1);
    dusk::interp::record_final_mtx(mDoMtx_stack_c::get(), mVolumeMtxKey);
    cMtx_copy(mDoMtx_stack_c::get(), mVolumeMtx);
#else
    cMtx_concat(j3dSys.getViewMtx(), mDoMtx_stack_c::get(), mVolumeMtx);
#endif
    f32 f31 = JMAFastSqrt(1.0f - param_3->x * param_3->x);
    f32 f29;
    f32 f28;
    if (0.0f != f31) {
        f29 = param_3->y * f31;
        f28 = -param_3->z * f31;
    } else {
        f29 = 0.0f;
        f28 = 0.0f;
    }
    mDoMtx_stack_c::get()[0][0] = f31;
    mDoMtx_stack_c::get()[0][1] = param_3->x;
    mDoMtx_stack_c::get()[0][2] = 0.0f;
    mDoMtx_stack_c::get()[0][3] = param_0->x;
    mDoMtx_stack_c::get()[1][0] = -param_3->x * f29;
    mDoMtx_stack_c::get()[1][1] = param_3->y;
    mDoMtx_stack_c::get()[1][2] = f28;
    mDoMtx_stack_c::get()[1][3] = param_1;
    mDoMtx_stack_c::get()[2][0] = param_3->x * f28;
    mDoMtx_stack_c::get()[2][1] = param_3->z;
    mDoMtx_stack_c::get()[2][2] = f29;
    mDoMtx_stack_c::get()[2][3] = param_0->z;
    mDoMtx_stack_c::YrotM(param_4);
    mDoMtx_stack_c::scaleM(param_2, 1.0f, param_2 * param_5);
#if TARGET_PC
    mMtxKey = getInterpKey(param_0, 0x2);
    dusk::interp::record_final_mtx(mDoMtx_stack_c::get(), mMtxKey);
    cMtx_copy(mDoMtx_stack_c::get(), mMtx);
#else
    cMtx_concat(j3dSys.getViewMtx(), mDoMtx_stack_c::get(), mMtx);
#endif
    mpTexObj = param_6;
}

#if defined(DUSK_TARGET_3DS)
// Native shadows. The GameCube sequences are not translated; both kinds are
// redrawn in the form the PICA handles best, for (nearly) the same picture.
//
// Blob shadows. The original adds and subtracts a box volume in the EFB alpha
// channel, shapes that alpha with the blob texture, darkens through it and
// clears the box again: five draws and four blend states per shadow. Here a
// shadow is one quad on the floor plane, depth tested against the scene, and
// all the quads that share a texture are one draw.
//
// Model shadows. The original draws up to four casters into the EFB, one per
// colour channel, copies the EFB to a texture, and draws the floor triangles
// under each caster with a projective texture matrix and a channel swap.
// Here every caster owns a tile of one RGBA8 image that the GPU renders and
// keeps (no CPU readback); the floor triangles are clipped to the tile on the
// CPU, so their texture coordinates are plain per-vertex values, and all the
// casters' triangles are one draw.
// The image says shadow or no shadow, so the native build's has 16 bits a
// pixel: 256 x 256 of them take the memory 256 x 128 took with 32.
#define SHADOW_REAL_LIMIT 8
namespace {
constexpr u16 l_nativeShadowWidth = 256;
constexpr u16 l_nativeShadowHeight = 256;
struct NativeShadowTile {
    u16 x, y, size;
};
// Link has the first tile, the original's 192 pixels; the others stand in the
// column to its right and in the row under it, one for each of the original's
// eight casters. With Epona or a boss in the picture (a caster the game puts
// before the rest, larger than Link's) there are two large ones, for the two.
constexpr NativeShadowTile l_nativeShadowTiles[2][SHADOW_REAL_LIMIT] = {
    {{0, 0, 192}, {192, 0, 64}, {192, 64, 64}, {192, 128, 64},
     {192, 192, 64}, {0, 192, 64}, {64, 192, 64}, {128, 192, 64}},
    {{0, 0, 128}, {128, 0, 128}, {0, 128, 64}, {64, 128, 64},
     {128, 128, 64}, {192, 128, 64}, {0, 192, 64}, {64, 192, 64}},
};
constexpr bool nativeShadowTilesApart() {
    for (const auto& tiles : l_nativeShadowTiles) {
        for (int i = 0; i < SHADOW_REAL_LIMIT; i++) {
            const NativeShadowTile& a = tiles[i];
            if (a.x + a.size > l_nativeShadowWidth || a.y + a.size > l_nativeShadowHeight) {
                return false;
            }
            for (int k = 0; k < i; k++) {
                const NativeShadowTile& b = tiles[k];
                if (a.x < b.x + b.size && b.x < a.x + a.size && a.y < b.y + b.size && b.y < a.y + a.size) {
                    return false;
                }
            }
        }
    }
    return true;
}
static_assert(nativeShadowTilesApart());
const NativeShadowTile* l_nativeShadowTile = l_nativeShadowTiles[0]; // This picture's (imageDraw).
#if defined(DUSK_PICA_GAME_DRAW)
static_assert(l_nativeShadowWidth == dusk::pica::game::shadowImageWidth &&
              l_nativeShadowHeight == dusk::pica::game::shadowImageHeight);
#else
ATTRIBUTE_ALIGN(32) u8 l_nativeShadowImage[0x20 + l_nativeShadowWidth * l_nativeShadowHeight * 4];
#endif
// What a caster needs to become a blob when it loses its tile.
struct NativeShadowCaster {
    cXyz pos;
    f32 size, height;
    bool link; // Link's own shadow, which comes first whoever asked before.
};
NativeShadowCaster l_nativeShadowCaster[dDlst_shadowControl_c::REAL_ENTRIES];
// Shadow geometry is pulled towards the eye by this fraction of its distance
// so it wins the depth test against the floor it lies on.
constexpr f32 l_nativeShadowBias = 0.004f;
// The floor of a model shadow comes this many units nearer besides: its lift
// along the light leaves a face that the light grazes close to the rock. A
// corner moves along the line to the eye, so it stays where it is in the picture.
constexpr f32 l_nativeShadowNearer = 1.5f;

struct NativeShadowPoint {
    f32 x, y, z, s, t;
};

#if !defined(DUSK_PICA_GAME_DRAW)
void nativeShadowMaterial(bool textured) {
    GXSetNumChans(1);
    GXSetChanCtrl(GX_COLOR0A0, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE,
                  GX_AF_NONE);
    GXSetNumTevStages(1);
    GXSetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_RASC);
    GXSetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GXSetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    if (textured) {
        GXSetNumTexGens(1);
        GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
    } else {
        GXSetNumTexGens(0);
        GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        GXSetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    }
}

inline void nativeShadowVertex(const Mtx view, const NativeShadowPoint& p, u8 alpha, f32 s, f32 t,
                               dusk::native::ShadowFloorBlock* block = nullptr) {
    const f32 k = 1.0f - l_nativeShadowBias;
    const f32 x = k * (view[0][0] * p.x + view[0][1] * p.y + view[0][2] * p.z + view[0][3]);
    const f32 y = k * (view[1][0] * p.x + view[1][1] * p.y + view[1][2] * p.z + view[1][3]);
    const f32 z = k * (view[2][0] * p.x + view[2][1] * p.y + view[2][2] * p.z + view[2][3]);
    if (block) {
        block->append(x, y, z, alpha, s, t);
        if (block->count == block->capacity) block->flush(duskNativeStreamWrite);
    } else {
        GXPosition3f32(x, y, z);
        GXColor4u8(0, 0, 0, alpha);
        GXTexCoord2f32(s, t);
    }
}
#endif

// Sutherland-Hodgman against one side of the unit square in (s,t).
int nativeShadowClip(const NativeShadowPoint* in, int count, NativeShadowPoint* out, int axis,
                     f32 limit, bool keepBelow) {
    int n = 0;
    for (int i = 0; i < count; i++) {
        const NativeShadowPoint& a = in[i];
        const NativeShadowPoint& b = in[i + 1 < count ? i + 1 : 0];
        const f32 da = (axis ? a.t : a.s) - limit;
        const f32 db = (axis ? b.t : b.s) - limit;
        const bool ina = keepBelow ? da <= 0.0f : da >= 0.0f;
        const bool inb = keepBelow ? db <= 0.0f : db >= 0.0f;
        if (ina) {
            out[n++] = a;
        }
        if (ina != inb) {
            const f32 f = da / (da - db);
            NativeShadowPoint& o = out[n++];
            o.x = a.x + f * (b.x - a.x);
            o.y = a.y + f * (b.y - a.y);
            o.z = a.z + f * (b.z - a.z);
            o.s = a.s + f * (b.s - a.s);
            o.t = a.t + f * (b.t - a.t);
        }
    }
    return n;
}

#if defined(DUSK_PICA_GAME_DRAW)
// The original's list for the floor triangles leaves out their backs
// (l_shadowProjMat, culling 1 of GEN_MODE): an eye behind a rock wall does not
// see the shadow on its far side. The corners of a collision polygon turn to
// the left seen from the side of its normal.
bool nativeShadowSeen(const cXyz* p, const cXyz& eye) {
    const f32 ax = p[1].x - p[0].x, ay = p[1].y - p[0].y, az = p[1].z - p[0].z;
    const f32 bx = p[2].x - p[0].x, by = p[2].y - p[0].y, bz = p[2].z - p[0].z;
    return (ay * bz - az * by) * (eye.x - p[0].x) + (az * bx - ax * bz) * (eye.y - p[0].y) +
           (ax * by - ay * bx) * (eye.z - p[0].z) > 0.0f;
}

// How much of its shadow a floor triangle shows: all of it from 0.2 towards the
// light, the original's limit, and less down to none along the light. A lift
// along the light leaves the normal as it is.
f32 nativeShadowSlant(const cXyz* p, const cXyz& light) {
    const f32 ax = p[1].x - p[0].x, ay = p[1].y - p[0].y, az = p[1].z - p[0].z;
    const f32 bx = p[2].x - p[0].x, by = p[2].y - p[0].y, bz = p[2].z - p[0].z;
    const f32 x = ay * bz - az * by, y = az * bx - ax * bz, z = ax * by - ay * bx;
    const f32 towards = -(x * light.x + y * light.y + z * light.z);
    const f32 most = 0.04f * (x * x + y * y + z * z);
    if (towards <= 0.0f) {
        return 0.0f;
    }
    return towards * towards >= most ? 1.0f : towards / sqrtf(most);
}

// A triangle's part inside its caster's tile, `margin` from the edges: the
// four sides in the order of the texture's s and t, low side first. A side
// that cuts nothing would copy the points as they are and is left out.
// `points` ends at the array, of the two, that holds the part.
int nativeShadowClipToTile(NativeShadowPoint*& points, NativeShadowPoint* other, f32 margin) {
    int count = 3;
    for (int side = 0; side < 4 && count >= 3; side++) {
        const int axis = side >> 1;
        const bool keepBelow = (side & 1) != 0;
        const f32 limit = keepBelow ? 1.0f - margin : margin;
        bool cuts = false;
        for (int i = 0; i < count && !cuts; i++) {
            const f32 d = (axis ? points[i].t : points[i].s) - limit;
            cuts = !(keepBelow ? d <= 0.0f : d >= 0.0f);
        }
        if (cuts) {
            count = nativeShadowClip(points, count, other, axis, limit, keepBelow);
            std::swap(points, other);
        }
    }
    return count;
}

// A floor triangle's part inside its caster's tile (nativeShadowClipToTile):
// `receiver` takes the world to the tile. The original's winding (2, 1, 0).
int nativeShadowInTile(const dDlst_shadowTri_c& tri, const Mtx receiver, NativeShadowPoint*& points,
                       NativeShadowPoint* other, f32 margin) {
    for (int v = 0; v < 3; v++) {
        const cXyz& p = tri.mPos[2 - v];
        points[v] = {p.x, p.y, p.z,
                     receiver[0][0] * p.x + receiver[0][1] * p.y + receiver[0][2] * p.z + receiver[0][3],
                     receiver[1][0] * p.x + receiver[1][1] * p.y + receiver[1][2] * p.z + receiver[1][3]};
    }
    return nativeShadowClipToTile(points, other, margin);
}

// Whether the picture can show any floor inside a caster's tile. The original
// asks this of the box of the whole floor search, which reaches past the eye
// for a character that stands behind it: such casters come first in the list
// (nearest to the camera) and held the tiles of the ones in the picture.
// `beyond`: a pair of eyes and a picture between two ticks see a little more
// than the camera's own view.
bool nativeShadowOnScreen(dDlst_shadowReal_c& caster) {
    constexpr f32 beyond = 40.0f;
    mDoLib_clipper::changeFar(mDoLib_clipper::getFovyRate() * 10000.0f);
    bool shown = false;
    const dDlst_shadowTri_c* tri = caster.mShadowRealPoly.getTri();
    for (int n = 0; n < caster.mShadowRealPoly.mCount && !shown; n++) {
        NativeShadowPoint a[8], b[8];
        NativeShadowPoint* inside = a;
        const int count = nativeShadowInTile(tri[n], caster.mReceiverProjMtx, inside, b, 0.0f);
        if (count < 3) {
            continue;
        }
        Vec low = {inside[0].x, inside[0].y, inside[0].z}, high = low;
        for (int c = 1; c < count; c++) {
            low.x = std::min(low.x, inside[c].x);
            low.y = std::min(low.y, inside[c].y);
            low.z = std::min(low.z, inside[c].z);
            high.x = std::max(high.x, inside[c].x);
            high.y = std::max(high.y, inside[c].y);
            high.z = std::max(high.z, inside[c].z);
        }
        low.x -= beyond, low.y -= beyond, low.z -= beyond;
        high.x += beyond, high.y += beyond, high.z += beyond;
        shown = mDoLib_clipper::clip(j3dSys.getViewMtx(), &high, &low) == 0;
    }
    mDoLib_clipper::resetFar();
    return shown;
}
#endif

#if defined(DUSK_PICA_GAME_DRAW)
// The native shadow draws: the casters into the shadow image (the PICA
// renderer remembers their parts as the scene draws them), then the floor
// triangles and the blob quads as flat draws in the camera's view space.
extern "C" unsigned long long svcGetSystemTick(void);
namespace nativeShadow {
namespace pica = dusk::pica;
struct Statistics {
    unsigned frames, casters, unseen, floorTriangles, blobs, refusedDraw, refusedImage, noImage;
    unsigned long long gameTicks;
};
Statistics stats{};
pica::CompiledSource programs[2]{};
constexpr unsigned maxVertices = 252;
pica::Vertex vertices[maxVertices];
u16 indices[maxVertices * 3 / 2];
unsigned used = 0, usedIndices = 0;
pica::game::FlatDraw flat{};
static const void* simpleOwners[128];
static std::uint32_t markOwners[pica::separateNormals];
static unsigned marks;

// GX: colour 0 from the raster (vertex colour, black), alpha the raster's
// alpha times the texture's; blend src-alpha/inverse, depth LEQUAL without
// update, alpha > 0, the world fog. The backs of the floor triangles are left
// out before they get here (nativeShadowSeen).
bool compile(int textured) {
    pica::NativeProgram program;
    pica::Stage& s = program.stages[0];
    s = pica::Stage{};
    s.rgbFunction = pica::Combine::replace;
    s.rgb = {pica::Source::primary, pica::Source::primary, pica::Source::primary};
    if (textured) {
        s.alphaFunction = pica::Combine::modulate;
        s.alpha = {pica::Source::texture0, pica::Source::primary, pica::Source::primary};
        program.textureMask = 1;
    } else {
        s.alphaFunction = pica::Combine::replace;
        s.alpha = {pica::Source::primary, pica::Source::primary, pica::Source::primary};
        program.textureMask = 0;
    }
    program.stageCount = 1;
    program.perDrawFog = true;
    pica::SourcePixel pixel{};
    pixel.blendType = 1;
    pixel.blendSource = 4;
    pixel.blendDestination = 5;
    pixel.alphaCompare0 = 4;
    pixel.alphaReference0 = 0;
    pixel.alphaOp = 1;
    pixel.alphaCompare1 = 4;
    pixel.alphaReference1 = 0;
    pixel.depthTest = true;
    pixel.depthCompare = 3;
    pixel.depthWrite = false;
    pixel.cull = 0;
    pixel.colorWrite = true;
    pixel.alphaWrite = false;
    pica::SourceError error;
    return pica::game::compileFlatNative(program, pixel, programs[textured], &error) &&
           !programs[textured].nothing;
}

void flush() {
    if (usedIndices) {
        const bool ok = marks ? pica::game::drawGroundMarks(flat, {vertices, used}, {indices, usedIndices}, {markOwners, marks})
                              : pica::game::drawFlat(flat, {vertices, used}, {indices, usedIndices});
        if (!ok) ++stats.refusedDraw;
    }
    marks = 0;
    used = 0;
    usedIndices = 0;
}

// Room for a primitive of `count` vertices and `indexCount` indices.
void reserve(unsigned count, unsigned indexCount) {
    if (used + count > maxVertices || usedIndices + indexCount > sizeof(indices) / sizeof(indices[0])) {
        flush();
    }
}

// The original's vertex: the floor point through `view`, pulled towards the
// eye by the bias; texture coordinates with v up (native images).
void vertex(const Mtx view, const NativeShadowPoint& p, u8 alpha, f32 s, f32 t, f32 nearer = 0.0f) {
    const f32 z = view[2][0] * p.x + view[2][1] * p.y + view[2][2] * p.z + view[2][3];
    f32 k = 1.0f - l_nativeShadowBias;
    if (nearer != 0.0f && z < 0.0f) {
        k -= nearer / std::max(-z, 50.0f);
    }
    pica::Vertex& v = vertices[used++];
    v.position = {k * (view[0][0] * p.x + view[0][1] * p.y + view[0][2] * p.z + view[0][3]),
                  k * (view[1][0] * p.x + view[1][1] * p.y + view[1][2] * p.z + view[1][3]), k * z};
    v.normal = {0.0f, 0.0f, 0.0f};
    v.uv[0] = {s, 1.0f - t};
    v.color = {0, 0, 0, alpha};
}

void report() {
    static unsigned pictures;
    if (!dNativeLod::reportDue(pictures)) {
        return;
    }
    const unsigned period = pictures;
    pictures = 0;
    struct {
        unsigned remembered, drawn, overflow;
        unsigned long long replayTicks;
        unsigned replayCore, indices, whole, lost;
    } casters;
    pica::game::takeShadowStatistics(casters.remembered, casters.drawn, casters.overflow, casters.replayTicks,
                                     casters.replayCore, casters.indices, casters.whole, casters.lost);
    OSReport("Native PICA shadow time, last %u pictures, per picture: game thread %.3f ms, caster replay %.3f ms "
             "(core %u)\n",
             period, double(stats.gameTicks) / 268111.856 / period, double(casters.replayTicks) / 268111.856 / period,
             casters.replayCore);
    OSReport("Native PICA shadows, last %u pictures: frames %u casters %u (parts remembered %u drawn %u overflow %u, "
             "lost %u, indices %u of %u) floor triangles %u blobs %u refused draws %u refused images %u unknown images %u, shadow image %s, casters out of the picture %u\n",
             period, stats.frames, stats.casters, casters.remembered, casters.drawn, casters.overflow, casters.lost, casters.indices,
             casters.whole, stats.floorTriangles, stats.blobs, stats.refusedDraw, stats.refusedImage, stats.noImage,
             pica::game::shadowImage().value ? "on" : "refused", stats.unseen);
    // Indirect warps of 3D models (per vertex, as the GX build drew them).
    const auto w = pica::game::takeWarpStatistics();
    using Why = pica::WarpRefusal;
    auto why = [&](Why reason) { return w.refused[unsigned(reason)]; };
    static_assert(unsigned(Why::count) == 12, "name every WarpRefusal below");
    OSReport("Native PICA warps, last %u pictures: draws %llu vertices %llu; draws with a warp left out: shared %u "
             "form %u coordinate %u source %u image %u excess %u motion %u channels %u budget %u sample %u flush %u; "
             "moved as a whole %u\n",
             period, w.draws, w.vertices, why(Why::shared), why(Why::form), why(Why::coordinate), why(Why::source),
             why(Why::image), why(Why::excess), why(Why::motion), why(Why::channels), why(Why::budget),
             why(Why::sample), why(Why::flush), why(Why::whole));
    // Blend-shape faces: the vertices written for them, and the draws left at
    // rest (a bank converted before the deform maps, or no room).
    const auto f = pica::game::takeDeformStatistics();
    if (f.draws != 0 || f.atRest != 0) {
        OSReport("Native PICA faces, last %u pictures: deformed draws %llu vertices %llu, left at rest %u\n",
                 period, f.draws, f.vertices, f.atRest);
    }
    // Depth draws of see-through bodies (native/solid_shapes.hpp).
    static unsigned asked, merged;
    if (const auto& bodies = pica::solidShapes; bodies.asked != asked) {
        OSReport("Native PICA bodies, last %u pictures: depth draws %u, left to the colour draw %u\n", period,
                 bodies.asked - asked, bodies.merged - merged);
        asked = bodies.asked;
        merged = bodies.merged;
    }
    // Live colour registers below zero (native/signed_sum.hpp).
    const auto below = pica::game::takeSignedStatistics();
    if (below.stages != 0 || below.kept != 0) {
        OSReport("Native PICA registers below zero, last %u pictures: stages %llu, left at zero %llu\n",
                 period, below.stages, below.kept);
    }
    // Eyes, mouths and shards a texture pattern (BTP) changes; the ones left at
    // rest have a number their bank does not (native/PATTERN_MAP_FORMAT.md).
    const auto patterns = pica::game::takePatternStatistics();
    if (patterns.draws != 0 || patterns.atRest != 0) {
        OSReport("Native PICA texture patterns, last %u pictures: draws %llu, left at rest %u\n",
                 period, patterns.draws, patterns.atRest);
    }
    // Command words of the direct path (native/pica_direct.hpp): per group,
    // words, whole groups and changed-register groups.
    const auto d = pica::game::takeDirectStatistics();
    // Keep each record below OSReport's 255-byte text limit even when all
    // counters have twenty digits. The next controller tick needs a newline.
    OSReport("Native PICA direct commands, last %u pictures: %s, draws %llu (Citro3D flushed first %llu, handed back %llu)\n",
             period, d.on ? "on" : "off", d.draws, d.flushes, d.fallbacks);
    OSReport("Native PICA words buffers %llu (%llu whole/%llu changed) fragment %llu (%llu/%llu)\n",
             d.words[0], d.full[0], d.delta[0], d.words[1], d.full[1], d.delta[1]);
    OSReport("Native PICA words textures %llu (%llu/%llu) stages %llu (%llu/%llu) uniforms %llu draws %llu\n",
             d.words[2], d.full[2], d.delta[2], d.words[3], d.full[3], d.delta[3], d.words[4], d.words[5]);
    // What a draw costs before the GPU: its record, unpacked on core 2, and
    // the palette rows that differ from the draw before.
    OSReport("Native PICA per picture, last %u: draws %.1f, of 9 to 16 matrices %.1f, matrix rows sent %.1f, uniform words %.1f, queued record bytes %.0f\n",
             period, double(d.draws) / period, double(d.largeDraws) / period, double(d.matrixRows) / period,
             double(d.words[4]) / period, double(d.recordBytes) / period);
#if defined(DUSK_GAME_DIAGNOSTICS)
    // The meshes the PICA reads from its own memory (native/mesh_choice.hpp).
    const auto place = pica::game::meshPlaceReport();
    OSReport("Native meshes in video memory: %u parts, %u KB, no gap %u times; of the indices drawn, vertices/lists a "
             "place would hold: 256 KB %u/%u%%, 512 KB %u/%u, 1024 KB %u/%u, 1536 KB %u/%u, 2048 KB %u/%u, 3072 KB %u/%u\n",
             place.parts, place.kb, place.gaps, place.held[0][0], place.held[0][1], place.held[1][0], place.held[1][1],
             place.held[2][0], place.held[2][1], place.held[3][0], place.held[3][1], place.held[4][0], place.held[4][1],
             place.held[5][0], place.held[5][1]);
    // First uses of 2D and particle looks and images, and the drains of the
    // draw queue that first uses still cost the game thread.
    const auto news = pica::game::takeFlatNews();
    OSReport("Native PICA first uses, last %u pictures: looks %u (in an older one's place %u, waited %u; held %u), "
             "images %u (waited %u, refused beside the draws %u)\n",
             period, news.looks, news.looksReplaced, news.looksWaited, news.looksHeld, news.images, news.imagesWaited,
             news.imagesRefused);
    OSReport("Native PICA queue drains for first uses, last %u pictures: %u, with draws left %u, %.2f ms\n", period,
             news.drains, news.drainsLeft, double(news.drainTicks) / 268111.856);
    // What the new images cost the game thread (native/image_pack.hpp).
    const auto packed = pica::images::takePacking();
    char again[96] = "";
    if (pica::imagepack::tileTrial.both) {
        std::snprintf(again, sizeof(again), "; texel by texel %.2f ms, longest %.2f, different %u",
                      double(packed.slowTicks) / 268111.856, double(packed.slowLongest) / 268111.856, packed.different);
    }
    OSReport("Native PICA images packed, last %u pictures: %u, %u texels, %.2f ms, longest %.2f%s\n", period, packed.images,
             packed.texels, double(packed.ticks) / 268111.856, double(packed.longest) / 268111.856, again);
    unsigned panes[3], places, misplaced;
    j2dnative::keptPictures(panes);
    j2dnative::paneChecks(places, misplaced);
    OSReport("Native 2D panes since the start: pictures sent again %u, made %u, different %u; places compared %u, "
             "different %u\n", panes[0], panes[1], panes[2], places, misplaced);
    // 2D and effect draws a fast path or the engine did not take, since the
    // start: a room whose numbers move has something missing or drawn the
    // slow way.
    const auto& none = j2dnative::statistics();
    const auto& weather = ::dusk::pica::profile::weatherRefusals;
    OSReport("Native PICA refusals since the start: flat %lu; effects combiner %u pixel %u image %u queue %u indirect %u "
             "corner %u; weather quads left out %u, as corners %u; other draws left out %u\n",
             pica::game::flatStatistics().refused, none.combinerRefused, none.pixelRefused, none.imageRefused,
             none.queueRefused, none.indirect, none.badGeometry, weather.leftOut, weather.asCorners,
             pica::game::drawsLeftOut());
#endif
    stats = {};
}
}  // namespace nativeShadow
#endif
}  // namespace
#else
#define SHADOW_COPY_FILTER GX_TRUE
#define SHADOW_REAL_LIMIT 8
#endif

void dDlst_shadowControl_c::init() {
#if defined(DUSK_PICA_GAME_DRAW)
    // The caster tiles are drawn into the engine's own shadow image
    // (pica::game::shadowImage): no texture object of the game's.
    return;
#elif defined(DUSK_TARGET_3DS)
    // One static RGBA8 image holds every caster tile. It is registered as a
    // copy destination once; its pixels live in the GPU texture only.
    static bool l_registered;
    if (!l_registered) {
        ResTIMG* timg = reinterpret_cast<ResTIMG*>(l_nativeShadowImage);
        timg->format = GX_TF_RGBA8;
        timg->alphaEnabled = true;
        timg->width = l_nativeShadowWidth;
        timg->height = l_nativeShadowHeight;
        timg->minFilter = GX_LINEAR;
        timg->magFilter = GX_LINEAR;
        timg->mipmapCount = 1;
        timg->imageOffset = 0x20;
        // GX translator: the image is a copy destination.
        if (!dusk::native::registerCopyImage({l_nativeShadowImage, sizeof(l_nativeShadowImage)},
                                             l_nativeShadowImage + 0x20)) {
            OSPanic(__FILE__, __LINE__, "Native shadow image registration failed");
        }
        l_registered = true;
    }
    mShadowTexObj[0].reset();
    dtexobj::init(&mShadowTexObj[0], l_nativeShadowImage + 0x20, l_nativeShadowWidth,
                  l_nativeShadowHeight, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_DISABLE);
    dtexobj::initLOD(&mShadowTexObj[0], GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE,
                     GX_ANISO_1);
    return;
#else
#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    mTexResScale = dusk::getSettings().game.shadowResolutionMultiplier;
    // Increase shadow map resolution
    u16 l_realImageSize[2] =
    {
        static_cast<u16>(192 * mTexResScale),
        static_cast<u16>(64 * mTexResScale)
    };
#else
    static u16 l_realImageSize[2] = {192, 64};
#endif

    for (int i = 0; i < 2; i++) {
        u16 size = l_realImageSize[i];

#ifdef TARGET_PC
        u32 buffer_size = 0x20; // No need to allocate memory for texture
#else
        u32 buffer_size = GXGetTexBufferSize(size, size, 5, GX_DISABLE, 0);
#endif
        JKR_DELETE_ARRAY(mShadowTexData[i]);
        mShadowTexData[i] = JKR_NEW_ARRAY_ARGS(u8, buffer_size, 0x20);

        mShadowTexObj[i].reset();
        GXInitTexObj(&mShadowTexObj[i], mShadowTexData[i], size, size, GX_TF_RGB5A3, GX_CLAMP,
                     GX_CLAMP, GX_DISABLE);
        GXInitTexObjLOD(&mShadowTexObj[i], GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE,
                        GX_FALSE, GX_ANISO_1);
    }
#endif
}


void dDlst_shadowControl_c::reset() {
    dDlst_shadowReal_c* shadowReal = mReal;

    for (int i = 0; i < REAL_ENTRIES; i++) {
        shadowReal->reset();
        shadowReal++;
    }

    mSimpleNum = 0;
    mRealNum = 0;
    field_0x4 = NULL;

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
    if (mTexResScale != dusk::getSettings().game.shadowResolutionMultiplier)
        init();
#endif
}

void dDlst_shadowControl_c::imageDraw(Mtx param_0) {
    ATTRIBUTE_ALIGN(32) static u8 l_matDL[] = {
        0x10, 0x00, 0x00, 0x10, 0x0E, 0x00, 0x00, 0x04, 0x00, 0x10, 0x00, 0x00, 0x10, 0x10,
        0x00, 0x00, 0x04, 0x00, 0x61, 0x28, 0x38, 0x00, 0x00, 0x61, 0xC0, 0x08, 0xFF, 0xF2,
        0x61, 0xC1, 0x08, 0xFF, 0x90, 0x61, 0x43, 0x00, 0x00, 0x41, 0x61, 0xF3, 0x7F, 0x00,
        0x00, 0x10, 0x00, 0x00, 0x10, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x10,
        0x09, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x40, 0x10, 0x61, 0xEE, 0x00, 0x00,
        0x00, 0x61, 0xEF, 0x00, 0x00, 0x00, 0x61, 0xF0, 0x00, 0x00, 0x00, 0x61, 0xF1, 0x00,
        0x00, 0x00, 0x61, 0xF2, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    };

#if defined(DUSK_TARGET_3DS)
    // Nothing is drawn here. Each caster gets its tile, and its models are
    // tagged so that the PICA draws the scene makes for them are remembered;
    // draw() replays those draws into the shadow image after the scene's
    // opaque lists (see shadow_casters.hpp).
    if (dusk::native_effects::shadows < 2) {
        return;
    }
    dDlst_shadowReal_c* order[SHADOW_REAL_LIMIT];
    int casters = 0, link = 0, large = -1;
    for (dDlst_shadowReal_c* caster = field_0x4; caster != NULL; caster = caster->getZsortNext()) {
        if (caster->isUse() && casters < SHADOW_REAL_LIMIT) {
            const NativeShadowCaster& asked = l_nativeShadowCaster[caster - mReal];
            if (asked.link) {
                link = casters;
            } else if (large < 0 && caster->getCameraZ() == FLT_MAX && asked.size > 800.0f) {
                large = casters;
            }
            order[casters++] = caster;
        }
    }
    // The first two tiles go by who the caster is, the rest by distance: Epona
    // draws before Link, and had the large tile while Link's shadow was coarse.
    if (link != 0) {
        std::rotate(order, order + link, order + link + 1);
        large += large >= 0 && large < link;
    }
    l_nativeShadowTile = l_nativeShadowTiles[large > 0];
    if (large > 1) {
        std::rotate(order + 1, order + large, order + large + 1);
    }
    int tile = 0;
    while (tile < casters) {
        dDlst_shadowReal_c* caster = order[tile];
        // The tile spans 0.8 x the caster's size (set: an orthographic box
        // of half-width 0.4 x size): its pixels per world unit choose the
        // caster's level of detail (d_native_lod.h "shadowlevels").
        const f32 size = l_nativeShadowCaster[caster - mReal].size;
        const f32 unitPixels = size > 0.0f ? l_nativeShadowTile[tile].size / (0.8f * size) : 0.0f;
        caster->field_0x3 = tile++;
        const u8 slot = tile; // 1..8: the caster's tile, counted from one.
        for (u8 i = 0; i < caster->mModelNum; i++) {
            u8& mark = caster->mpModels[i]->mNativeShadowSlot;
            mark = slot | (mark & dusk::pica::shadowOnly);
            caster->mpModels[i]->mNativeShadowUnitPixels = unitPixels;
        }
    }
#if !defined(DUSK_PICA_GAME_DRAW)
    if (tile != 0) {
        dusk::native::armGxShadowCasters();
    }
#endif
    return;
#else

    static GXColor l_imageDrawColor[4] = {
        {255, 0, 0, 0},
        {0, 255, 0, 0},
        {0, 0, 255, 0},
        {0, 0, 0, 255},
    };


    GXCallDisplayList(l_matDL, 0x60);
    GXSetZMode(GX_DISABLE, GX_LEQUAL, GX_DISABLE);
    GXSetZCompLoc(GX_TRUE);
#if TARGET_PC
    GXSetBlendMode(GX_BM_BLEND, GX_BL_ONE, GX_BL_ONE, GX_LO_CLEAR);
#else
    GXSetBlendMode(GX_BM_LOGIC, GX_BL_ONE, GX_BL_ONE, GX_LO_OR);
#endif
    GXSetClipMode(GX_CLIP_DISABLE);
    j3dSys.setDrawModeOpaTexEdge();
    J3DShape::resetVcdVatCache();
    dDlst_shadowReal_c* shadowReal = field_0x4;
    int chan = 0;
    int tex = 0;
    u16 r27;
    u16 r26;
#ifdef TARGET_PC
    bool needsRestore = false;
#endif
    for (; shadowReal; shadowReal = shadowReal->getZsortNext()) {
        if (shadowReal->isUse()) {
            if (chan == 0) {
                r27 = GXGetTexObjWidth(&mShadowTexObj[tex]);
                r26 = r27 * 2;
#ifdef TARGET_PC
                GXCreateFrameBuffer(r26, r26);
                needsRestore = true;
#else
                GXSetViewport(0.0f, 0.0f, r26, r26, 0.0f, 1.0f);
                GXSetScissor(0, 0, r26, r26);
#endif
            }
            GXSetTevColor(GX_TEVREG0, l_imageDrawColor[chan]);
            if (chan == 3) {
                GXSetColorUpdate(GX_DISABLE);
                GXSetAlphaUpdate(GX_ENABLE);
            }
            shadowReal->imageDraw(param_0);
            chan = (chan + 1) % 4;
            if (chan == 0) {
                GXSetTexCopySrc(0, 0, r26, r26);
                GXSetTexCopyDst(r27, r27, GX_TF_RGB5A3, SHADOW_COPY_FILTER);
                GXSetColorUpdate(GX_ENABLE);
                GXCopyTex(mShadowTexData[tex++], GX_TRUE);
                GXPixModeSync();
                GXSetAlphaUpdate(GX_DISABLE);
            }
        }
    }
    if (chan) {
        GXSetTexCopySrc(0, 0, r26, r26);
        GXSetTexCopyDst(r27, r27, GX_TF_RGB5A3, SHADOW_COPY_FILTER);
        GXCopyTex(mShadowTexData[tex], GX_TRUE);
        GXPixModeSync();
        GXSetAlphaUpdate(GX_DISABLE);
    }
#ifdef TARGET_PC
    if (needsRestore) {
        GXRestoreFrameBuffer();
    }
#endif
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetDither(GX_TRUE);
#endif
}

#if defined(DUSK_TARGET_3DS)
void dDlst_shadowControl_c::draw(Mtx param_0) {
    if (dusk::native_effects::shadows == 0) {
        return;
    }
#if defined(DUSK_PICA_GAME_DRAW)
    {
        namespace pica = dusk::pica;
        using namespace nativeShadow;
        ++stats.frames;
        report();
        struct Timed {
            u64 start = svcGetSystemTick();
            ~Timed() { stats.gameTicks += svcGetSystemTick() - start; }
        } timed;
        bool real = false;
        cXyz eye;
        if (dusk::native_effects::shadows >= 2) {
            // Caster pass: every tagged model's remembered parts into its
            // tile, seen from its light.
            pica::ShadowTile tiles[SHADOW_REAL_LIMIT] = {};
            Mtx inverse;
            MTXInverse(param_0, inverse);
            eye.set(inverse[0][3], inverse[1][3], inverse[2][3]);
            bool tagged = false;
            for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
                if (!i->isUse() || i->field_0x3 >= SHADOW_REAL_LIMIT) {
                    continue;
                }
                tagged = true;
                for (u8 n = 0; n < i->mModelNum; n++) {
                    // The lists after this one still have to know (J3DNativePass::posed).
                    i->mpModels[n]->mNativeShadowSlot &= dusk::pica::shadowOnly;
                    i->mpModels[n]->mNativeShadowUnitPixels = 0.0f;
                }
                if (i->mShadowRealPoly.mCount == 0) {
                    continue;
                }
                const NativeShadowTile& area = l_nativeShadowTile[i->field_0x3];
                pica::ShadowTile& tile = tiles[i->field_0x3];
                Mtx toTile;
                cMtx_concat(i->mReceiverProjMtx, inverse, toTile);
                for (int c = 0; c < 4; c++) {
                    tile.st[0][c] = toTile[0][c];
                    tile.st[1][c] = toTile[1][c];
                }
                tile.x = area.x;
                tile.y = area.y;
                tile.size = area.size;
                tile.used = true;
                real = true;
                ++stats.casters;
            }
            if (tagged && !pica::game::drawShadowCasters({tiles, SHADOW_REAL_LIMIT})) {
                real = false;
            }
        }
        if (!real && mSimpleNum == 0) {
            return;
        }
        pica::game::FlatDraw pass{};
        if (!pica::game::frameActive() || !pica::game::prepareFlatCamera(pass)) {
            ++stats.refusedDraw;
            return;
        }
        mDoExt_nativeWorldFog(pass.fog);
        const pica::TextureHandle image = pica::game::shadowImage();
        if (real && image.value != 0 && compile(1)) {
            // Floor triangles of every caster, cut to the caster's tile.
            flat = pass;
            flat.material = programs[1].material;
            flat.textures[0] = image;
            flat.samplers[0] = pica::Sampler{};
            flat.samplerMask = 1;
            const f32 invW = 1.0f / l_nativeShadowWidth;
            const f32 invH = 1.0f / l_nativeShadowHeight;
            for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
                if (!i->isUse() || i->mShadowRealPoly.mCount == 0 || i->field_0x3 >= SHADOW_REAL_LIMIT) {
                    continue;
                }
                dusk::native_effects::counters.realShadows++;
                const NativeShadowTile& area = l_nativeShadowTile[i->field_0x3];
                const f32 margin = 1.0f / area.size;
                const u8 alpha = i->field_0x1;
                const cXyz light(-i->mViewMtx[2][0], -i->mViewMtx[2][1], -i->mViewMtx[2][2]);
                const dDlst_shadowTri_c* tri = i->mShadowRealPoly.getTri();
                for (int n = 0; n < i->mShadowRealPoly.mCount; n++, tri++) {
                    if (!nativeShadowSeen(tri->mPos, eye)) {
                        continue;
                    }
                    NativeShadowPoint a[8], b[8];
                    NativeShadowPoint* inside = a;
                    const int count = nativeShadowInTile(*tri, i->mReceiverProjMtx, inside, b, margin);
                    if (count < 3) {
                        continue;
                    }
                    const u8 shown = u8(alpha * nativeShadowSlant(tri->mPos, light) + 0.5f);
                    if (shown == 0) {
                        continue;
                    }
                    reserve(count, 3 * (count - 2));
                    const unsigned first = used;
                    for (int c = 0; c < count; c++) {
                        vertex(param_0, inside[c], shown, (area.x + inside[c].s * area.size) * invW,
                               (area.y + inside[c].t * area.size) * invH, l_nativeShadowNearer);
                    }
                    for (int v = 1; v + 1 < count; v++) {
                        indices[usedIndices++] = u16(first);
                        indices[usedIndices++] = u16(first + v);
                        indices[usedIndices++] = u16(first + v + 1);
                        dusk::native_effects::counters.realShadowTriangles++;
                        ++stats.floorTriangles;
                    }
                }
            }
            flush();
        }

        // Blob shadows: one draw for every run of quads with the same texture.
        static u8 l_done[128];
        for (int i = 0; i < mSimpleNum; i++) {
            l_done[i] = 0;
        }
        for (int first = 0; first < mSimpleNum; first++) {
            if (l_done[first]) {
                continue;
            }
            TGXTexObj* tex = mSimple[first].mpTexObj;
            f32 repeat = 1.0f;
            f32 scaleU = 1.0f, scaleV = 1.0f;
            flat = pass;
            bool usable = true;
            if (tex != NULL) {
                const ResTIMG* timg = mDoLib_nativeTexObjImage(tex);
                pica::images::View view;
                pica::Sampler sampler;
                if (timg == NULL) {
                    ++stats.noImage;
                    usable = false;
                } else {
                    j2dnative::Map map{};
                    map.image = timg;
                    map.wrapS = timg->wrapS;
                    map.wrapT = timg->wrapT;
                    map.minFilter = timg->minFilter;
                    map.magFilter = timg->magFilter;
                    if (!j2dnative::bindMap(map, view, sampler) || !compile(1)) {
                        ++stats.refusedImage;
                        usable = false;
                    } else {
                        flat.material = programs[1].material;
                        flat.textures[0] = view.texture;
                        flat.samplers[0] = sampler;
                        flat.samplerMask = 1;
                        scaleU = view.scaleU;
                        scaleV = view.scaleV;
                        if (timg->width != timg->height) {
                            repeat = 2.0f;
                        }
                    }
                }
            } else if (compile(0)) {
                flat.material = programs[0].material;
            } else {
                usable = false;
                ++stats.refusedDraw;
            }
            int count = 0;
            for (int i = first; i < mSimpleNum; i++) {
                dDlst_shadowSimple_c& simple = mSimple[i];
                if (simple.mpTexObj != tex) {
                    continue;
                }
                l_done[i] = 1;
                if (!usable) {
                    continue;
                }
                // The quad is the original "seal": the unit square of the
                // floor frame, one unit above the floor.
                Mtx frame;
                cMtx_concat(param_0, simple.mMtx, frame);
                static const f32 l_corner[4][4] = {
                    {-1.0f, -1.0f, 0.0f, 0.0f},
                    {1.0f, -1.0f, 1.0f, 0.0f},
                    {1.0f, 1.0f, 1.0f, 1.0f},
                    {-1.0f, 1.0f, 0.0f, 1.0f},
                };
                if (dusk::native::presentation::unlocked && dusk::native_effects::shadows == 1) {
                    if (marks == pica::separateNormals) flush();
                    markOwners[marks++] = std::uint32_t(reinterpret_cast<std::uintptr_t>(simpleOwners[i]));
                }
                reserve(4, 6);
                const unsigned base = used;
                for (int c = 0; c < 4; c++) {
                    NativeShadowPoint p;
                    p.x = l_corner[c][0];
                    p.y = 1.0f;
                    p.z = l_corner[c][1];
                    vertex(frame, p, simple.mAlpha, l_corner[c][2] * repeat * scaleU, l_corner[c][3] * scaleV);
                }
                static const u8 l_quad[6] = {0, 1, 2, 0, 2, 3};
                for (int c = 0; c < 6; c++) {
                    indices[usedIndices++] = u16(base + l_quad[c]);
                }
                ++count;
            }
            flush();
            dusk::native_effects::counters.simpleShadows += count;
            dusk::native_effects::counters.simpleShadowDraws++;
            stats.blobs += count;
        }
        return;
    }
#else
    bool real = false;
    if (dusk::native_effects::shadows >= 2) {
        for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
            if (i->isUse() && i->mShadowRealPoly.mCount != 0) {
                real = true;
                break;
            }
        }
    }
    if (dusk::native_effects::shadows >= 2) {
        // Caster pass: replay the remembered draws of every tagged model into
        // its tile, seen from its light.
        dusk::native::ShadowCasterView views[SHADOW_REAL_LIMIT] = {};
        Mtx inverse;
        MTXInverse(param_0, inverse);
        bool tagged = false;
        const auto* link = dusk::native::gpuShadowProfileMode != dusk::native::GpuShadowProfileMode::off
                               ? daAlink_getAlinkActorClass() : nullptr;
        for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
            if (!i->isUse() || i->field_0x3 >= SHADOW_REAL_LIMIT) {
                continue;
            }
            tagged = true;
            for (u8 n = 0; n < i->mModelNum; n++) {
                i->mpModels[n]->mNativeShadowSlot = 0;
                i->mpModels[n]->mNativeShadowUnitPixels = 0.0f;
            }
            if (i->mShadowRealPoly.mCount == 0) {
                continue;
            }
            const NativeShadowTile& area = l_nativeShadowTile[i->field_0x3];
            dusk::native::ShadowCasterView& view = views[i->field_0x3];
            Mtx toTile;
            cMtx_concat(i->mReceiverProjMtx, inverse, toTile);
            view.used = true;
            if (link) {
                bool body = false;
                bool other = false;
                for (u8 n = 0; n < i->mModelNum; ++n) {
                    const J3DModel* model = i->mpModels[n];
                    const bool isBody = link->isShadowProfileBody(model);
                    body |= isBody;
                    other |= !isBody && !link->isShadowProfileEquipment(model);
                }
                if (body) {
                    view.owner = other ? dusk::native::ShadowCasterOwner::shared
                                       : dusk::native::ShadowCasterOwner::link;
                }
            }
            for (int c = 0; c < 4; c++) {
                view.st[0][c] = toTile[0][c];
                view.st[1][c] = toTile[1][c];
            }
            view.x = area.x;
            view.y = area.y;
            view.size = area.size;
        }
        if (tagged && !dusk::native::drawGxShadowCasters(l_nativeShadowImage + 0x20,
                                                          l_nativeShadowWidth,
                                                          l_nativeShadowHeight, views)) {
            real = false;
        }
    }

    if (!real && mSimpleNum == 0) {
        return;
    }

    static Mtx l_identity = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    };
    j3dSys.reinitGX();
    GXSetNumIndStages(0);
    dKy_GxFog_set();
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    GXSetZMode(GX_ENABLE, GX_LEQUAL, GX_DISABLE);
    GXSetZCompLoc(GX_TRUE);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetCullMode(GX_CULL_NONE);
    GXSetClipMode(GX_CLIP_ENABLE);
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
    GXLoadPosMtxImm(l_identity, GX_PNMTX0);
    GXSetCurrentMtx(GX_PNMTX0);

    if (real) {
        using namespace dusk::native;
        static const unsigned floorTimer = registerGxNamedProfile("shadow.floor");
        GxNamedProfileScope timing(floorTimer);
        ShadowFloorBlock block;
        const bool batch = features::on(features::Id::keptWork) && kept::floorEnabled && duskNativeCanBatchShadowFloor();
        const auto trianglesBefore = dusk::native_effects::counters.realShadowTriangles;
        // Floor triangles of every caster, cut to the caster's tile: outside
        // it the original samples the clamped (empty) border, so nothing is
        // lost, and a triangle never reaches a neighbouring tile.
        nativeShadowMaterial(true);
        GXLoadTexObj(&mShadowTexObj[0], GX_TEXMAP0);
        const f32 invW = 1.0f / l_nativeShadowWidth;
        const f32 invH = 1.0f / l_nativeShadowHeight;
        bool open = false;
        for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
            if (!i->isUse() || i->mShadowRealPoly.mCount == 0 || i->field_0x3 >= SHADOW_REAL_LIMIT) {
                continue;
            }
            dusk::native_effects::counters.realShadows++;
            const NativeShadowTile& area = l_nativeShadowTile[i->field_0x3];
            const f32 margin = 1.0f / area.size;
            const u8 alpha = i->field_0x1;
            const MtxP m = i->mReceiverProjMtx;
            const dDlst_shadowTri_c* tri = i->mShadowRealPoly.getTri();
            for (int n = 0; n < i->mShadowRealPoly.mCount; n++, tri++) {
                NativeShadowPoint a[8], b[8];
                for (int v = 0; v < 3; v++) {
                    // Same winding as the original draw (2, 1, 0).
                    const cXyz& p = tri->mPos[2 - v];
                    a[v].x = p.x;
                    a[v].y = p.y;
                    a[v].z = p.z;
                    a[v].s = m[0][0] * p.x + m[0][1] * p.y + m[0][2] * p.z + m[0][3];
                    a[v].t = m[1][0] * p.x + m[1][1] * p.y + m[1][2] * p.z + m[1][3];
                }
                int count = nativeShadowClip(a, 3, b, 0, margin, false);
                if (count >= 3) {
                    count = nativeShadowClip(b, count, a, 0, 1.0f - margin, true);
                }
                if (count >= 3) {
                    count = nativeShadowClip(a, count, b, 1, margin, false);
                }
                if (count >= 3) {
                    count = nativeShadowClip(b, count, a, 1, 1.0f - margin, true);
                }
                if (count < 3) {
                    continue;
                }
                if (!open) {
                    GXBegin(GX_TRIANGLES, GX_VTXFMT0, GX_AUTO);
                    open = true;
                }
                for (int v = 1; v + 1 < count; v++) {
                    const NativeShadowPoint* corner[3] = {&a[0], &a[v], &a[v + 1]};
                    for (int c = 0; c < 3; c++) {
                        nativeShadowVertex(param_0, *corner[c], alpha,
                                           (area.x + corner[c]->s * area.size) * invW,
                                           (area.y + corner[c]->t * area.size) * invH, batch ? &block : nullptr);
                    }
                    dusk::native_effects::counters.realShadowTriangles++;
                }
            }
        }
        if (open) {
            if (batch) block.flush(duskNativeStreamWrite);
            GXEnd();
        }
        if (gxSparseVertexProfiling) {
            static const unsigned writes = registerGxNamedProfile("shadow.floorWrites");
            const unsigned corners = 3 * (dusk::native_effects::counters.realShadowTriangles - trianglesBefore);
            if (writes < gxNamedProfiles.size())
                gxNamedProfiles[writes].calls += batch ? (corners + block.capacity - 1) / block.capacity : 3 * corners;
        }
    }

    // Blob shadows: one draw for every run of quads with the same texture.
    static u8 l_done[128];
    for (int i = 0; i < mSimpleNum; i++) {
        l_done[i] = 0;
    }
    for (int first = 0; first < mSimpleNum; first++) {
        if (l_done[first]) {
            continue;
        }
        TGXTexObj* tex = mSimple[first].mpTexObj;
        int count = 0;
        for (int i = first; i < mSimpleNum; i++) {
            count += mSimple[i].mpTexObj == tex;
        }
        f32 repeat = 1.0f;
        nativeShadowMaterial(tex != NULL);
        if (tex != NULL) {
            GXLoadTexObj(tex, GX_TEXMAP0);
            if (GXGetTexObjWidth(tex) != GXGetTexObjHeight(tex)) {
                repeat = 2.0f;
            }
        }
        GXBegin(GX_QUADS, GX_VTXFMT0, count * 4);
        for (int i = first; i < mSimpleNum; i++) {
            dDlst_shadowSimple_c& simple = mSimple[i];
            if (simple.mpTexObj != tex) {
                continue;
            }
            l_done[i] = 1;
            // The quad is the original "seal": the unit square of the floor
            // frame, one unit above the floor.
            Mtx frame;
            cMtx_concat(param_0, simple.mMtx, frame);
            static const f32 l_corner[4][4] = {
                {-1.0f, -1.0f, 0.0f, 0.0f},
                {1.0f, -1.0f, 1.0f, 0.0f},
                {1.0f, 1.0f, 1.0f, 1.0f},
                {-1.0f, 1.0f, 0.0f, 1.0f},
            };
            for (int c = 0; c < 4; c++) {
                NativeShadowPoint p;
                p.x = l_corner[c][0];
                p.y = 1.0f;
                p.z = l_corner[c][1];
                nativeShadowVertex(frame, p, simple.mAlpha, l_corner[c][2] * repeat,
                                   l_corner[c][3]);
            }
        }
        GXEnd();
        dusk::native_effects::counters.simpleShadows += count;
        dusk::native_effects::counters.simpleShadowDraws++;
    }

    J3DShape::resetVcdVatCache();
    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
#endif
}
#else
void dDlst_shadowControl_c::draw(Mtx param_0) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
    static GXTevColorChan l_tevColorChan[4] = {
        GX_CH_RED,
        GX_CH_GREEN,
        GX_CH_BLUE,
        GX_CH_ALPHA,
    };

    j3dSys.reinitGX();
    GXSetNumIndStages(0);
    dKy_GxFog_set();

    GXSetChanCtrl(GX_ALPHA0, GX_DISABLE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE, GX_AF_NONE);
    GXSETARRAY(GX_VA_POS, l_shadowVolPos, sizeof(l_shadowVolPos), sizeof(l_shadowVolPos[0]), true);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0);
    GXSetNumTevStages(1);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
#ifdef TARGET_PC
    Mtx draw_mtx;
    if (dusk::interp::lookup_replacement(param_0, draw_mtx)) {
        GXLoadPosMtxImm(draw_mtx, GX_PNMTX0);
    } else {
#endif
        GXLoadPosMtxImm(param_0, GX_PNMTX0);
#ifdef TARGET_PC
    }
#endif
    GXColor matColor = {0, 0, 0, 0x20};
    GXSetChanMatColor(GX_ALPHA0, matColor);

    static GXColor clearColor = {0x00, 0x00, 0x00, 0x40};
    clearColor.a = mDoGph_gInf_c::getBackColor().a;
    GXSetTevColor(GX_TEVREG1, clearColor);
    GXSetTevColor(GX_TEVREG2, g_whiteColor);

    dDlst_shadowReal_c* real = field_0x4;
    for (int i2 = 0, i3 = 0; real != NULL; real = real->getZsortNext()) {
        if (real->isUse()) {
            if (i2 == 0) {
                TGXTexObj* obj = &mShadowTexObj[i3];
                i3++;

                GXLoadTexObj(obj, GX_TEXMAP0);
            }

            GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE,
                                  l_tevColorChan[i2]);
            real->draw();
            i2 = (i2 + 1) % 4;
        }
    }

    GXSetTevSwapModeTable(GX_TEV_SWAP0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGB8, 0);
    GXSETARRAY(GX_VA_POS, l_simpleShadowPos, sizeof(l_simpleShadowPos), sizeof(l_simpleShadowPos[0]), true);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);

    dDlst_shadowSimple_c* simple = mSimple;
    for (int i = 0; i < mSimpleNum; i++) {
        simple->draw();
        simple++;
    }

    GXSetColorUpdate(GX_ENABLE);
    GXSetAlphaUpdate(GX_DISABLE);
}
#endif

int dDlst_shadowControl_c::setReal(u32 param_1, s8 param_2, J3DModel* param_3, cXyz* param_4,
                                       f32 param_5, f32 param_6, dKy_tevstr_c* param_7) {
    DUSK_TICK_PROFILE(tick_profile, "draw.shadowReal");
    static Mtx mtx_adj = {
        {0.5f, 0.0f, 0.0f, 0.5f},
        {0.0f, -0.5f, 0.0f, 0.5f},
        {0.0f, 0.0f, 1.0f, 0.0f},
    };

#if defined(DUSK_TARGET_3DS)
    // Simple mode uses ground quads. Skip model caster work.
    if (dusk::native_effects::shadows < 2) {
        return 0;
    }
    // A caster as large as a landscape (the wall of light of the title screen
    // asks for a shadow 658 000 units wide) cannot be drawn into a shadow
    // tile, but its ground search walks every collision polygon of the stage:
    // 5 230 polygons and 40 ms per picture there, on the console too. No
    // character or boss comes near this size.
    if (param_5 > 20000.0f) {
        dusk::native_effects::counters.realShadowDemoted++;
        return 0;
    }
    // A caster without a tile (blob-only mode, far from the camera, or over
    // the limit below) is drawn as a blob on the floor under it, as dark as
    // its model shadow would be, instead of losing its shadow.
    const auto demote = [this](const cXyz& pos, f32 size, f32 height, f32 darkness) {
        if (darkness <= 0.0f) {
            return;
        }
        cXyz up(0.0f, 1.0f, 0.0f);
        cXyz at = pos;
        f32 radius = size * 0.07f;
        if (radius < 25.0f) {
            radius = 25.0f;
        } else if (radius > 110.0f) {
            radius = 110.0f;
        }
        // A negative last argument is an explicit darkness (see set()).
        if (setSimple(&at, pos.y - height, radius, &up, 0, -darkness, &mSimpleTexObj)) {
            dusk::native_effects::counters.realShadowDemoted++;
        }
    };
    // Darkness of the model shadow this call would make (setShadowRealMtx).
    const auto darknessOf = [param_7](f32 strength) {
        setkankyoShadow(param_7, &strength);
        return g_envHIO.mOther.mShadowDensity * strength * (1.0f / 255.0f);
    };
    bool nativeFar = false;
    // Link, Epona and every caster during an event keep the Alpha 13 depth.
    const bool lodOwnCaster = dNativeLod::drawOwner == (const void*)dComIfGp_getPlayer(0) ||
                              dNativeLod::drawOwner == (const void*)dComIfGp_getHorseActor() ||
                              dComIfGp_event_runCheck();
    const auto& lod = dNativeLod::config();
    const bool shadowLod = dusk::native::features::on(dusk::native::features::Id::shadowLod);
    // The Domain's Zora can fill the real-shadow list together. Blend their
    // distant shadows to the existing blobs sooner, keeping the ordinary
    // depth and size rules for other casters, events and custom thresholds.
    const bool zoraCrowd = shadowLod && !lodOwnCaster && lod.shadowDepth == 1400.0f && lod.shadowPixels == 16.0f &&
                           dNativeLod::drawOwnerName == fpcNm_NPC_ZRA_e && dComIfGp_roomControl_getStayNo() == 0 &&
                           std::strcmp(dComIfGp_getStartStageName(), "F_SP113") == 0;
    const f32 lodFade = ((zoraCrowd ? 1100.0f : lod.shadowDepth) - 1000.0f) * 0.001f;
    const f32 shadowPixels = zoraCrowd ? 24.0f : lod.shadowPixels;
    // Rule "fade": the share of the shadow drawn as a blob in the bands
    // before the blob thresholds (0 with the switch off: the step).
    const bool fadeShadow = dusk::native::features::on(dusk::native::features::Id::fade);
    f32 blobShare = 0.0f;
#endif

    f32 fVar1;
    f32 dVar16 = (param_2 == 0) ? 1.0f : (1.0f - 0.003f * param_6);
    if (dVar16 <= 0.0f) {
        return 0;
    }
    if (dVar16 > 1.0f) {
        dVar16 = 1.0f;
    }
    cXyz acStack_94;
    cMtx_multVec(j3dSys.getViewMtx(), param_4, &acStack_94);
    if ((acStack_94.z - param_5) >= 0.0f) {
        return 0;
    }
    f32 dVar17 = acStack_94.z + param_5;
    if (dVar17 < -1000.0f) {
        f32 fVar1 = 0.001f * (-1000.0f - dVar17);
        if (fVar1 >= 1.0f) {
            return 0;
        }
        dVar16 = (dVar16 * (1.0f - fVar1));
#if defined(DUSK_TARGET_3DS)
        // The original fades a model shadow out between 1000 and 2000 units
        // from the camera. Past 40% of that fade the shadow is a few faint
        // pixels: a blob of the same darkness replaces the caster's image.
        // Level of detail "shadow" (d_native_lod.h): the casters other than
        // Link and Epona become blobs from the configured depth on (their
        // image costs a replay of every draw of their models).
        const f32 blobDepth = lodOwnCaster ? (lodFade > 0.4f ? lodFade : 0.4f) : lodFade;
        nativeFar = param_2 != 0 && fVar1 > blobDepth;
        dNativeLod::census.shadowBlobs += nativeFar && !lodOwnCaster;
        if (fadeShadow && param_2 != 0 && !nativeFar) {
            blobShare = dNativeLod::shadowBlobShare(fVar1, blobDepth, 0.0f, 0.0f);
        }
#endif
    }
#if defined(DUSK_TARGET_3DS)
    // Rule "shadowpx" (switch `shadow`): a caster other than Link and Epona
    // whose shadow covers few pixels is a blob nearer than the shadow depth
    // too (its tile image would be a few pixels as well).
    if (!nativeFar && param_2 != 0 && !lodOwnCaster && shadowLod &&
        dNativeLod::shadowTooSmall(param_5, -dVar17, dNativeLod::unitPixels, shadowPixels))
    {
        nativeFar = true;
        dNativeLod::census.shadowBlobs++;
    }
    if (fadeShadow && !nativeFar && param_2 != 0 && !lodOwnCaster && -dVar17 > 1.0f && shadowLod)
    {
        const f32 pixels = 0.4f * param_5 * dNativeLod::unitPixels / -dVar17;
        const f32 share = dNativeLod::shadowBlobShare(0.0f, 1.0f, pixels, shadowPixels);
        blobShare = share > blobShare ? share : blobShare;
    }
#endif
    if (param_2 == 0) {
        dVar17 = FLT_MAX;
    }
#if defined(DUSK_TARGET_3DS)
    if (dNativeLod::drawOwnerFade != 255) {
        // Rule "fade": a fading actor's models are drawn in the translucent
        // list, after the shadow pass that replays its casters' draws; its
        // shadow is a blob that setSimple fades with it. (Its fade starts
        // past the depth or under the size where the casters other than
        // Link and Epona are blobs already, by default.)
        dNativeLod::census.fadedShadows++;
        demote(*param_4, param_5, param_6, darknessOf(dVar16));
        return 0;
    }
    if (nativeFar) {
        demote(*param_4, param_5, param_6, darknessOf(dVar16));
        return 0;
    }
#endif
    dDlst_shadowReal_c* pdVar11;
    dDlst_shadowReal_c* pdVar10 = NULL;
    dDlst_shadowReal_c* local_98 = field_0x4;
    pdVar11 = NULL;
    while (local_98 != NULL) {
        pdVar11 = local_98;
        if (dVar17 > local_98->getCameraZ()) {
            pdVar10 = local_98;
            local_98 = NULL;
        } else {
            local_98 = local_98->getZsortNext();
        }
    }
    dDlst_shadowReal_c* pdVar12;
#if defined(DUSK_TARGET_3DS)
    // There is one entry more than there are shadows: the new caster is set up
    // in it first, and only one the picture shows takes the farthest's place.
    if (mRealNum >= SHADOW_REAL_LIMIT && pdVar10 == NULL) {
        demote(*param_4, param_5, param_6, darknessOf(dVar16));
        return 0;
    }
    pdVar12 = mReal;
    while (!pdVar12->isNoUse()) {
        pdVar12++;
    }
#else
    if (mRealNum >= SHADOW_REAL_LIMIT) {
        if (pdVar10 == NULL) {
            return 0;
        }
        pdVar12 = field_0x8;
        field_0x8 = pdVar12->getZsortPre();
        field_0x8->setZsortNext(NULL);
        if (pdVar12 == pdVar10) {
            pdVar10 = NULL;
            pdVar11 = field_0x8;
        }
        pdVar12->reset();
        mRealNum--;
    } else {
        pdVar12 = mReal;
        for (int i = 0; i < 8; i++, pdVar12++) {
            if (pdVar12->isNoUse()) {
                break;
            }
        }
    }
#endif

    do {
    } while (++mNextID == 0);
#if defined(DUSK_TARGET_3DS)
    const f32 fullStrength = dVar16;
    dVar16 *= 1.0f - blobShare;
#endif
    u32 rv = pdVar12->set(mNextID, param_3, param_4, param_5, param_6, param_7, dVar17, dVar16);
    if (!rv) {
        return 0;
    }
#if defined(DUSK_PICA_GAME_DRAW)
    if (!nativeShadowOnScreen(*pdVar12)) {
        // As the original where the box of the search is out of the view.
        ++nativeShadow::stats.unseen;
        pdVar12->reset();
        return 0;
    }
#endif
#if defined(DUSK_TARGET_3DS)
    if (mRealNum >= SHADOW_REAL_LIMIT) {
        dDlst_shadowReal_c* last = field_0x8;
        const NativeShadowCaster& lost = l_nativeShadowCaster[last - mReal];
        demote(lost.pos, lost.size, lost.height, last->field_0x1 * (1.0f / 255.0f));
        field_0x8 = last->getZsortPre();
        field_0x8->setZsortNext(NULL);
        if (last == pdVar10) {
            pdVar10 = NULL;
            pdVar11 = field_0x8;
        }
        last->reset();
        mRealNum--;
    }
    if (blobShare > 0.0f) {
        // Rule "fade": the darkness the model shadow gave up, as the blob.
        demote(*param_4, param_5, param_6, darknessOf(fullStrength) * blobShare);
    }
#endif
#if defined(DUSK_TARGET_3DS)
    // Link's body, not what he holds (a caster of its own, smaller).
    l_nativeShadowCaster[pdVar12 - mReal] = {
        *param_4, param_5, param_6,
        param_5 == 800.0f && dNativeLod::drawOwner == (const void*)dComIfGp_getPlayer(0)};
    dNativeLod::census.shadowKept += !lodOwnCaster;
#endif
    mRealNum++;
    if (pdVar10 == NULL) {
        if (pdVar11 == NULL) {
            field_0x4 = pdVar12;
        } else {
            pdVar11->setZsortNext(pdVar12);
            pdVar12->setZsortPre(pdVar11);
        }
        field_0x8 = pdVar12;
    } else {
        pdVar11 = pdVar10->getZsortPre();
        if (pdVar11 == NULL) {
            field_0x4 = pdVar12;
        } else {
            pdVar11->setZsortNext(pdVar12);
            pdVar12->setZsortPre(pdVar11);
        }
        pdVar12->setZsortNext(pdVar10);
        pdVar10->setZsortPre(pdVar12);
    }
    return rv;
}

bool dDlst_shadowControl_c::addReal(u32 i_key, J3DModel* param_1) {
    if (i_key == 0) {
        return false;
    }

    for (dDlst_shadowReal_c* i = field_0x4; i != NULL; i = i->getZsortNext()) {
        if (!i->isNoUse() && i->checkKey(i_key)) {
            return i->add(param_1);
        }
    }

    return false;
}

int dDlst_shadowControl_c::setSimple(cXyz* param_0, f32 param_1, f32 param_2, cXyz* param_3,
                                     s16 param_4, f32 param_5, TGXTexObj* param_6) {
    DUSK_TICK_PROFILE(tick_profile, "draw.shadowSimple");
#if defined(DUSK_TARGET_3DS)
    if (dusk::native_effects::shadows == 0) return 0;
    if (dusk::native_effects::shadows == 1) {
        // One circle per actor per list, even for multi-model NPCs.
#if defined(DUSK_PICA_GAME_DRAW)
        auto& owners = nativeShadow::simpleOwners;
#else
        static const void* owners[128];
#endif
        auto* owner = (fopAc_ac_c*)dNativeLod::drawOwner;
        if (!owner || (owner != dComIfGp_getPlayer(0) &&
            (!fopAcM_IsActor(owner) || fopAcM_GetGroup(owner) != fopAc_NPC_e))) return 0;
        if (!param_0 || !param_3 || mSimpleNum >= 128 || param_3->y < 0.35f) return 0;
        for (unsigned i=0;i<mSimpleNum;++i) if (owners[i]==owner) return 0;
        owners[mSimpleNum]=owner;
        param_6=&mSimpleTexObj;
        if (param_5>=0.f) param_5=-0.50f;
        param_2=std::clamp(param_2,24.f,50.f);
    }
#endif
    if (param_3 == NULL || mSimpleNum >= 128) {
        return 0;
    }
#if defined(DUSK_TARGET_3DS)
    // Rule "fade": the blob of an actor drawn with an opacity is as faint.
    const unsigned fade = dNativeLod::drawOwnerFade;
    if (fade == 0) {
        return 0;
    }
#endif

    mSimple[mSimpleNum].set(param_0, param_1, param_2, param_3, param_4, param_5, param_6);
#if defined(DUSK_TARGET_3DS)
    if (fade != 255) {
        mSimple[mSimpleNum].mAlpha = u8((mSimple[mSimpleNum].mAlpha * fade + 127) / 255);
    }
#endif
    mSimpleNum++;
    return 1;
}

DUSK_GAME_DATA TGXTexObj dDlst_shadowControl_c::mSimpleTexObj;

void dDlst_shadowControl_c::setSimpleTex(ResTIMG const* i_timg) {
    mDoLib_setResTimgObj(i_timg, &mSimpleTexObj, 0, NULL);
}

int dDlst_peekZ_c::newData(s16 x, s16 y, u32* dst) {
    if (mCount >= 64 || x < 0 || x > 607 || y < 0 || y > 447) {
        return 0;
    }

    dDlst_peekZ_entry* entry = &mEntries[mCount];
    entry->x = x;
    entry->y = y;
    entry->dst = dst;
    mCount++;
    return 1;
}

void dDlst_peekZ_c::peekData() {
#if defined(DUSK_TARGET_3DS)
    // This queue drain contains only sequential reads of the same EFB: capture
    // once without retaining a cache across any game draw, copy or target swap.
    // A slot without a destination is the placeholder of a skipped exhibit
    // insect peek (d_insect.h particleDepthDst, I-LOGIC-19): it took its place
    // in the 64 slots as in the original and reads nothing (a queue of only
    // placeholders makes no readback at all; peekFramebufferDepthBatch).
    dusk::native::FramebufferDepthQuery queries[64];
    for (int i = 0; i < mCount; i++) {
        queries[i] = {static_cast<u16>(mEntries[i].x), static_cast<u16>(mEntries[i].y), mEntries[i].dst};
    }
    dusk::native::peekFramebufferDepthBatch({queries, mCount});
#else
    dDlst_peekZ_entry* entry = mEntries;

    for (int i = 0; i < mCount; i++) {
        GXPeekZ(entry->x, entry->y, entry->dst);
        entry++;
    }
#endif

    mCount = 0;
}

dDlst_list_c::dDlst_list_c() {
    mpCopy2DEnd = &mpCopy2DDrawLists[4];
    mp2DOpaTopEnd = &mp2DOpaTopDrawLists[16];
    mp2DOpaEnd = &mp2DOpaDrawLists[64];
    mp2DXluEnd = &mp2DXluDrawLists[32];

    J3DDrawBuffer** buffer = mDrawBuffers;
    for (int i = 0; i < 21; i++) {
        *buffer = NULL;
        buffer++;
    }
}

dDlst_shadowSimple_c::dDlst_shadowSimple_c() {}

static u16 const l_drawlistSize[21] = {
    0x0001, 0x0001, 0x0001, 0x0080, 0x0001, 0x0001, 0x0001, 0x0080, 0x0100, 0x0001, 0x0100,
    0x0001, 0x0020, 0x0010, 0x0010, 0x0020, 0x0020, 0x0100, 0x0001, 0x0004, 0x0004,
};

static u8 const l_nonSortId[9] = {
    dDlst_list_c::DB_OPA_LIST_SKY,
    dDlst_list_c::DB_XLU_LIST_SKY,
    dDlst_list_c::DB_LIST_P0,
    dDlst_list_c::DB_XLU_LIST_BG,
    dDlst_list_c::DB_OPA_LIST_DARK_BG,
    dDlst_list_c::DB_XLU_LIST_DARK_BG,
    dDlst_list_c::DB_OPA_LIST_DARK,
    dDlst_list_c::DB_LIST_2D_SCREEN,
    dDlst_list_c::DB_OPA_LIST_ITEM3D,
};

static const u8 l_zSortId[6] = {
    dDlst_list_c::DB_XLU_LIST,
    dDlst_list_c::DB_XLU_LIST_DARK,
    dDlst_list_c::DB_LIST_FILTER,
    dDlst_list_c::DB_XLU_LIST_ITEM3D,
    dDlst_list_c::DB_XLU_LIST_INVISIBLE,
    dDlst_list_c::DB_LIST_Z_XLU,
};

void dDlst_list_c::init() {
    J3DDrawBuffer** var_r30 = mDrawBuffers;
    const u16* var_r29 = l_drawlistSize;

    for (int i = 0; i < 21; i++) {
        *var_r30 = J3DDrawBuffer__create(*var_r29++);
        var_r30++;
    }

    const u8* var_r5 = l_nonSortId;
    for (int i = 0; i < 9; i++) {
        mDrawBuffers[*var_r5++]->setNonSort();
    }

    const u8* var_r5_2 = l_zSortId;
    for (int i = 0; i < 6; i++) {
        mDrawBuffers[*var_r5_2++]->setZSort();
    }

    setOpaList();
    setXluList();
    mpCopy2DStart = mpCopy2DDrawLists;
    mp2DOpaTopStart = mp2DOpaTopDrawLists;
    mp2DOpaStart = mp2DOpaDrawLists;
    mp2DXluStart = mp2DXluDrawLists;

    mShadowControl.init();
}

dDlst_list_c::~dDlst_list_c() {
    J3DDrawBuffer** buffer = mDrawBuffers;
    for (int i = 0; i < 21; i++) {
        J3DDrawBuffer* tmp = *buffer;
        buffer++;

        JKR_DELETE(tmp);
    }
}

void dDlst_list_c::reset() {
    IF_DUSK(dMenu_Collect3D_c::setViewPortOffsetY(-100.0f));
#if defined(DUSK_PICA_GAME_DRAW)
    dusk::pica::solidShapes.clear();
#endif
    J3DDrawBuffer** buffer = mDrawBuffers;
    for (int i = 0; i < 21; i++) {
        J3DDrawBuffer* tmp = *buffer;
        buffer++;

        tmp->frameInit();
    }

    setOpaList();
    setXluList();

    mpCopy2DStart = mpCopy2DDrawLists;
    mp2DOpaTopStart = mp2DOpaTopDrawLists;
    mp2DOpaStart = mp2DOpaDrawLists;
    mp2DXluStart = mp2DXluDrawLists;
    mShadowControl.reset();

    for (int i = 0; i < 3; i++) {
        m3DLineMatSortPacket[i].reset();
    }
}

void dDlst_list_c::entryZSortXluDrawList(J3DDrawBuffer* param_0, J3DPacket* param_1,
                                         cXyz& param_2) {
    f32 z_value = -J3DCalcZValue(j3dSys.getViewMtx(), param_2);
    u32 size = param_0->getEntryTableSize();
    f32 fsize = size;
    fsize = 9999.0f / fsize;

    u16 var_r0;
    if (fsize + 1.0f < z_value) {
        if (10000.0f - fsize > z_value) {
            var_r0 = z_value / fsize;
        } else {
            var_r0 = size - 1;
        }
    } else {
        var_r0 = 0;
    }

    var_r0 = (size - 1) - var_r0;
    param_0->entryImm(param_1, var_r0);
}


void dDlst_list_c::drawOpaDrawList(J3DDrawBuffer* pDrawBuf) {
    J3DShape::resetVcdVatCache();
    j3dSys.setDrawModeOpaTexEdge();
    pDrawBuf->draw();
}

void dDlst_list_c::drawXluDrawList(J3DDrawBuffer* pDrawBuf) {
    J3DShape::resetVcdVatCache();
    j3dSys.setDrawModeXlu();
    pDrawBuf->draw();
}

void dDlst_list_c::drawOpaListItem3d() {
    drawOpaDrawList(mDrawBuffers[DB_OPA_LIST_ITEM3D]);
}

void dDlst_list_c::drawXluListItem3d() {
    drawXluDrawList(mDrawBuffers[DB_XLU_LIST_ITEM3D]);
}

int dDlst_list_c::set(dDlst_base_c**& p_start, dDlst_base_c**& p_end, dDlst_base_c* p_newDlst) {
    if (p_start >= p_end IF_DUSK(|| !dusk::game_clock::is_sim_frame())) {
        return 0;
    }
    *p_start = p_newDlst;
    UNUSED(*p_start++);
    return 1;
}

#if DUSK_GFX_DEBUG_GROUPS
static absl::flat_hash_map<std::type_index, const char*> typeDrawNames;

static const char* getTypeDrawName(dDlst_base_c* dlst) {
    const auto& info = typeid(*dlst);
    auto& elem = typeDrawNames[info];
    if (elem) [[likely]] {
        return elem;
    }

    const auto size = snprintf(nullptr, 0, "%s::draw()", info.name());
    // Note: pointer is intentionally never freed, Tracy needs it.
    const auto buf = static_cast<char*>(malloc(size+1));
    snprintf(buf, size+1, "%s::draw()", info.name());
    elem = buf;
    return buf;
}
#endif

void dDlst_list_c::draw(dDlst_base_c** p_start, dDlst_base_c** p_end) {
    for (; p_start < p_end; p_start++) {
        dDlst_base_c* dlst = *p_start;

#if DUSK_GFX_DEBUG_GROUPS
        const auto name = getTypeDrawName(dlst);
        GXScopedDebugGroup scope(name);
#endif
        dlst->draw();
    }
}

DUSK_GAME_DATA dDlst_2DT2_c dDlst_list_c::mWipeDlst;

DUSK_GAME_DATA GXColor dDlst_list_c::mWipeColor = {0, 0, 0, 0};

DUSK_GAME_DATA u8 dDlst_list_c::mWipe;

DUSK_GAME_DATA f32 dDlst_list_c::mWipeRate;

DUSK_GAME_DATA f32 dDlst_list_c::mWipeSpeed;

void dDlst_list_c::wipeIn(f32 i_wipeSpeed, GXColor& i_wipeColor) {
    mWipe = true;
    mWipeSpeed = i_wipeSpeed;
    mWipeColor = i_wipeColor;
    mWipeRate = i_wipeSpeed >= 0.0f ? 0.0f : 1.0f;

    JKRArchive* main2d = dComIfGp_getMain2DArchive();
    ResTIMG* texture = (ResTIMG*)JKRArchive::getGlbResource('TIMG', "wipe_00.bti", main2d);

    mWipeDlst.init(texture, mDoGph_gInf_c::getMinX(), mDoGph_gInf_c::getMinY(),
                   mDoGph_gInf_c::getWidth(), mDoGph_gInf_c::getHeight(), 0, 1, 1, 2.0f, 2.436f);
}


void dDlst_list_c::wipeIn(f32 i_wipeSpeed) {
    wipeIn(-i_wipeSpeed, g_blackColor);
}

void dDlst_list_c::calcWipe() {
    if (mWipe) {
        mWipeRate += mWipeSpeed IF_DUSK(* dusk::game_clock::original_frames());
        if (mWipeRate < 0.0f) {
            mWipeRate = 0.0f;
        } else if (mWipeRate > 1.0f) {
            mWipeRate = 1.0f;
            mWipe = false;
        }
        mWipeDlst.setScaleX(mWipeRate * 2.0f);
        mWipeDlst.setScaleY(mWipeDlst.getScaleX() * 1.218f);
        dComIfGd_set2DXlu(&mWipeDlst);
    }
}

#if TARGET_PC && !defined(DUSK_TARGET_3DS)
void dDlst_list_c::refresh3DlineMats() {
    for (int i = 0; i < 3; i++) {
        for (mDoExt_3DlineMat_c* mat = m3DLineMatSortPacket[i].getFirstMat(); mat != NULL; mat = mat->field_0x4) {
            mat->refreshGeometryForPresentation();
        }
    }
}
#endif
