#pragma once
namespace dusk::pica {
// At most 480 vertices per queue record. Keep all of a particle's
// triangles together. The queue owner verifies the byte budget.
inline constexpr unsigned particleBatchQuads=120;
}
