#ifndef JUTGRAPHFIFO_H
#define JUTGRAPHFIFO_H

#include <gx.h>

#include "JSystem/JKernel/JKRHeap.h"
#if defined(DUSK_PICA_GAME_DRAW)
#include "helpers/native_texobj.h"
// Native build: there is no GX FIFO. The PICA command lists belong to the
// native engine (the platform frame); the GPU is idle for JSystem whenever
// the game thread runs.
#define JUT_NATIVE_FIFO 1
#endif

/**
 * @ingroup jsystem-jutility
 *
 */
class JUTGraphFifo {
public:
    JUTGraphFifo(u32);

    virtual ~JUTGraphFifo();

    static bool* getGpStatus() {
#if defined(JUT_NATIVE_FIFO)
        mGpStatus[0] = false;
        mGpStatus[1] = true;
        mGpStatus[2] = true;
        mGpStatus[3] = true;
        mGpStatus[4] = false;
#else
        GXGetGPStatus((GXBool*)&mGpStatus[0], (GXBool*)&mGpStatus[1], (GXBool*)&mGpStatus[2],
                      (GXBool*)&mGpStatus[3], (GXBool*)&mGpStatus[4]);
#endif
        return mGpStatus;
    }

    static bool isGPActive() {
        getGpStatus();
        return mGpStatus[2] == false;
    }

    void save() {
#if !PLATFORM_SHIELD && !defined(JUT_NATIVE_FIFO)
        GXSaveCPUFifo(this->mFifo);
#endif
    }

    static DUSK_GAME_DATA JUTGraphFifo* sCurrentFifo;
    static DUSK_GAME_DATA bool mGpStatus[5];

private:
    /* 0x04 */ GXFifoObj* mFifo;
    /* 0x08 */ void* mBase;
    /* 0x0C */ u32 mSize;
    /* 0x10 */ u8 field_0x10[0xC];
};

inline JUTGraphFifo* JUTCreateFifo(u32 bufSize) { return JKR_NEW JUTGraphFifo(bufSize); }

#endif /* JUTGRAPHFIFO_H */
