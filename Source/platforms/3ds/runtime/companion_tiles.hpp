#pragma once
#include <atomic>
#include <cstdint>

namespace dusk::companion {
// On in every build (New 3DS): mode 1 hashes the
// map terrain apart from its overlays (companion_map.cpp drawMapPage), so an
// overlay change repaints only its own tiles. Diagnostic builds set
// `requested` (DLLOWERMAP at the end of the run) and take lower-tiles.txt:
// 0 the whole map snapshot in the hash, 1 use, 2 verify.
struct TileTrial {
    // Initialized before the painter starts. Totals cross the painter
    // boundary only through atomic loads, never through the canvas.
    bool requested{};
    unsigned mode{1};
    std::atomic<unsigned> paints{},blank{},partial{},checked{},wrong{},noBuffer{};
    std::atomic<std::uint64_t> pixels{};
    std::atomic<std::uint64_t> paintTicks{},presentTicks{};
    std::atomic<unsigned> presentations{};
    bool narrowed()const{return mode&&!wrong.load(std::memory_order_relaxed);}
};
inline TileTrial tileTrial;
}
