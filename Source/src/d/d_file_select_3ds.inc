#include "../../platforms/3ds/runtime/save_tools.hpp"
#include "../../platforms/3ds/runtime/player_options.hpp"
#include "JSystem/J2DGraph/J2DOrthoGraph.h"
#include "JSystem/J2DGraph/J2DPrint.h"
#if defined(DUSK_RANDO)
#include "helpers/rando.h"
#endif

namespace {
using SaveMenu = dusk::native::saves::Menu;
SaveMenu saveTools;
bool showSaveTools;

bool allowSaveTools() {
#if defined(DUSK_RANDO)
    if (dusk::rando::race()) return false;
#endif
    return !dusk::native::prefs::speedrunActive && !dComIfGs_getNoFile();
}

// Same font, dark plate and gold selection as the native Options pages.
// This pass is above the file panes but below the game's fade to black.
void drawSaveTools() {
    if (!showSaveTools) return;
    using Editor = dusk::native::saves::Editor;
    auto& menu = saveTools;
    const bool hint = menu.state == SaveMenu::closed;
    const bool editing = menu.state == SaveMenu::editing;
    const JUtility::TColor gold(255, 211, 77, 255), ivory(232, 224, 200, 255);
    dComIfGp_getCurrentGrafPort()->setPort();
    if (hint) {
        J2DFillBox(32, 411, 150, 29, JUtility::TColor(22, 18, 13, 220));
    } else {
        J2DFillBox(38, 36, 532, 376, JUtility::TColor(146, 121, 76, 255));
        J2DFillBox(40, 38, 528, 372, JUtility::TColor(22, 18, 13, 250));
        if (editing || menu.state == SaveMenu::actions)
            J2DFillBox(50, 94 + 30 * (editing ? menu.row : menu.action), 508, 29, JUtility::TColor(92, 73, 33, 255));
    }
    J2DPrint print(mDoExt_getMesgFont(), gold, gold);
    print.setFontSize(17, 20);
    if (hint) {
        print.print(43, 432, 255, "X  Save tools");
        return;
    }
    const auto ink = [&](bool lit) {
        print.setCharColor(lit ? gold : ivory);
        print.setGradColor(lit ? gold : ivory);
    };
    const auto line = [&](int x, int y, const char* value) {
        // Do not interpret control sequences in imported names as J2D markup.
        char clean[64];
        std::snprintf(clean, sizeof clean, "%.63s", value);
        for (char* p = clean; *p; ++p) if (u8(*p) < 32 || u8(*p) == 127) *p = '?';
        print.print(x, y, 255, "%s", clean);
    };
    if (editing) {
        const auto& page = Editor::pages[menu.page];
        print.print(60, 72, 255, "Log %d   %s", menu.selected + 1, page.name);
        print.print(450, 72, 255, "%d / %d", menu.page + 1, int(std::size(Editor::pages)));
        for (int i = 0; i < page.rows; ++i) {
            const auto field = menu.editor.field(menu.page, i);
            ink(i == menu.row);
            line(65, 116 + 30 * i, field.label);
            line(335, 116 + 30 * i, field.value);
        }
        ink(true);
        if (menu.page == 10) print.print(60, 355, 255, "Area %d (change on Area flags)", menu.editor.area);
        print.print(60, 379, 255, "L / R  Page       X  Step: %d", menu.step);
        line(60, 401, "Left / Right  Change      A  Apply      B  Discard");
        return;
    }
    print.print(60, 72, 255, "Save tools     Quest log %d", menu.selected + 1);
    if (menu.made) print.print(389, 72, 255, "Backup %02d", menu.made);
    if (menu.state == SaveMenu::actions) {
        for (int i = 0; i < (menu.imports ? SaveMenu::actionCount : SaveMenu::import); ++i) {
            ink(i == menu.action);
            line(65, 116 + 30 * i, SaveMenu::labels[i]);
            if (i == SaveMenu::restore || i == SaveMenu::removeCopy)
                print.print(410, 116 + 30 * i, 255, "< %02d >", menu.slot);
        }
        ink(true);
        if (menu.message) line(60, 312, menu.message);
        line(60, 390, "A  Select     Left / Right  Backup     B  Back");
    } else if (menu.state == SaveMenu::confirm) {
        line(60, 124, SaveMenu::labels[menu.action]);
        ink(false);
        if (menu.action == SaveMenu::removeCopy) print.print(60, 170, 255, "Permanently delete backup %02d?", menu.slot);
        else if (menu.action == SaveMenu::backup) line(60, 170, "Export all logs to a free backup slot?");
        else {
            if (menu.action == SaveMenu::edit) line(60, 170, "Apply edits? Progression may break.");
            if (menu.action == SaveMenu::clear) line(60, 170, "Erase ALL three quest logs?");
            if (menu.action == SaveMenu::restore) print.print(60, 170, 255, "Replace ALL logs with backup %02d?", menu.slot);
            if (menu.action == SaveMenu::import) line(60, 170, "Replace ALL logs with import.gci?");
            line(60, 205, "A separate backup will be made first.");
        }
        ink(true);
        line(60, 390, "X  Confirm      B  Cancel");
    } else if (menu.state == SaveMenu::saving) {
        line(60, 180, "Saving. Keep the power on.");
    } else {
        line(60, 180, menu.message);
        line(60, 390, "A / B  Return to file select");
    }
    if (!menu.preview.data.empty()) {
        const auto* data = menu.preview.data.data() + 0x4008;
        ink(false);
        for (int i = 0; i < SAVEDATA_NUM; ++i) {
            dSv_player_c p;
            std::memcpy(&p, data + i * SAVEDATA_SIZE, sizeof p);
            const char* name = p.mPlayerInfo.mPlayerName;
            line(65 + i * 165, 340, *name ? name : "Empty");
        }
    }
}
} // namespace
