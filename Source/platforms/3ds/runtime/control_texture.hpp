#pragma once
#include "control_glyph.hpp"
#include "JSystem/JUtility/JUTTexture.h"

namespace dusk::native::control {
// One immutable BTI per image, never a mutable scratch texture: retained J2D
// pictures and both eyes can keep the image address past the current draw.
struct alignas(32) Icon {
    ResTIMG header{};
    BE(u16) texels[24*24]{};

    constexpr Icon(Key key, int w = 24, int h = 24) {
        header.format = GX_TF_RGB5A3;
        header.alphaEnabled = 2;
        header.width = header.height = 24;
        header.minFilter = header.magFilter = GX_LINEAR;
        header.mipmapCount = 1;
        header.imageOffset = sizeof(ResTIMG);
        for (int y = 0; y < 24; ++y) {
            for (int x = 0; x < 24; ++x) {
                // Layout X/Y are tall/wide; keep the cap round without moving
                // the pane, its pivot, the associated sparkle or the hitbox.
                const int u = x - (w < 24 ? (24-w)/2 : 0);
                const int v = y - (h < 24 ? (24-h)/2 : 0);
                const auto c = w < 24 || h < 24 ? pixel(key, u*24/w, v*24/h, 24, 24) : pixel(key, u, v, w, h);
                // Big-endian opaque RGB555 or transparent black, in GX 4x4 tiles.
                const int at = ((y/4)*6 + x/4)*16 + (y%4)*4 + x%4;
                texels[at] = c ? 0x8000 | ((c >> 17) & 0x7c00) | ((c >> 14) & 0x3e0) | ((c >> 11) & 31) : 0;
            }
        }
    }
};
static_assert(sizeof(Icon) == 32 + 24*24*2);

inline constexpr Icon icons[] = {
    Key::None, Key::A, Key::B, Key::X, Key::Y, Key::L, Key::R, Key::ZL, Key::ZR, Key::Start,
    Key::Pad, Key::Stick, Key::CStick, Key::Up, Key::Right, Key::Down, Key::Left,
    Key::Horizontal, Key::Items, Key::StickTilt,
    {Key::Pad, 48, 48}, // top left quarter, mirrored by the four HUD/map panes
    {Key::X, 24, 16}, {Key::Y, 16, 24},
};
inline const ResTIMG* texture(Key key) { return &icons[unsigned(key)].header; }
inline const ResTIMG* layoutTexture(Key key) {
    constexpr unsigned extra = unsigned(Key::StickTilt) + 1;
    if (key == Key::Pad) return &icons[extra].header;
    if (key == Key::X) return &icons[extra+1].header;
    if (key == Key::Y) return &icons[extra+2].header;
    return texture(key);
}

inline bool isIcon(const ResTIMG* image) {
    const auto offset = reinterpret_cast<std::uintptr_t>(image) - reinterpret_cast<std::uintptr_t>(icons);
    return offset < sizeof icons && offset % sizeof(Icon) == 0;
}
} // namespace dusk::native::control
