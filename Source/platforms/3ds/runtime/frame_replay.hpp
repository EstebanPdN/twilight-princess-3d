#pragma once
#include <cstdint>
namespace dusk::native::presentation {
// Same-frame command lifetime. The second rendering reuses a finished
// command arena only before any game resource can be collected or reused.
void startReplay(std::uint32_t* base, unsigned words);
void cancelReplay();
bool sealReplay();
// The picture begun for two images lost its replay: a full table or command arena,
// not merely nothing that moved.
bool replayLost();
bool renderCurrent();
void rememberUniforms(std::uint32_t* mid,const std::uint32_t* current,unsigned words);
}
