// The whole way of a save, from the player's button to the SD card and back: the game's own save menu
// and file select screen, its card controller, its layout with two copies of every quest log, and the
// runtime's card.cpp on an SD card in memory (sd_card_model.hpp). test_save_path.py takes the code out
// of the game's sources; only what the menus draw with is a stand-in here.
// A player saves, copies, erases, creates and formats while the card fails at every single call, is
// full, is taken out, or was left damaged by an earlier session. Whatever happens:
//  - the logs the player did not choose keep every byte, and the chosen one has the old or the new data;
//  - "saved" is only said when the new data is on the card, and every command that did not do its work
//    is followed by an error in the game's own window;
//  - no screen is left without a way on, and with a working card the next try succeeds.
#include "global.h"
#include "helpers/endian.h"
#include "helpers/platform_features.h"
#include "helpers/string.hpp"
#include "m_Do/m_Do_MemCard.h"
#include "m_Do/m_Do_MemCardRWmng.h"
#include "os_report.h"
#include "../runtime/card_batch.hpp"
#include "../runtime/autosave.hpp"
#include "../runtime/practice.hpp"
#include <cassert>
#include "../runtime/tour_card.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <vector>
#include "sd_card_model.hpp"

namespace dusk { bool IsShuttingDown = false; }
namespace dusk::version { bool isRegionJpn() { return false; } }
namespace {
struct Idle {}; // the card thread has nothing more to do
}
extern "C" {
void OSReport(const char*, ...) {}
void OSInitMutex(OSMutex*) {}
void OSLockMutex(OSMutex*) {}
void OSUnlockMutex(OSMutex*) {}
BOOL OSTryLockMutex(OSMutex*) { return TRUE; }
void OSSignalCond(OSCond*) {}
void OSWaitCond(OSCond*, OSMutex*) { throw Idle{}; }
s32 DVDGetDriveStatus() { return DVD_STATE_END; }
}
void SafeStringCopy(char* to, std::size_t size, const char* from) { if (size) std::snprintf(to, size, "%s", from); }

#include CARD_SOURCE

// --- What the menus draw with, and what they ask the rest of the game.
namespace {
struct Buttons { bool a, b, left, right, up, down; } buttons;
struct Leaves {}; // the menu sends the player to the console's own menu, or to the title
void tell(int message);
char anyText[256];
}
#define NO_SOUND(...) ((void)0)
#define mDoAud_seStart NO_SOUND
#define mDoAud_seStartLevel NO_SOUND
#define mDoHIO_CREATE_CHILD(...) 0
#define JKR_NEW new
#define JUT_ASSERT(...) ((void)0)
#define PAD_1 0
#define cAPICPad_ANY_BUTTON(pad) (buttons.a)
enum { Z2SE_SY_CURSOR_CANCEL, Z2BGM_GAME_OVER, dStage_SaveTbl_dummy };
struct Z2AudioMgr {
    template <class... Any> void seStart(Any...) {}
    bool checkBgmIDPlaying(int) { return false; }
} audio;
Z2AudioMgr* Z2GetAudioMgr() { return &audio; }

namespace JUtility { struct TColor { TColor(int, int, int, int) {} }; }
static JUtility::TColor g_blackColor(0, 0, 0, 0);
struct JUTFont {};
struct JKRArchive {};
struct JORMContext;
struct JORReflexible {};
struct J2DAnmBase { void setFrame(f32) {} };
using J2DAnmTransform = J2DAnmBase;
using J2DAnmTransformKey = J2DAnmBase;
using J2DAnmColor = J2DAnmBase;
using J2DAnmTextureSRTKey = J2DAnmBase;
using J2DAnmTevRegKey = J2DAnmBase;
struct J2DPane {
    void setAnimation(J2DAnmBase*) {}
    void animationTransform() {}
    void scale(f32, f32) {}
    void hide() {}
    void setAlpha(int) {}
};
struct J2DPicture : J2DPane { int getAlpha() { return 0; } };
struct J2DTextBox : J2DPane {
    void setWhite(JUtility::TColor) {}
    void setFont(JUTFont*) {}
    void setFontSize(f32, f32) {}
    void setLineSpace(f32) {}
    void setCharSpace(f32) {}
};
struct J2DScreen {
    J2DPane pane;
    J2DPane* search(u64) { return &pane; }
    void animation() {}
    void clearAnmTransform() {}
};
struct Point { f32 x, y, z; };
#define Vec Point
struct CPaneMgr {
    J2DTextBox box;
    J2DTextBox* getPanePtr() { return &box; }
    void alphaAnimeStart(int) {}
    bool alphaAnime(int, int, int, int) { return true; }
    f32 getAlphaTimer() { return 0; }
    int getAlpha() { return 0; }
    void setAlpha(int) {}
    void colorAnimeStart(int) {}
    bool colorAnime(int, JUtility::TColor, JUtility::TColor, JUtility::TColor, JUtility::TColor, int) { return true; }
    JUtility::TColor getInitBlack() { return {0, 0, 0, 0}; }
    void scaleAnimeStart(int) {}
    bool scaleAnime(int, f32, f32, int) { return true; }
    void reinit() {}
    Point getGlobalVtxCenter(bool, int) { return {}; }
};
using CPaneMgrAlpha = CPaneMgr;
struct dMsgString_c {
    void getString(int message, J2DTextBox*, J2DTextBox*, JUTFont*, void*, int) { tell(message); }
};
struct dSelect_cursor_c {
    void setAlphaRate(f32) {}
    void setPos(f32, f32, J2DPane*, bool) {}
    void setParam(f32, f32, f32, f32, f32) {}
};
struct STControl {
    STControl(int, int, int, int, f32, f32, int, int) {}
    void checkTrigger() {}
    bool checkLeftTrigger() { return buttons.left; }
    bool checkRightTrigger() { return buttons.right; }
    bool checkUpTrigger() { return buttons.up; }
    bool checkDownTrigger() { return buttons.down; }
};
struct mDoCPd_c {
    static bool getTrigA(int) { return buttons.a; }
    static bool getTrigB(int) { return buttons.b; }
    static bool getTrigStart(int) { return false; }
};
struct mDoRst {
    static inline bool reset, shutdown, returning;
    static bool isReset() { return reset; }
    static bool isShutdown() { return shutdown; }
    static bool isReturnToMenu() { return returning; }
    static void onReset() { throw Leaves{}; }
    static void onShutdown() { throw Leaves{}; }
};
struct mDoGph_gInf_c {
    static void startFadeOut(int) {}
    static void startFadeIn(int) {}
    static void setFadeColor(JUtility::TColor&) {}
};
struct mDoDvdThd_mountArchive_c {
    static mDoDvdThd_mountArchive_c* create(const char*, int, void*) { static mDoDvdThd_mountArchive_c one; return &one; }
    bool sync() { return true; }
    JKRArchive* getArchive() { static JKRArchive archive; return &archive; }
    void destroy() {}
};
struct dFile_warning_c {
    void init() {}
    void openInit() {}
    void closeInit() {}
    void _move() {}
    BOOL getStatus() { return TRUE; }
};
struct dFile_select3D_c { void drawOff() {} void _move() {} };
struct dName_c {
    void setNextNameStr(const char*) {}
    void initial() {}
    void showIcon() {}
    void hideIcon() {}
    void _move() {}
    int getCurPos() { return 0; }
    int isInputEnd() { return 0; }
    const char* getInputStrPtr() { return ""; }
};
struct dDlst_MenuSaveExplain_c { void setScrnExplain(void*) {} };
struct dDlst_MenuSave_c { J2DScreen* Scr; JUTFont* font[2]; dMsgString_c* mMsgString; };
struct dDlst_FileSel_c { J2DScreen* Scr; JUTFont* font[2]; dMsgString_c* mMessageString; };
struct dDlst_FileSelDt_c { J2DScreen* ScrDt; };
struct dDlst_FileSelCp_c { J2DScreen* Scr; bool isShow; };
struct dDlst_FileSelYn_c { J2DScreen* ScrYn; };
struct dDlst_FileSel3m_c { J2DScreen* Scr3m; };
struct dDlst_FileSelFade_c {};
int dMeter2Info_getMsgKeyWaitTimer() { return 0; }
void dMeter2Info_decMsgKeyWaitTimer() {}
u8 dMeter2Info_getMiniGameItemSetFlag() { return 0; }
void dMeter2Info_setMiniGameItem(int) {}
void dMeter2Info_resetMiniGameItem(bool) {}
void dMeter2Info_getString(int, char* text, void*) { *text = 0; }
void fopMsgM_messageGet(TEXT_SPAN, int) {}
void* mDoExt_getJ2dHeap() { return nullptr; }

// A quest log is its number in every byte and the game's checksum at the end. 0 is a new log.
constexpr int logSize = SAVEDATA_SIZE, QUEST_LOG_SIZE = SAVEDATA_SIZE;
constexpr int playedLog = 7; // what the player has in the game
struct dSv_save_c {
    u8 bytes[0x958]; // the game's payload; the rest of each log is reserved
    dSv_save_c& getPlayer() { return *this; }
    dSv_save_c& getPlayerStatusB() { return *this; }
    OSTime getDateIpl() { return OSSecondsToTicks(OSTime(bytes[0])); }
};
int playing;
u8 dataNum, newFile, noFile;
void dComIfGs_init() { dataNum = newFile = noFile = 0; }
void dComIfGp_itemDataInit() {}
bool haveInfo = true;
void* dComIfGp_getStageStagInfo() { return haveInfo ? &playing : nullptr; }
int dStage_stagInfo_GetSaveTbl(void*) { return 0; }
void dComIfGs_putSave(int) {}
void dComIfGs_setMemoryToCard(u8* logs, int number) { std::memset(logs + number * logSize, playing, logSize); }
void dComIfGs_setCardToMemory(u8* logs, int number) { playing = logs[number * logSize]; }
void dComIfGs_setInitDataToCard(u8* logs, int number) { std::memset(logs + number * logSize, 0, logSize); }
u8 dComIfGs_getDataNum() { return dataNum; }
void dComIfGs_setDataNum(u8 number) { dataNum = number; }
u8 dComIfGs_getNewFile() { return newFile; }
void dComIfGs_setNewFile(u8 flags) { newFile = flags; }
u8 dComIfGs_getNoFile() { return noFile; }
void dComIfGs_setNoFile(u8 flag) { noFile = flag; }
char* dComIfGs_getPlayerName() { return anyText; }
char* dComIfGs_getHorseName() { return anyText; }
void dComIfGs_setPlayerName(const char*) {}
void dComIfGs_setHorseName(const char*) {}
struct dFile_info_c {
    CPaneMgrAlpha base;
    CPaneMgrAlpha* getDatBase() { return &base; }
    CPaneMgrAlpha* getNoDatBase() { return &base; }
    int setSaveData(dSv_save_c* log, BOOL valid, u8) { return !valid ? -1 : log->bytes[0] ? 0 : 1; }
};

// --- The questions of the event saves: status 0 closed, 1 open.
int answerTo(int message);
struct dMsgScrnExplain_c {
    u8 status = 0, cursor = 0;
    int message = 0;
    bool asks = false;
    dMsgScrnExplain_c(STControl*, u8, bool, u8) {}
    bool openExplain(int text, u8 type, u8, int, bool) {
        if (status) return false;
        tell(message = text);
        status = 1;
        asks = type == 1;
        return true;
    }
    void setKeyWaitTimer(int) {}
    void onForceSelect() {}
    u8 getStatus() { return status; }
    u8 getSelectCursor() { return cursor; }
    void move() { cursor = asks && !answerTo(message); status = 0; }
};

// --- The game's code.
static void mDoMemCdRWm_BuildHeader(mDoMemCdRWm_HeaderData* header) { std::memset(header, playedLog, sizeof(*header)); }
mDoMemCd_Ctrl_c g_mDoMemCd_control;
#include "memcard_layout.inc"
#include "memcard_methods.inc"
struct Link {
    bool cargo, canoe;
    bool checkCargoCarry() const { return cargo; }
    bool checkCanoeRide() const { return canoe; }
} player;
bool hasPlayer = true, event, peek, nextStage;
const char* stageName = "D_MN01";
Link* daAlink_getAlinkActorClass() { return hasPlayer ? &player : nullptr; }
const char* dComIfGp_getStartStageName() { return stageName; }
bool dComIfGp_event_runCheck() { return event; }
bool fopOvlpM_IsPeek() { return peek; }
bool dComIfGp_isEnableNextStage() { return nextStage; }
#include "autosave.inc"
namespace menu {
#define printf NO_SOUND
#include "save_menu.inc"
#undef printf
void dMenu_save_c::selFileWakuAnm() {}
void dMenu_save_c::bookIconAnm() {}
void dMenu_save_c::restartInit() {}
}
namespace title {
#include "file_select.inc"
void dFile_select_c::selFileWakuAnm() {}
void dFile_select_c::bookIconAnm() {}
void dFile_select_c::selCopyFileWakuAnm() {}
void dFile_select_c::copyBookIconAnm() {}
void dFile_select_c::dataDelEffAnm() {}
void dFile_select_c::dataCopyEffAnm() {}
void dFile_select_c::makeRecInfo(u8) {}
void dFile_select_c::setSaveDataForCopySel() {}
void dFile_select_c::setWakuAnm() {}
void dFile_select_c::screenSetCopySel() {}
void dFile_select_c::screenSetYesNo() {}
void dFile_select_c::screenSet3Menu() {}
void dFile_select_c::screenSetDetail() {}
dFile_select_c::dFile_select_c(JKRArchive* archive) : mpArchive(archive) {}
dFile_select_c::~dFile_select_c() {}
}

// Every pane, animation and text of a menu.
template <class T> void give(T*& member) { static T one{}; member = &one; }
template <class T, std::size_t count> void give(T* (&members)[count]) { for (auto& member : members) give(member); }
void give(TEXT_SPAN& text) { text = TEXT_SPAN(anyText); }
template <std::size_t count> void give(TEXT_SPAN (&texts)[count]) { for (auto& text : texts) give(text); }
template <class... Members> void giveAll(Members&... members) { (give(members), ...); }
void menu::dMenu_save_c::screenSet() {
    giveAll(mSaveSel.Scr, mSaveSel.mMsgString, mSelIcon, mWarning, mFileInfo, field_0x40, field_0x44, field_0x48,
            field_0x4c, mpSelectMoveBase, mpSelData, mpNoYes, field_0xa0, field_0xb4, mpErrTxtPane, mpErrTxt,
            mpSelWakuMoyo, mpSelWakuGold, mpSelWakuGold2, mpBookWaku, mNoYesBase, mNoYesGold, mNoYesGold2, mpNoYesTxt,
            mpHeaderTxtPane, mpHeaderTxt, mpDataBase, mpNoDataBase, mpBBtnIcon, mpABtnIcon, mpBackTxt, mpConfirmTxt);
}
void title::dFile_select_c::screenSet() {
    giveAll(mpFileSelect3d, fileSel.Scr, fileSel.mMessageString, mSelDt.ScrDt, mCpSel.Scr, mYnSel.ScrYn, m3mSel.Scr3m,
            mSelIcon, mSelIcon2, mpName, mpFileWarning, mFileInfo, mCpFileInfo, mBaseMoveAnm, field_0x0088, mYnSelBck3,
            field_0x0090, field_0x0094, field_0x0098, field_0x009c, mBaseMovePane, mSelFilePanes, mYnSelPane,
            mBaseSubPane, m3mMenuPane, mNameBasePane, mErrorMsgPane, mErrorMsgTxtPane, mErrorMsgStringPtr,
            mDeleteEfPane, mCopyEfPane, mSelFileMoyoPane, mSelFileGoldPane, mSelFileGold2Pane, mSelFilePane_Book_l,
            mYnSelPane_m, mYnSelPane_g, mYnSelPane_gr, mYnSelTxtPane, mHeaderTxtPane, mHeaderStringPtr,
            mFileInfoDatBasePane, mFileInfoNoDatBasePane, mBbtnPane, mAbtnPane, mModoruTxtPane, mKetteiTxtPane,
            mModoruStringPtr, mCpSelBck, mCpSelBck2, mCpSelPane, mCpSelPane_moyo, mCpSelPane_gold, mCpSelPane_gold2,
            mCpSelPane_book, mYnSelBck, mYnSelBck2, m3mBck, m3mBck2, m3mSelPane, m3mSelPane_mo, m3mSelPane_g,
            m3mSelPane_gr, m3mSelTextPane, mSelDtPane_mset, mpFadePict);
}

namespace {
// --- What is on the card, read here without the runtime: older and newer versions must find the same.
using Logs = std::array<u8, SAVEFILE_SIZE>;
struct Save {
    bool there = false;
    Logs logs{};
    bool operator==(const Save&) const = default;
};
// The GCI file of Dusklight and Dolphin, or native-card0.bin of the versions before v1.0.
std::string path(const std::string& type) {
    if (type.starts_with("gci")) return "sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2." + type;
    if (type.starts_with("beta ")) return "sdmc:/3ds/DuskLight/saves/native-card0." + type.substr(5);
    return "sdmc:/3ds/zeldatp/saves/native-card0." + type;
}
constexpr std::size_t newStart = 64, oldStart = 0x78, copies[] = {0x4000 + 8, 0x6000 + 8};
std::size_t startOf(const Bytes& bytes) { return bytes.size() >= 7 && !std::memcmp(bytes.data(), "DSVCARD", 7) ? oldStart : newStart; }
Save read() {
    for (const char* type : {"gci", "gci.backup", "bin", "pending", "GZ2E.backup", "beta bin", "beta pending", "beta GZ2E.backup"}) {
        const auto file = card.find(path(type));
        if (file == card.end() || (file->second->freed && !usesFree)) continue;
        auto& bytes = file->second->bytes;
        const bool gci = std::string(type).starts_with("gci");
        const auto start = gci ? newStart : oldStart;
        if (bytes.size() != start + CARD_FILE_SIZE) continue;
        if (std::memcmp(bytes.data(), gci ? "GZ2E01" : "DSVCARD1\1\0\0", gci ? 6 : 12)) continue;
        if (gci) {
            if (std::memcmp(bytes.data() + 8, "gczelda2", 9) || bytes[4 + 4 * 13 + 1] != 4) continue;
            if (std::all_of(bytes.begin() + 60, bytes.begin() + 64, [](u8 byte) { return byte == 0xff; })) continue; // the game writes it last
        } else {
            const auto& status = reinterpret_cast<const OldHeader*>(bytes.data())->stat;
            if (!status.commentAddr && !status.iconAddr) continue; // the same
        }
        Save save{true, {}};
        for (int log = 0; log < SAVEDATA_NUM; ++log) {
            u8* copy = bytes.data() + start + copies[0] + log * logSize;
            if (!mDoMemCdRWm_TestCheckSumGameData(copy) && mDoMemCdRWm_TestCheckSumGameData(copy + 0x2000)) copy += 0x2000;
            std::memcpy(&save.logs[log * logSize], copy, logSize);
        }
        return save;
    }
    return {};
}
void setLog(Logs& logs, int log, int number) {
    std::memset(&logs[log * logSize], number, logSize);
    mDoMemCdRWm_SetCheckSumGameData(logs.data(), u8(log));
}
Save saveOf(int first, int second, int third) {
    Save save{true, {}};
    setLog(save.logs, 0, first);
    setLog(save.logs, 1, second);
    setLog(save.logs, 2, third);
    return save;
}

// --- What the player wants, and what they are told.
enum class Way { menu, whiteEvent, blackEvent, start, copy, erase };
constexpr const char* wayName[] = {"save in the menu", "save after an event", "save after losing", "start a new file",
    "copy a log", "erase a log"};
struct Wish { Way way; int to; int from = 0; bool formats = false; } wish;
Save held, next;      // on the card before the command the player gave, and after it
bool given;           // that command is on its way
bool waiting;         // the player was told that something is being saved, and not yet how it went
bool done;            // told that the wish came true
unsigned complaints;  // times told that it did not work, or why it cannot
unsigned toldAt;      // the SD calls made when a command last failed
bool toldFull, cardReturns, foreign;
const char* wrong;
void fail(const char* why) { if (!wrong) wrong = why; }

enum class Says { begins, succeeds, fails, cannot, full, other };
struct Message { int id; Says says; const char* text; };
constexpr Message messages[] = {
    {0x3a, Says::begins, "Saving..."}, {0x3c5, Says::begins, "Creating a save file..."},
    {0x3b8, Says::begins, "Formatting..."}, {0x3ca, Says::succeeds, "Saved. Continue playing?"},
    {0x530, Says::succeeds, "Saved."}, {0x3c7, Says::succeeds, "A save file has been created."},
    {0x39a, Says::succeeds, "Formatted."}, {0x3cd, Says::fails, "An error might have occurred when saving."},
    {0x3c6, Says::fails, "An error might have occurred when creating a save file."},
    {0x399, Says::fails, "An error might have occurred in formatting."},
    {0x3ab, Says::cannot, "There is no Memory Card."}, {0x3ac, Says::cannot, "The Memory Card is damaged."},
    {0x3bc, Says::cannot, "Unable to save. The Memory Card cannot be used."},
    {0x3b4, Says::full, "There is insufficient space on the Memory Card."},
    {0x3b0, Says::other, "The Memory Card is corrupted. Format it?"},
    {0x3c4, Says::other, "There is no save file."}, {0x3ce, Says::other, "Do you want to save?"},
    {0x4ca, Says::other, "Save to which log?"}, {0x4cb, Says::other, "Overwrite this log?"},
    {0x4e4, Says::other, "To save your progress, press START and choose Save."},
    // The file select screen.
    {27, Says::begins, "Creating a file..."}, {13, Says::begins, "Formatting..."}, {70, Says::begins, "Copying..."},
    {74, Says::begins, "Erasing..."}, {28, Says::succeeds, "A save file has been created."},
    {12, Says::succeeds, "Formatted."}, {71, Says::succeeds, "Copied."}, {75, Says::succeeds, "Erased."},
    {26, Says::fails, "An error might have occurred when creating a save file."},
    {11, Says::fails, "An error might have occurred in formatting."}, {72, Says::fails, "An error occurred. Not copied."},
    {76, Says::fails, "An error occurred. Not erased."}, {2, Says::cannot, "There is no Memory Card."},
    {3, Says::cannot, "The Memory Card is damaged."}, {17, Says::cannot, "The Memory Card cannot be used."},
    {9, Says::full, "There is insufficient space on the Memory Card."},
    {6, Says::other, "The Memory Card is corrupted. Format it?"}, {22, Says::other, "There is no save file. Create one?"},
    {19, Says::other, "Start without saving?"}, {67, Says::other, "Select a quest log."},
};
void tell(int id) {
    const auto* message = std::find_if(std::begin(messages), std::end(messages), [=](const Message& m) { return m.id == id; });
    if (message == std::end(messages)) return;
    if (tracing) trace += std::string("    \"") + message->text + "\"\n";
    switch (message->says) {
    case Says::begins:
        if (waiting) fail("a new command began before the player knew how the last one went");
        waiting = true;
        return;
    case Says::succeeds:
    case Says::fails:
        if (!waiting) fail("an answer came to a command that was not given");
        waiting = false;
        if (message->says == Says::succeeds) {
            if (!given || read() != next) fail("the game said that it was done, but it is not on the card");
            done = id == 0x3ca || id == 0x530 || id == 71 || id == 75;
        } else {
            if (read() != held && !(given && read() == next)) fail("a command that failed lost or changed a log");
            ++complaints;
            toldAt = calls;
        }
        held = read();
        given = false;
        break;
    case Says::full: toldFull = true; ++complaints; break;
    case Says::cannot:
        if (id != 0x3bc && id != 17 && toldAt && troubled <= toldAt && !foreign) fail("a card that works again was called unusable");
        ++complaints;
        break;
    case Says::other:
        // The logs are there to choose from. One that was erased although the game said that it was not is new now.
        if (id == 67 && wish.way == Way::start) done = held.there;
        if (id == 67 && wish.way == Way::erase) done = held.there && !held.logs[wish.to * logSize];
        // Two files of two clusters, and two more for the folders.
        if ((id == 22 || id == 0x3c4) && freeClusters < 6) fail("a new save was offered on a card that has no room for it");
        return;
    }
    if (complaints && cardReturns) deaf = 0;
}

// --- The card thread: it runs a command some ticks after the game gave it.
unsigned cardDelay, cardWaited;
// What the card has to hold after this command.
void expect(const Logs& logs) {
    next = held;
    if (!held.there) next = saveOf(0, 0, 0);
    else switch (wish.way) {
    case Way::copy: std::memcpy(&next.logs[wish.to * logSize], &held.logs[wish.from * logSize], logSize); break;
    case Way::erase: setLog(next.logs, wish.to, 0); break;
    default: setLog(next.logs, wish.to, playing);
    }
    if (next.logs == logs) return;
    // Only right when the card hid the save, or showed an older one, as the game looked. It must not take it then.
    if (!hides(faults[0].kind)) fail("the game writes other logs than the card has");
    next = held;
}
void cardThread() {
    auto& control = g_mDoMemCd_control;
    if (control.mCardCommand == mDoMemCd_Ctrl_c::COMM_NONE_e || cardWaited++ < cardDelay) return;
    cardWaited = 0;
    if (control.mCardCommand == mDoMemCd_Ctrl_c::COMM_STORE_e) {
        Logs logs;
        std::memcpy(logs.data(), control.mData, logs.size());
        expect(logs);
        given = true;
    } else if (control.mCardCommand == mDoMemCd_Ctrl_c::COMM_FORMAT_e) {
        next = {};
        given = true;
    }
    try { control.main(); } catch (const Idle&) {}
}
void turnOn() {
    handles.clear();
    deaf = 0;
    cardWaited = 0;
    CARDInit("GZ2E", "01");
    auto& control = g_mDoMemCd_control;
    std::memset(control.mData, 0, sizeof(control.mData));
    control.mCardState = mDoMemCd_Ctrl_c::CARD_STATE_NO_CARD_e;
    control.mCardCommand = mDoMemCd_Ctrl_c::COMM_ATTACH_e; // as ThdInit() does
    control.field_0x1fc8 = 0;
    control.mProbeStat = 2;
    control.mInitialized = true;
    [](auto& both) { if constexpr (requires { both.mRunningCommand; }) both.mRunningCommand = 0; }(control); // older ones have none
}

// --- The player's hands.
bool patient() { return complaints < 12; } // longer than the card is away, or a glitch and a second fault last
void choose(bool yes, bool onYes) { (yes == onYes ? buttons.a : yes ? buttons.left : buttons.right) = true; }
void press(menu::dMenu_save_c& screen) {
    using Screen = menu::dMenu_save_c;
    const bool onYes = screen.mYesNoCursor == Screen::CURSOR_YES;
    buttons = {};
    switch (screen.mMenuProc) {
    case Screen::PROC_SAVE_SELECT:
        if (!patient()) buttons.b = true;
        else if (screen.mSelectedFile == wish.to) buttons.a = true;
        else (screen.mSelectedFile < wish.to ? buttons.down : buttons.up) = true;
        break;
    case Screen::PROC_SAVE_YES_NO_SELECT:
    case Screen::PROC_GAME_CONTINUE: choose(true, onYes); break;
    case Screen::PROC_MEMCARD_MAKE_GAME_FILE_SEL: choose(patient(), onYes); break;
    case Screen::PROC_MEMCARD_ERRMSG_WAIT_FORMAT_SEL:
    case Screen::PROC_MEMCARD_ERRMSG_WAIT_FORMAT_SEL2: choose(wish.formats, onYes); break;
    case Screen::PROC_MEMCARD_ERR_GO_IPL_SEL:
    case Screen::PROC_MEMCARD_ERR_GO_IPL_SEL2: choose(false, onYes); break;
    case Screen::PROC_MEMCARD_ERRMSG_WAIT_KEY: buttons.a = true; break;
    }
}
void press(title::dFile_select_c& screen) {
    using Screen = title::dFile_select_c;
    const bool onYes = screen.field_0x0268 == 1;
    buttons = {};
    const int log = wish.way == Way::copy ? wish.from : wish.to, command = wish.way == Way::copy ? 2 : 0;
    switch (screen.mDataSelProc) {
    case Screen::DATASELPROC_DATA_SELECT:
        if (screen.mSelectNum == log) buttons.a = true;
        else (screen.mSelectNum < log ? buttons.down : buttons.up) = true;
        break;
    case Screen::DATASELPROC_MENU_SELECT:
        if (screen.mSelectMenuNum == command) buttons.a = true;
        else (screen.mSelectMenuNum < command ? buttons.left : buttons.right) = true;
        break;
    case Screen::DATASELPROC_COPY_DATA_TO_SELECT:
        if (screen.getCptoNum(screen.field_0x026b) == wish.to) buttons.a = true;
        else (screen.field_0x026b ? buttons.up : buttons.down) = true;
        break;
    case Screen::DATASELPROC_YES_NO_SELECT: choose(true, onYes); break;
    case Screen::DATASELPROC_BACK_DAT_SEL_WAIT2: buttons.a = true; break;
    case Screen::DATASELPROC_MEMCARD_CHECK_MAIN:
        switch (screen.mCardCheckProc) {
        case Screen::MEMCARDCHECKPROC_ERRMSG_WAIT_KEY: buttons.a = true; break;
        case Screen::MEMCARDCHECKPROC_MAKE_GAMEFILE_SEL: choose(patient(), onYes); break;
        case Screen::MEMCARDCHECKPROC_ERRMSG_WAIT_NO_SAVE_SEL: choose(!patient(), onYes); break;
        case Screen::MEMCARDCHECKPROC_ERRMSG_WAIT_FORMAT_SEL:
        case Screen::MEMCARDCHECKPROC_ERRMSG_WAIT_FORMAT_SEL2: choose(wish.formats, onYes); break;
        case Screen::MEMCARDCHECKPROC_GOTO_IPL_SELECT: choose(false, onYes); break;
        }
    }
}
bool over(menu::dMenu_save_c& screen) { return screen.mMenuProc == menu::dMenu_save_c::PROC_SAVE_WAIT; }
bool over(title::dFile_select_c& screen) {
    using Screen = title::dFile_select_c;
    if (screen.mDataSelProc == Screen::DATASELPROC_NAME_INPUT) return true; // plays without a save
    return (screen.mDataSelProc == Screen::DATASELPROC_DATA_SELECT || screen.mDataSelProc == Screen::DATASELPROC_MENU_SELECT) &&
           (done || !patient() || wish.way == Way::start);
}
template <class Screen> void use(Screen& screen) {
    for (unsigned tick = 0; tick < 4000; ++tick) {
        press(screen);
        screen._move();
        cardThread();
        if (over(screen)) return;
    }
    fail("the screen waits for ever");
}
// A screen is made in memory that was cleared, as a test must not depend on what was there.
template <class Screen> Screen& clear() {
    alignas(Screen) static unsigned char memory[sizeof(Screen)];
    std::memset(memory, 0, sizeof(memory));
    return *reinterpret_cast<Screen*>(memory);
}
void play() {
    if (wish.way == Way::start || wish.way == Way::copy || wish.way == Way::erase) {
        auto& screen = *new (&clear<title::dFile_select_c>()) title::dFile_select_c(nullptr);
        title::g_fsHIO.card_wait_frames = title::g_fsHIO.field_0x000a = 3;
        screen._create();
        use(screen);
        delete screen.stick;
        return;
    }
    do {
        auto& screen = *new (&clear<menu::dMenu_save_c>()) menu::dMenu_save_c;
        screen.setUseType(wish.way == Way::menu ? menu::dMenu_save_c::TYPE_DEFAULT :
                          wish.way == Way::whiteEvent ? menu::dMenu_save_c::TYPE_WHITE_EVENT : menu::dMenu_save_c::TYPE_BLACK_EVENT);
        menu::g_msHIO.mCardWaitFrames = menu::g_msHIO.mFadeOutTimer = 3;
        screen._create();
        screen._open();
        use(screen);
        delete screen.stick;
        delete screen.mpScrnExplain;
        // After an error of the card the menu closes: the player opens it again. An event asks only once.
    } while (wish.way == Way::menu && !done && patient() && complaints && !wrong);
}
void ask(const Wish& what) {
    wish = what;
    given = waiting = done = toldFull = false;
    complaints = toldAt = 0;
    held = read();
    playing = playedLog;
}

// --- The cases.
struct Start {
    const char* what;
    std::map<std::string, Bytes> files;
    bool damaged = false; // the game asks to format it
    bool empty = false;   // no logs in it
    bool foreign = false; // of another version of the game: not ours to use or to change
};
struct Case {
    const Start& from;
    Wish wish;
    unsigned delay = 0;       // ticks before the card thread runs a command
    bool returns = false;     // the card that went comes back when the player was told
    unsigned clusters = ~0u;  // free on the card
    unsigned folders = 3;     // made before
    int state = -1;           // what an earlier screen left in the card controller
};
unsigned cases, failures;
void insert(const Start& from, unsigned clusters) {
    card.clear();
    freeClusters = clusters;
    for (const auto& [type, bytes] : from.files)
        card[path(type)] = std::make_shared<Chain>(Chain{bytes, false, unsigned((bytes.size() + clusterSize - 1) / clusterSize)});
}
unsigned run(const Case& one) {
    ++cases;
    wrong = nullptr;
    trace.clear();
    insert(one.from, one.clusters);
    folders = one.folders;
    cardDelay = one.delay;
    turnOn();
    if (one.state >= 0) {
        cardThread();
        g_mDoMemCd_control.mCardState = one.state;
        g_mDoMemCd_control.field_0x1fc8 = 1;
    }
    calls = troubled = 0;
    cardReturns = one.returns;
    foreign = one.from.foreign;
    ask(one.wish);
    bool cut = false;
    const auto planned = faults[0];
    try { play(); }
    catch (const PowerCut&) { cut = true; }
    catch (const Leaves&) { fail("the player was sent away"); }
    const unsigned made = calls;
    const bool stays = planned.at && planned.at <= made && (planned.kind == Fault::dead || planned.kind == Fault::gone) && !one.returns;
    if (!cut) {
        if (waiting) fail("the player was never told how a command went");
        if (!done && !complaints) fail("nothing was saved and nobody told the player");
        const bool refuses = one.from.foreign || (one.from.damaged && !one.wish.formats);
        if (!done && !stays && !refuses && one.clusters == ~0u) fail("the card works again, but the player cannot save");
        if (!done && !refuses && one.clusters != ~0u && !toldFull) fail("the card is full and the player was not told");
    }
    if (one.from.foreign && (done || card.size() != 1 || card.begin()->second->bytes != one.from.files.begin()->second))
        fail("the save of another version of the game was changed");
    // The next day: the card works.
    for (auto& fault : faults) fault.at = 0;
    const Save left = read();
    if (left != held && !(given && left == next)) fail("the power went, and a log was lost or changed");
    turnOn();
    freeClusters = ~0u;
    cardReturns = false;
    cardDelay = 0;
    if (tracing) trace += "  --- the next day\n";
    ask({Way::menu, 0, 0, true});
    playing = playedLog + 2;
    try { play(); } catch (const Leaves&) { fail("the player was sent away"); }
    if (done == one.from.foreign) fail(done ? "the save of another version of the game was replaced" : "saving does not work any more");
    if (!wrong) return made;
    ++failures;
    if (!tracing && failures <= 4) {
        std::printf("%s, %s in log %d%s%s, %u free clusters, %u folders, state %d: %s\n", one.from.what,
                    wayName[int(one.wish.way)], one.wish.to + 1, one.delay ? ", slow card thread" : "",
                    one.returns ? ", the card comes back" : "", one.clusters, one.folders, one.state, wrong);
        return ~0u;
    }
    return made;
}
void explain(const Case& one, Planned first, Planned second = {}) {
    faults[0] = first;
    faults[1] = second;
    tracing = true;
    run(one);
    tracing = false;
    --cases;
    --failures;
    std::fputs(trace.c_str(), stdout);
}
unsigned plain(const Case& one) {
    faults[0] = faults[1] = {};
    const unsigned made = run(one);
    if (made == ~0u) explain(one, {});
    return made;
}
void withFaults(Case one) {
    const unsigned last = plain(one);
    if (last == ~0u) return;
    for (unsigned at = 1; at <= last; ++at) for (const auto kind : everyFault) for (const bool returns : {false, true}) {
        if (returns && kind != Fault::dead && kind != Fault::gone) continue;
        one.returns = returns;
        faults[0] = {at, kind};
        if (run(one) == ~0u) explain(one, faults[0]);
    }
}
// The card is away for a while, from any call on.
void whileAway(const Case& one) {
    const unsigned last = plain(one);
    if (last == ~0u) return;
    for (unsigned at = 1; at <= last; ++at) for (const auto kind : {Fault::glitch, Fault::hidden}) for (unsigned next = 0; next <= 16; ++next) {
        faults[0] = {at, kind, next};
        if (run(one) == ~0u) explain(one, {at, kind, next});
    }
}
// The try after a failure fails as well, or the power goes in it.
void withTwoFaults(const Case& one) {
    const unsigned last = plain(one);
    if (last == ~0u) return;
    for (unsigned at = 1; at <= last; ++at) for (const auto kind : {Fault::error, Fault::doneButError, Fault::dropped, Fault::glitch, Fault::hidden})
        for (unsigned then = at + 1; then <= 2 * last; ++then) for (const auto second : {Fault::error, Fault::powerCut, Fault::tornLess, Fault::tornMore}) {
            const Planned planned[] = {{at, kind}, {then, second}};
            std::copy(planned, planned + 2, faults);
            const unsigned made = run(one);
            if (made == ~0u) explain(one, planned[0], planned[1]);
            if (made < then) break; // nothing left to fail
        }
}
Bytes container(const Save& save) {
    insert({}, ~0u);
    turnOn();
    faults[0] = faults[1] = {};
    cardThread();
    held = {};
    g_mDoMemCd_control.save(const_cast<u8*>(save.logs.data()), SAVEFILE_SIZE, 0);
    cardThread();
    return card.at(path("gci"))->bytes;
}
// The same save as a version before v1.0 wrote it.
Bytes oldFile(const Bytes& gci) {
    OldHeader old{};
    std::memcpy(old.magic, complete, 8);
    old.version = 1;
    decode(gci.data(), old.stat);
    Bytes all(oldStart + gci.size() - newStart);
    static_assert(sizeof(old) == oldStart);
    std::memcpy(all.data(), &old, sizeof(old));
    std::copy(gci.begin() + newStart, gci.end(), all.begin() + oldStart);
    return all;
}
Bytes cutAt(Bytes bytes, std::size_t size) { bytes.resize(size); return bytes; }
Bytes spoilt(Bytes bytes, int log, bool both) {
    for (const auto copy : copies) if (copy == copies[0] || both) bytes[startOf(bytes) + copy + log * logSize + 100] ^= 0x55;
    return bytes;
}
}
int answerTo(int) { return patient(); }

static void autoSaveCases(const Bytes& save, const Bytes& before) {
    wrong = nullptr; // container() seeded the card without a player command.
    namespace autosave = dusk::native::autosave;
    using Controller = mDoMemCd_Ctrl_c;
    auto& control = g_mDoMemCd_control;
    auto& enabled = dusk::native::prefs::current.autoSave;
    const auto snapshot = [](Save original, int slot, int value) {
        std::memset(&original.logs[slot * logSize], value, sizeof(dSv_save_c));
        mDoMemCdRWm_SetCheckSumGameData(original.logs.data(), slot);
        return original;
    };
    const auto original = saveOf(1, 2, 3);
    const auto updated = snapshot(original, 1, playedLog);
    const auto mount = [&](const Bytes& primary) {
        faults[0] = faults[1] = {};
        insert({"autosave", {{"gci", primary}, {"gci.backup", before}}}, ~0u);
        turnOn();
        cardThread();
        dusk::native::selectAutoSaveCard();
        autosave::playing = true;
        autosave::manual = autosave::areaHandled = false;
        autosave::result = 0;
        playing = playedLog;
        dataNum = 1;
        calls = 0;
    };
    const auto blocked = [&] {
        const auto command = control.mCardCommand;
        autosave::trigger();
        assert(control.mCardCommand == command && !calls && !autosave::result);
    };
    mount(save);
    enabled = 0;
    blocked();
    enabled = 1;
    for (bool* flag : {&mDoRst::reset, &mDoRst::returning, &mDoRst::shutdown, &dusk::IsShuttingDown,
                       &autosave::manual, &player.cargo, &player.canoe, &hasPlayer, &haveInfo,
                       &autosave::playing, &control.mInitialized, &dusk::native::prefs::speedrunActive,
                       &dusk::native::practice::moveActive, &dusk::native::practice::flyActive}) {
        *flag = !*flag;
        blocked();
        *flag = !*flag;
    }
    noFile = 1;
    blocked();
    noFile = 0;
    dataNum = SAVEDATA_NUM;
    blocked();
    dataNum = 1;
    for (const char* stage : {"F_SP102", "F_SP112"}) { stageName = stage; blocked(); }
    stageName = "D_MN01";
    control.mRunningCommand = Controller::COMM_RESTORE_e;
    blocked();
    control.mRunningCommand = Controller::COMM_NONE_e;
    control.mCardCommand = Controller::COMM_STORE_e;
    blocked();
    control.mCardCommand = Controller::COMM_NONE_e;
    for (int state = 0; state <= Controller::CARD_STATE_13_e; ++state) {
        if (state == Controller::CARD_STATE_READY_e) continue;
        control.mCardState = state;
        blocked();
    }
    control.mCardState = Controller::CARD_STATE_READY_e;
    for (bool* flag : {&event, &peek, &mDoRst::reset, &nextStage}) {
        *flag = true;
        autosave::enterArea();
        assert(control.isCardCommNone());
        *flag = false;
    }
    autosave::enterArea();
    assert(!control.isCardCommNone());
    // The snapshot, not a later frame, must win even if a second door opens.
    playing = 8;
    dataNum = 2;
    autosave::trigger();
    cardThread();
    assert(read() == updated && autosave::result == 1);
    assert(card.at(path("gci.backup"))->bytes == save);
    const auto first = card.at(path("gci"))->bytes;
    assert(!std::memcmp(first.data() + newStart + 0x4000, first.data() + newStart + 0x6000, SECTOR_SIZE));
    autosave::enterArea();
    assert(control.isCardCommNone());
    event = true; // the door itself is an event
    autosave::trigger();
    cardThread();
    event = false;
    assert(read() == snapshot(updated, 2, 8) && card.at(path("gci.backup"))->bytes == first);

    // Manual attach takes priority over a queued auto command; no result gets stolen.
    mount(save);
    autosave::trigger();
    ask({Way::menu, 0});
    play();
    assert(done && !wrong && read() == saveOf(playedLog, 2, 3) && !autosave::result);

    auto version = save, foreignCard = save, badStatus = save;
    version[newStart + 0x4004] = 99;
    foreignCard[3] = 'P';
    badStatus[7] = 0;
    for (const auto& bad : {version, foreignCard, badStatus, spoilt(save, 0, true), spoilt(save, 1, true),
                           cutAt(save, save.size() - 1)}) {
        mount(bad);
        autosave::trigger();
        cardThread();
        assert(autosave::result != 1 && card.at(path("gci"))->bytes == bad);
        assert(card.at(path("gci.backup"))->bytes == before);
    }
    mount(spoilt(save, 0, false));
    autosave::trigger();
    cardThread();
    assert(autosave::result == 1 && read() == updated);

    // A replaced file cannot be signed over, even if a menu remounts it and cancels.
    for (bool remount : {false, true}) {
        mount(save);
        card.at(path("gci"))->bytes = before;
        if (remount) { control.command_attach(); cardThread(); }
        autosave::trigger();
        cardThread();
        assert(autosave::result != 1 && card.at(path("gci"))->bytes == before);
    }
    // Fail each SD operation, including loss of power in the middle of a write.
    mount(save);
    autosave::trigger();
    cardThread();
    const unsigned total = calls;
    assert(total && autosave::result == 1);
    for (unsigned at = 1; at <= total; ++at) for (auto kind : everyFault) {
        mount(save);
        faults[0] = {at, kind};
        autosave::trigger();
        try { cardThread(); } catch (const PowerCut&) {}
        const auto left = read();
        assert(left == original || left == updated);
        if (autosave::result == 1) assert(left == updated);
    }
    mount(save);
    autosave::trigger();
    dusk::native::useTourCard();
    cardThread();
    assert(autosave::result != 1 && card.size() == 2 && card.at(path("gci"))->bytes == save);
    std::printf("PASS autosave: ownership, triggers, restrictions, slot copies and %u SD fault cases\n",
                total * unsigned(std::size(everyFault)));
}

// With a number it only runs that starting state, so that several can run at the same time; "count" says how many there are.
int main(int count, char** arguments) {
    const auto save = container(saveOf(1, 2, 3)), before = container(saveOf(4, 2, 3)), fresh = container(saveOf(1, 2, 0));
    if (count > 1 && !std::strcmp(arguments[1], "autosave")) {
        autoSaveCases(save, before);
        return 0;
    }
    const auto oldSave = oldFile(save), oldBefore = oldFile(before);
    Bytes later = oldSave, foreign = save, begun = save, oldBegun = oldSave;
    later[8] = 2; // the version of the container
    std::fill(begun.begin() + 44, begun.begin() + 48, 0xff);
    std::fill(begun.begin() + 60, begun.end(), 0xff);
    std::fill(begun.begin() + newStart, begun.end(), 0);
    auto& status = *reinterpret_cast<OldHeader*>(oldBegun.data());
    status.stat.commentAddr = status.stat.iconAddr = 0;
    status.stat.bannerFormat = status.stat.iconFormat = 0;
    std::fill(oldBegun.begin() + oldStart, oldBegun.end(), 0);
    foreign[3] = 'P';
    const std::vector<Start> starts{
        {"no save yet", {}, false, true},
        {"a save", {{"gci", save}}},
        {"a save and the one before", {{"gci", save}, {"gci.backup", before}}},
        {"a save with a new log", {{"gci", fresh}}},
        {"a save with a spoilt log that has a good copy", {{"gci", spoilt(save, 1, false)}}},
        {"a save with a spoilt log", {{"gci", spoilt(save, 1, true)}}},
        {"a save cut short and the one before", {{"gci", cutAt(save, save.size() / 2)}, {"gci.backup", before}}},
        {"a save cut to nothing and the one before", {{"gci", {}}, {"gci.backup", before}}},
        {"a save without its last byte and the one before", {{"gci", cutAt(save, save.size() - 1)}, {"gci.backup", before}}},
        {"a save cut short", {{"gci", cutAt(save, save.size() / 2)}}, true},
        {"a save cut to nothing", {{"gci", {}}}, false, true},
        {"a first save that stopped in it", {{"gci", begun}}, false, true},
        {"the save of another version of the game", {{"gci", foreign}}, true, false, true},
        {"an old save", {{"bin", oldSave}}},
        {"an old save of a beta", {{"beta bin", oldSave}}},
        {"an old save with a spoilt log that has a good copy", {{"bin", spoilt(oldSave, 1, false)}}},
        {"an old save cut short and the one before", {{"bin", cutAt(oldSave, oldSave.size() / 2)}, {"GZ2E.backup", oldBefore}}},
        {"an old save cut short", {{"bin", cutAt(oldSave, oldSave.size() / 2)}}, true},
        {"an old save of a later version", {{"bin", later}}, true},
        {"a first save of an older version that stopped in it", {{"bin", oldBegun}}, false, true},
        {"an older version stopped before it removed the save", {{"beta bin", oldBefore}, {"beta pending", oldSave}}},
        {"an older version stopped after it removed the save", {{"pending", oldSave}}},
    };
    if (count > 1 && !std::strcmp(arguments[1], "count")) { std::printf("%zu\n", starts.size()); return 0; }
    const std::vector<Wish> wishes{{Way::menu, 1}, {Way::whiteEvent, 2}, {Way::blackEvent, 0}, {Way::start, 0},
        {Way::copy, 2, 0}, {Way::erase, 1}, {Way::menu, 0, 0, true}, {Way::start, 0, 0, true}};
    const auto makesSense = [](const Start& from, const Wish& wish) {
        const bool needsLog = wish.way == Way::copy || wish.way == Way::erase;
        return !(needsLog && from.empty) && !(wish.formats && !from.damaged);
    };
    const long only = count > 1 ? std::atol(arguments[1]) : -1;
    const auto chosen = [&](const Start& from) { return only < 0 || &from == &starts[std::size_t(only) % starts.size()]; };
    for (const auto& from : starts) for (const auto& wish : wishes) {
        if (!chosen(from) || !makesSense(from, wish)) continue;
        for (const unsigned delay : {0u, 3u}) withFaults({from, wish, delay});
        // The other wishes make the same SD calls as one of these.
        if (wish.way == Way::menu || wish.way == Way::start || wish.way == Way::copy) whileAway({from, wish});
    }
    // A full card: some of these have room for the save, some for one of its two files, some for none.
    for (const auto& from : starts) for (const auto& wish : wishes) for (unsigned clusters = 0; clusters < 9; ++clusters)
        for (const unsigned made : {0u, 1u, 2u, 3u})
            if (chosen(from) && makesSense(from, wish) && (made == 3 || from.files.empty())) plain({from, wish, 0, false, clusters, made});
    // The first save on a card, and what a game that was reset in the middle of a command left behind.
    for (const auto& wish : wishes) if (chosen(starts[0]) && makesSense(starts[0], wish)) {
        for (const unsigned made : {0u, 1u, 2u}) withFaults({starts[0], wish, 0, false, ~0u, made});
    }
    for (const auto& from : starts) for (const auto& wish : wishes) if (chosen(from) && makesSense(from, wish))
        for (int state = 0; state <= mDoMemCd_Ctrl_c::CARD_STATE_13_e; ++state) plain({from, wish, 0, false, ~0u, 3, state});
    for (const bool uses : {false, true}) for (const unsigned from : {0u, 2u, 6u}) for (const unsigned way : {0u, 4u}) {
        usesFree = uses;
        if (chosen(starts[from]) && makesSense(starts[from], wishes[way])) withTwoFaults({starts[from], wishes[way]});
    }
    std::printf("%s save path: %u of %u cases went wrong\n", failures ? "FAIL" : "PASS", failures, cases);
    return failures ? 1 : 0;
}
