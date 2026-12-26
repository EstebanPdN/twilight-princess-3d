#include <bit>
#include <stdexcept>
#include "src/randomizer_context.hpp"
#include "rando_storage.hpp"

// Same format as the fixed-seed packer. Do not serialize an STL object or a
// pointer: the game and seed tool use different build flags and lifetimes.
namespace {
using Context = RandomizerContext;
static_assert(std::endian::native == std::endian::little && Context::FORMAT_VERSION == 3);
static_assert(sizeof(Context::EntranceOverride) == 8);

struct Writer {
    dusk::rando::storage::Bytes bytes;
    template<class T> void put(T value) {
        const auto* data = reinterpret_cast<const std::uint8_t*>(&value);
        bytes.insert(bytes.end(), data, data + sizeof(T));
    }
    void count(size_t n) {
        if (n > UINT16_MAX) throw std::length_error("Seed table exceeds format limit");
        put(u16(n));
    }
    void text(const std::string& s) {
        count(s.size());
        bytes.insert(bytes.end(), s.begin(), s.end());
    }
    void pairs(const auto& table) {
        count(table.size());
        for (const auto& [key, value] : table) {
            put(key);
            put(value);
        }
    }
    void actor(const Context::ActorData& data) {
        count(data.bytes.size());
        bytes.insert(bytes.end(), data.bytes.begin(), data.bytes.end());
        text(data.flow);
    }
    void reference(const std::optional<u16>& id, const std::string& name) {
        put(u8(id.has_value()));
        if (id) put(*id);
        else text(name);
    }
    void reference(const Context::FlowReference& ref) { reference(ref.nativeId, ref.name); }
};
}

dusk::rando::storage::Bytes packSeed(const RandomizerContext& c) {
    Writer w;
    w.bytes.reserve(128 * 1024);
    w.text(c.mHash);
    w.put(c.mStartHour);
    w.put(c.mMapBits);
    w.pairs(c.mSettings);
    w.count(c.mStartEventFlags.size());
    for (auto flag : c.mStartEventFlags) w.put(flag);
    w.count(c.mStartRegionFlags.size());
    for (const auto& [region, flags] : c.mStartRegionFlags) {
        w.put(region);
        w.count(flags.size());
        for (auto flag : flags) w.put(flag);
    }
    w.count(c.mStartingInventory.size());
    for (auto item : c.mStartingInventory) w.put(item);
    w.pairs(c.mTreasureChestOverrides);
    w.pairs(c.mPoeOverrides);
    w.pairs(c.mFreestandingItemOverrides);
    w.pairs(c.mBugRewardOverrides);
    w.pairs(c.mSkyCharacterOverrides);
    w.pairs(c.mGoldenWolfOverrides);
    w.pairs(c.mShopOverrides);
    w.pairs(c.mTwilitInsectOverrides);
    w.count(c.mItemLocations.size());
    for (const auto& [key, location] : c.mItemLocations) {
        w.text(key);
        w.put(u8(location.itemId));
        w.put(u8(location.stage));
        w.put(location.flag);
    }
    w.count(c.mObjectPatches.size());
    for (const auto& [key, patches] : c.mObjectPatches) {
        w.put(key);
        w.count(patches.size());
        for (const auto& [crc, actor] : patches) {
            w.put(crc);
            w.actor(actor);
        }
    }
    w.count(c.mObjectAdditions.size());
    for (const auto& [key, rows] : c.mObjectAdditions) {
        w.put(key);
        w.count(rows.size());
        for (const auto& row : rows) w.actor(row);
    }
    w.count(c.mFlowNodes.size());
    for (const auto& node : c.mFlowNodes) {
        w.put(u8(node.type));
        w.put(node.group);
        w.put(node.parameters);
        w.reference(node.patchIndex, node.name);
        w.text(node.operation);
        w.reference(node.message);
        w.reference(node.next);
        w.count(node.results.size());
        for (const auto& result : node.results) w.reference(result);
    }
    w.count(c.mCustomMessages.size());
    for (const auto& msg : c.mCustomMessages) {
        w.put(msg.group);
        w.text(msg.name);
        const auto& s = msg.style;
        w.put(s.eventLabelId);
        for (auto v : {s.speaker, s.boxKind, s.drawType, s.boxPosition, s.lineAlignment,
                       s.speakerMood, s.cameraAttr, s.talkAnim, s.faceAnim}) w.put(v);
        w.put(s.trailingData);
        w.count(msg.text.size());
        for (const auto& [lang, text] : msg.text) {
            w.put(u8(lang));
            w.text(text);
        }
    }
    w.count(c.mTextOverrides.size());
    for (const auto& [lang, messages] : c.mTextOverrides) {
        w.put(u8(lang));
        w.count(messages.size());
        for (const auto& [key, text] : messages) {
            w.put(key);
            w.text(text);
        }
    }
    w.pairs(c.mEntranceOverrides);
    w.count(c.mReturnToPlaceOverrides.size());
    for (const auto& [key, destination] : c.mReturnToPlaceOverrides) {
        w.put(u8(key));
        w.put(destination);
    }
    if (w.bytes.size() > dusk::rando::storage::maxBytes) throw std::length_error("Seed too large");
    return std::move(w.bytes);
}
