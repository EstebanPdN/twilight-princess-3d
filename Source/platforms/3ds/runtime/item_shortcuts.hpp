#pragma once
#include <cstdint>
namespace dusk::companion {
// ZR always remains the original Z. If a shortcut is available, a solitary
// ZL tap sends Z on release. A chord owns its face button until key-up.
struct ItemShortcuts {
    bool previousZL{}, modifier{}, used{};
    unsigned previousFace{}, captured{}, active{};
    struct Output { unsigned suppressed, slots; bool hideZL, tap; };
    Output update(bool zl, unsigned face, bool gameplay, unsigned available) {
        captured &= face;
        active &= captured;
        if (zl && !previousZL && gameplay && available && !(previousFace & face)) {
            modifier = true;
            used = false;
        }
        const bool tap = modifier && !zl && !used && gameplay;
        if (modifier && !gameplay) { used = true; active = 0; }
        if (modifier && zl && gameplay) {
            const unsigned pressed = face & ~previousFace;
            captured |= pressed;
            if (pressed) used = true;
            if (!active && (pressed & available)) active = (pressed & available & 1) ? 1 : 2;
        }
        previousFace = face;
        previousZL = zl;
        if (!zl) { modifier = false; active = 0; }
        return {captured,active,modifier,tap};
    }
};
}
