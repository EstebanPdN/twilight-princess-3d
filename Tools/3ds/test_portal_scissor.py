#!/usr/bin/env python3
"""The Mirror Chamber's portal is clipped to its opening in the black stone.

d_a_obj_mirror_chain.cpp draws the portal between two packets: the first
narrows the scissor to the opening's bounds on the screen, the second gives the
old one back. The native build left both empty, so the portal (a tunnel that
reaches 2,320 units behind the stone) stood out beside the stone.

Both packets are the game's own text, compiled against small stand-ins and
compared with the four corners projected here.
"""
from pathlib import Path
import subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[2]
ACTOR='Source/src/d/actor/d_a_obj_mirror_chain.cpp'

STUB='''
#include <algorithm>
#include <cassert>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
using u32=std::uint32_t;using u8=std::uint8_t;using f32=float;using Mtx=f32[3][4];
constexpr int FB_WIDTH=608,FB_HEIGHT=448;
struct cXyz{
    f32 x{},y{},z{};
    cXyz operator-(const cXyz& o)const{return {x-o.x,y-o.y,z-o.z};}
    cXyz operator+(const cXyz& o)const{return {x+o.x,y+o.y,z+o.z};}
    cXyz& operator*=(f32 k){x*=k;y*=k;z*=k;return *this;}
    bool isZero()const{return x*x+y*y+z*z<32*FLT_EPSILON;}
    cXyz outprod(const cXyz& o)const{return {y*o.z-z*o.y,z*o.x-x*o.z,x*o.y-y*o.x};}
};
struct view_class{f32 near_,fovy,aspect;Mtx viewMtx;};
struct view_port_class{f32 x_orig,y_orig,width,height;};
static view_class view{1,60,608.f/448,{{1,0,0,0},{0,1,0,0},{0,0,1,0}}};static view_port_class port{0,0,608,448};
static view_class* dComIfGd_getView(){return &view;}static view_port_class* dComIfGd_getViewport(){return &port;}
static void cMtx_multVec(const Mtx m,const cXyz* a,cXyz* b){
    const cXyz v=*a;f32* o[3]={&b->x,&b->y,&b->z};
    for(int r=0;r<3;r++)*o[r]=m[r][0]*v.x+m[r][1]*v.y+m[r][2]*v.z+m[r][3];
}
template<class T>T cLib_minLimit(T v,T low){return std::max(v,low);}
template<class T>T cLib_maxLimit(T v,T high){return std::min(v,high);}
#define DUSK_GX_PORT(gx,native) native
namespace dnport{static u32 scissor[4]={0,0,608,448};
void getScissor(u32* x,u32* y,u32* w,u32* h){*x=scissor[0];*y=scissor[1];*w=scissor[2];*h=scissor[3];}}
namespace dusk::pica{struct CameraRegion{float canvasWidth,canvasHeight,x,y,width,height,nearDepth,farDepth;};
namespace game{
static std::optional<CameraRegion> given;static int calls;
bool setShapeScissor(const CameraRegion* region){++calls;given.reset();if(region)given=*region;return true;}
}}
struct dScissorBegin_packet_c{cXyz mQuad[4];void draw();};struct dScissorEnd_packet_c{void draw();};
static u32 l_scissor[4];
PACKETS
using namespace dusk::pica;
// A square opening `size` wide, facing +z, its centre at `at` (the original's corner order).
static dScissorBegin_packet_c opening(cXyz at,f32 size,bool back=false){
    const f32 h=size/2,s=back?-h:h;
    return {{{at.x-s,at.y+h,at.z},{at.x+s,at.y+h,at.z},{at.x+s,at.y-h,at.z},{at.x-s,at.y-h,at.z}}};
}
int main(){
    const f32 tan=std::tan(view.fovy*.5f*f32(M_PI)/180);
    const auto screen=[&](cXyz p,f32& x,f32& y){x=304*(1+p.x/(-p.z*tan*view.aspect));y=224*(1-p.y/(-p.z*tan));};
    dScissorEnd_packet_c end;
    for(const cXyz at:{cXyz{0,0,-2000},cXyz{300,-150,-1500},cXyz{-1400,0,-1500}}){
        auto begin=opening(at,984);const int before=game::calls;begin.draw();
        assert(game::calls==before+1&&game::given); // The portal alone is drawn in the opening.
        f32 l=FLT_MAX,t=FLT_MAX,r=-FLT_MAX,b=-FLT_MAX;
        for(auto& corner:begin.mQuad){f32 x,y;screen(corner,x,y);l=std::min(l,x);r=std::max(r,x);t=std::min(t,y);b=std::max(b,y);}
        l=std::max(l,0.f);t=std::max(t,0.f);r=std::min(r,608.f);b=std::min(b,448.f);
        const auto& g=*game::given;
        assert(g.canvasWidth==608&&g.canvasHeight==448&&g.width>0&&g.height>0);
        assert(std::fabs(g.x-l)<=1.01f&&std::fabs(g.y-t)<=1.01f&&std::fabs(g.x+g.width-r)<=2.01f&&std::fabs(g.y+g.height-b)<=2.01f);
        end.draw();assert(!game::given); // What follows has the camera's own scissor.
    }
    const auto hidden=[&](dScissorBegin_packet_c begin){begin.draw();const bool none=game::given&&game::given->width==0&&game::given->height==0;end.draw();return none&&!game::given;};
    assert(hidden(opening({0,0,2000},984)));       // Behind the camera.
    assert(hidden(opening({0,0,-2000},984,true))); // Seen from the back of the stone.
    assert(hidden(opening({9000,0,-2000},984)));   // Beside the picture.
    {   // The camera stands in the opening's plane: a corner behind it still leaves the rest.
        auto begin=opening({0,0,-400},984);begin.mQuad[0].z=begin.mQuad[3].z=200;begin.draw();
        assert(game::given&&game::given->width>0&&game::given->height>0);end.draw();
    }
    std::puts("portal scissor: opening bounds, picture edge, behind, back side and near plane");
}
'''

def main():
    source=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else ROOT # Another tree, to see the test fail.
    text=(source/ACTOR).read_text()
    last=text.index('void dScissorEnd_packet_c::draw() {')
    first=min(i for i in (text.find('// The scissor of the portal'),text.index('void dScissorBegin_packet_c::draw() {')) if i>=0)
    packets=text[first:text.index('\n}\n',last)+3]
    if packets.startswith('//'):packets='#if defined(DUSK_PICA_GAME_DRAW)\n'+packets
    with tempfile.TemporaryDirectory() as tmp:
        cpp=Path(tmp)/'portal.cpp';cpp.write_text(STUB.replace('PACKETS',packets))
        subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Wno-unused-but-set-variable','-Wno-unused-function','-Wno-unused-variable',
                        '-DDUSK_PICA_GAME_DRAW=1','-DDEBUG=0','-DWIDESCREEN_SUPPORT=0','-fsanitize=address,undefined',cpp,'-o',Path(tmp)/'portal'],check=True)
        subprocess.run([Path(tmp)/'portal'],check=True)
    print('PASS portal scissor')

if __name__=='__main__':main()
