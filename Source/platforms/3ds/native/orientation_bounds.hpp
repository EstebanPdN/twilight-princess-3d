#pragma once
// Offline only. Single rigid, positive-handed view; no live material overrides.
#include "contracts.hpp"
#include <algorithm>
#include <cmath>

namespace dusk::pica::orientation {
using Vec=std::array<double,3>;
using Point=std::array<float,3>;
inline Vec vector(const Point& p){return {p[0],p[1],p[2]};}
inline Vec sub(Vec a,Vec b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline Vec cross(Vec a,Vec b){
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline double dot(Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline double length(Vec v){return std::sqrt(dot(v,v));}

inline bool opaque(const Material& m){
    const auto& b=m.customBlend;
    return (m.cull==Cull::front||m.cull==Cull::back)&&m.route==Route::main&&!m.fogAfter&&
        m.alpha==Compare::always&&m.depthTest&&m.depthWrite&&m.colorWrite&&m.depth==Compare::greaterEqual&&
        (m.blend==Blend::opaque||(m.blend==Blend::custom&&
        b.color==BlendEquation::add&&b.alpha==BlendEquation::add&&
        b.colorSource==BlendFactor::one&&b.alphaSource==BlendFactor::one&&
        b.colorDestination==BlendFactor::zero&&b.alphaDestination==BlendFactor::zero));
}

struct Camera {
    Vec eye{};
    double nearGuard{};
    explicit Camera(const DrawUniforms& u){
        const auto& p=u.viewProjection;
        if(u.motionWidth||u.warpCount||u.sceneSnapshot||u.depthSnapshot||u.projective.enabled||
           p[0]!=Row{p[0][0],0,0,0}||p[1]!=Row{0,p[1][1],0,0}||
           p[2][0]!=0||p[2][1]!=0||p[3]!=Row{0,0,-1,0}||
           !(p[0][0]>0&&p[1][1]>0&&p[2][2]<0&&p[2][3]<0))return;
        for(auto r:p)for(float f:r)if(!std::isfinite(f))return;
        const auto& m=u.palette.position;
        Vec r[3];
        for(unsigned i=0;i<3;++i){
            for(float f:m[i])if(!std::isfinite(f))return;
            r[i]={m[i][0],m[i][1],m[i][2]};
            if(std::abs(dot(r[i],r[i])-1)>1e-5)return;
            for(unsigned j=0;j<i;++j)if(std::abs(dot(r[i],r[j]))>1e-5)return;
        }
        const double det=dot(r[0],cross(r[1],r[2]));
        if(!(det>.99998))return;
        for(unsigned i=0;i<3;++i){
            auto column=cross(r[(i+1)%3],r[(i+2)%3]);
            for(unsigned j=0;j<3;++j)eye[j]-=column[j]*m[i][3]/det;
        }
        // DLPROJ depth interval -w < z < 0. Keep at least twice the near distance.
        nearGuard=std::max(2.,-2.*p[2][3]/(1.-p[2][2]));
    }
};

constexpr unsigned triangles=8;
struct Cone {
    Point center{},axis{};
    float radius{},spread=2;
    bool valid()const{return spread>=0&&spread<1&&radius>0&&std::isfinite(radius);}
    // For unit face normal n and any face point a, the deviation of
    // n.(eye-a) from axis.(eye-center) is <= spread*distance + radius.
    // A further 1% retains grazing faces. Zero always means keep.
    int sign(const Camera& c)const{
        if(!valid()||!(c.nearGuard>0))return 0;
        const Vec v=sub(c.eye,vector(center));
        const double d=length(v),s=dot(vector(axis),v);
        if(!(d>radius+c.nearGuard)||!std::isfinite(s))return 0;
        const double margin=(spread+.01)*d+1.01*radius+.01;
        return s>margin?1:s< -margin?-1:0;
    }
};
static_assert(sizeof(Cone)==32);

inline Cone bound(std::span<const Vertex> vertices,std::span<const std::uint16_t> indices){
    if(indices.size()!=3*triangles)return {}; // preserve tails
    Vec normals[triangles],sum{},lo{},hi{};
    for(unsigned i=0;i<indices.size();++i){
        if(indices[i]>=vertices.size())return {};
        auto a=vector(vertices[indices[i]].position);
        for(unsigned k=0;k<3;++k){
            if(!std::isfinite(a[k]))return {};
            lo[k]=i?std::min(lo[k],a[k]):a[k];
            hi[k]=i?std::max(hi[k],a[k]):a[k];
        }
        if(i%3!=2)continue;
        auto b=sub(vector(vertices[indices[i-2]].position),a);
        auto c=sub(vector(vertices[indices[i-1]].position),a);
        auto n=cross(b,c);
        const double area=length(n);
        if(!(area>1e-6*std::max({1.,dot(b,b),dot(c,c),dot(sub(b,c),sub(b,c))})))return {};
        for(unsigned k=0;k<3;++k)sum[k]+=(normals[i/3][k]=n[k]/area);
    }
    const double l=length(sum);
    if(!(l>1e-5))return {};
    Cone out;
    for(unsigned k=0;k<3;++k){
        out.axis[k]=float(sum[k]/l);
        out.center[k]=float((lo[k]+hi[k])*.5);
    }
    // Measure against the stored (rounded) center and axis, round bounds out.
    double radius=0,spread=0;
    for(auto i:indices)radius=std::max(radius,length(sub(vector(vertices[i].position),vector(out.center))));
    for(auto n:normals)spread=std::max(spread,length(sub(n,vector(out.axis))));
    out.radius=std::nextafter(float(radius),INFINITY);
    out.spread=std::nextafter(float(spread+1e-7),INFINITY);
    return out;
}

// Independent signed area in logical screen space. Propagate absolute product
// margins through both matrices, the divide and the two products of the area.
// This is a deliberately padded host model, not a PICA precision guarantee.
struct Screen {double x,y,ex,ey;};
inline bool project(const DrawUniforms& u,const Point& a,double nearGuard,Screen& out){
    double v[4]={0,0,0,1},e[4]{},clip[4]{},err[4]{};
    for(unsigned i=0;i<3;++i){
        const auto& m=u.palette.position[i];
        v[i]=m[3];e[i]=std::abs(m[3]);
        for(unsigned j=0;j<3;++j){
            double term=double(m[j])*a[j];
            v[i]+=term;e[i]+=std::abs(term);
        }
        e[i]=e[i]/512+.01;
    }
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){
        double m=u.viewProjection[i][j];
        clip[i]+=m*v[j];
        err[i]+=std::abs(m)*(e[j]+(std::abs(v[j])+e[j])/512);
    }
    const double w=clip[3],low=w-err[3];
    if(!(nearGuard>0&&low>nearGuard&&clip[2]+err[2]<0&&clip[2]-err[2]>-low&&
         std::abs(clip[0])+err[0]<low&&std::abs(clip[1])+err[1]<low))return false;
    out.x=clip[0]/w;out.y=clip[1]/w;
    // One sixteenth of a pixel at 400x240 in addition to the matrix margins.
    out.ex=(err[0]+std::abs(out.x)*err[3])/low+1./3200;
    out.ey=(err[1]+std::abs(out.y)*err[3])/low+1./1920;
    return true;
}
inline int oracle(const DrawUniforms& u,const Camera& camera,const Point& a,const Point& b,const Point& c){
    Screen p,q,r;
    if(!project(u,a,camera.nearGuard,p)||!project(u,b,camera.nearGuard,q)||
       !project(u,c,camera.nearGuard,r))return 0;
    auto error=[](double x,double y,double dx,double dy){
        return std::abs(x)*dy+std::abs(y)*dx+dx*dy;
    };
    double x=q.x-p.x,y=q.y-p.y,z=r.x-p.x,w=r.y-p.y;
    double area=x*w-y*z;
    double margin=error(x,w,q.ex+p.ex,r.ey+p.ey)+error(y,z,q.ey+p.ey,r.ex+p.ex)+1e-10;
    return area>margin?1:area< -margin?-1:0;
}
}
