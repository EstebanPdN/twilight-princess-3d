#pragma once
#include "../gameplay_option.h"

namespace dusk::options {
inline constexpr Option enableMirrorMode{native::prefs::mirrorSlot,
    {"Mirror Mode (Wii)", "Spiegelmodus (Wii)", "Mode miroir (Wii)", "Modo espejo (Wii)", "Specchio (Wii)"}};
}
