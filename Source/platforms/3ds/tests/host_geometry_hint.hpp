#pragma once
// Include once per command probe linked without gx_rigid_decode.cpp.
// The fixture does not own resident geometry, so the hint starts empty.
#include "../runtime/gx_compact_cache.hpp"
thread_local dusk::native::gx::StaticGeometryHint dusk::native::gx::staticGeometryHint{};
