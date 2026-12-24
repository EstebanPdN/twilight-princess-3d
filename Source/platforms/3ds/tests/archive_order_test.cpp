// Actors are made when their archives have arrived, and in the order in which
// the disc brought them (native/model_requests.hpp). The processes are the
// game's (f_pc). Its archives (d_resorce), the phases of a load
// (d_com_inf_game.cpp), the rooms' banks (d_stage.cpp) and the calls to the
// loader (native/model_loader.cpp) are cut out of the sources by
// Tools/3ds/test_archive_order.py, and the loader's own queue is behind them.
#undef NDEBUG
#include "../native/model_queue.hpp"
#include "../native/model_requests.hpp"
#include "../runtime/gx_profile.hpp"
#include "../runtime/tour_load_cost.hpp"
#include "SSystem/SComponent/c_malloc.h"
#include "SSystem/SComponent/c_phase.h"
#include "d/d_native_logic.h"
#include "f_pc/f_pc_delete_tag.h"
#include "f_pc/f_pc_deletor.h"
#include "f_pc/f_pc_executor.h"
#include "f_pc/f_pc_fstcreate_req.h"
#include "f_pc/f_pc_layer.h"
#include "f_pc/f_pc_load.h"
#include "f_pc/f_pc_node.h"
#include "f_pc/f_pc_pause.h"
#include "f_pc/f_pc_profile.h"
#include "f_pc/f_pc_stdcreate_req.h"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

// ---- The loader: its calls, its queue, no threads --------------------------
namespace dusk::pica::models {
namespace {
struct Loader {
    std::array<Row, 64> rows{}; // A model's number is its source's length.
    Queue queue;
    std::uint32_t milliseconds{1};
    struct { unsigned read; } counts{};
    Loader() { queue.rows = rows.data(); }
    void enter(const void* a) { queue.enter(a); }
    void hold(const void* a, const SourceIdentity& s, bool cutscene) { queue.hold(a, s.bytes, 1000, cutscene); }
    void holdToo(const SourceIdentity& base, const SourceIdentity& made) { queue.holdToo(base.bytes, made.bytes, 1000); }
    void release(const void* a) { queue.release(a); }
    bool arrived(const void* a) { return queue.arrived(a, milliseconds); }
    // The model comes into memory, or leaves it and is on its way back.
    void comes(unsigned n) { queue.coming(rows[n]); queue.came(rows[n], &rows[n]); }
    void again(unsigned n) { queue.out(rows[n], queue.clock); queue.coming(rows[n]); }
};
Loader* running;
}
#include "loader_calls.inc"
}
using dusk::pica::models::running;

// ---- The game's archives ---------------------------------------------------
namespace game {
struct J3DModelData; struct cXyz;
struct JKRHeap {
    void lock() {} void unlock() {}
    u32 getSize() const { return 0; } u32 getTotalFreeSize() const { return 0; } u32 getHeapSize() const { return 0; }
    void* getStartAddr() { return this; }
} heapOfAll;
using JKRSolidHeap = JKRHeap;
struct JKRArchive { std::string name; s32 countFile() const { return 0; } void unmount() {} };
struct mDoDvdThd_mountArchive_c {
    JKRArchive archive; bool ended{};
    static mDoDvdThd_mountArchive_c* create(char const* path, u8, JKRHeap*);
    int sync() const { return ended; }
    JKRArchive* getArchive() { return &archive; }
    JKRHeap* getHeap() { return nullptr; }
    void destroy() {}
};
std::deque<mDoDvdThd_mountArchive_c> commands; // Of the disc, in the order asked.
mDoDvdThd_mountArchive_c* mDoDvdThd_mountArchive_c::create(char const* path, u8, JKRHeap*) {
    const std::string whole = path;
    const auto name = whole.substr(whole.rfind('/') + 1);
    return &commands.emplace_back(mDoDvdThd_mountArchive_c{{name.substr(0, name.rfind('.'))}});
}
JKRSolidHeap* mDoExt_createSolidHeapToCurrent(u32, JKRHeap*, u32) { return &heapOfAll; }
JKRSolidHeap* mDoExt_createSolidHeapFromGameToCurrent(u32, u32) { return &heapOfAll; }
void mDoExt_restoreCurrentHeap() {}
u32 mDoExt_adjustSolidHeap(JKRSolidHeap*) { return 0; }
void mDoExt_destroySolidHeap(JKRSolidHeap*) {}
void report(const char*, ...) {}
int stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
#undef JUT_ASSERT
#define JUT_ASSERT(LINE, COND) assert(COND)
#undef JKRHEAP_NAMEF
#define JKRHEAP_NAMEF(...)
#undef JKRHEAP_NAME
#define JKRHEAP_NAME(...)
#undef OSPanic
#define OSPanic(...) std::abort()
#undef OSReport_Error
#define OSReport_Error report
#undef OS_REPORT
#define OS_REPORT report
#undef DCStoreRangeNoSync
#define DCStoreRangeNoSync(...)

std::map<std::string, std::vector<unsigned>> models; // In each archive.
#include "resource_classes.inc"
dRes_control_c control;
#include "resource_methods.inc"
// What the original does with the models of an archive, and nothing else of it.
int dRes_info_c::loadResource() {
    for (const auto n : models[mArchiveName]) dusk::pica::models::hold(this, {.bytes = n}, false);
    return 0;
}
void dRes_info_c::deleteArchiveRes() { dusk::pica::models::release(this); }

int dComIfG_setObjectRes(const char* name, u8, JKRHeap*) { return control.setRes(name, control.mObjectInfo, ARRAY_SIZEU(control.mObjectInfo), "/res/Object/", 0, nullptr); }
int dComIfG_syncObjectRes(const char* name) { return control.syncRes(name, control.mObjectInfo, ARRAY_SIZEU(control.mObjectInfo)); }
int dComIfG_syncAllObjectRes() { return control.syncAllRes(control.mObjectInfo, ARRAY_SIZEU(control.mObjectInfo)); }
int dComIfG_deleteObjectResMain(const char* name) { return control.deleteRes(name, control.mObjectInfo, ARRAY_SIZEU(control.mObjectInfo)); }
#include "phases.inc"
struct dStage_roomControl_c {
    static inline char bank[32][10];
    static char* getArcBank(int n) { return bank[n]; }
    static void setArcBank(int n, const char* name) { std::strncpy(bank[n], name, 9); }
    static bool resetArchiveBank(int);
};
#include "banks.inc"
}

// ---- The game's processes --------------------------------------------------
enum Proc : s16 { sol = 1, hand, rock, mote, tag, spark, procs };
struct Actor : base_process_class { request_of_phase_process_class phase[5]; };
std::function<int(Actor&)> creation[procs];
std::vector<s16> made; // In the order in which others can find them.
std::vector<void*> ended; // Processes made or deleted, to be freed.
int create(void* p) { auto& actor = *static_cast<Actor*>(static_cast<base_process_class*>(p)); return creation[actor.profname](actor); }
process_method_class methods{create, nullptr, nullptr, nullptr};
process_profile_definition profiles[procs];
process_profile_definition DUSK_CONST* fpcPf_Get(s16 n) { profiles[n] = {0, 0, 0, n, &methods, sizeof(Actor), 0, 0}; return &profiles[n]; }
DUSK_GAME_DATA int g_fpcNd_type = -1;
void* cMl::memalignB(int, u32 size) { return std::calloc(1, size); }
void cMl::free(void* p) { std::free(p); }
void sBs_ClearArea(void* p, u32 size) { std::memset(p, 0, size); }
int fpcLd_Use(s16) { return 1; }
int fpcLd_Load(s16) { return cPhs_COMPLEATE_e; }
void fpcLd_Free(s16) {}
void fpcLy_SetCurrentLayer(layer_class*) {}
void fpcLy_CancelQTo(process_method_tag_class*) {}
int fpcLy_ToCancelQ(layer_class*, process_method_tag_class*) { return 1; }
void fpcLy_CreatedMesg(layer_class*) {}
void fpcLy_CreatingMesg(layer_class*) {}
int fpcLy_IsCreatingMesg(layer_class*) { return 0; }
int fpcLyTg_Init(layer_management_tag_class*, unsigned, void*) { return 1; }
void fpcLnTg_Init(line_tag*, void*) {}
int fpcDtTg_Init(delete_tag_class*, void*) { return 1; }
int fpcPi_Init(process_priority_class*, void*, unsigned, u16, u16) { return 1; }
void fpcPause_Init(void*) {}
int fpcDt_Delete(void* p) { ended.push_back(p); return 1; }
int fpcEx_ToExecuteQ(base_process_class* p) { ended.push_back(p); made.push_back(p->profname); return 1; }
dNativeLogic::Census dNativeLogic::census;
namespace dusk::native { std::uint64_t gxProfileTick() { return 0; } }

struct Session {
    dusk::pica::models::Loader loader;
    explicit Session(std::map<std::string, std::vector<unsigned>> archives) {
        game::models = std::move(archives);
        running = &loader;
        made.clear();
        for (auto& c : creation) c = [](Actor&) { return int(cPhs_COMPLEATE_e); };
    }
    ~Session() {
        assert(!fpcCtRq_IsCreatingByID(last)); // Whatever was asked for ended.
        for (auto& info : game::control.mObjectInfo) if (info.getCount()) { info.~dRes_info_c(); info.mCount = 0; }
        game::commands.clear();
        for (auto* p : ended) std::free(p);
        ended.clear();
        running = nullptr;
    }
    fpc_ProcID last{};
    // It asks for its archives one after another, each in a step that found the one before.
    void wants(Proc p, std::vector<std::string> archives, std::function<void()> then = {}) {
        creation[p] = [=](Actor& actor) {
            for (std::size_t n = 0; n < archives.size(); ++n)
                if (const int step = game::dComIfG_resLoad(&actor.phase[n], archives[n].c_str()); step != cPhs_COMPLEATE_e) return step;
            if (then) then();
            return int(cPhs_COMPLEATE_e);
        };
    }
    void ask(Proc p) { last = fpcSCtRq_Request(nullptr, p, nullptr, nullptr, nullptr); }
    void ticks(unsigned count = 1) { while (count--) fpcCtRq_Handler(); }
    void disc() { for (auto& c : game::commands) c.ended = true; }
};
bool isMade(Proc p) { return std::find(made.begin(), made.end(), p) != made.end(); }

// Zant's Hand looks for the Sol when it is made, and is dead for good without
// it (daE_ZH_c::create). Its model is still here from the room before, the
// Sol's, whose archive the stage asked for first, is on its way.
void theHand() {
    Session s({{"ball1", {1}}, {"E_ZH", {2}}, {"L_tag", {}}});
    s.loader.comes(2);
    bool found = false;
    s.wants(sol, {"ball1"});
    s.wants(hand, {"E_ZH"}, [&] { found = isMade(sol); });
    s.wants(tag, {"L_tag"}, [&] { assert(isMade(sol)); }); // Nor may one without models be made first.
    s.ask(sol); s.ask(hand); s.ask(tag);
    s.ticks(2);
    s.disc();
    s.ticks(3);
    assert(made.empty());
    s.loader.comes(1);
    s.ticks();
    assert((made == std::vector<s16>{sol, hand, tag}) && found);
}

// The goron rock asks for its archives in one step and goes by the answer for
// the last (daObjGraRock_c::create). They are all in memory, the last since the
// room before.
void theRock() {
    Session s({{"M_VBom", {1}}, {"grA_Rock", {2}}, {"grA_RockD", {}}});
    for (const char* name : {"grA_RockD", "M_VBom", "grA_Rock"}) { assert(game::dComIfG_setObjectRes(name, 0, nullptr)); s.disc(); }
    assert(!game::dComIfG_syncObjectRes("grA_RockD"));
    creation[rock] = [](Actor& actor) {
        int step = cPhs_ERROR_e, n = 0;
        for (const char* name : {"M_VBom", "grA_Rock", "grA_RockD"}) step = game::dComIfG_resLoad(&actor.phase[n++], name);
        if (step == cPhs_COMPLEATE_e) for (const auto model : {1, 2}) assert(running->rows[model].place == dusk::pica::models::Place::here);
        return step;
    };
    s.ask(rock);
    s.ticks(3);
    s.loader.comes(2);
    s.ticks(2);
    assert(made.empty());
    s.loader.comes(1);
    s.ticks();
    assert(isMade(rock));
}

// The logo scene waits for all archives together, and nobody asks for "Always"
// by its name before an item falls. Its model has left by then and is on its
// way back: the archive is where it was, and the item is made at once.
void always() {
    Session s({{"Always", {1}}, {"Alink", {2}}});
    assert(game::dComIfG_setObjectRes("Always", 0, nullptr) && game::dComIfG_setObjectRes("Alink", 0, nullptr));
    s.disc();
    s.loader.comes(1);
    assert(game::dComIfG_syncAllObjectRes());
    s.loader.comes(2);
    assert(!game::dComIfG_syncAllObjectRes());
    s.loader.again(1);
    s.wants(mote, {"Always"});
    s.ask(mote);
    s.ticks();
    assert(isMade(mote));
}

// fopAcM_fastCreate has a single step: who waits in it is given up. The model
// of its archive may still come, the archive itself may not.
void inOneStep() {
    Session s({{"Boom", {1}}, {"far", {}}});
    const auto fast = [](Proc p) { return fpcFCtRq_Request(nullptr, p, nullptr, nullptr, nullptr) != nullptr; };
    s.wants(mote, {"Boom"}); s.wants(spark, {"Boom"}); s.wants(tag, {"far"});
    s.ask(mote);
    s.ticks();
    s.disc();
    s.ticks(2);
    assert(made.empty() && !fast(tag) && fast(spark));
    s.ticks();
    assert((made == std::vector<s16>{spark})); // Who can wait still does.
    s.loader.comes(1);
    s.ticks();
    assert((made == std::vector<s16>{spark, mote}));
}

// A door deletes the archives of the rooms behind it: it waits for the disc and
// not for their models. Nobody waits for those either from then on.
void theDoor() {
    Session s({{"B_one", {1}}, {"B_two", {2}}, {"next", {}}});
    using Rooms = game::dStage_roomControl_c;
    for (const char* name : {"B_one", "B_two"}) { assert(game::dComIfG_setObjectRes(name, 0, nullptr)); Rooms::setArcBank(name[2] == 't', name); }
    assert(!Rooms::resetArchiveBank(0) && *Rooms::getArcBank(0));
    s.disc();
    assert(game::dComIfG_syncObjectRes("B_one") == 1 && game::dComIfG_syncObjectRes("B_two") == 1);
    s.wants(tag, {"next"});
    s.ask(tag);
    s.ticks();
    s.disc();
    s.ticks();
    assert(made.empty());
    assert(Rooms::resetArchiveBank(0) && !*Rooms::getArcBank(0) && !*Rooms::getArcBank(1));
    assert(game::dComIfG_syncObjectRes("B_one") < 0 && !running->rows[1].archives && !running->rows[2].archives);
    s.ticks();
    assert(isMade(tag));
}

// Archives that came inside another one (dRes_control_c::setObjectRes), the
// second without a model.
void thePack() {
    Session s({{"inner", {1}}, {"bare", {}}, {"later", {}}});
    game::JKRArchive packed[]{{"inner"}, {"bare"}};
    auto& infos = game::control.mObjectInfo;
    for (auto& archive : packed) {
        assert(game::control.setRes(archive.name.c_str(), infos, ARRAY_SIZEU(infos), "", 0, nullptr));
        assert(!game::control.getResInfo(archive.name.c_str(), infos, ARRAY_SIZEU(infos))->setRes(&archive, nullptr));
    }
    s.wants(mote, {"inner"}); s.wants(spark, {"bare"}); s.wants(tag, {"later"});
    s.ask(tag); s.ask(spark);
    s.ticks();
    assert(made.empty());
    s.disc();
    s.ask(mote);
    s.ticks(2);
    assert(made.empty());
    s.loader.comes(1);
    s.ticks();
    assert(isMade(mote) && isMade(spark) && isMade(tag));
}

// A model that never comes holds the actors up for two seconds, once for all of
// them, and one whose read fails only until that is known.
void neverComes() {
    Session s({{"stuck", {1}}, {"b", {}}, {"c", {}}, {"bad", {2}}, {"d", {3}}});
    s.wants(sol, {"stuck"}); s.wants(hand, {"b"}); s.wants(tag, {"c"}); s.wants(mote, {"bad"}); s.wants(spark, {"d"});
    for (const auto p : {sol, hand, tag}) s.ask(p);
    s.ticks();
    s.disc();
    s.ticks();
    s.loader.milliseconds += 1999;
    s.ticks(5);
    assert(made.empty());
    s.loader.milliseconds += 1;
    s.ticks();
    assert((made == std::vector<s16>{sol, hand, tag}));
    s.ask(mote); s.ask(spark);
    s.ticks();
    s.disc();
    s.loader.comes(3);
    s.ticks();
    assert(made.size() == 3);
    auto& bad = s.loader.rows[2];
    s.loader.queue.coming(bad); s.loader.queue.failed(bad);
    s.loader.queue.coming(bad); // And is read again.
    s.ticks();
    assert((made == std::vector<s16>{sol, hand, tag, mote, spark}));
}

int main() {
    theHand(); theRock(); always(); inOneStep(); theDoor(); thePack(); neverComes();
    std::puts("PASS archive order");
}
