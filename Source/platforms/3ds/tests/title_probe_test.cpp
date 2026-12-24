#include "title_probe.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>

using Loop=dusk::native::title_probe::Loop;
using A=Loop::Action;
int main(){
    for(bool skip:{false,true}){
        Loop state;
        const auto logo=[&](){
            for(unsigned i=0;i<23;++i)assert(state.observe(true,0,0,skip)==A::wait);
            return state.observe(true,0,0,skip);
        };
        assert(logo()==A::logo);
        assert(state.observe(false,3778,~0u,skip)==A::wait);
        for(unsigned f=0;f<(skip?181:3777);++f){
            const auto a=state.observe(false,3778,f,skip);
            if(f==120||f==960||f==2200)assert(a==A::video);
            else if(f==180&&skip)assert(a==A::skip);
            else assert(a==A::wait);
        }
        assert(logo()==A::back&&state.shots==(skip?3:5));
    }
    Loop premature;
    assert(premature.observe(false,3778,1000,false)==A::fail);
    premature.shots=1;
    assert(premature.observe(false,3778,444,false)==A::video);
    assert(premature.observe(false,3778,377,false)==A::fail);
    for(unsigned i=0;i<23;++i)assert(premature.observe(true,0,0,false)==A::wait);
    assert(premature.observe(true,0,0,false)==A::fail);
    std::puts("PASS title natural loop, skip, missing and reversed playback");
}
