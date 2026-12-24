#include "JSystem/JSystem.h" // IWYU pragma: keep

#include "JSystem/J2DGraph/J2DGrafContext.h"
#include <gx.h>
#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J2DGraph/J2DNative.h"
#include <cmath>
#include "../../../../platforms/3ds/native/game_draw_api.hpp"
#endif

#if !defined(DUSK_TARGET_3DS)
#include <tracy/Tracy.hpp>
#endif

J2DGrafContext::J2DGrafContext(f32 x, f32 y, f32 width, f32 height)
    : mBounds(x, y, x + width, y + height), mScissorBounds(x, y, x + width, y + height) {
    if (x < 0.0f || y < 0.0f) {
        OS_REPORT("J2DWarning::ViewPort-Bounds \"Avoid using negative values for left or top.\"\n");
    }
    JUtility::TColor color(-1);
    setColor(color);
    setLineWidth(6);
}

void J2DGrafContext::setPort() {
    setScissor();
    setup2D();

    JGeometry::TBox2<float> bounds(mBounds);

    if (bounds.i.x < 0.0f) {
        bounds.i.x = 0.0f;
    }
    if (bounds.i.y < 0.0f) {
        bounds.i.y = 0.0f;
    }
#if defined(DUSK_PICA_GAME_DRAW)
    // The native 2D port (J2DNative.h); the 3D camera is published again.
    dusk::pica::game::notifyCameraChange();
    j2dnative::setViewport(bounds.i.x, bounds.i.y, bounds.getWidth(), bounds.getHeight());
#else
    GXSetViewport(bounds.i.x, bounds.i.y, bounds.getWidth(), bounds.getHeight(), 0.0f, 1.0f);
#endif
}

void J2DGrafContext::setup2D() {
#if defined(DUSK_PICA_GAME_DRAW)
    // Native 2D: what its draws read of this setup (the position matrix and
    // the culling); every other register here only served GX draws.
    j2dnative::setPosition(mPosMtx);
    j2dnative::noteCull(GX_CULL_NONE);
#else
    GXSetNumIndStages(0);
    for (int i = 0; i < GX_MAX_TEVSTAGE; i++) {
        GXSetTevDirect((GXTevStageID)i);
    }
    GXSetZCompLoc(GX_FALSE);
    GXSetAlphaCompare(GX_GREATER, 0, GX_AOP_OR, GX_GREATER, 0);
    GXSetZMode(GX_FALSE, GX_LEQUAL, GX_FALSE);
    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    GXSetNumChans(1);
    GXSetNumTevStages(1);
    GXSetNumTexGens(0);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD_NULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GXSetCullMode(GX_CULL_NONE);
    GXLoadPosMtxImm(mPosMtx, 0);
    Mtx mtx;
    MTXIdentity(mtx);
    GXLoadTexMtxImm(mtx, GX_IDENTITY, GX_MTX3x4);
    GXSetChanCtrl(GX_COLOR0A0, GX_FALSE, GX_SRC_REG, GX_SRC_VTX, GX_LIGHT_NULL, GX_DF_NONE,
                  GX_AF_NONE);
    GXSetChanCtrl(GX_COLOR1A1, GX_FALSE, GX_SRC_REG, GX_SRC_REG, GX_LIGHT_NULL, GX_DF_NONE,
                  GX_AF_NONE);
    GXSetCurrentMtx(0);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_RGBA4, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_CLR_RGBA, GX_RGBX8, 0xf);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX1, GX_CLR_RGBA, GX_RGBX8, 0xf);
    GXSetLineWidth(mLineWidth, GX_TO_ZERO);
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_NONE);
#endif
}

void J2DGrafContext::setScissor() {
    JGeometry::TBox2<f32> bounds(0, 0, 1024, 1024);
    JGeometry::TBox2<f32> curBounds(mScissorBounds);
    mScissorBounds.intersect(bounds);
    curBounds.absolute();
    if (curBounds.intersect(bounds)) {
        curBounds.i.x = (u32)curBounds.i.x;
        curBounds.i.y = (u32)curBounds.i.y;
        curBounds.f.x = ceil(curBounds.f.x);
        curBounds.f.y = ceil(curBounds.f.y);
#if defined(DUSK_PICA_GAME_DRAW)
        dusk::pica::game::notifyCameraChange();
        j2dnative::setScissor(curBounds.i.x, curBounds.i.y, curBounds.getWidth(), curBounds.getHeight());
#else
        GXSetScissor(curBounds.i.x, curBounds.i.y, curBounds.getWidth(), curBounds.getHeight());
#endif
    } else {
#if defined(DUSK_PICA_GAME_DRAW)
        dusk::pica::game::notifyCameraChange();
        j2dnative::setScissor(0, 0, 0, 0);
#else
        GXSetScissor(0, 0, 0, 0);
#endif
    }
}

void J2DGrafContext::scissor(JGeometry::TBox2<f32> const& bounds) {
    mScissorBounds = bounds;
}

void J2DGrafContext::place(JGeometry::TBox2<f32> const& bounds) {
    if (bounds.i.x < 0.0f || bounds.i.y < 0.0f) {
        if (mBounds.i.x >= 0.0f && mBounds.i.y >= 0.0f) {
            OS_REPORT("J2DWarning::ViewPort-Bounds \"Avoid using negative values for left or top.\"\n");
        }
    }
    mBounds = bounds;
    mScissorBounds = bounds;
}

void J2DGrafContext::setColor(JUtility::TColor colorTL, JUtility::TColor colorTR,
                              JUtility::TColor colorBR, JUtility::TColor colorBL) {
    mColorTL = colorTL;
    mColorTR = colorTR;
    mColorBR = colorBR;
    mColorBL = colorBL;
    field_0xb0.mType = GX_BM_BLEND;
    field_0xb0.mSrcFactor = GX_BL_SRCALPHA;
    field_0xb0.mDstFactor = GX_BL_INVSRCALPHA;
    mLinePart.mType = GX_BM_BLEND;
    mLinePart.mSrcFactor = GX_BL_SRCALPHA;
    mLinePart.mDstFactor = GX_BL_INVSRCALPHA;
    mBoxPart.mType = GX_BM_BLEND;
    mBoxPart.mSrcFactor = GX_BL_SRCALPHA;
    mBoxPart.mDstFactor = GX_BL_INVSRCALPHA;
    if ((mColorTL & 0xFF) != 0xFF) {
        return;
    }
    field_0xb0.mType = GX_BM_NONE;
    field_0xb0.mSrcFactor = GX_BL_ONE;
    field_0xb0.mDstFactor = GX_BL_ZERO;
    if ((mColorBR & 0xFF) != 0xFF) {
        return;
    }
    mLinePart.mType = GX_BM_NONE;
    mLinePart.mSrcFactor = GX_BL_ONE;
    mLinePart.mDstFactor = GX_BL_ZERO;
    if ((mColorTR & 0xFF) != 0xFF) {
        return;
    }
    if ((mColorBL & 0xFF) != 0xFF) {
        return;
    }
    mBoxPart.mType = GX_BM_NONE;
    mBoxPart.mSrcFactor = GX_BL_ONE;
    mBoxPart.mDstFactor = GX_BL_ZERO;
}

void J2DGrafContext::setLineWidth(u8 lineWidth) {
    mLineWidth = lineWidth;
#if !defined(DUSK_PICA_GAME_DRAW)
    GXSetLineWidth(mLineWidth, GX_TO_ZERO);
#endif
}

#if defined(DUSK_PICA_GAME_DRAW)
// The context's fills and lines as native 2D draws (vertex colours, the
// part's blend, the context's position matrix).
template <class Part>
static void nativeContextDraw(const Part& part, const f32 (*position)[4], const j2dnative::Corner* corners,
                              u32 count, j2dnative::Primitive primitive) {
    j2dnative::Program program;
    j2dnative::fromFill(program, part.mType, part.mSrcFactor, part.mDstFactor, GX_LO_SET);
    j2dnative::draw(program, position, corners, count, primitive);
}

// GX lines as thin quads: width in sixths of a source pixel (GXSetLineWidth),
// across the line in the context's units (the source pixels of the 2D port).
template <typename Part>
static void nativeContextLines(const Part& part, const f32 (*position)[4], const j2dnative::Corner* points,
                               u32 count, bool strip, u8 lineWidth) {
    j2dnative::Corner quads[4 * 4];
    u32 used = 0;
    const f32 half = f32(lineWidth) / 12.0f;
    for (u32 i = 0; i + 1 < count; i += strip ? 1 : 2) {
        const j2dnative::Corner& a = points[i];
        const j2dnative::Corner& b = points[i + 1];
        f32 dx = b.x - a.x, dy = b.y - a.y;
        const f32 length = std::sqrt(dx * dx + dy * dy);
        if (!(length > 0.0f)) {
            continue;
        }
        const f32 nx = -dy / length * half, ny = dx / length * half;
        quads[used++] = {a.x + nx, a.y + ny, a.z, a.color, 0, 0};
        quads[used++] = {b.x + nx, b.y + ny, b.z, b.color, 0, 0};
        quads[used++] = {b.x - nx, b.y - ny, b.z, b.color, 0, 0};
        quads[used++] = {a.x - nx, a.y - ny, a.z, a.color, 0, 0};
        if (used == sizeof(quads) / sizeof(quads[0])) {
            nativeContextDraw(part, position, quads, used, j2dnative::Primitive::quads);
            used = 0;
        }
    }
    if (used != 0) {
        nativeContextDraw(part, position, quads, used, j2dnative::Primitive::quads);
    }
}
#endif

void J2DGrafContext::fillBox(JGeometry::TBox2<f32> const& box) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        const j2dnative::Corner corners[4] = {
            {box.i.x, box.i.y, 0, u32(mColorTL), 0, 0},
            {box.f.x, box.i.y, 0, u32(mColorTR), 0, 0},
            {box.f.x, box.f.y, 0, u32(mColorBL), 0, 0},
            {box.i.x, box.f.y, 0, u32(mColorBR), 0, 0},
        };
        nativeContextDraw(mBoxPart, mPosMtx, corners, 4, j2dnative::Primitive::quads);
    }
#else
    GXSetBlendMode((GXBlendMode)mBoxPart.mType, (GXBlendFactor)mBoxPart.mSrcFactor,
                   (GXBlendFactor)mBoxPart.mDstFactor, GX_LO_SET);
    GXLoadPosMtxImm(mPosMtx, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(box.i.x, box.i.y, 0);
    GXColor1u32(mColorTL);
    GXPosition3f32(box.f.x, box.i.y, 0);
    GXColor1u32(mColorTR);
    GXPosition3f32(box.f.x, box.f.y, 0);
    GXColor1u32(mColorBL);
    GXPosition3f32(box.i.x, box.f.y, 0);
    GXColor1u32(mColorBR);
    GXEnd();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_RGBA4, 0);
#endif
}

void J2DGrafContext::drawFrame(JGeometry::TBox2<f32> const& box) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        const j2dnative::Corner corners[5] = {
            {box.i.x, box.i.y, 0, u32(mColorTL), 0, 0},
            {box.f.x, box.i.y, 0, u32(mColorTR), 0, 0},
            {box.f.x, box.f.y, 0, u32(mColorBL), 0, 0},
            {box.i.x, box.f.y, 0, u32(mColorBR), 0, 0},
            {box.i.x, box.i.y, 0, u32(mColorTL), 0, 0},
        };
        nativeContextLines(mBoxPart, mPosMtx, corners, 5, true, mLineWidth);
    }
#else
    GXSetBlendMode((GXBlendMode)mBoxPart.mType, (GXBlendFactor)mBoxPart.mSrcFactor,
                   (GXBlendFactor)mBoxPart.mDstFactor, GX_LO_SET);
    GXLoadPosMtxImm(mPosMtx, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXBegin(GX_LINESTRIP, GX_VTXFMT0, 5);
    GXPosition3f32(box.i.x, box.i.y, 0);
    GXColor1u32(mColorTL);
    GXPosition3f32(box.f.x, box.i.y, 0);
    GXColor1u32(mColorTR);
    GXPosition3f32(box.f.x, box.f.y, 0);
    GXColor1u32(mColorBL);
    GXPosition3f32(box.i.x, box.f.y, 0);
    GXColor1u32(mColorBR);
    GXPosition3f32(box.i.x, box.i.y, 0);
    GXColor1u32(mColorTL);
    GXEnd();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_RGBA4, 0);
#endif
}

void J2DGrafContext::line(JGeometry::TVec2<f32> start, JGeometry::TVec2<f32> end) {
#if !defined(DUSK_TARGET_3DS)
    ZoneScoped;
#endif
#if defined(DUSK_PICA_GAME_DRAW)
    {
        const j2dnative::Corner corners[2] = {
            {start.x, start.y, 0, u32(mColorTL), 0, 0},
            {end.x, end.y, 0, u32(mColorBR), 0, 0},
        };
        nativeContextLines(mLinePart, mPosMtx, corners, 2, false, mLineWidth);
    }
#else
    GXSetBlendMode((GXBlendMode)mLinePart.mType, (GXBlendFactor)mLinePart.mSrcFactor,
                   (GXBlendFactor)mLinePart.mDstFactor, GX_LO_SET);
    GXLoadPosMtxImm(mPosMtx, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_F32, 0);
    GXBegin(GX_LINES, GX_VTXFMT0, 2);
    GXPosition3f32(start.x, start.y, 0);
    GXColor1u32(mColorTL);
    GXPosition3f32(end.x, end.y, 0);
    GXColor1u32(mColorBR);
    GXEnd();
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_CLR_RGBA, GX_RGBA4, 0);
#endif
}

void J2DGrafContext::lineTo(JGeometry::TVec2<f32> pos) {
    this->line(mPrevPos, pos);
    mPrevPos = pos;
}
