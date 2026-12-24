#pragma once
// Shared by the programs of Tools/3ds/test_repeated_work.py that run the game's own collision code
// (blades, shadows, walks): what that code stands on, and the files of random rooms (.kcl and .plc)
// and objects (.dzb) as the disc has them.
#include "repeated_work.hpp"
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include "d/dolzel.h"
#include "d/d_bg_w.h"
#include "d/d_bg_w_kcol.h"
#include "d/d_native_logic.h"

// ---- what the collision code stands on ----
namespace dNativeLogic {
Census census;
bool g_split;
}  // namespace dNativeLogic
extern "C" {
int dusk_native_frsqrte_mode = 1;
}
void OSPanic(const char* file, int line, const char*, ...) {
    std::printf("PANIC %s:%d\n", file, line);
    std::exit(1);
}
void OSReport(const char*, ...) {}
// The game never frees a mesh's tables one by one: they go with their heap.
static std::vector<void*> meshTables;
static void* (*tableRoom)(std::size_t);  // where a test keeps them itself, already zeroed
static void* newTable(std::size_t size) { return tableRoom ? tableRoom(size) : meshTables.emplace_back(std::calloc(1, size)); }
static void freeTables() {
    for (void* table : meshTables) std::free(table);
    meshTables.clear();
}
void* operator new(std::size_t size, JKRHeapToken, int) noexcept { return newTable(size); }
void* operator new[](std::size_t size, JKRHeapToken, int) noexcept { return newTable(size); }
void operator delete(void*, JKRHeapToken) noexcept {}
void operator delete[](void*, JKRHeapToken) noexcept {}

namespace {
std::vector<u8> loadFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

// A file in the making: big-endian values at byte offsets.
struct FileMaker {
    Random& r;
    std::vector<u8> bytes;
    explicit FileMaker(Random& random) : r(random) {}
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    void put32(std::size_t at, u32 v) {
        for (int i = 0; i < 4; i++) bytes[at + i] = u8(v >> (24 - 8 * i));
    }
    void put16(std::size_t at, unsigned v) {
        bytes[at] = u8(v >> 8);
        bytes[at + 1] = u8(v);
    }
    void putReal(std::size_t at, f32 v) {
        u32 bits;
        std::memcpy(&bits, &v, 4);
        put32(at, bits);
    }
};

// ---- random collision: a block tree with the prisms of random triangles ----
struct Triangle {
    cXyz p[3];
};
struct RoomMaker : FileMaker {
    using FileMaker::FileMaker;
    void vec(const cXyz& v) {
        const std::size_t at = bytes.size();
        bytes.resize(at + 12);
        putReal(at, v.x), putReal(at + 4, v.y), putReal(at + 8, v.z);
    }
    static cXyz cross(const cXyz& a, const cXyz& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
    static f32 dot(const cXyz& a, const cXyz& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    static cXyz unit(const cXyz& a) {
        const f32 length = std::sqrt(dot(a, a));
        return length > 0 ? cXyz(a.x / length, a.y / length, a.z / length) : cXyz(0, 0, 0);
    }
    // The .kcl of `triangles` inside a cube of 2048 units at `low`, in blocks of 256 whose busy ones are split once.
    std::vector<u8> kcl(const std::vector<Triangle>& triangles, const cXyz& low, unsigned codes) {
        const unsigned n = unsigned(triangles.size());
        bytes.assign(0x38, 0);
        put32(0, 0x38);
        for (const auto& t : triangles) vec(t.p[0]);
        put32(4, u32(bytes.size()));
        std::vector<f32> heights;
        for (const auto& t : triangles) {
            const cXyz ab = t.p[1] - t.p[0], ac = t.p[2] - t.p[0], bc = t.p[2] - t.p[1];
            const cXyz face = unit(cross(ab, ac));
            cXyz far = unit(cross(bc, face));
            if (dot(far, ab) < 0) far = far * -1.0f;
            vec(face);
            vec(unit(cross(ac, face)));
            vec(unit(cross(face, ab)));
            // Now and then an edge that makes no corner.
            vec(r.below(40) ? far : face);
            heights.push_back(dot(far, ab));
        }
        put32(8, u32(bytes.size() - 16 + 4));  // slot 0 lies over the end of the normals
        bytes.resize(bytes.size() + 4);
        for (unsigned i = 0; i < n; i++) {
            const std::size_t at = bytes.size();
            bytes.resize(at + 16);
            putReal(at, heights[i]);
            const unsigned fields[6] = {i, 4 * i, 4 * i + 1, 4 * i + 2, 4 * i + 3, r.below(codes)};
            for (int f = 0; f < 6; f++) put16(at + 4 + 2 * f, fields[f]);
        }
        const std::size_t blocks = bytes.size();
        put32(12, u32(blocks));
        putReal(16, 30.0f);
        putReal(20, low.x), putReal(24, low.y), putReal(28, low.z);
        for (int axis = 0; axis < 3; axis++) put32(32 + 4 * axis, ~2047u);
        put32(44, 8), put32(48, 3), put32(52, 6);
        // Node words first, then the lists, as in the game's files.
        std::vector<u32> words(512);
        std::vector<std::pair<unsigned, std::vector<unsigned>>> lists;  // the word that names it (base in the high half), its prisms
        std::vector<unsigned> bases(512, 0);
        const auto touching = [&](int x, int y, int z, int size) {
            std::vector<unsigned> in;
            for (unsigned i = 0; i < n; i++) {
                const int at[3] = {x, y, z};
                const f32 from[3] = {low.x, low.y, low.z};
                bool out = false;
                for (int axis = 0; axis < 3; axis++) {
                    f32 a = 1e9f, b = -1e9f;
                    for (const auto& p : triangles[i].p) {
                        const f32 v = (&p.x)[axis] - from[axis];
                        a = std::min(a, v), b = std::max(b, v);
                    }
                    out = out || b < f32(at[axis]) - 2 || a > f32(at[axis] + size) + 2;
                }
                if (!out) in.push_back(i + 1);
            }
            for (std::size_t i = in.size(); i > 1; i--) std::swap(in[i - 1], in[r.below(unsigned(i))]);
            return in;
        };
        for (int cell = 0; cell < 512; cell++) {
            const int x = (cell & 7) * 256, y = (cell >> 3 & 7) * 256, z = (cell >> 6) * 256;
            auto in = touching(x, y, z, 256);
            if (in.size() <= 6) {
                lists.push_back({unsigned(cell), in});
                continue;
            }
            const unsigned child = unsigned(words.size());
            words[cell] = child * 4;
            for (int c = 0; c < 8; c++) {
                words.push_back(0);
                bases.push_back(child * 4);
                lists.push_back({child + c, touching(x + (c & 1) * 128, y + (c >> 1 & 1) * 128, z + (c >> 2) * 128, 128)});
            }
        }
        std::vector<unsigned> elements;
        for (const auto& [word, in] : lists) {
            const unsigned at = unsigned(words.size() * 4 + elements.size() * 2);
            words[word] = 0x80000000u | (at - bases[word]);
            elements.push_back(0xFFFF);  // never read
            elements.insert(elements.end(), in.begin(), in.end());
            elements.push_back(0);
        }
        bytes.resize(blocks + words.size() * 4 + elements.size() * 2);
        for (std::size_t i = 0; i < words.size(); i++) put32(blocks + 4 * i, words[i]);
        for (std::size_t i = 0; i < elements.size(); i++) put16(blocks + words.size() * 4 + 2 * i, elements[i]);
        return bytes;
    }
    std::vector<u8> plc(unsigned codes) {
        bytes.assign(8 + 20 * codes, 0);
        std::memcpy(bytes.data(), "SPLC", 4);
        put16(4, 20), put16(6, codes);
        for (unsigned i = 0; i < codes; i++) put32(8 + 20 * i, r.below(4) ? 0 : 1u << (r.below(2) ? 22 : 17));
        return bytes;
    }
    std::vector<Triangle> triangles(const cXyz& low) {
        std::vector<Triangle> all;
        const unsigned n = 20 + r.below(400);
        while (all.size() < n) {
            const cXyz at(low.x + real(0, 2047), low.y + real(300, 1200), low.z + real(0, 2047));
            const unsigned kind = r.below(3);  // floor, wall, any
            const f32 size = real(5, r.below(6) ? 200 : 900);
            Triangle t;
            for (auto& p : t.p) {
                p = cXyz(at.x + real(-size, size), at.y + real(-size, size) * (kind == 0 ? 0.1f : 1.0f), at.z + real(-size, size) * (kind == 1 ? 0.1f : 1.0f));
                p.x = std::min(std::max(p.x, low.x), low.x + 2047), p.y = std::min(std::max(p.y, low.y), low.y + 2047), p.z = std::min(std::max(p.z, low.z), low.z + 2047);
            }
            all.push_back(t);
        }
        return all;
    }
};

// ---- the .dzb of a random mesh: blocks of triangles, an 8-way tree over them, groups in a tree ----
struct MeshMaker : FileMaker {
    using FileMaker::FileMaker;
    std::size_t room(std::size_t size) {
        const std::size_t at = bytes.size();
        bytes.resize(at + ((size + 3) & ~std::size_t(3)));
        return at;
    }
    // varied: a third level of groups, where the water flag counts, and polygons that let some checks through.
    std::vector<u8> dzb(bool varied = false) {
        const unsigned vertices = 3 + r.below(60), triangles = 1 + r.below(90), blocks = 1 + r.below(std::min(triangles, 12u));
        const unsigned groups = 1 + r.below(varied ? 8 : 4), third = varied ? 3 : groups, infos = varied ? 4 : 1;
        bytes.assign(0x34, 0);
        const std::size_t v = room(12 * vertices);
        for (unsigned i = 0; i < 3 * vertices; i++) {
            putReal(v + 4 * i, r.below(9) ? real(-400, 400) : f32(int(r.below(5)) - 2) * 100.f);
        }
        const std::size_t t = room(10 * triangles);
        for (unsigned i = 0; i < triangles; i++) {
            // Now and then a triangle without a surface: no class takes it.
            const unsigned a = r.below(vertices), b = r.below(20) ? r.below(vertices) : a;
            put16(t + 10 * i, a), put16(t + 10 * i + 2, b), put16(t + 10 * i + 4, r.below(vertices));
            if (varied) put16(t + 10 * i + 6, r.below(infos));
        }
        // Blocks in the order of their triangles, each with one at least.
        const std::size_t b = room(2 * blocks);
        unsigned from = 0;
        for (unsigned i = 0; i < blocks; i++) {
            put16(b + 2 * i, from);
            from += 1 + r.below(triangles - from - (blocks - 1 - i));
        }
        // One tree a group: a node over leaves, or one leaf; a leaf without a block now and then (no query may meet one).
        std::vector<std::vector<unsigned>> nodes;
        std::vector<unsigned> roots(groups, 0xFFFF);
        unsigned given = 0;
        for (unsigned g = 0; g < groups; g++) {
            const unsigned left = blocks - given, mine = g + 1 == groups ? left : r.below(left + 1);
            if (mine == 0) continue;
            roots[g] = unsigned(nodes.size());
            std::vector<unsigned> open{roots[g]};
            nodes.push_back({});
            for (unsigned i = 0; i < mine; i++) {
                std::vector<unsigned>& node = nodes[open.back()];
                if (node.size() == 7) {  // the last child goes on
                    const unsigned next = unsigned(nodes.size());
                    node.push_back(next);
                    nodes.push_back({});
                    open.push_back(next);
                }
                const unsigned leaf = unsigned(nodes.size());
                nodes[open.back()].push_back(leaf);
                nodes.push_back({0x10000u | (r.below(25) || varied ? given : 0xFFFF)});
                given++;
            }
        }
        const std::size_t tree = room(20 * nodes.size());
        for (std::size_t i = 0; i < nodes.size(); i++) {
            const bool leaf = nodes[i].size() == 1 && (nodes[i][0] & 0x10000);
            put16(tree + 20 * i, leaf);
            for (unsigned c = 0; c < 8; c++) put16(tree + 20 * i + 4 + 2 * c, c < nodes[i].size() ? nodes[i][c] & 0xFFFF : 0xFFFF);
        }
        const std::size_t g = room(0x34 * groups), name = room(4);
        for (unsigned i = 0; i < groups; i++) {
            const std::size_t at = g + 0x34 * i;
            put32(at, u32(name));
            // Group 0 is the root; its children are those before `third`, the others are children of group 1.
            put16(at + 0x24, i == 0 ? 0xFFFF : i < third ? 0 : 1);
            put16(at + 0x26, i && i + 1 < groups && i + 1 != third ? i + 1 : 0xFFFF);
            put16(at + 0x28, i == 0 && groups > 1 ? 1 : i == 1 && groups > third ? third : 0xFFFF);
            put16(at + 0x2E, roots[i]);
            if (i >= third) put32(at + 0x30, r.below(2) << 8);
        }
        const std::size_t info = room(16 * infos);
        for (unsigned i = 4; i < 4 * infos; i++) put32(info + 4 * i, u32(r.next() & r.next()));
        const u32 header[13] = {vertices, u32(v), triangles, u32(t), blocks, u32(b), u32(nodes.size()), u32(tree), groups, u32(g), infos, u32(info), 0};
        for (int i = 0; i < 13; i++) put32(4 * i, header[i]);
        return bytes;
    }
};

// cBgS::ConvDzb, for this computer.
cBgD_t* loaded(std::vector<u8>& file) {
    auto* data = reinterpret_cast<cBgD_t*>(file.data());
    data->m_v_tbl.setBase(data), data->m_t_tbl.setBase(data), data->m_b_tbl.setBase(data);
    data->m_tree_tbl.setBase(data), data->m_g_tbl.setBase(data), data->m_ti_tbl.setBase(data);
    u8* const values = reinterpret_cast<u8*>(static_cast<cBgD_Vtx_t*>(data->m_v_tbl));
    for (int i = 0; i < data->m_v_num * 3; i++) std::reverse(values + 4 * i, values + 4 * i + 4);
    return data;
}
}  // namespace
