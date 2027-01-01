#pragma once

#if defined(DUSK_RANDO) && defined(__cplusplus)
#include "dolphin/types.h"
#include "helpers/rando.h"
#include "mods/items.h"

class fopAc_ac_c;

// The existing actor append and event partner carry a 32-bit tag, not a pointer.
// Keep that ABI even for checks whose names depend on the current room.
namespace dusk::mods {
struct ItemCheckResult {
    u32 tag;
    u8 itemNo;
    bool was_resolved;
};
struct ItemPreview {
    u8 item;
    u8 display_item;
    bool was_resolved;
};

u32 item_give_tag(const char* name);
u32 item_give_tag_shop(u8 item);
u32 item_give_tag_sky_character();
constexpr u32 item_give_tag_chest(u8 box) { return 0x10000 | box; }
constexpr u32 item_give_tag_freestanding(u8 bit) { return 0x20000 | bit; }
constexpr u32 item_give_tag_golden_wolf(u16 flag) { return 0x30000 | flag; }
constexpr u32 item_give_tag_poe(u8 bit) { return 0x40000 | bit; }
constexpr u32 item_give_tag_bug(u8 insect) { return 0x50000 | insect; }
constexpr u32 item_give_tag_boss() { return 0x60000; }

ItemPreview item_check_resolve(u32 tag, u8 vanilla, fopAc_ac_c*);
u8 item_display(u32 tag, u8 resolved);
ItemCheckResult item_check_commit(u32 tag, u8 vanilla, fopAc_ac_c*);
inline ItemCheckResult item_check_commit(const char* name, u8 vanilla, fopAc_ac_c* giver) {
    return item_check_commit(item_give_tag(name), vanilla, giver);
}
inline u8 item_check_chest(u8 box, u8 vanilla, fopAc_ac_c* giver) {
    return item_check_resolve(item_give_tag_chest(box), vanilla, giver).item;
}
void item_check_complete(ItemCheckResult check, fopAc_ac_c*);

enum class ItemGiveMode { Silent, Demo, ForcedDemo };
void item_check_enqueue(ItemCheckResult check, ItemGiveMode mode);
void item_check_enqueue_deferred(const char* name, u8 vanilla);
bool item_give_queue_dispatching();
u32 item_give_queue_take_tag();
void item_give_queue_finish(u32 tag);
void item_give_queue_clear();
} // namespace dusk::mods
#endif
