#pragma once
#include <cstddef>
#include <cstdint>
namespace dusk::pica::game {
// The platform must pass the actual command arena supplied to C3D_Init.
bool initialize(void* nativeTarget, std::size_t commandBytes,bool (*ensureWords)(std::uint32_t)=nullptr, bool (*reserveCapture)()=nullptr, bool (*prepareDraw)()=nullptr,
                bool (*countDraw)()=nullptr);
}
