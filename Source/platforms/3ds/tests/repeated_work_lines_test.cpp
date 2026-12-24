// The game's lines (m_Do_ext.cpp mDoExt_3DlineMat0_c and mDoExt_3DlineMat1_c) sent to the drawing core as
// the points they go through (logic.txt lines, native/lines.hpp) against the strips update() makes of them.
// The game's own text, from init() to the packet's draw, holds every material twice: one with the rule off,
// one with the rule on, in verify mode or switched between two pictures, or between an update and its draw.
// Every corner of every triangle that reaches the renderer must be the same to the last bit, in the same
// order and with the same state. The records are drawn after the game has overwritten all its points: they
// name none of its memory. Verify mode must see a point that moves between the update and the draw, and a
// record that is refused must cost its own material and no other. Half of the worlds flush denormals to
// zero, as the console does.
#include "repeated_work.hpp"
#include <cmath>
#include "d/dolzel.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo.h"
#include "d/d_native_lod.h"
#include "d/d_native_logic.h"
#include "f_op/f_op_view.h"
#include "helpers/native_paint_label.h"
#include "helpers/platform_features.h"
#include "helpers/native_texobj.h"
#include "JSystem/J2DGraph/J2DNative.h"
#include "JSystem/J2DGraph/J2DNativeLook.h"
#include "m_Do/m_Do_ext.h"
#include "../native/game_draw_api.hpp"
#include "../runtime/texture_resources.hpp"
static std::vector<u32> l_seen;  // the light of the vertices as it is before it is cut to 8 bits
static f32 seen(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, 4);
    l_seen.push_back(bits);
    return value;
}
#include "cut_lines.hpp"

// ---- what the lines stand on ----
extern "C" {
int dusk_native_rnd_mode = 1, dusk_native_frsqrte_mode = 1, dusk_native_fmaf_mode = 1;
unsigned dusk_native_math_checks, dusk_native_math_mismatches;
}
namespace dNativeLogic {
Config l_config;
Census census;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
void OSReport(const char*, ...) {}
void OSPanic(const char* file, int line, const char*, ...) {
    std::printf("PANIC %s:%d\n", file, line);
    std::exit(1);
}
int J3DPacket::entry(J3DDrawBuffer*) { return 1; }
void J3DPacket::draw() {}
Mtx J3DSys::mCurrentMtx;
J3DSys::J3DSys() {}
J3DSys j3dSys;

namespace {
namespace pica = dusk::pica;
std::vector<void*> l_heap;
void* taken(std::size_t size) { return l_heap.emplace_back(std::calloc(1, size)); }
view_class* eyeView() {
    alignas(16) static u8 memory[sizeof(view_class)];
    return reinterpret_cast<view_class*>(memory);
}

struct ListPacket {
    void entryImm(J3DPacket*, u16) {}
};
ListPacket* listPacket() {
    static ListPacket list;
    return &list;
}

// What the rest of the game gives a picture's lines.
struct {
    std::vector<dKy_nativeLight> lights;
    GXColor ambient;
    pica::Matrix camera;
    f32 scaleU, scaleV, fogStart;
    bool frame;
} l_world;

// One thing the renderer was sent: the state of the draw and a corner for each of its indices, or a record.
struct Sent {
    pica::game::FlatDraw draw;
    std::vector<pica::Vertex> corners;
    std::vector<u32> record;  // the points
    pica::LineFrame frame;
};
std::vector<Sent> l_sent;
int l_refuse = -1;  // the record of the picture that is not taken
int l_records;
}  // namespace

void* operator new(std::size_t size, JKRHeapToken, int) noexcept { return taken(size); }
void* operator new[](std::size_t size, JKRHeapToken, int) noexcept { return taken(size); }
void* operator new(std::size_t size, JKRHeapToken) noexcept { return taken(size); }
void* operator new[](std::size_t size, JKRHeapToken) noexcept { return taken(size); }
void operator delete(void*, JKRHeapToken) noexcept {}
void operator delete[](void*, JKRHeapToken) noexcept {}
extern "C" void DCStoreRangeNoSync(void*, u32) {}

GXColor dKy_Global_amb_color(dKy_tevstr_c*) { return l_world.ambient; }
int dKy_nativeGlobalLights(dKy_nativeLight* out, int, u32 mask) {
    expect(mask == 0xfc, "the lights of the lines", 0, mask);
    std::copy(l_world.lights.begin(), l_world.lights.end(), out);
    return int(l_world.lights.size());
}
void mDoExt_nativeWorldFog(pica::LinearFog& fog) { fog.supplied = true, fog.start = l_world.fogStart; }
namespace dusk::native {
bool retainArchiveTextureForLifetime(const void*, std::uint64_t) { return true; }
const char* textureResourceFailure() { return ""; }
}  // namespace dusk::native
bool j2dnative::bindMap(const Map&, pica::images::View& view, pica::Sampler& sampler, bool) {
    view = {}, sampler = {};
    view.scaleU = l_world.scaleU, view.scaleV = l_world.scaleV;
    return true;
}
namespace dusk::pica::game {
bool frameActive() { return l_world.frame; }
bool prepareFlatCamera(FlatDraw& out) {
    out.viewProjection = l_world.camera;
    return true;
}
bool compileFlatNative(const NativeProgram& program, const SourcePixel&, CompiledSource& out, SourceError*) {
    out = {};
    out.material.value = 7 + program.textureMask;
    return true;
}
// The renderer's copy: magnitudes under 2^-62 are zero (flatRecord).
bool drawFlat(const FlatDraw& draw, std::span<const Vertex> vertices, std::span<const std::uint16_t> indices) {
    Sent sent{draw, {}, {}, {}};
    for (std::uint16_t i : indices) {
        Vertex v = vertices[i];
        for (float& value : v.position) value = settleFlat(value);
        for (float& value : v.uv[0]) value = settleFlat(value);
        sent.corners.push_back(v);
    }
    l_sent.push_back(std::move(sent));
    return true;
}
bool drawLines(const FlatDraw& draw, const LineFrame& frame, void (*fill)(void*, std::byte*), void* context) {
    if (l_records++ == l_refuse || !linestrips::valid(frame)) return false;
    Sent sent{draw, {}, std::vector<u32>(linestrips::pointBytes(frame) / 4 + 1), frame};
    sent.record.back() = 0x5EA1ED;
    fill(context, reinterpret_cast<std::byte*>(sent.record.data()));
    expect(sent.record.back() == 0x5EA1ED, "points beyond the end of a record", 0);
    l_sent.push_back(std::move(sent));
    return true;
}
}  // namespace dusk::pica::game

#define dComIfGd_getView eyeView
#define dComIfGd_getListPacket listPacket
#include "cut_update.inc"
#include "cut_draw.inc"

namespace {
struct {
    unsigned long long pictures, corners, records, checks, caught, switched, refused, tooLarge, inEye, inLight, atLimit, lit, misled;
} totals;

void flushDenormals(bool on) {
#if defined(__aarch64__)
    unsigned long long mode;
    __asm__ volatile("mrs %0, fpcr" : "=r"(mode));
    mode = on ? mode | 1ull << 24 : mode & ~(1ull << 24);
    __asm__ volatile("msr fpcr, %0" : : "r"(mode));
#elif defined(__x86_64__)
    __builtin_ia32_ldmxcsr(on ? __builtin_ia32_stmxcsr() | 0x8040 : __builtin_ia32_stmxcsr() & ~0x8040u);
#endif
}

// A material twice: [0] with the rule off, [1] with the rule.
struct Material {
    int lines, points, kind;
    bool sized;
    mDoExt_3DlineMat_c* mat[2];
    cXyz* place(int which, int line) const {
        return kind ? static_cast<mDoExt_3DlineMat1_c*>(mat[which])->getPos(line) : static_cast<mDoExt_3DlineMat0_c*>(mat[which])->getPos(line);
    }
    f32* size(int which, int line) const {
        return kind ? static_cast<mDoExt_3DlineMat1_c*>(mat[which])->getSize(line) : static_cast<mDoExt_3DlineMat0_c*>(mat[which])->getSize(line);
    }
};
// How a picture asks for a material.
struct Asked {
    int points, taper;
    f32 width;
    bool sized, lit;
    u8 fade;
    GXColor color;
    int shown;  // the points the lines have in the picture
    unsigned mode;
    bool moved;
};

struct World {
    Random& r;
    unsigned long long seed;
    std::vector<Material> materials;
    bool upright = false;  // a picture of lines that hang straight down, with lights right above them
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }

    World(Random& random, unsigned long long number) : r(random), seed(number) {
        static ResTIMG image;
        const int kind = int(r.below(2));
        for (int i = 0, count = 1 + int(r.below(4)); i < count; i++) {
            static const int lines[] = {1, 1, 1, 2, 4, 13, 22, 60}, points[] = {2, 3, 5, 8, 15, 16, 17, 20, 32, 33, 63, 110};
            Material m = {lines[r.below(8)], points[r.below(12)], kind, r.below(2) != 0, {}};
            m.points = std::min(m.points, 1400 / m.lines);
            for (mDoExt_3DlineMat_c*& mat : m.mat) {
                if (kind) {
                    auto* made = new (taken(sizeof(mDoExt_3DlineMat1_c))) mDoExt_3DlineMat1_c;
                    expect(made->init(u16(m.lines), u16(m.points), &image, m.sized) != 0, "a material that is made", seed);
                    mat = made;
                } else {
                    auto* made = new (taken(sizeof(mDoExt_3DlineMat0_c))) mDoExt_3DlineMat0_c;
                    expect(made->init(u16(m.lines), u16(m.points), m.sized) != 0, "a material that is made", seed);
                    mat = made;
                }
            }
            materials.push_back(m);
        }
    }

    // A line that wanders, with points in one place or nearly so.
    void wander(cXyz* line, int points, f32 step, const cXyz& from) {
        const bool straight = upright || r.below(3) == 0;
        cXyz way(real(-1, 1), real(-1, 1), real(-1, 1));
        if (upright) way.x = way.z = 0.0f;
        line[0] = from;
        for (int i = 1; i < points; i++) {
            if (!straight) way.x += real(-.5f, .5f), way.y += real(-.5f, .5f), way.z += real(-.5f, .5f);
            line[i].set(line[i - 1].x + way.x * step, line[i - 1].y + way.y * step, line[i - 1].z + way.z * step);
            if (r.below(40) == 0) line[i] = line[i - 1];
            if (r.below(40) == 0) line[i].set(line[i - 1].x + real(-3e-6f, 3e-6f), line[i - 1].y + real(-3e-6f, 3e-6f), line[i - 1].z);
        }
    }

    // Two points in the middle of the world whose segment, seen from the eye, is all but no segment: the square
    // of its side is 8e-11 and a little (cXyz::isNearZeroSquare).
    void atLimit(cXyz* line, const cXyz& eye) {
        cXyz way(real(-1, 1), real(-1, 1), real(-1, 1));
        const cXyz side(way.y * eye.z - way.z * eye.y, way.z * eye.x - way.x * eye.z, way.x * eye.y - way.y * eye.x);
        const f32 size = std::sqrt(8e-11f / (side.x * side.x + side.y * side.y + side.z * side.z)) * (1.0f + f32(int(r.below(9)) - 4) * 0x1p-24f);
        line[0].set(0.0f, 0.0f, 0.0f), line[1].set(way.x * size, way.y * size, way.z * size);
        totals.atLimit++;
    }

    // A light as dKy_nativeGlobalLights gives it: the first number of its falloff is 1, the others are not negative.
    dKy_nativeLight lamp(const cXyz& near) {
        dKy_nativeLight l = {};
        Vec at = {real(-900, 900), real(-900, 900), real(-900, 900)};
        if (r.below(8) == 0) at = {-80129.75f, -2999.54f, -2242.27f};
        const f32 (*const v)[4] = j3dSys.getViewMtx();
        for (int i = 0; i < 3; i++) l.position[i] = v[i][0] * at.x + v[i][1] * at.y + v[i][2] * at.z + v[i][3];
        if (r.below(3) == 0) {  // in the point itself, beside it, or where a line without a width all but faces away
            const f32 up = upright ? 50.0f : r.below(2) ? 0.0f : 3.0f, aside = upright ? 1e-4f : up;
            l.position[0] = near.x + real(-aside, aside), l.position[1] = near.y + real(-up, up), l.position[2] = near.z + real(-aside, aside);
            totals.inLight++;
        }
        const f32 a = real(-3, 3), b = real(-1.5f, 1.5f);
        l.direction[0] = std::cos(b) * std::sin(a), l.direction[1] = std::sin(b), l.direction[2] = std::cos(b) * std::cos(a);
        for (f32& c : l.color) c = f32(r.below(256)) / 255.0f;
        l.angle[0] = l.distance[0] = 1.0f;
        if (r.below(3)) l.angle[0] = real(-2, 2), l.angle[1] = real(-2, 2), l.angle[2] = real(-2, 2);
        if (r.below(4) == 0) l.angle[0] = r.below(2) ? 0.0f : real(-1000, 0), l.angle[1] = 1000.0f, l.angle[2] = 0.0f;  // GX_SP_FLAT
        if (r.below(3)) l.distance[1] = r.below(2) ? 0.0f : real(0, .02f), l.distance[2] = r.below(2) ? 0.0f : real(0, 1e-4f);
        return l;
    }

    void ask(const Material& m, const Asked& a, int which) {
        static dKy_tevstr_c* const tevStr = static_cast<dKy_tevstr_c*>(std::calloc(1, sizeof(dKy_tevstr_c)));
        GXColor color = a.color;
        dKy_tevstr_c* const lit = a.lit ? tevStr : nullptr;
        dNativeLogic::l_config.lines = which ? a.mode : dNativeLogic::Off;
        dNativeLod::drawOwnerFade = a.fade;
        if (m.kind) {
            auto* mat = static_cast<mDoExt_3DlineMat1_c*>(m.mat[which]);
            a.sized ? mat->update(a.points, color, lit) : mat->update(a.points, a.width, color, u16(a.taper), lit);
        } else {
            auto* mat = static_cast<mDoExt_3DlineMat0_c*>(m.mat[which]);
            a.sized ? mat->update(a.points, color, lit) : mat->update(a.points, a.width, color, u16(a.taper), lit);
        }
    }

    // The packet's draw, and the corners of what it sent: those of a record are made when the game's points are gone.
    std::vector<Sent> draw(const std::vector<int>& order, int which) {
        alignas(16) u8 memory[sizeof(mDoExt_3DlineMatSortPacket)] = {};
        mDoExt_3DlineMatSortPacket& packet = *new (memory) mDoExt_3DlineMatSortPacket;
        for (int i : order) packet.setMat(materials[i].mat[which]);
        l_sent.clear(), l_seen.clear(), l_records = 0;
        if (order.empty()) return {};  // the packet is not in the list
        packet.mDoExt_3DlineMatSortPacket::draw();
        for (const Material& m : materials) {
            for (int line = 0; line < m.lines; line++) {
                std::memset(static_cast<void*>(m.place(which, line)), 0xFF, m.points * sizeof(cXyz));
                if (m.sized) std::memset(m.size(which, line), 0xFF, m.points * sizeof(f32));
            }
        }
        std::memset(static_cast<void*>(&nativeLines::frame), 0xFF, sizeof(nativeLines::frame));
        for (Sent& sent : l_sent) {
            if (sent.record.empty()) continue;
            std::vector<pica::Vertex> vertices(pica::linestrips::vertexCount(sent.frame) + 1);
            std::vector<u16> indices(pica::linestrips::indexCount(sent.frame) + 1, 0xABCD);
            std::memset(static_cast<void*>(vertices.data()), 0xAB, vertices.size() * sizeof(pica::Vertex));  // what the renderer had there
            const pica::Vertex behind = vertices.back();
            pica::linestrips::expand(sent.frame, reinterpret_cast<const std::byte*>(sent.record.data()), vertices.data(), indices.data());
            expect(std::memcmp(&behind, &vertices.back(), sizeof(behind)) == 0 && indices.back() == 0xABCD, "vertices beyond the end", seed);
            indices.pop_back(), vertices.pop_back();
            for (u16 i : indices) {
                expect(i < vertices.size(), "an index beyond the vertices", seed, i);
                sent.corners.push_back(vertices[i < vertices.size() ? i : 0]);
            }
        }
        return std::move(l_sent);
    }

    void picture(int number) {
        // The camera, the lights and what the rest of the game has for this picture.
        cXyz& eye = eyeView()->lookat.eye;
        eye.set(real(-600, 600), real(-600, 600), real(-600, 600));
        upright = r.below(6) == 0;
        const f32 a = upright ? 0.0f : real(-3, 3), b = upright ? 0.0f : real(-1.5f, 1.5f);
        const f32 ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        const f32 turn[3][3] = {{ca, 0, sa}, {sb * sa, cb, -sb * ca}, {-cb * sa, sb, cb * ca}};
        const f32 shrunk = r.below(24) ? 1.0f : 1e-20f;  // places the renderer takes for 0
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) j3dSys.getViewMtx()[i][j] = turn[i][j] * shrunk;
            j3dSys.getViewMtx()[i][3] = -(turn[i][0] * eye.x + turn[i][1] * eye.y + turn[i][2] * eye.z) * shrunk;
        }
        l_world.ambient = {u8(r.next()), u8(r.next()), u8(r.next()), 255};
        l_world.frame = r.below(30) != 0;
        l_world.scaleU = 1.0f / f32(1 + r.below(3)), l_world.scaleV = 1.0f / f32(1 + r.below(3)), l_world.fogStart = real(0, 100);
        for (auto& row : l_world.camera) for (auto& value : row) value = real(-2, 2);

        std::vector<Asked> asked;
        std::vector<cXyz> places;
        const f32 far = r.below(4) ? 300.0f : r.below(2) ? 3e4f : 5e5f;  // the renderer takes places up to 2^20
        for (const Material& m : materials) {
            const f32 step = r.below(3) ? real(1, 40) : 0.01f;
            std::vector<cXyz> line(m.points);
            std::vector<f32> sizes(m.points);
            const cXyz origin(eye.x + real(-far, far), eye.y + real(-far, far), eye.z + real(-far, far));
            const bool limit = m.points == 2 && r.below(2);
            for (int i = 0; i < m.lines; i++) {
                wander(line.data(), m.points, step, cXyz(origin.x + real(-60, 60), origin.y + real(-60, 60), origin.z + real(-60, 60)));
                if (r.below(12) == 0) line[r.below(m.points)] = eye, totals.inEye++;
                if (r.below(12) == 0) {  // a line that runs at the eye
                    const cXyz from = line[0];
                    for (int k = 1; k < m.points; k++) {
                        const f32 rest = 1.0f - f32(k) / f32(2 * m.points);
                        line[k].set(eye.x + (from.x - eye.x) * rest, eye.y + (from.y - eye.y) * rest, eye.z + (from.z - eye.z) * rest);
                    }
                }
                if (limit) atLimit(line.data(), eye);
                for (f32& size : sizes) size = r.below(6) ? real(0, 30) : 0.0f;
                for (int which = 0; which < 2; which++) {
                    std::copy(line.begin(), line.end(), m.place(which, i));
                    if (m.sized) std::copy(sizes.begin(), sizes.end(), m.size(which, i));
                }
                places.push_back(line[0]);
            }
            const int given[] = {m.points, m.points, m.points, -1, m.points + 3, m.points - 1, m.points / 2, 1, 0, 2};
            static const f32 widths[] = {0.5f, 1.2f, 3.5f, 7.99f, 8.0f, 8.01f, 25.5f, 0.0f};
            const int tapers[] = {0, 0, 1, 2, 3, m.points / 2, m.points, m.points + 4};
            static const u8 fades[] = {255, 255, 255, 0, 1, 128};
            Asked one = {given[r.below(10)], tapers[r.below(8)], widths[r.below(8)], m.sized && r.below(5) != 0, r.below(2) != 0,
                         fades[r.below(6)], {u8(r.next()), u8(r.next()), u8(r.next()), u8(r.next())}, 0, 0, false};
            one.shown = one.points < 0 || one.points > m.points ? m.points : one.points;
            one.mode = r.below(3) ? unsigned(dNativeLogic::On) : r.below(3);
            asked.push_back(one);
        }
        l_world.lights.clear();
        for (int i = int(r.below(7)); i > 0; i--) {
            // Now and then in the very place of the first point of a line.
            const cXyz& p = places[r.below(unsigned(places.size()))];
            const f32 (*const v)[4] = j3dSys.getViewMtx();
            l_world.lights.push_back(lamp(cXyz(v[0][0] * p.x + v[0][1] * p.y + v[0][2] * p.z + v[0][3], v[1][0] * p.x + v[1][1] * p.y + v[1][2] * p.z + v[1][3],
                                               v[2][0] * p.x + v[2][1] * p.y + v[2][2] * p.z + v[2][3])));
        }

        dNativeLogic::census = {};
        for (std::size_t i = 0; i < materials.size(); i++) ask(materials[i], asked[i], 0), ask(materials[i], asked[i], 1);
        // A material that nothing asks for in this picture, and the order of the packet.
        std::vector<int> order;
        for (std::size_t i = 0; i < materials.size(); i++) if (r.below(8)) order.push_back(int(i));
        for (std::size_t i = order.size(); i > 1; i--) std::swap(order[i - 1], order[r.below(unsigned(i))]);
        // Between the update and the draw the rule may be switched: a material is drawn as it was updated.
        if (r.below(6) == 0) dNativeLogic::l_config.lines = r.below(3), totals.switched++;

        // Which of them go as records, and which are checked.
        const auto fits = [&](int i) { return materials[i].lines * asked[i].shown <= (asked[i].sized ? 768 : 1024); };
        int drawn = 0, records = 0, checks = 0, points = 0;
        for (int i : order) {
            if (asked[i].shown < 2 || !l_world.frame) continue;
            drawn++;
            if (!fits(i)) {
                totals.tooLarge += asked[i].mode != dNativeLogic::Off;
                continue;
            }
            records += asked[i].mode == dNativeLogic::On, checks += asked[i].mode == dNativeLogic::Verify;
            points += asked[i].mode != dNativeLogic::Off ? materials[i].lines * asked[i].shown : 0;
        }
        // A fault: a point of a checked material moves between the update and the draw.
        int moved = -1;
        if (r.below(4) == 0) {
            for (int i : order) if (asked[i].mode == dNativeLogic::Verify && asked[i].shown >= 2 && fits(i) && l_world.frame) moved = i;
        }
        const bool visible = moved >= 0;
        if (visible) materials[moved].place(1, int(r.below(materials[moved].lines)))[r.below(asked[moved].shown)].y += 40.0f;
        // Another: the queue does not take a record.
        const int refused = records && r.below(8) == 0 ? int(r.below(records)) : -1;

        const std::vector<Sent> old = draw(order, 0);
        const std::vector<u32> light = l_seen;
        expect(l_records == 0 && dNativeLogic::census.lineMaterials == 0, "a record with the rule off", seed, number);
        l_refuse = refused;
        const unsigned refusedBefore = nativeLines::stats.refusedDraw, materialsBefore = nativeLines::stats.materials;
        const std::vector<Sent> now = draw(order, 1);
        l_refuse = -1;
        expect(l_records == records, "the materials that go as records", seed, l_records, records);
        expect(nativeLines::stats.refusedDraw - refusedBefore == (refused >= 0), "a refused record that is not counted", seed, number);
        expect(nativeLines::stats.materials - materialsBefore == (l_world.frame ? order.size() : 0), "the materials drawn", seed, number);
        const dNativeLogic::Census& census = dNativeLogic::census;
        expect(int(census.lineMaterials) == records + checks && int(census.linePoints) == points, "the census", seed, census.lineMaterials, records + checks);
        expect(int(census.lineChecks) == checks, "the checks", seed, census.lineChecks, checks);
        // Verify mode sees the point that moved, and draws the strips of the update as before.
        expect(census.lineMismatches == visible, "what verify mode sees", seed, census.lineMismatches, visible);

        if (records == drawn && refused < 0) {
            const bool whole = light.size() == l_seen.size();
            expect(whole, "the vertices lit", seed, (long long)light.size(), (long long)l_seen.size());
            for (std::size_t i = 0; whole && i < light.size(); i++) expect(light[i] == l_seen[i], "the light of a vertex", seed, number, (long long)i);
            totals.lit += light.size() / 3;
        }

        // The same corners in the same order, but for the material that was refused.
        std::vector<std::pair<const pica::game::FlatDraw*, const pica::Vertex*>> was, is;
        const auto listed = [](const std::vector<Sent>& sent, auto& list) {
            for (const Sent& s : sent) for (const pica::Vertex& v : s.corners) list.emplace_back(&s.draw, &v);
        };
        listed(old, was), listed(now, is);
        if (refused >= 0) {
            int at = 0, first = 0, count = 0;
            // The packet's list runs from the last material that was put in to the first.
            for (std::size_t n = order.size(); n-- > 0;) {
                const int i = order[n], corners = asked[i].shown < 2 ? 0 : 6 * materials[i].lines * (asked[i].shown - 1);
                if (corners && fits(i) && asked[i].mode == dNativeLogic::On && at++ == refused) count = corners;
                if (!count) first += corners;
            }
            was.erase(was.begin() + first, was.begin() + first + count);
            totals.refused++;
        }
        expect(was.size() == is.size(), "the number of corners", seed, (long long)was.size(), (long long)is.size());
        for (std::size_t i = 0; i < std::min(was.size(), is.size()); i++) {
            const bool same = std::memcmp(was[i].second, is[i].second, sizeof(pica::Vertex)) == 0;
            const pica::game::FlatDraw &x = *was[i].first, &y = *is[i].first;
            expect(same, "a corner", seed, number, (long long)i);
            expect(x.material.value == y.material.value && x.samplerMask == y.samplerMask && x.viewProjection == y.viewProjection &&
                       std::memcmp(&x.parameters, &y.parameters, sizeof(x.parameters)) == 0 && std::memcmp(&x.fog, &y.fog, sizeof(x.fog)) == 0,
                   "the state of a draw", seed, number, (long long)i);
            if (!same) break;
        }
        totals.pictures++, totals.corners += is.size(), totals.records += records, totals.checks += checks, totals.caught += visible;
    }
};

// Vertices whose plane all but holds the light. The drawing core leaves out the ones a few quick sums tell to face
// away; whatever those sums round to, it must light each one the game's own addVertex lights, by as much.
void allButFacingAway(Random& r, unsigned long long seed) {
    using namespace pica::linestrips::detail;
    const auto real = [&](f32 low, f32 high) { return low + (high - low) * f32(r.below(1000001)) / 1000000.f; };
    static const f32 fars[] = {30.0f, 300.0f, 3e4f, 9e5f};  // the renderer takes places up to 2^20
    dKy_nativeLight& l = nativeLines::lights[0];
    l = {}, l.color[0] = 1.0f, l.color[1] = 0.5f, l.color[2] = 0.25f, l.angle[0] = l.distance[0] = 1.0f;
    const f32 far = fars[r.below(4)];
    for (f32& at : l.position) at = real(-far, far);
    std::memset(nativeLines::view, 0, sizeof(Mtx));
    for (int i = 0; i < 3; i++) nativeLines::view[i][i] = 1.0f, nativeLines::ambient[i] = 0.0f;
    nativeLines::lightCount = 1, nativeLines::stripLength = 0;
    l_seen.clear();
    Side side[stretch];
    Corner corner[2 * stretch] = {};
    for (int i = 0; i < 2 * stretch; i++) {
        Side& s = side[i >> 1];
        Corner& c = corner[i];
        static mDoExt_3Dline_field_0x10_c n;
        if (i & 1) {
            n.x = -n.x, n.y = -n.y, n.z = -n.z;
        } else {
            n.x = s8(r.below(129)) - 64, n.y = s8(r.below(129)) - 64, n.z = s8(r.below(129)) - 64;
            s.nx = f32(n.x) / 64.0f, s.ny = f32(n.y) / 64.0f, s.nz = f32(n.z) / 64.0f;
        }
        c.nx = f32(n.x) / 64.0f, c.ny = f32(n.y) / 64.0f, c.nz = f32(n.z) / 64.0f;
        const f32 x = real(-1, 1), y = real(-1, 1), z = real(-1, 1), reach = real(0, 20);
        c.x = l.position[0] + (c.ny * z - c.nz * y) * reach, c.y = l.position[1] + (c.nz * x - c.nx * z) * reach, c.z = l.position[2] + (c.nx * y - c.ny * x) * reach;
        (i & 1 ? s.second : s.first) = s.nx * c.x + s.ny * c.y + s.nz * c.z;
        nativeLines::addVertex(cXyz(c.x, c.y, c.z), n, NULL, NULL);
    }
    nativeLines::used = nativeLines::usedIndices = 0;  // drawn by nobody
    pica::LineLight given;
    std::memcpy(static_cast<void*>(&given), &l, sizeof(given));
    light(lamp(given), side, corner, stretch);
    for (int i = 0; i < 2 * stretch; i++) {
        const f32 rgb[] = {corner[i].r, corner[i].g, corner[i].b};
        const Side& s = side[i >> 1];
        const f32 to = s.nx * l.position[0] + s.ny * l.position[1] + s.nz * l.position[2], quick = i & 1 ? s.second - to : to - s.first;
        expect(std::memcmp(rgb, &l_seen[3 * i], sizeof(rgb)) == 0, "the light of a vertex that all but faces away", seed, i);
        totals.lit++, totals.misled += quick < 0.0f && rgb[0] > 0.0f;
    }
}
}  // namespace

int main(int argc, char** argv) {
    const int runs = argc > 1 ? std::atoi(argv[1]) : 200;
    for (int run = 0; run < runs && !failures; run++) {
        flushDenormals(run & 1);
        Random r(run + 1);
        World world(r, run);
        for (int picture = 0; picture < 8 && !failures; picture++) world.picture(picture);
        for (int i = 0; i < 64 && !failures; i++) allButFacingAway(r, run);
        for (void* memory : l_heap) std::free(memory);
        l_heap.clear();
    }
    expect(totals.records && totals.checks && totals.caught && totals.switched && totals.refused && totals.tooLarge && totals.inEye && totals.inLight && totals.atLimit && totals.misled,
           "a case that never came", 0);
    std::printf("lines: %llu pictures, %llu corners; %llu records, %llu checks, %llu points moved and seen, %llu records refused, %llu too large, "
                "%llu switches, %llu eyes in a point, %llu lights in one or beside it, %llu lines without a side or nearly, "
                "%llu vertices with the same light to the last bit, %llu of them against the quick sums\n",
                totals.pictures, totals.corners, totals.records, totals.checks, totals.caught, totals.refused, totals.tooLarge, totals.switched,
                totals.inEye, totals.inLight, totals.atLimit, totals.lit, totals.misled);
    return finish();
}
