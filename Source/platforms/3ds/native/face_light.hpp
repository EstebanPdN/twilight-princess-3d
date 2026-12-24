#pragma once
#include "contracts.hpp"
#include <algorithm>

namespace dusk::pica::face_light {
// Slots may be shared by several parts. Never redistribute light on a
// mixed slot (e.g. an eye reflection sampling an extra texture).
constexpr unsigned skin=64, other=128;
constexpr bool enabled(unsigned flags){return (flags&(skin|other))==skin;}

// On the handheld the unlit side of a face can collapse into the same
// shadow as the eye socket. Soften the diffuse response in high contrast
// rigs. Use the actual distant key colour, not a fixed skin colour. Limit
// the added irradiance and reduce direct gain so the lit side stays lit
// without adding the full fill to highlights. No alpha or TEV changes.
inline bool apply(DrawUniforms& u){
    if(!u.lit || (u.channelMask&8) || u.pointCount<2 || u.pointCount>u.points.size())return false;
    const PointLight* key=nullptr;
    float high=0,low=0;
    unsigned far=0;
    for(unsigned n=0;n<u.pointCount;++n){
        const auto& l=u.points[n];
        if(l.spot() || l.falloff[0]!=1.f || l.falloff[2]<0.f)continue;
        const auto& p=l.position;
        // Daylight and skylight are placed at a distance of 80000.
        // Ignore lamps attached to the player or props.
        const float d2=p[0]*p[0]+p[1]*p[1]+p[2]*p[2];
        // GX_DA_STEEP can encode a tiny quadratic coefficient even
        // for the daylight pair. Bound actual attenuation instead.
        if(d2<40000.f*40000.f || l.falloff[1]!=0.f || l.falloff[2]*d2>.01f)continue;
        const float intensity=std::max({l.color[0],l.color[1],l.color[2]});
        if(!(intensity>0.f))continue;
        ++far;
        if(intensity>high){low=high;high=intensity;key=&l;}
        else low=std::max(low,intensity);
    }
    if(far<2 || !key)return false;
    const auto& a=u.ambient;
    const float contrast=high-low-std::max({a[0],a[1],a[2]});
    if(!(contrast>0.f))return false;
    // A fully saturated key made sunset shadows too red in the Metal
    // comparison. Scatter a third of its peak into the weaker channels.
    // The dominant channel keeps its original energy when fully lit.
    const float mix=std::min({contrast,.20f,.10f/high});
    for(unsigned c=0;c<3;++c)
        u.ambient[c]+=(key->color[c]+(high-key->color[c])/3.f)*mix;
    for(unsigned n=0;n<u.pointCount;++n)
        for(float& c:u.points[n].color)c*=1.f-mix;
    return true;
}
}
