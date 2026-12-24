#include "memory_budget.hpp"
#include "native_heap_partition.hpp"
#include "game_heap_requests.hpp"
#include "transition_trim.hpp"
#include <thread>
#include <cassert>
#include <cstdio>
int main(){
    constexpr unsigned total=24u<<20,guard=dusk::pica::freeReserve(total)+dusk::pica::TransitionTrim::overlap;
    static_assert(dusk::pica::freeReserve(0)==0 && dusk::pica::freeReserve(1)==1);
    static_assert(dusk::pica::freeReserve(total)==7549748 && dusk::pica::freeReserve(0xffffffffu)==1288490189);
    dusk::pica::TransitionTrim trim;
    using Plan=dusk::pica::BankTrimPlan;
    {
        Plan plan;
        plan.offer(0,65536,89,1,1);
        plan.offer(1,65536,590,3,2);
        plan.offer(2,0,410,1,1);
        plan.offer(3,32768,130,1,1);
        plan.offer(4,131072,320,4,4);
        plan.offer(5,32768,145,1,1);
        plan.offer(6,65536,90,1,1);
        assert(plan.used==4);
        plan.choose(0);assert(!plan.selected);
        plan.choose(65536);assert(plan.selected==1&&plan.banks[0].slot==6);
        plan.choose(65537);assert(plan.selected==2&&plan.banks[1].slot==5);
        plan.choose(131072);assert(plan.selected==3&&plan.forecast==131072);
        plan.choose(999999);assert(plan.selected==4&&plan.banks[3].slot==4&&plan.forecast==262144);
        assert(trim.need(guard,total)==0&&trim.need(guard-1,total)==1&&trim.need(0,0)==0);
    }
    assert(!trim.threshold(1,true,guard+1,total));
    assert(!trim.threshold(2,true,guard-1,total)&&trim.pressured==1); // control
    assert(!trim.threshold(3,false,0,total));
    trim.enabled=true;
    assert(!trim.threshold(0xfffffffeu,true,guard,total));
    assert(!trim.threshold(0xffffffffu,true,guard,total));
    assert(trim.threshold(0,true,guard-1,total)==90); // preserve recently used assets
    assert(!trim.threshold(1,true,0,total)); // once per transition
    assert(!trim.threshold(2,false,0,total));
    assert(!trim.threshold(3,true,guard,total));
    assert(!trim.threshold(4,true,total+1,total));
    assert(!trim.threshold(5,true,0,0));
    assert(!trim.threshold(93,true,0,total)); // standard policy suffices
    assert(!trim.threshold(94,false,0,total));
    assert(trim.threshold(95,true,8037984,total)==90); // pressure on the first held picture
    assert(!trim.threshold(96,true,0,total)&&trim.pressured==3);
    dusk::native::GameHeapRequests observed;
    int game{},system{};
    observed.observe(nullptr,123,false);
    observed.observe(&game,99999999,true);
    observed.target.store(&game);
    observed.child(&system,123456789,true);
    observed.child(&game,12423456,true);
    observed.child(&game,307200,false);
    observed.child(&game,65536,false);
    assert(observed.adaptiveChild==12423456 && observed.fixedChild==307200);
    observed.observe(&system,99999999,false);
    assert(observed.alloc==0 && observed.resize==0);
    const auto hammer=[&](unsigned offset){
        for(unsigned i=0;i<32768;++i)observed.observe(&game,i+offset,i%2);
    };
    std::thread other(hammer,1);
    hammer(0);
    other.join();
    assert(observed.alloc==32767 && observed.resize==32768);
    namespace b=dusk::native::budget;
    namespace h=dusk::native::heap64;
    constexpr auto control=b::Split::control,balanced=b::Split::balanced;
    static_assert(b::arenaFor(b::Split::normal)==b::gameArenaBytes);
    static_assert(b::gameFor(b::Split::normal)==h::maxGame);
    static_assert(b::archiveExtra(control)==0 && b::archiveExtra(balanced)==b::MiB);
    unsigned checked=0;
    for(unsigned system=20*b::MiB;system<=32*b::MiB;system+=4096){
        for(unsigned game:{4*b::MiB,4513792u,6*b::MiB,8*b::MiB}){
            h::Split a{},z{};
            const bool ok=h::partition(system,game,b::gameFor(control),a);
            const bool alt=h::partition(system-(b::arenaFor(control)-b::arenaFor(balanced)),
                                        game,b::gameFor(balanced),z);
            if(!ok||a.system<=h::minSystem){
                assert(!alt||z.system<=h::minSystem+b::archiveExtra(balanced));
                continue;
            }
            assert(alt && z.system-b::archiveExtra(balanced)==a.system);
            assert(z.game==8*b::MiB && a.game==12*b::MiB);
            ++checked;
        }
    }
    h::Split result{};
    assert(h::partition(25506272u-3*b::MiB,4513792u,b::gameFor(balanced),result));
    assert(result.system-b::archiveExtra(balanced)==17437152u);
    assert(checked>6000);
    std::printf("PASS %u layouts with unchanged system heap\n",checked);
}
