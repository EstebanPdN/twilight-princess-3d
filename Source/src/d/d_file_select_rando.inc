#if defined(DUSK_RANDO_INTEGRATED)
#include "helpers/rando_host.h"
#include "helpers/rando.h"
#include <3ds.h>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include "m_Do/m_Do_ext.h"
#include "JSystem/JKernel/JKRExpHeap.h"

namespace {
namespace host = dusk::rando::host;

enum class RandoPage { Closed, Main, Settings, Runs, Generating, Error };

struct GeneratorPoolSeg { void* pointer; unsigned long bytes; int kind; };

struct RandoUiState {
    RandoPage page = RandoPage::Closed;
    int row = 0;
    int scroll = 0;
    int group = 0;
    bool windowOpen = false;
    bool rowFontSaved = false;
    J2DTextBox::TFontSize rowFont[3]{};
    J2DTextBox* modeLine = nullptr;
    char savedHeader[512]{};
    char errorText[128]{};
    u32 lastHeld{};
    u8 lastStickDir{};
    bool swallowInput{};
    u32 swallowDelay{};
    GeneratorPoolSeg pools[6]{};
    int poolCount{};
    char lastMode[128]{};
    char lastRowText[3][64]{};
    unsigned lastPercent = ~0u;
    char lastStatus[64]{};
};

RandoUiState randoUi;
constexpr int visibleRows = 3;

int settingsCount(int group) {
    return int(host::settingsRowCount(unsigned(group))) + (group == 0 ? 1 : 0);
}
}

void dFile_select_c::randoUiCreate() {
    randoUi = RandoUiState{};
    if (!fileSel.Scr) return;
    OSReport("Randomizer UI: screen %.1fx%.1f\n", double(fileSel.Scr->getWidth()), double(fileSel.Scr->getHeight()));
    const f32 sw = fileSel.Scr->getWidth();
    const f32 sh = fileSel.Scr->getHeight();
    const f32 x0 = sw * 0.08f;
    const f32 x1 = sw * 0.92f;
    const f32 y0 = 4.0f;
    const f32 y1 = y0 + 24.0f;
    auto* box = JKR_NEW J2DTextBox(MULTI_CHAR('r_mod'), JGeometry::TBox2<f32>(x0, y0, x1, y1),
                                   NULL, "", -1, HBIND_CENTER, VBIND_CENTER);
    box->setFont(fileSel.font[0]);
    box->setFontSize(16.0f, 16.0f);
    box->setCharSpace(0.0f);
    box->setLineSpace(17.0f);
    box->setBlackWhite(JUtility::TColor(0, 0, 0, 0), JUtility::TColor(255, 255, 255, 255));
    box->setCharColor(JUtility::TColor(255, 221, 120, 255));
    box->setGradColor(JUtility::TColor(255, 221, 120, 255));
    fileSel.Scr->appendChild(box);
    randoUi.modeLine = box;
}

void dFile_select_c::randoUiReloadCard() {
    randoUi.swallowInput = true;
    randoUi.swallowDelay = 1;
    g_mDoMemCd_control.detach();
    displayInit();
}

bool dFile_select_c::randoUiMove() {
    if (!randoUi.modeLine) return false;
    if (!randoUi.windowOpen && randoUi.swallowInput) {
        const u32 held = mDoCPd_c::getHold(PAD_1);
        if (held & (PAD_BUTTON_A | PAD_BUTTON_B | PAD_BUTTON_X | PAD_BUTTON_Y)) return true;
        if (randoUi.swallowDelay) {
            --randoUi.swallowDelay;
            return true;
        }
        randoUi.swallowInput = false;
    }
    auto setModeLine = [&](const char* text, bool gold = true) {
        randoUi.modeLine->show();
        if (std::strcmp(randoUi.lastMode, text) != 0) {
            std::snprintf(randoUi.lastMode, sizeof(randoUi.lastMode), "%s", text);
            randoUi.modeLine->setString(128, text);
        }
        const JUtility::TColor color = gold ? JUtility::TColor(255, 221, 120, 255)
                                            : JUtility::TColor(220, 214, 190, 255);
        randoUi.modeLine->setCharColor(color);
        randoUi.modeLine->setGradColor(color);
        randoUi.modeLine->setAlpha(0xff);
    };
    auto setHeaderText = [&](const char* text) {
        auto& pane = mHeaderTxtPane[mHeaderTxtDispIdx];
        auto* box = static_cast<J2DTextBox*>(pane->getPanePtr());
        box->setString(512, text);
        mHeaderStringPtr[mHeaderTxtDispIdx] = box->getStringPtr();
        pane->setAlpha(0xff);
        mHeaderTxtPane[mHeaderTxtDispIdx ^ 1]->setAlpha(0);
    };
    auto openWindow = [&]() {
        if (randoUi.windowOpen) return;
        randoUi.windowOpen = true;
        randoUi.lastHeld = mDoCPd_c::getHold(PAD_1);
        randoUi.lastStickDir = 0;
        randoUi.modeLine->hide();
        std::snprintf(randoUi.savedHeader, sizeof(randoUi.savedHeader), "%s",
                      (const char*)mHeaderStringPtr[mHeaderTxtDispIdx]);
        if (!randoUi.rowFontSaved) {
            for (int i = 0; i < 3; ++i)
                static_cast<J2DTextBox*>(m3mSelTextPane[i]->getPanePtr())->getFontSize(randoUi.rowFont[i]);
            randoUi.rowFontSaved = true;
        }
        for (int i = 0; i < 3; ++i) {
            auto* box = static_cast<J2DTextBox*>(m3mSelTextPane[i]->getPanePtr());
            box->setFontSize(16.0f, 16.0f);
            box->setCharSpace(0.0f);
            randoUi.lastRowText[i][0] = 0;
        }
        field_0x0358 = field_0x035c = 809;
        m3mMenuPane->setAnimation(m3mBck);
        m3mBck->setFrame(809.0f);
        m3mMenuPane->animationTransform();
        m3mMenuPane->setAnimation((J2DAnmTransform*)NULL);
        mSelIcon->setAlphaRate(0.0f);
    };
    auto closeWindow = [&]() {
        if (!randoUi.windowOpen) return;
        randoUi.windowOpen = false;
        field_0x0358 = field_0x035c = 799;
        m3mMenuPane->setAnimation(m3mBck);
        m3mBck->setFrame(799.0f);
        m3mMenuPane->animationTransform();
        m3mMenuPane->setAnimation((J2DAnmTransform*)NULL);
        static const u8 originalMsg[3] = {0x57, 0x58, 0x56};
        for (int i = 0; i < 3; ++i) {
            auto* box = static_cast<J2DTextBox*>(m3mSelTextPane[i]->getPanePtr());
            char text[32];
            fopMsgM_messageGet(text, originalMsg[i]);
            box->setString(text);
            if (randoUi.rowFontSaved) box->setFontSize(randoUi.rowFont[i]);
            box->setWhite(JUtility::TColor(255, 255, 255, 255));
            m3mSelPane_mo[i]->setAlpha(0);
            m3mSelPane_g[i]->setAlpha(0);
            m3mSelPane_gr[i]->setAlpha(0);
        }
        if (randoUi.savedHeader[0]) {
            auto& pane = mHeaderTxtPane[mHeaderTxtDispIdx];
            auto* box = static_cast<J2DTextBox*>(pane->getPanePtr());
            box->setString(512, randoUi.savedHeader);
            mHeaderStringPtr[mHeaderTxtDispIdx] = box->getStringPtr();
        }
        randoUi.page = RandoPage::Closed;
        randoUi.errorText[0] = 0;
        randoUi.modeLine->show();
        randoUi.lastMode[0] = 0;
        if (mDataSelProc == DATASELPROC_DATA_SELECT && mSelectNum != 0xFF) {
            selFileCursorShow();
        } else {
            mSelIcon->setAlphaRate(0.0f);
        }
    };
    auto setRowText = [&](int slot, const char* text) {
        const char* value = text ? text : "";
        if (std::strcmp(randoUi.lastRowText[slot], value) != 0) {
            std::snprintf(randoUi.lastRowText[slot], sizeof(randoUi.lastRowText[slot]), "%s", value);
            static_cast<J2DTextBox*>(m3mSelTextPane[slot]->getPanePtr())->setString(64, value);
        }
    };
    auto showRows = [&](const char* const labels[3], int selected) {
        // The 3-menu panes run right-to-left in the archive: logical slot 0
        // is the leftmost button and is pane 2.
        for (int logical = 0; logical < 3; ++logical) {
            const int slot = 2 - logical;
            setRowText(slot, labels[logical] ? labels[logical] : "");
            const bool lit = logical == selected;
            auto* box = static_cast<J2DTextBox*>(m3mSelTextPane[slot]->getPanePtr());
            box->setWhite(lit ? JUtility::TColor(255, 255, 255, 255) : JUtility::TColor(150, 150, 150, 255));
            m3mSelPane_mo[slot]->setAlpha(lit ? 0xff : 0);
            m3mSelPane_g[slot]->setAlpha(lit ? 0xff : 0);
            m3mSelPane_gr[slot]->setAlpha(lit ? 0xff : 0);
            auto* pane = m3mSelPane[slot]->getPanePtr();
            m3mBck->setFrame(lit ? float(MenuSelEndFrameTbl[slot]) : float(MenuSelStartFrameTbl[slot]));
            pane->setAnimation(m3mBck);
            pane->animationTransform();
            pane->setAnimation((J2DAnmTransform*)NULL);
        }
        if (selected >= 0 && selected < 3) {
            const int slot = 2 - selected;
            const Vec center = m3mSelPane[slot]->getGlobalVtxCenter(false, 0);
            mSelIcon->setPos(center.x, center.y, m3mSelPane[slot]->getPanePtr(), true);
            mSelIcon->setAlphaRate(1.0f);
            mSelIcon->setParam(0.96f, 0.84f, 0.06f, 0.5f, 0.5f);
        } else {
            mSelIcon->setAlphaRate(0.0f);
        }
    };
    auto clampScroll = [&](int count) {
        if (randoUi.row < 0) randoUi.row = count > 0 ? (randoUi.row % count + count) % count : 0;
        if (randoUi.row >= count) randoUi.row = count > 0 ? randoUi.row % count : 0;
        if (randoUi.scroll > randoUi.row) randoUi.scroll = randoUi.row;
        if (randoUi.row >= randoUi.scroll + visibleRows) randoUi.scroll = randoUi.row - visibleRows + 1;
        if (randoUi.scroll < 0) randoUi.scroll = 0;
    };
    auto releaseGeneratorPool = [&]() {
        host::finishGeneration();
        if (randoUi.poolCount) {
            host::clearGeneratorPool();
            for (int i = 0; i < randoUi.poolCount; ++i) {
                auto& pool = randoUi.pools[i];
                if (pool.kind == 0) linearFree(pool.pointer);
                else if (pool.kind == 1) mDoExt_getGameHeap()->free(pool.pointer);
                else if (pool.kind == 2) mDoExt_getZeldaHeap()->free(pool.pointer);
                else if (pool.kind == 3) mDoExt_getArchiveHeap()->free(pool.pointer);
            }
            randoUi.poolCount = 0;
        }
    };

    const u32 held = mDoCPd_c::getHold(PAD_1);
    const u32 pressed = held & ~randoUi.lastHeld;
    randoUi.lastHeld = held;

    if (randoUi.page == RandoPage::Closed) {
        if (randoUi.lastMode[0] == 0) {
            if (dusk::rando::selected()) {
                const int active = host::activeRunIndex();
                const char* name = active >= 0 ? host::runName(unsigned(active))
                                               : (host::ready() ? host::seedName() : "Randomizer");
                char text[128];
                std::snprintf(text, sizeof(text), "Y  Randomizer   [%.42s]", name && name[0] ? name : "selected run");
                setModeLine(text, true);
            } else {
                setModeLine("Y  Randomizer   [Vanilla]", false);
            }
        }
        if ((mDataSelProc != DATASELPROC_DATA_SELECT) || !(pressed & PAD_BUTTON_Y)) {
            return false;
        }
        openWindow();
        randoUi.page = RandoPage::Main;
        randoUi.row = host::runCount() > 0 ? 1 : 4;
        randoUi.scroll = 0;
        if (!host::ready()) {
            char message[96];
            std::snprintf(message, sizeof(message), "Randomizer unavailable: %.70s", host::error());
            std::snprintf(randoUi.errorText, sizeof(randoUi.errorText), "%s", message);
            setHeaderText("Randomizer Error  A/B: Back");
            setModeLine(message, true);
            { const char* none[3] = {"", "", ""}; showRows(none, -1); }
            randoUi.page = RandoPage::Error;
            randoUi.group = 0;
        }
        // fall through to draw and input handling below? just return true to handle next frame
        return true;
    }

    const bool pressedA = (pressed & PAD_BUTTON_A) != 0;
    const bool pressedB = (pressed & PAD_BUTTON_B) != 0;
    const bool pressedX = (pressed & PAD_BUTTON_X) != 0;
    const bool pressedY = (pressed & PAD_BUTTON_Y) != 0;
    // Directions are read as edges of STControl's merged stick/D-pad state.
    // Its repeat timer is too quick for a modal on the 3DS, where one tap can
    // otherwise jump two rows.
    stick->checkTrigger();
    const u8 dir = stick->mDirectionTrig;
    const u8 newDir = u8(dir & ~randoUi.lastStickDir);
    randoUi.lastStickDir = dir;
    const bool up = (newDir & STControl::TRIG_UP) != 0;
    const bool down = (newDir & STControl::TRIG_DOWN) != 0;
    const bool left = (newDir & STControl::TRIG_LEFT) != 0;
    const bool right = (newDir & STControl::TRIG_RIGHT) != 0;

    if (randoUi.page == RandoPage::Error) {
        if (randoUi.windowOpen) {
            field_0x0358 = field_0x035c = 799;
            m3mMenuPane->setAnimation(m3mBck);
            m3mBck->setFrame(799.0f);
            m3mMenuPane->animationTransform();
            m3mMenuPane->setAnimation((J2DAnmTransform*)NULL);
            mSelIcon->setAlphaRate(0.0f);
        }
        char message[128];
        const char* source = randoUi.errorText[0] ? randoUi.errorText : host::error();
        std::snprintf(message, sizeof(message), "Randomizer error: %.80s", source ? source : "");
        setHeaderText("Randomizer Error  A/B: Back");
        setModeLine(message, true);
        if (pressedA || pressedB) {
            closeWindow();
        }
        return true;
    }

    if (randoUi.page == RandoPage::Generating) {
        const int state = host::generationState();
        const unsigned percent = host::generationPercent();
        const char* status = host::generationStatus();
        if (randoUi.windowOpen) {
            field_0x0358 = field_0x035c = 799;
            m3mMenuPane->setAnimation(m3mBck);
            m3mBck->setFrame(799.0f);
            m3mMenuPane->animationTransform();
            m3mMenuPane->setAnimation((J2DAnmTransform*)NULL);
            mSelIcon->setAlphaRate(0.0f);
        }
        char header[64];
        std::snprintf(header, sizeof(header), "Generating Seed  %u%%", percent);
        setHeaderText(header);
        char line[128];
        if (status && status[0])
            std::snprintf(line, sizeof(line), "%.55s", status);
        else
            std::snprintf(line, sizeof(line), "Please wait - keep the console on");
        setModeLine(line, true);
        if (state == 2) {
            host::clearGenerationResult();
            releaseGeneratorPool();
            const bool loaded = dusk::rando::reloadSelection();
            if (!loaded) {
                randoUi.page = RandoPage::Error;
                setHeaderText("Randomizer Error");
                setModeLine("Generated seed could not be loaded", true);
                return true;
            }
            closeWindow();
            randoUiReloadCard();
            return true;
        }
        if (state == 3) {
            host::clearGenerationResult();
            std::snprintf(randoUi.errorText, sizeof(randoUi.errorText), "%.100s", host::generationError());
            releaseGeneratorPool();
            randoUi.page = RandoPage::Error;
            return true;
        }
        return true;
    }

    if (randoUi.page == RandoPage::Main) {
        static const char* const labels[] = {
            "Vanilla",
            "Randomizer",
            "Saved Runs",
            "Settings",
            "Generate",
            "Close",
        };
        constexpr int count = 6;
        if (up || left) { randoUi.row = (randoUi.row + count - 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        if (down || right) { randoUi.row = (randoUi.row + 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        clampScroll(count);
        const char* visible[3] = {"", "", ""};
        for (int i = 0; i < 3; ++i) {
            const int index = randoUi.scroll + i;
            if (index < count) visible[i] = labels[index];
        }
        setHeaderText("Randomizer   A:Select  B:Back");
        showRows(visible, randoUi.row - randoUi.scroll);
        if (pressedB) { mDoAud_seStart(Z2SE_SY_MENU_BACK, NULL, 0, 0); closeWindow(); return true; }
        if (!pressedA) return true;
        mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
        switch (randoUi.row) {
        case 0: // Play Vanilla
            dusk::rando::useVanilla();
            closeWindow();
            randoUiReloadCard();
            return true;
        case 1: { // Play Randomizer
            if (host::runCount() == 0) {
                randoUi.page = RandoPage::Runs;
                randoUi.row = 0;
                randoUi.scroll = 0;
            } else if (host::activeRunIndex() < 0) {
                randoUi.page = RandoPage::Runs;
                randoUi.row = 0;
                randoUi.scroll = 0;
            } else if (dusk::rando::reloadSelection()) {
                closeWindow();
                randoUiReloadCard();
                return true;
            } else {
                randoUi.page = RandoPage::Error;
            }
            return true;
        }
        case 2: // Saved runs
            randoUi.page = RandoPage::Runs;
            randoUi.row = std::max(0, host::activeRunIndex());
            randoUi.scroll = 0;
            return true;
        case 3: // Settings
            randoUi.page = RandoPage::Settings;
            randoUi.group = 0;
            randoUi.row = 0;
            randoUi.scroll = 0;
            return true;
        case 4: // Generate
            if (!randoUi.poolCount) {
                struct Attempt { unsigned long bytes; int kind; };
                static constexpr Attempt attempts[] = {
                    {8ul << 20, 0}, {4ul << 20, 0}, {2ul << 20, 0},
                    {8ul << 20, 1}, {8ul << 20, 2}, {1536ul << 10, 3},
                };
                for (const auto& attempt : attempts) {
                    if (randoUi.poolCount >= 6) break;
                    void* block = nullptr;
                    unsigned long bytes = attempt.bytes;
                    if (attempt.kind == 0) {
                        block = linearAlloc(bytes);
                    } else {
                        auto* heap = attempt.kind == 1 ? mDoExt_getGameHeap()
                                   : attempt.kind == 2 ? mDoExt_getZeldaHeap()
                                                       : mDoExt_getArchiveHeap();
                        const unsigned reserve = attempt.kind == 1 ? (512u << 10)
                                               : attempt.kind == 2 ? (768u << 10) : (256u << 10);
                        if (heap) {
                            const unsigned max = unsigned(heap->getMaxAllocatableSize(32));
                            if (max > reserve) {
                                const unsigned cap = max - reserve;
                                if (bytes > cap) bytes = cap & ~unsigned(31);
                                if (bytes >= (256u << 10)) block = heap->alloc(bytes, 32);
                            }
                        }
                    }
                    if (!block) continue;
                    const bool large = attempt.kind == 1 || attempt.kind == 2;
                    if (randoUi.poolCount == 0) host::setGeneratorPool(block, bytes, large);
                    else host::addGeneratorPool(block, bytes, large);
                    randoUi.pools[randoUi.poolCount++] = {block, bytes, attempt.kind};
                }
            }
            if (!host::startGeneration()) {
                std::snprintf(randoUi.errorText, sizeof(randoUi.errorText), "%.100s", host::error());
                releaseGeneratorPool();
                randoUi.page = RandoPage::Error;
            } else {
                randoUi.page = RandoPage::Generating;
                randoUi.lastPercent = ~0u;
                randoUi.lastStatus[0] = 0;
                for (int i = 0; i < 3; ++i) setRowText(i, "");
            }
            return true;
        default:
            closeWindow();
            return true;
        }
    }

    if (randoUi.page == RandoPage::Runs) {
        const int count = int(host::runCount());
        const int active = host::activeRunIndex();
        if (count == 0) {
            setHeaderText("Saved Runs   No seeds yet");
            { const char* one[3] = {"No saved runs", "", ""}; showRows(one, -1); }
            if (pressedB || pressedA) { randoUi.page = RandoPage::Main; randoUi.row = 4; randoUi.scroll = 0; }
            return true;
        }
        if (up || left) { randoUi.row = (randoUi.row + count - 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        if (down || right) { randoUi.row = (randoUi.row + 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        clampScroll(count);
        char names[3][64] = {};
        const char* visible[3] = {"", "", ""};
        for (int i = 0; i < 3; ++i) {
            const int index = randoUi.scroll + i;
            if (index < count) {
                std::snprintf(names[i], sizeof(names[i]), "%s%.14s",
                              index == active ? "*" : "", host::runName(unsigned(index)));
                visible[i] = names[i];
            }
        }
        setHeaderText("Saved Runs   A:Use  B:Back");
        showRows(visible, randoUi.row - randoUi.scroll);
        if (pressedB) { mDoAud_seStart(Z2SE_SY_MENU_BACK, NULL, 0, 0); randoUi.page = RandoPage::Main; randoUi.row = 2; randoUi.scroll = 0; return true; }
        if (pressedA) {
            mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
            if (host::activateRun(unsigned(randoUi.row)) && dusk::rando::reloadSelection()) {
                closeWindow();
                randoUiReloadCard();
            } else {
                randoUi.page = RandoPage::Error;
            }
        }
        return true;
    }

    if (randoUi.page == RandoPage::Settings) {
        const int groups = int(host::settingsGroupCount());
        const bool seedRowNow = randoUi.group == 0 && randoUi.row == 0;
        if (pressedX && !seedRowNow && groups > 0) {
            randoUi.group = (randoUi.group + 1) % groups;
            randoUi.row = 0;
            randoUi.scroll = 0;
            mDoAud_seStart(Z2SE_SY_MENU_CHANGE_WINDOW, NULL, 0, 0);
        }
        const int count = settingsCount(randoUi.group);
        if (count <= 0) {
            randoUi.page = RandoPage::Main;
            return true;
        }
        if (up) { randoUi.row = (randoUi.row + count - 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        if (down) { randoUi.row = (randoUi.row + 1) % count; mDoAud_seStart(Z2SE_SY_MENU_CURSOR_COMMON, NULL, 0, 0); }
        clampScroll(count);
        const bool seedRow = randoUi.group == 0 && randoUi.row == 0;
        const int dataRow = randoUi.group == 0 ? randoUi.row - 1 : randoUi.row;
        if (pressedA && seedRow) {
            SwkbdState keyboard;
            swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 40);
            swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
            swkbdSetHintText(&keyboard, "Seed name");
            swkbdSetInitialText(&keyboard, host::seedName());
            char value[161]{};
            if (swkbdInputText(&keyboard, value, sizeof(value)) == SWKBD_BUTTON_CONFIRM) {
                host::setSeed(value);
                mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
            }
        } else if (pressedX && seedRow) {
            host::randomSeed();
            mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
        } else if ((pressedA || right || left) && !seedRow) {
            const int direction = (left || (pressedA && !right)) ? -1 : 1;
            host::settingsCycle(unsigned(randoUi.group), unsigned(dataRow), direction);
            mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
            randoUi.lastMode[0] = 0;
        } else if (pressedY && !seedRow) {
            host::settingsResetRow(unsigned(randoUi.group), unsigned(dataRow));
            mDoAud_seStart(Z2SE_SY_OPTION_SWITCH, NULL, 0, 0);
            randoUi.lastMode[0] = 0;
        }
        if (pressedB) {
            host::settingsCommit();
            mDoAud_seStart(Z2SE_SY_MENU_BACK, NULL, 0, 0);
            randoUi.page = RandoPage::Main;
            randoUi.row = 3;
            randoUi.scroll = 0;
            randoUi.lastMode[0] = 0;
            return true;
        }
        char rowText[3][64] = {};
        const char* visible[3] = {"", "", ""};
        for (int i = 0; i < 3; ++i) {
            const int index = randoUi.scroll + i;
            if (index < count) {
                if (randoUi.group == 0 && index == 0) {
                    std::snprintf(rowText[i], sizeof(rowText[i]), "Seed: %.18s", host::seedName());
                } else {
                    const unsigned row = unsigned(randoUi.group == 0 ? index - 1 : index);
                    const char* name = host::settingsRowName(unsigned(randoUi.group), row);
                    const char* value = host::settingsRowValue(unsigned(randoUi.group), row);
                    std::snprintf(rowText[i], sizeof(rowText[i]), "%.12s: %.7s", name, value);
                }
                visible[i] = rowText[i];
            }
        }
        char header[64];
        if (seedRow)
            std::snprintf(header, sizeof(header), "Seed: %s  A:Edit X:Rnd", host::seedName());
        else
            std::snprintf(header, sizeof(header), "%s  X:Cat Y:Rst",
                          host::settingsGroupName(unsigned(randoUi.group)));
        setHeaderText(header);
        showRows(visible, randoUi.row - randoUi.scroll);
        return true;
    }

    return false;
}
#endif
