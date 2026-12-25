// The fish that ask whether one of them is on a hook (d_a_mg_fish.cpp pl_check): the answer found once
// a tick (logic.txt fishhook) against the original's, for which each fish asks every process. Random
// rooms of fish, rods and others that come and go; fish that a jump or the rod puts on a hook before
// the first question of a tick or after it, and that leave it again; fish that leave their layer in the
// middle of a tick; a fish that asks while it is made; more fish than the list holds. Every fish must
// get the original's answer.
//   repeated_work_hooks_test RUNS
#include "repeated_work.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include "d/dolzel_rel.h"
#include "d/actor/d_a_mg_fish.h"
#include "SSystem/SComponent/c_counter.h"
#include "d/d_native_logic.h"
#include "f_pc/f_pc_named_search.h"

namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic
counter_class g_Counter;

namespace {
struct Body {  // a process, large enough for a fish
    alignas(16) u8 raw[sizeof(mg_fish_class)] = {};
    mg_fish_class& fish() { return *reinterpret_cast<mg_fish_class*>(raw); }
    base_process_class& process() { return *reinterpret_cast<base_process_class*>(raw); }
};
std::vector<std::unique_ptr<Body>> l_order;  // as the walk over the layers meets them
alignas(16) u8 l_player[sizeof(fopAc_ac_c)];
layer_class* const kLayer = reinterpret_cast<layer_class*>(l_player);  // any place that is not NULL
constexpr int kActor = 7;
unsigned long long l_walks;
}  // namespace

fopAc_ac_c* dComIfGp_getPlayer(int) { return reinterpret_cast<fopAc_ac_c*>(l_player); }
BOOL fopAc_IsActor(void* i_actor) { return static_cast<fopAc_ac_c*>(i_actor)->actor_type == kActor; }
base_process_class* fpcEx_Search(fpcLyIt_JudgeFunc i_judge, void* i_data) {
    l_walks++;
    for (auto& body : l_order) {
        if (body->process().layer_tag.layer == NULL) continue;
        if (void* found = i_judge(body->raw, i_data)) return static_cast<base_process_class*>(found);
    }
    return NULL;
}
#if defined(DUSK_TARGET_3DS)
// Only the processes of these names are asked, in the order of the whole walk (f_pc_layer_iter.cpp).
base_process_class* fpcEx_SearchNamed(fpcLyIt_JudgeFunc i_judge, void* i_data, const s16* i_names, int i_count) {
    l_walks++;
    for (auto& body : l_order) {
        if (body->process().layer_tag.layer == NULL) continue;
        if (std::find(i_names, i_names + i_count, body->process().name) == i_names + i_count) continue;
        if (void* found = i_judge(body->raw, i_data)) return static_cast<base_process_class*>(found);
    }
    return NULL;
}
#endif

#define ACTION_MG_FISH_MF_HIT 52
namespace console {
#include "cut_search.inc"
void jump(mg_fish_class* i_this) {
#include "cut_jump.inc"
}
void rod(mg_fish_class* i_mg_fish) {
#include "cut_rod.inc"
}
}  // namespace console
#undef DUSK_FISH_SEARCH_HOOKED
#undef DUSK_FISH_SEARCH_FISH
#undef DUSK_FISH_SEARCH_ROD
#undef DUSK_FISH_SEARCH_FROG
#undef DUSK_FISH_SEARCH_BY_ID
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
namespace original {
#include "cut_search.inc"
}
#pragma pop_macro("DUSK_TARGET_3DS")

namespace {
struct {
    unsigned long long asks, hooked, late, none, checks, full, born;
} totals;

struct World {
    Random r;
    unsigned long long seed;
    explicit World(unsigned long long number) : r(number), seed(number) { l_order.clear(); }
    f32 real(f32 low, f32 high) { return low + (high - low) * f32(r.below(100001)) / 100000.f; }
    Body& born(int name) {
        auto body = std::make_unique<Body>();
        mg_fish_class& fish = body->fish();
        body->process().name = s16(name);
        body->process().layer_tag.layer = kLayer;
        fish.actor.actor_type = r.below(12) ? kActor : kActor + 1;
        fish.actor.current.pos.set(real(-900, 900), real(-90, 0), real(-900, 900));
        fish.mCurAction = s16(r.below(8) ? r.below(40) : 50 + r.below(5));
        fish.mDistToPlayer = r.below(6) ? real(600, 3000) : real(0, 700);
        fish.field_0xc40 = real(100, 700);
        Body& kept = *body;
        l_order.insert(l_order.begin() + r.below(unsigned(l_order.size()) + 1), std::move(body));
        return kept;
    }
    static bool isFish(Body& body) { return body.process().name == fpcNm_MG_FISH_e; }
    void ask(Body& body) {
        mg_fish_class& fish = body.fish();
        reinterpret_cast<fopAc_ac_c*>(l_player)->speedF = real(-30, 30);
        const f32 near = r.below(2) ? 500.0f : fish.field_0xc40;
        const s32 now = console::pl_check(&fish, near), then = original::pl_check(&fish, near);
        expect(now == then, "a fish's answer", seed, now, then);
        totals.asks++, totals.hooked += then == 3;
    }
    // What the rest of a tick does to a fish between two questions.
    void change() {
        if (l_order.empty()) return;
        Body& body = *l_order[r.below(unsigned(l_order.size()))];
        if (!isFish(body)) return;
        const unsigned what = r.below(16);
        if (what == 0) console::jump(&body.fish()), totals.late++;
        if (what == 1) console::rod(&body.fish()), totals.late++;
        if (what < 8 && what > 2) body.fish().mCurAction = s16(r.below(40));
        if (what == 8) body.process().layer_tag.layer = NULL;  // deleted: its memory lives until the tick's end
    }
    void tick(unsigned most) {
        for (std::size_t n = l_order.size(); n-- != 0;) {  // those deleted a tick ago, and some that leave between two
            if (l_order[n]->process().layer_tag.layer == NULL || r.below(40) == 0) l_order.erase(l_order.begin() + long(n));
        }
        // Fish swim on: seldom does one stay on a hook.
        for (auto& body : l_order) {
            if (r.below(4) == 0) body->fish().mCurAction = 1;
        }
        if (l_order.size() < most) {
            Body& body = born(r.below(3) ? int(fpcNm_MG_FISH_e) : r.below(2) ? int(fpcNm_MG_ROD_e) : int(fpcNm_FR_e));
            if (isFish(body) && r.below(2)) {  // its create runs its first tick; others may follow it
                console::l_fishSearchInCreate = true;
                ask(body);
                console::l_fishSearchInCreate = false;
                born(int(fpcNm_MG_FISH_e)), totals.born++;
            }
        }
        const bool calm = r.below(3) != 0;
        std::vector<Body*> turn;
        for (auto& body : l_order) turn.push_back(body.get());
        for (std::size_t n = turn.size(); n > 1; n--) std::swap(turn[n - 1], turn[r.below(unsigned(n))]);
        if (!calm) change();
        unsigned fish = 0;
        for (Body* body : turn) {
            if (!isFish(*body) || body->process().layer_tag.layer == NULL) continue;
            ask(*body), fish++;
            if (!calm && r.below(4) == 0) change();
        }
        totals.full += fish > 64;
        g_Counter.mCounter0++;
    }
    void run() {
        dNativeLogic::l_config.fishHook = seed % 6 ? dNativeLogic::On : seed % 12 ? dNativeLogic::Verify : dNativeLogic::Off;
        dNativeLogic::census = {};
        const unsigned most = r.below(6) ? 2 + r.below(45) : 100;
        for (unsigned n = 0; n < most; n++) born(r.below(5) ? int(fpcNm_MG_FISH_e) : int(fpcNm_MG_ROD_e));
        for (unsigned n = 0; n < 60 && failures == 0; n++) tick(most);
        const auto& c = dNativeLogic::census;
        expect(c.fishMismatches == 0, "the rule's own check", seed, c.fishMismatches);
        if (dNativeLogic::l_config.fishHook == dNativeLogic::Off) expect(c.fishNone == 0, "a rule at work while it is off", seed, c.fishNone);
        totals.none += c.fishNone, totals.checks += c.fishChecks;
    }
};

// Verify mode must see a fish that came on a hook and nobody said so.
void eyes() {
    World world(5);
    dNativeLogic::l_config.fishHook = dNativeLogic::Verify;
    for (int n = 0; n < 5; n++) {
        Body& body = world.born(int(fpcNm_MG_FISH_e));
        body.fish().actor.actor_type = kActor, body.fish().mCurAction = 1, body.fish().mDistToPlayer = 5000;
    }
    const auto sees = [&] {
        dNativeLogic::census = {};
        world.ask(*l_order[0]);
        expect(dNativeLogic::census.fishChecks == 1, "a question checked", 0);
        return dNativeLogic::census.fishMismatches != 0;
    };
    expect(!sees(), "a mismatch where there is none", 0);
    l_order[3]->fish().mCurAction = 52;
    expect(sees(), "a fish on a hook unseen", 0);
    g_Counter.mCounter0++;
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long runs = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    eyes();
    for (unsigned long long seed = 1; seed <= runs * 5 && failures == 0; seed++) World(seed).run();
    std::printf("hooks: %llu questions, %llu met a fish on a hook, %llu came on one within a tick; %llu answered at once and %llu checked; "
                "%llu ticks with more fish than the list holds, %llu asked while they were made\n",
                totals.asks, totals.hooked, totals.late, totals.none, totals.checks, totals.full, totals.born);
    expect(totals.none > totals.asks / 4 && totals.hooked > totals.asks / 50 && totals.late > runs && totals.checks > runs && totals.full > runs / 2 && totals.born > runs,
           "ticks of every kind", 0, (long long)totals.none, (long long)totals.hooked);
    return finish();
}
