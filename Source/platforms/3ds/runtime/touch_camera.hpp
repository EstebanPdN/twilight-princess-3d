#pragma once
#include <algorithm>

namespace dusk::native {
// Game thread only. Touch emulates pressing L, not changing the save's lock-on type.
struct TouchTarget {
    enum Mode { hybrid, hold, toggle };
    bool down{}, held{}, manual{};
    unsigned pressMs{}, lastTapMs{};
    bool tapped{};

    void update(unsigned mode, bool pressed, bool locked, unsigned nowMs) {
        constexpr unsigned doubleTapMs = 300;
        if (mode == hold) {
            held = pressed;
        } else if (mode == toggle) {
            if (pressed && !down) held = !held;
        } else if (pressed && !down) {
            manual = !held && !locked && tapped && nowMs - lastTapMs <= doubleTapMs;
            held = !held;
            pressMs = nowMs;
            tapped = false;
        } else if (!pressed) {
            if (down && held && !manual && !locked && nowMs - pressMs <= doubleTapMs) {
                tapped = true;
                lastTapMs = nowMs;
            }
            if (!locked && !manual) held = false;
        }
        down = pressed;
    }
};

struct TouchCamera {
    TouchTarget target;
    int stickX{}, stickY{};
    float yaw{}, pitch{};
    bool aimRead{};

    // A virtual C Stick in third person, relative swipes when aiming. Distances
    // use the companion's logical pixels, independent of the physical stick gain.
    void move(float offsetX, float offsetY, float dx, float dy, unsigned gainX, unsigned gainY) {
        stickX = stickY = 0;
        yaw = pitch = 0.f;
        // Only Link's aim hook requests relative motion. Camera status 0x10
        // alone means the camera has settled, even in ordinary third person.
        if (aimRead) {
            aimRead = false;
            constexpr float radians = 0.0174532925f;
            yaw = -dx * (0.34f * radians / 100) * gainX;
            pitch = dy * (0.22f * radians / 100) * gainY;
        } else {
            stickX = std::clamp(int(-offsetX * 0.02f * gainX), -156, 156);
            stickY = std::clamp(int(-offsetY * 0.02f * gainY), -156, 156);
        }
    }
    void addAim(float& left, float& down) {
        aimRead = true;
        left += yaw;
        down += pitch;
        yaw = pitch = 0.f;
    }
};
inline TouchCamera touchCamera;
}  // namespace dusk::native
