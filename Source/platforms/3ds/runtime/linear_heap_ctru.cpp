// One thread at a time in libctru's linear heap.
//
// linearAlloc, linearMemAlign, linearFree and linearSpaceFree walk and change
// one list of free blocks and one tree of the blocks in use, and have no lock
// (libctru 2.7.0, allocator/linear.cpp and mem_pool.cpp). Two of our threads
// use them: the game thread, for models and images whenever it needs one, and
// the draw worker of core 2, which makes the bloom's scratch image at its
// first pass and the intermediate chain's at the first chain. Two of them at
// once can hand out the same bytes twice, or follow a block that the other one
// has just given back to malloc.
//
// The image links every caller to these functions, Citro3D's too (-Wl,--wrap,
// CMakeLists.txt). Two rules keep the lock from closing a circle:
// - Nothing is called under it but the SDK's function, which takes malloc's
//   lock for its nodes. The memory census looks up blocks with malloc's lock
//   held, so linearGetSize stays out: the census runs between two pictures,
//   with nothing queued for the worker.
// - A wait sleeps between its tries. The kernel gives a core to the most
//   urgent thread that is ready, so one that spins keeps a less urgent owner
//   of the same core out for good.
// A walk passes the free blocks, 22 to 36 of them in five console dumps
// (2026-12-21): a few microseconds. An owner that is not back after a second
// will not come back; the call then goes on without the lock, as every build
// did before.
#include <3ds.h>

extern "C" {
void* __real_linearAlloc(size_t size);
void* __real_linearMemAlign(size_t size, size_t alignment);
void __real_linearFree(void* memory);
u32 __real_linearSpaceFree(void);
}

namespace {
LightLock heapLock = 1;
struct Turn {
    bool mine;
    Turn() {
        mine = !LightLock_TryLock(&heapLock);
        for (unsigned tries = 0; !mine && tries < 20000; ++tries) {
            svcSleepThread(50000);
            mine = !LightLock_TryLock(&heapLock);
        }
    }
    ~Turn() { if (mine) LightLock_Unlock(&heapLock); }
};
}

extern "C" {
void* __wrap_linearAlloc(size_t size) { const Turn turn; return __real_linearAlloc(size); }
void* __wrap_linearMemAlign(size_t size, size_t alignment) { const Turn turn; return __real_linearMemAlign(size, alignment); }
void __wrap_linearFree(void* memory) { const Turn turn; __real_linearFree(memory); }
u32 __wrap_linearSpaceFree(void) { const Turn turn; return __real_linearSpaceFree(); }
}
