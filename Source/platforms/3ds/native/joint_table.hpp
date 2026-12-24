#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <memory>

namespace dusk::pica {
// A ConcatView model's joints, composed with the view once per picture.
//
// J3DModel::copyNativePalette composes view x joint and the inverse
// transpose for every palette entry of every slot it is asked for, and a
// model's slots share most of their joints (DLPARTS, console: 3.5 to 11.5 ms
// of the game thread per picture). joint_reuse.hpp tried a 32-row cache keyed
// by the matrices' contents; comparing 96 bytes a lookup cost what a hit
// saved. Here a model has a row per draw matrix for one painter call and one
// view, found by its number: a row is composed on its first use and copied
// from then on, already in the form copyGamePalette leaves (values under
// 2^-62 zeroed, a fourth normal component of zero).
//
// A group belongs to a model, the painter call (J3DModel::sNativePaintSerial),
// the view (compared by value: the same model is painted again in another
// view by a mirror or a shadow), and the joint arrays the rows were read
// from. The joints of a model do not change during a painter call: mode 2
// composes every palette the ordinary way too and counts the differences.
//
// Game thread only (the producer). No row refers to the model after the call.
struct JointTable {
    // What a slot's normals are (copyNativePalette): none without lighting,
    // each joint's own largest component as the scale, 1/determinant when a
    // vertex blends several joints, or left to the vertex program (posed).
    enum Normals : unsigned { unlit, independent, blended, posed };
    struct Entry {
        // The group stamp each part was written under; none is zero.
        std::uint32_t positionStamp, normalStamp[2];
        // Largest magnitude of the blended normal, as magnitude() gives it
        // (copyGamePalette rescales a whole palette past 256: such a slot is
        // left to the ordinary way). The sign bit: the position's own, a
        // turned matrix (contracts.hpp).
        std::uint32_t largest;
        float position[3][4], normal[2][3][4];
    };
    static_assert(sizeof(Entry) == 160);
    static constexpr std::uint32_t turnedBit = 0x80000000u;
    struct Group {
        const void* model;
        const void* user;
        const void* weight;
        std::uint32_t serial, stamp, first, count;
        float view[3][4];
    };
    static constexpr unsigned groupCount = 256, probes = 8;
    std::array<Group, groupCount> groups{};
    Entry* pool{};
    unsigned capacity{}, used{}, peak{};
    std::uint32_t picture{}, lastStamp{};
    bool requested{};
    // bootMode: joint-table.txt's mode once the table is attached (the A/B
    // switch "table" changes mode between blocks and gives this back).
    unsigned mode{}, bootMode{};
    // Slots offered, slots filled from the table, palette entries copied and
    // those composed for them; slots left to the ordinary way because the
    // table or its directory was full, the palette needed the common rescale,
    // or an entry was invalid or singular (the ordinary way reports it).
    unsigned slots{}, handled{}, refs{}, composed{}, full{}, large{}, other{};
    // Mode 2.
    unsigned verified{}, different{};
    // Slots that never reach the table: draw arrays J3D already composed,
    // and billboards.
    unsigned arraySlots{}, billboardSlots{};
    Palette scratch{};

    // `memory`: entries * sizeof(Entry) bytes, kept for the process.
    bool attach(void* memory, unsigned entries) {
        if (!memory || !entries || pool) return false;
        pool = static_cast<Entry*>(memory);
        capacity = entries;
        std::memset(memory, 0, std::size_t(entries) * sizeof(Entry));
        return true;
    }
    bool active() const { return mode && pool; }

    Group* group(const void* model, std::uint32_t serial, const float (&view)[3][4], unsigned count,
                 const void* user, const void* weight) {
        if (serial != picture) {
            // Rows of an earlier painter call keep older stamps: never valid again.
            picture = serial;
            used = 0;
        }
        if (!count) return nullptr;
        const auto bits = reinterpret_cast<std::uintptr_t>(model);
        unsigned at = unsigned((bits >> 4) ^ (bits >> 12)) & (groupCount - 1);
        for (unsigned probe = 0; probe < probes; ++probe, at = (at + 1) & (groupCount - 1)) {
            auto& g = groups[at];
            if (g.serial == serial && g.stamp) {
                if (g.model == model && g.count == count && g.user == user && g.weight == weight &&
                    same(g.view, view))
                    return &g;
                continue;
            }
            // Free since this painter call began: nothing of this call lies past it.
            if (count > capacity - used) return nullptr;
            if (!++lastStamp) {
                // Four thousand million groups later: no old row may match.
                for (unsigned i = 0; i < capacity; ++i) pool[i].positionStamp = pool[i].normalStamp[0] = pool[i].normalStamp[1] = 0;
                for (auto& other : groups) other.stamp = 0;
                lastStamp = 1;
            }
            g.model = model;
            g.user = user;
            g.weight = weight;
            g.serial = serial;
            g.stamp = lastStamp;
            g.first = used;
            g.count = count;
            std::memcpy(g.view, view, sizeof g.view);
            used += count;
            peak = std::max(peak, used);
            return &g;
        }
        return nullptr;
    }

    // A float's bits without its sign order like its magnitude (NaN last).
    // Compared as integers: the VFP11 makes every float compare wait for its
    // flags, and composing a joint needed 33 to 48 of them.
    static std::uint32_t word(const float& x) {
        std::uint32_t bits;
        std::memcpy(&bits, &x, sizeof bits);
        return bits;
    }
    static std::uint32_t magnitude(const float& x) { return word(x) & 0x7fffffffu; }

    // memcmp of two matrices (the library's costs 11 cycles a word, 118).
    static bool same(const float (&a)[3][4], const float (&b)[3][4]) {
        std::uint32_t different = 0;
        for (unsigned r = 0; r < 3; ++r) {
            const float *x = a[r], *y = b[r];
            different |= (word(x[0]) ^ word(y[0])) | (word(x[1]) ^ word(y[1])) |
                         (word(x[2]) ^ word(y[2])) | (word(x[3]) ^ word(y[3]));
        }
        return !different;
    }
    // Three rows. With the alignment spelled out GCC moves four registers at
    // a time, without it word by word.
    static void copyRows(std::byte* to, const float* from) {
        std::memcpy(std::assume_aligned<4>(to), std::assume_aligned<4>(from), 3 * sizeof(Row));
    }

    // copyGamePalette's last pass: magnitudes under the smallest PICA float24
    // (and negative zero) become zero.
    static void clean(float (&rows)[3][4]) {
        constexpr auto smallest = std::bit_cast<std::uint32_t>(0x1p-62f);
        for (auto& row : rows) {
            // All four are read first: a load's result is late.
            const auto a = magnitude(row[0]), b = magnitude(row[1]), c = magnitude(row[2]), d = magnitude(row[3]);
            if (a < smallest) row[0] = 0;
            if (b < smallest) row[1] = 0;
            if (c < smallest) row[2] = 0;
            if (d < smallest) row[3] = 0;
        }
    }

    // One draw matrix's rows for `normals` as copyNativePalette and
    // copyGamePalette leave them. `plain`: its independent normals take the
    // matrix itself. False: a singular joint of a blended slot (its position
    // rows are good). Apart from fill's loop, which copies an entry composed
    // before 63 times in 100 (086).
    template<class Concat>
    [[gnu::noinline]] static bool compose(Entry& e, std::uint32_t stamp, const float (&view)[3][4],
                                          const float (&joint)[3][4], Normals normals, bool plain, Concat&& concat) {
        auto& m = e.position;
        concat(view, joint, m);
        const float a0 = m[0][0], a1 = m[0][1], a2 = m[0][2];
        const float b0 = m[1][0], b1 = m[1][1], b2 = m[1][2];
        const float c0 = m[2][0], c1 = m[2][1], c2 = m[2][2];
        clean(m);
        e.positionStamp = stamp;
        // copyNativePalette's inverse transpose, operation for operation,
        // of the product as it was before the cleaning.
        const float n00 = b1*c2 - b2*c1, n01 = b2*c0 - b0*c2, n02 = b0*c1 - b1*c0;
        const float det = a0*n00 + a1*n01 + a2*n02;
        e.largest = (e.largest & ~turnedBit) | (det < 0.f ? turnedBit : 0u);
        if (normals == unlit || normals == posed) return true;
        auto& rows = e.normal[normals - 1];
        float factor = 1.f;
        if (plain) {
            rows[0][0] = a0; rows[0][1] = a1; rows[0][2] = a2; rows[0][3] = 0;
            rows[1][0] = b0; rows[1][1] = b1; rows[1][2] = b2; rows[1][3] = 0;
            rows[2][0] = c0; rows[2][1] = c1; rows[2][2] = c2; rows[2][3] = 0;
            if (const auto most = largestOf(rows)) factor = 1.f / std::bit_cast<float>(most);
        } else {
            const float n10 = c1*a2 - c2*a1, n11 = c2*a0 - c0*a2, n12 = c0*a1 - c1*a0;
            const float n20 = a1*b2 - a2*b1, n21 = a2*b0 - a0*b2, n22 = a0*b1 - a1*b0;
            if (normals == blended && !(det < -1.e-12f || det > 1.e-12f)) return false;
            rows[0][0] = n00; rows[0][1] = n01; rows[0][2] = n02; rows[0][3] = 0;
            rows[1][0] = n10; rows[1][1] = n11; rows[1][2] = n12; rows[1][3] = 0;
            rows[2][0] = n20; rows[2][1] = n21; rows[2][2] = n22; rows[2][3] = 0;
            if (normals == blended) factor = 1.f / det;
            else if (const auto most = largestOf(rows)) factor = (det < 0.f ? -1.f : 1.f) / std::bit_cast<float>(most);
        }
        for (auto& row : rows) { row[0] *= factor; row[1] *= factor; row[2] *= factor; }
        if (normals == blended) e.largest = (e.largest & turnedBit) | largestOf(rows);
        clean(rows);
        e.normalStamp[normals - 1] = stamp;
        return true;
    }
    // The entry of draw matrix `id` composed: false without a joint, or where
    // compose fails. Out of line, for the registers of write's loop.
    template<class Joint, class Plain, class Concat>
    [[gnu::noinline]] bool refresh(Entry& e, std::uint32_t stamp, const float (&view)[3][4], unsigned id, Normals normals,
                                   Joint& joint, Plain& plain, Concat& concat) {
        const auto* source = joint(id);
        if (!source) return false;
        ++composed;
        return compose(e, stamp, view, *source, normals, normals == independent && plain(id), concat);
    }
    // The largest magnitude of a normal matrix; a NaN is passed over, as the
    // ordinary way's compares pass over it.
    static std::uint32_t largestOf(const float (&rows)[3][4]) {
        constexpr std::uint32_t infinity = 0x7f800000u;
        std::uint32_t most = 0;
        const auto take = [&](std::uint32_t x) { if (x > most && x <= infinity) most = x; };
        for (const auto& row : rows) {
            const auto a = magnitude(row[0]), b = magnitude(row[1]), c = magnitude(row[2]);
            take(a); take(b); take(c);
        }
        return most;
    }

    // The palette of `count` draw matrices `ids` (one-based) of the group's
    // model, as copyNativePalette and copyGamePalette write it together.
    // `joint(id)`: the joint's 3x4 matrix, null if the model has none there.
    // `plain(id)`: whether its independent normals take the matrix itself.
    // `concat(view, joint, out)`: the game's MTXConcat. False: nothing is
    // promised about `out`; the ordinary way writes the whole palette.
    template<class Joint, class Plain, class Concat>
    bool fill(Group& g, const float (&view)[3][4], const std::uint16_t* ids, unsigned count, Normals normals,
              Joint&& joint, Plain&& plain, Concat&& concat, Palette& out) {
        out.count = 0;
        if (!write(g, view, ids, count, normals, joint, plain, concat, reinterpret_cast<std::byte*>(out.position.data()),
                   reinterpret_cast<std::byte*>(out.normal.data()), out.form)) return false;
        out.count = count;
        return true;
    }
    // The same rows at two word-aligned places: a palette's, or a queue
    // record's. `normal` is written for independent and blended normals only,
    // `form` when it succeeds.
    template<class Joint, class Plain, class Concat>
    bool write(Group& g, const float (&view)[3][4], const std::uint16_t* ids, unsigned count, Normals normals,
               Joint&& joint, Plain&& plain, Concat&& concat, std::byte* position, std::byte* normal, NormalForm& form) {
        const bool rows = normals == independent || normals == blended;
        if (!count || count > (rows ? separateNormals : paletteSize)) { ++other; return false; }
        std::uint32_t largest = 0, turned = 0;
        for (unsigned n = 0; n < count; ++n) {
            const unsigned id = ids[n];
            if (!id || id > g.count) { ++other; return false; }
            Entry& e = pool[g.first + id - 1];
            if (e.positionStamp != g.stamp || (rows && e.normalStamp[normals - 1] != g.stamp)) {
                if (!refresh(e, g.stamp, view, id, normals, joint, plain, concat)) { ++other; return false; }
            }
            static_assert(sizeof(Row) == 16 && sizeof e.position == 48);
            copyRows(position + n * sizeof e.position, e.position[0]);
            turned |= e.largest;
            if (rows) {
                copyRows(normal + n * sizeof e.position, e.normal[normals - 1][0]);
                if (normals == blended) largest = std::max(largest, e.largest & ~turnedBit);
            }
        }
        refs += count;
        // copyGamePalette divides every normal of such a palette by a common
        // power of two before the zeroing: not what the rows hold.
        if (largest > magnitude(256.f) && largest < 0x7f800000u) { ++large; return false; }
        form = rows ? NormalForm::rows : turned & turnedBit ? NormalForm::mirrored : NormalForm::posed;
        ++handled;
        return true;
    }

    // Mode 2: the ordinary palette against the table's. An ordinary refusal
    // of a slot the table filled is a difference too (`ordinary` false).
    void verify(bool ordinary, const Palette& expected) {
        ++verified;
        const std::size_t bytes = std::size_t(scratch.count) * 3 * sizeof(Row);
        if (!ordinary || expected.count != scratch.count || expected.form != scratch.form ||
            std::memcmp(expected.position.data(), scratch.position.data(), bytes) ||
            (scratch.form == NormalForm::rows && std::memcmp(expected.normal.data(), scratch.normal.data(), bytes)))
            ++different;
    }
};
inline JointTable jointTable;
}
