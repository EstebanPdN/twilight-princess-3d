#pragma once
// The display copy's line layout (GXGetYScaleFactor / GXGetNumXfbLines) as
// plain arithmetic: the original GX integer quantization, including its extra
// line for scales between 1 and 2. The native build (DUSK_PICA_GAME_DRAW)
// uses these; the GX build calls GX.
#include "dolphin/types.h"
#include "dolphin/os.h"
#include <cmath>

namespace dxfb {
inline u32 lines(u32 height, u32 scale) {
    if (!height || height > 1024 || !scale || scale > 511) OSPanic(__FILE__, __LINE__, "Invalid display copy layout");
    u32 result = ((height - 1) * 256) / scale + 1;
    if (scale > 128 && scale < 256) {
        u32 odd = scale;
        while (!(odd & 1)) odd /= 2;
        if (height % odd == 0) ++result;
    }
    return result > 1024 ? 1024 : result;
}
inline u32 quantize(float scale) {
    if (!std::isfinite(scale) || scale <= 0 || scale > 256) OSPanic(__FILE__, __LINE__, "Invalid display copy scale");
    const u32 value = u32(256.f / scale) & 511;
    if (!value) OSPanic(__FILE__, __LINE__, "Invalid display copy divisor");
    return value;
}
inline u16 numLines(u16 height, f32 scale) { return static_cast<u16>(lines(height, quantize(scale))); }
inline f32 yScaleFactor(u16 efbHeight, u16 xfbHeight) {
    if (!efbHeight || !xfbHeight || xfbHeight > 1024 || efbHeight > xfbHeight || lines(efbHeight, 1) < xfbHeight)
        OSPanic(__FILE__, __LINE__, "Invalid display copy heights");
    u32 target = xfbHeight;
    float scale = float(target) / efbHeight;
    u32 actual = lines(efbHeight, quantize(scale));
    while (actual > xfbHeight) {
        if (target <= 1) OSPanic(__FILE__, __LINE__, "Invalid display copy lower bound");
        scale = float(--target) / efbHeight;
        actual = lines(efbHeight, quantize(scale));
    }
    float result = scale;
    while (actual < xfbHeight) {
        result = scale;
        if (target >= u32(efbHeight) * 256) OSPanic(__FILE__, __LINE__, "Invalid display copy upper bound");
        scale = float(++target) / efbHeight;
        actual = lines(efbHeight, quantize(scale));
    }
    return result;
}
}  // namespace dxfb
