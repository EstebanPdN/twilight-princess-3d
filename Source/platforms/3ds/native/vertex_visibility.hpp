#pragma once
#include "mesh_visibility.hpp"

namespace dusk::pica::visibility {
// One byte per vertex on the exclusive draw lane, shared by all meshes.
// Classify in homogeneous coordinates. A triangle can be removed only if
// all three vertices lie strictly outside the SAME clip plane. The ends
// can be on three different sides and still cover the whole screen.
struct VertexVisibility {
    static constexpr unsigned maxVertices=16384;
    static constexpr bool supported(unsigned vertices,unsigned indices){
        return vertices && vertices<=maxVertices && indices>=384 && indices<=65535 && indices%3==0;
    }
    std::uint8_t codes[maxVertices]{};

    // Start with a box containing every indexed point. The largest absolute
    // coordinate on each axis bounds the shader rounding allowance for the
    // entire draw, including cancellation at large world coordinates.
    static Box extent(const Box* boxes,unsigned indices){
        auto all=boxes[0];
        for(unsigned n=1;n<count(indices);++n)for(unsigned k=0;k<3;++k){
            all.lo[k]=std::min(all.lo[k],boxes[n].lo[k]);
            all.hi[k]=std::max(all.hi[k],boxes[n].hi[k]);
        }
        return all;
    }
    static float distance(const Row& p,const std::array<float,3>& v){
        return p[0]*v[0]+p[1]*v[1]+p[2]*v[2]+p[3];
    }
    // A caller may fall back before copying if every vertex is in view.
    bool classify(const Frustum& f,const Box& b,const Vertex* vertices,unsigned size){
        Row planes[5];
        unsigned active=0;
        for(unsigned n=0;n<f.count;++n){
            const auto& p=f.planes[n];
            Row a=p.v;
            float lower=0,margin=p.round[3]+.02f;
            for(unsigned k=0;k<3;++k){
                lower+=a[k]*(a[k]<0?b.hi[k]:b.lo[k]);
                margin+=p.round[k]*std::max(std::abs(b.lo[k]),std::abs(b.hi[k]));
            }
            a[3]+=margin;
            if(lower+a[3]<0)planes[active++]=a;
        }
        if(!active)return false;
        for(unsigned i=0;i<size;++i){
            const auto& v=vertices[i].position;
            unsigned bits=distance(planes[0],v)<0;
            if(active>=2)bits|=unsigned(distance(planes[1],v)<0)<<1;
            if(active>=3)bits|=unsigned(distance(planes[2],v)<0)<<2;
            if(active>=4)bits|=unsigned(distance(planes[3],v)<0)<<3;
            if(active>=5)bits|=unsigned(distance(planes[4],v)<0)<<4;
            codes[i]=std::uint8_t(bits);
        }
        return true;
    }
    // The index list was validated at upload. Reserve the full input
    // length in scratch space before writing. No permutation or renumbering.
    unsigned compact(const std::uint16_t* src,unsigned size,std::uint16_t* dst)const{
        unsigned used=0;
        for(unsigned i=0;i<size;i+=3){
            const auto a=src[i],b=src[i+1],c=src[i+2];
            if(codes[a]&codes[b]&codes[c])continue;
            dst[used++]=a;dst[used++]=b;dst[used++]=c;
        }
        return used;
    }
};
}
