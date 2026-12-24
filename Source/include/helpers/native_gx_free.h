#pragma once
// GX-free native builds (DUSK_PICA_GAME_DRAW): everything is drawn by the
// native PICA engine, which states its own materials, cameras and targets as
// data. A GX state call there only fed the translator.
//
// DUSK_GX_ONLY(statement): kept in the GX build (the reference of every
// pixel A/B), left out of the native one.
// DUSK_GX_PORT(gx, native): the GX build's port call, or what that call did
// for native drawing, made directly (dnport below).
//
// dnport: the side effects the GX port calls had on native drawing. Those
// calls told the native 2D port (J2DNative.cpp) the viewport, scissor,
// projection, loaded position matrix and cull mode, and told the native 3D
// camera that it may no longer be current (game_draw_api.hpp
// notifyCameraChange). Nothing else of them reached a native draw.
#include "dolphin/types.h"

#if defined(DUSK_PICA_GAME_DRAW)
#include "JSystem/J2DGraph/J2DNative.h"
#include "../../platforms/3ds/native/game_draw_api.hpp"

#define DUSK_GX_ONLY(statement)
#define DUSK_GX_PORT(gx, native) native

namespace dnport {
inline void viewport(f32 x, f32 y, f32 width, f32 height) {
    dusk::pica::game::notifyCameraChange();
    j2dnative::setViewport(x, y, width, height);
}
inline void scissor(u32 x, u32 y, u32 width, u32 height) {
    dusk::pica::game::notifyCameraChange();
    j2dnative::setScissor(f32(x), f32(y), f32(width), f32(height));
}
inline void projection(const f32 (*matrix)[4]) {
    dusk::pica::game::notifyCameraChange();
    j2dnative::setProjection(matrix);
}
// GXLoadPosMtxImm(matrix, GX_PNMTX0).
inline void position(const f32 (*matrix)[4]) { j2dnative::setPosition(matrix); }
inline void cull(u8 mode) { j2dnative::noteCull(mode); }
// GXGetScissor.
inline void getScissor(u32* x, u32* y, u32* width, u32* height) {
    f32 s[4];
    j2dnative::getScissor(s);
    *x = u32(s[0]);
    *y = u32(s[1]);
    *width = u32(s[2]);
    *height = u32(s[3]);
}
}  // namespace dnport
#else
#define DUSK_GX_ONLY(statement) statement
#define DUSK_GX_PORT(gx, native) gx
#endif
