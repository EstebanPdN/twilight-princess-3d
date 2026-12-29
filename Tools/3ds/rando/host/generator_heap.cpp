// Temporary allocator for the in-game generator. The game's arena, ARAM and
// native allocations leave the libc heap too small for the solver's largest
// contiguous request, so A few pooled segments borrow memory from the linear
// heap and the game heaps while the worker runs, and return it afterwards.
#include "generator_heap.hpp"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <malloc.h>
#include <3ds.h>
extern "C" void OSReport(const char*,...);
extern unsigned long __malloc_max_sbrked_mem;

namespace generator_heap {
namespace {
constexpr unsigned binCount = 24;
constexpr int maxSegments = 6;
constexpr std::uint32_t usedBit = 1u;
struct Block {
    std::uint32_t sizeFlags;
    std::uint32_t prevSize;
};
struct FreeNode {
    Block* next;
    Block* prev;
};
struct Segment {
    std::uint8_t* base;
    std::uint8_t* end;
    bool large;
};
Segment segments[maxSegments];
int segmentCount;
Block* bins[binCount];
std::size_t live;
Thread generatorThread;

inline std::uint32_t blockSize(const Block* b) { return b->sizeFlags & ~usedBit; }
inline bool blockUsed(const Block* b) { return (b->sizeFlags & usedBit) != 0; }
inline void setBlock(Block* b, std::uint32_t size, bool used) {
    b->sizeFlags = size | (used ? usedBit : 0u);
}
inline std::uint8_t* blockBytes(Block* b) { return reinterpret_cast<std::uint8_t*>(b); }
inline int binFor(std::uint32_t size) {
    std::uint32_t v = size >> 4;
    int b = v ? 32 - __builtin_clz(v) : 0;
    return b < int(binCount) ? b : int(binCount) - 1;
}
inline FreeNode* node(Block* b) { return reinterpret_cast<FreeNode*>(blockBytes(b) + sizeof(Block)); }
Segment* segmentFor(const Block* b) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(b);
    for (int i = 0; i < segmentCount; ++i)
        if (p >= segments[i].base && p < segments[i].end) return &segments[i];
    return nullptr;
}
void addFree(Block* b) {
    const int bin = binFor(blockSize(b));
    auto* n = node(b);
    n->prev = nullptr;
    n->next = bins[bin];
    if (bins[bin]) node(bins[bin])->prev = b;
    bins[bin] = b;
}
void removeFree(Block* b) {
    const int bin = binFor(blockSize(b));
    auto* n = node(b);
    if (n->prev) node(n->prev)->next = n->next;
    else bins[bin] = n->next;
    if (n->next) node(n->next)->prev = n->prev;
    n->next = n->prev = nullptr;
}
void split(Block* b, std::uint32_t need, Segment* seg) {
    const std::uint32_t oldSize = blockSize(b);
    if (oldSize - need >= 16) {
        Block* rest = reinterpret_cast<Block*>(blockBytes(b) + need);
        const std::uint32_t restSize = oldSize - need;
        setBlock(rest, restSize, false);
        rest->prevSize = need;
        auto* after = blockBytes(rest) + restSize;
        if (after < seg->end) reinterpret_cast<Block*>(after)->prevSize = restSize;
        setBlock(b, need, true);
        addFree(rest);
    } else {
        setBlock(b, oldSize, true);
    }
    live += blockSize(b);
}
void* rawAlloc(std::size_t requested) {
    if (!segmentCount) return nullptr;
    if (requested > 0x7fff0000u) return nullptr;
    std::uint32_t need = std::uint32_t((requested + sizeof(Block) + 7u) & ~7u);
    if (need < 16) need = 16;
    // Keep the larger borrowed segments for the solver's big contiguous
    // requests. Small blocks that do not fit the small segments spill to the
    // libc heap through the caller rather than fragmenting a large segment.
    const bool wantLarge = need >= (512u << 10);
    const int startBin = binFor(need);
    for (int bin = startBin; bin < int(binCount); ++bin) {
        for (Block* b = bins[bin]; b; b = node(b)->next) {
            if (blockSize(b) < need) continue;
            Segment* seg = segmentFor(b);
            if (!seg || seg->large != wantLarge) continue;
            removeFree(b);
            split(b, need, seg);
            return blockBytes(b) + sizeof(Block);
        }
    }
    return nullptr;
}
void rawFree(void* pointer) {
    if (!pointer) return;
    Block* b = reinterpret_cast<Block*>(static_cast<std::uint8_t*>(pointer) - sizeof(Block));
    Segment* seg = segmentFor(b);
    if (!seg) return;
    if (blockUsed(b)) {
        live -= blockSize(b);
        setBlock(b, blockSize(b), false);
    }
    std::uint32_t total = blockSize(b);
    auto* next = reinterpret_cast<Block*>(blockBytes(b) + total);
    if (blockBytes(next) < seg->end && !blockUsed(next)) {
        removeFree(next);
        total += blockSize(next);
        setBlock(b, total, false);
    }
    if (b->prevSize) {
        auto* prev = reinterpret_cast<Block*>(blockBytes(b) - b->prevSize);
        if (blockBytes(prev) >= seg->base && !blockUsed(prev)) {
            removeFree(prev);
            total += blockSize(prev);
            b = prev;
            setBlock(b, total, false);
        }
    }
    auto* after = reinterpret_cast<Block*>(blockBytes(b) + total);
    if (blockBytes(after) < seg->end) after->prevSize = total;
    addFree(b);
}
void* allocate(std::size_t size) {
    if (size == 0) size = 1;
    void* p = nullptr;
    const bool worker = generatorThread && threadGetCurrent() == generatorThread;
    if (worker) p = rawAlloc(size);
    if (!p) p = std::malloc(size);
    if (!p) {
        OSReport("Generator out of memory: request=%u live=%u\n", unsigned(size), unsigned(live));
    }
    return p;
}
void deallocate(void* p) {
    if (!p) return;
    if (owns(p)) rawFree(p);
    else std::free(p);
}
}
void addSegment(void* base, std::size_t bytes, bool large) {
    if (!base || bytes < 64 || segmentCount >= maxSegments) return;
    auto* begin = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(base) + 7u) & ~std::uintptr_t(7));
    auto* end = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(base) + bytes) & ~std::uintptr_t(7));
    const std::size_t usable = std::size_t(end - begin) & ~std::size_t(7);
    if (usable < 64) return;
    segments[segmentCount++] = {begin, begin + usable, large};
    auto* first = reinterpret_cast<Block*>(begin);
    setBlock(first, std::uint32_t(usable), false);
    first->prevSize = 0;
    addFree(first);
}
void configure(void* base, std::size_t bytes, bool large) {
    release();
    addSegment(base, bytes, large);
}
void release() {
    segmentCount = 0;
    live = 0;
    for (auto& bin : bins) bin = nullptr;
}
void enterThread() { generatorThread = threadGetCurrent(); }
void leaveThread() { generatorThread = nullptr; }
std::size_t liveBytes() { return live; }

bool owns(const void* pointer) {
    const auto* p = static_cast<const std::uint8_t*>(pointer);
    for (int i = 0; i < segmentCount; ++i)
        if (p >= segments[i].base + sizeof(Block) && p < segments[i].end) return true;
    return false;
}
}

void* operator new(std::size_t size) {
    if (void* p = generator_heap::allocate(size)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept { return generator_heap::allocate(size); }
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept { return generator_heap::allocate(size); }
void operator delete(void* p) noexcept { generator_heap::deallocate(p); }
void operator delete[](void* p) noexcept { generator_heap::deallocate(p); }
void operator delete(void* p, std::size_t) noexcept { generator_heap::deallocate(p); }
void operator delete[](void* p, std::size_t) noexcept { generator_heap::deallocate(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { generator_heap::deallocate(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { generator_heap::deallocate(p); }

void* operator new(std::size_t size, std::align_val_t al) {
    const std::size_t alignment = std::size_t(al);
    if (alignment <= 8) return ::operator new(size);
    if (size == 0) size = 1;
    void* p = ::memalign(alignment, size);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t size, std::align_val_t al) { return ::operator new(size, al); }
void* operator new(std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    try { return ::operator new(size, al); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, std::align_val_t al, const std::nothrow_t&) noexcept {
    return ::operator new(size, al, std::nothrow);
}
void operator delete(void* p, std::align_val_t) noexcept { generator_heap::deallocate(p); }
void operator delete[](void* p, std::align_val_t) noexcept { generator_heap::deallocate(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { generator_heap::deallocate(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { generator_heap::deallocate(p); }
