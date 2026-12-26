#if defined(DUSK_RANDO)
#include "d/dolzel.h"
#include "d/actor/d_a_alink.h"
#include "d/d_com_inf_game.h"
#include "d/d_item.h"
#include "d/d_msg_class.h"
#include "dusk/version.hpp"
#include "helpers/bits.hpp"
#include "helpers/rando_checks.h"
#include "helpers/rando_messages.h"
#include "randomizer_context.hpp"
#include "stages.h"
#include "tools.h"

#include <array>
#include <cstring>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

#include "message_builders.inc"
#include "reward_messages.inc"

namespace {
// The 3DS binary has one seed, so each group has exactly one overlay. Native
// FLW1 and INF1 memory stays read-only; virtual indices use the SDK ranges.
struct Graph {
    std::unordered_map<u16, FlowNodeData> nodes;
    std::vector<u16> edges;

    void patch_node(u16 index, FlowNodeData data) { nodes[index] = data; }

    void patch_branch(u16 index, FlowQueryId query, u16 parameter, const std::vector<u16>& targets) {
        patch_node(index, mods::flow::branch(targets.size(), query, parameter,
                                             dusk::flow::kCustomEdgeMin + edges.size()));
        edges.insert(edges.end(), targets.begin(), targets.end());
    }

    void patch_event(u16 index, FlowEventId event, std::array<u8, 4> params, u16 target) {
        patch_node(index, mods::flow::event(event, dusk::flow::kCustomEdgeMin + edges.size(), params));
        edges.push_back(target);
    }
};

#include "messages.inc"

std::array<Graph, kMessageGroupCount> graphs;
std::vector<MessageEntryData> entries;
std::string counterText[2];

int activeLanguage() {
    if (dusk::version::isRegionJpn()) return MESSAGE_LANGUAGE_JAPANESE;
    if (dusk::version::isRegionPal()) return dComIfGs_getPalLanguage();
    return MESSAGE_LANGUAGE_ENGLISH;
}
}  // namespace

namespace dusk::flow {
namespace {
bool hasVariant(u16 group, u16 id) {
    u16 messageGroup;
    return custom_message_group(id, messageGroup) && group == messageGroup &&
           randomizer_GetContext().mCustomMessages[id - kCustomMessageMin].text.contains(activeLanguage());
}

#include "message_resources.inc"

// dMsgObject keeps one common BMG and one stage BMG at a time.
ResourceInfo resources[2];
const ResourceInfo* find_resource(const void* bmg) {
    for (const auto& resource : resources) {
        if (resource.valid && resource.bmg == bmg) return &resource;
    }
    return nullptr;
}

bool validText(const std::string& text) {
    return valid_encoded_text(reinterpret_cast<const u8*>(text.c_str()), text.size() + 1);
}
}  // namespace

void bind_resource(const void* bmg, u16 group) {
    auto& resource = resources[group != 0];
    resource = {};
    parse_resource(bmg, group, resource);
}

bool resolve_node(const void* bmg, u16 index, FlowNodeData& node) {
    const auto* resource = find_resource(bmg);
    if (!resource || index == kEnd || (index < kCustomNodeMin && index >= resource->nodeCount)) {
        return false;
    }
    if (resource->group < graphs.size() && rando::active()) {
        const auto& nodes = graphs[resource->group].nodes;
        if (auto it = nodes.find(index); it != nodes.end()) {
            node = it->second;
            return node_resolves(*resource, node);
        }
    }
    if (index >= resource->nodeCount) return false;
    std::memcpy(node.bytes, resource->nodes + index * sizeof(node), sizeof(node));
    return node_resolves(*resource, node);
}

bool resolve_edge(const void* bmg, u16 index, u16& target) {
    target = kEnd;
    const auto* resource = find_resource(bmg);
    if (!resource) return false;
    if (index < resource->edgeCount) {
        target = read_bits<u16>(resource->edges + 2 * index);
    } else if (rando::active() && edge_in_resource(*resource, index)) {
        target = graphs[resource->group].edges[index - kCustomEdgeMin];
    } else {
        return false;
    }
    if (target_in_resource(*resource, target)) return true;
    target = kEnd;
    return false;
}

u16 dispatch_query(u16 id, const void* speaker, u16 parameter, u8 count, FlowQueryPhase phase, u16) {
    const unsigned index = id - kCustomQueryMin;
    if (index >= std::size(queryHandlers)) return 0;
    const FlowQueryContext query{speaker, parameter, count, static_cast<u8>(phase)};
    const u16 result = queryHandlers[index](nullptr, &query, nullptr);
    return result < count ? result : 0;
}

void dispatch_event(u8 id, const void* speaker, const u8 parameters[4]) {
    const unsigned index = id - kCustomEventMin;
    if (index >= std::size(eventHandlers)) return;
    FlowEventContext event{speaker};
    std::memcpy(event.parameters, parameters, sizeof(event.parameters));
    eventHandlers[index](nullptr, &event, nullptr);
}

bool custom_message_group(u16 id, u16& group) {
    const unsigned index = id - kCustomMessageMin;
    if (index >= entries.size() || !rando::active()) return false;
    group = randomizer_GetContext().mCustomMessages[index].group;
    return true;
}

bool resolve_message_entry(const void* bmg, u16 index, MessageEntryData& entry) {
    const auto* resource = find_resource(bmg);
    if (!resource) return false;
    if (index < resource->entryCount) {
        std::memcpy(entry.bytes, resource->entries + index * resource->entrySize, sizeof(entry));
        return true;
    }
    u16 group;
    if (!custom_message_group(index, group) || group != resource->group) return false;
    entry = entries[index - kCustomMessageMin];
    return true;
}

#include "message_codes.inc"

bool custom_message_for_control(JMessage::TControl*, u16 id, const void*& entry, const char*& text) {
    u16 group;
    if (!custom_message_group(id, group)) return false;
    const auto index = id - kCustomMessageMin;
    const auto& variants = randomizer_GetContext().mCustomMessages[index].text;
    const auto it = variants.find(activeLanguage());
    if (it == variants.end()) return false;
    entry = &entries[index];
    text = it->second.c_str();
    return true;
}

bool custom_message_for_processor(JMessage::TControl* control, const JMessage::TProcessor* processor,
                                  u16 id, const JMessage::TResource*& resource, const void*& entry,
                                  const char*& text) {
    if (!custom_message_for_control(control, id, entry, text)) return false;
    resource = processor_resource_for_group(processor,
        randomizer_GetContext().mCustomMessages[id - kCustomMessageMin].group);
    return resource != nullptr;
}

void resolve_text(const void* bmg, const void* entry, const char*& text) {
    if (!entry || !text || !rando::active()) return;
    const auto* resource = find_resource(bmg);
    if (!resource) return;
    const auto& overrides = randomizer_GetContext().mTextOverrides;
    const auto language = overrides.find(activeLanguage());
    if (language == overrides.end()) return;
    const u32 key = (u32(resource->group) << 16) | read_bits<u16>(static_cast<const u8*>(entry) + 4);
    const auto it = language->second.find(key);
    if (it == language->second.end()) return;
    const auto& source = it->second;
    if (key != kPoeSoulGetMessage && key != kSkyCharacterGetMessage) {
        text = source.c_str();
        return;
    }
    // These two messages display the count before the pending acquisition.
    // BMG escape arguments contain NULs, so use the full string, not strlen.
    const bool poe = key == kPoeSoulGetMessage;
    const auto value = poe ? dComIfGs_getPohSpiritNum() : getAncientDocumentNum();
    auto& formatted = counterText[poe];
    formatted = source;
    formatted.replace(source.find("{}"), 2, std::to_string(value + 1));
    text = formatted.c_str();
}
}  // namespace dusk::flow

bool dusk::rando::initMessages() {
    using namespace dusk::flow;
    auto& context = randomizer_GetContext();
    for (auto& graph : graphs) {
        graph.nodes.clear();
        graph.edges.clear();
    }
    entries.clear();
    if (context.mCustomMessages.size() > kCustomMessageMax - kCustomMessageMin + 1) return false;
    entries.reserve(context.mCustomMessages.size());
    MessageIdMaps messageIds;
    for (const auto& message : context.mCustomMessages) {
        const u16 id = kCustomMessageMin + entries.size();
        if (message.group >= graphs.size() || message.name.empty() || message.text.empty() ||
            !messageIds[message.group].emplace(message.name, id).second) return false;
        for (const auto& [language, text] : message.text) {
            if (!validText(text)) return false;
        }
        auto& entry = entries.emplace_back(message_style(message.style).data());
        write_bits(entry.bytes + 4, id);
    }
    for (const auto& [language, overrides] : context.mTextOverrides) {
        for (const auto& [key, text] : overrides) {
            if (!validText(text)) return false;
            if (key == kPoeSoulGetMessage || key == kSkyCharacterGetMessage) {
                if (text.find("{}") == std::string::npos) return false;
                counterText[key == kPoeSoulGetMessage].reserve(text.size() + 1);
            }
        }
    }

    NodeIdMaps ids;
    for (const auto& node : context.mFlowNodes) {
        if (node.group >= graphs.size()) return false;
        if (node.patchIndex) {
            if (*node.patchIndex >= kCustomNodeMin) return false;
        } else {
            auto& names = ids[node.group];
            const auto index = kCustomNodeMin + names.size();
            if (node.name.empty() || index >= kEnd || !names.emplace(node.name, index).second) return false;
        }
    }
    for (const auto& node : context.mFlowNodes) {
        auto& graph = graphs[node.group];
        const u16 index = node.patchIndex ? *node.patchIndex : ids[node.group].at(node.name);
        if (node.type == RandomizerContext::FlowNodeType::BRANCH &&
            (node.results.empty() || node.results.size() > 255)) return false;
        if (apply_flow_patch(node, node.group, messageIds, ids, graph, index) != MOD_OK ||
            graph.edges.size() > kEnd - kCustomEdgeMin) return false;
    }
    return resolve_actor_flows(context, ids) == MOD_OK;
}
#endif
