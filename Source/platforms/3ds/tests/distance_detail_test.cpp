#include "distance_detail.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace dusk::pica;
int main(){
    using namespace dusk::pica::detail;
    const Move moves[]{{0,1},{4,5},{7,8}};
    const Patch patches[]{{{0,0,-4000},100,4,0,1},{{0,0,-500},10,1,1,1},{{0,0,-4000},10,40,2,1}};
    Recipe r{1,9,12,0,moves,patches,3,3};
    Selection q;
    assert(q.valid(r));
    Recipe bad=r;
    bad.moveCount=2;assert(!q.valid(bad));
    bad=r;bad.vertices=8;assert(!q.valid(bad));
    bad=r;bad.indices=65536;assert(!q.valid(bad));
    bad=r;bad.patchCount=2;assert(!q.valid(bad));
    bad=r;bad.vertices=16385;assert(!q.valid(bad));
    bad=r;bad.moves=nullptr;assert(!q.valid(bad));
    DrawUniforms u;
    for(unsigned i=0;i<3;++i){u.palette.position[i]={};u.palette.position[i][i]=1;}
    u.viewProjection={Row{0,1.7f,0,0},Row{-1.1f,0,0,0},Row{0,0,0,1},Row{0,0,-1,0}};
    assert(q.select(r,View(u))==1);
    for(unsigned i=1;i<9;++i)assert(q.index[i]==i);
    const std::uint16_t input[]{0,1,2, 0,2,3, 4,5,6, 7,8,6};
    std::uint16_t result[13]{};
    result[12]=0xffff;
    const std::uint16_t expected[]{1,2,3, 4,5,6, 7,8,6};
    assert(q.compact(result,input,12)==9&&std::equal(expected,expected+9,result));
    const std::uint8_t codes[]{1,0,1,1,2,2,2,4,2};
    assert(q.compact(result,input,12,codes)==6&&result[0]==1&&result[3]==7&&result[12]==0xffff);
    u.palette.position[2][3]=3400.f;
    assert(!q.select(r,View(u)));
    u.palette.position[2][3]=-10000.f;
    assert(q.select(r,View(u))==3);
    u.viewProjection[3]={0,0,0,1};
    assert(!q.select(r,View(u)));
    u.viewProjection[3]={0,0,-1,0};
    u.palette.position[0][1]=INFINITY;
    assert(!q.select(r,View(u)));
    std::puts("PASS native detail eligibility, malformed recipes, mixed ranges, original order and clipping");
}
