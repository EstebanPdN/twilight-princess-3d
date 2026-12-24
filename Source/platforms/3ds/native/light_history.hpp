#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace dusk::pica::light_history {
// Screening only. Never consumed by a draw or by the resource manager.
// A point's colour can change without affecting its diffuse factor.
// Count the work (submitted indices x lights), not distinct vertices.
using Vec=std::array<float,3>;
using Axes=std::array<Vec,3>;
inline float dot(const Vec& a,const Vec& b){
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}
inline Vec cross(const Vec& a,const Vec& b){
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline bool normalize(Vec& v){
    const float q=dot(v,v);
    if(!(q>1.e-12f&&q<1.e20f))return false;
    const float inverse=1.f/std::sqrt(q);
    for(auto& x:v)x*=inverse;
    return true;
}
inline Vec project(const Axes& axes,const Vec& v){
    return {dot(axes[0],v),dot(axes[1],v),dot(axes[2],v)};
}
inline bool close(const Vec& a,const Vec& b,float bound){
    for(unsigned i=0;i<3;++i)
        if(!(std::fabs(a[i]-b[i])<=bound+std::fabs(a[i])*(1.f/32768)))return false;
    return true;
}
struct Local {
    Axes position,normal;
    std::array<Vec,ordinaryLights> lights,falloff;
    unsigned points{};
    bool make(const DrawUniforms& u){
        const auto& p=u.palette;
        auto column=[](const auto& m,unsigned i)->Vec{return {m[0][i],m[1][i],m[2][i]};};
        Axes axes;
        axes[0]=column(p.position,0);
        if(!normalize(axes[0]))return false;
        axes[2]=cross(axes[0],column(p.position,1));
        if(!normalize(axes[2]))return false;
        axes[1]=cross(axes[2],axes[0]);
        // A common positive factor on all the normal rows cancels at
        // normalization in the shader. Retain relative scales and signs.
        const auto first=column(p.normal,0);
        const auto n=dot(first,first);
        if(!(n>1.e-12f&&n<1.e20f))return false;
        const float scale=1.f/std::sqrt(n);
        for(unsigned i=0;i<3;++i){
            position[i]=project(axes,column(p.position,i));
            normal[i]=project(axes,column(p.normal,i));
            for(auto& x:normal[i])x*=scale;
        }
        const auto translation=column(p.position,3);
        points=u.pointCount;
        for(unsigned i=0;i<points;++i){
            const auto& light=u.points[i];
            if(light.spot())return false;
            Vec v=light.position;
            for(unsigned j=0;j<3;++j)v[j]-=translation[j];
            lights[i]=project(axes,v);
            falloff[i]=light.falloff;
        }
        return true;
    }
    bool similar(const Local& b)const{
        if(points!=b.points)return false;
        for(unsigned i=0;i<3;++i)
            if(!close(position[i],b.position[i],.0001f)||!close(normal[i],b.normal[i],.0001f))return false;
        for(unsigned i=0;i<points;++i)
            if(falloff[i]!=b.falloff[i]||!close(lights[i],b.lights[i],.02f))return false;
        return true;
    }
};
struct Raw {
    std::array<Row,3> position,normal;
    std::array<Vec,ordinaryLights> lights;
    void read(const DrawUniforms& u){
        std::copy_n(u.palette.position.begin(),3,position.begin());
        std::copy_n(u.palette.normal.begin(),3,normal.begin());
        for(unsigned i=0;i<u.pointCount;++i)lights[i]=u.points[i].position;
    }
    bool exact(const DrawUniforms& u)const{
        if(std::memcmp(position.data(),u.palette.position.data(),sizeof position)||
           std::memcmp(normal.data(),u.palette.normal.data(),sizeof normal))return false;
        for(unsigned i=0;i<u.pointCount;++i)
            if(std::memcmp(lights[i].data(),u.points[i].position.data(),sizeof(Vec)))return false;
        return true;
    }
};
struct Entry {
    Local origin;
    Raw raw;
    std::uint64_t frame;
    unsigned mesh,material,age,zone;
};
struct Stats {
    unsigned zone{},frames{},draws{},conflicts{};
    std::uint64_t all{},rigid{},eligible{},exact{},similar{},longRun{},four{};
    void add(const Stats& b){
        ++frames;draws+=b.draws;conflicts+=b.conflicts;
        all+=b.all;rigid+=b.rigid;eligible+=b.eligible;exact+=b.exact;
        similar+=b.similar;longRun+=b.longRun;four+=b.four;
    }
};
struct Trial {
    static constexpr unsigned count=512;
    OwnedArray<Entry> entries;
    Stats current;
    std::array<Stats,8> groups{};
    unsigned zone{};
    bool requested{};
    void start(){
        requested=true;
        entries.reset(count);
    }
    // Called after the previous queue has drained and before the next draw.
    void begin(unsigned which){
        zone=which;current={};
    }
    void observe(unsigned mesh,unsigned material,std::uint64_t frame,unsigned indices,
                 bool rigid,const DrawUniforms& u){
        if(!zone||!entries.size()||!u.lit||!u.pointCount||u.pointCount>ordinaryLights)return;
        const std::uint64_t terms=std::uint64_t(indices)*u.pointCount;
        ++current.draws;current.all+=terms;
        if(!rigid||u.warpCount||u.motionWidth||u.palette.count!=1)return;
        current.rigid+=terms;
        Local local{};
        if(!local.make(u))return;
        current.eligible+=terms;
        auto& prior=entries[(mesh*2654435761u+material*2246822519u)>>(32-9)];
        if(prior.age && prior.zone==zone && prior.frame==frame)++current.conflicts;
        if(prior.age && prior.zone==zone && prior.mesh==mesh&&prior.material==material&&
           prior.frame+1==frame && prior.origin.similar(local)){
            ++prior.age;current.similar+=terms;
            if(prior.raw.exact(u))current.exact+=terms;
            if(prior.age>=30){
                current.longRun+=terms;
                if(u.pointCount<=4)current.four+=terms;
            }
        }else{
            prior.age=1;prior.zone=zone;prior.mesh=mesh;prior.material=material;prior.origin=local;
        }
        prior.raw.read(u);
        prior.frame=frame;
    }
    // The game thread closes the sample after finishDrawQueuePicture.
    void end(){
        if(zone)for(auto& g:groups)if(!g.zone||g.zone==zone){g.zone=zone;g.add(current);break;}
        zone=0;
    }
};
static_assert(sizeof(Entry)*Trial::count<=224u*1024u);
#if defined(DUSK_GAME_DIAGNOSTICS)
inline Trial trial;
#endif
}
