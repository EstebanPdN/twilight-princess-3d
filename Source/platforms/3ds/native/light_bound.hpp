#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <array>
#include <cmath>

// A point light's distance attenuation 1/(k0 + k1 d + k2 d^2) is the same
// at every vertex of a draw within a known bound when the light is far
// from the draw or barely attenuates. The game's room, sun and moon lights
// use a reference brightness of 0.99999 (d_kankyo.cpp), so their factor
// stays near one over a whole room. Such a light can take the unit path of
// the vertex program (position w = 0.5) with the factor folded into its
// colour, which skips the distance, the reciprocal and the multiply.
namespace dusk::pica::lightBound {
// Largest change of any lit colour component, per light (0.25 of a level).
inline constexpr float tolerance=1.f/1024;

// A sphere holding every vertex of a draw, in the view space of the draw's
// first palette matrix (the only matrix of a rigid mesh). The radius grows
// by the Frobenius norm of the 3x3 part, never below its largest stretch,
// plus a margin for rounding.
struct Sphere {std::array<float,3> centre{};float radius=-1;};
inline Sphere inView(const std::array<float,4>& model,const Palette& palette){
    Sphere s;
    if(!(model[3]>=0.f))return s;
    float norm=0;
    for(unsigned r=0;r<3;++r){
        const auto& row=palette.position[r];
        s.centre[r]=row[0]*model[0]+row[1]*model[1]+row[2]*model[2]+row[3];
        norm+=row[0]*row[0]+row[1]*row[1]+row[2]*row[2];
    }
    s.radius=model[3]*std::sqrt(norm)*(1+1.f/4096)+1.f/1024;
    if(!std::isfinite(s.radius)||!std::isfinite(s.centre[0]+s.centre[1]+s.centre[2]))s.radius=-1;
    return s;
}

// The factor to fold into the colour, or a negative value when the light
// must keep its per-vertex attenuation. `strongest` is the largest colour
// (and lit alpha) component the light adds.
inline float fixed(const std::array<float,3>& falloff,const std::array<float,3>& position,const Sphere& view,float strongest){
    const float k0=falloff[0],k1=falloff[1],k2=falloff[2];
    if(view.radius<0||!(k0>0.f&&k1>=0.f&&k2>=0.f)||!std::isfinite(k0+k1+k2)||!(strongest>=0.f))return -1.f;
    const float dx=position[0]-view.centre[0],dy=position[1]-view.centre[1],dz=position[2]-view.centre[2];
    const float d=std::sqrt(dx*dx+dy*dy+dz*dz);
    if(!std::isfinite(d))return -1.f;
    const float near=std::max(0.f,d-view.radius),far=d+view.radius;
    const float high=1.f/(k0+k1*near+k2*near*near),low=1.f/(k0+k1*far+k2*far*far);
    if(!std::isfinite(high)||!((high-low)*strongest<=2*tolerance))return -1.f;
    return (high+low)*.5f;
}
}
