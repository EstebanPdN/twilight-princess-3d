#pragma once
#if defined(DUSK_PICA_GAME_DRAW)
#include "options/enableMirrorMode.h"
#elif TARGET_PC && !defined(DUSK_TARGET_3DS)
#include "dusk/settings.h"
#endif

namespace dusk {
inline bool mirrorMode() {
#if defined(DUSK_PICA_GAME_DRAW)
    return options::enableMirrorMode;
#elif TARGET_PC && !defined(DUSK_TARGET_3DS)
    return getSettings().game.enableMirrorMode;
#else
    return false;
#endif
}

// World-relative angles and horizontal offsets only. Menu navigation stays raw.
template <class T> inline T mirrorX(T x) { return mirrorMode() ? -x : x; }
}
