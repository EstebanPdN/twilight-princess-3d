#ifndef MSG_SCRN_D_MSG_SCRN_KEEP_H
#define MSG_SCRN_D_MSG_SCRN_KEEP_H

#include "JSystem/JKernel/JKRHeap.h"

class J2DScreen;
class dMsgScrn3Select_c;
class dMsgScrnArrow_c;
class dMsgScrnLight_c;

// The parts of the message windows. The original makes them anew for every
// window: 9 of the 14 ms (core 0) of the tick that opens a talk, and in a scene
// with dialogue every line opens one; a found item 6 ms more, a sign, whose
// layout and images are unpacked each time, three times that. Here a stage
// makes them once, and a window that asks for one gets it as it was then. No
// text of the game opens the sign of stone (d_msg_scrn_kanban.cpp).
enum {
    MSG_KEEP_WINDOW_e,       // zelda_message_window_new.blo
    MSG_KEEP_TEXT_e,         // zelda_message_window_text.blo
    MSG_KEEP_TEXT_SPIRIT_e,  // zelda_message_window_text_seirei.blo
    MSG_KEEP_ITEM_e,         // zelda_item_get_window.blo: something is found
    MSG_KEEP_ITEM_TEXT_e,    // zelda_item_get_window_text.blo
    MSG_KEEP_WOOD_e,         // zelda_kanban_wood_a.blo: a wooden sign
    MSG_KEEP_PLACE_e,        // zelda_stage_title_foreign.blo: the name of a place
    MSG_KEEP_BOSS_e,         // zelda_boss_name.blo
    MSG_KEEP_ARROW_e,
    MSG_KEEP_SELECT_e,
    MSG_KEEP_LIGHT_e,        // the glow behind the letters
    MSG_KEEP_NUM_e,
};

void dMsgScrnKeep_build();
void dMsgScrnKeep_release();

// The kept part; one made in the current heap while that is in use or if none is kept.
J2DScreen* dMsgScrnKeep_newScreen(int i_part);
dMsgScrnArrow_c* dMsgScrnKeep_newArrow();
dMsgScrn3Select_c* dMsgScrnKeep_newSelect();
dMsgScrnLight_c* dMsgScrnKeep_newLight(u8 i_colorType, u8 param_1);

bool dMsgScrnKeep_giveBack(const void* i_part);  // false: not a kept one

template <class T>
void dMsgScrnKeep_delete(T* i_part) {
    if (!dMsgScrnKeep_giveBack(i_part)) {
        JKR_DELETE(i_part);
    }
}

#endif /* MSG_SCRN_D_MSG_SCRN_KEEP_H */
