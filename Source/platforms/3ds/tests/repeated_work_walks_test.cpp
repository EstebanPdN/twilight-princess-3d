// The walks over the collision objects (logic.txt slotboxes, d_bg_s.cpp). The game's own world, meshes
// and queries, compiled for this computer as the 3DS compiles them, answer each query four ways from
// the same bytes: by the original's walk over all 256 slots, by the list that holds the boxes of the
// registered objects, by every registered object asked for the box it keeps (slotboxes=0) and in the
// verify mode (slotboxes=2). The answer, every byte of the query and all its callback saw must be the
// same. So must whole corrections of actors (dBgS_Acch::CrrPos), tick after tick, where the list also
// serves the corrections it keeps (crrskip, crrall).
//   repeated_work_walks_test RUNS [FOLDER]   FOLDER: a disc's rooms (NAME.kcl, NAME.plc) and objects (*.dzb)
#define DUSK_GAME_DIAGNOSTICS 1
#include "repeated_work_collision.hpp"
#include "repeated_work_walks.hpp"
#include <array>
#include <filesystem>
#include <memory>
#include "SSystem/SComponent/c_bg_s_shdw_draw.h"
#include "d/d_bg_s_acch.h"
#include "d/d_bg_s_capt_poly.h"
#include "d/d_bg_s_lin_chk.h"
#include "d/d_bg_s_sph_chk.h"
#include "d/d_bg_s_wtr_chk.h"
#include "d/d_com_inf_game.h"
#ifndef VERIFY_ONLY
#define VERIFY_ONLY 0
#endif

namespace dNativeLogic {
Config l_config;
const Config& config() { return l_config; }
unsigned char g_slotBoxes = On;
}  // namespace dNativeLogic
static dBgS world;
dBgS& dComIfG_Bgsp() { return world; }
fopAc_ac_c* dComIfGp_getPlayer(int) { return NULL; }
daHorse_c* dComIfGp_getHorseActor() { return NULL; }

// ---- the ways ----
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
#include "cut_walks.inc"
#pragma pop_macro("DUSK_TARGET_3DS")
namespace {
enum Way { original, list, each, verify, ways };
Way way;
void take(Way w) {
    using namespace dNativeLogic;
    way = w;
    g_slotBoxes = w == list ? On : w == verify ? Verify : Off;
    // Only the list: the next way of the same call would be served from its store.
    l_config.crrSkip = l_config.crrAll = w == list ? On : Off;
}
}  // namespace
#define WALK(answer, owner, name, parameters, ...)                                                                \
    answer owner::name parameters {                                                                               \
        return way == original ? static_cast<Then*>(this)->name(__VA_ARGS__) : static_cast<Now*>(this)->name(__VA_ARGS__); \
    }
WALK(bool, cBgS, LineCross, (cBgS_LinChk* c), c)
WALK(f32, cBgS, GroundCross, (cBgS_GndChk* c), c)
WALK(void, cBgS, ShdwDraw, (cBgS_ShdwDraw* c), c)
WALK(void, dBgS, CaptPoly, (dBgS_CaptPoly& c), c)
WALK(void, dBgS, WallCorrect, (dBgS_Acch* c), c)
WALK(void, dBgS, WallCorrectSort, (dBgS_Acch* c), c)
WALK(f32, dBgS, RoofChk, (dBgS_RoofChk* c), c)
WALK(bool, dBgS, SplGrpChk, (dBgS_SplGrpChk* c), c)
WALK(bool, dBgS, SphChk, (dBgS_SphChk* c, void* data), c, data)

namespace {
// ---- one query, every way ----
enum Kind { line, ground, roof, water, sphere, column, shadow, capture, wall, sortedWall, correction, kinds };
struct {
    const char* name;
    unsigned long long asked, met;
} counts[kinds] = {{"line"}, {"ground"}, {"roof"}, {"water"}, {"sphere"}, {"column"}, {"shadow"}, {"capture"}, {"wall"}, {"sorted wall"}, {"correction"}};
struct {
    unsigned long long stops, registered, served, checks;
} totals;
u64 seen;
void see(const void* at, std::size_t size) {
    for (std::size_t i = 0; i < size; i++) seen = (seen ^ static_cast<const u8*>(at)[i]) * 0x100000001b3ull + 1;
}
u32 bits(f32 v) {
    u32 b;
    std::memcpy(&b, &v, 4);
    return b;
}

template <typename Query, typename Ask>
void ask(Kind kind, Query& query, unsigned long long seed, unsigned step, Ask walk) {
    void* const at = static_cast<void*>(&query);
    static std::array<u8, sizeof(Query)> before, after;
    std::memcpy(before.data(), at, sizeof(query));
    u32 answer = 0;
    u64 saw = 0;
    dNativeLogic::Census& census = dNativeLogic::census;
    for (int w = original; w < ways; w++) {
        std::memcpy(at, before.data(), sizeof(query));
        take(Way(w));
        census = {};
        seen = 0;
        const u32 got = walk();
        if (w == original) {
            answer = got, saw = seen;
            std::memcpy(after.data(), at, sizeof(query));
        } else if (!VERIFY_ONLY) {
            expect(got == answer, counts[kind].name, seed, step, w);
            expect(seen == saw, "what a callback saw", seed, step, w * 100 + kind);
            expect(std::memcmp(after.data(), at, sizeof(query)) == 0, "what a query leaves", seed, step, w * 100 + kind);
        }
        if (w == list) {
            totals.stops += census.bgMet;
            for (unsigned slots : census.bgScanned) totals.registered += slots;
            totals.served += census.crrSkipped;
            expect(census.crrMismatches == 0, "a kept correction", seed, step);
        } else if (w == verify) {
            totals.checks += census.boxChecks;
            expect(census.boxMismatches == 0, "the verify mode", seed, step, kind);
        }
    }
    counts[kind].asked++;
}
void met(Kind kind, bool something) { counts[kind].met += something; }

// ---- what the callbacks of the game would see ----
void seePolygon(const cBgD_Vtx_t* corners, int a, int b, int c, const cM3dGPla* plane) {
    for (int i : {a, b, c}) see(&corners[i], sizeof(Vec));
    see(plane->GetNP(), sizeof(Vec)), see(&plane->mD, sizeof(f32));
}
void sphereMeets(dBgS_SphChk* query, cBgD_Vtx_t* corners, int a, int b, int c, cM3dGPla* plane, void* push) {
    seePolygon(corners, a, b, c, plane);
    // A sphere that is pushed out of what it meets reaches elsewhere for the rest of the walk.
    if (push) query->SetC(query->GetC() + plane->mNormal * 20.f);
}
int shadowMeets(cBgS_ShdwDraw*, cBgD_Vtx_t* corners, int a, int b, int c, cM3dGPla* plane) {
    seePolygon(corners, a, b, c, plane);
    return 1;
}
int captureMeets(dBgS_CaptPoly*, cBgD_Vtx_t* corners, int a, int b, int c, cM3dGPla* plane) {
    seePolygon(corners, a, b, c, plane);
    return 1;
}

// ---- the world ----
constexpr unsigned kActors = 24;
alignas(16) u8 actorBytes[kActors][sizeof(fopAc_ac_c)];
fopAc_ac_c* actor(unsigned n) { return reinterpret_cast<fopAc_ac_c*>(actorBytes[n]); }
struct Object {
    dBgW mesh;
    cBgD_t* data;
    Mtx base;
    cXyz at;
    f32 angle;
    bool parked;
};
struct Walker {
    dBgS_Acch acch;
    dBgS_AcchCir circles[3];
    cXyz at, old, speed;
    csXyz angle, shape;
};
struct Mask {
    u32 bits[8];
    int end;
};

struct Scene {
    Random& r;
    unsigned long long seed;
    std::vector<std::unique_ptr<dBgWKCol>> rooms;
    std::vector<std::unique_ptr<Object>> objects;
    std::vector<std::unique_ptr<Walker>> walkers;
    Object* hollow = NULL;  // registered, but its tables are gone (cBgW::ChkNotReady)
    unsigned step = 0;

    Scene(Random& random, unsigned long long number) : r(random), seed(number) {
        for (unsigned i = 0; i < kActors; i++) {
            auto* process = reinterpret_cast<base_process_class*>(actorBytes[i]);
            process->id = 100 + i;
            process->name = process->profname = s16(i % 5 ? 300 + i : fpcNm_DOOR20_e);
        }
        world.Ct();
    }
    ~Scene() {
        for (auto& room : rooms) world.cBgS::Release(room.get());
        for (auto& object : objects) world.cBgS::Release(&object->mesh);
        world.Dt();
        objects.clear(), rooms.clear();
        freeTables();
    }
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    cXyz about(const cXyz& p, f32 reach) { return {p.x + real(-reach, reach), p.y + real(-reach, reach), p.z + real(-reach, reach)}; }
    void enter(dBgW_Base* mesh) {
        fopAc_ac_c* const owner = actor(r.below(kActors));
        world.cBgS::Regist(mesh, fpcM_GetID(owner), owner);
    }
    void addRoom(void* data, void* codes) {
        rooms.push_back(std::make_unique<dBgWKCol>());
        rooms.back()->create(data, codes);
        enter(rooms.back().get());
    }
    void place(Object& o) {
        const f32 c = std::cos(o.angle), s = std::sin(o.angle);
        const Mtx m = {{c, 0, s, o.at.x}, {0, 1, 0, o.at.y}, {-s, 0, c, o.at.z}};
        std::memcpy(o.base, m, sizeof(Mtx));
    }
    void addObject(cBgD_t* data, const cXyz& at, bool parked) {
        objects.push_back(std::make_unique<Object>());
        Object& o = *objects.back();
        o.data = data, o.at = at, o.parked = parked;
        o.angle = r.below(3) ? 0.f : real(0, 6.28f);
        place(o);
        // Now and then a mesh in the coordinates of its file, without a matrix.
        if (!parked && r.below(12) == 0) o.mesh.Set(data, cBgW::GLOBAL_e, NULL);
        else o.mesh.Set(data, r.below(9) ? cBgW::MOVE_BG_e : cBgW::MOVE_BG_e | cBgW::CBGW_UNK_FLAG_40, &o.base);
        o.mesh.SetPriority(dBgW_Base::PRIORITY(r.below(3)));
        if (r.below(3) == 0) o.mesh.SetCrrFunc(dBgS_MoveBGProc_TypicalRotY);
        if (r.below(4) == 0) o.mesh.onStickWall();
        if (r.below(10)) enter(&o.mesh);
    }
    // A corner of a mesh, so that queries meet something: of a parked one only now and then.
    cXyz corner() {
        for (int tries = 0; tries < 8 && !objects.empty() && (rooms.empty() || r.below(3)); tries++) {
            const Object& o = *objects[r.below(unsigned(objects.size()))];
            if (o.mesh.pm_vtx_tbl == NULL || (o.parked && r.below(30))) continue;
            const cBgD_Vtx_t& v = o.mesh.pm_vtx_tbl[r.below(o.data->m_v_num)];
            return {v.x, v.y, v.z};
        }
        if (rooms.empty()) return {0, 0, 0};
        const dBgWKCol& room = *rooms[r.below(unsigned(rooms.size()))];
        const unsigned prisms = unsigned(reinterpret_cast<u8*>(room.m_block_data) - reinterpret_cast<u8*>(room.m_prism_data)) / 16 - 1;
        const Vec& v = room.m_pos_data[room.m_prism_data[1 + r.below(prisms)].pos_i];
        return {v.x, v.y, v.z};
    }
    cXyz near(f32 reach) { return r.below(12) ? about(corner(), reach) : corner(); }
    void passes(dBgS_PolyPassChk& pass) {
        switch (r.below(8)) {
        case 0: pass.SetObj(); break;
        case 1: pass.SetCam(); break;
        case 2: pass.SetLink(); break;
        case 3: pass.SetArrow(); break;
        case 4: pass.SetHorse(); break;
        case 5: pass.SetUnderwaterRoof(); break;
        }
    }
    unsigned someone() { return r.below(3) ? 100 + r.below(kActors) : fpcM_ERROR_PROCESS_ID_e; }

    void addWalker() {
        walkers.push_back(std::make_unique<Walker>());
        Walker& w = *walkers.back();
        const int circles = int(r.below(4));
        for (int i = 0; i < circles; i++) w.circles[i].SetWall(real(5, 60) + 40.f * f32(i), real(10, 90));
        w.at = w.old = near(150);
        w.acch.Set(&w.at, &w.old, actor(r.below(kActors)), circles, w.circles, &w.speed, &w.angle, &w.shape);
        if (r.below(2)) w.acch.ClrRoofNone(), w.acch.SetRoofCrrHeight(real(20, 200));
        if (r.below(3) == 0) w.acch.OnWallSort();
        if (r.below(5) == 0) w.acch.SetWaterNone();
        if (r.below(3) == 0) w.acch.SetWtrChkMode(0);
        if (r.below(6) == 0) w.acch.SetMoveBGOnly();
        if (r.below(6) == 0) w.acch.OnLineCheck();
        if (r.below(12) == 0) w.acch.SetWallNone();
        if (r.below(12) == 0) w.acch.SetGrndNone();
        if (r.below(12) == 0) w.acch.SetGndThinCellingOff();
        passes(w.acch);
    }
    void walk(Walker& w) {
        w.old = w.at;
        w.speed.y -= 3.f;
        const unsigned kind = r.below(60);
        if (kind == 0) {
            w.at = near(100);
        } else if (kind == 1) {
            w.speed.x = real(-30, 30), w.speed.z = real(-30, 30);
        } else if (kind < 8) {
            w.speed.x = w.speed.z = 0;  // it stands, and its corrections repeat
        }
        // A body that nothing holds comes back.
        if (w.at.y < -20000.f || w.speed.y < -200.f) w.at = near(100), w.speed.y = 0;
        w.at += w.speed;
        ask(correction, w, seed, step, [&] { return w.acch.CrrPos(world), 0u; });
        met(correction, w.acch.ChkGroundHit() || w.acch.ChkWallHit() || w.acch.ChkRoofHit() || w.acch.ChkWaterHit());
        if (r.below(4)) return;
        const bool sorted = r.below(2);
        w.acch.Init();
        ask(sorted ? sortedWall : wall, w, seed, step, [&] { return sorted ? world.WallCorrectSort(&w.acch) : world.WallCorrect(&w.acch), 0u; });
        met(sorted ? sortedWall : wall, w.acch.ChkWallHit());
    }

    void query() {
        // The walks of shadow and capture never asked whether a mesh is ready.
        switch (r.below(hollow ? shadow : wall)) {
        case line: {
            dBgS_LinChk q;
            const cXyz from = near(400);
            cXyz to = r.below(3) ? about(from, r.below(2) ? 200 : 3000) : near(200);
            const unsigned kind = r.below(8);
            if (kind == 0) to.x = from.x, to.z = from.z;
            if (kind == 1) to.y = from.y;
            if (kind == 2) to = from;
            q.Set(&from, &to, NULL);
            q.SetActorPid(someone());
            passes(q);
            if (r.below(6) == 0) q.SetSttsWallOff();
            if (r.below(6) == 0) q.SetSttsGroundOff();
            if (r.below(3) == 0) q.OnBackFlag();
            if (r.below(3) == 0) q.OnFrontFlag();
            if (r.below(4) == 0) q.OnWaterGrp();
            ask(line, q, seed, step, [&] { return u32(world.LineCross(&q)); });
            met(line, q.ChkHit());
            break;
        }
        case ground: {
            dBgS_GndChk q;
            cXyz from = near(80);
            from.y += r.below(3) ? real(0, 300) : 5000.f;
            q.SetPos(&from);
            q.SetActorPid(someone());
            passes(q);
            if (r.below(4) == 0) q.OffWall();
            if (r.below(4) == 0) q.OnWaterGrp();
            ask(ground, q, seed, step, [&] { return bits(world.GroundCross(&q)); });
            met(ground, q.GetNowY() != -G_CM3D_F_INF);
            break;
        }
        case roof: {
            dBgS_RoofChk q;
            cXyz from = near(80);
            from.y -= r.below(3) ? real(0, 300) : 5000.f;
            q.SetPos(from);
            q.SetActorPid(someone());
            passes(q);
            ask(roof, q, seed, step, [&] { return bits(world.RoofChk(&q)); });
            met(roof, q.GetNowY() != G_CM3D_F_INF);
            break;
        }
        case water: {
            dBgS_WtrChk q;
            cXyz from = near(80);
            from.y -= real(0, 200);
            q.Set(from, from.y + (r.below(3) ? real(0, 600) : 1000000.f));
            q.SetActorPid(someone());
            if (r.below(5) == 0) q.OnMoveBGOnly();
            if (r.below(10) == 0) q.OffWaterGrp();
            passes(q);
            ask(water, q, seed, step, [&] { return u32(world.SplGrpChk(&q)); });
            met(water, q.m_flags & dBgS_SplGrpChk::FIND);
            break;
        }
        case sphere: {
            dBgS_SphChk q;
            q.Set(near(120), r.below(4) ? real(5, 120) : real(120, 700));
            q.SetActorPid(someone());
            q.SetCallback(sphereMeets);
            passes(q);
            void* const push = r.below(2) ? &q : NULL;
            ask(sphere, q, seed, step, [&] { return u32(world.SphChk(&q, push)); });
            met(sphere, q.ChkSetInfo());
            break;
        }
        case shadow: {
            cBgS_ShdwDraw q;
            const cXyz at = near(60);
            const f32 reach = real(20, 300);
            cXyz low(at.x - reach, at.y - 2 * reach, at.z - reach), high(at.x + reach, at.y + reach * 0.15f, at.z + reach);
            q.Set(low, high);
            q.SetCallback(shadowMeets);
            ask(shadow, q, seed, step, [&] { return world.ShdwDraw(&q), 0u; });
            met(shadow, seen != 0);
            break;
        }
        case capture: {
            dBgS_CaptPoly q;
            const cXyz at = near(60);
            const f32 reach = real(5, 200);
            cXyz low = at - cXyz(reach, reach, reach), high = at + cXyz(reach, reach, reach);
            q.Set(low, high);
            q.SetCallback(captureMeets);
            ask(capture, q, seed, step, [&] { return world.CaptPoly(q), 0u; });
            met(capture, seen != 0);
            break;
        }
        case column: {
            const cXyz a = near(200), b = r.below(2) ? about(a, 300) : a;
            const dBgS_NativeColumn c = {std::min(a.x, b.x), std::max(a.x, b.x), std::min(a.z, b.z), std::max(a.z, b.z)};
            Mask q = {};
            ask(column, q, seed, step, [&] {
                if (way != original) return dBgS_NativeTouchMask(world, c, q.bits, &q.end), 0u;
                for (int i = 0; i < 256; i++) {
                    const cBgS_ChkElm& e = world.m_chk_element[i];
                    if (!e.ChkUsed()) continue;
                    q.end = i + 1;
                    const cBgW* mesh = e.m_bgw_base_ptr->DuskBroadPhaseDzb();
                    const cM3dGAab* box = mesh && mesh->pm_vtx_tbl ? &mesh->pm_grp[mesh->m_rootGrpIdx].m_aab : NULL;
                    if (!box || !(box->mMax.x < c.minX || box->mMin.x > c.maxX || box->mMax.z < c.minZ || box->mMin.z > c.maxZ)) q.bits[i >> 5] |= 1u << (i & 31);
                }
                return 0u;
            });
            met(column, std::any_of(q.bits, q.bits + 8, [](u32 b) { return b != 0; }));
            break;
        }
        }
    }

    // What the actors do to their meshes between two ticks.
    void tick(unsigned busy) {
        world.ClrMoveFlag();
        for (auto& object : objects) {
            Object& o = *object;
            if (o.mesh.GetVtxTbl() == NULL) continue;
            const unsigned kind = r.below(busy);
            if (o.mesh.pm_base == NULL) {
                // Its file's coordinates: it stays.
            } else if (o.parked) {
                if (kind == 0) o.parked = false, o.at = near(300), place(o);
            } else if (kind < 4) {
                o.at += cXyz(real(-20, 20), real(-8, 8), real(-20, 20));
                if (kind < 2) o.angle += real(-0.2f, 0.2f);
                place(o);
            } else if (kind == 4) {
                o.parked = true, o.at = cXyz(0, -10000, 0), place(o);
            }
            if (o.mesh.pm_base != NULL && (o.parked || kind < 40)) o.mesh.Move();
            if (kind == 5) o.mesh.ChkUsed() ? (void)world.cBgS::Release(&o.mesh) : enter(&o.mesh);
            if (kind == 6) o.mesh.SetPriority(dBgW_Base::PRIORITY(r.below(3)));
            if (kind == 7) {
                if (r.below(2)) o.mesh.SetLock();
                else dBgS_NativeNoteChange(&o.mesh, "unlock"), o.mesh.mFlags &= ~cBgW::LOCK_e;
            }
        }
        if (hollow) {
            hollow->mesh.Set(hollow->data, cBgW::MOVE_BG_e, &hollow->base);
            hollow = NULL;
        } else if (r.below(30) == 0) {
            Object& o = *objects[r.below(unsigned(objects.size()))];
            if (o.mesh.pm_base != NULL && o.mesh.ChkUsed()) o.mesh.FreeArea(), hollow = &o;
        }
        world.Move();
    }

    void run(unsigned ticks, unsigned busy) {
        for (step = 0; step < ticks && failures < 10; step++) {
            tick(busy);
            for (auto& w : walkers) walk(*w);
            for (unsigned n = 0; n < 6; n++) query();
        }
    }
};

unsigned someOf(Random& r) { return r.below(5) == 0 ? 160 + r.below(70) : 2 + r.below(40); }
void crowd(Scene& scene, std::vector<cBgD_t*>& meshes) {
    Random& r = scene.r;
    std::vector<cBgD_t*> wet;  // the few meshes with a water surface, so that some are always there
    for (cBgD_t* mesh : meshes) {
        bool water = false;
        for (int g = 0; g < mesh->m_g_num; g++) water |= (mesh->m_g_tbl[g].m_info & 0x100) != 0;
        if (water) wet.push_back(mesh);
    }
    // The counter that hands out the slots goes round: a room can begin anywhere in the table.
    dBgW passing;
    passing.Set(meshes[0], cBgW::GLOBAL_e, NULL);
    for (unsigned n = r.below(256); n; n--) world.cBgS::Regist(&passing, 1, actor(0)), world.cBgS::Release(&passing);
    // Most objects of the fishing shop wait far below the room.
    const unsigned waiting = r.below(3) ? 0 : 7;
    for (unsigned n = someOf(r); n; n--) {
        const bool parked = r.below(8) < waiting;
        const auto& from = !wet.empty() && r.below(6) == 0 ? wet : meshes;
        scene.addObject(from[r.below(unsigned(from.size()))], parked ? cXyz(0, -10000, 0) : scene.near(500), parked);
    }
    for (unsigned n = 1 + r.below(4); n; n--) scene.addWalker();
}

void synthetic(unsigned runs) {
    for (unsigned seed = 1; seed <= runs && failures < 10; seed++) {
        Random r(seed);
        std::vector<std::vector<u8>> files;
        std::vector<cBgD_t*> meshes;
        for (unsigned n = 2 + r.below(5); n; n--) files.push_back(MeshMaker(r).dzb(true));
        for (auto& file : files) meshes.push_back(static_cast<cBgD_t*>(cBgS::ConvDzb(file.data())));
        std::vector<std::vector<u8>> grounds;
        Scene scene(r, seed);
        for (unsigned n = r.below(5) ? 1 + r.below(2) : 0; n; n--) {
            RoomMaker maker(r);
            const cXyz low(-1024.f + 2048.f * f32(n - 1), -900, -1024);
            const unsigned codes = 1 + r.below(12);
            grounds.push_back(maker.kcl(maker.triangles(low), low, codes));
            void* const data = dBgWKCol::initKCollision(grounds.back().data());
            grounds.push_back(maker.plc(codes));
            scene.addRoom(data, grounds.back().data());
        }
        crowd(scene, meshes);
        scene.run(60, r.below(3) ? 400 : 60);
    }
}

void disc(const std::filesystem::path& folder, unsigned runs) {
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) paths.push_back(entry.path());
    std::sort(paths.begin(), paths.end());
    std::vector<std::vector<u8>> files;
    std::vector<cBgD_t*> meshes;
    for (const auto& path : paths) {
        if (path.extension() == ".dzb") files.push_back(loadFile(path));
    }
    for (auto& file : files) meshes.push_back(static_cast<cBgD_t*>(cBgS::ConvDzb(file.data())));
    unsigned rooms = 0;
    for (const auto& path : paths) {
        if (path.extension() != ".kcl" || failures >= 10) continue;
        auto kcl = loadFile(path), plc = loadFile(std::filesystem::path(path).replace_extension(".plc"));
        void* const data = dBgWKCol::initKCollision(kcl.data());
        rooms++;
        for (unsigned n = 0; n < runs; n++) {
            Random r(1000 * rooms + n);
            Scene scene(r, 1000 * rooms + n);
            scene.addRoom(data, plc.data());
            crowd(scene, meshes);
            scene.run(60, r.below(3) ? 400 : 60);
        }
    }
    std::printf("walks: %zu objects and %u rooms of the disc\n", files.size(), rooms);
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned runs = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    if (argc > 2) disc(argv[2], runs);
    else synthetic(runs);
    std::printf("walks, asked/met:");
    for (const auto& c : counts) {
        std::printf(" %s %llu/%llu", c.name, c.asked, c.met);
        if (!failures) expect(c.met > runs / 2, "a kind of query that met too little", 0, (long long)c.met);
    }
    std::printf("\nwalks: the list stopped at %llu of %llu registered objects, %llu kept corrections served, %llu verify checks\n", totals.stops,
                totals.registered, totals.served, totals.checks);
    if (!failures) expect(totals.served > runs && totals.checks && totals.stops * 2 < totals.registered, "a world that proves something", 0, (long long)totals.served);
    return finish();
}
