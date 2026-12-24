#pragma once

namespace dusk::native::lens {
// Match C_MTXPerspective's open interval. Ordered comparisons also reject
// NaN. A bad transition sample holds the existing lens; at boot the camera
// starts at 30 degrees (camera_create). Never move a valid camera.
constexpr bool valid(float degrees) {return degrees>0.f && degrees<180.f;}
constexpr float retain(float requested,float previous) {
    return valid(requested)?requested:valid(previous)?previous:30.f;
}
}
