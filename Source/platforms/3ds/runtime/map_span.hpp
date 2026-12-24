#pragma once
#include <cstdint>

namespace dusk::native::map_span {
struct Interval {int begin,end;};

// At a fixed pixel-centre y, each edge test is monotone in x. Find the
// exact inclusive/exclusive boundary with the original arithmetic. Avoid
// dividing by a nearly horizontal edge or accumulating a slope a row at
// a time. No coordinate quantization and no change in shared-edge ownership.
inline Interval clip(int begin,int end,float cy,const float* x,const float* y,
                     const float* dx,const float* dy,const bool* owns) {
    for(unsigned e=0;e<3 && begin<end;++e){
        const unsigned a=(e+1)%3;
        const auto inside=[&](int i){
            const float cx=i+0.5f;
            const float w=dx[e]*(cy-y[a])-dy[e]*(cx-x[a]);
            return w>0.f || (w==0.f && owns[e]);
        };
        const bool left=inside(begin);
        if(dy[e]==0.f){
            if(!left)return {begin,begin};
            continue;
        }
        const bool right=inside(end-1);
        if(left==right){
            if(!left)return {begin,begin};
            continue;
        }
        // Both endpoints have already been tested. Keep one endpoint
        // of each kind until the two are adjacent.
        int lo=begin,hi=end-1;
        while(hi-lo>1){
            int middle=lo+(hi-lo)/2;
            if(inside(middle)==left)lo=middle;
            else hi=middle;
        }
        if(left)end=hi;
        else begin=hi;
    }
    return {begin,end};
}
#if defined(DUSK_GAME_DIAGNOSTICS)
struct Trial {
    bool requested{},enabled{};
    unsigned pictures{},triangles{},spans{};
    std::uint64_t candidates{},ticks{},peak{};
};
inline Trial trial;
#endif
}
