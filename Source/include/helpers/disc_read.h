#pragma once
#include <dolphin/dvd.h>
// The disc of this port is a file on the SD card. The GameCube's drive kept a
// read it could not do, behind the game's disc error screen, until the disc
// was readable again; DVDReadPrio here gives up after its own attempts. These
// reads wait for the card, so no loader has to live with a failure and the
// game goes on from where it stood.
namespace dusk::native {
// A read that DVDReadPrio has just refused.
s32 waitForDisc(DVDFileInfo* info, void* output, s32 length, s32 offset, s32 priority);
// DVDReadPrio, but it returns only with the bytes, or with -3 (cancelled: the
// JKR readers give up) for a request that no card can answer.
inline s32 readDisc(DVDFileInfo* info, void* output, s32 length, s32 offset, s32 priority) {
    const s32 result = DVDReadPrio(info, output, length, offset, priority);
    return result >= 0 ? result : waitForDisc(info, output, length, offset, priority);
}
// From now on a thread of the second core reads and unpacks for the loaders that
// run on the caller's core (disc_reader.cpp). Without room for it they do it
// themselves, as before.
void startDiscReader();
// ARAM is memory of the console: where this part of it lies, or null when not
// all of it is there yet (runtime/aram.cpp keeps its end back). A load may put
// its bytes there itself.
void* aramMemory(u32 address, u32 length);
// The drive as the game has to see it: an error while a read waits, ready
// otherwise. DVDGetDriveStatus keeps an error nobody waits for any more, and a
// game that stands still reads nothing that would clear it.
s32 discStatus();
#if defined(DUSK_GAME_DIAGNOSTICS)
// The mixer, about the music that plays: its blocks that wait for the disc
// behind everything else, how many may before it stands still, and whether it
// already does (log line "Native music queue", disc.cpp).
void noteMusicQueue(unsigned waiting, unsigned limit, bool standsStill);
#endif
}
