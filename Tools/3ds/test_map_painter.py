"""Compare the actual compiled map raster routines on synthetic native data."""
from pathlib import Path
import subprocess
import tempfile

SOURCE=Path(__file__).resolve().parents[2]/'Source'


def section(text,begin,end):
    start=text.index(begin)
    return text[start:text.index(end,start)]


def main():
    code=(SOURCE/'src/d/d_map_path.cpp').read_text()
    text=r'''
#define DUSK_GAME_DIAGNOSTICS 1
#include "map_span.hpp"
#include "map_base.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#include <new>
using u8=std::uint8_t;using u16=std::uint16_t;using s32=std::int32_t;using f32=float;
constexpr int GX_TF_I4=0,GX_TF_I8=1;
struct ResTIMG{
    int format=0,width=16,height=16,imageOffset=16;
    unsigned char image[256]{};
};
static_assert(offsetof(ResTIMG,image)==16);
struct MapPlane{u8* pixels;u16 width,height;};
struct {MapPlane* plane;} s_mapPaint;
const ResTIMG* s_mapIcons[7]{};
''' + section(code,'enum MapShadeMode','MapPlane* mapPlaneOf') + \
          section(code,'int mapTexel(','bool mapPosition(') + \
          section(code,'void mapSegment(','void mapLineStrip(') + \
          section(code,'void mapPoint(','}  // namespace') + r'''
int main(){
    ResTIMG icon; s_mapIcons[6]=&icon;
    auto& profile=dusk::native::map_span::trial;
    profile.requested=true;
    for(unsigned i=0;i<256;++i)icon.image[i]=u8(85*i+3);
    unsigned checked=0;
    for(unsigned trial=0;trial<96;++trial){
        unsigned seed=trial/8;
        if(trial%8==4)icon.image[0]^=0xff;
        const u16 side=seed%2?144:216;
        auto render=[&](unsigned mode,bool fast){
            std::vector<u8> plane(side*side,4);
            MapPlane image{plane.data(),side,side};
            s_mapPaint.plane=&image;
            profile.enabled=fast;
            base::totals.mode=mode;
            mapBaseCache.begin();
            std::mt19937 g(seed);
            auto coord=[&](){return (int(g()%2304)-320)*.125f;};
            for(unsigned i=0;i<60;++i){
                const float x[3]={coord(),coord(),coord()},y[3]={coord(),coord(),coord()};
                const MapShade flat{MAP_DIRECT,u8(g()),0,0,nullptr};
                mapRasterTriangle(x,y,nullptr,nullptr,flat);
                mapSegment(x[0],y[0],x[2],y[2],int(i%45+2),flat.c0);
                mapPoint(x[1],y[1],80,{MAP_DECORATION,0,flat.c0,0,&icon});
                if(trial%8==7 && i==30){
                    const float tx[]={0,.2f,.9f},ty[]={0,.3f,.2f};
                    mapRasterTriangle(x,y,tx,ty,{MAP_COMPARE,0,21,9,&icon});
                }
            }
            mapBaseCache.finish();
            // Cursor-like changing overlay. It cannot enter the cached pixels.
            mapPoint(float(32+trial),30,64,{MAP_COMPARE,0,12,7,&icon});
            s_mapPaint.plane=nullptr;
            return plane;
        };
        auto expected=render(0,false);
        assert(expected==render(0,true));
        assert(expected==render(2,true));
        assert(expected==render(1,true));
        checked+=expected.size()*3;
    }
    const auto& counts=base::totals;
    assert(counts.unsupported&&counts.hits&&counts.verified&&!counts.mismatch&&profile.spans);
    std::printf("PASS %u map pixels, %u hits, %u fresh comparisons, %u fallbacks\n",
                checked,counts.hits,counts.verified,counts.unsupported);
}
'''
    with tempfile.TemporaryDirectory(prefix='map-painter-') as tmp:
        src=Path(tmp)/'painter.cpp'
        src.write_text(text)
        binary=src.with_suffix('')
        subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror','-O2','-ffp-contract=off',
                        '-fsanitize=address,undefined','-I',SOURCE/'platforms/3ds/runtime',src,'-o',binary],check=True)
        subprocess.run([binary],check=True,timeout=100)


if __name__=='__main__':main()
