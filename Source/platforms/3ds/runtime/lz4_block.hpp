#pragma once
// Decodes one LZ4 block (the raw block format of github.com/lz4/lz4) with every
// length and distance checked against both buffers. Our own few lines, so the
// game and its tests need no library.
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace dusk::native::lz4 {
namespace detail {
// One unaligned load and one store on ARMv6. newlib's memcpy goes byte by byte
// when its two addresses disagree (5 to 6 ns a byte on the console).
inline std::uint32_t load(const unsigned char* from) {
    std::uint32_t word;
    std::memcpy(&word, from, 4);
    return word;
}
inline void store(unsigned char* to, std::uint32_t word) { std::memcpy(to, &word, 4); }

// Both write whole groups of 16 bytes, so up to 15 past the end.
// The two ranges of a group do not overlap.
inline void copyApart(unsigned char* to, const unsigned char* from, std::size_t bytes) {
    const auto* const end = to + bytes;
    do {
        const auto a = load(from), b = load(from + 4), c = load(from + 8), d = load(from + 12);
        store(to, a); store(to + 4, b); store(to + 8, c); store(to + 12, d);
        to += 16; from += 16;
    } while (to < end);
}
// `from` is at least four bytes behind `to`: each word is written before a
// later one reads it.
inline void copyNear(unsigned char* to, const unsigned char* from, std::size_t bytes) {
    const auto* const end = to + bytes;
    do {
        store(to, load(from)); store(to + 4, load(from + 4));
        store(to + 8, load(from + 8)); store(to + 12, load(from + 12));
        to += 16; from += 16;
    } while (to < end);
}
}

// True when `in` is one whole block of exactly `outBytes` decoded bytes.
// Writes nothing outside `out`, whatever `in` holds.
inline bool decode(const unsigned char* in, std::size_t inBytes, unsigned char* out, std::size_t outBytes) {
    using namespace detail;
    const auto* const inEnd = in + inBytes;
    auto* const outStart = out;
    auto* const outEnd = out + outBytes;
    // A length of 15 goes on in the bytes that follow, 255 at a time.
    const auto extend = [&](std::size_t& length) {
        unsigned char more;
        do {
            if (in == inEnd) return false;
            length += more = *in++;
        } while (more == 255);
        return true;
    };
    while (in != inEnd) {
        const unsigned token = *in++;
        std::size_t length = token >> 4;
        if (length == 15 && !extend(length)) return false;
        if (length) {
            const auto inLeft = std::size_t(inEnd - in), outLeft = std::size_t(outEnd - out);
            if (length > inLeft || length > outLeft) return false;
            if (inLeft - length >= 15 && outLeft - length >= 15) copyApart(out, in, length);
            else std::memcpy(out, in, length);
            in += length; out += length;
        }
        if (in == inEnd) return out == outEnd; // The last sequence has no match.

        if (inEnd - in < 2) return false;
        const std::size_t distance = in[0] | in[1] << 8;
        in += 2;
        if (!distance || distance > std::size_t(out - outStart)) return false;
        length = token & 15;
        if (length == 15 && !extend(length)) return false;
        length += 4;
        const auto outLeft = std::size_t(outEnd - out);
        if (length > outLeft) return false;
        const auto* from = out - distance;
        auto* to = out;
        out += length;
        if (outLeft - length < 15) { // Too close to the end for whole groups.
            while (to != out) *to++ = *from++;
            continue;
        }
        if (distance >= 16) { copyApart(to, from, length); continue; }
        if (distance < 4) {
            // A pattern of 1, 2 or 3 bytes also repeats every 4, 4 or 6: write
            // enough of it to copy whole words from that far back.
            *to++ = *from++; *to++ = *from++;
            if (distance != 2) *to++ = *from++;
            from = to - (distance == 3 ? 6 : 4);
        }
        copyNear(to, from, std::size_t(out - to));
    }
    return false; // Not even one token, or a match at the end.
}
}
