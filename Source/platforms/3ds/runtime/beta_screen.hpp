#pragma once
#include <cstdint>
namespace dusk::native {
#if defined(DUSK_GAME_DIAGNOSTICS) && !defined(DUSK_PICA_GAME_DRAW)
constexpr bool betaScreenEnabled() { return false; }
inline void startBetaScreen() {}
inline void updateBetaScreen(float, int) {}
inline void touchBetaScreen(unsigned, unsigned, bool) {}
inline void betaDumpNumber(unsigned) {}
inline void betaDumpProgress(std::uint64_t, std::uint64_t) {}
inline void betaDumpFinished(int) {}
inline void showPreparing(unsigned) {}
inline void endPreparing() {}
inline void showDiscError(bool) {}
constexpr bool discErrorShown() { return false; }
#else
bool betaScreenEnabled();
void startBetaScreen(bool titleTrial=false);
void updateBetaScreen(float frameMs, int speed);
void touchBetaScreen(unsigned x, unsigned y, bool allowDump);
void betaDumpNumber(unsigned number);
void betaDumpProgress(std::uint64_t done, std::uint64_t total);
// outcome: 0 saved, 1 cancelled, 2 failed.
void betaDumpFinished(int outcome);
// While data.twilight is copied, before the game starts (data_contiguous.cpp): of 100.
void showPreparing(unsigned percent);
void endPreparing();
// Game thread, while the game stands still because the SD card does not answer
// or data.twilight is damaged (d_error_msg.cpp, disc_wait.cpp): the message keeps
// the lower screen until it is taken off. Asking again for what is shown costs
// nothing.
void showDiscError(bool on);
bool discErrorShown();
#endif
}
