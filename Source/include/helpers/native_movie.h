#pragma once
#include <cstdint>
// Interface used by the original movie actor and title transition.
namespace dusk::native::movie {
void configure(bool enabled);
bool enabled();
bool open(const char* path,const unsigned short* volumeTable);
int play();
int pause();
void stop();
void finish();
void setVolume(float fraction);
std::uint32_t total();
unsigned retraceInterval(unsigned requested);
// A film is running: it follows its sound, and may ask for a picture one
// refresh after the last (no refresh lock then).
bool playing();
#if defined(DUSK_GAME_DIAGNOSTICS)
std::uint32_t displayedFrame();
void markSubmission(unsigned picture);
#endif
std::uint32_t remaining();
int draw(); // -1 waiting, -2 failed, otherwise the displayed frame
void beginFrame();
bool shutdown();
}
