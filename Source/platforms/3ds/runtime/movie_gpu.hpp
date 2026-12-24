#pragma once
#include <cstdint>
#include <span>
namespace dusk::native {
namespace movie {
// DuskLight's 400x240 Metal viewport fills the LCD width. Any horizontal
// matte above and below the action is already part of the movie itself.
inline constexpr unsigned displayWidth=400,displayHeight=240;
static_assert(displayWidth%8==0 && displayHeight%8==0);
}
bool drawMovieTexture(std::span<const std::uint32_t> pixels,bool upload);
void freeMovieTexture();
}
