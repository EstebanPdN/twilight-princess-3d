#pragma once
// A helper thread on core 3 for work the game thread hands over and collects
// later in the same picture (the dark mist's particles,
// d_kankyo_rain.cpp). One job at a time: the game thread posts it, goes on,
// and waits for it where it needs the result. The thread runs below the
// audio mixer's priority on core 3 (audio_ndsp.cpp), so the mixer's blocks
// come first; core 3 held only the mixer before (about a quarter of it in
// the slow rooms). A job reads what the game thread does not write until it
// collects the job, and writes only its own result; it runs with the game
// thread's FPSCR (the same float rounding and flush modes).
#include <cstdint>
namespace dusk::native::side {
// Once, from the game thread after start-up. False: no thread (post refuses
// and the caller does the work itself).
bool start();
bool ready();
// Game thread: the last job still runs (its argument is still being read).
bool busy();
// Game thread. False: no thread, or the last job still runs (nothing posted).
bool post(void (*job)(void*),void* argument);
// Game thread: until the posted job has ended (at once if none). The system
// ticks waited are added to `waited` when given.
void wait(std::uint64_t* waited=nullptr);
}
