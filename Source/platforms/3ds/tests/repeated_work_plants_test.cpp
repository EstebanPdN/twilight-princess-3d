// Grass and flowers (d_grass.inc, d_flower.inc): the sway matrices made only for the plants on
// screen, and the draws of a room collected in one walk of its list.
#include "repeated_work.hpp"
#include "d/d_native_lod.h"
#include "foliage.hpp"

#include <cmath>

#define TARGET_PC 1
#define DEBUG 0
#define TRUE 1
#define JUT_ASSERT(...)
#define OSReport(...)
#define OSPanic(...) std::abort()
namespace dusk::pica::game { void leftOut(const char*) { std::abort(); } }
#define IF_DUSK(...) __VA_ARGS__
// One tick a picture: the steps per tick are test_draw_tick_steps.py's.
#define DUSK_EACH_TICK for (int dusk_tick = 1; dusk_tick > 0; dusk_tick--)
#define DUSK_EACH_UNDRAWN_TICK for (int dusk_tick = 1; dusk_tick > 1; dusk_tick--)

namespace plants {
using s8 = std::int8_t;
struct Vec {
    f32 x, y, z;
};
struct cXyz : Vec {
    cXyz() = default;
    cXyz(f32 a, f32 b, f32 c) : Vec{a, b, c} {}
    void set(f32 a, f32 b, f32 c) { x = a, y = b, z = c; }
};
using Mtx = f32[3][4];
using MtxP = f32 (*)[4];
using MtxPtr = MtxP;
struct GXColor {
    u8 r, g, b, a;
};

void cMtx_copy(const f32 (*from)[4], f32 (*to)[4]) { std::memcpy(to, from, sizeof(Mtx)); }
void cMtx_concat(const f32 (*a)[4], const f32 (*b)[4], f32 (*to)[4]) {
    Mtx out;
    for (int r = 0; r < 3; r++) {
        for (int c = 0; c < 4; c++) {
            out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c] + (c == 3 ? a[r][3] : 0.0f);
        }
    }
    std::memcpy(to, out, sizeof(out));
}
#define MTXConcat cMtx_concat
void cMtx_multVec(const f32 (*m)[4], const Vec* from, Vec* to) {
    const Vec v = *from;
    to->x = m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z + m[0][3];
    to->y = m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z + m[1][3];
    to->z = m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z + m[2][3];
}
unsigned long long swayTurns;  // YrotS: one per sway matrix made
struct mDoMtx_stack_c {
    static inline Mtx now;
    static void turn(int a, int b, s16 angle) {
        const f32 s = std::sin(angle * 0.0000958738f), c = std::cos(angle * 0.0000958738f);
        for (auto& row : now) {
            const f32 x = row[a], y = row[b];
            row[a] = x * c + y * s;
            row[b] = y * c - x * s;
        }
    }
    static void unit() {
        std::memset(now, 0, sizeof(now));
        now[0][0] = now[1][1] = now[2][2] = 1.0f;
    }
    static void YrotS(s16 a) { swayTurns++, unit(), turn(2, 0, a); }
    static void XrotM(s16 a) { turn(1, 2, a); }
    static void YrotM(s16 a) { turn(2, 0, a); }
    static void ZrotM(s16 a) { turn(0, 1, a); }
    static void transS(f32 x, f32 y, f32 z) { unit(), now[0][3] = x, now[1][3] = y, now[2][3] = z; }
    static void scaleM(f32 x, f32 y, f32 z) {
        for (auto& row : now) row[0] *= x, row[1] *= y, row[2] *= z;
    }
    static void copy(const f32 (*m)[4]) { std::memcpy(now, m, sizeof(now)); }
    static MtxP get() { return now; }
};
struct {
    Mtx view;
    MtxP getViewMtx() { return view; }
} j3dSys;

template <typename T> bool cLib_checkBit(T v, T b) { return (v & b) != 0; }
template <typename T> void cLib_onBit(T& v, T b) { v = T(v | b); }
template <typename T> void cLib_offBit(T& v, T b) { v = T(v & ~b); }
template <typename T> T cLib_calcTimer(T* v) { return *v ? --*v : 0; }

struct mDoLib_clipper {
    static f32 getFar() { return 1000.0f; }
    static void changeFar(f32) {}
    static void resetFar() {}
    static bool clip(MtxP, const Vec& at, f32) { return (int(at.x) & 3) == 1; }
};
struct Drawing {
    template <class T> void entryImm(T*, int) {}
} g_drawing;
Drawing* dComIfGd_getListPacket() { return &g_drawing; }
f32 checkGroundY(cXyz& at) { return at.y - 3.0f; }
f32 flowerCheckGroundY(cXyz& at) { return at.y - 3.0f; }
f32 dKyw_get_wind_pow() { return 0.7f; }
const char* dComIfGp_getStartStageName() { return "F_SP121"; }
}  // namespace plants

namespace dusk::interp {
void record_final_mtx(const void*, const void*) {}
}  // namespace dusk::interp
namespace dusk::native::features {
enum class Id { farFade };
bool on(Id) { return false; }
}  // namespace dusk::native::features
namespace dNativeLod {
unsigned drawPhase = 1;
const Config& config() {
    static const Config c{};
    return c;
}
unsigned foliageDrawOpacity(const void*, const plants::Vec& at, int, bool, u8* o_opacity, float) {
    // Some plants fade, some are left out here instead of by the clipper.
    *o_opacity = u8(int(at.z) & 0xff);
    return 255;
}
}  // namespace dNativeLod

namespace plants {
// The fields of d_grass.h and d_flower.h that the functions use.
struct dGrass_data_c {
    u8 m_state, field_0x01;
    s8 field_0x02;
    u8 m_tableNo, m_itemBitNo, field_0x05, mDrawOpacity;
    s16 m_addCol;
    cXyz m_pos;
    Mtx m_modelMtx;
    dGrass_data_c* mp_next;
};
struct dFlower_data_c {
    u8 m_state;
    s8 field_0x01;
    u8 field_0x03, mDrawOpacity;
    s16 field_0x04;
    cXyz m_pos;
    Mtx m_modelMtx;
    dFlower_data_c* mp_next;
    void deleteAnm();
};
struct SwayAnm {
    u8 m_state;
    s16 m_angY, m_angX;
    Mtx m_animMtx;
};
using dGrass_anm_c = SwayAnm;
using dFlower_anm_c = SwayAnm;
template <class Data> struct Room {
    Data* mp_data;
    Data* getData() { return mp_data; }
};
template <class Data, unsigned Plants, unsigned Sways> struct Packet {
    Data m_data[Plants];
    SwayAnm m_anm[Sways];
    Room<Data> m_room[64];
    Data* getData() { return m_data; }
    SwayAnm* getAnm() { return m_anm; }
};
using Grass = Packet<dGrass_data_c, 1500, 112>;
using Flowers = Packet<dFlower_data_c, 1000, 72>;
Flowers* g_flowers;
void dFlower_data_c::deleteAnm() {
    if (field_0x01 >= 8) {
        SwayAnm& anm = g_flowers->m_anm[field_0x01];
        anm.m_state = 0;
        field_0x01 = (anm.m_angY >> 0xD) & 7;
    }
}

struct dKy_tevstr_c {
    struct {
        struct {
            GXColor mColor;
        } info;
        auto* getLightInfo() { return &info; }
    } mLights[1];
    f32 mFogStartZ, mFogEndZ;
    GXColor FogCol;
    int room_no;
};
struct {
    int light_init_timer;
    bool mFogAdjEnable;
    int mFogAdjCenter;
    struct {
        u16 r[10];
    } mXFogTbl;
    struct {
        int field_0x26;
    } field_0x0c18[6];
    f32 grass_light_inf_rate, bg_light_influence;
    f32 getDaytime() { return 100.0f; }
} g_env_light;
struct RoomInfo {
    int lights;
    int getLightVecInfoNum() { return lights; }
};
dKy_tevstr_c g_tev[64];
RoomInfo g_roomInfo[64];
bool dComIfGp_roomControl_checkStatusFlag(int room, int) { return room % 5 != 4; }
dKy_tevstr_c* dComIfGp_roomControl_getTevStr(int room) { return &g_tev[room]; }
RoomInfo* dComIfGp_roomControl_getStatusRoomDt(int room) { return room % 7 == 6 ? nullptr : &g_roomInfo[room]; }
int dKy_SunMoon_Light_Check() { return 1; }

std::vector<std::uint64_t> g_drawn;  // everything the draws are made of, in order
void note(std::uint64_t v) { g_drawn.push_back(v); }
void note(f32 v) {
    u32 bits;
    std::memcpy(&bits, &v, 4);
    g_drawn.push_back(bits);
}

struct dKy_nativeLight {
    u32 mask;
    f32 position[3], direction[3], color[3], distance[3], angle[3];
};
int dKy_nativeGrassLights(int room, f32 ratio, dKy_nativeLight* out, int, u32) {
    note(std::uint64_t(room) << 32 | 1);  // it also switches the shadow mode: every room must ask
    for (int i = 0; i < 2; i++) {
        out[i] = {i ? 2u : 0x20u, {f32(room * 7), 300.0f, f32(i * 90)}, {0.6f, 0.8f, 0.0f}, {ratio + 0.1f, 0.5f, 1.0f},
                  {1.0f, 0.001f, 0.0f}, {0.2f, 0.7f, 0.1f}};
    }
    return 2;
}
bool beginNativeWorldPass(bool*) { return true; }
void endNativeWorldPass(bool) {}
GXColor blade_amb_color(const dGrass_data_c* blade, const dKy_tevstr_c*) {
    return {u8(blade->m_addCol), u8(blade->m_addCol >> 8), blade->field_0x05, 0};
}
GXColor hana00_amb_color(const dFlower_data_c* f, const dKy_tevstr_c*) { return {u8(f->field_0x04), u8(f->field_0x04 >> 8), 1, 0}; }
GXColor hana01_amb_color(int idx, const dKy_tevstr_c*) { return {u8(idx & 7), 2, 3, 0}; }
}  // namespace plants

namespace dusk::pica::foliage {
bool record(unsigned mesh, unsigned image, unsigned count, unsigned opacity, const DrawUniforms& u) {
    using plants::note;
    note(std::uint64_t(mesh) << 48 | std::uint64_t(image) << 32 | count << 16 | opacity);
    note(std::uint64_t(u.material.colors[0]) << 32 | u.pointCount);
    for (unsigned i = 0; i < u.pointCount; i++) note(u.points[i].color[0]), note(u.points[i].position[2]);
    for (unsigned row = 0; row < 3 * count; row++) {
        for (float v : u.palette.position[row]) note(v);
        note(u.palette.normal[row][3]);
    }
    return true;
}
bool drawGrass(unsigned mesh, unsigned image, unsigned count, unsigned opacity, DrawUniforms& u) {
    return record(mesh, image, count, opacity, u);
}
bool drawFlowers(unsigned mesh, unsigned count, unsigned opacity, DrawUniforms& u) {
    return record(mesh, 9, count, opacity, u);
}
}  // namespace dusk::pica::foliage

namespace plants {
namespace original {
struct dGrass_packet_c : Grass { void update(); };
struct dFlower_packet_c : Flowers { void update(); };
#include "cut_sway.inc"
}  // namespace original
namespace console {
static unsigned l_grassPhase = ~0u;
struct dGrass_packet_c : Grass { void update(); void draw(); };
struct dFlower_packet_c : Flowers { void update(); void draw(); };
#define DUSK_TARGET_3DS 1
#include "cut_sway.inc"
#include "cut_runs.inc"
#undef DUSK_TARGET_3DS
}  // namespace console

// The draws as they were: a walk of the room's list per mesh and fade level.
void drawGrassByWalks(Grass& p) {
    using namespace dusk::pica;
    using console::plantEnvironment;
    using console::plantLights;
    using console::plantTransform;
    const f32 shine = 100.0f - 18.0f * (1.0f - 0.022222223f * (135.0f - 100.0f));
    for (int room = 0; room < 64; ++room) {
        auto* first = p.m_room[room].getData();
        if (!first || !dComIfGp_roomControl_checkStatusFlag(room, 0x10)) continue;
        auto* tev = dComIfGp_roomControl_getTevStr(room);
        DrawUniforms u;
        plantEnvironment(u, tev);
        int lightCount = 6;
        if (dComIfGp_roomControl_getStatusRoomDt(room)) lightCount = dComIfGp_roomControl_getStatusRoomDt(room)->getLightVecInfoNum();
        if (lightCount < 2) lightCount = 2;
        for (int j = 0; j < 6; ++j) lightCount += g_env_light.field_0x0c18[j].field_0x26 == 1;
        dKy_nativeLight lights[8];
        const int total = dKy_nativeGrassLights(tev->room_no, 0.0f, lights, 8, 0xfe);
        const float factor = .5f + .5f * g_env_light.grass_light_inf_rate * g_env_light.bg_light_influence;
        const auto& color = tev->mLights[0].getLightInfo()->mColor;
        const unsigned tint = unsigned(color.r * factor) | (unsigned(color.g * factor) << 8) | (unsigned(color.b * factor) << 16);
        const auto hidden = [](const dGrass_data_c* b) { return !b->mDrawOpacity || (b->field_0x01 & 2); };
        const auto second = [](const dGrass_data_c* b) { return b->field_0x05 > 3 && b->field_0x05 < 10; };
        for (unsigned bucket = 0; bucket < 4; ++bucket) {
            const bool cut = bucket & 1;
            const unsigned image = bucket >> 1;
            u.material.colors[0] = tint | (cut ? 0u : unsigned(shine) << 24);
            plantLights(u, lights, total, (image == 0 && lightCount <= 2) ? 0x1eu : 0xfeu);
            for (unsigned pass = 0; pass < dNativeLod::kFoliageRunLevelCount; ++pass) {
                unsigned count = 0;
                const auto submit = [&] {
                    if (count) foliage::drawGrass(cut ? 1 : image ? 2 : 0, image, count, dNativeLod::kFoliageRunLevels[pass], u);
                    count = 0;
                };
                for (auto* b = first; b; b = b->mp_next) {
                    if (hidden(b) || b->field_0x02 < -1 || unsigned(second(b)) != image || (b->field_0x02 < 0) != cut ||
                        dNativeLod::foliageRunLevelIndex(b->mDrawOpacity) != pass) continue;
                    plantTransform(u, count++, b->m_modelMtx, blade_amb_color(b, tev));
                    if (count == foliage::copies) submit();
                }
                submit();
            }
        }
        for (auto* b = first; b; b = b->mp_next) {
            if (hidden(b) || b->field_0x02 >= -1) continue;
            plantTransform(u, 0, b->m_modelMtx, blade_amb_color(b, tev));
            u.material.colors[0] = tint;
            plantLights(u, lights, total, (!second(b) && lightCount <= 2) ? 0x1eu : 0xfeu);
            foliage::drawGrass(b->field_0x02 == -2 ? 1 : second(b) ? 2 : 0, unsigned(second(b)), 1, b->mDrawOpacity, u);
        }
    }
}

void drawFlowersByWalks(Flowers& p) {
    using namespace dusk::pica;
    for (unsigned species = 0; species < 2; ++species) {
        for (int room = 0; room < 64; ++room) {
            auto* first = p.m_room[room].getData();
            if (!first || (!species && !dComIfGp_roomControl_checkStatusFlag(room, 0x10))) continue;
            const auto drawn = [&](const dFlower_data_c* f) {
                return !(f->m_state & 4) && f->mDrawOpacity && unsigned(bool(f->m_state & 0x40)) == species;
            };
            bool visible = false;
            for (auto* f = first; f; f = f->mp_next) visible |= drawn(f);
            if (!visible) continue;
            auto* tev = dComIfGp_roomControl_getTevStr(room);
            DrawUniforms u;
            console::plantEnvironment(u, tev);
            int lightCount = 6;
            if (dComIfGp_roomControl_getStatusRoomDt(room)) lightCount = dComIfGp_roomControl_getStatusRoomDt(room)->getLightVecInfoNum();
            if (lightCount < 2) lightCount = 2;
            if (!species) for (int j = 0; j < 6; ++j) lightCount += g_env_light.field_0x0c18[j].field_0x26 == 1;
            dKy_nativeLight lights[8];
            const int total = dKy_nativeGrassLights(tev->room_no, 1.0f, lights, 8, 0xfe);
            console::plantLights(u, lights, total, lightCount <= 2 ? 0x1eu : 0xfeu);
            for (unsigned mesh = species ? 2 : 0; mesh < (species ? 5u : 2u); ++mesh) {
                for (unsigned pass = 0; pass < dNativeLod::kFoliageRunLevelCount; ++pass) {
                    unsigned count = 0;
                    const auto flush = [&] {
                        if (count) foliage::drawFlowers(mesh, count, dNativeLod::kFoliageRunLevels[pass], u);
                        count = 0;
                    };
                    int idx = 0;
                    for (auto* f = first; f; f = f->mp_next, ++idx) {
                        if (!drawn(f) || console::flowerMesh(f->m_state) != mesh ||
                            dNativeLod::foliageRunLevelIndex(f->mDrawOpacity) != pass) continue;
                        console::plantTransform(u, count++, f->m_modelMtx, species ? hana01_amb_color(idx, tev) : hana00_amb_color(f, tev));
                        if (count == foliage::copies) flush();
                    }
                    flush();
                }
            }
        }
    }
}

f32 number(Random& r) { return f32(int(r.below(20001)) - 10000) * 0.5f; }

template <class Packet> void randomSways(Random& r, Packet& p) {
    for (auto& anm : p.m_anm) {
        anm.m_state = u8(r.below(3));  // idle ones keep old angles and an old matrix
        anm.m_angY = s16(r.next());
        anm.m_angX = s16(r.next());
        for (auto& row : anm.m_animMtx) for (f32& v : row) v = number(r);
    }
}
template <class Packet, class Fill> void randomRooms(Random& r, Packet& p, Fill fill) {
    for (auto& room : p.m_room) room.mp_data = nullptr;
    const unsigned rooms = 1 + r.below(8);
    for (auto& plant : p.m_data) {
        for (auto& row : plant.m_modelMtx) for (f32& v : row) v = number(r);  // from another time
        plant.m_pos.set(number(r), number(r), number(r));
        plant.mp_next = nullptr;
        if (fill(plant)) {
            auto& room = p.m_room[r.below(rooms) * 7 % 64];
            plant.mp_next = room.mp_data;  // newData: at the front
            room.mp_data = &plant;
        }
    }
}
void randomWorld(Random& r) {
    for (auto& row : j3dSys.view) for (f32& v : row) v = number(r) * 0.001f;
    for (int room = 0; room < 64; room++) {
        g_roomInfo[room].lights = int(r.below(4));
        g_tev[room] = {{{{{u8(r.next()), u8(r.next()), u8(r.next()), 255}}}}, number(r), number(r), {1, 2, 3, 4}, room};
    }
    for (auto& light : g_env_light.field_0x0c18) light.field_0x26 = int(r.below(8) == 0);
    g_env_light.grass_light_inf_rate = f32(r.below(100)) * 0.01f;
    g_env_light.bg_light_influence = f32(r.below(100)) * 0.01f;
    g_env_light.light_init_timer = int(r.below(4));
}

void check(unsigned runs) {
    static original::dGrass_packet_c grassA;
    static console::dGrass_packet_c grassB;
    static original::dFlower_packet_c flowersA;
    static console::dFlower_packet_c flowersB;
    unsigned long long matrices[2]{}, records = 0;
    for (unsigned seed = 1; seed <= runs; seed++) {
        Random r(seed);
        randomWorld(r);
        const unsigned density = 1 + r.below(100);
        auto& grass = static_cast<Grass&>(grassA);
        randomSways(r, grass);
        randomRooms(r, grass, [&](dGrass_data_c& b) {
            b.m_state = r.below(100) < density ? u8(1 + r.below(2)) : 0;
            b.field_0x01 = u8(r.below(4));
            const unsigned kind = r.below(10);  // sways, cut (-1, -2), growing back (below -2)
            b.field_0x02 = s8(kind < 5 ? r.below(16) : kind < 7 ? 16 + r.below(96) : kind < 9 ? -1 : -2 - int(r.below(30)));
            b.field_0x05 = u8(r.below(14));
            b.mDrawOpacity = u8(r.next());
            b.m_addCol = s16(r.next());
            return b.m_state != 0;
        });
        static_cast<Grass&>(grassB) = grass;
        const auto moveGrass = [&](Grass& to, const Grass& from) {  // lists that point into their own packet
            for (int i = 0; i < 1500; i++) if (from.m_data[i].mp_next) to.m_data[i].mp_next = to.m_data + (from.m_data[i].mp_next - from.m_data);
            for (int i = 0; i < 64; i++) if (from.m_room[i].mp_data) to.m_room[i].mp_data = to.m_data + (from.m_room[i].mp_data - from.m_data);
        };
        moveGrass(grassB, grass);
        unsigned long long before = swayTurns;
        grassA.update();
        matrices[0] += swayTurns - before, before = swayTurns;
        grassB.update();
        matrices[1] += swayTurns - before;
        for (int i = 0; i < 1500; i++) {
            const auto &a = grassA.m_data[i], &b = grassB.m_data[i];
            expect(std::memcmp(a.m_modelMtx, b.m_modelMtx, sizeof(Mtx)) == 0 && a.m_state == b.m_state && a.field_0x02 == b.field_0x02 &&
                       a.m_pos.y == b.m_pos.y && a.field_0x01 == b.field_0x01, "grass matrix", seed, i, a.field_0x02);
        }

        auto& flowers = static_cast<Flowers&>(flowersA);
        randomSways(r, flowers);
        randomRooms(r, flowers, [&](dFlower_data_c& f) {
            f.m_state = r.below(100) < density ? u8(2 | (r.next() & 0x7c)) : 0;
            f.field_0x01 = s8(r.below(4) ? r.below(8) : 8 + r.below(64));
            f.field_0x03 = u8(r.below(4));
            f.field_0x04 = s16(r.next());
            f.mDrawOpacity = u8(r.next());
            return f.m_state != 0;
        });
        static_cast<Flowers&>(flowersB) = flowers;
        for (int i = 0; i < 1000; i++) if (flowers.m_data[i].mp_next) flowersB.m_data[i].mp_next = flowersB.m_data + (flowers.m_data[i].mp_next - flowers.m_data);
        for (int i = 0; i < 64; i++) if (flowers.m_room[i].mp_data) flowersB.m_room[i].mp_data = flowersB.m_data + (flowers.m_room[i].mp_data - flowers.m_data);
        before = swayTurns;
        g_flowers = &flowersA;
        flowersA.update();
        matrices[0] += swayTurns - before, before = swayTurns;
        g_flowers = &flowersB;
        flowersB.update();
        matrices[1] += swayTurns - before;
        for (int i = 0; i < 1000; i++) {
            const auto &a = flowersA.m_data[i], &b = flowersB.m_data[i];
            expect(std::memcmp(a.m_modelMtx, b.m_modelMtx, sizeof(Mtx)) == 0 && a.m_state == b.m_state && a.field_0x01 == b.field_0x01 &&
                       a.field_0x03 == b.field_0x03, "flower matrix", seed, i, a.field_0x01);
        }

        // The draws, from the state the update left.
        g_drawn.clear();
        drawGrassByWalks(grassB);
        drawFlowersByWalks(flowersB);
        const auto expected = g_drawn;
        g_drawn.clear();
        grassB.draw();
        flowersB.draw();
        const auto at = std::mismatch(g_drawn.begin(), g_drawn.begin() + std::min(g_drawn.size(), expected.size()), expected.begin());
        expect(g_drawn == expected, "plant draws", seed, at.first - g_drawn.begin(), (long long)expected.size());
        records += expected.size();
    }
    std::printf("plants: %u worlds, the same matrices (%llu sway matrices made instead of %llu) and the same draws (%llu values)\n",
                runs, matrices[1], matrices[0], records);
}
}  // namespace plants

int main(int argc, char** argv) {
    plants::check(argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200);
    return finish();
}
