#pragma once
#include <dolphin/types.h>

namespace dusk::native {
// One save of the game is four to seven card writes, and each of them replaces the whole container on
// the SD card. In a batch they only change the copy in memory, and commit() replaces the container
// once: the card holds the save before or the new one, never a part of it.
// A batch that ends without commit() leaves the card as it was. One batch at a time, on one thread.
class CardBatch {
public:
    CardBatch();
    ~CardBatch();
    CardBatch(const CardBatch&) = delete;
    CardBatch& operator=(const CardBatch&) = delete;
    // Only the file selected for play, never a different mount or the tour card.
    bool beginAutoSave();
    // CARD_RESULT_READY only when the container on the SD card is the new one.
    s32 commit();
private:
    bool automatic = false;
};
void selectAutoSaveCard();
// Once, after a start that had to load the copy before the last save: the save itself was damaged or missing.
bool takeOlderSaveLoaded();
}
