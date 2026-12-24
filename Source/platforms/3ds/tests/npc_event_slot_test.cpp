#include "npc_event_slot.hpp"
#include <cassert>
#include <cstdio>

struct Actor {
    int one(int staff){return 10+staff;}
    int two(int staff){return 20+staff;}
    int three(int staff){return 30+staff;}
};
int main(){
    using namespace dusk::native;
    using Cut=int (Actor::*)(int);
    const char* const names[]{nullptr,"BOUS_INTRO_SUMO1","BOUS_INTRO_SUMO2","BOUS_INTRO_SUMO3"};
    Cut table[]{nullptr,&Actor::one,&Actor::two,&Actor::three};
    Actor actor;
    for(unsigned order=0;order<=65535;++order)
        assert(orderedCut(order,table)==(order>0&&order<4));
    for(unsigned order=1;order<=3;++order){
        assert(namedCut(names[order],true,names,table)==0);
        const auto active=namedCut(names[order],false,names,table);
        assert(active==order&&(actor.*table[active])(5)==int(10*order+5));
    }
    assert(!namedCut(nullptr,false,names,table));
    assert(!namedCut("NOT RUNNING",false,names,table));
    assert(!namedCut("BOUS_INTRO_SUMO10",false,names,table));
    table[2]=nullptr;
    assert(!orderedCut(2,table)&&!namedCut(names[2],false,names,table));
    std::puts("PASS BouS empty and out-of-range orders, transitions and all three valid cuts");
}
