#include "camera_lens.hpp"
#include <limits>
#include <cassert>
#include <cstdio>
using namespace dusk::native::lens;
int main(){
    constexpr auto bad=std::numeric_limits<float>::quiet_NaN();
    constexpr auto inf=std::numeric_limits<float>::infinity();
    static_assert(!valid(0.f)&&!valid(-0.f)&&!valid(-.5f)&&!valid(180.f));
    static_assert(!valid(185.f)&&!valid(bad)&&!valid(inf)&&!valid(-inf));
    static_assert(retain(0.f,76.9500504f)==76.9500504f);
    static_assert(retain(180.f,77.6599655f)==77.6599655f);
    static_assert(retain(bad,69.8592682f)==69.8592682f);
    static_assert(retain(0,inf)==30);
    for(int i=1;i<180000;++i){
        float v=i/1000.f;
        assert(retain(v,0)==v);
        assert(retain(v,bad)==v);
        assert(retain(181.f,v)==v);
    }
    puts("PASS camera FOV: valid samples unchanged and invalid transitions preserve the previous lens");
}
