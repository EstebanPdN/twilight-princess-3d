// The events of a door that waits (d_a_door_shutter.cpp makeEventId): the ids it found last, kept while
// nothing they come from changes (logic.txt doorevents), against the original's, for which the door
// asks for each name on every tick. The game's own manager of events (d_event_manager.cpp), with lists
// that come and go as rooms, scenes, demos and archives do; doors of every kind, in rooms whose list is
// there or not, with an archive of their own or none, that change room, kind and Link's form at any
// time, and whose ids an ordered event writes over. Every door must have the original's ids.
//   repeated_work_doors_test RUNS
#include "repeated_work.hpp"
#include <memory>
#include "d/dolzel_rel.h"
#include "d/actor/d_a_door_shutter.h"
#include "d/actor/d_a_player.h"
#include "d/d_com_inf_game.h"
#include "d/d_event_manager.h"
#include "d/d_native_logic.h"

namespace dNativeLogic {
Census census;
Config l_config;
const Config& config() { return l_config; }
}  // namespace dNativeLogic

namespace {
constexpr int kLists = 40, kRooms = 8;
alignas(16) u8 l_manager[sizeof(dEvent_manager_c)], l_player[sizeof(daPy_py_c)];
dEvent_manager_c& events() { return *reinterpret_cast<dEvent_manager_c*>(l_manager); }
daPy_py_c& link() { return *reinterpret_cast<daPy_py_c*>(l_player); }
std::vector<char> l_files[kLists];  // event_list.dat of each archive; empty: it has none
int l_stay, l_stage;
bool l_noLink;
char l_archives[kLists][8];
unsigned long long l_searches;

// The archives by number: rooms 0 to 7, stages 8 to 15, the game's own 16, demos 17 to 24, actors 25 on.
void* listOf(int archive) { return archive < 0 || l_files[archive].empty() ? NULL : l_files[archive].data(); }
int numberOf(const char* archive) { return archive[0] == 'E' ? 16 : std::atoi(archive + 1); }
}  // namespace

dEvent_manager_c& dComIfGp_getEventManager() { return events(); }
daPy_py_c* dComIfGp_getLinkPlayer() { return l_noLink ? NULL : &link(); }
int dComIfGp_roomControl_getStayNo() { return l_stay; }
char* dComIfG_getRoomArcName(int room) { return l_archives[room]; }
void* dComIfG_getStageRes(const char*) { return listOf(l_stage); }
void* dComIfG_getStageRes(const char* archive, const char*) { return listOf(numberOf(archive)); }
void* dComIfG_getObjectRes(const char* archive, const char*) { return l_searches++, listOf(numberOf(archive)); }
dStage_MapEvent_dt_c* dEvt_control_c::searchMapEventData(u8, s32) { return NULL; }
char dStage_roomControl_c::mDemoArcName[10];
void dEvent_exception_c::init() {}
void dEvDtFlag_c::init() {}

#include "cut_lists.inc"
#include "cut_door.inc"
struct Original : daDoor20_c {
    void makeEventId();
};
#pragma push_macro("DUSK_TARGET_3DS")
#undef DUSK_TARGET_3DS
#include "cut_original.inc"
#pragma pop_macro("DUSK_TARGET_3DS")

namespace {
const char* const kNames[] = {
    "DEFAULT_STOP_OPEN", "DEFAULT_SHUTTER_DOOR_10", "DEFAULT_SHUTTER_DOOR_F_STOP", "WOLF_SHUTTER_DOOR_10", "WOLF_SHUTTER_DOOR_F_STOP",
    "DEFAULT_SHUTTER_DOOR_14", "DEFAULT_SHUTTER_DOOR_F_STOP_14", "WOLF_SHUTTER_DOOR_14", "WOLF_SHUTTER_DOOR_F_STOP_14", "DEFAULT_SHUTTER_DOOR_18",
    "DEFAULT_SHUTTER_DOOR_F_STOP_18", "WOLF_SHUTTER_DOOR_18", "WOLF_SHUTTER_DOOR_F_STOP_18", "DEFAULT_KNOB_DOOR_F", "DEFAULT_KNOB_DOOR_B",
    "DEFAULT_KNOB_DOOR_F_STOP", "DEFAULT_KNOB_DOOR_B_STOP", "DEFAULT_KNOB_DOOR_NOTOPEN_F", "DEFAULT_KNOB_DOOR_NOTOPEN_B", "DEFAULT_KNOB_DOOR_TALK_NOTOPEN_F",
    "DEFAULT_SHUTTER_DOOR_20", "DEFAULT_SHUTTER_DOOR_F_STOP_20", "WOLF_SHUTTER_DOOR_20", "WOLF_SHUTTER_DOOR_F_STOP_20", "DEFAULT_SHUTTER_DOOR_22",
    "DEFAULT_SHUTTER_DOOR_F_STOP_22", "WOLF_SHUTTER_DOOR_22", "WOLF_SHUTTER_DOOR_F_STOP_22", "DEFAULT_START", "BOSS_WARP"};
struct {
    unsigned long long asks, kept, checks, found, changes;
} totals;

struct Door {  // a door of the game and one of the original's, with the same past
    alignas(16) u8 raw[2][sizeof(daDoor20_c)] = {};
    daDoor20_c& now() { return *reinterpret_cast<daDoor20_c*>(raw[0]); }
    Original& then() { return *reinterpret_cast<Original*>(raw[1]); }
    template <typename F>
    void both(F what) { what(now()), what(static_cast<daDoor20_c&>(then())); }
};

struct World {
    Random r;
    unsigned long long seed;
    std::vector<std::unique_ptr<Door>> doors;
    explicit World(unsigned long long number) : r(number), seed(number) {
        // As a scene that starts: no list, no door, the count of changes anywhere.
        std::memset(l_manager, 0, sizeof(l_manager)), std::memset(l_player, 0, sizeof(l_player));
        dEvent_listChanges = r.below(3) ? 0 : u32(r.next());
        dNativeLogic::census = {}, l_noLink = false;
        for (int n = 0; n < kLists; n++) {
            std::snprintf(l_archives[n], sizeof(l_archives[n]), "%c%d", n == 16 ? 'E' : 'A', n), file(n);
        }
        l_stage = 8 + int(r.below(8)), l_stay = int(r.below(kRooms));
        if (r.below(4)) events().create();
    }
    void file(int number) {  // a list with some of the doors' events and others
        l_files[number].clear();
        if (number != 16 && r.below(3) == 0) return;
        const int count = int(r.below(number == 16 ? 40 : 12));
        l_files[number].resize(sizeof(event_binary_data_header) + unsigned(count) * sizeof(dEvDtEvent_c));
        auto& header = *reinterpret_cast<event_binary_data_header*>(l_files[number].data());
        header.eventTop = sizeof(event_binary_data_header), header.eventNum = count;
        for (int n = 0; n < count; n++) {
            auto& one = reinterpret_cast<dEvDtEvent_c*>(l_files[number].data() + sizeof(header))[n];
            std::snprintf(one.mName, sizeof(one.mName), "%s", kNames[r.below(ARRAY_SIZEU(kNames))]);
        }
    }
    int room() { return r.below(12) ? int(r.below(kRooms)) : -1; }
    void change() {
        totals.changes++;
        switch (r.below(8)) {
        case 0: case 1: events().roomInit(room()); break;
        case 2: case 3: events().roomFinish(int(r.below(kRooms))); break;
        case 4:
            std::snprintf(dStage_roomControl_c::mDemoArcName, sizeof(dStage_roomControl_c::mDemoArcName), r.below(4) ? "D%d" : "", 17 + int(r.below(8)));
            events().mDataLoaded = false, events().demoInit();
            break;
        case 5: events().setObjectArchive(r.below(3) ? l_archives[25 + r.below(kLists - 25)] : NULL); break;
        case 6: r.below(2) ? events().remove() : void(events().create()); break;
        case 7: l_stay = int(r.below(kRooms)); break;
        }
    }
    void enter() {
        doors.push_back(std::make_unique<Door>());
        const s8 room = s8(r.below(10) ? r.below(kRooms) : -1);
        const u8 kind = u8(r.below(8));
        DUSK_CONST char* archive = r.below(4) ? l_archives[25 + r.below(kLists - 25)] : NULL;
        doors.back()->both([&](daDoor20_c& door) {
            door.current.roomNo = room, door.field_0x691 = kind, door.eventInfo.setArchiveName(archive);
        });
    }
    void touch(Door& door) {  // what else a tick may do to a door
        const s16 id = s16(r.next());
        const u8 number = u8(r.next()), which = u8(r.below(19)), kind = u8(r.below(8));
        const s8 room = s8(r.below(kRooms));
        const unsigned what = r.below(8);
        door.both([&](daDoor20_c& one) {
            if (what < 4) one.field_0x692[which] = id, one.field_0x6b8[which] = number;  // orderStopEvent
            if (what == 4) one.current.roomNo = room;
            if (what == 5) one.field_0x691 = kind;
        });
    }
    void ask(Door& door) {
        door.now().makeEventId();
        door.then().makeEventId();
        for (int n = 0; n < 19; n++) {
            expect(door.now().field_0x692[n] == door.then().field_0x692[n], "a door's event", seed, door.now().field_0x692[n], door.then().field_0x692[n]);
            totals.found += door.then().field_0x692[n] != -1;
        }
        expect(std::memcmp(door.raw[0], door.raw[1], offsetof(daDoor20_c, mEventIds)) == 0, "the rest of a door", seed);
        totals.asks++;
    }
    void run() {
        dNativeLogic::l_config.doorEvents = seed % 5 ? dNativeLogic::On : seed % 10 ? dNativeLogic::Verify : dNativeLogic::Off;
        const bool calm = r.below(2);
        for (int tick = 0; tick < 40 && failures == 0; tick++) {
            if (doors.size() < 6 && r.below(4) == 0) enter();
            if (r.below(calm ? 12 : 3) == 0) change();
            if (r.below(calm ? 12 : 4) == 0) link().onNoResetFlg1(daPy_py_c::FLG1_IS_WOLF);
            if (r.below(calm ? 12 : 4) == 0) link().offNoResetFlg1(daPy_py_c::FLG1_IS_WOLF);
            l_noLink = r.below(30) == 0;
            for (auto& door : doors) {
                if (r.below(calm ? 12 : 4) == 0) touch(*door);
                ask(*door);
                if (!calm && r.below(8) == 0) change();
            }
        }
        const auto& c = dNativeLogic::census;
        expect(c.doorMismatches == 0, "the rule's own check", seed, c.doorMismatches);
        if (dNativeLogic::l_config.doorEvents == dNativeLogic::Off) expect(c.doorKept == 0 && c.doorChecks == 0, "a rule at work while it is off", seed, c.doorKept, c.doorChecks);
        totals.kept += c.doorKept, totals.checks += c.doorChecks;
    }
};

// Verify mode must see an id that is not the last one.
void eyes() {
    World world(5);
    dNativeLogic::l_config.doorEvents = dNativeLogic::Verify;
    world.enter();
    Door& door = *world.doors[0];
    door.now().makeEventId();
    for (int n = 0; n < 19; n++) {
        const auto sees = [&] {
            dNativeLogic::census = {};
            door.now().makeEventId();
            expect(dNativeLogic::census.doorChecks == 1, "a door checked", 0);
            return dNativeLogic::census.doorMismatches != 0;
        };
        expect(!sees(), "a mismatch where there is none", 0);
        door.now().mEventIds.id[n] ^= 1;
        expect(sees(), "another id unseen", 0, n);
    }
}
}  // namespace

int main(int argc, char** argv) {
    const unsigned long long runs = argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 200;
    eyes();
    for (unsigned long long seed = 1; seed <= runs * 20 && failures == 0; seed++) World(seed).run();
    std::printf("doors: %llu questions, %llu events found; %llu answered with the last ids and %llu checked; %llu changes of the lists of events\n",
                totals.asks, totals.found, totals.kept, totals.checks, totals.changes);
    expect(totals.kept > totals.asks / 3 && totals.checks > runs && totals.found > totals.asks && totals.changes > totals.asks / 20, "ticks of every kind", 0, (long long)totals.kept);
    return finish();
}
