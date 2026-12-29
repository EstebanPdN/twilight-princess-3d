#pragma once
#include "pad_mapping.hpp"
#include "player_options.hpp"

namespace dusk::native {
// PADRead publishes filtered physical keys before JUT merges ZL/ZR into Z.
// Track edges at the simulation tick rate, including while menus own input.
struct ActionBindings {
    u32 keys = 0, previous = 0;
    bool firstPerson = false, map = false, minimap = false;

    void update(const prefs::Settings& s, bool playable, u32& held, u32& pressed) {
        const u32 down = keys & ~previous;
        previous = keys;
        firstPerson = map = minimap = false;
        if (!playable || (keys & nativeSelect)) return;

        // TP4 Buttons order. The menu and SD reader reject conflicting keys.
        constexpr u32 hid[] = {0, nativeZL, nativeZR, nativeLeft, nativeRight, nativeUp, nativeDown};
        constexpr u32 pad[] = {0, PAD_TRIGGER_Z, PAD_TRIGGER_Z, PAD_BUTTON_LEFT, PAD_BUTTON_RIGHT,
                               PAD_BUTTON_UP, PAD_BUTTON_DOWN};
        const u32 claimed = pad[s.firstPersonButton] | pad[s.midnaButton] | pad[s.mapButton] |
                            pad[s.minimapButton] | pad[s.pauseButton];
        if (!claimed) return;
        held &= ~claimed;
        pressed &= ~claimed;
        firstPerson = down & hid[s.firstPersonButton];
        map = down & hid[s.mapButton];
        minimap = down & hid[s.minimapButton];

        if (s.midnaButton || (claimed & PAD_TRIGGER_Z)) {
            // With no explicit Midna binding, keep the unassigned Z shoulder.
            const u32 z = s.midnaButton ? hid[s.midnaButton] :
                (nativeZL | nativeZR) & ~(hid[s.firstPersonButton] | hid[s.mapButton] |
                                         hid[s.minimapButton] | hid[s.pauseButton]);
            held = (held & ~PAD_TRIGGER_Z) | ((keys & z) ? PAD_TRIGGER_Z : 0);
            pressed = (pressed & ~PAD_TRIGGER_Z) | ((down & z) ? PAD_TRIGGER_Z : 0);
        }
        // Add pause after JUT's physical reset check. START always works.
        if (keys & hid[s.pauseButton]) held |= PAD_BUTTON_START;
        if (down & hid[s.pauseButton]) pressed |= PAD_BUTTON_START;
    }
};
inline ActionBindings actions;
}
