#pragma once
#include <algorithm>
#include <cmath>
#include <cstdlib>

// The two sticks as the fishing rod takes them (d_a_mg_rod.cpp).
namespace dusk::native::fishing {
struct Stick {float x{},y{};};
// The C-Stick without the camera's options: its speed, its inverted axes and
// the turned left and right are for the view, and a rod that takes them
// cannot be pulled all the way back at a low speed.
inline Stick physical{};
// Raw circlePosition units, by the clamps the game's own sticks go through
// (pad_mapping.cpp, pad_clamp.cpp): nothing under 15, all of it from 59 on.
inline float scale(int raw) {
    const int value=std::min(std::abs(raw),156)*127/156;
    const float out=value<=15?0.f:std::min((value-15)/44.f,1.f);
    return raw<0?-out:out;
}
// Where the Circle Pad does nothing but this, it is the rod as well.
enum class Use {none, // Link walks, steers the canoe or works the line with it.
                pull, // The rod waits: down raises it, letting go casts.
                fight}; // A fish is on: down pulls, left and right lead it.
struct Rod {
    bool pulled{};
    // Left and right turn Link while the rod waits, so a pull has to begin
    // towards down. It then lasts until the pad is back up: sliding round to
    // the side must not end it at once, for that would cast.
    Stick take(Use use,Stick c,Stick pad) {
        const float down=-pad.y;
        if(use==Use::none||down<.1f)pulled=false;
        else if(use==Use::fight||down>=.3f&&down>=.6f*std::fabs(pad.x))pulled=true;
        if(!pulled)return c;
        c.y=std::min(c.y,pad.y);
        if(use==Use::fight&&std::fabs(pad.x)>std::fabs(c.x))c.x=pad.x;
        return c;
    }
};
}
