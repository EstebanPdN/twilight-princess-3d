#pragma once
#include <atomic>
#include <cstdint>

namespace dusk::native::roompipe {
// Flags are changed only at picture boundaries in the New 3DS diagnostic tour.
// The render consumer owns its own transitions, never the writer's cache.
inline constexpr unsigned material=1, pica=2, worker=4, verify=8, early=16, hero=32, playerMaterial=64, small=128, words=256;
inline constexpr unsigned room=732+1, player=253+1;
inline std::atomic<unsigned> flags{};
inline std::atomic<bool> comparePair{}; // dev-console options between cases; both sides read it
inline bool preparing{}; // game thread, before a tape is published
inline bool enabled(unsigned bits){return (flags.load(std::memory_order_relaxed)&bits)!=0;}
inline std::atomic<bool> recordMismatch{};
inline std::atomic<unsigned> compared{};
inline bool direct(unsigned owner){
    if(owner!=room && owner!=player)return false;
    const auto mode=flags.load(std::memory_order_relaxed);
    if(!(mode&material)||recordMismatch.load(std::memory_order_relaxed))return false;
    if(mode&playerMaterial)return owner==player;
    return owner==room||!comparePair.load(std::memory_order_relaxed);
}
inline bool prepared(unsigned owner){return owner==room&&enabled(pica);}
inline std::atomic<unsigned> reused{},interpreted{},inPlace{},versioned{},shipped{};
inline std::atomic<unsigned> heroDraws{},heroChecks{},heroDiff{},roomSeen{};
inline std::atomic<unsigned> checked{},different{},submitted{},culled{},lost{};
}
