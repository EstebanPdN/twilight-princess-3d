#if defined(DUSK_RANDO)
#include "helpers/rando.h"
#include "helpers/rando_checks.h"
#include "bootstrap.hpp"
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
    if (!selected()) return;
    auto& context = randomizer_GetContext();
    // Each boot has one immutable seed. Keep its maps across file changes; the
    // official state and live item tables, unlike the seed, belong to a file.
    if (context.mHash.empty()) {
        loadRandomizerSeed(context);
        if (!initMessages()) native::fatal("Randomizer: invalid messages or flows");
    }
    dusk::mods::item_give_queue_clear();
    g_randomizerState = {};
    if (!playing) randomizer::item::apply_item_data_tables();
    playing = true;
    OSReport("Randomizer: %s, %u named checks, %u entrances\n", context.mHash.c_str(),
             unsigned(context.mItemLocations.size()), unsigned(context.mEntranceOverrides.size()));
}

void newFile() {
    if (!selected()) return;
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

bool randomizer_IsActive() {
    return dusk::rando::active() && (randomizer_GetContext().mCreatingSave || !playerIsOnTitleScreen());
}
#endif
