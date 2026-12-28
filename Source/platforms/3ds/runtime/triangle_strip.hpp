#pragma once

// One triangle strip that draws a list's triangles with fewer indices.
//
// A list names three indices a triangle, and the GPU is paid for each one,
// also for those whose vertex it still keeps (vertex_store.hpp). A strip names
// one a triangle along a run, and joins two runs with repeated indices: the
// triangles between them name a vertex twice and cover nothing.
//
// build() draws the same triangles from the same vertices, each with its
// winding. It changes their order and which vertex comes first, so the picture
// can only differ where two triangles of ONE draw cover a pixel at the same
// depth, or blend over each other: a draw whose result depends on the order of
// its triangles takes buildOrderedStrip (gx_ordered_strip.hpp).
//
// Greedy: from the next triangle around the vertices the store keeps, the
// three ways to begin a run are followed and the one that costs least a
// triangle is taken. A run crosses the last triangle's other edge for one
// index more. The cost counts the vertices the store has lost, so runs stay
// short enough for the row beside them to find its vertices kept.
#include "vertex_store.hpp"
#include <cstdint>
#include <cstring>
#include <span>

namespace dusk::native::triangle_strip {
inline constexpr unsigned maxTriangles=4096,maxVertices=4096;
// What a vertex the store has lost costs, in kept indices (vertex_store.hpp:
// 0.35 to 0.56 us against 0.09).
inline constexpr unsigned missCost=4;
using Store=vertex_store::Arrivals<24>;

struct Scratch { // 40 KiB. One caller at a time.
    std::uint16_t first[maxVertices+1];
    std::uint16_t around[3*maxTriangles];
    std::uint8_t done[maxTriangles];
    std::uint8_t trial[maxTriangles]; // Taken by the run that is followed now.
};

namespace detail {
struct Run {
    static constexpr unsigned longest=12;
    std::uint16_t index[2*longest+3];
    std::uint16_t taken[longest];
    unsigned length{},triangles{},cost{};
    Store store;
};
struct Mesh {
    const std::uint16_t* in;
    unsigned lowest;
    Scratch& s;
    // The triangle left that walks a, b in this order: its number, or -1.
    int across(unsigned a,unsigned b,std::uint16_t& third)const{
        for(unsigned at=s.first[a-lowest],end=s.first[a-lowest+1];at<end;++at){
            const unsigned t=s.around[at];
            if(s.done[t]||s.trial[t])continue;
            const auto* v=in+3*t;
            for(unsigned k=0;k<3;++k)if(v[k]==a&&v[(k+1)%3]==b){third=v[(k+2)%3];return int(t);}
        }
        return -1;
    }
    // From corner k of triangle t. `flipped`: the run's first triangle lies at an odd place.
    void follow(unsigned t,unsigned k,Run& r)const{
        const auto* v=in+3*t;
        r.length=r.triangles=r.cost=0;
        const auto put=[&](std::uint16_t i){r.index[r.length++]=i;r.cost+=r.store.miss(i)?missCost:1;};
        const auto take=[&](unsigned n){s.trial[n]=1;r.taken[r.triangles++]=std::uint16_t(n);};
        put(v[k]);put(v[(k+1)%3]);put(v[(k+2)%3]);take(t);
        unsigned bestLength=3,bestTriangles=1,bestCost=r.cost;
        auto bestLast=r.index[2]; // A turn below writes over it.
        Store bestStore=r.store;
        while(r.triangles<Run::longest){
            const auto x=r.index[r.length-3],a=r.index[r.length-2],b=r.index[r.length-1];
            std::uint16_t third;
            // The next triangle lies at place length-2: an even one walks a, b.
            const bool odd=r.length&1;
            int next=odd?across(b,a,third):across(a,b,third);
            if(next>=0)put(third);
            else{
                // Across x, b: the last triangle again as (a, x, b) one place on.
                next=odd?across(x,b,third):across(b,x,third);
                if(next<0||x==a||x==b)break;
                r.index[r.length-1]=x;r.index[r.length++]=b;++r.cost;
                put(third);
            }
            take(unsigned(next));
            // Kept up to where a triangle costs least, runs of any length alike.
            if((r.cost+joinCost)*bestTriangles<=(bestCost+joinCost)*r.triangles){
                bestLength=r.length;bestTriangles=r.triangles;bestCost=r.cost;bestStore=r.store;bestLast=third;
            }else if(r.cost>bestCost+48)break;
        }
        for(unsigned n=0;n<r.triangles;++n)s.trial[r.taken[n]]=0;
        r.index[bestLength-1]=bestLast;
        r.length=bestLength;r.triangles=bestTriangles;r.cost=bestCost;r.store=bestStore;
    }
    static constexpr unsigned joinCost=2;
};
inline bool append(std::span<std::uint16_t> out,std::size_t& used,const std::uint16_t* run,unsigned length){
    const unsigned bridge=used?2+(used&1):0;
    if(out.size()-used<length+bridge)return false;
    if(bridge){
        const auto end=out[used-1];
        out[used++]=end;out[used++]=run[0];
        if(used&1)out[used++]=run[0];
    }
    std::memcpy(out.data()+used,run,length*sizeof(*run));used+=length;
    return true;
}
}

// Indices written to `out`, or 0 when they do not fit. `out` and `in` must not overlap.
inline std::size_t build(std::span<const std::uint16_t> in,std::span<std::uint16_t> out,Scratch& s){
    if(in.size()%3)return 0;
    std::size_t used=0;
    Store store;
    const unsigned all=unsigned(in.size()/3);
    detail::Run runs[2];
    for(unsigned from=0;from<all;){
        // The longest window from here that fits the scratch.
        unsigned lowest=65535,highest=0,count=0;
        while(from+count<all&&count<maxTriangles){
            const auto* t=in.data()+3*(from+count);
            unsigned low=lowest,high=highest;
            for(unsigned k=0;k<3;++k){if(t[k]<low)low=t[k];if(t[k]>high)high=t[k];}
            if(high-low>=maxVertices)break;
            lowest=low;highest=high;++count;
        }
        if(!count){ // One triangle wider than the scratch.
            const auto* t=in.data()+3*from++;
            if(t[0]!=t[1]&&t[1]!=t[2]&&t[2]!=t[0]&&!detail::append(out,used,t,3))return 0;
            continue;
        }
        const auto* w=in.data()+3*from;const unsigned vertices=highest-lowest+1;
        std::memset(s.first,0,(vertices+1)*sizeof(*s.first));
        std::memset(s.trial,0,count);
        unsigned left=0;
        for(unsigned t=0;t<count;++t){
            const auto* v=w+3*t;
            left+=!(s.done[t]=v[0]==v[1]||v[1]==v[2]||v[2]==v[0]);
        }
        for(unsigned i=0;i<3*count;++i)++s.first[w[i]-lowest+1];
        for(unsigned v=0;v<vertices;++v)s.first[v+1]=std::uint16_t(s.first[v+1]+s.first[v]);
        for(unsigned i=3*count;i--;)s.around[--s.first[w[i]-lowest+1]]=std::uint16_t(i/3);
        // Each start moved to its own vertex: first[v+1] is where v begins now.
        std::memmove(s.first,s.first+1,vertices*sizeof(*s.first));s.first[vertices]=std::uint16_t(3*count);
        detail::Mesh mesh{w,lowest,s};
        unsigned cursor=0;
        while(left){
            // Around the vertices kept, the triangle with the most of them.
            int seed=-1;unsigned most=0;
            for(unsigned p=0;p<store.used;++p){
                const unsigned v=store.place[p];
                if(v<lowest||v>highest)continue;
                for(unsigned at=s.first[v-lowest];at<s.first[v-lowest+1];++at){
                    const unsigned t=s.around[at];
                    if(s.done[t])continue;
                    unsigned kept=0;
                    for(unsigned k=0;k<3;++k)for(unsigned q=0;q<store.used;++q)kept+=store.place[q]==w[3*t+k];
                    // The first of the list among equals: the walk stays together.
                    if(kept>most||(kept==most&&int(t)<seed)){most=kept;seed=int(t);}
                }
            }
            if(seed<0){while(s.done[cursor])++cursor;seed=int(cursor);}
            auto* best=&runs[0];auto* other=&runs[1];
            for(unsigned k=0;k<3;++k){
                other->store=store;mesh.follow(unsigned(seed),k,*other);
                if(!k||(other->cost+2)*best->triangles<(best->cost+2)*other->triangles)std::swap(best,other);
            }
            if(!detail::append(out,used,best->index,best->length))return 0;
            store=best->store;
            for(unsigned n=0;n<best->triangles;++n)s.done[best->taken[n]]=1;
            left-=best->triangles;
        }
        from+=count;
    }
    return used;
}
}
