#if defined(DUSK_RANDO)
#include <bit>
#include <span>
#include <cstring>
#include "bootstrap.hpp"
#include "companion_model.hpp"
#include "rando_logic.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include "randomizer_context.hpp"
#include "tools.h"

std::vector<dusk::rando::logic::Word> dusk::rando::logic::rules;

namespace {
using GuideLine = std::array<char, 48>;
std::vector<GuideLine> hints, spoilers;
}

#if defined(DUSK_RANDO_ON_DEVICE)
#include "helpers/rando.h"
#include "rando_storage.hpp"

namespace {
dusk::rando::storage::Bytes seedBytes;
bool protectedRun;
void loadGuide(const std::string& file, std::vector<GuideLine>& pages) {
    auto* f = std::fopen(file.c_str(), "rb");
    if (!f) return;
    GuideLine line{};
    while (pages.size() < 4096 && std::fgets(line.data(), line.size(), f)) {
        line[std::strcspn(line.data(), "\r\n")] = 0;
        if (line[0]) pages.push_back(line);
    }
    std::fclose(f);
}
}
bool dusk::rando::loadSelection() {
    const auto id = storage::selected();
    if (!storage::load(id, seedBytes) || seedBytes.size() < 2) return false;
    protectedRun = (seedBytes[1] & (storage::raceBit >> 8)) != 0;
    seedBytes[1] &= ~(storage::raceBit >> 8);
    if (!protectedRun) {
        const auto base = std::string(storage::root) + '/' + id;
        loadGuide(base + "/hints.txt", hints);
        loadGuide(base + "/spoilers.txt", spoilers);
        if (FILE* f = std::fopen((base + "/logic.bin").c_str(), "rb")) {
            const auto size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1L;
            if (size > 0 && size <= long(storage::maxBytes) && size % sizeof(logic::Word) == 0 &&
                std::fseek(f, 0, SEEK_SET) == 0) {
                logic::rules.resize(size / sizeof(logic::Word));
                if (std::fread(logic::rules.data(), 1, size, f) != size_t(size)) logic::rules.clear();
            }
            std::fclose(f);
        }
    }
    selectCard(id.c_str());
    return true;
}
#else
namespace {
constexpr u8 seedBytes[] = {
#include "seed.inc"
};
}
#endif

namespace dusk::rando {
bool race() {
#if defined(DUSK_RANDO_ON_DEVICE)
    return protectedRun;
#else
    return false;
#endif
}
}

void dusk::companion::readGuide(Tracker& t) {
    const bool full = t.view == Tracker::spoilers;
    const auto& rows = full ? spoilers : hints;
    const bool blocked = t.race || rows.empty() || (full && !t.reveal);
    t.pages = blocked ? 1 : (int(rows.size()) + t.rows - 1) / t.rows;
    t.page = std::clamp(t.page, 0, t.pages - 1);
    for (int i = 0; i < t.rows; ++i) {
        const auto index = size_t(t.page * t.rows + i);
        t.lines[i][0] = 0;
        if (!blocked && index < rows.size())
            std::snprintf(t.lines[i], sizeof(t.lines[i]), "%s", rows[index].data());
    }
    if (blocked) std::snprintf(t.lines[0], sizeof(t.lines[0]), "%s",
        t.race ? "Locked for race runs" : rows.empty() ? "No guide. Generate with spoiler logging on."
        : "Spoilers reveal rewards. Tap here to confirm.");
}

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
