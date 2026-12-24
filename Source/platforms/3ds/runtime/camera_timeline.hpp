#pragma once
#include <cstdint>

namespace dusk::native {
// The painter consumes the lists of the preceding drawing tick. One
// picture may advance the game by several logic ticks. Do not infer a
// tick by subtracting a fixed number from a presentation counter.
struct CameraTimeline {
    struct Mark {const void* buffer{};unsigned picture{},tick{};};
    Mark marks[4]{};
    unsigned next{},painting{},submitted{};
    void prepare(unsigned tick){next=tick;}
    void startPicture(){painting=next;next=0;}
    void submit(const void* buffer,unsigned picture){
        submitted=picture;
        marks[picture%4]={buffer,picture,painting};
        painting=0;
    }
    Mark lookup(const void* buffer)const{
        if(!buffer)return {};
        // Match the actual address returned after the GPU barrier. A
        // reused address with no new camera invalidates its older label.
        for(unsigned n=0;n<4&&n<submitted;++n){
            const unsigned wanted=submitted-n;
            const auto& m=marks[wanted%4];
            if(m.picture==wanted&&m.buffer==buffer)return m;
        }
        return {};
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS) && defined(DUSK_PICA_GAME_DRAW)
inline CameraTimeline cameraTimeline;
#endif
}
