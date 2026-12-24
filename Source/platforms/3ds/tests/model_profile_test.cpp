#include "model_profile.hpp"
#include "contracts.hpp"
#include <cassert>
#include <cstdio>

int main() {
    using namespace dusk::pica::profile;
    dusk::pica::DrawUniforms u{};
    u.lit=true;
    for(auto& l:u.points)l.falloff={1.f,.5f,.25f};
    for(unsigned n=0;n<=7;++n){
        u.pointCount=n;
        assert(distanceEligible(u)==(n>=2&&n<=6));
    }
    u.pointCount=6;
    for(unsigned n=0;n<u.pointCount;++n){
        auto& l=u.points[n];
        l.angle={0,1,0};assert(!distanceEligible(u));l.angle={1,0,0};
        l.falloff={1,0,0};assert(!distanceEligible(u));l.falloff={1,.5f,.25f};
    }
    u.motionWidth=32;assert(!distanceEligible(u));u.motionWidth=0;
    u.lit=false;assert(!distanceEligible(u));
    for(unsigned next=0;next<13;++next)for(int prev=-1;prev<13;++prev){
        assert(reuseProgram(next,prev,388,false)==next);
        assert(reuseProgram(next,prev,3,true)==next);
        auto actual=reuseProgram(next,prev,384,false);
        if(next<6&&prev>=0&&prev<6&&unsigned(prev)/2>=next/2&&(!(prev%2)||next%2))
            assert(actual==unsigned(prev));
        else assert(actual==next);
    }
    for(int bias=-4096;bias<=4095;++bias)for(unsigned first=0;first<8;++first)
        for(unsigned last=first;last<8;++last){
            const auto a=mipWindow(bias,first,last,MipProbe::normal);
            const auto b=mipWindow(bias,first,last,MipProbe::sharp);
            const auto c=mipWindow(bias,first,last,MipProbe::finest);
            assert(a.last==last&&a.bias==bias);
            assert(b.last==last&&b.bias==(first==last?bias:std::max(-4096,bias-256)));
            assert(c.last==first&&c.bias==bias);
        }
    dusk::pica::profile::Profile p;
    p.add(7,2,8,true,1,true,false);
    assert(p.rows[7].submitted==0);
    p.begin();
    p.picture();
    p.add(7,2,8,true,1,true,false);
    p.add(7+256,1,5,false,0,false,true);
    p.add(7,0,0,false,0,false,false);
    assert(p.rows[7].submitted==2 && p.rows[7].calls==2);
    assert(p.rows[7].triangles==8 && p.rows[7].lit==8 && p.rows[7].points==8 && p.rows[7].fog==8);
    assert(p.rows[8].source==263 && p.rows[8].triangles==5 && p.rows[8].rigid==5);
    p.end();
    p.add(7,1,3,false,0,true,false);
    p.picture();
    assert(p.frames==1 && p.rows[7].submitted==2);
    p.begin();
    for(unsigned i=0;i<=p.capacity;++i)p.add(i,1,100,true,0,false,false);
    assert(p.missed==1 && p.rows[0].source==0 && p.rows[7].triangles==100);
    p.begin();
    assert(p.missed==0 && p.frames==0 && p.rows[7].submitted==0);
    puts("PASS held-view model accounting and overflow");
}
