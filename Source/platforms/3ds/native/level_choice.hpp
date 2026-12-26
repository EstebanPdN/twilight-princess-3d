#pragma once
#include "contracts.hpp"
#include "level_map.hpp"
#include "../runtime/stereo_math.hpp"
#include <algorithm>
// Which of its lists of fewer triangles (level_map.hpp) a mesh is drawn with in
// the picture. Drawing side only.
//
// The size of a pixel is taken from the matrices of the draw itself, where the
// nearest point of the model may be. So a list never stands where a pixel is
// smaller than the list allows, however fast the camera or the model came. All
// else is to keep the changes out of sight: a model takes its next list one
// picture at a time, between going down and coming back lies a band, and one that
// came back stays for a while.
namespace dusk::pica::level_choice {
// The size a pixel counts as, 1 its own. Above it only in a picture with two eyes
// that the GPU does not finish in time (runtime/stereo_rate.hpp). The game thread
// writes it between two pictures, with the draw queue joined.
inline float coarser{1.f};
// The size of a pixel in the mesh's own units, at the nearest point its boxes may
// have under the draw's matrices; 0 from the camera's plane on, and in a picture
// without perspective. reach: how much nearer still other meshes may be.
inline float pixel(const DrawUniforms& u,std::span<const BoneBox> boxes,float reach){
    const auto& x=u.viewProjection[0];const auto& y=u.viewProjection[1];const auto& w=u.viewProjection[3];
    if(!native::stereo::perspective({w[0],w[1],w[2],w[3]})||boxes.size()>u.palette.count)return 0;
    const auto square=[](float a,float b,float c){return a*a+b*b+c*c;};
    float nearest=INFINITY,longest=0; // Squared: how far a unit of the mesh reaches in the view.
    for(unsigned n=0;n<boxes.size();++n){
        const auto& b=boxes[n];
        if(b.half[0]<0)continue;
        const Row* m=&u.palette.position[3*n];
        float at=w[0]*m[0][3]+w[1]*m[1][3]+w[2]*m[2][3]+w[3];
        for(unsigned c=0;c<3;++c){
            const float slope=w[0]*m[0][c]+w[1]*m[1][c]+w[2]*m[2][c];
            at+=slope*b.middle[c]-std::abs(slope)*b.half[c];
            longest=std::max(longest,square(m[0][c],m[1][c],m[2][c]));
        }
        nearest=std::min(nearest,at);
    }
    const float unit=std::sqrt(longest);
    nearest-=reach*unit;
    if(!(nearest>0)||!(longest>0)||nearest==INFINITY)return 0;
    // The picture is 240 pixels across by 400 up.
    return nearest/(unit*std::sqrt(std::max(14400*square(x[0],x[1],x[2]),40000*square(y[0],y[1],y[2]))));
}
// The level to draw where a pixel has this size: 0 the whole mesh, n the nth list.
// last: that of the last picture, or below 0 when the model was not in it.
inline unsigned next(std::span<const Level> levels,float pixel,int last){
    const auto fits=[&](unsigned n,float part){return !n||levels[n-1].error<=part*pixel;};
    unsigned n=unsigned(levels.size());
    if(last<0){while(!fits(n,.8f))--n;return n;}
    n=std::min(n,unsigned(last));
    if(!fits(n,.9f)){--n;while(!fits(n,1))--n;return n;} // More than one only where a pixel would be passed.
    return n<levels.size()&&fits(n+1,.8f)?n+1:n;
}
// The band does not hold where an animation brings a model nearer, or stretches a
// bone of it, again and again. So one that comes up a second time within `watch`
// pictures, eight seconds, goes down only once it could have for `rest` in a row,
// two: no change is left in a loop as long as that. The first time is free: the
// camera may just have turned past it. hold: up to `watch` what is left of the
// eight seconds, past it what is left of the two.
inline constexpr std::uint16_t rest=60,watch=240;
inline unsigned settle(unsigned level,int last,std::uint16_t& hold){
    if(last<0)hold=0;
    else if(level<unsigned(last))hold=hold?watch+rest:watch;
    else if(hold>watch){
        hold=level>unsigned(last)?hold-1:watch+rest;
        if(hold>watch)return unsigned(last);
    }else if(hold)--hold;
    return level;
}
// The level every model was last drawn with, by its instance; of one whose meshes
// go alone, by the mesh too. A set is eight places, and the one not drawn for the
// longest is given away: at worst a model chooses as if it had just come.
class Memory {
public:
    struct Entry {std::uint32_t instance{},mesh{},picture{};std::uint16_t level{},hold{};};
    // The place of a model; `picture` is not yet its picture when it has not
    // chosen in this one, and older than the last when it was not drawn there.
    Entry& of(std::uint32_t instance,std::uint32_t mesh,std::uint32_t picture){
        if(recent->instance==instance&&recent->mesh==mesh)return *recent;
        auto& set=sets[((instance>>2)+mesh*31u)*2654435769u>>25];
        recent=&set[0];
        for(auto& e:set){
            if(e.instance==instance&&e.mesh==mesh)return *(recent=&e);
            if(picture-e.picture>picture-recent->picture)recent=&e;
        }
        *recent={instance,mesh,picture-2,0};
        return *recent;
    }
private:
    std::array<std::array<Entry,8>,128> sets{};
    Entry* recent=&sets[0][0];
};
}
