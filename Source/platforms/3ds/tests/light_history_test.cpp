#include "../native/light_history.hpp"
#include <cassert>
#include <cstdio>

using namespace dusk::pica;
int main(){
    light_history::Trial trial;
    DrawUniforms u{};
    u.lit=true;u.pointCount=2;
    u.points[0].position={2,3,4};
    u.points[1].position={1,4,5};
    auto rotated=u;
    rotated.palette.position[0]={0,-1,0,10};rotated.palette.position[1]={1,0,0,20};
    rotated.palette.normal[0]={0,-2,0,0};rotated.palette.normal[1]={2,0,0,0};
    rotated.palette.normal[2]={0,0,2,0};
    rotated.points[0].position={7,22,4};
    rotated.points[1].position={6,21,5};
    rotated.points[0].color={.25f,.5f,.125f};
    assert(!trial.entries.size());
    trial.start();assert(trial.entries.size()==512);
    auto see=[&](unsigned zone,unsigned t,const DrawUniforms& draw){
        trial.begin(zone);
        trial.observe(5,7,t,300,true,draw);
        trial.end();
    };
    for(unsigned i=1;i<=30;++i)see(12,i,i%2?u:rotated);
    const auto& a=trial.groups[0];
    assert(a.frames==30&&a.zone==12&&a.all==18000&&a.eligible==a.all);
    assert(!a.exact&&a.similar==17400&&a.longRun==600&&a.four==600);
    see(12,31,rotated);
    assert(a.exact==600&&a.longRun==1200);
    see(12,33,rotated);
    see(13,34,rotated);
    assert(a.exact==600&&trial.groups[1].similar==0);
    const auto& b=trial.groups[1];
    rotated.points[0].position[0]+=1;see(13,35,rotated);
    rotated.points[0].falloff[2]=.2f;see(13,36,rotated);
    rotated.points[1].angle[1]=1;see(13,37,rotated);
    rotated.points[1].angle[1]=0;
    rotated.palette.position[0]={};rotated.palette.position[1]={};see(13,38,rotated);
    assert(!b.similar&&b.all==3000&&b.eligible==1800);
    // Never accumulate relative drift by replacing the start of the run.
    see(14,1,u);
    u.points[0].position[0]+=.015f;see(14,2,u);
    u.points[0].position[0]+=.015f;see(14,3,u);
    assert(trial.groups[2].similar==600);
    std::printf("PASS point-light history, %zu bytes. Camera rotation, translation, drift, spot, changes, gaps and scene switch\n",
                sizeof(light_history::Entry)*trial.count);
}
