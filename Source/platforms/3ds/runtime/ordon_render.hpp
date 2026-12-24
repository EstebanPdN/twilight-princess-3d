#pragma once
#include <atomic>
#include <cstdint>

namespace dusk::native::ordon {
// Render trials for Ordon ("Ordon E41" in the log). Read once at startup. Keep
// the game paths independent.
inline constexpr unsigned geometry=1, clearBase=2, lateSky=4;
inline unsigned mode{};
inline bool pending{},paintingLate{}; // Game thread only, consumed by the painter.
inline std::uint8_t red{},green{},blue{};
inline std::atomic<unsigned> frameMask{};
inline std::atomic<std::uint32_t> packed{},saved{},copied{},clears{},skipped{},masked{};
constexpr bool candidate(unsigned indices) {
    // R00_00/model.bmd: nine large opaque batches, before frustum clipping.
    switch(indices){
    case 861*3: case 3814*3: case 536*3: case 2049*3: case 1173*3:
    case 527*3: case 4129*3: case 761*3: case 529*3: return true;
    default: return false;
    }
}
constexpr bool worthPacking(unsigned original,unsigned runs,unsigned kept,unsigned fragments){
    return fragments && fragments<=64 && kept && kept<original &&
        (original-kept>=384 || runs>=3);
}
constexpr bool skyOwner(unsigned owner){
    return owner==731 || owner==732 || owner==801;
}
}
