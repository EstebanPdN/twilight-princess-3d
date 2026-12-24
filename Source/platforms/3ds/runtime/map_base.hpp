#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace dusk::native::map_base {
// One ordered sequence of screen-space map triangles. No world pointers
// or borrowed textures survive a draw. Only the map's static path pass
// participates. Cursors, treasure, doors and the live palette run after it.
struct Triangle {
    float x[3],y[3];
    std::uint8_t color,uv;
    std::uint16_t reserved;
};
static_assert(sizeof(Triangle)==28);

struct Totals {
    unsigned mode{},started{},hits{},misses{},unsupported{},overflow{},verified{},mismatch{},longest{};
};

template<unsigned capacity=8192,unsigned pixels=216*216>
struct Cache {
    Triangle commands[capacity];
    std::uint8_t image[pixels];
    std::uint8_t cap[128];
    unsigned width{},height{},last{},count{};
    std::uint8_t background{};
    bool valid{},active{},match{},hasCap{},usesCap{};

    void begin(const std::uint8_t* plane,unsigned w,unsigned h,Totals& stats){
        active=false;
        if(!plane||!w||!h||w>pixels/h)return;
        for(unsigned i=1;i<w*h;++i)if(plane[i]!=plane[0])return;
        ++stats.started;
        match=valid && width==w && height==h && plane[0]==background;
        valid=false;active=true;usesCap=false;count=0;
        width=w;height=h;background=plane[0];
    }
    // A map decoration has one immutable 16x16 I4 cap. Copy its full
    // contents the first time it is referenced in this synchronous pass.
    void texture(const void* data){
        if(usesCap)return;
        usesCap=true;
        if(!hasCap||std::memcmp(cap,data,sizeof cap)){
            match=false;
            std::memcpy(cap,data,sizeof cap);
        }
    }
    bool append(const Triangle& t){
        if(count>=capacity)return false;
        if(!match||count>=last||std::memcmp(&commands[count],&t,sizeof t)){
            match=false;
            std::memcpy(&commands[count],&t,sizeof t);
        }
        ++count;
        return true;
    }
    template<class Render> void replay(Render render){
        active=false;
        for(unsigned i=0;i<count;++i)render(commands[i]);
    }
    template<class Render> void abandon(Render render,Totals& stats,bool full){
        if(full)++stats.overflow;else ++stats.unsupported;
        valid=false;replay(render);
    }
    template<class Render> void finish(std::uint8_t* plane,Render render,Totals& stats){
        if(!active)return;
        active=false;
        if(count>stats.longest)stats.longest=count;
        const unsigned bytes=width*height;
        if(match && last==count && hasCap==usesCap){
            ++stats.hits;
            if(stats.mode==2){
                // Validation mode always shows a fresh rendering.
                replay(render);++stats.verified;
                if(std::memcmp(plane,image,bytes))++stats.mismatch;
            }else std::memcpy(plane,image,bytes);
        }else{
            ++stats.misses;
            replay(render);
            std::memcpy(image,plane,bytes);
        }
        valid=stats.mismatch==0;last=count;hasCap=usesCap;
    }
};
#if defined(DUSK_GAME_DIAGNOSTICS)
inline Totals totals;
#endif
}
