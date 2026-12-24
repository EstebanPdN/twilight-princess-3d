#ifndef D_OVLP_FADE_NATIVE_H
#define D_OVLP_FADE_NATIVE_H
// The scene-change overlays (dOvlpFd2_dlst_c, dOvlpFd3_dlst_c) and their
// frame snapshot (dDlst_snapShot_c) drawn by the native PICA engine
// (DUSK_PICA_GAME_DRAW builds). Both overlays draw the same two quads: the
// whole screen black, then the snapshot of the last scene on a quad turned by
// the overlay's matrix under a 60-degree perspective.
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J2DGraph/J2DNativeLook.h"
#include "helpers/native_gx_free.h"
#include "helpers/native_texobj.h"
#include "m_Do/m_Do_graphic.h"
#include "m_Do/m_Do_mtx.h"
#include "../../platforms/3ds/native/game_draw_api.hpp"

namespace dovlpnative {
// GXCopyTex of the whole EFB into the half-size frame buffer image (box
// filtered on the GameCube; the native snapshot samples the nearest texel).
inline void snapshot(bool immediate=false) {
    const ResTIMG* timg = mDoGph_gInf_c::getFrameBufferTimg();
    dusk::pica::game::SnapshotCopy copy;
    copy.left = 0.0f;
    copy.top = 0.0f;
    copy.sourceWidth = FB_WIDTH;
    copy.sourceHeight = FB_HEIGHT;
    copy.canvasWidth = FB_WIDTH;
    copy.canvasHeight = FB_HEIGHT;
    copy.width = FB_WIDTH / 2;
    copy.height = FB_HEIGHT / 2;
    copy.firstRow = 0;
    copy.imageWidth = timg->width;
    copy.imageHeight = timg->height;
    dusk::pica::game::takeSnapshot(timg, copy, immediate);
}

// The overlay's two quads; `turn` is the overlay's position matrix (mMtx).
inline void draw(const f32 (*turn)[4]) {
    dnport::viewport(0.0f, 0.0f, FB_WIDTH, FB_HEIGHT);
    dnport::scissor(0, 0, FB_WIDTH, FB_HEIGHT);
    {
        // Black, alpha 0, written as is (no blend, no depth, alpha always,
        // no fog, no culling), under the projection already set.
        j2dnative::Look look;
        look.channel(false, false);
        look.stages(1);
        look.order(0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
        look.colorIn(0, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO);
        look.alphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        look.add(0);
        look.zmode(false, GX_ALWAYS, false);
        look.blend(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        look.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
        look.cull(GX_CULL_NONE);
        j2dnative::Mesh<4> mesh;
        mesh.pos(s16(mDoGph_gInf_c::getMinX()), s16(mDoGph_gInf_c::getMinY()));
        mesh.pos(s16(mDoGph_gInf_c::getMaxX()), s16(mDoGph_gInf_c::getMinY()));
        mesh.pos(s16(mDoGph_gInf_c::getMaxX()), s16(mDoGph_gInf_c::getMaxY()));
        mesh.pos(s16(mDoGph_gInf_c::getMinX()), s16(mDoGph_gInf_c::getMaxY()));
        mesh.draw(look, g_mDoMtx_identity, j2dnative::Primitive::quads);
    }

    Mtx44 m;
#if TARGET_PC
    C_MTXPerspective(m, 60.0f, 1.3571428f, 100.0f, 100000.0f);
#else
    C_MTXPerspective(m, 60.0f, mDoGph_gInf_c::getWidthF() / mDoGph_gInf_c::getHeightF(), 100.0f, 100000.0f);
#endif
    dnport::projection(m);
    dtexobj::init(mDoGph_gInf_c::getFrameBufferTexObj(), mDoGph_gInf_c::getFrameBufferTex(), FB_WIDTH / 2,
                  FB_HEIGHT / 2, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    dtexobj::initLOD(mDoGph_gInf_c::getFrameBufferTexObj(), GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE,
                     GX_FALSE, GX_ANISO_1);
    {
        // The snapshot times the white material colour; alpha 0; written as is.
        j2dnative::Look look;
        const GXColor white = {255, 255, 255, 255};
        look.channel(false, false, white);
        look.texgens(1);
        look.map(0, mDoGph_gInf_c::getFrameBufferTimg());
        look.program.maps[0].wrapS = GX_CLAMP;
        look.program.maps[0].wrapT = GX_CLAMP;
        look.program.maps[0].minFilter = GX_LINEAR;
        look.program.maps[0].magFilter = GX_LINEAR;
        look.stages(1);
        look.order(0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
        look.colorIn(0, GX_CC_ZERO, GX_CC_RASC, GX_CC_TEXC, GX_CC_ZERO);
        look.alphaIn(0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
        look.add(0);
        look.zmode(false, GX_ALWAYS, false);
        look.blend(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
        look.alphaCompare(GX_ALWAYS, 0, GX_AOP_OR, GX_ALWAYS, 0);
        look.cull(GX_CULL_NONE);
        const s16 w = mDoGph_gInf_c::getWidth() / 2, h = mDoGph_gInf_c::getHeight() / 2;
        j2dnative::Mesh<4> mesh;
        mesh.pos(s16(-mDoGph_gInf_c::getWidth() / 2), h);
        mesh.st(0.0f, 0.0f);
        mesh.pos(w, h);
        mesh.st(1.0f, 0.0f);
        mesh.pos(w, s16(-mDoGph_gInf_c::getHeight() / 2));
        mesh.st(1.0f, 1.0f);
        mesh.pos(s16(-mDoGph_gInf_c::getWidth() / 2), s16(-mDoGph_gInf_c::getHeight() / 2));
        mesh.st(0.0f, 1.0f);
        mesh.draw(look, turn, j2dnative::Primitive::quads);
    }
}
}  // namespace dovlpnative
#endif
#endif
