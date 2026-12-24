#pragma once
#include "contracts.hpp"
#include <cmath>
#include <cstddef>
#include <cstring>
#include <span>
namespace dusk::pica::billboard_axis {
// The billboard transform replaces its rotation by a non-negative
// diagonal. For a normal with exactly one component, positive diagonal
// scaling cannot change its normalized direction, even in the limit
// as one scale tends to zero. Keep the exact billboard positions.
inline bool proven(std::span<const std::byte> source){
    if(source.empty()||source.size()%sizeof(Vertex)||source.size()>256*sizeof(Vertex))return false;
    for(std::size_t at=0;at<source.size();at+=sizeof(Vertex)){
        std::array<float,3> n;
        std::memcpy(n.data(),source.data()+at+offsetof(Vertex,normal),sizeof n);
        if((n[0]!=0.f)+(n[1]!=0.f)+(n[2]!=0.f)!=1)return false;
        for(float v:n)if(!std::isfinite(v))return false;
    }
    return true;
}
struct Trial {
    bool requested{},enabled{true};
    unsigned collapsed{},used{};
};
#if defined(DUSK_GAME_DIAGNOSTICS) || defined(DUSK_TEST_SHAPE_MATERIAL)
inline Trial trial;
#endif
}
