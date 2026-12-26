#pragma once
#include <algorithm>
#include <cmath>

// The lock and character keep their own precise direction. Turn only the
// displayed sightline, about the camera eye after its collision checks.
namespace dusk::native::gyro {
class LockView {
    float yaw{}, pitch{}, shownYaw{}, shownPitch{};
    bool locked{};
public:
    void reset() { *this = {}; }
    // One call per logic step. On acquisition the current pose of the
    // console is neutral. Keep the target inside the central part of the
    // picture, including at a narrower FOV.
    bool step(bool active, float yawLeft, float pitchDown, float fovy) {
        if (!std::isfinite(fovy) || fovy < 1 || fovy > 179 ||
            !std::isfinite(yawLeft) || !std::isfinite(pitchDown)) {
            reset();
            return false;
        }
        if (active && locked) {
            constexpr float rad = 0.01745329252f;
            const float horizontal = std::min(12.f, fovy * .26f) * rad;
            const float vertical = std::min(8.f, fovy * .18f) * rad;
            yaw = std::clamp(yaw + yawLeft, -horizontal, horizontal);
            pitch = std::clamp(pitch + pitchDown, -vertical, vertical);
        } else {
            yaw = pitch = 0.f;
        }
        locked = active;
        const float rate = active ? .52f : .38f;
        shownYaw += rate * (yaw - shownYaw);
        shownPitch += rate * (pitch - shownPitch);
        if (!active && std::abs(shownYaw) + std::abs(shownPitch) < .0005f) {
            reset();
            return false;
        }
        return shownYaw != 0.f || shownPitch != 0.f;
    }
    template<class Point>
    void turn(const Point& eye, Point& center, const Point& up) const {
        const float x=center.x-eye.x, y=center.y-eye.y, z=center.z-eye.z;
        const float len2=x*x+y*y+z*z;
        // Local left = up cross forward. Rebuild a perpendicular up so
        // angular displacement does not depend on pitch or target distance.
        const float lx=up.y*z-up.z*y, ly=up.z*x-up.x*z, lz=up.x*y-up.y*x;
        const float cross2=lx*lx+ly*ly+lz*lz;
        if (!(len2>1.e-6f && cross2>len2*1.e-6f)) return;
        const float norm=1.f/std::sqrt(cross2);
        const float c=std::cos(shownPitch);
        const float forward=c*std::cos(shownYaw);
        const float left=c*std::sin(shownYaw)*norm*std::sqrt(len2);
        const float down=std::sin(shownPitch)*norm;
        const float a=eye.x+forward*x+left*lx-down*(y*lz-z*ly);
        const float b=eye.y+forward*y+left*ly-down*(z*lx-x*lz);
        const float d=eye.z+forward*z+left*lz-down*(x*ly-y*lx);
        if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(d) ||
            (a==eye.x && d==eye.z)) return;
        center.x=a;center.y=b;center.z=d;
    }
};
}
