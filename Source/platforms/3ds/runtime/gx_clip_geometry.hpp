#pragma once
#include "gx_gpu_geometry.hpp"
#include "gx_pica_math.hpp"
#include "stereo.hpp"
#include "stereo_math.hpp"
#include <algorithm>
#include <cmath>
#include <span>

namespace dusk::native::gx {
// CPU geometry reaches the colour shader in homogeneous clip space.
// Rejecting a triangle with a bad projector divisor is legal only if both
// eyes miss it. Use the same row as the guard's second draw, including
// the Z term needed when clipping interpolates the camera-space position.
struct ClipEye {
    using Position=std::array<float,4>;
    float z{},w{};
    static ClipEye forProjection(const std::array<float,16>& projection,stereo::Eye eye){
        float a,b;
        if(!eye.separation||!stereo::clipPerspective(projection.data(),a,b))return {};
        const auto y=stereo::leftClipRow({0,1,0,0},{0,0,1,0},{0,0,0,1},
                                         eye.separation,eye.convergence,a,b);
        return {y.z,y.w};
    }
    static ClipEye current(const std::array<float,16>& projection){
        return stereo::frameActive()?forProjection(projection,stereo::eye()):ClipEye{};
    }
    bool shifted()const{return z!=0||w!=0;}
    bool left(const Position& p,Position& out)const{
        out=p;
        // If cancellation would consume the 1/16 clipping allowance,
        // decline the proof. Keep intermediate products in float24 range.
        const auto usable=[](float n){return n==0||(std::abs(n)>=0x1p-62f&&std::abs(n)<0x1p63f);};
        const float dz=z*p[2],dw=w*p[3];
        if(!usable(z)||!usable(w)||!usable(dz)||!usable(dw))return false;
        out[1]=(p[1]+dz)+dw;
        const float magnitude=std::abs(p[1])+std::abs(dz)+std::abs(dw);
        return usable(out[1])&&magnitude<0x1p63f&&magnitude<=16*std::max(std::abs(out[1]),std::abs(p[3]));
    }
    unsigned sharedSides(const Position& p)const{
        const unsigned right=picaClipSideMask(p);
        if(!right||!shifted())return right;
        Position q;
        return left(p,q)?right&picaClipSideMask(q):0;
    }
    bool outsideLeft(const Position& a,const Position& b,const Position& c)const{
        if(!shifted())return true; // caller already proved the unshifted triangle
        Position x,y,z0;
        if(!left(a,x)||!left(b,y)||!left(c,z0))return false;
        return (picaClipSideMask(x)&picaClipSideMask(y)&picaClipSideMask(z0))||
               picaTriangleOutsideSides(x,y,z0);
    }
};
// A same-sign, nonzero homogeneous w makes every projected triangle a convex
// combination of its divided vertices. If every vertex is beyond the same
// screen edge, no color/depth sample can be reached even with GX clipping off.
// Keep a 1/16 NDC margin (7.5/12.5 physical pixels) beyond the full
// framebuffer. This exceeds float24 rounding and the raster sample footprint.
// Mixed signs, camera-plane points, nonfinite values and ambiguous geometry
// remain unproved. Positions already include the original viewport and tilt.
// Camera clipping discards strictly negative-w triangles. This also defines
// an explicit compatibility policy when original GX clipping is disabled;
// it does not claim to reproduce GX's undefined near-camera raster behavior.
inline bool proveBehindCamera(std::span<const GpuVertex> vertices) {
    if(vertices.empty())return false;
    for(const auto& vertex:vertices){
        for(float value:vertex.position)if(!std::isfinite(value))return false;
        if(vertex.position[3]>=-1e-6f)return false;
    }
    return true;
}
inline bool proveNoScreenCoverage(std::span<const GpuVertex> vertices,ClipEye eye={}) {
    if(vertices.empty())return false;
    const bool negative=vertices.front().position[3]<0;
    unsigned common=15;
    for(const auto& vertex:vertices){
        const auto& p=vertex.position;
        for(float value:p)if(!std::isfinite(value))return false;
        if(p[3]==0||(p[3]<0)!=negative)return false;
        const float limit=1.0625f*std::abs(p[3]);
        if(!std::isfinite(limit)||limit==0)return false;
        const float x=negative?-p[0]:p[0],y=negative?-p[1]:p[1];
        const unsigned outside=(x>limit?1u:0u)|(x<-limit?2u:0u)|
            (y>limit?4u:0u)|(y<-limit?8u:0u);
        common&=outside;
        if((common&12)&&eye.shifted()){
            ClipEye::Position q;
            if(!eye.left(p,q))common&=3;
            else{
                const float shifted=negative?-q[1]:q[1];
                common&=3u|(shifted>limit?4u:0u)|(shifted<-limit?8u:0u);
            }
        }
        if(!common)return false;
    }
    return common!=0;
}
}
