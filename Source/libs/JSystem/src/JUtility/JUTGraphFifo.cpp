#include "JSystem/JSystem.h" // IWYU pragma: keep

#include "JSystem/JUtility/JUTGraphFifo.h"
#include "JSystem/JKernel/JKRHeap.h"
#include <stdint.h>

static bool data_804514B8;

DUSK_GAME_DATA JUTGraphFifo* JUTGraphFifo::sCurrentFifo;

#if defined(JUT_NATIVE_FIFO)
JUTGraphFifo::JUTGraphFifo(u32 size) {
    mSize = ROUND(size, 0x20);
    mFifo = NULL;
    mBase = NULL;
    if (!data_804514B8) {
        data_804514B8 = true;
        sCurrentFifo = this;
    }
}
#else
JUTGraphFifo::JUTGraphFifo(u32 size) {
    mSize = ROUND(size, 0x20);
    if (data_804514B8) {
        u32 fifoSize = sizeof(GXFifoObj);
        mFifo = (GXFifoObj*)JKRAllocFromSysHeap(fifoSize + mSize, 32);
        mBase = (u8*)mFifo + fifoSize;
        GXInitFifoBase(mFifo, mBase, mSize);
        GXInitFifoPtrs(mFifo, mBase, mBase);
    } else {
        mBase = JKRAllocFromSysHeap(mSize + 0xA0, 32);
        mBase = (void*)ALIGN_NEXT((uintptr_t)mBase, 0x20);
        mFifo = GXInit(mBase, mSize);
        GXSetColorUpdate(GX_ENABLE);
        data_804514B8 = true;
        sCurrentFifo = this;
    }
}
#endif

DUSK_GAME_DATA bool JUTGraphFifo::mGpStatus[5];

JUTGraphFifo::~JUTGraphFifo() {
    sCurrentFifo->save();

    while (isGPActive()) {
        // nop
    }

    if (sCurrentFifo == this) {
        sCurrentFifo = NULL;
    }
#if !defined(JUT_NATIVE_FIFO)
    JKRFreeToSysHeap(mBase);
#endif
}
