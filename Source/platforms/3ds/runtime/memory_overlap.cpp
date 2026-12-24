// The memcpys whose destination lies inside their source (diagnostic builds;
// memory_arm.S calls this on its way back to front). C leaves them undefined:
// newlib copied them forward, the GameCube's memcpy and ours do as memmove, so
// a caller of the port that is listed here may have lived on the former way.
#include "memory_overlap.hpp"
#if defined(DUSK_GAME_DIAGNOSTICS)
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <iterator>

extern "C" void OSReport(const char*,...);

namespace dusk::native::overlap {
struct Caller {std::atomic<std::uintptr_t> at;std::atomic<unsigned> times,bytes,apart;};
Caller callers[16];
std::atomic<unsigned> others;
}

// Any thread, in the middle of a copy: no memcpy, no lock, no line in here.
extern "C" void duskMemcpyOverlap(std::uintptr_t to,std::uintptr_t from,std::size_t bytes,std::uintptr_t caller) noexcept {
    constexpr auto relaxed=std::memory_order_relaxed;
    for(auto& c:dusk::native::overlap::callers){
        std::uintptr_t known=0;
        if(!c.at.compare_exchange_strong(known,caller,relaxed)&&known!=caller)continue;
        c.bytes.store(unsigned(bytes),relaxed);
        c.apart.store(unsigned(to-from),relaxed);
        c.times.fetch_add(1,relaxed);
        return;
    }
    dusk::native::overlap::others.fetch_add(1,relaxed);
}

namespace dusk::native {
void reportMemcpyOverlaps(){
    using namespace overlap;
    unsigned found=0;
    while(found<std::size(callers)&&callers[found].at.load())++found;
    OSReport("DLOVERLAP %u %u\n",found,others.load());
    for(unsigned k=0;k<found;++k)
        OSReport("DLOVERLAP_FROM %08lx %u %u %u\n",static_cast<unsigned long>(callers[k].at.load()),
                 callers[k].times.load(),callers[k].bytes.load(),callers[k].apart.load());
}
}
#endif
