// No SD or emulated heap. Run the startup allocator's actual decision logic
// including the quota and image size from the December 25 crash screen.
#include <initializer_list>
#include "../runtime/boot_memory.hpp"
#include <cassert>
#include <cstdio>
using namespace dusk::native::boot;
constexpr std::uint32_t MiB=1u<<20;
constexpr Heaps retail{74*MiB,29*MiB}, release{74*MiB,28*MiB};
struct Machine {
    std::int64_t limit=124*MiB, used=0x0132D000;
    int bad=0, fail=0, reads=0, waits=0, allocations=0;
    bool query(std::int64_t& total,std::int64_t& charge) {
        total=limit;charge=used;return ++reads>bad;
    }
    void wait(){++waits;}
    Heaps last{};
    bool allocate(Heaps h) {
        last=h;return ++allocations>fail;
    }
};
int main(){
    Machine m;
    auto r=reserve(m,release);
    assert(r.result==Result::game && m.waits==0 && m.reads==1 && m.allocations==1);
    assert(m.last.app==release.app && m.last.linear==release.linear);
    for (auto heaps:{retail,release}) {
        m={64*MiB};r=reserve(m,heaps);
        assert(r.result==Result::lowLimit && r.available==0x02CD3000 && m.allocations==1);
        assert(m.last.bytes()==notice.bytes() && m.waits==2);
    }
    m={124*MiB,0x0132D000,2};r=reserve(m,release);
    assert(r.result==Result::game && m.reads==3);
    m={124*MiB,0x0132D000,3};r=reserve(m,release);
    assert(r.result==Result::queryFailed && m.allocations==1);
    m={124*MiB,0x0132D000,0,1};r=reserve(m,release);
    assert(r.result==Result::allocationFailed && m.last.bytes()==notice.bytes());
    m={124*MiB,0x0132D000,0,2};assert(reserve(m,release).result==Result::noConsole);
    m={32*MiB};assert(reserve(m,release).result==Result::noConsole && m.allocations==0);
    m={1,2};assert(reserve(m,release).result==Result::queryFailed);
    for(unsigned n=0;n<16384;++n){
        const auto free=release.bytes()+n-8192;
        m={124*MiB,std::int64_t(124*MiB-free)};
        r=reserve(m,release);
        assert((r.result==Result::game)==(n>=8192));
        assert(r.available==((free>>12)<<12));
        assert(m.last.bytes()<=r.available);
    }
    puts("Startup memory: reported 64 MiB case, normal, unavailable, retries and 16384 boundary cases passed.");
}
