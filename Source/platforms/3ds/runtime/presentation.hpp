#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
namespace dusk::native::presentation {
// Latch before queue admission. Never read mutable menu state on the draw worker.
inline bool classic{}, unlocked{}, requested{}, paired{};
// Two eyes may have a second picture too (stereo_rate.hpp): the tick has time for it.
inline bool bothEyes{};
// The second image of a pair may start while the game's logic runs. Written at
// boot only (replay-ahead-off.txt).
inline bool ahead{};
inline unsigned displayed{};
// Written only at the two joined edges of the title's item pass.
inline bool logo{};
// Pictures left in which the logo keeps its own pose: a button takes it from
// the start of its animation to the end, and halfway between it is gigantic.
inline unsigned logoCut{};
struct Camera {
    float view[3][4]{};
    bool known{}, moving{};
    float halfway[3][4]{};
    // On a catch-up frame the GPU gets only the current pose. Keep its
    // camera alongside the recorded bones so the next 1-tick frame can
    // interpolate immediately. A camera cut still invalidates the pair.
    bool request(const float (*now)[4], unsigned ticks) {
        const bool continuous = sample(now);
        return continuous && ticks == 1;
    }
    // The receiver triangles are in this frame's view, displayed through
    // halfway. Transform the blended skeleton back to the receiver space
    // before projecting it into the atlas. The camera must act only once.
    float receiver[3][4]{};
    bool invertHalfway() {
        const auto& m=halfway;
        for(int i=0;i<3;++i) {
            const int j=(i+1)%3, k=(i+2)%3;
            for(int x=0;x<3;++x)
                receiver[x][i]=m[j][(x+1)%3]*m[k][(x+2)%3]-m[j][(x+2)%3]*m[k][(x+1)%3];
        }
        const float det=m[0][0]*receiver[0][0]+m[0][1]*receiver[1][0]+m[0][2]*receiver[2][0];
        if(!(det>0.5f && det<1.5f))return false;
        const float scale=1.f/det;
        for(auto& r:receiver) {
            for(int i=0;i<3;++i)r[i]*=scale;
            r[3]=-(r[0]*m[0][3]+r[1]*m[1][3]+r[2]*m[2][3]);
        }
        return true;
    }
    // Map current view-space positions into the previous camera, then
    // interpolate. Discard history at cuts, reloads and discontinuities.
    bool sample(const float (*now)[4]) {
        if (!now) { known=false; return false; }
        moving=known && std::memcmp(view,now,sizeof view)!=0;
        bool valid=known;
        for(int i=0;i<3;++i) {
            float delta=view[i][3];
            for(int j=0;j<3;++j) {
                float dot=0;
                for(int k=0;k<3;++k) dot+=view[i][k]*now[j][k];
                if(!std::isfinite(dot) || std::abs(dot-(i==j))>0.35f) valid=false;
                halfway[i][j]=(dot+(i==j))*0.5f;
                delta-=dot*now[j][3];
            }
            if(!std::isfinite(delta)||std::abs(delta)>120.f) valid=false;
            halfway[i][3]=delta*0.5f;
        }
        std::memcpy(view,now,sizeof(view));
        known=true;
        return valid && (!moving || invertHalfway());
    }
};
inline Camera camera;
}
