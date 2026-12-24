// The six chains of a locked door (d_a_obj_keyhole.cpp): one at rest is left as it stands (logic.txt
// chainrest). The actor's own text, from its Create on, lives the same lives as the 3DS compiles it,
// with the rule on, in verify mode and with the rule switched in the middle, and as the original has
// it: doors of every kind and place, locks touched and hit, chains hit and rolled into, doors moved,
// and at last the whole unlock, tick by tick, until the chains lie on the floor. After every tick the
// actor, the links' matrices, the shared matrices, the random numbers and all the actor asked of the
// collision, the sounds, the pad and the particles must be the same to the last bit. Half of the lives
// flush denormals to zero, as the console does.
#include "repeated_work.hpp"
#include <cstddef>
#include <new>
#include "d/dolzel_rel.h"
#include "d/actor/d_a_obj_keyhole.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_native_logic.h"
#include "d/d_s_play.h"
#include "SSystem/SComponent/c_math.h"

// ---- what the actor stands on ----
extern "C" {
int dusk_native_rnd_mode = 1;
unsigned dusk_native_math_checks, dusk_native_math_mismatches;
}
namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
void OSReport(const char*, ...) {}
void* fpcSch_JudgeByID(void*, void*) { return nullptr; }  // named by the colliders, whose hits here have no actor
#include "cut_around.inc"

namespace {
constexpr int kModels = 6 * 16 + 1;
// Every telling of a life is played in this one place, so that the pointers in it are the same.
alignas(16) u8 l_actor[sizeof(obj_keyhole_class)];
alignas(16) u8 l_morf[sizeof(mDoExt_McaMorf)];
alignas(16) u8 l_models[kModels][sizeof(J3DModel)];
alignas(16) u8 l_player[sizeof(daPy_py_c)];
alignas(16) u8 l_checker[sizeof(dCcS)], l_pad[sizeof(dVibration_c)];
obj_keyhole_class& actor() { return *reinterpret_cast<obj_keyhole_class*>(l_actor); }
mDoExt_McaMorf& morf() { return *reinterpret_cast<mDoExt_McaMorf*>(l_morf); }
J3DModel& model(int i) { return *reinterpret_cast<J3DModel*>(l_models[i]); }
daPy_py_c& link() { return *reinterpret_cast<daPy_py_c*>(l_player); }

struct {
    bool roll, ground, unlocked;
    f32 floor;
    s16 frames;
    int hitType;
} l_room;
std::vector<u32> l_asked;  // what the actor asked of the rest of the game

template <typename T>
void note(const T& value) {
    u32 words[(sizeof(T) + 3) / 4] = {};
    std::memcpy(words, &value, sizeof(T));
    l_asked.insert(l_asked.end(), std::begin(words), std::end(words));
}
bool rollsIntoIt(const void*) { return l_room.roll; }
dCcD_Sph l_other;  // what hits and touches
}  // namespace

fopAc_ac_c* dComIfGp_getPlayer(int) { return &link(); }
dCcS* dComIfG_Ccsp() { return reinterpret_cast<dCcS*>(l_checker); }
dVibration_c& dComIfGp_getVibration() { return *reinterpret_cast<dVibration_c*>(l_pad); }
s8 dComIfGp_getReverb(int) { return 0; }
BOOL dComIfGs_isSwitch(int, int) { return l_room.unlocked; }
void* dComIfG_getObjectRes(const char*, int) { return l_models; }
int dComIfG_resLoad(request_of_phase_process_class*, const char*) { return cPhs_COMPLEATE_e; }
int dComIfGp_addSimpleModel(J3DModelData*, int, u8) { return 0; }
DUSK_GAME_DATA f32 fopAcM_gc_c::mGroundY;
bool fopAcM_gc_c::gndCheck(const cXyz* at) {
    mGroundY = at->y - l_room.floor;
    return l_room.ground;
}
bool fopAcM_entrySolidHeap(fopAc_ac_c*, heapCallbackFunc, u32) {  // the models useHeapInit makes
    obj_keyhole_class& a = actor();
    if (a.arg0 == 0 || a.arg0 == 3) {
        a.lock_model = &model(0);
    } else {
        a.lock_modelMorf = &morf();
        morf().mpModel = &model(0);
        morf().mFrameCtrl.init(l_room.frames);
        morf().mFrameCtrl.setAttribute(J3DFrameCtrl::EMode_NONE), morf().mFrameCtrl.setRate(0.0f);
    }
    for (int i = 0; i < 6 * a.chain_num; i++) a.chain_s[i / a.chain_num].model[i % a.chain_num] = &model(i + 1);
    return true;
}
u32 mDoExt_McaMorf::play(Vec* at, u32, s8) {
    note(*at);
    mFrameCtrl.update();
    return 1;
}
void mDoExt_McaMorf::modelCalc() { note(mFrameCtrl.getFrame()), note(mpModel->getBaseTRMtx()); }
void cCcS::Set(cCcD_Obj* obj) {
    const dCcD_Sph& s = *static_cast<dCcD_Sph*>(static_cast<dCcD_GObjInf*>(obj));
    note(u32(reinterpret_cast<const u8*>(&s) - l_actor)), note(s.GetC()), note(s.GetR());
}
fopAc_ac_c* at_power_check(dCcU_AtInfo* info) {
    note(u32(info->mpCollider == &l_other)), note(*calc_mtx == nullptr);
    info->mHitType = u8(l_room.hitType);
    return NULL;
}
void def_se_set(Z2Creature* sound, cCcD_Obj*, u32 on, fopAc_ac_c*) { note(u32(reinterpret_cast<u8*>(sound) - l_actor)), note(on); }
void Z2Creature::init(Vec*, Vec*, u8, u8) {}
void Z2Creature::framework(u32, s8) { note(0x5e5e5e5eu); }
Z2SoundHandlePool* Z2Creature::startCreatureSound(JAISoundID id, u32, s8) {
    note(u32(id));
    return NULL;
}
bool dVibration_c::StartShock(int mode, int flags, cXyz at) {
    note(mode), note(flags), note(at);
    return true;
}
void fopAcM_effSmokeSet1(u32*, u32*, const cXyz* at, const csXyz*, f32 size, const dKy_tevstr_c*, int) { note(*at), note(size); }

// ---- the actor, twice ----
#include "cut_scale.inc"
namespace console {
#include "cut_actor.inc"
}
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
namespace original {
#include "cut_actor.inc"
}
#pragma pop_macro("DUSK_TARGET_3DS")

namespace {
struct {
    unsigned long long ticks, chains, left, checked, wakes[3], unlocks, fallen, small, caught;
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

// One telling of a life: what the actor's tick reads and writes.
struct Telling {
    int (*create)(fopAc_ac_c*);
    int (*execute)(obj_keyhole_class*);
    unsigned rule = 0;
    dNativeLogic::Census census = {};
    u8 body[sizeof(l_actor)] = {}, lock[sizeof(l_morf)] = {};
    Mtx links[kModels] = {}, shared = {}, stack = {};
    int rnd[6] = {};
    std::vector<u32> asked;
    obj_keyhole_class& door() { return *reinterpret_cast<obj_keyhole_class*>(body); }

    template <typename F>
    void play(F what) {
        std::memcpy(l_actor, body, sizeof(body)), std::memcpy(l_morf, lock, sizeof(lock));
        for (int i = 0; i < kModels; i++) std::memcpy(model(i).getBaseTRMtx(), links[i], sizeof(Mtx));
        std::memcpy(*calc_mtx, shared, sizeof(Mtx)), std::memcpy(mDoMtx_stack_c::get(), stack, sizeof(Mtx));
        cM_initRnd(rnd[0], rnd[1], rnd[2]);
        std::swap(dNativeLogic::census, census);
        dNativeLogic::l_config.chainRest = rule;
        l_asked.clear();
        what(*this);
        asked = l_asked;
        std::swap(dNativeLogic::census, census);
        cM_rndState(rnd);
        std::memcpy(shared, *calc_mtx, sizeof(Mtx)), std::memcpy(stack, mDoMtx_stack_c::get(), sizeof(Mtx));
        for (int i = 0; i < kModels; i++) std::memcpy(links[i], model(i).getBaseTRMtx(), sizeof(Mtx));
        std::memcpy(body, l_actor, sizeof(body)), std::memcpy(lock, l_morf, sizeof(lock));
    }
    void tick() {
        play([](Telling& t) { t.execute(&actor()); });
    }
};

enum { kOriginal, kOn, kVerify, kSwitched };

struct Life {
    Random& r;
    unsigned long long seed;
    std::vector<Telling> told;
    unsigned busy;  // one tick in `busy` disturbs the door
    bool far;       // so far out that a link can turn without moving: there sways come and go at once
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    template <typename F>
    void each(F change) {
        for (Telling& t : told) change(t.door());
    }
    obj_keyhole_class& door() { return told[kOriginal].door(); }

    Life(Random& random, unsigned long long number) : r(random), seed(number), told(4) {
        static const void* methods[1024];
        std::fill(std::begin(methods), std::end(methods), reinterpret_cast<const void*>(&rollsIntoIt));
        std::memset(l_player, 0, sizeof(l_player));
        *reinterpret_cast<const void* const**>(l_player) = methods;
        far = r.below(12) == 0;
        busy = far ? 3 : r.below(3) ? 40 + r.below(80) : 3 + r.below(12);
        // Doors stand on whole places, many of them on an axis of the map.
        static const f32 places[] = {0.0f, -0.0f, 0.0f, 3950.0f, -4695.0f, 15185.0f, 250.0f, -100.0f};
        static const s16 angles[] = {0, -0x8000, 0x4000, -0x4000, 0x2000, 24576};
        cXyz place(places[r.below(8)], r.below(4) ? f32(int(r.below(9000)) - 3000) : 0.0f, r.below(3) ? places[r.below(8)] : real(-9000, 9000));
        if (far) place = cXyz(262144.0f, 200000.0f, -262144.0f);
        const s16 angle = r.below(5) ? angles[r.below(6)] : s16(r.next());
        const u32 kind = r.below(2) ? 0xFF : r.below(10);
        l_room = {false, r.below(4) != 0, r.below(25) == 0, r.below(3) ? 100.0f : real(90, 400), s16(20 + r.below(60)), 0};
        for (unsigned n = 0; n < told.size(); n++) {
            Telling& t = told[n];
            t.create = n == kOriginal ? original::daObj_Keyhole_Create : console::daObj_Keyhole_Create;
            t.execute = n == kOriginal ? original::daObj_Keyhole_Execute : console::daObj_Keyhole_Execute;
            t.rule = n == kVerify ? dNativeLogic::Verify : dNativeLogic::On;
            for (int i = 0; i < 3; i++) t.rnd[i] = 100 + int(seed) * (i + 1);
            fopAc_ac_c& a = t.door().actor;
            a.home.pos = a.current.pos = place;
            a.home.angle.y = a.current.angle.y = a.shape_angle.y = angle;
            fopAcM_SetParam(&a, (l_room.unlocked ? 0x11000000u : 0xFF000000u) | kind);
            t.play([](Telling& u) {
                // What the class's constructor makes, but for the sound: the actor's memory comes zeroed.
                obj_keyhole_class& d = actor();
                new (&d.ccStts) dCcD_Stts, new (&d.ccSph) dCcD_Sph, new (&d.atInfo) dCcU_AtInfo;
                for (kh_chain_s& chain : d.chain_s) {
                    new (&chain.ccStts) dCcD_Stts;
                    for (dCcD_Sph& s : chain.ccSph) new (&s) dCcD_Sph;
                }
                fopAcM_OnCondition(&d.actor, fopAcCnd_INIT_e);
                original::hio_set = console::hio_set = 0;
                u.create(&d.actor);
            });
        }
        compare(-1);
    }

    // What the rest of the game does between two ticks.
    void between() {
        l_room.roll = l_room.roll && r.below(4);
        const auto calm = [](dCcD_Sph& s) { s.ClrTgHit(), s.ClrCoHit(), s.OnTgHitNoActor(), s.OnCoHitNoActor(); };
        each([&](obj_keyhole_class& d) {
            calm(d.ccSph);
            for (kh_chain_s& chain : d.chain_s) for (dCcD_Sph& s : chain.ccSph) calm(s);
        });
        link().current.pos = r.below(3) ? door().actor.home.pos + cXyz(real(-60, 60), 0, real(-60, 60)) : cXyz(real(-900, 900), 0, real(-900, 900));
        if (r.below(9) == 0) told[kSwitched].rule = r.below(3);
        if (r.below(busy)) return;
        const int i = int(r.below(6)), j = int(r.below(3));
        // What is left of a sway after many ticks, down to the last that cLib_addCalc0 can make smaller
        // (a sum of the console is never a denormal).
        static const f32 sways[] = {0.0f, 1e-44f, 5e-38f, 5.8e-38f, 6e-38f, 1.2e-37f, 1e-36f, 1e-30f, 1e-20f, 1e-9f, 1e-4f, 1.0f};
        static volatile f32 one = 1.0f;
        const f32 sway = sways[r.below(12)] * one;
        static const f32 steps[] = {0.0f, 0.0f, 1.0f, -1.0f};
        const cXyz move(steps[r.below(4)], steps[r.below(4)], steps[r.below(4)]);
        const unsigned what = far ? 8 : r.below(12);
        l_room.hitType = r.below(2) ? 2 : 11;
        each([&](obj_keyhole_class& d) {
            switch (what) {
            case 0: case 1: d.ccSph.SetCoHit(&l_other); break;  // Link stands against the lock
            case 2: d.ccSph.SetTgHit(&l_other); break;
            case 3: case 4: d.chain_s[i].ccSph[j].SetTgHit(&l_other); break;
            case 5: case 6: l_room.roll = true; break;
            case 7: d.chain_s[i].field_0x238 = sway; break;
            case 8: for (kh_chain_s& chain : d.chain_s) chain.field_0x238 = j ? sway : 0.0f; break;
            case 9: d.field_0x2ae4 = sway; break;
            case 10: d.actor.home.pos += move; break;
            case 11:
                if (j == 0) d.actor.current.angle.y += s16(1 << i);
                else if (j == 1) d.field_0x2ae8 += 25.0f * f32(i);  // a floor that comes up to the chains
                else d.actor.home.pos.x = -d.actor.home.pos.x;
            }
        });
        totals.small += (what == 7 || what == 8) && sway != 0.0f && sway < 1e-19f;
    }

    void compare(int tick) {
        Telling& old = told[kOriginal];
        constexpr size_t kept = offsetof(obj_keyhole_class, field_0x2cb4) + 1;  // what the original has
        for (unsigned n = 1; n < told.size(); n++) {
            Telling& t = told[n];
            if (std::memcmp(t.body, old.body, kept) != 0) {
                size_t at = 0;
                while (t.body[at] == old.body[at]) at++;
                expect(false, "the actor", seed, tick, (long long)at);
            }
            expect(std::memcmp(t.links, old.links, sizeof(t.links)) == 0, "a link's matrix", seed, tick, n);
            expect(std::memcmp(t.shared, old.shared, sizeof(Mtx)) == 0, "the shared matrix", seed, tick, n);
            expect(std::memcmp(t.stack, old.stack, sizeof(Mtx)) == 0 && std::memcmp(t.lock, old.lock, sizeof(t.lock)) == 0, "the lock", seed, tick, n);
            expect(std::memcmp(t.rnd, old.rnd, sizeof(t.rnd)) == 0, "the random numbers", seed, tick, n);
            expect(t.asked == old.asked, "a collider, a sound, a shock or smoke", seed, tick, n);
        }
    }

    void tick(int number) {
        const u8 before = told[kOn].door().mChainsAtRest;
        for (Telling& t : told) {
            const unsigned rests = t.census.chainRests;
            t.tick();
            if (t.rule == dNativeLogic::Off) expect(t.census.chainRests == rests, "a chain at rest with the rule off", seed, number);
        }
        compare(number);
        const u8 woken = before & ~told[kOn].door().mChainsAtRest;
        for (int i = 0; i < 6; i++) totals.wakes[door().field_0x2ca6 != 0 ? 2 : door().chain_s[i].field_0x238 != 0 ? 1 : 0] += woken >> i & 1;
        totals.ticks++;
    }

    // Verify mode must see a chain that does not stand as its calculation would leave it.
    void plant() {
        Telling& t = told[kVerify];
        const u8 rest = t.door().mChainsAtRest;
        Telling next = t;
        next.tick();
        if (next.census.chainChecks == t.census.chainChecks) return;  // the lock has moved again: no chain is at rest
        int i = int(r.below(6));
        while (!(rest >> i & 1) || t.door().chain_s[i].field_0x238 != 0) if (++i == 6) return;
        kh_chain_s& chain = t.door().chain_s[i];
        const int what = int(r.below(3)), last = t.door().chain_num - 1, link = what == 2 && r.below(2) ? last : int(r.below(unsigned(last) + 1));
        if (what == 0) chain.field_0x1d8[link].y++;
        else if (what == 1) t.links[1 + i * t.door().chain_num + link][2][3] += 1.0f;
        else chain.field_0x58[link ? link : 1].x += 1.0f;
        const unsigned seen = t.census.chainMismatches;
        t.tick();
        expect(t.census.chainMismatches > seen, "a fault verify mode does not see", seed, what, link);
        t.census.chainMismatches = seen;
        totals.caught++;
    }
};

void live(unsigned long long seed) {
    Random r(seed);
    flushDenormals(seed & 1);
    Life life(r, seed);
    const int ticks = r.below(6) ? 60 + int(r.below(90)) : int(r.below(30));
    int tick = 0;
    for (; tick < ticks && failures == 0; tick++) life.between(), life.tick(tick);
    if (r.below(4) == 0) {
        life.plant();
    } else {
        // The key turns: the door tells the lock, which opens, falls, lets the chains go and says so.
        if (!l_room.unlocked) life.each([](obj_keyhole_class& d) { d.setOpen(); });
        int after = 0;
        for (; after < 25 && tick < ticks + 400 && failures == 0; tick++) {
            life.tick(tick);
            after += life.door().checkOpenEnd();
            life.between();
        }
        expect(failures != 0 || after == 25, "a lock that never opens", seed, life.door().action * 100 + life.door().mode, life.door().arg0);
        totals.unlocks++, totals.fallen += life.door().field_0x2ca6 != 0;
    }
    flushDenormals(false);
    for (const Telling& t : life.told) expect(t.census.chainMismatches == 0, "the rule's own check", seed, t.census.chainMismatches);
    totals.chains += life.told[kOn].census.chainTicks, totals.left += life.told[kOn].census.chainRests;
    totals.checked += life.told[kVerify].census.chainChecks;
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned lives = argc > 1 ? unsigned(std::strtoul(argv[1], nullptr, 10)) : 200;
    for (unsigned seed = 1; seed <= lives && failures == 0; seed++) live(seed);
    if (failures == 0) {
        expect(totals.left > totals.chains / 3 && totals.checked > totals.chains / 3, "chains that mostly rest", 0, (long long)totals.left, (long long)totals.checked);
        expect(totals.wakes[0] != 0 && totals.wakes[1] != 0 && totals.wakes[2] != 0 && totals.small != 0 && totals.caught != 0, "every way to wake a chain", 0);
    }
    std::printf("chains: %u lives, %llu ticks, %llu chains met, %llu left at rest, %llu checked; woken by the lock or the door %llu, by a sway %llu, "
                "by the unlock %llu; %llu whole unlocks, %llu with chains on the floor; %llu faults seen by verify mode, %d differences\n",
                lives, totals.ticks, totals.chains, totals.left, totals.checked, totals.wakes[0], totals.wakes[1], totals.wakes[2], totals.unlocks,
                totals.fallen, totals.caught, failures);
    return finish();
}
