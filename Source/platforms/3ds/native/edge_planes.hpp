#pragma once
#include "mesh_visibility.hpp"

namespace dusk::pica::visibility {
// Fine boxes contain subsets of the parent vertices. A half-space
// containing the entire parent needs no further tests on its children.
// Keep the original tolerances, decision order and unrounded boxes.
struct EdgePlanes {
    const Plane* edges[5];
    unsigned count{};
    bool classify(const Frustum& view,const Box& b){
        count=0;
        const float x=std::max(std::abs(b.lo[0]),std::abs(b.hi[0]));
        const float y=std::max(std::abs(b.lo[1]),std::abs(b.hi[1]));
        const float z=std::max(std::abs(b.lo[2]),std::abs(b.hi[2]));
        for(unsigned n=0;n<view.count;++n){
            const auto& p=view.planes[n];
            const auto& a=p.v;const auto& e=p.round;
            const float margin=e[3]+e[0]*x+e[1]*y+e[2]*z;
            float high=a[3]+margin,low=a[3]-margin;
            for(unsigned j=0;j<3;++j){
                const bool up=a[j]>=0;
                high+=a[j]*(up?b.hi[j]:b.lo[j]);
                low+=a[j]*(up?b.lo[j]:b.hi[j]);
            }
            if(high<-.01f)return false;
            if(!(low>.01f))edges[count++]=&p;
        }
        return true;
    }
    bool outside(const Box& b)const{
        const float x=std::max(std::abs(b.lo[0]),std::abs(b.hi[0]));
        const float y=std::max(std::abs(b.lo[1]),std::abs(b.hi[1]));
        const float z=std::max(std::abs(b.lo[2]),std::abs(b.hi[2]));
        for(unsigned n=0;n<count;++n){
            const auto& p=*edges[n];
            const auto& a=p.v;const auto& e=p.round;
            float high=a[3]+e[3]+e[0]*x+e[1]*y+e[2]*z;
            for(unsigned j=0;j<3;++j)high+=a[j]*(a[j]>=0?b.hi[j]:b.lo[j]);
            if(high<-.01f)return true;
        }
        return false;
    }
};
struct PlaneTrial {
    bool requested{};
    unsigned mode{},calls{},verified{},wrong{};
    std::uint64_t fineTests{},fullPlanes{},remaining{};
};
inline void edgeSelect(FineSelection& selection,const Frustum& view,const Box* coarse,
                       const Box* fine,unsigned indices,PlaneTrial* stats=nullptr){
    static_assert(block==fineBlock*4);
    const unsigned total=fineCount(indices);
    EdgePlanes planes;
    for(unsigned start=0;start<total;start+=4){
        if(!planes.classify(view,coarse[start/4]))continue;
        const auto end=std::min(total,start+4);
        if(!planes.count){
            // A whole group always fits one mask word. Preserve a partial tail.
            if(!selection.size)selection.begin=start*fineBlock;
            selection.end=std::min(indices,end*fineBlock);
            selection.size+=selection.end-start*fineBlock;
            selection.mask[start/32]|=((1u<<(end-start))-1)<<(start%32);
            continue;
        }
        if(stats){
            stats->fineTests+=end-start;
            stats->fullPlanes+=view.count*(end-start);
            stats->remaining+=planes.count*(end-start);
        }
        for(unsigned i=start;i<end;++i)
            if(!planes.outside(fine[i]))selection.keep(i,indices);
    }
}
inline bool sameSelection(const FineSelection& a,const FineSelection& b){
    return a.begin==b.begin&&a.end==b.end&&a.size==b.size&&!std::memcmp(a.mask,b.mask,sizeof a.mask);
}
#if defined(DUSK_GAME_DIAGNOSTICS)
inline PlaneTrial planeTrial;
#endif
}
