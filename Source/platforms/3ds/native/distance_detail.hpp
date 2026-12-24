#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <atomic>

namespace dusk::pica::detail {
// Optional, read-only data linked into a private diagnostic image only.
// The original vertex buffer and index stream never change. Every patch
// is independent of the others at all material, skin and triangle edges.
struct Move { std::uint16_t from,to; };
struct Patch {
    std::array<float,3> center;
    float radius,error;
    unsigned begin,count;
};
struct Recipe {
    unsigned mesh,vertices,indices,checksum;
    const Move* moves;
    const Patch* patches;
    unsigned moveCount,patchCount;
};
struct Bank {
    std::array<std::uint8_t,32> source;
    const Recipe* recipes;
    unsigned count;
};
extern "C" const Bank* duskNativeDetail(const std::uint8_t*) __attribute__((weak));
inline std::atomic<bool> enabled{};

// A worst-case local scale from the linear part of the concatenated
// position matrix. The two clip axes are rotated on the top screen.
// Near, stereo, nonperspective and nonfinite inputs always keep full detail.
struct View {
    Row depth{};
    float pixelScale{},radiusScale{};
    explicit View(const DrawUniforms& u){
        const auto& p=u.viewProjection;
        if(!(p[3][0]==0&&p[3][1]==0&&p[3][2]==-1&&p[3][3]==0))return;
        float one=0,inf=0;
        for(unsigned i=0;i<3;++i){
            float row=0,column=0;
            for(unsigned j=0;j<3;++j){
                row+=std::abs(u.palette.position[i][j]);
                column+=std::abs(u.palette.position[j][i]);
            }
            one=std::max(one,column);inf=std::max(inf,row);
        }
        radiusScale=std::sqrt(one*inf);
        const auto norm=[](const Row& r){
            return std::sqrt(r[0]*r[0]+r[1]*r[1]+r[2]*r[2]);
        };
        pixelScale=radiusScale*std::max(120.f*(norm(p[0])+1),200.f*(norm(p[1])+1));
        for(unsigned i=0;i<4;++i)depth[i]=-u.palette.position[2][i];
    }
    bool distant(const Patch& p)const{
        const auto& c=p.center;
        const float nearest=depth[3]+depth[0]*c[0]+depth[1]*c[1]+depth[2]*c[2]-radiusScale*p.radius;
        // The surface error is an estimate. Validate temporal behavior and
        // appearance on hardware before moving this into a shipping path.
        return pixelScale>0&&std::isfinite(pixelScale)&&std::isfinite(nearest)&&
               nearest>800.f&&p.error*pixelScale < 2.f*nearest;
    }
};

struct Selection {
    static constexpr unsigned capacity=16384;
    std::uint16_t index[capacity]{};
    static bool valid(const Recipe& r){
        if(!r.mesh||!r.vertices||r.vertices>capacity||!r.indices||r.indices%3||r.indices>65535||
           !r.patches||!r.moves||!r.moveCount||!r.patchCount||r.moveCount>r.vertices||
           r.patchCount>r.moveCount)return false;
        unsigned cursor=0;
        for(unsigned i=0;i<r.patchCount;++i){
            const auto& p=r.patches[i];
            if(p.begin!=cursor||!p.count||p.count>r.moveCount-cursor||
               !(p.radius>=0&&p.error>=0&&std::isfinite(p.radius)&&std::isfinite(p.error)))return false;
            for(float c:p.center)if(!std::isfinite(c))return false;
            cursor+=p.count;
        }
        if(cursor!=r.moveCount)return false;
        for(unsigned i=0;i<cursor;++i){
            const auto m=r.moves[i];
            if(m.from>=r.vertices||m.to>=r.vertices||m.from==m.to)return false;
        }
        return true;
    }
    unsigned select(const Recipe& r,const View& v){
        unsigned count=0;
        for(unsigned i=0;i<r.patchCount;++i){
            const auto& p=r.patches[i];
            if(!v.distant(p))continue;
            if(!count)for(unsigned n=0;n<r.vertices;++n)index[n]=std::uint16_t(n);
            for(unsigned j=p.begin;j<p.begin+p.count;++j){
                const auto move=r.moves[j];index[move.from]=move.to;
            }
            count+=p.count;
        }
        return count;
    }
    // Use clip codes of the surviving vertices. Keep the source order.
    unsigned compact(std::uint16_t* out,const std::uint16_t* src,unsigned size,
                     const std::uint8_t* outside=nullptr)const{
        unsigned used=0;
        for(unsigned i=0;i<size;i+=3){
            const auto a=index[src[i]],b=index[src[i+1]],c=index[src[i+2]];
            if(a==b||b==c||a==c)continue;
            if(outside&&(outside[a]&outside[b]&outside[c]))continue;
            out[used++]=a;out[used++]=b;out[used++]=c;
        }
        return used;
    }
};
}
