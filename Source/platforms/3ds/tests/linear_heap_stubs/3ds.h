#pragma once
// Host stand-in for <3ds.h>: what runtime/linear_heap_ctru.cpp uses of it.
#include <cstddef>
#include <cstdint>
using std::size_t;
typedef std::uint32_t u32;
typedef std::int32_t s32;
typedef std::int64_t s64;
typedef s32 LightLock;
extern "C" int LightLock_TryLock(LightLock*); // 0: taken
extern "C" void LightLock_Unlock(LightLock*);
extern "C" void svcSleepThread(s64 nanoseconds);
