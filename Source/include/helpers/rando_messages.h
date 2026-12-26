#pragma once

#if defined(DUSK_RANDO)
#include "rando_flow_types.h"

namespace JMessage {
struct TControl;
struct TProcessor;
struct TResource;
}

namespace dusk::mods {
u32 item_check_message(u16 group, u32 message);
}

namespace dusk::flow {

void bind_resource(const void* bmg, u16 group);
bool resolve_node(const void* bmg, u16 index, FlowNodeData& node);
bool resolve_edge(const void* bmg, u16 index, u16& target);
bool resolve_message_entry(const void* bmg, u16 index, MessageEntryData& entry);
u16 dispatch_query(u16 query, const void* speaker, u16 parameter, u8 count, FlowQueryPhase phase, u16 node);
void dispatch_event(u8 event, const void* speaker, const u8 parameters[4]);

bool custom_message_group(u16 id, u16& group);
bool custom_message_for_control(JMessage::TControl*, u16 id, const void*& entry, const char*& text);
bool message_code_for_id(const JMessage::TProcessor*, u32 id, u32& code);
bool custom_message_for_processor(JMessage::TControl*, const JMessage::TProcessor*, u16 id,
                                  const JMessage::TResource*& resource, const void*& entry, const char*& text);

// Seed text and entries outlive both processors and controls.
void resolve_text(const void* bmg, const void* entry, const char*& text);
inline void resolve_message_for_control(JMessage::TControl*, const void* bmg, u16, const void* entry,
                                        const char*, const void*&, const char*& text) {
    resolve_text(bmg, entry, text);
}
inline void resolve_message(const JMessage::TProcessor*, const void* bmg, u16, const void* entry,
                            const char*, const void*&, const char*& text) {
    resolve_text(bmg, entry, text);
}
}  // namespace dusk::flow
#endif
