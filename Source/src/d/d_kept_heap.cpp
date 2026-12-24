#include "d/dolzel.h" // IWYU pragma: keep

#include "d/d_kept_heap.h"
#include "../../platforms/3ds/native/free_reserve.hpp"
#include "JSystem/JKernel/JKRArchive.h"
#include "JSystem/JKernel/JKRExpHeap.h"
#include "JSystem/JKernel/JKRSolidHeap.h"
#include "m_Do/m_Do_ext.h"
#include <cstring>

#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
static unsigned sMode;

void dKeptHeap_setMode(unsigned i_mode) {
    sMode = i_mode;
}
#endif

bool dKeptHeap_c::create(u32 i_size) {
    JKRHeap* game = mDoExt_getGameHeap();
    mpHeap = NULL;
    mPartNum = 0;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (sMode == 1) {
        return false;
    }
#endif
    if (game->getFreeSize() >= i_size + 0x1000 &&
        game->getTotalFreeSize() >= i_size + dusk::pica::freeReserve(game->getSize()) + 0x1000)
    {
        mpHeap = JKRSolidHeap::create(i_size, game, false);
    }
    return mpHeap != NULL;
}

void dKeptHeap_c::destroy() {
    if (mpHeap != NULL) {
        mDoExt_destroySolidHeap(mpHeap);
        mpHeap = NULL;
    }
}

JKRHeap* dKeptHeap_c::getHeap() const {
    return mpHeap;
}

bool dKeptHeap_c::holds(const void* i_address) const {
    return i_address >= mpHeap->getStartAddr() && i_address < mpHeap->getEndAddr();
}

bool dKeptHeap_c::isKeptFile(JKRArchive* i_archive, u32 i_index, bool i_imagesOnly) const {
    if (!i_archive->isFileEntry(i_index)) {
        return false;
    }
    const char* name = i_archive->mStringTable + i_archive->findIdxResource(i_index)->getNameOffset();
    const size_t length = strlen(name);
    const char* type = length < 4 ? "" : name + length - 4;
    return i_imagesOnly ? strcmp(type, ".bti") == 0 : strcmp(type, ".blo") != 0;
}

bool dKeptHeap_c::readFiles(JKRArchive* i_archive, bool i_imagesOnly) {
    JKRHeap* heap = i_archive->mHeap;
    bool all = true;
    i_archive->mHeap = mpHeap;
    for (u32 i = 0; i < i_archive->countFile(); i++) {
        if (isKeptFile(i_archive, i, i_imagesOnly)) {
            all &= holds(i_archive->getIdxResource(i));
        }
    }
    i_archive->mHeap = heap;
    return all;
}

void dKeptHeap_c::detachFiles(JKRArchive* i_archive, bool i_imagesOnly) {
    for (u32 i = 0; i < i_archive->countFile(); i++) {
        if (isKeptFile(i_archive, i, i_imagesOnly)) {
            void* file = i_archive->getIdxResource(i);
            if (holds(file)) {
                i_archive->detachResource(file);
            }
        }
    }
}

void dKeptHeap_c::begin() {
    // Lines of the data cache of its own, 32 bytes each.
    mPart[mPartNum].mpObjects = (u8*)mpHeap->alloc(0x20, 0x20);
}

bool dKeptHeap_c::keep() {
    Part& part = mPart[mPartNum];
    const u8* end = (u8*)mpHeap->alloc(0x20, 0x20);
    if (part.mpObjects == NULL || end == NULL) {
        return false;
    }
    part.mSize = end - part.mpObjects;
    part.mpCopy = (u8*)mpHeap->alloc(part.mSize, 0x20);
    if (part.mpCopy == NULL) {
        return false;
    }
    memcpy(part.mpCopy, part.mpObjects, part.mSize);
    mPartNum++;
    return true;
}

void dKeptHeap_c::finish() {
    mDoExt_adjustSolidHeap(mpHeap);
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (sMode == 2) {
        mSum = getSum();
    }
#endif
}

void dKeptHeap_c::renew(int i_part) {
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if (sMode == 2) {
        OSReport("Native kept heap: part %d, files and copies %s\n", i_part,
                 getSum() == mSum ? "as made" : "CHANGED");
    }
#endif
    const Part& part = mPart[i_part];
    memcpy(part.mpObjects, part.mpCopy, part.mSize);
}

u32 dKeptHeap_c::getSize() const {
    u32 size = 0;
    for (int i = 0; i < mPartNum; i++) {
        size += mPart[i].mSize;
    }
    return size;
}

u32 dKeptHeap_c::getSum() const {
    u32 sum = 0x811C9DC5;
    int part = 0;
    for (const u32* word = (u32*)mpHeap->getStartAddr(); word < mpHeap->getEndAddr(); word++) {
        if (part < mPartNum && word == (u32*)mPart[part].mpObjects) {
            word = (u32*)mPart[part++].mpCopy;
        }
        sum = (sum ^ *word) * 0x01000193;
    }
    return sum;
}
