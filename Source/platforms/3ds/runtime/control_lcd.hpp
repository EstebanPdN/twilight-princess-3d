#pragma once
#include "control_glyph.hpp"

namespace dusk::native::control {
// The startup and recovery screens precede the companion canvas. Their lower
// framebuffer is RGB565, one column at a time, bottom to top.
inline void drawLcd(std::uint16_t* fb, Key key, int x, int y, int w, int h) {
    if (!fb || x < 0 || y < 0 || x + w > 320 || y + h > 240) return;
    for (int i = 0; i < w; ++i) {
        for (int j = 0; j < h; ++j) {
            const auto ink = pixel(key, i, j, w, h);
            if (ink & 255) {
                fb[(x + i) * 240 + 239 - y - j] = std::uint16_t(
                    ((ink >> 16) & 0xf800) | ((ink >> 13) & 0x07e0) | ((ink >> 11) & 0x001f));
            }
        }
    }
}
}  // namespace dusk::native::control
