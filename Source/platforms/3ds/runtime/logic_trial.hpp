#pragma once
#include <array>
#include <atomic>
#include <cstdint>

namespace dusk::native::logic_trial {
// 0 keeps the original, 1 uses a shortcut and 2 runs the original and
// verifies every proposed shortcut. No sampling or gameplay edits in 2.
struct Trial {
    unsigned mode{};
    bool requested{};
    std::atomic<unsigned> visited{},proposed{},verified{},wrong{};
    bool test(bool candidate){
        if(!requested)return false;
        visited.fetch_add(1,std::memory_order_relaxed);
        if(!mode||!candidate)return false;
        proposed.fetch_add(1,std::memory_order_relaxed);
        return true;
    }
    void check(bool match){
        verified.fetch_add(1,std::memory_order_relaxed);
        if(!match)wrong.fetch_add(1,std::memory_order_relaxed);
    }
};

// Compare the exact components consumed by JMAQuatLerp and the blend.
// No historical pose, callback or primary track is ever bypassed.
struct Pose {
    std::array<float,10> values;
    template<class X,class Q> static Pose get(const X& info,const Q& q){
        const auto& p=info.mTranslate;
        const auto& s=info.mScale;
        return {{p.x,p.y,p.z,s.x,s.y,s.z,q.x,q.y,q.z,q.w}};
    }
};

// A category can only have a nonzero weight within its height interval
// and with radius <= max + max(0, adjustment). Use the original absXZ,
// because its floating-point implementation also participates at the edge.
template<class Types,class Distance,class Measure>
inline bool possible(std::uint32_t flags,const Types& types,int count,const Distance& distance,
                     float dy,Measure&& measure){
    for(int i=0;i<count;++i){
        const auto& item=types[i];
        if(!(flags&item.mask))continue;
        const auto* d=distance(item.type);
        if(!d)return true;
        if(dy<=d->mLowerY||dy>=d->mUpperY)continue;
        const float extra=d->mDistanceAdjust;
        if(!(extra==extra))return true;
        const float maximum=d->mDistMax+(extra>0.f?extra:0.f);
        if(!(maximum<measure()))return true;
    }
    return false;
}

// Both shortcuts are on: the player's build has nothing else. The diagnostic
// one also counts, and attention-gate.txt or zero-layers.txt choose the mode.
#if defined(DUSK_GAME_DIAGNOSTICS)
inline Trial attention{.mode=1,.requested=true};
inline Trial layers{.mode=1,.requested=true};
#else
struct Always {
    static constexpr unsigned mode{1};
    static constexpr bool requested{true};
    static constexpr bool test(bool candidate){return candidate;}
    static constexpr void check(bool){}
};
inline constexpr Always attention;
inline constexpr Always layers;
#endif
}
