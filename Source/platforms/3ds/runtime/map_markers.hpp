#pragma once
#include <algorithm>

namespace dusk::native {
// Dusklight hq_minimap.cpp, sampled directly in the two software map painters.
// Coordinates are twice the distance from the 64x64 texel centre. Return the
// palette level (I8 intensity / 17), not a colour: palettes change per room.
constexpr int mapMarkerLevel(int pattern, int x, int y) {
    const int dx = x < 32 ? 63 - 2*x : 2*x - 63;
    const int dy = 2*y - 63;
    const int r2 = dx*dx + dy*dy;
    switch (pattern) {
    case 2: { // entrance: diamond and square, outlined at one sixth of the side
        const int ay = dy < 0 ? -dy : dy;
        const float edge = std::min(float(dx + ay), std::max(dx, ay) * 1.41421356f) * 3;
        return edge > 192 ? 0 : edge > 128 ? 2 : 3;
    }
    case 3: // concentric rings, radii 1/6, 2/6 and 4/6
        if (r2 >= 4096) return 0;
        return 9*r2 < 1024 || (9*r2 >= 4096 && 9*r2 < 16384) ? 1 : 2;
    case 4: return r2 >= 4096 ? 0 : r2 < 2304 ? 2 : 1;
    case 5: // triangle in a circle
        if (dy < 80.f/3 && 1.73205081f*dx - dy < 160.f/3) return 2;
        return r2 >= 4096 ? 0 : 9*r2 < 25600 ? 3 : 2;
    case 6: return r2 < 4096 ? 1 : 0;
    default: return 0; // square and treasure chest keep the disc textures
    }
}
}
