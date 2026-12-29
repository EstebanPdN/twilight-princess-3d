#pragma once
#include "../gameplay_option.h"

namespace dusk::options {
inline constexpr Option speedrunMode{native::prefs::speedrunSlot,
    {"Speedrun (relaunch)", "Speedrun (Neustart)", "Speedrun (relancer)", "Speedrun (reinicio)", "Speedrun (riavvio)"}};
}
