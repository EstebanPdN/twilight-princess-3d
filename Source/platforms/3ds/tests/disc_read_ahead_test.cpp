// Host test of runtime/disc_read_ahead.hpp: every read through the windows
// hands out the file's bytes, fails only where a plain read of the same range
// fails, asks for whole units and never past the end of the file being read.
#include "../runtime/disc_read_ahead.hpp"
#include <cassert>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <vector>

using dusk::native::DiscReadAhead;

namespace {
struct Rng {
    std::uint64_t s;
    std::uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    std::uint64_t below(std::uint64_t n) { return n ? next() % n : 0; }
};
struct File { std::vector<unsigned char> bytes; std::uint32_t align, next = 0; };
struct Source {
    std::vector<File> files;
    std::uint32_t badBegin = 0, badEnd = 0;   // a request touching this stretch of the file in turn fails
    std::uint32_t asked = 0, askedEnd = 0;    // the read in progress
    std::uint64_t calls = 0, fetched = 0;
    static bool fill(void* context, std::uint32_t file, std::uint32_t offset, void* output, std::size_t size) {
        auto& s = *static_cast<Source*>(context);
        const auto& f = s.files.at(file);
        ++s.calls; s.fetched += size;
        assert(size && offset + size <= f.bytes.size() && "a request past the end of its file");
        // Whole units, or the asked bytes alone after a failure.
        const bool units = offset % f.align == 0 && ((offset + size) % f.align == 0 || offset + size == f.bytes.size());
        assert((units || (offset >= s.asked && offset + size == s.askedEnd)) && "a request that cuts a unit");
        if (offset < s.badEnd && offset + size > s.badBegin) return false;
        std::memcpy(output, f.bytes.data() + offset, size);
        return true;
    }
    bool read(DiscReadAhead& ahead, std::uint32_t file, std::uint32_t offset, void* output, std::size_t size) {
        asked = offset; askedEnd = offset + std::uint32_t(size);
        return ahead.read(file, offset, output, size, std::uint32_t(files[file].bytes.size()), files[file].align, fill, this);
    }
};

std::size_t pickSize(Rng& rng, std::size_t left) {
    std::size_t n;
    switch (rng.below(8)) {
    case 0: n = 32; break;                                // archive and stream headers
    case 1: n = 1 + rng.below(1024); break;
    case 2: case 3: n = 8192; break;                      // the ARAM transfer buffer
    case 4: n = 16384 - 32 * rng.below(4); break;         // the Yaz0 source buffer
    case 5: n = 0x2760 * 2 + 32; break;                   // a stream block, two channels
    case 6: n = 1 + rng.below(300 * 1024); break;         // whole small files
    default: n = 1 + rng.below(1500 * 1024); break;       // whole archives
    }
    return n < left ? n : left;
}

void randomReads(unsigned windows, std::size_t window, std::size_t first, std::uint64_t seed, unsigned reads) {
    Rng rng{seed};
    Source source;
    for (unsigned i = 0; i < 40; ++i) {
        File f{std::vector<unsigned char>(1 + rng.below(rng.below(4) ? 96 * 1024 : 2 * 1024 * 1024)), rng.below(3) ? 512u : 128u * 1024};
        for (auto& b : f.bytes) b = static_cast<unsigned char>(rng.next());
        source.files.push_back(std::move(f));
    }
    std::vector<unsigned char> storage(std::size_t(windows) * window), output(2u << 20);
    DiscReadAhead ahead;
    assert(ahead.configure(storage.data(), storage.size(), windows, window, first));
    unsigned failed = 0, rescued = 0;
    for (unsigned i = 0; i < reads; ++i) {
        // A few files at once, as the DVD, ARAM, audio and game threads read.
        const auto which = std::uint32_t(rng.below(rng.below(4) ? 6 : source.files.size()));
        auto& f = source.files[which];
        const auto bytes = std::uint32_t(f.bytes.size());
        const auto kind = rng.below(10);
        const std::uint32_t offset = kind < 6 && f.next < bytes ? f.next : kind < 7 ? 0 : std::uint32_t(rng.below(bytes));
        const auto size = pickSize(rng, bytes - offset);
        // Sometimes a stretch of the card fails: the windows must fail the same reads.
        if (rng.below(50) == 0) {
            source.badBegin = std::uint32_t(rng.below(bytes));
            source.badEnd = source.badBegin + 1 + std::uint32_t(rng.below(64 * 1024));
        } else source.badBegin = source.badEnd = 0;
        const bool expected = !(offset < source.badEnd && offset + size > source.badBegin);
        std::memset(output.data(), 0xa5, size + 1);
        const bool got = source.read(ahead, which, offset, output.data(), size);
        // A read the windows already hold succeeds while that stretch of the
        // card fails (the same bytes, read earlier); one that a plain read
        // completes never fails.
        assert((got || !expected) && output[size] == 0xa5 && "the windows failed a read that a plain read completes, or wrote past it");
        if (!got) ++failed; else if (!expected) ++rescued;
        if (got) {
            assert(!std::memcmp(output.data(), f.bytes.data() + offset, size) && "different bytes");
            f.next = offset + std::uint32_t(size);
        }
    }
    const auto& st = ahead.stats();
    assert(failed > 0 && "the failing stretches were never hit");
    std::printf("PASS random reads: %u windows x %zu KiB (first %zu KiB), %u reads, %" PRIu64 " requests, %u served from memory, "
                "%u failed as a plain read, %u served from a window over a failing stretch\n",
                windows, window / 1024, first / 1024, reads, source.calls, st.fromMemory.get(), failed, rescued);
}

void sequentialStream() {
    // A 1 MiB archive read in 8 KiB steps: 128 reads, a handful of requests.
    Source source;
    for (unsigned f = 0; f < 2; ++f) {
        source.files.push_back({std::vector<unsigned char>(1u << 20), 512});
        auto& bytes = source.files.back().bytes;
        for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<unsigned char>(i * 7 + (i >> 9) + f);
    }
    std::vector<unsigned char> storage(4 * 128 * 1024);
    DiscReadAhead ahead;
    assert(ahead.configure(storage.data(), storage.size(), 4, 128 * 1024, 32 * 1024));
    unsigned char block[8192];
    for (std::uint32_t at = 0; at < 1u << 20; at += sizeof block)
        assert(source.read(ahead, 0, at, block, sizeof block) && !std::memcmp(block, source.files[0].bytes.data() + at, sizeof block));
    assert(source.calls <= 11 && source.fetched == 1u << 20);
    // A second stream keeps its own window: the first one is not fetched again.
    const auto before = source.calls;
    assert(source.read(ahead, 1, 0, block, 32) && source.read(ahead, 0, (1u << 20) - 8192, block, 8192) && source.calls == before + 1);
    // Off: every read is one plain request.
    DiscReadAhead off;
    assert(source.read(off, 0, 7, block, 32) && source.calls == before + 2 && !off.enabled());
    std::printf("PASS sequential stream: 128 reads of 8 KiB in %" PRIu64 " requests, no byte fetched twice\n", before);
}
void wholeUnits() {
    // What a loader does: an archive in one read goes straight to its memory,
    // whole or up to its last whole unit.
    Source source;
    source.files.push_back({std::vector<unsigned char>(700001, 3), 128 * 1024});
    std::vector<unsigned char> storage(2 * 256 * 1024), output(700001);
    DiscReadAhead ahead;
    assert(ahead.configure(storage.data(), storage.size(), 2, 256 * 1024, 128 * 1024));
    assert(source.read(ahead, 0, 0, output.data(), output.size()) && source.calls == 1 && ahead.stats().direct.get() == 1 && !ahead.stats().fills.get());
    assert(source.read(ahead, 0, 0, output.data(), 600000) && source.calls == 3 && ahead.stats().direct.get() == 2 && ahead.stats().fills.get() == 1);
    // Its header first, as JKRDvdRipper asks: the block is decoded once.
    assert(source.read(ahead, 0, 0, output.data(), 32) && source.calls == 4 && source.read(ahead, 0, 32, output.data(), 100000) && source.calls == 4);
    // Windows of parts of a unit would decode it many times: they stay out.
    DiscReadAhead small;
    assert(small.configure(storage.data(), storage.size(), 2, 64 * 1024, 64 * 1024));
    assert(source.read(small, 0, 0, output.data(), 32) && source.calls == 5 && !small.stats().reads.get());
    std::puts("PASS whole units: straight into the caller's memory, the rest from one window");
}
void refusedConfigurations() {
    unsigned char storage[4096];
    DiscReadAhead ahead;
    assert(!ahead.configure(nullptr, 4096, 1, 4096, 4096));
    assert(!ahead.configure(storage, 4096, 2, 4096, 4096));
    assert(!ahead.configure(storage, 4096, 1, 4096, 8192));
    assert(!ahead.configure(storage, 4096, DiscReadAhead::maxWindows + 1, 1, 1));
    assert(!ahead.enabled());
    assert(ahead.configure(storage, 4096, 1, 4096, 1024) && ahead.enabled());
    std::puts("PASS configuration: refused shapes leave the windows off");
}
}

int main() {
    refusedConfigurations();
    sequentialStream();
    wholeUnits();
    randomReads(2, 256 * 1024, 128 * 1024, 0x9e3779b97f4a7c15ull, 60000); // the game's
    randomReads(1, 4096, 4096, 0x1234567ull, 20000);
    randomReads(2, 64 * 1024, 4096, 0xdeadbeefull, 20000);
    randomReads(8, 256 * 1024, 16 * 1024, 0xc0ffeeull, 20000);
    std::puts("PASS disc read-ahead");
}
