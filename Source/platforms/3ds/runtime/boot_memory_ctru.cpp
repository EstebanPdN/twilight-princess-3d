#include "boot_memory.hpp"
#include <3ds.h>
extern "C" {
#include <3ds/allocator/mappable.h>
extern char *fake_heap_start, *fake_heap_end;
extern u32 __ctru_heap, __ctru_linear_heap, __ctru_heap_size, __ctru_linear_heap_size;
}

namespace dusk::native::boot {
constinit Report startup{};
namespace {
struct System {
    void wait() { svcSleepThread(50'000'000LL); }
    bool query(std::int64_t& total,std::int64_t& used) {
        Handle handle{};
        if (R_FAILED(svcGetResourceLimit(&handle,CUR_PROCESS_HANDLE))) return false;
        ResourceLimitType key=RESLIMIT_COMMIT;
        s64 max{},current{};
        const bool valid=R_SUCCEEDED(svcGetResourceLimitLimitValues(&max,handle,&key,1)) &&
                         R_SUCCEEDED(svcGetResourceLimitCurrentValues(&current,handle,&key,1));
        svcCloseHandle(handle);
        total=max;
        used=current;
        return valid;
    }
    bool allocate(Heaps size) {
        u32 app{},linear{};
        const auto rw=static_cast<MemPerm>(MEMPERM_READ|MEMPERM_WRITE);
        if (R_FAILED(svcControlMemory(&app,OS_HEAP_AREA_BEGIN,0,size.app,MEMOP_ALLOC,rw))) return false;
        if (R_FAILED(svcControlMemory(&linear,0,0,size.linear,MEMOP_ALLOC_LINEAR,rw))) {
            u32 unused{};
            if (R_FAILED(svcControlMemory(&unused,app,0,size.app,MEMOP_FREE,static_cast<MemPerm>(0)))) svcExitProcess();
            return false;
        }
        __ctru_heap=app;
        __ctru_linear_heap=linear;
        __ctru_heap_size=size.app;
        __ctru_linear_heap_size=size.linear;
        return true;
    }
};
}
}

// Override libctru's weak startup hook. Its default panics before main
// when the system grants only a 64 MiB application region. Keep its ABI:
// stack_adjust.s takes the stack from fake_heap_start and ctru_exit.c
// releases the two actual mappings using the four globals above.
extern "C" void __system_allocateHeaps() {
    using namespace dusk::native::boot;
    System os;
    startup=reserve(os,{__ctru_heap_size,__ctru_linear_heap_size});
    if (startup.result==dusk::native::boot::Result::noConsole) svcExitProcess();
    mappableInit(OS_MAP_AREA_BEGIN,OS_MAP_AREA_END);
    fake_heap_start=reinterpret_cast<char*>(__ctru_heap);
    fake_heap_end=fake_heap_start+__ctru_heap_size;
}
