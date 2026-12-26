// Hena's fishing shop (d_a_mg_fshop.cpp): what rests is left as it stands (logic.txt shoprest), and
// the weeds of the tank sway and feel the fish in a shorter way (logic.txt weeds). The actor's own
// text, from its Create on, lives the same lives as the 3DS compiles it, with the rules on, in verify
// mode and with the rules switched in the middle, and as the original has it: the shop, its eight
// boards and the ball, with Link rolling about, single lures that sway, boards chosen, drawn or not,
// tilted and played, fish among the weeds, weeds thrown about, and the room entered again. After
// every tick all that the actors own must be the same to the last bit: their memory, the models, the
// collision meshes with their tables, the lines, the ball's two places, the shared matrices, the
// random numbers and what they asked of the rest of the game. Half of the lives flush denormals to
// zero, as the console does.
#include "repeated_work_collision.hpp"
#include <cstddef>
#include <memory>
#include "d/dolzel_rel.h"
#include "d/actor/d_a_mg_fish.h"
#include "d/actor/d_a_mg_fshop.h"
#include "d/actor/d_a_npc_henna.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_s_play.h"
#include "d/d_timer.h"
#include "dusk/version.hpp"
#include "f_op/f_op_camera_mng.h"
#include "SSystem/SComponent/c_math.h"

// ---- what the actor stands on ----
extern "C" {
int dusk_native_rnd_mode = 1;
unsigned dusk_native_math_checks, dusk_native_math_mismatches;
}
namespace dNativeLogic {
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
void dBgS_NativeNoteChange(const cBgW_BgId*, const char*) {}
void dBgS_NativeBoxChanged(const cBgW*) {}
void dBgW_Base::SetOldShapeAngleY(s16) {}
void dBgW_Base::includeWallPriority() const {}

namespace {
constexpr int kActors = 10, kFish = 72, kTellings = 4;  // the shop, its boards and the ball; more fish than the list of the 3DS holds
constexpr std::size_t kRoom = 6 << 20;
// Each telling has a room of its own, laid out like the others: a pointer in one is the pointer in
// another plus the distance between the two.
alignas(64) u8 l_rooms[kTellings][kRoom];
alignas(16) u8 l_player[sizeof(daPy_py_c)], l_camera[sizeof(camera_class)], l_checks[sizeof(dBgS)], l_modelData[sizeof(J3DModelData)];
daPy_py_c& link() { return *reinterpret_cast<daPy_py_c*>(l_player); }
camera_class& camera() { return *reinterpret_cast<camera_class*>(l_camera); }

struct {
    u8 level, photo;
    u32 calls, seed;  // what the ball finds below and beside it
    int time;
} l_world;
std::vector<u32> l_asked;  // what the actors asked of the rest of the game
std::vector<u8> l_files[8];
cBgD_t* l_meshes[8];

template <typename T>
void note(const T& value) {
    u32 words[(sizeof(T) + 3) / 4] = {};
    std::memcpy(words, &value, sizeof(T));
    l_asked.insert(l_asked.end(), std::begin(words), std::end(words));
}

// One telling of a life.
struct Telling {
    int (*create)(fopAc_ac_c*);
    int (*execute)(fshop_class*);
    cXyz* places[2];  // the ball's: where it starts and where it must go
    unsigned rule = dNativeLogic::On, weeds = dNativeLogic::On;
    dNativeLogic::Census census = {};
    u8* room = nullptr;
    std::size_t used = 0;
    fshop_class* actors[kActors] = {};
    mg_fish_class* fish[kFish] = {};
    npc_henna_class* henna = nullptr;
    int rnd[6] = {};
    Mtx stack = {}, shared = {};
    std::vector<u32> asked;
    fshop_class& shop() { return *actors[0]; }
    fshop_class& board(int i) { return *actors[1 + i]; }

    void* take(std::size_t size) {
        void* at = room + used;
        used += (size + 15) & ~std::size_t(15);
        if (used > kRoom) std::printf("the room is too small\n"), std::exit(1);
        return at;
    }
    template <typename F>
    void play(F what);
};
Telling* l_now;
void* takeRoom(std::size_t size) { return l_now->take(size); }

template <typename F>
void Telling::play(F what) {
    l_now = this, tableRoom = takeRoom;
    std::memcpy(mDoMtx_stack_c::get(), stack, sizeof(Mtx)), std::memcpy(*calc_mtx, shared, sizeof(Mtx));
    cM_initRnd(rnd[0], rnd[1], rnd[2]);
    std::swap(dNativeLogic::census, census);
    dNativeLogic::l_config.shopRest = rule, dNativeLogic::l_config.weeds = weeds;
    l_asked.clear(), l_world.calls = 0;
    what();
    asked = l_asked;
    std::swap(dNativeLogic::census, census);
    cM_rndState(rnd);
    std::memcpy(stack, mDoMtx_stack_c::get(), sizeof(Mtx)), std::memcpy(shared, *calc_mtx, sizeof(Mtx));
}

u32 found() {  // a random answer, the same for every telling
    Random r(l_world.seed * 64ull + l_world.calls++);
    r.next();
    return u32(r.next() >> 16);
}
}  // namespace

void* operator new(std::size_t size, JKRHeapToken) noexcept { return takeRoom(size); }
void* operator new[](std::size_t size, JKRHeapToken) noexcept { return takeRoom(size); }
fopAc_ac_c* dComIfGp_getPlayer(int) { return &link(); }
daPy_py_c* dComIfGp_getLinkPlayer() { return &link(); }
camera_process_class* dComIfGp_getCamera(int) { return reinterpret_cast<camera_process_class*>(&camera()); }
dBgS& dComIfG_Bgsp() { return *reinterpret_cast<dBgS*>(l_checks); }
bool dBgS::Regist(dBgW_Base* mesh, fopAc_ac_c*) {
    note(u32(reinterpret_cast<u8*>(mesh) - l_now->room));
    return false;
}
f32 cBgS::GroundCross(cBgS_GndChk* chk) {
    note(chk->GetPointP());
    return chk->GetPointP().y - f32(found() % 64) * 0.5f;
}
bool cBgS::LineCross(cBgS_LinChk* chk) {
    note(*chk->GetLinP()->GetStartP()), note(*chk->GetLinP()->GetEndP());
    return found() & 1;
}
void dBgS_MoveBGProc_Typical(dBgW*, void*, cBgS_PolyInfo const&, bool, cXyz*, csXyz*, csXyz*) {}
void dBgS_AcchCir::SetWall(f32 h, f32 r) { note(h), note(r); }
void dBgS_Acch::Set(cXyz*, cXyz*, fopAc_ac_c*, int, dBgS_AcchCir*, cXyz*, csXyz*, csXyz*) {}
void dBgS_Acch::OnWallSort() {}
void dBgS_Acch::CrrPos(dBgS&) {
    const u32 hit = found();
    m_flags = (hit & 1 ? FLAG_WALL_HIT : 0) | (hit & 6 ? FLAG_GROUND_HIT : 0);
    note(m_flags);
}
void* dComIfG_getObjectRes(const char*, int index) { return index >= 0x1F && index <= 0x26 ? static_cast<void*>(l_meshes[index - 0x1F]) : l_modelData; }
int dComIfG_resLoad(request_of_phase_process_class*, const char*) { return cPhs_COMPLEATE_e; }
int dComIfGp_addSimpleModel(J3DModelData*, int, u8) { return 0; }
u8 dComIfGs_getEventReg(u16 reg) { return reg == 0xF63F ? l_world.level : reg == 0xF47F ? l_world.photo : 20; }
u32 dComIfGp_particle_set(u32 id, u16 name, const cXyz* at, const csXyz*, const cXyz* size) {
    note(id), note(name), note(*at), note(*size);
    return id * 5 + 7;
}
int dTimer_getRestTimeMs() { return l_world.time; }
bool dTimer_isStart() { return true; }
namespace dusk::version {
bool isRegionPal() { return false; }
bool isRegionJpn() { return false; }
}  // namespace dusk::version
J3DModel* mDoExt_J3DModel__create(J3DModelData*, u32, u32) { return static_cast<J3DModel*>(takeRoom(sizeof(J3DModel))); }
bool fopAcM_entrySolidHeap(fopAc_ac_c* actor, heapCallbackFunc make, u32) { return make(actor) != 0; }
fpc_ProcID fopAcM_createChild(s16 name, fpc_ProcID, u32 parameters, const cXyz*, int, const csXyz*, const cXyz*, s8, createFunc) {
    note(name), note(parameters);
    return 0;
}
fpc_ProcID fopAcM_create(s16 name, u32 parameters, const cXyz* at, int, const csXyz*, const cXyz*, s8, u32, u8) {
    note(name), note(parameters), note(*at);
    return 0;
}
BOOL fopAc_IsActor(void*) { return TRUE; }
// The actors in the order of their creation, as every search meets them.
static void* searched(fpcLyIt_JudgeFunc judge, void* data) {
    for (fshop_class* actor : l_now->actors) if (void* answer = judge(actor, data)) return answer;
    for (mg_fish_class* fish : l_now->fish) {
        if (fish == nullptr) break;
        if (void* answer = judge(fish, data)) return answer;
    }
    return judge(l_now->henna, data);
}
base_process_class* fpcEx_Search(fpcLyIt_JudgeFunc judge, void* data) { return static_cast<base_process_class*>(searched(judge, data)); }
void* fopAcIt_Judge(fopAcIt_JudgeFunc judge, void* data) { return searched(judge, data); }
// The shop now requests one profile. Preserve creation order in the fixture
// and leave the real search index to repeated_work_searches_test.
static void* fpcM_SearchNamed(fpcLyIt_JudgeFunc judge, void* data, s16 name) {
    struct Query { fpcLyIt_JudgeFunc judge; void* data; s16 name; } query{judge, data, name};
    return searched([](void* p, void* arg) -> void* {
        auto* q = static_cast<Query*>(arg);
        return static_cast<base_process_class*>(p)->name == q->name ? q->judge(p, q->data) : nullptr;
    }, &query);
}
void* fpcSch_JudgeForPName(void* process, void* name) {
    return static_cast<base_process_class*>(process)->name == *static_cast<s16*>(name) ? process : NULL;
}
#include "cut_lines.inc"
Mtx J3DSys::mCurrentMtx;  // for the joints of a rod and a frog, which nothing here calculates
J3DSys::J3DSys() {}
J3DSys j3dSys;
interface_of_controller_pad mDoCPd_c::m_cpadInfo[4];
// What verify mode must see: links that all come out upright, by a table that lacks its numbers.
static bool l_wrongArcs;
static const u16* testArcs() {
    static const u16 wrong[1025] = {};
    return l_wrongArcs && l_now->weeds == dNativeLogic::Verify ? wrong : cM_atanTable();
}
#define cM_atanTable testArcs
// The memory of an actor comes zeroed: its constructor would only add the tables of virtual functions.
#undef fopAcM_ct
#define fopAcM_ct(actor, name) (void)0

// ---- the actor, once for each telling: its places, models and sticks are its file's own ----
#include "cut_ride.inc"
namespace ruled {
#include "cut_actor.inc"
}
namespace verified {
#include "cut_actor.inc"
}
namespace switched {
#include "cut_actor.inc"
}
#pragma push_macro("DUSK_TARGET_3DS")
#pragma push_macro("TARGET_PC")
#undef DUSK_TARGET_3DS
#undef TARGET_PC
namespace original {
#include "cut_actor.inc"
}
#pragma pop_macro("TARGET_PC")
#pragma pop_macro("DUSK_TARGET_3DS")

namespace {
enum { kOriginal, kRuled, kVerified, kSwitched };
struct {
    unsigned long long ticks, groups, rests, whole, checked, rolls, sways, twoShown, tilted, entered, caught, thrown, leans, touched, crowds;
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

struct Life {
    Random& r;
    unsigned long long seed;
    Telling told[kTellings];
    int order[kActors], fishes = 0;
    f32 fish[kFish][5];  // a fish's place, speed and size
    bool playing = false;
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }

    Life(Random& random, unsigned long long number) : r(random), seed(number) {
#define TELLING(kind, space) \
        told[kind].create = space::daFshop_Create, told[kind].execute = space::daFshop_Execute, \
        told[kind].places[0] = &space::BallStartPos, told[kind].places[1] = &space::BallEndPos
        TELLING(kOriginal, original), TELLING(kRuled, ruled), TELLING(kVerified, verified), TELLING(kSwitched, switched);
        told[kVerified].rule = told[kVerified].weeds = dNativeLogic::Verify;
        for (int i = 0; i < 8; i++) {
            MeshMaker make(r);
            l_files[i] = make.dzb();
            l_meshes[i] = loaded(l_files[i]);
        }
        link().offResetFlg0(daPy_py_c::RFLG0_FRONT_ROLL_CRASH);
        for (int n = 0; n < kTellings; n++) {
            told[n].room = l_rooms[n];
            for (int i = 0; i < 3; i++) told[n].rnd[i] = 100 + int(seed) * (i + 1);
            for (cXyz* place : told[n].places) place->set(0.0f, 0.0f, 0.0f);  // the last life ended with ticks of the verified one alone
        }
        enter();
    }

    template <typename F>
    void each(F change) {
        for (Telling& t : told) change(t);
    }

    // The room as it is made: nothing of the one before is left but what the actor's file keeps.
    void enter() {
        l_world = {u8(r.next()), u8(r.below(20)), 0, u32(r.next()), 1000};
        const u32 shift = 32 * r.below(64);  // the same actors at other addresses, now and then another one's
        for (int i = 0; i < kActors; i++) order[i] = i;
        if (r.below(3) == 0) for (int i = kActors; i > 1; i--) std::swap(order[i - 1], order[r.below(unsigned(i))]);
        const int swap = r.below(2) ? int(r.below(8)) : 0;
        fishes = r.below(6) ? 1 + int(r.below(14)) : kFish;
        totals.crowds += fishes == kFish;
        for (auto& f : fish) {
            f[0] = real(-790, -650), f[1] = real(20, 130), f[2] = real(-100, 290);
            f[3] = r.below(3) ? real(0, 4) : 0.1f, f[4] = real(0.2f, 1.1f);
        }
        each([&](Telling& t) {
            std::memset(t.room, 0, kRoom);
            t.used = 0;
            t.play([&] {
                t.take(shift);
                for (int i = 0; i < kActors; i++) t.actors[i] = nullptr;
                for (int i = 0; i < 9; i++) t.actors[i ? 1 + (i - 1 + swap) % 8 : 0] = static_cast<fshop_class*>(t.take(sizeof(fshop_class)));
                t.actors[9] = static_cast<fshop_class*>(t.take(sizeof(fshop_class)));
                for (int i = 0; i < kFish; i++) {
                    t.fish[i] = i < fishes ? static_cast<mg_fish_class*>(t.take(sizeof(mg_fish_class))) : nullptr;
                    if (i < fishes) reinterpret_cast<base_process_class&>(*t.fish[i]).name = fpcNm_MG_FISH_e;
                }
                swim(t);
                t.henna = static_cast<npc_henna_class*>(t.take(sizeof(npc_henna_class)));
                reinterpret_cast<base_process_class&>(*t.henna).name = fpcNm_NPC_HENNA_e;
                for (int i = 0; i < kActors; i++) {
                    fopAc_ac_c* actor = &t.actors[i]->actor;
                    reinterpret_cast<base_process_class&>(*actor).name = fpcNm_FSHOP_e;
                    actor->scale.set(1.0f, 1.0f, 1.0f);
                    fopAcM_SetParam(actor, i == 0 ? 0u : i == 9 ? 0xFFFFFF23u : u32(i - 1 - 155));
                    expect(t.create(actor) == cPhs_COMPLEATE_e, "an actor that is made", seed, i);
                }
            });
        });
        playing = false;
        totals.entered++;
        compare(-1);
    }

    void swim(Telling& t) {
        for (int i = 0; i < fishes; i++) {
            mg_fish_class& f = *t.fish[i];
            f.actor.current.pos.set(fish[i][0], fish[i][1], fish[i][2]), f.actor.speedF = fish[i][3], f.mJointScale = fish[i][4];
        }
    }

    // What the rest of the game does between two ticks.
    void between(bool quiet) {
        l_world.seed = u32(r.next());
        // The checks forget which meshes moved; a picture shows the board in view, and a tick may pass without one.
        const bool drawn = r.below(8) != 0;
        each([&](Telling& t) {
            t.shop().tableBgw->OffMoveFlag();
            for (int i = 0; i < 8; i++) {
                fshop_class& board = t.board(i);
                board.koro2WakuBgw->OffMoveFlag();
                for (int k = 0; board.mKoro2[k].model != NULL; k++) board.mKoro2[k].bgw->OffMoveFlag();
                if (drawn) board.field_0x400d = 1;
            }
        });
        link().offResetFlg0(daPy_py_c::RFLG0_FRONT_ROLL_CRASH);
        if (quiet) return;
        for (int i = 0; i < fishes; i++) {
            fish[i][0] = std::clamp(fish[i][0] + real(-6, 6), -790.0f, -650.0f), fish[i][2] = std::clamp(fish[i][2] + real(-9, 9), -100.0f, 290.0f);
            if (r.below(20) == 0) fish[i][3] = r.below(3) ? real(0, 4) : 0.1f;
        }
        each([&](Telling& t) { swim(t); });
        if (r.below(8) == 0) told[kSwitched].rule = r.below(3);
        if (r.below(8) == 0) told[kSwitched].weeds = r.below(3);
        if (r.below(12) == 0) throwWeed();
        for (int i = 0; i < 2; i++) camera().view.lookat.eye.set(real(-600, 600), real(0, 300), real(-600, 600));
        if (r.below(30) == 0) {
            link().onResetFlg0(daPy_py_c::RFLG0_FRONT_ROLL_CRASH);
            link().current.pos.set(real(-100, 400), 0, real(200, 600));
            totals.rolls++;
        }
        if (playing) {  // the stick tilts the board, the other one turns the view of it
            interface_of_controller_pad& pad = mDoCPd_c::getCpadInfo(PAD_1);
            static const f32 sticks[] = {0.0f, 0.0f, 0.1f, 1.0f, -1.0f, 0.5f, -0.3f};
            if (r.below(12) == 0) pad.mMainStickPosX = sticks[r.below(7)], pad.mMainStickPosY = sticks[r.below(7)];
            pad.mCStickPosX = sticks[r.below(20) % 7];
            const f32 aside = r.below(16) ? 0.0f : real(-40, 40);
            each([&](Telling& t) { t.shop().field_0x4014.z += aside; });  // it stays there while it is played
            totals.tilted++;
        }
        if (r.below(10)) return;
        const unsigned what = r.below(12), which = r.below(4) ? r.below(48) : 47, side = r.below(2);
        const int state = int(r.below(3)), board = int(r.below(8));
        const f32 size = r.below(2) ? real(0, 1500) : 40.0f * f32(r.below(5));
        const s16 turn = s16(r.next());
        if (what == 2 || what == 3) playing = state == 2;
        bool swaying = false;
        for (const fs_lure_s& lure : told[kOriginal].shop().mLure) swaying = swaying || lure.field_0x38 != 0 || lure.field_0x3c != 0;
        each([&](Telling& t) {
            fshop_class& shop = t.shop();
            switch (what) {
            case 0: case 1:  // a roll that all lures but one have forgotten
                if (!swaying) break;
                for (fs_lure_s& lure : shop.mLure) lure.field_0x38 = lure.field_0x3c = 0.0f;
                (side ? shop.mLure[which].field_0x38 : shop.mLure[which].field_0x3c) = size;
                break;
            case 2: case 3: shop.field_0x4010 = s16(state); break;  // the board on the table, lifted, played
            case 4: shop.field_0x400c = u8(turn); break;            // another level
            case 5: shop.field_0x4020.y = turn; break;
            case 6: shop.field_0x4020.x = shop.field_0x4020.z = 0; break;
            case 7:  // the ball waits or is thrown in, once it has its board
                if (t.actors[9]->field_0x4008 != nullptr) t.actors[9]->field_0x0572 = s16(side);
                break;
            case 8: shop.field_0x4060 = shop.field_0x4062 = 0; break;
            case 9: t.henna->field_0x7b9 = u8(side); break;
            case 10: t.board(board).field_0x400d = 0; break;        // two boards in view
            case 11: shop.field_0x4014.z += size; break;
            }
        });
        totals.sways += what < 2 && swaying && size != 0;
        l_world.time = int(r.below(3)) * 500;
    }

    // Links as the game never has them: head down, on end, flat, stretched or on one another.
    void throwWeed() {
        const unsigned which = r.below(60), how = r.below(4);
        cXyz links[15];
        for (cXyz& link : links) link.set(real(-20, 20), how == 1 ? real(-0.1f, 0.1f) - 3.0f : real(-40, 40), real(-20, 20));
        for (cXyz& link : links) if (how >= 2) link.x = link.z = 0.0f;
        const f32 sway = how == 3 ? -0.5f : real(0, 2);  // -0.5: none
        each([&](Telling& t) {
            fs_weed_s& weed = t.shop().mWeed[which];
            for (int i = 1; i < 15; i++) weed.field_0x00[i] = weed.field_0x00[i - 1] + links[i];
            weed.field_0xb8 = sway;
        });
        totals.thrown++;
    }

    void compare(int tick) {
        Telling& old = told[kOriginal];
        for (int n = 1; n < kTellings; n++) {
            Telling& t = told[n];
            const std::uint64_t apart = std::uint64_t(t.room - old.room);
            const std::uint64_t* a = reinterpret_cast<const std::uint64_t*>(old.room);
            const std::uint64_t* b = reinterpret_cast<const std::uint64_t*>(t.room);
            expect(t.used == old.used, "the memory taken", seed, tick, n);
            for (std::size_t i = 0; i < old.used / 8; i++) {
                if (a[i] == b[i] || (b[i] - a[i] == apart && a[i] - std::uint64_t(old.room) < kRoom)) continue;
                const u8* at = old.room + 8 * i;
                const char* what = "a model, a line or a mesh";
                bool own = false;  // what the original's class does not have
                for (int k = 0; k < kActors; k++) {
                    const std::ptrdiff_t in = at - reinterpret_cast<u8*>(old.actors[k]);
                    if (in < 0 || in >= std::ptrdiff_t(sizeof(fshop_class))) continue;
                    own = in >= std::ptrdiff_t(offsetof(fshop_class, mLuresHang) & ~std::size_t(7));
                    what = "an actor";
                }
                if (own) continue;
                expect(false, what, seed, tick, (long long)(8 * i));
                break;
            }
            for (int i = 0; i < 2; i++) expect(std::memcmp(t.places[i], old.places[i], sizeof(cXyz)) == 0, "the ball's places", seed, tick, n);
            expect(std::memcmp(t.stack, old.stack, sizeof(Mtx)) == 0 && std::memcmp(t.shared, old.shared, sizeof(Mtx)) == 0, "a shared matrix", seed, tick, n);
            expect(std::memcmp(t.rnd, old.rnd, sizeof(t.rnd)) == 0, "the random numbers", seed, tick, n);
            expect(t.asked == old.asked, "a search of the floor, a wall or a bubble", seed, tick, n);
        }
    }

    void tick(int number) {
        for (Telling& t : told) {
            const unsigned rests = t.census.shopRests, weedTicks = t.census.weedTicks;
            t.play([&] {
                for (int i : order) t.execute(t.actors[i]);
            });
            if (t.rule == dNativeLogic::Off) expect(t.census.shopRests == rests, "something at rest with the rule off", seed, number);
            expect((t.census.weedTicks != weedTicks) == (&t != &told[kOriginal] && t.weeds != dNativeLogic::Off && fishes <= 64),
                   "the wrong way for the weeds", seed, number, int(&t - told));
            totals.whole += &t == &told[kRuled] && t.census.shopRests == rests + 10;  // the lures, the rods and all eight boards
        }
        compare(number);
        int shown = 0;
        for (int i = 0; i < 8; i++) shown += told[kOriginal].board(i).field_0x400d == 0;
        totals.twoShown += shown > 1, totals.ticks++;
        for (const fs_weed_s& weed : told[kOriginal].shop().mWeed) totals.touched += weed.field_0xb8 > 0.05f;
    }

    // With a wrong table verify mode must count every weed and the shared matrix, and keep the old way's.
    void misleadWeeds(int number) {
        if (fishes > 64) return;
        const unsigned seen = told[kVerified].census.weedMismatches;
        told[kSwitched].weeds = dNativeLogic::On;
        l_wrongArcs = true, between(true), tick(number), l_wrongArcs = false;
        expect(told[kVerified].census.weedMismatches == seen + 61, "weeds that verify mode does not see", seed, told[kVerified].census.weedMismatches - seen);
        told[kVerified].census.weedMismatches = seen;
        totals.caught++;
    }

    void verifyTick() {
        between(true);
        told[kVerified].play([&] {
            for (int i : order) told[kVerified].execute(told[kVerified].actors[i]);
        });
    }

    // Verify mode must see what does not stand as its calculation would leave it.
    void plant(int what) {
        Telling& t = told[kVerified];
        fshop_class& shop = t.shop();
        int inView = 0, shown = 0;
        while (what >= 11 && t.board(inView).field_0x400d != 0) inView++;
        for (int i = 0; i < 8; i++) shown += t.board(i).field_0x400d == 0;
        const bool shopFirst = order[0] == 0;  // as the game makes them; otherwise a drawn board is hidden on the next tick
        if (what >= 11 && !shopFirst) return;
        fshop_class& board = t.board(what >= 11 ? inView : int(r.below(8)));  // only a board in view writes the last four
        int parts = 0;
        while (board.mKoro2[parts].model != NULL) parts++;
        fs_koro2_s& part = board.mKoro2[r.below(unsigned(parts))];
        fs_lure_s& lure = shop.mLure[r.below(32)];
        fs_rod_s& rod = shop.mRod[r.below(3)];
        const int row = int(r.below(3)), column = int(r.below(4));
        const bool still = board.mBoardTicks == 2 && std::memcmp(&board.mBoardGiven.pos, &board.field_0x4014, sizeof(cXyz)) == 0 && !playing &&
                           (board.field_0x400d != 0 || (shopFirst && shown == 1));  // two in view take turns
        if (what >= 6 && !still) return;
        switch (what) {
        case 0: lure.model->getBaseTRMtx()[row][column] += 1.0f; break;
        case 1: lure.hookModel[row & 1]->getBaseTRMtx()[row][column] += 1.0f; break;
        case 2: lure.field_0x30++; break;
        case 3: rod.model->getBaseTRMtx()[row][column] += 1.0f; break;
        case 4: rod.line_mat.getPos(0)[r.below(8)].y += 1.0f; break;
        case 5: rod.ringModel[r.below(6)]->getBaseTRMtx()[row][column] += 1.0f; break;
        case 6: board.field_0x4030[row][column] += 1.0f; break;
        case 7: part.bgMtx[row][column] += 1.0f; break;
        case 8: part.bgw->m_inv_mtx[row][column] += 1.0f; break;
        case 9: board.koro2WakuBgw->m_mtx[row][column] += 1.0f; break;
        case 10: board.mBoardStack[row][column] += 1.0f; break;
        case 11: part.model->getBaseTRMtx()[row][column] += 1.0f; break;
        case 12: part.world_pos.x += 1.0f; break;
        case 13: t.places[column & 1]->z += 1.0f; break;
        case 14: board.mpA_crwaku_model->getBaseTRMtx()[row][column] += 1.0f; break;
        }
        const unsigned seen = t.census.shopMismatches;
        verifyTick();
        expect(t.census.shopMismatches > seen, "a fault verify mode does not see", seed, what, row * 4 + column);
        for (int i = 0; i < 2; i++) verifyTick();  // until everything stands as it should again
        t.census.shopMismatches = seen;
        totals.caught++;
    }
};

void live(unsigned long long seed) {
    Random r(seed);
    flushDenormals(seed & 1);
    auto life = std::make_unique<Life>(r, seed);
    int tick = 0;
    for (const int ticks = 40 + int(r.below(120)); tick < ticks && failures == 0; tick++) {
        life->between(false), life->tick(tick);
        if (r.below(150) == 0) life->enter();
    }
    for (int i = 0; i < 42 && failures == 0; i++) life->between(true), life->tick(tick++);  // until every lure hangs
    if (failures == 0) life->misleadWeeds(tick);
    for (int what = 0; what < 15 && failures == 0; what++) life->plant(what);
    flushDenormals(false);
    for (const Telling& t : life->told) {
        expect(t.census.shopMismatches == 0 && t.census.weedMismatches == 0, "the rules' own check", seed, t.census.shopMismatches, t.census.weedMismatches);
    }
    totals.leans += life->told[kRuled].census.weedLeans;
    totals.groups += life->told[kRuled].census.shopGroups, totals.rests += life->told[kRuled].census.shopRests;
    totals.checked += life->told[kVerified].census.shopChecks;
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned lives = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 100;
    for (unsigned seed = 1; seed <= lives && failures == 0; seed++) live(seed);
    if (failures == 0) {
        expect(totals.rests > totals.groups / 2 && totals.checked > totals.groups / 2 && totals.whole > totals.ticks / 5, "a shop that mostly rests", 0,
               (long long)totals.rests, (long long)totals.whole);
        expect(totals.rolls != 0 && totals.sways != 0 && totals.twoShown != 0 && totals.tilted != 0 && totals.caught != 0 && totals.entered > lives &&
                   totals.thrown != 0 && totals.crowds != 0,
               "a shop where all of it happens", 0);
        expect(totals.touched > totals.ticks && totals.leans > 840 * totals.entered && totals.leans < 840 * totals.ticks / 4, "weeds that sway and are touched", 0,
               (long long)totals.touched, (long long)totals.leans);
    }
    std::printf("shop: %u lives, %llu ticks, %llu groups met, %llu left at rest, all ten on %llu ticks, %llu checked; %llu rolls, %llu lures that swayed alone, "
                "two boards in view on %llu ticks, one played on %llu, the room entered %llu times (%llu with a crowd of fish); %llu times a weed that a fish "
                "touches, %llu thrown about, %llu links that asked the functions; %llu faults seen by verify mode, %d differences\n",
                lives, totals.ticks, totals.groups, totals.rests, totals.whole, totals.checked, totals.rolls, totals.sways, totals.twoShown, totals.tilted,
                totals.entered, totals.crowds, totals.touched, totals.thrown, totals.leans, totals.caught, failures);
    return finish();
}
