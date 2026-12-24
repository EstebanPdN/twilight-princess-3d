#ifndef _DOLPHIN_THP_H_
#define _DOLPHIN_THP_H_

#include <dolphin/types.h>

#ifdef __cplusplus
extern "C" {
#endif

BOOL THPInit(void);
#if defined(DUSK_TARGET_3DS)
// Native movie reader. Output is three consecutive GX I8 planes (4:2:0).
s32 THPVideoDecodeSized(const u8* file, u32 bytes, u8* planes, u32 capacity, u16 width, u16 height);
#endif
s32 THPVideoDecode(const void* file, void* tileY, void* tileU, void* tileV, void* work /* unused */);
u32 THPAudioDecode(s16* audioBuffer, const u8* audioFrame, s32 flag);

#ifdef __cplusplus
}
#endif

#endif // _DOLPHIN_THP_H_
