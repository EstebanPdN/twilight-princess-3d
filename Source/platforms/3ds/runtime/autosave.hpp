#pragma once
#include "card_batch.hpp"
#include <atomic>

namespace dusk::native::autosave {
// Game thread only. Only leaving file select for play arms a session; direct
// stage entry and test loadouts initialize an unbound save instead.
inline bool playing, manual, areaHandled;
// The worker reports success only after the SD read-back.
inline std::atomic<int> result{}; // 1 saved, -1 failed
void enterArea();
void trigger();
}
