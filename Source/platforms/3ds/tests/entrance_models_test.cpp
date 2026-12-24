#include "../native/entrance_models.hpp"
#include "../native/ordon_entrance.hpp"
#include <cassert>

int main(){
    using namespace dusk::pica;
    using namespace ordon;
    static_assert(visit("F_SP103",1,30,9)==Visit::opening);
    static_assert(visit("F_SP103",1,30,-1)==Visit::house);
    static_assert(visit("F_SP103",0,1,-1)==Visit::village);
    static_assert(visit("F_SP104",1,0,-1)==Visit::spring);
    static_assert(visit("F_SP104",1,24,13)==Visit::crossing);
    static_assert(visit("F_SP108",1,21,13)==Visit::waterfall);
    static_assert(visit("F_SP108",1,21,0)==Visit::other);
    static_assert(visit("F_SP104",1,24,-1)==Visit::other);
    static_assert(list(Visit::opening).size()==4);
    static_assert(delay(Visit::opening)==3 && delay(Visit::spring)==0);
    static_assert(list(Visit::other).empty());
    for(auto v:{Visit::opening,Visit::village,Visit::house,Visit::spring,Visit::crossing,Visit::waterfall}){
        const auto ids=list(v);
        for(const auto& s:ids){
            assert(s.bytes && EntranceModels::key(s)!=0);
            if(v==Visit::opening)assert(lifetime(s)>1100);
            if(v==Visit::waterfall)assert(lifetime(s)>2200);
            if(v==Visit::crossing)assert(lifetime(s)>700);
            for(const auto& other:ids)assert(&s==&other||s!=other);
        }
    }
    EntranceModels m;
    SourceIdentity eligible{{0xb6,0x2f,0x72,0xfa,0x46,0xf1,0x37,0xdc},9292},other{};
    SourceIdentity otherMember{{0x82,0x5a,0x24,0x61,0xeb,0xcd,0x71,0x73},8000};
    SourceIdentity cursor{{0x05,0x52,0x8b,0x70,0xd1,0xaf,0xe7,0xde},18096};
    SourceIdentity rupee{{0x8a,0x2d,0x26,0x3d,0xf0,0x6e,0x0f,0x25},23680};
    SourceIdentity unused{{0xc3,0x7a,0x24,0x7d,0x99,0x26,0xe2,0x5f},310528};
    {
        EntranceModels nearby;
        nearby.requested=nearby.enabled=true;
        nearby.note(eligible,1);nearby.note(otherMember,1);
        nearby.note(eligible,3);nearby.note(cursor,4);
        unsigned found=0;
        nearby.surroundings(5,[&](const auto& id){
            assert(id==(found==0?eligible:cursor));return ++found<2;
        });
        assert(found==2);
        nearby.note(ilia,5);
        nearby.note(cursor,6);
        nearby.surroundings(7,[&](const auto& id){assert(id==ilia);return false;});
        static_assert(list(Visit::spring)[0]==ilia && ordon::lifetime(ilia)>1000);
        nearby.surroundings(999,[](const auto&){assert(false);return true;});
        nearby.clearRecent();
        nearby.surroundings(6,[](const auto&){assert(false);return true;});
    }
    unsigned called=0;
    auto load=[&](const SourceIdentity& src){
        assert(src==eligible||src==otherMember||src==cursor||src==rupee);
        ++called;
    };
    m.note(eligible,1);m.collect(1,true,load);assert(!m.hints&&!called);
    m.requested=true;m.note(eligible,1);m.collect(3,true,load);assert(m.hints==1&&!called);
    m.enabled=true;
    other.bytes=9292;m.note(other,3);m.note(eligible,4);m.note(eligible,6);
    m.collect(6,false,load);m.collect(7,true,load);assert(!called);
    m.note(eligible,8);m.note(eligible,9);m.collect(10,true,load);
    m.collect(11,true,load);assert(!called); // duplicate hints count once
    m.collect(12,false,load);m.note(eligible,13);m.note(otherMember,194);
    m.collect(195,true,load);assert(!called); // the first member expired
    m.collect(196,false,load);m.note(eligible,~0u);m.note(otherMember,0);
    m.collect(3,true,load);assert(called==2);
    m.collect(4,false,load);m.note(cursor,5);m.note(rupee,5);m.note(unused,5);
    m.collect(6,true,load);assert(called==2);
    m.collect(7,false,load);m.note(cursor,8);m.note(rupee,8);m.note(eligible,8);
    m.collect(9,true,load);assert(called==2);
    m.collect(10,false,load);m.note(cursor,11);m.note(rupee,11);m.note(eligible,11);
    m.note(otherMember,12);m.note(unused,12);m.collect(13,true,load);
    m.collect(14,true,load);assert(called==6);
    constexpr unsigned mib=1u<<20;
    // Continuous intro after admitting three models. The fourth needs
    // 272464 bytes, less than the original blanket 512 KiB request.
    constexpr unsigned free=8891376;
    static_assert(EntranceModels::allowance(free,24*mib,937184)>=272464);
    static_assert(EntranceModels::allowance(free,24*mib,937184)<512*1024);
    assert(!m.roomFor(free,24*mib,512*1024));
    assert(m.roomFor(free,24*mib,m.allowance(free,24*mib,937184)));
    assert(!m.allowance(free,24*mib,m.budget));
    assert(!m.allowance(0,24*mib,0)&&!m.allowance(22*mib,20*mib,0));
    assert(m.allowance(12*mib,20*mib,m.budget-100)==100);
    assert(m.allowance(12*mib,20*mib,0)==512*1024);
    assert(m.roomFor(8*mib,20*mib,mib));
    assert(!m.roomFor(8*mib-1,20*mib,mib)&&!m.roomFor(0,0,12));
    assert(!m.roomFor(6*mib,20*mib,mib));
    assert(!m.roomFor(21*mib,20*mib,mib)&&!m.roomFor(20*mib,20*mib,4*mib));
}
