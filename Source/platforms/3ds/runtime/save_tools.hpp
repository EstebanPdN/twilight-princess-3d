#pragma once
#include "save_archive.hpp"
#include "save_editor.hpp"
#include "m_Do/m_Do_MemCard.h"
#include "m_Do/m_Do_MemCardRWmng.h"

namespace dusk::native::saves {
// Game thread only. No write to the file-select buffer before the separate
// confirmation button, validation against the mounted card and a read-back of
// an independent backup. The normal card controller commits the staged logs.
struct Menu {
    enum State { closed, actions, editing, confirm, saving, result } state = closed;
    enum Action { edit, backup, restore, removeCopy, clear, import, actionCount };
    static constexpr const char* labels[] = {"Edit selected log", "Export new backup", "Restore backup",
        "Delete backup", "Clear all three logs", "Import GCI"};
    struct Input { int vertical, horizontal, shoulder; bool a, b, x; };
    Editor editor;
    int action = 0, slot = 1, selected = 0, page = 0, row = 0, step = 1, made = 0;
    bool imports = false;
    archive::Snapshot preview;
    const char* message = nullptr;

    static u8* checked(archive::Snapshot& file) {
        auto* data = mDoMemCdRWm_CheckedLogs(file.data.data(), file.data.size());
        if (data) for (int i = 0; i < SAVEDATA_NUM; ++i)
            if (!Editor::safe(data + i * SAVEDATA_SIZE)) return nullptr;
        return data;
    }
    void open(int log) {
        selected = log;
        action = edit;
        state = actions;
        imports = archive::acceptsImports();
        message = nullptr;
        made = 0;
    }
    void close() {
        state = closed;
        preview = {};
    }
    void browse() {
        preview = {};
        message = nullptr;
        if (action == restore || action == removeCopy || action == import) {
            preview = archive::read(action == import ? archive::inbox : slot);
            if (!checked(preview)) {
                preview = {};
                message = "Missing, incompatible or damaged GCI";
            }
        }
    }
    void finish(bool success) {
        message = success ? "Saved. Original backed up." : "Write failed. Reloading card.";
        state = result;
    }
    // True means the caller must issue one ordinary dataSave() now.
    bool move(Input key, u8* logs, bool populated) {
        if (key.b) {
            if (state == actions) close();
            else if (state == confirm && action == edit) state = editing;
            else { state = actions; browse(); }
            return false;
        }
        if (state == actions) {
            if (key.vertical || key.horizontal) {
                const int n = imports ? actionCount : import;
                if (key.vertical) action = (action + key.vertical + n) % n;
                else if (action == restore || action == removeCopy)
                    slot = (slot - 1 + key.horizontal + archive::count) % archive::count + 1;
                else return false;
                made = 0;
                browse();
            } else if (key.a) {
                if (action == edit) {
                    if (!populated) { message = "Select an existing quest log"; return false; }
                    for (int i = 0; i < SAVEDATA_NUM; ++i) {
                        auto* log = logs + i * SAVEDATA_SIZE;
                        if (!mDoMemCdRWm_TestCheckSumGameData(log) || !Editor::safe(log)) {
                            message = "Check damaged logs before editing";
                            return false;
                        }
                    }
                    editor.begin(logs, selected);
                    page = row = 0;
                    step = 1;
                    state = editing;
                } else {
                    if ((action == restore || action == removeCopy || action == import) && preview.data.empty()) return false;
                    state = confirm;
                }
                message = nullptr;
                made = 0;
            }
            return false;
        }
        if (state == editing) {
            const int n = Editor::pages[page].rows;
            if (key.shoulder) {
                constexpr int total = int(std::size(Editor::pages));
                page = (page + key.shoulder + total) % total;
                row = 0;
                step = 1;
            } else if (key.vertical) row = (row + key.vertical + n) % n;
            else if (key.horizontal) editor.field(page, row, key.horizontal * step);
            else if (key.x) step = step == 100000 ? 1 : 10 * step;
            else if (key.a && std::memcmp(&editor.draft, logs + selected * SAVEDATA_SIZE, sizeof editor.draft))
                state = confirm;
            return false;
        }
        if (state != confirm || !key.x) return false;
        state = actions;
        if (action == removeCopy) {
            const bool ok = archive::erase(slot, preview);
            preview = {};
            message = ok ? "Backup deleted" : "Delete failed or file changed";
            return false;
        }
        auto current = archive::read(archive::active);
        const auto* loaded = checked(current);
        if (!loaded || std::memcmp(logs, loaded, SAVEFILE_SIZE)) {
            message = "Save changed or invalid. Reload card.";
            state = result;
            return false;
        }
        if (action == restore || action == import) {
            const auto source = archive::read(action == import ? archive::inbox : slot);
            if (source.time != preview.time || source.data != preview.data) {
                preview = {};
                message = "Source changed. Select again.";
                return false;
            }
        }
        made = archive::create(current);
        if (!made) {
            message = "Backup failed. Check SD and free slots.";
            return false;
        }
        if (action == backup) {
            message = "Backup saved and verified";
            return false;
        }
        if (action == edit) {
            std::memcpy(logs + selected * SAVEDATA_SIZE, &editor.draft, sizeof editor.draft);
            mDoMemCdRWm_SetCheckSumGameData(logs, selected);
        } else if (action != clear) {
            std::memcpy(logs, checked(preview), SAVEFILE_SIZE);
        }
        preview = {};
        state = saving;
        return true;
    }
};
} // namespace dusk::native::saves
