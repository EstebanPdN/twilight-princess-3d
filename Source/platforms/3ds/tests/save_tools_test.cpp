// Synthetic quest logs only. Production GCI writer, checksums, menu and editor.
#include "global.h"
#include "../runtime/save_tools.hpp"
#include "../runtime/autosave.hpp"
#include <array>
#include <atomic>
#include <cassert>
#include <ctime>
#include <string_view>
static u32 s_visitedRoomGen;
#include "edit_methods.inc"
#include "sd_card_model.hpp"
extern "C" {
void OSReport(const char*, ...) {}
void OSInitMutex(OSMutex*) {}
void OSLockMutex(OSMutex*) {}
void OSUnlockMutex(OSMutex*) {}
}
#include "../runtime/card.cpp"
static void mDoMemCdRWm_BuildHeader(mDoMemCdRWm_HeaderData* p) { std::memset(p, 0x55, sizeof *p); }
#include "memcard_layout.inc"

using dusk::native::saves::Menu;
using dusk::native::saves::Editor;
namespace archive = dusk::native::archive;
using Logs = std::array<u8, SAVEFILE_SIZE>;
void store(Logs& logs, bool first) {
    dusk::native::CardBatch batch;
    CARDFileInfo file{};
    if (first) assert(CARDCreate(0, "gczelda2", CARD_FILE_SIZE, &file) == CARD_RESULT_READY);
    else assert(CARDOpen(0, "gczelda2", &file) == CARD_RESULT_READY);
    assert(mDoMemCdRWm_Store(&file, logs.data(), logs.size()) == CARD_RESULT_READY);
    assert(batch.commit() == CARD_RESULT_READY);
    CARDClose(&file);
}
int main() {
    static_assert(sizeof(dSv_save_c) == 0x958);
    Logs logs{};
    for (int i = 0; i < SAVEDATA_NUM; ++i) {
        auto* log = logs.data() + i * SAVEDATA_SIZE;
        dSv_player_c p;
        std::memset(&p, 0, sizeof p);
        p.mPlayerInfo.mPlayerName[0] = 'A' + i;
        p.mPlayerStatusA.mMaxLife = 15;
        p.mPlayerStatusA.mLife = 12;
        p.mPlayerStatusA.mRupee = 54;
        std::memset(p.mItem.mItems, 0xff, 24);
        std::memset(p.mPlayerStatusA.mSelectItem, 0xff, 4);
        std::memset(p.mPlayerStatusA.mMixItem, 0xff, 4);
        p.mPlayerReturnPlace.mRoomNo = i;
        std::memcpy(log, &p, sizeof p);
        log[0x990] = 0xa1 + i; // extension data outside dSv_save_c
        mDoMemCdRWm_SetCheckSumGameData(logs.data(), i);
    }
    const auto original = logs;
    CARDInit("GZ2E", "01");
    assert(CARDMount(0, nullptr, nullptr) == CARD_RESULT_READY);
    store(logs, true);
    const auto name = gciName(), first = name + ".tools/01.gci", inbox = name + ".tools/import.gci";
    const auto originalGci = card.at(name)->bytes;
    Menu menu;
    const Menu::Input a{.a=true}, b{.b=true}, x{.x=true}, down{.vertical=1}, right{.horizontal=1};
    const auto press = [&](Menu::Input key) { return menu.move(key, logs.data(), true); };
    menu.open(1);
    press(a);
    press(down); press(down); press(down); press(right);
    press(a); press(a);
    assert(menu.state == Menu::confirm && logs == original && !card.contains(first));
    press(b); press(b);
    assert(logs == original && card.at(name)->bytes == originalGci);
    press(a);
    for (int i = 0; i < int(std::size(Editor::pages)); ++i)
        for (int j = 0; j < Editor::pages[i].rows; ++j) menu.editor.field(i, j);
    assert(!std::memcmp(&menu.editor.draft, logs.data() + SAVEDATA_SIZE, sizeof(dSv_save_c)));
    menu.editor.field(0, 3, 1);
    menu.editor.field(3, 1, 1);
    menu.editor.field(7, 0, 1);
    menu.editor.field(13, 0, 1);
    press(a);
    assert(press(x));
    auto expected = original;
    auto* edited = expected.data() + SAVEDATA_SIZE;
    edited[5] = 55;
    edited[0x9c] = dItemNo_BOOMERANG_e;
    std::memset(edited + 0xb5, 255, 23);
    edited[0x7f0 + 0x29] = 4;
    edited[0x58 + 9] = 2;
    mDoMemCdRWm_SetCheckSumGameData(expected.data(), 1);
    assert(expected == logs && card.at(first)->bytes == originalGci);
    store(logs, false);
    auto current = archive::read(archive::active);
    assert(std::memcmp(Menu::checked(current), logs.data(), logs.size()) == 0);
    auto broken = current;
    broken.data[0x6000 + 0x1ffc] ^= 1;
    assert(!Menu::checked(broken));
    broken = current;
    for (int offset : {0x4000, 0x6000}) {
        auto* sector = reinterpret_cast<data_s*>(broken.data.data() + offset);
        sector->data[4] ^= 1; // intact outer checksum, invalid log checksum
        sector->checksum = mDoMemCdRWm_CalcCheckSum(sector, SECTOR_SIZE - 4);
    }
    assert(!Menu::checked(broken));
    menu.open(1); press(down); press(down); press(a);
    assert(press(x) && logs == original && menu.made == 2);
    store(logs, false);
    assert(card.at(first)->bytes == originalGci && card.at(name + ".backup")->bytes != originalGci);
    const auto restored = card.at(name)->bytes; // the new header time need not match the original
    card[inbox] = std::make_shared<Chain>(*card.at(first));
    card[inbox]->bytes[3] = 'P';
    assert(archive::read(archive::inbox).data.empty());
    card[inbox]->bytes[3] = 'E';
    card[inbox]->bytes[4] = '2';
    assert(archive::read(archive::inbox).data.empty());
    card[inbox]->bytes[4] = '0';
    menu.open(0); press({.vertical=-1}); press(a);
    assert(menu.state == Menu::confirm);
    card[inbox]->bytes.back() ^= 1;
    assert(!press(x) && logs == original && !card.contains(name + ".tools/03.gci"));
    menu.open(1); press(down); press(down); press(down); press(a);
    press(b);
    assert(card.contains(first));
    press(a); press(x);
    assert(!card.contains(first) && card.contains(name + ".tools/02.gci"));
    freeClusters = 0;
    menu.open(1); press(a); press(right); press(a);
    assert(!press(x) && logs == original && card.at(name)->bytes == restored);
    freeClusters = ~0u;
    // The GameCube version and outer checksum are big-endian. Import the
    // edited save through the inbox and keep the previous one independently.
    card[inbox] = std::make_shared<Chain>(*card.at(name + ".tools/02.gci"));
    for (int offset : {0x4000, 0x6000}) {
        auto* sector = reinterpret_cast<data_s*>(card.at(inbox)->bytes.data() + 64 + offset);
        sector->data_version = be32(SAVEDATA_VERSION);
        sector->checksum = be32(mDoMemCdRWm_CalcCheckSum(sector, SECTOR_SIZE - 4));
    }
    const auto external = card.at(inbox)->bytes;
    menu.open(0); press({.vertical=-1}); press(a);
    assert(press(x) && logs == expected && card.at(inbox)->bytes == external && card.at(first)->bytes == restored);
    store(logs, false);
    const auto imported = card.at(name)->bytes;
    // Do not restore an SD file that changed after preview, or let a full
    // archive silently evict any of the user's ten exports.
    menu.open(0); press(down); press(down); press(a);
    card.at(first)->bytes = imported;
    assert(!press(x) && logs == expected);
    card.at(first)->bytes = restored;
    for (int i = 3; i <= archive::count; ++i)
        assert(archive::create(archive::read(archive::active)) == i);
    assert(!archive::create(archive::read(archive::active)) && card.at(first)->bytes == restored);
    root = "sdmc:/3ds/zeldatp/randomizer/0123456789abcdef";
    CARDInit("GZ2E", "01");
    assert(CARDMount(0, nullptr, nullptr) == CARD_RESULT_READY);
    store(logs, true);
    assert(!archive::acceptsImports() && archive::read(2).data.empty());
    assert(archive::create(archive::read(archive::active)) == 1);
    assert(card.at(gciName() + ".tools/01.gci")->bytes == card.at(gciName())->bytes);
    assert(card.at(name)->bytes == imported);
    std::puts("PASS save tools: staged edit, independent backups, restore, delete, invalid GCI, full SD and seed boundaries");
}
