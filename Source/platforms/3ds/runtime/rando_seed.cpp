#if defined(DUSK_RANDO)
#include <bit>
#include <cstring>
#include "bootstrap.hpp"
#include "randomizer_context.hpp"
#include "tools.h"

namespace {
// Generated only from the selected, version-checked seed by Tools/3ds/rando/seed.py.
constexpr u8 data[] = {
#include "seed.inc"
};
using Context = RandomizerContext;
static_assert(Context::FORMAT_VERSION == 3 && std::endian::native == std::endian::little);

struct Reader {
    size_t offset = 0;
    const u8* take(size_t n) {
        if (n > sizeof(data) - offset) dusk::native::fatal("Truncated randomizer data");
        offset += n;
        return data + offset - n;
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
        map.reserve(n);
        for (unsigned i = 0; i < n; ++i) {
            const auto key = get<typename Map::key_type>();
            map.emplace(key, get<typename Map::mapped_type>());
        }
    }
    Context::ActorData actor() {
        const auto n = count();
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
    c.mStartHour = r.byte();
    c.mMapBits = r.byte();
    r.pairs(c.mSettings);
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
    c.mFlowNodes.resize(r.count());
    for (auto& node : c.mFlowNodes) {
        node.type = static_cast<Context::FlowNodeType>(r.byte());
        node.group = r.byte();
        node.parameters = r.get<u32>();
        auto target = r.reference();
        node.patchIndex = target.nativeId;
        node.name = std::move(target.name);
        node.operation = r.text();
        node.message = r.reference();
        node.next = r.reference();
        for (int n = r.count(); n; --n) node.results.push_back(r.reference());
    }
    c.mCustomMessages.resize(r.count());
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
    for (int n = r.count(); n; --n) {
        const int key = r.byte();
        c.mReturnToPlaceOverrides.emplace(key, r.get<Context::EntranceOverride>());
    }
    if (r.offset != sizeof(data)) dusk::native::fatal("Unexpected randomizer data");
}
#endif
