#pragma once
#include "mesh_visibility.hpp"
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace dusk::pica::visibility {
// This index reorders only queries. Visible triangles are copied in the
// original sequence, preserving the blend order and the existing PICA
// vertex-cache order. Each cluster encloses all three vertices of every
// member, not just their centroids. Model upload has validated the spans.
struct Clusters {
    static constexpr unsigned perGroup=16;
    static constexpr unsigned maxTriangles=65535/3;
    using Id=std::uint16_t;
    using Point=std::array<float,3>;
    struct Center {Point v; Id id;};
    static constexpr unsigned groups(unsigned n){return (n+perGroup-1)/perGroup;}
    static constexpr std::size_t bytes(unsigned n){return groups(n)*sizeof(Box)+n*sizeof(Id);}
    static constexpr bool supported(unsigned indices){
        return indices>=3*128 && indices%3==0 && indices/3<=maxTriangles;
    }
    static void build(void* persistent,Center* work,std::span<const std::byte> vertices,
                      std::span<const std::byte> indices){
        const unsigned n=unsigned(indices.size()/6);
        auto* bounds=static_cast<Box*>(persistent);
        auto* order=reinterpret_cast<Id*>(bounds+groups(n));
        const auto point=[&](unsigned triangle,unsigned k){
            Id i;
            Point p;
            std::memcpy(&i,indices.data()+triangle*6+k*2,sizeof(i));
            std::memcpy(p.data(),vertices.data()+i*sizeof(Vertex),sizeof(p));
            return p;
        };
        for(unsigned j=0;j<n;++j){
            auto a=point(j,0),b=point(j,1),c=point(j,2);
            work[j]={{a[0]+b[0]+c[0],a[1]+b[1]+c[1],a[2]+b[2]+c[2]},Id(j)};
        }
        // Split at a whole number of clusters. Deterministic ties leave
        // coincident triangles in their source neighborhood.
        auto split=[&](auto&& self,unsigned start,unsigned end)->void{
            if(end-start<=perGroup)return;
            Point lo=work[start].v,hi=lo;
            for(unsigned j=start+1;j<end;++j)for(unsigned axis=0;axis<3;++axis){
                lo[axis]=std::min(lo[axis],work[j].v[axis]);
                hi[axis]=std::max(hi[axis],work[j].v[axis]);
            }
            unsigned axis=0;
            for(unsigned i=1;i<3;++i)if(hi[i]-lo[i]>hi[axis]-lo[axis])axis=i;
            const unsigned mid=start+perGroup*(groups(end-start)/2);
            std::nth_element(work+start,work+mid,work+end,[axis](const Center& a,const Center& b){
                return a.v[axis]<b.v[axis] || (a.v[axis]==b.v[axis] && a.id<b.id);
            });
            self(self,start,mid);self(self,mid,end);
        };
        split(split,0,n);
        for(unsigned i=0;i<n;++i){
            const unsigned id=work[i].id;
            order[i]=Id(id);
            auto& box=bounds[i/perGroup];
            for(unsigned k=0;k<3;++k){
                const Point v=point(id,k);
                if(i%perGroup==0 && !k)box={v,v};
                else for(unsigned a=0;a<3;++a){
                    box.lo[a]=std::min(box.lo[a],v[a]);
                    box.hi[a]=std::max(box.hi[a],v[a]);
                }
            }
        }
    }
    // Scratch belongs to the renderer, never to the queue or an asset.
    struct Selection {
        std::array<std::uint32_t,(maxTriangles+31)/32> removed{};
        unsigned kept{},triangles{};
        void select(const Frustum& view,const void* memory,unsigned indexCount){
            const unsigned n=triangles=indexCount/3;
            const auto* bounds=static_cast<const Box*>(memory);
            const auto* order=reinterpret_cast<const Id*>(bounds+groups(n));
            std::fill_n(removed.begin(),(n+31)/32,0u);
            kept=n;
            for(unsigned i=0;i<groups(n);++i){
                if(!view.outside(bounds[i])) continue;
                const unsigned end=std::min(n,(i+1)*perGroup);
                kept-=end-i*perGroup;
                for(unsigned j=i*perGroup;j<end;++j){
                    const unsigned id=order[j];
                    removed[id>>5]|=1u<<(id&31);
                }
            }
        }
        void copy(Id* dst,const Id* src)const{
            for(unsigned i=0;i<triangles;i+=32){
                const auto bits=removed[i>>5];
                const auto count=std::min(32u,triangles-i);
                if(!bits){
                    std::memcpy(dst,src+3*i,count*6);
                    dst+=3*count;
                }else if(bits!=0xffffffffu){
                    for(unsigned j=0;j<count;++j)if(!(bits>>j&1u)){
                        std::memcpy(dst,src+3*(i+j),6);
                        dst+=3;
                    }
                }
            }
        }
    };
};
}
