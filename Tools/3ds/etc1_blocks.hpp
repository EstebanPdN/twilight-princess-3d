// The blocks of rg_etc1's pack_etc1_block at medium quality without dithering,
// the same bytes in a fraction of the time: one look at all eight texels, and
// none where what a base colour has at least is more than what another gave.
// After rg_etc1 (zlib license), whose source is compiled in as it is for its
// tables and for halves of one colour.
// test_native_texture_compression.py compares the two.
#pragma once
#include "rg_etc1.cpp"
#include <algorithm>
#include <cstdint>

namespace etc1_blocks {
using Lanes = short __attribute__((ext_vector_type(8)));
using Unsigned = unsigned short __attribute__((ext_vector_type(8)));
using rg_etc1::color_quad_u8;

struct Found { std::uint64_t error; unsigned char colour[3]; unsigned table; Lanes selectors; };

// What each table makes of a value of a channel, and how the values differ.
struct Steps {
    short first[256][8], step[256][8][3], all[256][8][4];
    Steps() {
        for (int v = 0; v < 256; ++v) for (int t = 0; t < 8; ++t) {
            for (int s = 0; s < 4; ++s) all[v][t][s] = short(std::clamp(v + rg_etc1::g_etc1_inten_tables[t][s], 0, 255));
            first[v][t] = all[v][t][0];
            for (int s = 0; s < 3; ++s) step[v][t][s] = short(all[v][t][s + 1] - all[v][t][s]);
        }
    }
};

class Half {
public:
    Half(const color_quad_u8* pixels, bool four, const unsigned char* near) : four_(four), limit_(four ? 15 : 31), near_(near) {
        for (int i = 0; i < 8; ++i) for (int c = 0; c < 3; ++c) { at_[c][i] = pixels[i].c[c]; sum_[c] += pixels[i].c[c]; }
        twice_ = Lanes((at_[0] + at_[1] + at_[2]) * 2);
        for (int c = 0; c < 3; ++c) {
            apart_[c] = Lanes(at_[c] - at_[(c + 1) % 3]);
            average_[c] = float(sum_[c]) * (1 / 8.f);
            middle_[c] = nearest(average_[c]);
        }
        best_.error = ~std::uint64_t{};
    }
    // Base colours around the average one, and from each better one on those that its selectors ask for.
    bool search(const int* deltas, int count) {
        for (int z = 0; z < count; ++z) for (int y = 0; y < count; ++y) for (int x = 0; x < count; ++x) {
            const int from[3] = {middle_[0] + deltas[x], middle_[1] + deltas[y], middle_[2] + deltas[z]};
            if (std::min({from[0], from[1], from[2]}) < 0 || std::max({from[0], from[1], from[2]}) > limit_ || !better(from)) continue;
            for (int trials = deltas[x] | deltas[y] | deltas[z] ? 2 : 4; trials--;) {
                int moved[3], next[3];
                for (int c = 0; c < 3; ++c) {
                    const int base = scaled(best_.colour[c]);
                    moved[c] = 0;
                    for (int i = 0; i < 8; ++i) moved[c] += steps().all[base][best_.table][best_.selectors[i]] - base;
                }
                if (!moved[0] && !moved[1] && !moved[2]) break;
                for (int c = 0; c < 3; ++c) next[c] = nearest(average_[c] - float(moved[c]) / 8);
                if (std::equal(next, next + 3, from) || std::equal(next, next + 3, best_.colour) || std::equal(next, next + 3, middle_) || !better(next)) break;
            }
        }
        return best_.error != ~std::uint64_t{};
    }
    const Found& best() const { return best_; }

private:
    static const Steps& steps() { static const Steps made; return made; }
    int scaled(int c) const { return four_ ? c << 4 | c : c << 3 | c >> 2; }
    int nearest(float value) const { return std::clamp(int(value * float(limit_) / 255.f + .5f), 0, limit_); }
    static unsigned total(Unsigned low, Unsigned high) { return unsigned(__builtin_reduce_add(low)) + 256u * __builtin_reduce_add(high); }
    bool better(const int (&colour)[3]) {
        if (near_) for (int c = 0; c < 3; ++c) if (const int d = colour[c] - near_[c]; d < -4 || d > 3) return false;
        const int base[3] = {scaled(colour[0]), scaled(colour[1]), scaled(colour[2])};
        // Two channels of a block differ by no more than those of its base colour, clamped
        // or not, and three errors have at least a third of the squares of their differences.
        Unsigned low = 0, high = 0;
        for (int c = 0; c < 3; ++c) {
            const Lanes d = short(base[c] - base[(c + 1) % 3]);
            const Lanes off = apart_[c] - __builtin_elementwise_min(__builtin_elementwise_max(apart_[c], __builtin_elementwise_min(d, Lanes(0))), __builtin_elementwise_max(d, Lanes(0)));
            const Unsigned most = __builtin_convertvector(__builtin_elementwise_min(__builtin_elementwise_abs(off), Lanes(255)), Unsigned), square = most * most;
            low += square & 255; high += square >> 8;
        }
        if (total(low, high) >= 3 * best_.error) return false; // (never at first: three times that is still far more)
        const auto& s = steps();
        std::uint64_t least = ~std::uint64_t{};
        unsigned table = 0;
        Lanes selectors = 0;
        for (int t = 7; t >= 0; --t) {
            const auto &r = s.all[base[0]][t], &g = s.all[base[1]][t], &b = s.all[base[2]][t];
            const short sums[4] = {short(r[0] + g[0] + b[0]), short(r[1] + g[1] + b[1]), short(r[2] + g[2] + b[2]), short(r[3] + g[3] + b[3])};
            // The texels in the order of their brightness take the selectors in theirs.
            const Lanes past[3] = {twice_ >= Lanes(short(sums[0] + sums[1])), twice_ >= Lanes(short(sums[1] + sums[2])), twice_ >= Lanes(short(sums[2] + sums[3]))};
            Unsigned lows = 0, highs = 0;
            for (int c = 0; c < 3; ++c) {
                const auto& step = s.step[base[c]][t];
                const Lanes made = Lanes(s.first[base[c]][t]) + (Lanes(step[0]) & past[0]) + (Lanes(step[1]) & past[1]) + (Lanes(step[2]) & past[2]);
                const Unsigned off = __builtin_convertvector(at_[c] - made, Unsigned), square = off * off;
                lows += square & 255; highs += square >> 8;
            }
            if (const std::uint64_t error = total(lows, highs); error < least) { least = error; table = unsigned(t); selectors = -(past[0] + past[1] + past[2]); }
        }
        if (least >= best_.error) return false;
        best_ = {least, {(unsigned char)colour[0], (unsigned char)colour[1], (unsigned char)colour[2]}, table, selectors};
        return true;
    }

    bool four_;
    int limit_;
    const unsigned char* near_; // the other half's colour, for one told as the difference from it
    Lanes at_[3]{}, apart_[3]{}, twice_{};
    int sum_[3]{}, middle_[3]{};
    float average_[3]{};
    Found best_{};
};

inline bool plain(const color_quad_u8* pixels, int count) {
    return std::all_of(pixels, pixels + count, [&](const color_quad_u8& p) { return p.m_u32 == pixels->m_u32; });
}

inline void pack(unsigned char (&block)[8], const unsigned* texels) {
    const auto* pixels = reinterpret_cast<const color_quad_u8*>(texels);
    if (plain(pixels, 16)) {
        rg_etc1::pack_etc1_block_solid_color(*reinterpret_cast<rg_etc1::etc1_block*>(block), &pixels[0].r);
        return;
    }
    static constexpr int beside[] = {-1, 0, 1}, further[] = {-3, -2, 2, 3};
    std::uint64_t least = ~std::uint64_t{};
    Found best[2]{};
    bool best_flip = false, best_four = false;
    for (const bool flip : {false, true}) for (const bool four : {false, true}) {
        Found halves[2];
        std::uint64_t error = 0;
        for (int half = 0; half < 2; ++half) {
            color_quad_u8 own[8];
            for (int i = 0; i < 8; ++i) own[i] = pixels[flip ? half * 8 + i : half * 2 + i / 4 + i % 4 * 4];
            Half search(own, four, half && !four ? halves[0].colour : nullptr);
            if (!search.search(beside, 3)) { error = least; break; }
            if (search.best().error > 3000) search.search(further, 4);
            halves[half] = search.best();
            if ((half || four) && plain(own, 8)) {
                unsigned char selectors[8];
                rg_etc1::etc1_optimizer::results one;
                one.m_error = ~std::uint64_t{};
                one.m_n = 8;
                one.m_pSelectors = selectors;
                color_quad_u8 other(halves[0].colour[0], halves[0].colour[1], halves[0].colour[2]);
                rg_etc1::pack_etc1_block_solid_color_constrained(one, 8, &own[0].r, !four, half && !four ? &other : nullptr);
                if (one.m_error < halves[half].error) {
                    const auto& c = one.m_block_color_unscaled;
                    halves[half] = {one.m_error, {c.r, c.g, c.b}, one.m_block_inten_table, Lanes(short(selectors[0]))};
                }
            }
            if ((error += halves[half].error) >= least) break;
        }
        if (error >= least) continue;
        least = error; best[0] = halves[0]; best[1] = halves[1]; best_flip = flip; best_four = four;
    }
    for (int c = 0; c < 3; ++c) {
        const int one = best[0].colour[c], two = best[1].colour[c];
        block[c] = static_cast<unsigned char>(best_four ? one << 4 | two : one << 3 | ((two - one) & 7));
    }
    block[3] = static_cast<unsigned char>(best[0].table << 5 | best[1].table << 2 | unsigned(!best_four) << 1 | unsigned(best_flip));
    unsigned low = 0, high = 0;
    for (int half = 0; half < 2; ++half) for (int i = 0; i < 8; ++i) {
        const int x = best_flip ? i % 4 : half * 2 + i / 4, y = best_flip ? half * 2 + i / 4 : i % 4;
        const unsigned bits = rg_etc1::g_selector_index_to_etc1[best[half].selectors[i]];
        low |= (bits & 1) << (x * 4 + y); high |= (bits >> 1) << (x * 4 + y);
    }
    block[4] = static_cast<unsigned char>(high >> 8); block[5] = static_cast<unsigned char>(high);
    block[6] = static_cast<unsigned char>(low >> 8); block[7] = static_cast<unsigned char>(low);
}
}
