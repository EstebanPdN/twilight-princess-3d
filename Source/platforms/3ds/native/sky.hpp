#pragma once
#include "contracts.hpp"

namespace dusk::pica::sky {
bool initialize();
bool begin(unsigned layer,bool depthOnly,const float view[3][4]);
bool append(const std::array<std::array<float,3>,4>& corners,std::array<std::uint8_t,4> color);
bool end();
// A queued cloud batch (QueuedKind::clouds), on the thread that holds the GPU.
bool drawQueued(const void* body,std::size_t bytes,const DrawUniforms&);
}
