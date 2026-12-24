// The lock of the linear heap (runtime/linear_heap_ctru.cpp) round an
// allocator that, like libctru's, has none: a first-fit list of free blocks
// and a table of the blocks in use, in plain variables. Tools/3ds/
// test_linear_heap.py runs it under both sanitizers and with the lock broken.
#include <3ds.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <list>
#include <map>
#include <random>
#include <thread>
#include <vector>

namespace {
constexpr u32 heapBytes = 8 << 20;
struct Block { u32 at, size; };
std::list<Block> freeBlocks{{0, heapBytes}};
std::map<u32, u32> used;
std::atomic<int> inside{}, most{};
std::atomic<bool> stopOwner{}, ownerStopped{};
std::atomic<std::uint64_t> slept{};

[[noreturn]] void failed(const char* what) { std::printf("FAILED: %s\n", what); std::fflush(stdout); std::_Exit(1); }
void check(bool held, const char* what) { if (!held) failed(what); }
// Stands for the time a call spends in the SDK.
struct Visit {
    Visit() {
        const int now = ++inside;
        for (int seen = most; seen < now && !most.compare_exchange_weak(seen, now);) {}
    }
    ~Visit() { --inside; }
};
void* allocate(u32 size, u32 alignment) {
    size = (size + alignment - 1) & ~(alignment - 1);
    for (auto b = freeBlocks.begin(); b != freeBlocks.end(); ++b) {
        const u32 waste = (alignment - b->at % alignment) % alignment;
        if (b->size < waste + size) continue;
        const u32 at = b->at + waste, left = b->size - waste - size;
        if (left) freeBlocks.insert(std::next(b), {at + size, left});
        if (waste) b->size = waste; else freeBlocks.erase(b);
        used[at] = size;
        return reinterpret_cast<void*>(std::uintptr_t(at) + 0x1000);
    }
    return nullptr;
}
}

extern "C" {
int LightLock_TryLock(LightLock* lock) {
    s32 open = 1;
    return !__atomic_compare_exchange_n(lock, &open, -1, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
void LightLock_Unlock(LightLock* lock) { __atomic_store_n(lock, 1, __ATOMIC_RELEASE); }
void svcSleepThread(s64 nanoseconds) { slept += nanoseconds; std::this_thread::yield(); }

void* __real_linearMemAlign(size_t size, size_t alignment) { Visit visit; return allocate(u32(size), u32(alignment)); }
void* __real_linearAlloc(size_t size) {
    Visit visit;
    if (stopOwner.exchange(false)) {
        ownerStopped = true;
        while (ownerStopped) std::this_thread::yield();
        return nullptr;
    }
    return allocate(u32(size), 0x80);
}
void __real_linearFree(void* memory) {
    Visit visit;
    const auto at = u32(reinterpret_cast<std::uintptr_t>(memory) - 0x1000);
    const auto found = used.find(at);
    if (found == used.end()) return;
    Block back{at, found->second};
    used.erase(found);
    auto after = freeBlocks.begin();
    while (after != freeBlocks.end() && after->at < at) ++after;
    if (after != freeBlocks.end() && back.at + back.size == after->at) { back.size += after->size; after = freeBlocks.erase(after); }
    if (after != freeBlocks.begin()) if (auto before = std::prev(after); before->at + before->size == back.at) { before->size += back.size; return; }
    freeBlocks.insert(after, back);
}
u32 __real_linearSpaceFree() { Visit visit; u32 sum = 0; for (const auto& b : freeBlocks) sum += b.size; return sum; }

void* __wrap_linearAlloc(size_t);
void* __wrap_linearMemAlign(size_t, size_t);
void __wrap_linearFree(void*);
u32 __wrap_linearSpaceFree(void);
}

int main() {
    // Four threads take, write, check and give back blocks.
    std::vector<unsigned char> memory(heapBytes);
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < 4; ++t) threads.emplace_back([&, t] {
        struct Mine { unsigned char* at; void* handle; u32 size; };
        std::vector<Mine> mine;
        std::mt19937 random(t + 1);
        const auto give = [&](std::size_t n) {
            for (u32 i = 0; i < mine[n].size; i += 97) check(mine[n].at[i] == t + 1, "a block belongs to one thread");
            __wrap_linearFree(mine[n].handle);
            mine[n] = mine.back(); mine.pop_back();
        };
        for (int round = 0; round < 6000; ++round) {
            if (mine.size() < 24 && random() % 3) {
                const u32 size = 16 + random() % 20000;
                void* const got = random() & 1 ? __wrap_linearAlloc(size) : __wrap_linearMemAlign(size, 16u << random() % 5);
                if (!got) continue;
                auto* const at = memory.data() + (reinterpret_cast<std::uintptr_t>(got) - 0x1000);
                for (u32 i = 0; i < size; i += 97) at[i] = static_cast<unsigned char>(t + 1);
                mine.push_back({at, got, size});
            } else if (!mine.empty()) give(random() % mine.size());
            else check(__wrap_linearSpaceFree() <= heapBytes, "the free bytes are counted");
        }
        while (!mine.empty()) give(0);
    });
    for (auto& thread : threads) thread.join();
    check(most == 1, "one thread at a time is in the allocator");
    check(freeBlocks.size() == 1 && used.empty() && __wrap_linearSpaceFree() == heapBytes, "every block came back");

    // An owner that takes its time is waited for, asleep.
    const auto stop = [] { stopOwner = true; std::thread owner([] { __wrap_linearAlloc(1); }); while (!ownerStopped) std::this_thread::yield(); return owner; };
    auto owner = stop();
    slept = 0;
    std::atomic<bool> through{};
    std::thread waiter([&] { __wrap_linearSpaceFree(); through = true; });
    while (slept < 5000000 && !through) std::this_thread::yield();
    check(!through, "a call waits, asleep, while the owner is inside");
    ownerStopped = false;
    waiter.join(); owner.join();
    check(most == 1, "it goes in when the owner is out");

    // One that does not come back stops nobody, and keeps its lock.
    owner = stop();
    for (int call = 0; call < 2; ++call) {
        slept = 0;
        check(__wrap_linearSpaceFree() == heapBytes, "a call goes on without a lost owner");
        check(slept == 1000000000, "every call waits its second for an owner that is still inside");
    }
    ownerStopped = false;
    owner.join();
    slept = 0;
    __wrap_linearFree(__wrap_linearAlloc(100));
    check(slept == 0, "the lock is free again");
    std::puts("linear heap: one thread at a time, and none waits for ever");
}
