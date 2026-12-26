#!/usr/bin/env python3
"""Exercise the MAP page's real touch and view routines at several display rates."""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
RUNTIME = ROOT / 'Source/platforms/3ds/runtime'


def main():
    source = (RUNTIME / 'companion_map_game.cpp').read_text()

    def section(start, end):
        a = source.index(start)
        return source[a:source.index(end, a)]

    code = r'''
#include "companion_map_model.hpp"
#include "map_focus.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
using namespace dusk::companion;
using namespace dusk::companion::maplayout;
struct Vec {float x,y,z;};
Vec player{};
namespace dMapInfo_n {
Vec getMapPlayerPos() {return player;}
int getMapPlayerAngleY() {return 0;}
}
unsigned long long now=0;
std::uint64_t mapTime() {return now;}
enum {Z2SE_SYS_ERROR,Z2SE_SY_CURSOR_ITEM,Z2SE_SY_CURSOR_OK};
void companionSound(int){}
struct Snapshot {struct {float pageT=1;} ui; MapSnapshot map;};
bool ooccooRequest(Snapshot&){return true;}
''' + section('constexpr float RATE_FAST', '// Pictures between two lists') + \
        section('struct ViewKey {', 'struct Ooccoo {') + r'''
struct State {
    View view;
    SavedView saved[SAVED_VIEWS];
    Bounds bounds;
    Pan pan;
    DungeonView dungeon;
    unsigned pictures=0;
    char stage[12]="ORDON";
    float cmPerUnit=1;
} gM;
''' + section('float quantize(', 'bool validRoom(') + \
        section('ViewKey viewKey(', 'void readField(') + \
        section('float sqX(', '}  // namespace') + \
        section('bool mapTouchDown(', 'void mapContextTap(') + r'''
void exercise(int hz,bool dungeon) {
    gM=State{};
    now=1234567890123ull;
    gM.bounds.add(-1440,-1440);
    gM.bounds.add(1440,1440);
    player={900,0,-850};
    Snapshot s;
    s.map.mode=dungeon?MapMode::dungeon:MapMode::field;
    s.map.dungeon=dungeon;
    auto& v=gM.view;
    auto frame=[&](bool marker=true,bool sameFloor=true,int floor=0){
        ++gM.pictures;
        updateView(viewKey(dungeon,floor,0),gM.bounds,0,0,10,2,24);
        gM.cmPerUnit=v.cmPerUnit;
        s.map.link=false;
        positionView(s.map,marker,sameFloor);
    };
    auto centered=[&](){return v.cx==s.map.linkX && v.cz==s.map.linkZ;};
    auto press=[&](float x,float y){assert(mapTouchDown(s,x,y));mapTouchUp(s,x,y);};
    frame();
    assert(v.cx==0 && v.cz==0 && !v.user);
    press(ZOOM_IN_X0-3,BTN_Y0-3);
    frame();
    const float scale=v.cmPerUnit;
    assert(v.enlarged() && scale<10);
    now+=401;frame();assert(centered());
    player={-1439,1,1439};
    now+=33;frame();assert(centered()); // no clamp at the map edge
    assert(mapTouchDown(s,280,180));
    mapTouchMove(s,340,130);frame();
    const float x=v.cx,z=v.cz;
    assert(x<0 && z>0);
    now+=8100;frame();assert(v.cx==x && v.cz==z); // finger still held
    mapTouchUp(s,340,130);
    player={540,0,120};
    const auto release=now;
    now+=4999; frame();assert(v.cx==x && v.cz==z);
    now+=1; frame();assert(v.cx==x && v.cz==z);
    float last=x;
    int changing=0;
    for(int i=1;i<=hz;++i){
        now=release+5000+1000*i/hz;
        frame();
        assert(v.cx>=last-.001f && v.cx<=s.map.linkX+.001f && scale==v.cmPerUnit);
        changing+=v.cx!=last;
        last=v.cx;
    }
    assert(centered() && changing>=hz/2);
    // Re-grab a moving map, let go, and move Link during the new glide.
    assert(mapTouchDown(s,300,210));mapTouchMove(s,190,220);mapTouchUp(s,190,220);
    now+=5200;frame();assert(!centered());
    assert(mapTouchDown(s,220,170));mapTouchMove(s,270,210);
    mapTouchUp(s,270,210);
    const float hold=v.cx;
    now+=4800;frame();assert(v.cx==hold);
    for(int i=0;i<hz;++i){now+=1000/hz;player.x-=3;frame();}
    assert(centered() && scale==v.cmPerUnit);
    now+=1;frame(false);assert(!s.map.link && std::isfinite(v.cx));
    if(dungeon){
        gM.dungeon.floorSel=1;
        frame(true,false,1);assert(!v.enlarged());
        press(ZOOM_IN_X1-1,BTN_Y1);frame(true,false,1);
        const float other=v.cx;
        now+=7000;player.x=1100;frame(true,false,1);assert(v.cx==other);
        gM.dungeon.floorSel=FOLLOW;frame();assert(centered());
    }
    press(RESET_X1+2,BTN_Y1+1);
    for(int i=0;i<64;++i){now+=30;frame();}
    assert(!v.user && !v.glide && v.cx==0 && v.cz==0 && v.cmPerUnit==v.overview);
}
int main(){
    for(int hz:{15,24,30,60,120})for(bool dungeon:{false,true})exercise(hz,dungeon);
    unsigned hit[4]{};
    for(int y=0;y<240;++y)for(int x=0;x<320;++x){
        const float u=x*448.f/240.f,v=y*448.f/240.f;
        const bool h[]={buttonHit(u,v,OOCCOO_X0,OOCCOO_X1),buttonHit(u,v,ZOOM_OUT_X0,ZOOM_OUT_X1),
                        buttonHit(u,v,ZOOM_IN_X0,ZOOM_IN_X1),buttonHit(u,v,RESET_X0,RESET_X1)};
        int count=0;
        for(int i=0;i<4;++i)if(h[i]){++hit[i];++count;}
        assert(count<=1);
        if(count)assert(u>=96 && u<500 && v<396);
    }
    assert(hit[1]>=23*23 && hit[2]>=23*23);
    printf("PASS field and dungeon, 5 s release, tracking, interruption, floors, reset. Touch areas %u %u %u %u pixels\n",
           hit[0],hit[1],hit[2],hit[3]);
}
'''
    with tempfile.TemporaryDirectory(prefix='map-follow-') as td:
        test = Path(td) / 'map.cpp'
        binary = Path(td) / 'map'
        test.write_text(code)
        subprocess.run([os.environ.get('CXX', 'clang++'), '-std=c++20', '-O1', '-g',
                        '-Wall', '-Wno-unused-const-variable', '-fsanitize=address,undefined', '-I', RUNTIME, test, '-o', binary], check=True)
        subprocess.run([binary], check=True)


if __name__ == '__main__':
    main()
