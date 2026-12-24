#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#if defined(__3DS__)
#include <3ds.h>
#endif

namespace dusk::native {

// Serves the game's small reads of the disc's files from a few windows that
// are filled by large reads. The card is paid per request more than per byte
// (2.0 ms each, data_file.hpp), and the game reads in 32 byte, 8 and 16 KiB
// steps (an archive's header, the sound's stream blocks, the ARAM buffer).
//
// A fill starts on the unit the file is stored in (`align`: a sector, or a
// compressed block) and never passes `limit`, the file's end. A read of whole
// units goes straight into the caller's memory with the windows unlocked, so
// a sound stream is served while an archive loads. After a fill that fails the
// asked range is read alone: what is damaged may be the part nobody asked for.
class DiscReadAhead {
public:
    using Fill = bool (*)(void* context, std::uint32_t file, std::uint32_t offset, void* output, std::size_t size);
    static constexpr unsigned maxWindows = 8;
    // Written with the windows locked, but for the direct reads; the log reads
    // the counters from another thread and reports differences, so they wrap.
    struct Counter {
        std::atomic<std::uint32_t> value{};
        void add(std::size_t n) { value.fetch_add(static_cast<std::uint32_t>(n), std::memory_order_relaxed); }
        std::uint32_t get() const { return value.load(std::memory_order_relaxed); }
    };
    struct Stats {
        Counter reads, readBytes;
        Counter fromMemory, partly;   // reads served whole / in part from a window filled earlier
        Counter fills, fillBytes;     // source calls that filled a window
        Counter direct, directBytes;  // source calls straight into the caller's memory
        Counter fallbacks;            // fills that failed, then the asked range read alone
    };

    // storage holds windows * windowBytes bytes and outlives every read. A
    // stream that keeps reading where its window ends gets twice the bytes at
    // each refill, from firstBytes up to windowBytes. Both are whole units.
    bool configure(unsigned char* storage, std::size_t storageBytes, unsigned windows,
                   std::size_t window, std::size_t first) {
        count = 0;
        if (!storage || !windows || windows > maxWindows || !window || !first || first > window ||
            storageBytes / window < windows) return false;
        for (unsigned i = 0; i < windows; ++i) windowList[i] = Window{storage + std::size_t(i) * window};
        count = windows; windowBytes = window; firstBytes = first;
        return true;
    }
    bool enabled() const { return count != 0; }
    unsigned windows() const { return count; }
    std::size_t windowSize() const { return windowBytes; }
    std::size_t firstSize() const { return firstBytes; }
    const Stats& stats() const { return counters; }

    // Copies bytes [offset, offset + size) of `file` into output. limit is the
    // file's length (offset + size <= limit). away: after a fill that failed,
    // whether the card does not answer at all.
    bool read(std::uint32_t file, std::uint32_t offset, void* output, std::size_t size, std::uint32_t limit,
              std::uint32_t align, Fill fill, void* context, bool (*away)() = nullptr) {
        if (!size) return true;
        if (!output || !fill || !align || size > limit || offset > limit - size) return false;
        if (!count || windowBytes % align || firstBytes % align) return fill(context, file, offset, output, size);
        counters.reads.add(1); counters.readBytes.add(size);
        auto* dst = static_cast<unsigned char*>(output);
        auto at = offset;
        auto left = size;
        bool early = false;  // bytes from a window this read did not fill itself
        bool called = false; // this read made a source call
        const auto note = [&] { if (!called) counters.fromMemory.add(1); else if (early) counters.partly.add(1); };
        std::unique_lock hold(lock);
        while (left) {
            if (Window* w = holding(file, at)) {
                const auto inWindow = w->used - (at - w->start);
                const auto n = inWindow < left ? inWindow : left;
                std::memcpy(dst, w->data + (at - w->start), n);
                w->age = ++clock;
                at += static_cast<std::uint32_t>(n); dst += n; left -= n;
                if (!called) early = true;
                continue;
            }
            // A large read is one request whatever it is copied into, and one
            // that ends with its file has nothing to read ahead.
            const std::size_t whole = at % align ? 0 : at + left == limit ? left : left >= windowBytes ? left - left % align : 0;
            if (whole) {
                called = true;
                counters.direct.add(1); counters.directBytes.add(whole);
                hold.unlock();
                if (!fill(context, file, at, dst, whole)) return false;
                hold.lock();
                at += static_cast<std::uint32_t>(whole); dst += whole; left -= whole;
                continue;
            }
            const auto begin = at - at % align;
            Window* w = following(file, begin);
            std::size_t ahead = firstBytes;
            if (w) ahead = w->ramp * 2 < windowBytes ? w->ramp * 2 : windowBytes;
            else w = oldest();
            std::size_t needed = at - begin + left;
            needed = (needed + align - 1) / align * align;
            if (ahead < needed) ahead = needed;
            if (ahead > windowBytes) ahead = windowBytes;
            if (ahead > limit - begin) ahead = limit - begin;
            w->used = 0;
            called = true;
            if (!fill(context, file, begin, w->data, ahead)) {
                // It was asked six times, and the other readers wait for the windows.
                if (away && away()) return false;
                counters.fallbacks.add(1);
                hold.unlock();
                return fill(context, file, at, dst, left);
            }
            counters.fills.add(1); counters.fillBytes.add(ahead);
            w->file = file; w->start = begin; w->used = ahead; w->ramp = ahead;
        }
        note();
        return true;
    }

private:
    struct Window {
        unsigned char* data{};
        std::uint32_t file{}, start{};
        std::size_t used{}, ramp{};
        std::uint32_t age{};
    };
#if defined(__3DS__)
    struct Lock {
        LightLock value;
        Lock() { LightLock_Init(&value); }
        void lock() { LightLock_Lock(&value); }
        void unlock() { LightLock_Unlock(&value); }
    } lock;
#else
    std::mutex lock;
#endif
    Window windowList[maxWindows]{};
    unsigned count{};
    std::size_t windowBytes{}, firstBytes{};
    std::uint32_t clock{};
    Stats counters{};

    Window* holding(std::uint32_t file, std::uint32_t at) {
        for (unsigned i = 0; i < count; ++i) {
            auto& w = windowList[i];
            if (w.used && w.file == file && at >= w.start && at - w.start < w.used) return &w;
        }
        return nullptr;
    }
    // The window this read continues: the same stream, so it keeps its window
    // and the other readers' windows survive.
    Window* following(std::uint32_t file, std::uint32_t at) {
        for (unsigned i = 0; i < count; ++i) {
            auto& w = windowList[i];
            if (w.used && w.file == file && w.start + w.used == at) return &w;
        }
        return nullptr;
    }
    Window* oldest() {
        Window* best = &windowList[0];
        for (unsigned i = 0; i < count; ++i) {
            if (!windowList[i].used) return &windowList[i];
            if (windowList[i].age < best->age) best = &windowList[i];
        }
        return best;
    }
};

}
