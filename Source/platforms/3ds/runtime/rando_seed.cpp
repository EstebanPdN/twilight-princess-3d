#if defined(DUSK_RANDO)
#include <bit>
#include <span>
#include <cstring>
#include "bootstrap.hpp"
#include "randomizer_context.hpp"
#include "tools.h"

#if defined(DUSK_RANDO_ON_DEVICE)
#include "helpers/rando.h"
#include "rando_storage.hpp"

namespace {
dusk::rando::storage::Bytes seedBytes;
bool randomizerMode;
constexpr char modePath[] = "sdmc:/3ds/zeldatp/randomizer/mode.txt";

void writeMode(const char* value) {
    auto* f = std::fopen(modePath, "wb");
    if (!f) return;
    std::fputs(value, f);
    std::fputs("\n", f);
    std::fclose(f);
}
void clearSelection() {
    dusk::rando::leaveFile();
    randomizer_GetContext() = RandomizerContext{};
    seedBytes.clear();
}
}
bool dusk::rando::loadSelection() {
    return selectRun(storage::selected().c_str());
}
bool dusk::rando::selectRun(const char* selectedId) {
    const std::string id = selectedId ? selectedId : "";
    if (!storage::validId(id)) return false;
    storage::Bytes bytes;
    if (!storage::load(id, bytes) || bytes.size() < 2) return false;
    clearSelection();
    seedBytes = std::move(bytes);
    selectCard(id.c_str());
    randomizerMode = true;
    writeMode(id.c_str());
    return true;
}
bool dusk::rando::reloadSelection() {
    return selectRun(storage::selected().c_str());
}
void dusk::rando::useVanilla() {
    clearSelection();
    randomizerMode = false;
    selectCard(nullptr);
    writeMode("vanilla");
}
bool dusk::rando::restoreMode() {
    char mode[24]{};
    auto* f = std::fopen(modePath, "rb");
    if (f) {
        const auto n = std::fread(mode, 1, sizeof(mode) - 1, f);
        std::fclose(f);
        mode[n] = 0;
        if (std::strncmp(mode, "vanilla", 7) == 0) {
            useVanilla();
            return true;
        }
    }
    if (reloadSelection()) return true;
    useVanilla();
    return true;
}
bool dusk::rando::selected() {
    return randomizerMode;
}
#else
namespace {
constexpr u8 seedBytes[] = {
#include "seed.inc"
};
}
bool dusk::rando::selected() { return true; }
#endif

namespace {
using Context = RandomizerContext;
static_assert(Context::FORMAT_VERSION == 3 && std::endian::native == std::endian::little);

struct Reader {
    std::span<const u8> remaining{seedBytes};
    const u8* take(size_t n) {
        if (n > remaining.size()) dusk::native::fatal("Truncated randomizer data");
        const u8* first = remaining.data();
        remaining = remaining.subspan(n);
        return first;
    }
    template <class T> T get() {
        T value;
        std::memcpy(&value, take(sizeof(T)), sizeof(T));
        return value;
    }
    u8 byte() { return get<u8>(); }
    u16 count() { return get<u16>(); }
    std::string text() {
        const auto n = count();
        return {reinterpret_cast<const char*>(take(n)), n};
    }
    template <class Map> void pairs(Map& map) {
        const auto n = count();
        if (n > remaining.size() / (sizeof(typename Map::key_type) + sizeof(typename Map::mapped_type)))
            dusk::native::fatal("Invalid randomizer table size");
        map.reserve(n);
        for (unsigned i = 0; i < n; ++i) {
            const auto key = get<typename Map::key_type>();
            map.emplace(key, get<typename Map::mapped_type>());
        }
    }
    Context::ActorData actor() {
        const auto n = count();
        if (n != Context::ACTR_CRC_SIZE && n != Context::TGSC_CRC_SIZE && n != Context::OBJ_DELETE_SIZE)
            dusk::native::fatal("Invalid randomizer actor size");
        const auto* first = take(n);
        return {{first, first + n}, text()};
    }
    Context::FlowReference reference() {
        if (byte()) return {count(), {}};
        return {std::nullopt, text()};
    }
};
}

void loadRandomizerSeed(RandomizerContext& c) {
    Reader r;
    c.mHash = r.text();
    if (c.mHash.empty() || c.mHash.size() > 63 || c.mHash.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ") != std::string::npos)
        dusk::native::fatal("Invalid randomizer seed name");
    c.mStartHour = r.byte();
    c.mMapBits = r.byte();
    r.pairs(c.mSettings);
    if (c.mSettings.size() != 18 || c.mStartHour > 24)
        dusk::native::fatal("Invalid randomizer settings");
    for (int n = r.count(); n; --n) c.mStartEventFlags.push_back(r.count());
    for (int n = r.count(); n; --n) {
        auto& flags = c.mStartRegionFlags[r.byte()];
        for (int i = r.count(); i; --i) flags.push_back(r.byte());
    }
    for (int n = r.count(); n; --n) c.mStartingInventory.push_back(r.byte());
    r.pairs(c.mTreasureChestOverrides);
    r.pairs(c.mPoeOverrides);
    r.pairs(c.mFreestandingItemOverrides);
    r.pairs(c.mBugRewardOverrides);
    r.pairs(c.mSkyCharacterOverrides);
    r.pairs(c.mGoldenWolfOverrides);
    r.pairs(c.mShopOverrides);
    r.pairs(c.mTwilitInsectOverrides);
    for (int n = r.count(); n; --n) {
        auto& loc = c.mItemLocations[nameLookupOverride(r.text())];
        loc = {r.byte(), r.byte(), r.count()};
    }
    for (int n = r.count(); n; --n) {
        auto& patches = c.mObjectPatches[r.get<u32>()];
        for (int i = r.count(); i; --i) {
            const auto crc = r.get<u32>();
            patches.emplace(crc, r.actor());
        }
    }
    for (int n = r.count(); n; --n) {
        auto& additions = c.mObjectAdditions[r.get<u32>()];
        for (int i = r.count(); i; --i) additions.push_back(r.actor());
    }
    const auto nodes = r.count();
    if (nodes > r.remaining.size() / 19) dusk::native::fatal("Invalid flow count");
    c.mFlowNodes.resize(nodes);
    for (auto& node : c.mFlowNodes) {
        node.type = static_cast<Context::FlowNodeType>(r.byte());
        node.group = r.byte();
        if (node.type > Context::FlowNodeType::EVENT) dusk::native::fatal("Invalid flow type");
        node.parameters = r.get<u32>();
        auto target = r.reference();
        node.patchIndex = target.nativeId;
        node.name = std::move(target.name);
        node.operation = r.text();
        node.message = r.reference();
        node.next = r.reference();
        for (int n = r.count(); n; --n) node.results.push_back(r.reference());
    }
    const auto messages = r.count();
    if (messages > r.remaining.size() / 18) dusk::native::fatal("Invalid message count");
    c.mCustomMessages.resize(messages);
    for (auto& message : c.mCustomMessages) {
        message.group = r.byte();
        message.name = r.text();
        message.style = {r.count(), r.byte(), r.byte(), r.byte(), r.byte(), r.byte(),
                         r.byte(), r.byte(), r.byte(), r.byte(), r.count()};
        for (int n = r.count(); n; --n) {
            const int language = r.byte();
            message.text.emplace(language, r.text());
        }
    }
    for (int n = r.count(); n; --n) {
        auto& texts = c.mTextOverrides[r.byte()];
        for (int i = r.count(); i; --i) {
            const auto key = r.get<u32>();
            texts.emplace(key, r.text());
        }
    }
    r.pairs(c.mEntranceOverrides);
    for (const auto& [from, to] : c.mEntranceOverrides)
        if (from.stageId >= 78 || to.stageId >= 78) dusk::native::fatal("Invalid entrance stage");
    for (int n = r.count(); n; --n) {
        const int key = r.byte();
        const auto to = r.get<Context::EntranceOverride>();
        if (key >= 78 || to.stageId >= 78) dusk::native::fatal("Invalid return stage");
        c.mReturnToPlaceOverrides.emplace(key, to);
    }
    if (!r.remaining.empty()) dusk::native::fatal("Unexpected randomizer data");
#if defined(DUSK_RANDO_ON_DEVICE)
    dusk::rando::storage::Bytes{}.swap(seedBytes);
#endif
}
#endif
