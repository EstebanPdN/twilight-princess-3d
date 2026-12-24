#include "../runtime/logic_trial.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

using namespace dusk::native::logic_trial;
namespace {
struct Type {int type;unsigned mask;};
struct Distance {float mLowerY,mUpperY,mDistMax,mDistanceAdjust;};
struct Vector {float x,y,z;};
struct Transform {Vector mTranslate,mScale;};
struct Rotation {float x,y,z,w;};
}
int main(){
    std::mt19937 random(83321);
    std::array<Type,9> entries{};
    std::array<Distance,9> table{};
    for(unsigned i=0;i<entries.size();++i)entries[i]={int(i),1u<<i};
    const auto distance=[&](int index){return &table[index];};
    unsigned rejected=0;
    for(unsigned n=0;n<250000;++n){
        const auto flags=random()&511u;
        const float dy=int(random()%2000)-1000;
        const float radial=random()%2000;
        const float angle=std::int16_t(random())/32768.f;
        const float scale=1.f-std::abs(angle);
        bool eligible=false;
        for(unsigned i=0;i<entries.size();++i){
            auto& d=table[i];
            d={-float(random()%1000),float(random()%1000),float(random()%1000),float(random()%1600)-800};
            const float limit=d.mDistMax+d.mDistanceAdjust*(scale*scale);
            eligible|=(flags&entries[i].mask)&&dy>d.mLowerY&&dy<d.mUpperY&&radial<=limit;
        }
        const bool keep=possible(flags,entries,9,distance,dy,[&]{return radial;});
        assert(keep||!eligible);
        rejected+=!keep;
    }
    table[0]={-10,10,100,-20};
    assert(possible(1,entries,1,distance,0,[]{return 100.f;}));
    assert(!possible(1,entries,1,distance,10,[]{return 0.f;}));
    table[0].mDistanceAdjust=20;
    assert(possible(1,entries,1,distance,0,[]{return 120.f;}));
    assert(!possible(1,entries,1,distance,0,[]{return 120.01f;}));
    assert(possible(1,entries,1,[](int)->const Distance*{return nullptr;},0,[]{return 120.01f;}));
    Trial trial;
    assert(!trial.test(true)&&!trial.visited.load());
    trial.requested=true;
    assert(!trial.test(true)&&trial.visited.load()==1&&!trial.proposed.load());
    trial.mode=2;
    for(unsigned n=0;n<100000;++n){
        auto f=[&]{return float(int(random()%200000)-100000)/1000;};
        Transform t{{f(),f(),f()},{f(),f(),f()}};
        Rotation q{f(),f(),f(),f()};
        const float ratio=n%2?-0.f:0.f;
        assert(trial.test(ratio==0.f));
        auto before=Pose::get(t,q);
        auto after=before;
        for(unsigned j=0;j<10;++j){
            auto& v=after.values[j];
            if(j<6)v=v*(1.f-ratio)+f()*ratio;
            else v= -ratio*(v+f())+v;
        }
        trial.check(before.values==after.values);
    }
    assert(trial.proposed==100000&&trial.verified==100000&&!trial.wrong);
    std::printf("PASS attention, %u of 250000 synthetic rejections, 100000 zero blends\n",rejected);
}
