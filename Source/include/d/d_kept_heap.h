#ifndef D_D_KEPT_HEAP_H
#define D_D_KEPT_HEAP_H

#include "dolphin/types.h"

class JKRArchive;
class JKRHeap;
class JKRSolidHeap;

// Objects that the game makes anew again and again, made only once: what they
// are when they have just been made is copied, and renew() puts it back in
// place, so that every pointer among them holds. They are made in parts, each
// put back by itself. Nothing else may be allocated here, and a free does
// nothing, as in every solid heap.
class dKeptHeap_c {
public:
    enum { PART_MAX_e = 12 };

    bool create(u32 i_size);  // in the game heap; false: too little of it is left
    void destroy();

    // The files of i_archive but its layouts, which are needed only while the
    // objects are made: in this heap instead of in the archive's, which gives
    // them back when it is told to remove what it has loaded. i_imagesOnly: the
    // animations belong to others, who read them for themselves.
    bool readFiles(JKRArchive* i_archive, bool i_imagesOnly = false);  // false: one is in use
    void detachFiles(JKRArchive* i_archive, bool i_imagesOnly = false);

    void begin();  // what is made from here on
    bool keep();   // ... to here is the next part; false: no room for its copy
    void finish();  // all of them are made: the rest goes back to the game heap
    void renew(int i_part = 0);

    JKRHeap* getHeap() const;
    u32 getSize() const;  // of the parts
    u32 getSum() const;   // of the files and the copies, which nobody writes

private:
    bool holds(const void* i_address) const;
    bool isKeptFile(JKRArchive* i_archive, u32 i_index, bool i_imagesOnly) const;

    struct Part {
        u8* mpObjects;
        u8* mpCopy;
        u32 mSize;
    };

    JKRSolidHeap* mpHeap;
    Part mPart[PART_MAX_e];
    int mPartNum;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    u32 mSum;
#endif
};

// prompt-mode.txt: 0 as shipped, 1 nothing is kept, 2 kept, and the files and
// copies checked at every use.
void dKeptHeap_setMode(unsigned i_mode);

#endif /* D_D_KEPT_HEAP_H */
