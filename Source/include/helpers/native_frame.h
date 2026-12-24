#pragma once
// The picture's life in the native build (DUSK_PICA_GAME_DRAW), as JFW and
// JUT ask for it: clear the scene before drawing, hand the finished picture
// to the display (its clear for the next one), and the draw-done callback
// JUT's frame buffer bookkeeping runs on. On the GameCube these were the
// EFB clear quad, GXCopyDisp and GXDrawDone; here the platform's main
// framebuffer is the picture and Citro3D presents it at the frame's end.
#include "dolphin/types.h"
#include "dolphin/gx/GXStruct.h"

#if defined(DUSK_PICA_GAME_DRAW)
#include "dolphin/os.h"
#include <cstdint>

namespace dusk::native {
bool clearFramebufferForRender(std::uint32_t color, std::uint32_t depth);  // runtime/gx_framebuffer.hpp
bool deferMainFramebufferClear(std::uint32_t color, std::uint32_t depth);
}

namespace dnframe {
inline u32 rgba(GXColor c) { return (u32(c.r) << 24) | (u32(c.g) << 16) | (u32(c.b) << 8) | c.a; }
// The original EFB clear quad (JFWDisplay::clearEfb): colour and far depth
// (PICA's reversed depth: 0). The platform draws everything queued first.
inline void clear(GXColor color) {
    if (!dusk::native::clearFramebufferForRender(rgba(color), 0))
        OSPanic(__FILE__, __LINE__, "Native frame clear failed");
}
// GXCopyDisp(xfb, GX_TRUE) after GXSetCopyClear(color, z): the picture goes
// to the display at the frame's end; the next one starts cleared to these
// (PICA's reversed depth).
inline void present(GXColor clearColor, u32 clearZ) {
    if (!dusk::native::deferMainFramebufferClear(rgba(clearColor), 0xffffff - (clearZ & 0xffffff)))
        OSPanic(__FILE__, __LINE__, "Native frame presentation failed");
}
// GXSetDrawDoneCallback / GXDrawDone / GXSetDrawDone: Citro3D's queue keeps
// the GPU in order and every CPU read of GPU memory waits for itself, so a
// draw done is the callback, made at once (as the translator made it).
using DrawDoneCallback = void (*)();
inline DrawDoneCallback& drawDoneCallback() {
    static DrawDoneCallback callback = nullptr;
    return callback;
}
inline DrawDoneCallback setDrawDoneCallback(DrawDoneCallback callback) {
    DrawDoneCallback previous = drawDoneCallback();
    drawDoneCallback() = callback;
    return previous;
}
inline void drawDone() {
    if (DrawDoneCallback callback = drawDoneCallback()) callback();
}
}  // namespace dnframe
#endif
