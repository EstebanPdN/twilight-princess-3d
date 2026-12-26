#if defined(DUSK_RANDO)
#include "helpers/rando.h"
#include "helpers/rando_checks.h"
#include "bootstrap.hpp"
#include "companion_model.hpp"
#include "rando_logic.hpp"
#include <algorithm>
#include <bit>
#include <cstdlib>
#include <cstring>
#include <mods/items.h>
#include "randomizer_context.hpp"
#include "crc32.hpp"
#include "flags.h"
#include "item.hpp"
#include "item_ids.h"
#include "stages.h"
#include "tools.h"
#include "verify_item_functions.h"
#include "d/actor/d_a_alink.h"
#include "d/d_com_inf_game.h"
#include "d/d_item.h"
#include "d/d_meter2.h"
#include "d/d_meter2_draw.h"
#include "d/d_meter2_info.h"
#include "d/d_msg_class.h"
#include "m_Do/m_Do_audio.h"

namespace {
using Portal = RandomizerContext::EntranceOverride;
constexpr const char* stageNames[] = {
#include "stage_names.inc"
};
static_assert(std::size(stageNames) == std::size(allStages));
struct Route {
    Portal original, destination;
    bool visited = false;
};
std::vector<Route> routes;
int pending = -1;
int arrivalPoint;

void pendingEntrance(const Portal& from, const Portal& to, int point) {
    pending = -1;
    for (size_t i = 0; i < routes.size(); ++i) {
        if (routes[i].original == from && routes[i].destination == to) {
            pending = int(i);
            arrivalPoint = point;
            break;
        }
    }
}

void readEntrances(dusk::companion::Tracker& t) {
    constexpr int perPage = t.rows / 2;
    t.total = int(routes.size());
    t.done = std::count_if(routes.begin(), routes.end(), [](const Route& r) { return r.visited; });
    t.pages = std::max(1, (t.total + perPage - 1) / perPage);
    t.page = std::clamp(t.page, 0, t.pages - 1);
    for (int i = 0; i < t.rows; ++i) {
        auto& line = t.lines[i];
        line[0] = 0;
        const int index = t.page * perPage + i / 2;
        if (index >= t.total) continue;
        const auto& route = routes[index];
        if (i % 2 && !route.visited) {
            std::snprintf(line, sizeof(line), "    Not visited");
            continue;
        }
        const auto& portal = i % 2 ? route.destination : route.original;
        std::snprintf(line, sizeof(line), "%s%s   R%d  P%d  L%d", i % 2 ? " -> " : "",
                      stageNames[portal.stageId], portal.roomNo, portal.pointNo, portal.mapLayer);
    }
}
}

#include "context.inc"
void loadRandomizerSeed(RandomizerContext&);

namespace randomizer::session {
#include "session.inc"
}

namespace dusk::rando {
namespace {
bool playing;
}

bool active() { return playing; }
const char* seedName() { return randomizer_GetContext().mHash.c_str(); }

void loadFile() {
    auto& context = randomizer_GetContext();
    // Each boot has one immutable seed. Keep its maps across file changes; the
    // official state and live item tables, unlike the seed, belong to a file.
    if (context.mHash.empty()) {
        loadRandomizerSeed(context);
        if (!initMessages()) native::fatal("Randomizer: invalid messages or flows");
    }
    if (!playing) {
        routes.clear();
        routes.reserve(context.mEntranceOverrides.size());
        for (const auto& [from, to] : context.mEntranceOverrides)
            routes.push_back({from, to});
        std::sort(routes.begin(), routes.end(), [](const Route& a, const Route& b) {
            return std::memcmp(&a.original, &b.original, sizeof(Portal)) < 0;
        });
        pending = -1;
    }
    dusk::mods::item_give_queue_clear();
    g_randomizerState = {};
    if (!playing) randomizer::item::apply_item_data_tables();
    playing = true;
    OSReport("Randomizer: %s, %u named checks, %u entrances\n", context.mHash.c_str(),
             unsigned(context.mItemLocations.size()), unsigned(context.mEntranceOverrides.size()));
}

void newFile() {
    loadFile();
    setAncientDocumentNum(0);
    randomizer::session::setupRandomizerFile();
}

void leaveFile() {
    if (!playing) return;
    playing = false;
    dusk::mods::item_give_queue_clear();
    randomizer::item::restore_item_data_tables();
    g_randomizerState._delete();
}

void tick() {
    if (!playing) return;
    if (pending >= 0) {
        auto& route = routes[pending];
        const auto& to = route.destination;
        if (dComIfGp_getStartStageRoomNo() == to.roomNo && dComIfGp_getStartStagePoint() == arrivalPoint &&
            !std::strcmp(dComIfGp_getStartStageName(), allStages[to.stageId])) {
            route.visited = true;
            pending = -1;
        }
    }
    if (!g_randomizerState.mInitialized) g_randomizerState._create();
    g_randomizerState.execute();
}

u8 resolve(const char* name, u8 vanilla, bool* wasResolved) {
    using namespace randomizer::session;
    const ItemCheckInfo info{name, nullptr, vanilla, vanilla, vanilla, false};
    ItemCheckResolution result{vanilla, 0xff, false};
    const bool matched = playing && name && resolve_check(&info, &result);
    if (wasResolved) *wasResolved = matched;
    return matched ? result.item : vanilla;
}

u8 display(const char* name, u8 resolved) {
    return playing && name && resolved == dItemNo_Randomizer_FOOLISH_ITEM_e
        ? randomizer_getRandomFoolishItemModelID(name) : resolved;
}

void received(const char* name) {
    if (!playing || !name) return;
    const randomizer::session::ItemGiveInfo info{name};
    randomizer::session::observe_give(&info);
}
}

namespace dusk::companion {
static void inventoryCounts(rando::logic::Inventory& counts) {
#include "inventory.inc"
    if (haveItem(dItemNo_Randomizer_LAKE_HYLIA_PORTAL_e)) ++counts[dItemNo_Randomizer_LAKE_HYLIA_PORTAL_e];
    counts[rando::logic::hearts] = dComIfGs_getMaxLife() / 5;
    for (int bug = dItemNo_Randomizer_M_BEETLE_e; bug <= dItemNo_Randomizer_F_MAYFLY_e; ++bug)
        counts[rando::logic::bugs] += counts[bug];
}

void readTracker(Tracker& t) {
    t.race = dusk::rando::race();
    if (t.view == Tracker::hints || t.view == Tracker::spoilers) return readGuide(t);
    if (t.view == Tracker::entrances) return readEntrances(t);
    enum class Kind : u8 { chest, switchBit, item, event, gear };
    struct Check { const char* name; Kind kind; u8 stage; u16 flag; };
    static constexpr Check checks[] = {
#include "tracker.inc"
    };
    static constexpr Check equipment[] = {
        {"Wooden Sword", Kind::gear, 0, dItemNo_WOOD_STICK_e},
        {"Ordon Sword", Kind::gear, 0, dItemNo_SWORD_e},
        {"Master Sword", Kind::gear, 0, dItemNo_MASTER_SWORD_e},
        {"Light Sword", Kind::gear, 0, dItemNo_LIGHT_SWORD_e},
        {"Ordon Shield", Kind::gear, 0, dItemNo_SHIELD_e},
        {"Wooden Shield", Kind::gear, 0, dItemNo_WOOD_SHIELD_e},
        {"Hylian Shield", Kind::gear, 0, dItemNo_HYLIA_SHIELD_e},
        {"Zora Armor", Kind::gear, 0, dItemNo_WEAR_ZORA_e},
        {"Magic Armor", Kind::gear, 0, dItemNo_ARMOR_e},
        {"Lantern", Kind::gear, 0, dItemNo_KANTERA_e},
        {"Slingshot", Kind::gear, 0, dItemNo_PACHINKO_e},
        {"Fishing Rod", Kind::gear, 0, dItemNo_FISHING_ROD_1_e},
        {"Gale Boomerang", Kind::gear, 0, dItemNo_BOOMERANG_e},
        {"Iron Boots", Kind::gear, 0, dItemNo_HVY_BOOTS_e},
        {"Hero's Bow", Kind::gear, 0, dItemNo_BOW_e},
        {"Hawkeye", Kind::gear, 0, dItemNo_HAWK_EYE_e},
        {"Bomb Bag", Kind::gear, 0, dItemNo_BOMB_BAG_LV1_e},
        {"Giant Bomb Bag", Kind::gear, 0, dItemNo_BOMB_BAG_LV2_e},
        {"Clawshot", Kind::gear, 0, dItemNo_HOOKSHOT_e},
        {"Double Clawshots", Kind::gear, 0, dItemNo_W_HOOKSHOT_e},
        {"Spinner", Kind::gear, 0, dItemNo_SPINNER_e},
        {"Ball and Chain", Kind::gear, 0, dItemNo_IRONBALL_e},
        {"Dominion Rod", Kind::gear, 0, dItemNo_COPY_ROD_e},
        {"Coral Earring", Kind::gear, 0, dItemNo_ZORAS_JEWEL_e},
    };
    const auto obtained = [](const Check& c) -> bool {
        if (c.kind == Kind::gear) return dComIfGs_isItemFirstBit(c.flag);
        if (c.kind == Kind::event) return tracker_isEventBit(c.flag);
        const int save = getStageSaveId(c.stage);
        if (save < 0 || save == 0xff) return false;
        if (c.kind == Kind::chest) return dComIfGs_isStageTbox(save, c.flag);
        if (c.kind == Kind::switchBit) return tracker_isStageSwitch(save, c.flag);
        return tracker_isStageItem(save, c.flag);
    };
    if (t.view == Tracker::overview) {
        // Match dSv_info_c's quest log clock. getTotalTime already includes
        // the active interval after a save; adding it again would double it.
        const auto elapsed = OSGetTime() - dComIfGs_getSaveStartTime();
        const auto ticks = dComIfGs_getSaveTotalTime() + std::max<OSTime>(0, elapsed);
        t.seconds = static_cast<unsigned>(ticks / OS_TIMER_CLOCK);
        t.dungeons = numCompletedDungeons();
        t.total = std::size(checks);
        t.done = std::count_if(std::begin(checks), std::end(checks), obtained);
        t.equipmentCount = std::size(equipment);
        t.acquired = std::count_if(std::begin(equipment), std::end(equipment), obtained);
        return;
    }
    // One world per boot. Re-evaluate the graph only when its inputs change;
    // completion flags below always come from the active quest.
    static bool accessible[std::size(checks)];
    static rando::logic::Inventory previous{};
    static bool evaluated = false, available = false;
    const bool filter = t.view == Tracker::reachable;
    if (filter) {
        rando::logic::Inventory have{};
        inventoryCounts(have);
        if (!evaluated || have != previous) {
            available = !t.race && rando::logic::evaluate(rando::logic::rules, have, accessible);
            previous = have;
            evaluated = true;
        }
        t.hasLogic = available;
    }
    const bool gear = t.view == Tracker::gear;
    const Check* list = gear ? equipment : checks;
    t.total = gear ? std::size(equipment) : std::size(checks);
    // Rebuild from the current file, never a log of grants or a spoiler list.
    const Check* visible[std::size(checks)];
    int count = 0;
    t.done = 0;
    for (int i = 0; i < t.total; ++i) {
        const bool done = obtained(list[i]);
        t.done += done;
        if (filter ? t.hasLogic && !done && accessible[i] :
            (done ? t.view != Tracker::remaining : t.view != Tracker::collected))
            visible[count++] = &list[i];
    }
    if (filter) t.done = count;
    t.pages = std::max(1, (count + Tracker::rows - 1) / Tracker::rows);
    t.page = std::clamp(t.page, 0, t.pages - 1);
    for (int i = 0; i < Tracker::rows; ++i) {
        const int index = t.page * Tracker::rows + i;
        t.names[i] = index < count ? visible[index]->name : nullptr;
        t.complete[i] = index < count && obtained(*visible[index]);
    }
}
}

bool randomizer_IsActive() {
    return dusk::rando::active() && (randomizer_GetContext().mCreatingSave || !playerIsOnTitleScreen());
}
#endif
