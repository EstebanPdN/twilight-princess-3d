#pragma once
// The game thread writes the mapped PAD sample before the camera update.
// Record the input that survived steering, door suppression and axis mapping.
namespace dusk::native {
struct ReplayPad { int x,y,cx,cy; unsigned buttons; };
inline ReplayPad replayPad{};
}
