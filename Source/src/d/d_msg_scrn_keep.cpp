#include "d/dolzel.h" // IWYU pragma: keep

#include "d/d_msg_scrn_keep.h"
#include "JSystem/J2DGraph/J2DScreen.h"
#include "JSystem/J2DGraph/J2DTextBox.h"
#include "d/d_com_inf_game.h"
#include "d/d_kept_heap.h"
#include "d/d_msg_scrn_3select.h"
#include "d/d_msg_scrn_arrow.h"
#include "d/d_msg_scrn_light.h"
#include "d/d_pane_class.h"
#include "dusk/version.hpp"

static struct {
    dKeptHeap_c mHeap;
    void* mpPart[MSG_KEEP_NUM_e];  // NULL: none is kept
    bool mInUse[MSG_KEEP_NUM_e];
} sKeep;

static J2DScreen* makeScreen(int i_part) {
    static const struct {
        const char* mpName;
        u32 mFlags;
        int mArchive;  // -1: the one that all of them share
    } layout[] = {
        {"zelda_message_window_new.blo", 0x20000, 1},
        {"zelda_message_window_text.blo", 0x20000, -1},
        {"zelda_message_window_text_seirei.blo", 0x20000, -1},
        {"zelda_item_get_window.blo", 0x1020000, 3},
        {"zelda_item_get_window_text.blo", 0x20000, 3},
        {"zelda_kanban_wood_a.blo", 0x1020000, 2},
        {"zelda_stage_title_foreign.blo", 0x20000, 4},
        {"zelda_boss_name.blo", 0x20000, 4},
    };
    const char* name = layout[i_part].mpName;
    if (i_part == MSG_KEEP_PLACE_e && dusk::version::isRegionJpn()) {
        name = "zelda_stage_title.blo";
    }
    J2DScreen* screen = JKR_NEW J2DScreen();
    JUT_ASSERT(0, screen != NULL);
    bool fg = screen->setPriority(name, layout[i_part].mFlags,
                                  layout[i_part].mArchive >= 0 ?
                                      dComIfGp_getMsgArchive(layout[i_part].mArchive) :
                                      dComIfGp_getMsgCommonArchive());
    JUT_ASSERT(0, fg != false);
    dPaneClass_showNullPane(screen);
    return screen;
}

static void* makePart(int i_part) {
    switch (i_part) {
    case MSG_KEEP_ARROW_e:
        return JKR_NEW dMsgScrnArrow_c();
    case MSG_KEEP_SELECT_e:
        return JKR_NEW dMsgScrn3Select_c();
    case MSG_KEEP_LIGHT_e:
        return JKR_NEW dMsgScrnLight_c(0, 0);
    default:
        return makeScreen(i_part);
    }
}

// The boxes that the windows write in, with their buffers: a buffer that has
// the size already stays (J2DTextBox::setString()).
static void makeBuffers(int i_part, J2DScreen* i_screen) {
    static const u64 talk[] = {
        MULTI_CHAR('mg_e4lin'), 't4_s',
        MULTI_CHAR('t4_s1'), MULTI_CHAR('t4_s2'), MULTI_CHAR('t4_s3'), MULTI_CHAR('t4_s4'), 0,
    };
    static const u64 sign[] = {MULTI_CHAR('mg_e4lin'), 'f4_w', 't4_s', 0};
    static const u64 title[] = {
        MULTI_CHAR('sfontb0'), MULTI_CHAR('sfontb1'), MULTI_CHAR('sfontb2'),
        MULTI_CHAR('sfontl0'), MULTI_CHAR('sfontl1'), MULTI_CHAR('sfontl2'),
        MULTI_CHAR('sfont00'), 0,
    };
    const u64* box = i_part == MSG_KEEP_WOOD_e                                       ? sign :
                     i_part == MSG_KEEP_PLACE_e || i_part == MSG_KEEP_BOSS_e ? title :
                                                                                       talk;
    const s16 size = i_part == MSG_KEEP_WOOD_e  ? 0x200 :
                     i_part == MSG_KEEP_PLACE_e ? 0x80 :
                     i_part == MSG_KEEP_BOSS_e  ? 0x100 :
                                                  528;  // STR_BUF_LEN
    for (; *box != 0; box++) {
        if (J2DPane* pane = i_screen->search(*box)) {
            static_cast<J2DTextBox*>(pane)->setString(size, "");
        }
    }
}

void dMsgScrnKeep_build() {
    // 0 arrow and menu, 1 the frame of a talk, 2 signs, 3 a found item, 4 names.
    // The windows of the last three read their animations for themselves.
    static const int ARCHIVES = 5;
    bool kept = false;

    dMsgScrnKeep_release();
    // A Japanese window depends on an option, the small letters over the text.
    if (!dusk::version::isRegionJpn() && sKeep.mHeap.create(0x50000 * sizeof(void*))) {
        bool idle = true;
        for (int i = 0; i < ARCHIVES; i++) {
            idle &= sKeep.mHeap.readFiles(dComIfGp_getMsgArchive(i), i >= 2);
        }
        if (idle) {
            JKRHeap* heap = mDoExt_setCurrentHeap(sKeep.mHeap.getHeap());
            kept = true;
            for (int i = 0; i < MSG_KEEP_NUM_e && kept; i++) {
                sKeep.mHeap.begin();
                sKeep.mpPart[i] = makePart(i);
                if (i == MSG_KEEP_TEXT_e || i == MSG_KEEP_TEXT_SPIRIT_e || i == MSG_KEEP_WOOD_e ||
                    i == MSG_KEEP_PLACE_e || i == MSG_KEEP_BOSS_e)
                {
                    makeBuffers(i, static_cast<J2DScreen*>(sKeep.mpPart[i]));
                }
                kept = sKeep.mHeap.keep();
            }
            for (int i = 0; i < 3 && sKeep.mpPart[MSG_KEEP_SELECT_e] != NULL; i++) {
                mDoExt_removeMesgFont();  // openPart() asks for it
            }
            if (sKeep.mpPart[MSG_KEEP_LIGHT_e] != NULL) {
                dMsgScrnLight_c::close();  // dMsgScrnKeep_newLight() opens it
            }
            mDoExt_setCurrentHeap(heap);
            sKeep.mHeap.finish();
        }
        for (int i = 0; i < ARCHIVES; i++) {
            sKeep.mHeap.detachFiles(dComIfGp_getMsgArchive(i), i >= 2);
            if (idle) {
                dComIfGp_getMsgArchive(i)->removeResourceAll();
            }
        }
        if (idle) {
            dComIfGp_getMsgCommonArchive()->removeResourceAll();
        }
    }
    if (!kept) {
        OSReport("Native message window: every one is made anew\n");
        dMsgScrnKeep_release();
        return;
    }
    OSReport("Native message window: parts kept, %lu bytes and their copy, %lu in all\n",
             static_cast<unsigned long>(sKeep.mHeap.getSize()),
             static_cast<unsigned long>(sKeep.mHeap.getHeap()->getSize()));
}

void dMsgScrnKeep_release() {
    for (int i = 0; i < MSG_KEEP_NUM_e; i++) {
        sKeep.mpPart[i] = NULL;
        sKeep.mInUse[i] = false;
    }
    sKeep.mHeap.destroy();
}

static void* openPart(int i_part) {
    if (sKeep.mpPart[i_part] == NULL || sKeep.mInUse[i_part]) {
        return makePart(i_part);
    }
    sKeep.mInUse[i_part] = true;
    sKeep.mHeap.renew(i_part);
    if (i_part == MSG_KEEP_SELECT_e) {
        // The font can be another one than when it was made. Each of the three
        // counts as one more user of it, as in a menu made anew.
        for (CPaneMgr* text : static_cast<dMsgScrn3Select_c*>(sKeep.mpPart[i_part])->mpTmSel_c) {
            static_cast<J2DTextBox*>(text->getPanePtr())->setFont(mDoExt_getMesgFont());
        }
    }
    return sKeep.mpPart[i_part];
}

J2DScreen* dMsgScrnKeep_newScreen(int i_part) {
    return static_cast<J2DScreen*>(openPart(i_part));
}

dMsgScrnArrow_c* dMsgScrnKeep_newArrow() {
    return static_cast<dMsgScrnArrow_c*>(openPart(MSG_KEEP_ARROW_e));
}

dMsgScrn3Select_c* dMsgScrnKeep_newSelect() {
    return static_cast<dMsgScrn3Select_c*>(openPart(MSG_KEEP_SELECT_e));
}

dMsgScrnLight_c* dMsgScrnKeep_newLight(u8 i_colorType, u8 param_1) {
    if (sKeep.mpPart[MSG_KEEP_LIGHT_e] == NULL || sKeep.mInUse[MSG_KEEP_LIGHT_e]) {
        return JKR_NEW dMsgScrnLight_c(i_colorType, param_1);
    }
    dMsgScrnLight_c* light = static_cast<dMsgScrnLight_c*>(openPart(MSG_KEEP_LIGHT_e));
    light->open(i_colorType, param_1);
    return light;
}

bool dMsgScrnKeep_giveBack(const void* i_part) {
    for (int i = 0; i < MSG_KEEP_NUM_e; i++) {
        if (i_part != NULL && i_part == sKeep.mpPart[i]) {
            sKeep.mInUse[i] = false;
            if (i == MSG_KEEP_LIGHT_e) {
                dMsgScrnLight_c::close();
            }
            return true;
        }
    }
    return false;
}
