#pragma once
#include "vertex_visibility.hpp"
#include <cmath>
#include <cstring>

namespace dusk::pica::visibility {
// Keep the original vertex and triangle ordering. A list is reusable
// only when every old rejecting half-space is still outside the current
// view, over an extent containing ALL of the mesh's indexed points.
struct ClipProof {
    Box extent{};
    Row outside[5]{};
    unsigned planes{};
    static Row equation(const Plane& plane,const Box& bounds) {
        // Same evaluation and error allowance as VertexVisibility.
        float margin=plane.round[3]+.02f;
        for(unsigned k=0;k<3;++k)
            margin+=plane.round[k]*std::max(std::abs(bounds.lo[k]),std::abs(bounds.hi[k]));
        auto row=plane.v;
        row[3]+=margin;
        return row;
    }
    void expand(Frustum& f,const Box& bounds){
        extent=bounds;
        planes=f.count;
        for(unsigned i=0;i<planes;++i){
            // Leave 64 units of clip distance for subsequent motion.
            f.planes[i].round[3]+=64.f;
            outside[i]=equation(f.planes[i],extent);
        }
    }
    bool covers(const Frustum& current)const{
        if(!planes||planes!=current.count)return false;
        for(unsigned n=0;n<planes;++n){
            const auto next=equation(current.planes[n],extent);
            const auto& old=outside[n];
            // Upper bound the change of (n dot v + w) over the mesh.
            // Add an explicit float error bound for both normal sums,
            // the difference, cancellation and dot-product evaluation.
            float highest=next[3]-old[3],scale=std::abs(next[3])+std::abs(old[3]);
            for(unsigned j=0;j<3;++j){
                const float change=next[j]-old[j];
                highest+=change*(change<0.f?extent.lo[j]:extent.hi[j]);
                scale+=(std::abs(next[j])+std::abs(old[j]))*std::max(std::abs(extent.lo[j]),std::abs(extent.hi[j]));
            }
            if(!(highest<-.0625f-scale/65536.f))return false;
        }
        return true;
    }
};

struct VisibleLists {
    // The small fixed arena is allocated by the owner at startup only.
    // No allocation, release or wait on the draw thread. A page mentioned
    // by a queued draw is immutable until the next completed frame fence.
    static constexpr unsigned pageSize=1024,pageCount=96,bytes=pageSize*pageCount,entries=128;
    static constexpr unsigned minimumSaving=384;
    struct Record {
        ClipProof proof;
        unsigned mesh{},touched{},probed{},page{},pages{},count{};
    };
    OwnedArray<Record> records;
    bool used[pageCount]{};
    std::uint16_t* memory{};
    bool requested{};
    unsigned mode{},epoch{},builtAt{};
    unsigned calls{},attempts{},builds{},uses{},hits{},verified{},wrong{},full{},failed{};
    std::uint64_t considered{},baseline{},kept{};
    bool available()const{return memory&&records.size()==entries;}
    bool attach(std::uint16_t* arena){
        if(!arena||(reinterpret_cast<std::uintptr_t>(arena)&15u)||memory||!records.reset(entries))return false;
        memory=arena;
        std::fill_n(used,pageCount,false);
        return true;
    }
    void forget(Record& item){
        for(unsigned p=0;p<item.pages;++p)used[item.page+p]=false;
        item={};
    }
    void fence(){
        if(!available())return;
        if(++epoch==0){
            // Once every 2^32 completed frames reset all age comparisons.
            for(auto& item:records)forget(item);
            epoch=1;builtAt=0;
        }
        for(auto& item:records)
            if(item.pages&&epoch-item.touched>3)forget(item);
    }
    unsigned reserve(unsigned pages)const{
        unsigned span=0;
        for(unsigned n=0;n<pageCount;++n){
            span=used[n]?0:span+1;
            if(span>=pages)return n+1-span;
        }
        return pageCount;
    }
    static bool verify(const Frustum& view,const Box& extent,const Vertex* vertices,unsigned vertexCount,
                       const std::uint16_t* indices,unsigned count,const std::uint16_t* candidate,
                       unsigned length,VertexVisibility& clip){
        // Reclassify with the current, unexpanded planes. Every removed
        // triangle must still have all three vertices outside one plane.
        if(!clip.classify(view,extent,vertices,vertexCount))return false;
        unsigned at=0;
        for(unsigned i=0;i<count;i+=3){
            if(at+3<=length&&indices[i]==candidate[at]&&indices[i+1]==candidate[at+1]&&indices[i+2]==candidate[at+2]){
                at+=3;continue;
            }
            if(!(clip.codes[indices[i]]&clip.codes[indices[i+1]]&clip.codes[indices[i+2]]))return false;
        }
        return at==length;
    }
    template<class Flush>
    const std::uint16_t* select(unsigned handle,const Frustum& view,const Box* coarse,const Vertex* vertices,
                                 unsigned nv,const std::uint16_t* indices,unsigned count,unsigned ordinary,
                                 unsigned& length,VertexVisibility& clip,Flush&& publish){
        length=0;
        if(!requested||!handle||!VertexVisibility::supported(nv,count)||nv>8192||
           ordinary<=minimumSaving||count>bytes/2)return nullptr;
        ++calls;considered+=ordinary;
        if(!mode||!available()||!epoch||wrong)return nullptr;
        auto& entry=records[(handle*2654435761u)>>(32-7)];
        const bool same=entry.mesh==handle;
        const bool stayed=same&&entry.pages&&entry.proof.covers(view);
        if(stayed){
            entry.touched=epoch;
            if(entry.count+minimumSaving>ordinary)return nullptr; // never pay for more indices
        }else{
            if(entry.pages&&entry.touched==epoch)return nullptr; // in use by this picture
            if(builtAt==epoch||(same&&!entry.pages&&epoch-entry.probed<24))return nullptr;
            if(entry.pages&&entry.mesh!=handle&&epoch-entry.touched<2)return nullptr;
            const auto bounds=clip.extent(coarse,count);
            if(view.side(bounds)!=Frustum::Side::across)return nullptr;
            forget(entry);
            entry.mesh=handle;entry.probed=epoch;
            const unsigned page=reserve((2*count+pageSize-1)/pageSize);
            if(page==pageCount){++full;return nullptr;}
            Frustum expanded=view;
            entry.proof.expand(expanded,bounds);
            builtAt=epoch;++attempts;
            if(!clip.classify(expanded,bounds,vertices,nv))return nullptr;
            auto* dst=memory+page*(pageSize/2);
            const auto n=clip.compact(indices,count,dst);
            if(!n||n+minimumSaving>ordinary||!entry.proof.covers(view))return nullptr;
            if(!publish(dst,align16(2*n))){++failed;return nullptr;}
            entry.page=page;entry.pages=(2*n+pageSize-1)/pageSize;
            for(unsigned i=0;i<entry.pages;++i)used[page+i]=true;
            entry.count=n;entry.touched=epoch;
            ++builds;
        }
        const auto* dst=memory+entry.page*(pageSize/2);
        ++uses;hits+=unsigned(stayed);baseline+=ordinary;kept+=entry.count;
        if(mode==2){
            ++verified;
            if(!verify(view,entry.proof.extent,vertices,nv,indices,count,dst,entry.count,clip))++wrong;
            return nullptr;
        }
        length=entry.count;
        return dst;
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline VisibleLists visibleLists;
#endif
}
