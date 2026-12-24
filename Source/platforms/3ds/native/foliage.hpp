#pragma once
#include "contracts.hpp"
#include <cstddef>

namespace dusk::pica::foliage {
// Plants a draw can carry: the copies of each template in grass.dnp. A plant's
// ambient colour lies in its normal rows (u24-47), so a draw cannot use those
// for more positions as a model's does (contracts.hpp paletteSize).
inline constexpr unsigned copies=separateNormals;
// Pre-tiled images and the copies of each indexed template are resident
// before the first frame. One matrix and ambient RGB are supplied per blade.
bool initialize();
bool drawFlowers(unsigned mesh,unsigned count,unsigned opacity,DrawUniforms&);
bool drawGrass(unsigned mesh,unsigned texture,unsigned count,unsigned opacity,DrawUniforms&);
// A batch queued by drawGrass/drawFlowers while game::queuing(): the thread
// that holds the GPU draws it (game::runQueued).
bool drawQueued(const void* body,std::size_t bytes,const DrawUniforms&);
}
