#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace dusk::pica::particles {
// Use only on the exceptional projected primitive, before publication.
// Keep the normal particle stream and the secondary mask coordinates intact.
inline bool needsClip(float s,float t){
    // Storage uses s * scaleU, 1 - t * scaleV. Both scales are at most 1.
    return !(std::abs(s)<=32768.f && std::abs(t)<=32767.f);
}
inline bool unsafeProjection(const float (*projection)[4],const Vertex& v){
    if(!projection)return false;
    const auto& uv=v.uv[0];
    if(needsClip(uv[0],uv[1]))return true;
    // The JPA coordinate producer returns two zeroes at a singular Q.
    // Preserve legitimate zero coordinates and handle the singular case.
    if(uv[0]!=0||uv[1]!=0)return false;
    const auto& m=projection[2];
    const auto& p=v.position;
    const float q=m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3];
    return !(std::abs(q)>1.e-6f);
}
struct Clipped {
    // Each of two depth planes can add at most one vertex to a triangle.
    std::array<Vertex,5> points{};
    unsigned count{};
    static constexpr std::array<std::uint16_t,9> fan{0,1,2,0,2,3,0,3,4};
    std::span<const std::uint16_t> indices()const{
        return std::span(fan).first(count>=3?(count-2)*3:0);
    }
};
inline double dot(const auto& row,const Vertex& v){
    const auto& p=v.position;
    return double(row[0])*p[0]+double(row[1])*p[1]+double(row[2])*p[2]+row[3];
}
inline double depth(const Matrix& vp,const Vertex& v,unsigned plane){
    // prepareCamera publishes right-handed clip depth in [-W,0].
    const auto z=dot(vp[2],v);
    return plane==0?dot(vp[3],v)+z:-z;
}
// Clip before the texture divide. A previously divided value on an
// invisible corner must never be interpolated across a visible fragment.
inline bool clipTriangle(const Matrix& vp,const float (*tex)[4],float scaleU,float scaleV,
                         const std::array<Vertex,3>& src,Clipped& out){
    out.count=0;
    if(!tex||!(scaleU>0&&scaleU<=1&&scaleV>0&&scaleV<=1))return false;
    Clipped work{};
    work.count=3;
    std::copy(src.begin(),src.end(),work.points.begin());
    for(unsigned plane=0;plane<2;++plane){
        if(work.count<3){out.count=0;return true;}
        out.count=0;
        auto append=[&](const Vertex& v){
            if(out.count>=out.points.size())return false;
            out.points[out.count++]=v;
            return true;
        };
        for(unsigned k=0;k<work.count;++k){
            const Vertex& a=work.points[(k+work.count-1)%work.count];
            const Vertex& b=work.points[k];
            const double da=depth(vp,a,plane),db=depth(vp,b,plane);
            if(!std::isfinite(da)||!std::isfinite(db))return false;
            if((da<0&&db>0)||(da>0&&db<0)){
                // Symmetric intersection gives the same result on both
                // sides of a shared edge. Keep boundary endpoints once.
                auto mix=[&](double x,double y){return (x*db-y*da)/(db-da);};
                Vertex v=a;
                for(unsigned j=0;j<3;++j)v.position[j]=float(mix(a.position[j],b.position[j]));
                for(unsigned j=0;j<4;++j)v.color[j]=std::uint8_t(std::clamp(
                    mix(a.color[j],b.color[j])+0.5,0.,255.));
                for(unsigned unit=1;unit<3;++unit)for(unsigned j=0;j<2;++j)
                    v.uv[unit][j]=float(mix(a.uv[unit][j],b.uv[unit][j]));
                const double q=dot(tex[2],v);
                if(!std::isfinite(q)||std::abs(q)<=1.e-6)return false;
                v.uv[0]={float(dot(tex[0],v)*scaleU/q),float(1.-dot(tex[1],v)*scaleV/q)};
                if(!append(v))return false;
            }
            if(db>=0&&!append(b))return false;
        }
        if(!plane)work=out;
    }
    if(out.count<3){out.count=0;return true;}
    for(unsigned k=0;k<out.count;++k)for(float c:out.points[k].uv[0])
        if(!(std::abs(c)<=32768.f))return false;
    return true;
}
}
