#include "map_base.hpp"
#include <cassert>
#include <random>
#include <cstdio>

using namespace dusk::native::map_base;
int main(){
    Cache<24,96> c;
    Totals t{2};
    std::array<std::uint8_t,128> icon{};
    std::array<Triangle,32> commands{};
    std::mt19937 rng(4434);
    unsigned width=12,used=14,background=7;
    for(unsigned scene=0;scene<8000;++scene){
        if(scene%8==0){
            width=(rng()&1)?12:9;
            used=1+rng()%32;
            background=rng()%64;
            for(auto& cmd:commands){
                for(float& x:cmd.x)x=float(rng()%100);
                for(float& y:cmd.y)y=float(rng()%100);
                cmd.color=std::uint8_t(rng());
                cmd.uv=(rng()&1)?128:0;
            }
        }
        if(scene%8==2)icon[0]^=1;
        if(scene%8==4)std::swap(commands[0],commands[used-1]);
        if(scene%8==6)--used;
        std::array<std::uint8_t,96> direct{},cached{};
        direct.fill(background);cached=direct;
        t.mode=scene%2?1:2;
        auto paint=[&](auto& dst,const Triangle& cmd){
            unsigned k=(unsigned(cmd.x[0])+unsigned(cmd.y[2])*width)%(width*8);
            dst[k]=cmd.uv?std::uint8_t(icon[0]+cmd.color):cmd.color;
        };
        auto run=[&](const Triangle& cmd){paint(cached,cmd);};
        c.begin(cached.data(),width,8,t);
        for(unsigned i=0;i<used;++i){
            auto& cmd=commands[i];
            paint(direct,cmd);
            if(c.active){
                if(cmd.uv)c.texture(icon.data());
                if(scene%23==0 && i==5)c.abandon(run,t,false);
                else if(!c.append(cmd))c.abandon(run,t,true);
                else continue;
            }
            run(cmd);
        }
        c.finish(cached.data(),run,t);
        assert(cached==direct && !c.active && !t.mismatch);
        // Overlay after the base must not feed the next hit.
        cached[1]^=255;
    }
    assert(t.hits>0 && t.misses>0 && t.verified>0 && t.overflow>0 && t.unsupported>0);
    assert(t.started==t.hits+t.misses+t.overflow+t.unsupported);
    std::array<std::uint8_t,96> plane{};
    c.begin(plane.data(),13,8,t);assert(!c.active);
    plane[40]=1;c.begin(plane.data(),12,8,t);assert(!c.active);
    // Negative control. A stale saved pixel must not replace a fresh one.
    plane.fill(0);t.mode=2;
    auto one=[&](const Triangle&){plane[7]=2;};
    c.begin(plane.data(),12,8,t);assert(c.append({}));c.finish(plane.data(),one,t);
    c.image[7]=9;plane.fill(0);
    c.begin(plane.data(),12,8,t);assert(c.append({}));c.finish(plane.data(),one,t);
    assert(t.mismatch==1 && plane[7]==2 && !c.valid);
    std::puts("PASS 8000 base variations, order, clipping, texture and negative control");
}
