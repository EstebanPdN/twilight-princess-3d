#pragma once
// Stereoscopic 3D: the arithmetic of the left eye (runtime/stereo.hpp). This
// header is portable; host test: Tools/3ds/test_stereo.py.
//
// One 800-line render target holds both eyes. The PICA lays a frame buffer
// out from its last window row up, and libctru keeps the right LCD buffer of
// a 3D picture right after the left one in memory, so the one 800-line display
// transfer to the left buffer gives window rows 400-799 to the left eye and
// rows 0-399 to the right eye. Rows 0-399 are today's picture, in the memory
// of today's main target (the second half of the pair). Every draw on the
// pair is sent twice: as today, and with the viewport and scissor 400 rows up
// and the left eye's projection.
//
// PICA y is the LCD's horizontal axis, mirrored (gx_pica_math.cpp
// picaProjection writes GX's -x there): y grows to the left. The left eye sees
// a point further left the farther away it is:
//     y_left = y + T * (w - D)      (clip space; w is the view depth)
// T is the separation of the eyes at infinity in NDC (one NDC is 200 of the
// 400 pixels), D the depth that stays at the screen: a point at D is drawn in
// the same place for both eyes, farther points go into the screen and nearer
// ones come out of it. An orthographic draw (2D, the HUD) keeps w = 1 and is
// not changed: it stays at the screen.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

namespace dusk::native::stereo {
constexpr unsigned eyeRows = 400;       // window rows of one eye (the LCD's 400 columns)
constexpr unsigned targetColumns = 240; // the PICA width of the top target
constexpr float pixelsPerNdc = 200.f;

// Clamp linear samples to the last texel centre of each eye at the internal
// seam. The outer edges already use GPU_CLAMP_TO_EDGE. Each tap is affine
// between knots, so a strip per interval reproduces the original UVs exactly
// everywhere except the region that would fetch from the neighbouring eye.
struct BloomHalf {
    float edge, knots[5];
    unsigned count = 2;
    bool upper;
    BloomHalf(bool top, unsigned rows, const float (&offset)[3]) : upper(top) {
        edge = .5f + (top ? .5f : -.5f) / rows;
        knots[0] = top ? .5f : 0.f;
        knots[1] = knots[0] + .5f;
        for (float tap : offset) {
            const float t = edge - tap;
            unsigned i = 0;
            while (i < count && knots[i] < t) ++i;
            if (!i || i == count || knots[i] == t) continue;
            for (unsigned j = count; j > i; --j) knots[j] = knots[j-1];
            knots[i] = t;
            ++count;
        }
    }
    float sample(float t) const {
        return (upper ? t < edge : t > edge) ? edge : t;
    }
};

// A prepared Link draw holds only the state preceding its indexed draw.
// A single right-eye draw is contiguous up to the first left-eye command.
// Reject split runs or a changed buffer instead of caching an interleaved
// pair. The live command buffer always keeps both eyes.
struct CapturePrefix {
    unsigned end{};
    bool invalid{};
    void beforeLeft(bool sameBuffer, unsigned start, unsigned offset) {
        if (!sameBuffer || end || offset <= start) invalid = true;
        end = offset;
    }
    unsigned finish(unsigned offset) const {
        return invalid || end > offset ? 0 : end ? end : offset;
    }
};
constexpr unsigned secondEyeWords = 256;

struct Row {
    float x{}, y{}, z{}, w{};
};
// A float32 uniform row as the PICA takes it: w, z, y, x (Citro3D's C3D_FVec).
inline Row rowFromWords(const std::uint32_t* words) {
    Row r;
    std::memcpy(&r.w, words + 0, 4);
    std::memcpy(&r.z, words + 1, 4);
    std::memcpy(&r.y, words + 2, 4);
    std::memcpy(&r.x, words + 3, 4);
    return r;
}
inline void rowToWords(const Row& r, std::uint32_t* words) {
    std::memcpy(words + 0, &r.w, 4);
    std::memcpy(words + 1, &r.z, 4);
    std::memcpy(words + 2, &r.y, 4);
    std::memcpy(words + 3, &r.x, 4);
}
inline float dot(const Row& r, const float (&v)[4]) { return r.x * v[0] + r.y * v[1] + r.z * v[2] + r.w * v[3]; }
// A projection that divides by depth: its w row is not (0, 0, 0, 1).
inline bool perspective(const Row& w) { return w.x != 0.f || w.y != 0.f || w.z != 0.f || w.w != 1.f; }
// The left eye's y row of a projection the program applies to positions
// whose w is 1 (view space, the rigid programs): y + T*w_row - T*D*(0,0,0,1).
inline Row leftRow(const Row& y, const Row& w, float t, float d) {
    return {y.x + t * w.x, y.y + t * w.y, y.z + t * w.z, y.w + t * w.w - t * d};
}
// The same when the program's input is already in clip space, made by a GX
// perspective P (the CPU route of gx_command_draw.cpp draws with identity
// rows on the colour program): z is a*z_view + b and w is -z_view, so the 1
// of the formula above is (z + a*w)/b, with a = P[2][2] and b = P[2][3].
inline Row leftClipRow(const Row& y, const Row& z, const Row& w, float t, float d, float a, float b) {
    const float k = t * d / b;
    return {y.x + t * w.x - k * (z.x + a * w.x), y.y + t * w.y - k * (z.y + a * w.y),
            y.z + t * w.z - k * (z.z + a * w.z), y.w + t * w.w - k * (z.w + a * w.w)};
}
// A GX perspective in a clip projection (row major, picaProjection's layout):
// w row (0, 0, -1, 0) and z row (0, 0, a, b) with b not 0.
inline bool clipPerspective(const float* p, float& a, float& b) {
    if (p[12] != 0.f || p[13] != 0.f || p[14] != -1.f || p[15] != 0.f || p[8] != 0.f || p[9] != 0.f) return false;
    a = p[10];
    b = p[11];
    return b > 1e-6f || b < -1e-6f;
}
// GPUREG_VIEWPORT_XY of the left eye, and whether the field (signed, 10
// bits from bit 16) holds it.
inline std::uint32_t leftViewport(std::uint32_t xy) { return xy + (eyeRows << 16); }
inline bool viewportFits(std::uint32_t xy) {
    const std::int32_t y = std::int32_t(xy << 6) >> 22;
    return y >= 0 && y + std::int32_t(eyeRows) <= 511;
}
// GPUREG_SCISSORTEST_MODE, _POS and _DIM of the left eye. A draw without a
// scissor gets the left eye's half (a draw with one keeps it, 400 rows up).
inline void leftScissor(const std::uint32_t* natural, std::uint32_t* left) {
    if ((natural[0] & 3u) == 0) {
        left[0] = 3u;
        left[1] = eyeRows << 16;
        left[2] = ((2 * eyeRows - 1) << 16) | (targetColumns - 1);
        return;
    }
    left[0] = natural[0];
    left[1] = natural[1] + (eyeRows << 16);
    left[2] = natural[2] + (eyeRows << 16);
}

// Settings (SD file stereo.txt, words "key=value"): `pixels` the separation
// at infinity with the slider at the top; `screen` the share of the camera's
// distance to what it looks at that stays at the screen (Link a little
// behind it, the world going into the screen); `pop` how far the nearest thing
// on the screen may come out of it, in the same pixels.
// Old emulator files contain slider=1. Never let a file select the eye count.
struct Settings {
    float pixels{10.f};
    float screen{0.6f};
    float pop{3.f};
    float nearest{80.f}, farthest{1200.f};
};
inline void parseSettings(const char* text, Settings& s) {
    for (const char* p = text; p && *p;) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ',') ++p;
        const char* key = p;
        while (*p && *p != '=' && *p != ' ' && *p != '\n') ++p;
        if (*p != '=') {
            while (*p && *p != '\n') ++p;
            continue;
        }
        const std::size_t length = std::size_t(p - key);
        ++p;
        char* end{};
        const double value = std::strtod(p, &end);
        if (end == p) continue;
        p = end;
        auto is = [&](const char* name) { return std::strlen(name) == length && !std::memcmp(key, name, length); };
        if (is("pixels") && value >= 0 && value <= 40) s.pixels = float(value);
        else if (is("screen") && value > 0 && value <= 4) s.screen = float(value);
        else if (is("pop") && value >= 0 && value <= 40) s.pop = float(value);
    }
}
inline bool wantsStereo(float slider, const Settings& settings, bool linked, bool guard, bool reduced) {
    return slider > 0.f && settings.pixels > 0.f && linked && guard && !reduced;
}
// During a demo the look-at point can be many times farther away
// than a foreground face. Track on-screen head anchors in homogeneous
// coordinates, ignoring the letterbox, actors behind the camera and
// uninitialized matrices. No perspective divide is needed.
struct CloseSubjects {
    float nearest{};
    void include(float x, float y, float w, float nearPlane) {
        if (!(nearPlane > 0.f && w > nearPlane && w < 100000.f &&
              x >= -w && x <= w && y >= -0.8f*w && y <= 0.8f*w)) return;
        if (nearest == 0.f || w < nearest) nearest = w;
    }
};
// The view depth of a word of the depth buffer (1 near, 0 far) under the GX
// perspective whose z row is (0, 0, a, b): the buffer holds -z/w = a - b/w.
inline float viewDepth(float word, float a, float b) {
    const float below = word - a;
    return b < 0.f && below > 1e-9f ? -b / below : 0.f;
}
// The view depth at which a horizontal plane (a water surface) is nearest
// within the picture; 0 when no corner of the picture reaches it. `view` is the
// world to view matrix, px and py the projection's scales, eyeY the height of
// the camera. The depth along a picture is greatest and least at its corners.
inline float planeDepth(const float (*view)[4], float px, float py, float eyeY, float planeY) {
    float nearest = 0.f;
    // A surface moves: a little nearer than where it rests.
    float height = planeY - eyeY;
    height = height > 0.f ? (height > 18.f ? height - 8.f : height > 10.f ? 10.f : height)
                          : (height < -18.f ? height + 8.f : height < -10.f ? -10.f : height);
    for (unsigned corner = 0; corner < 4; ++corner) {
        const float x = (corner & 1 ? 1.f : -1.f) / px, y = (corner & 2 ? 1.f : -1.f) / py;
        const float slope = view[0][1] * x + view[1][1] * y - view[2][1];
        if (slope * height <= 0.f) continue;
        const float depth = height / slope;
        if (nearest == 0.f || depth < nearest) nearest = depth;
    }
    return nearest;
}
// The third nearest of the depths looked at: a speck in front of the camera
// does not move the whole picture.
struct NearestDepths {
    float first{}, second{}, third{}; // words of the depth buffer, 1 near
    void include(float word) {
        if (word <= third) return;
        if (word > first) { third = second; second = first; first = word; }
        else if (word > second) { third = second; second = word; }
        else third = word;
    }
};
// The depth at the screen follows the camera, eased so that a cut moves it
// over a few pictures instead of at once.
//
// What comes out of the screen does so by T * (D/w - 1): without a bound, water
// a step in front of the camera stood 25 pixels out of it. The nearest thing
// seen (`seen`, a view depth; 0 unknown) therefore bounds D, so that nothing
// comes out further than `pop` (a share of T): as something comes close the
// whole picture moves into the screen instead, and it comes back slowly.
struct Convergence {
    float value{};
    // A cut toward the camera needs the bound in the very first picture.
    // With 10 px between far points this puts a close face at least 1.5 px
    // into the screen. Easing away resumes with step on later pictures.
    void limitCloseup(float depth) {
        if (depth > 0.f && depth < 100000.f && 0.85f * depth < value)
            value = 0.85f * depth;
    }
    float step(float cameraDistance, const Settings& s, float seen = 0.f, float pop = 0.f) {
        constexpr float fallbackDistance = 600.f;
        float wanted = (cameraDistance > 1.f && cameraDistance < 100000.f ? cameraDistance : fallbackDistance) * s.screen;
        if (wanted < s.nearest) wanted = s.nearest;
        if (wanted > s.farthest) wanted = s.farthest;
        float ease = 0.25f;
        if (seen > 0.f) {
            const float bound = seen * (pop > 0.f ? 1.f + pop : 0.95f);
            if (bound < wanted) wanted = bound;
            ease = wanted < value ? 0.4f : 0.1f;
        }
        value = value > 0.f ? value + (wanted - value) * ease : wanted;
        // Not even on the way there.
        if (seen > 0.f && value > seen * (1.f + 1.5f * pop)) value = seen * (1.f + 1.5f * pop);
        return value;
    }
};
}
