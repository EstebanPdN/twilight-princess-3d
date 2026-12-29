#pragma once
#include "d/d_save.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace dusk::native::saves {
// Work on a detached quest log, not the player in the title scene. In
// particular, dSv_player_item_c::setItem also changes live button assignments.
struct Editor {
    dSv_save_c draft;
    int wheel = 0, item = 0, bug = 0, letter = 0, fish = 0;
    int area = 0, chest = 0, sw = 0, pickup = 0, event = 0, bit = 0, character = 0;
    int linkSource = 0, horseSource = 0;
    const u8* logs = nullptr;

    struct Page { const char* name; int rows; };
    static constexpr Page pages[] = {
        {"Player", 8}, {"Names and time", 7}, {"Equipment", 8}, {"Item wheel", 5},
        {"Supplies", 8}, {"Capacity", 5}, {"Collection", 8}, {"Hidden skills", 7},
        {"Bugs and records", 8}, {"Area flags", 8}, {"Dungeon items", 8},
        {"Event flags", 4}, {"Minigames and options", 6}, {"Locations", 2},
        {"Weapons owned", 7}, {"Clothes and upgrades", 6}
    };
    struct Field {
        const char* label;
        char value[32];
    };
    struct Choice { u8 id; const char* text; };

    static bool safe(const u8* src) {
        // The game treats these fields as C strings and indexes the item wheel
        // directly with the four select/mix pairs when a log is loaded.
        dSv_player_c p;
        std::memcpy(&p, src, sizeof p);
        const auto& info = p.mPlayerInfo;
        const auto terminated = [](const auto& s) {
            for (unsigned char c : s) {
                if (!c) return true;
                if (c < 32 || c == 127) return false;
            }
            return false;
        };
        if (!terminated(info.mPlayerName) || !terminated(info.mHorseName) ||
            !terminated(p.mPlayerReturnPlace.mName) || !terminated(p.mHorsePlace.mName) ||
            !terminated(p.mPlayerFieldLastStayInfo.mName) || !terminated(p.mPlayerLastMarkInfo.mName)) return false;
        const auto& a = p.mPlayerStatusA;
        for (int i = 0; i < MAX_SELECT_ITEM; ++i) {
            if (a.mSelectItem[i] != 0xff && a.mSelectItem[i] >= MAX_ITEM_SLOTS) return false;
            if (a.mMixItem[i] != 0xff && (a.mMixItem[i] >= MAX_ITEM_SLOTS || a.mSelectItem[i] == 0xff)) return false;
        }
        return a.mMaxLife <= 100 && a.mWalletSize <= GIANT_WALLET && a.mTransformStatus <= TF_STATUS_WOLF;
    }
    void begin(const u8* data, int slot) {
        logs = data;
        linkSource = horseSource = slot;
        std::memcpy(&draft, data + slot * QUEST_LOG_SIZE, sizeof draft);
    }

    // A zero delta only formats the row. Do not normalize unrelated fields
    // when opening or scrolling through a log from another version.
    Field field(int page, int row, int delta = 0) {
        auto& p = draft.mPlayer;
        auto& a = p.mPlayerStatusA;
        auto& b = p.mPlayerStatusB;
        auto& r = p.mItemRecord;
        auto& cap = p.mItemMax.mItemMax;
        auto& region = draft.mSave[area].mBit;
        const int dir = (delta > 0) - (delta < 0);
        const auto text = [](const char* name, const char* format, auto... args) {
            Field out{name, {}};
            std::snprintf(out.value, sizeof out.value, format, args...);
            return out;
        };
        const auto number = [&](const char* label, auto& v, int high, int low = 0) {
            if (delta) v = std::clamp<long long>(static_cast<long long>(v) + delta, low, high);
            return text(label, "%lld", static_cast<long long>(v));
        };
        const auto flag = [&](const char* label, auto& v, unsigned index) {
            const unsigned mask = 1u << index;
            if (delta) v ^= mask;
            return text(label, "%s", (v & mask) ? "Yes" : "No");
        };
        const auto first = [&](const char* name, int id) {
            return flag(name, p.mGetItem.mItemFlags[id / 32], id % 32);
        };
        const auto story = [&](const char* name, int id) {
            auto& byte = draft.mEvent.mEvent[id >> 8];
            if (delta) byte ^= u8(id);
            return text(name, "%s", (byte & u8(id)) ? "Yes" : "No");
        };
        const auto choice = [&](const char* name, u8& v, const auto& list) {
            const int n = int(std::size(list));
            int i = 0;
            while (i < n && list[i].id != v) ++i;
            if (dir) {
                i = i == n ? 0 : (i + dir + n) % n;
                v = list[i].id;
            }
            return i == n ? text(name, "ID %02X", unsigned(v)) : text(name, "%s", list[i].text);
        };
        switch (page) {
        case 0:
            switch (row) {
            case 0: {
                auto out = number("Max life (fifths)", a.mMaxLife, 100, 15);
                if (delta && a.mLife > a.mMaxLife / 5 * 4) a.mLife = a.mMaxLife / 5 * 4;
                return out;
            }
            case 1: return number("Life (quarters)", a.mLife, a.mMaxLife / 5 * 4);
            case 2: {
                static constexpr Choice wallets[] = {{0,"Wallet"},{1,"Big"},{2,"Giant"}};
                auto out = choice("Wallet", a.mWalletSize, wallets);
                if (delta && a.mRupee > a.getRupeeMax()) a.mRupee = a.getRupeeMax();
                return out;
            }
            case 3: return number("Rupees", a.mRupee, a.getRupeeMax());
            case 4: {
                auto out = number("Max oil", a.mMaxOil, 65535);
                if (delta && a.mOil > a.mMaxOil) a.mOil = a.mMaxOil;
                return out;
            }
            case 5: return number("Oil", a.mOil, a.mMaxOil);
            case 6: {
                static constexpr Choice forms[] = {{0,"Human"},{1,"Wolf"}};
                return choice("Form", a.mTransformStatus, forms);
            }
            default: return number("Deaths", p.mPlayerInfo.mDeathCount, 65535);
            }
        case 1: {
            if (row == 0) return number("Letter position", character, 7);
            if (row <= 2) {
                char* s = row == 1 ? p.mPlayerInfo.mPlayerName : p.mPlayerInfo.mHorseName;
                constexpr char alphabet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-.'";
                if (delta && character <= int(std::strlen(s))) {
                    const int n = int(sizeof alphabet) - 1;
                    const char* at = std::strchr(alphabet, s[character]);
                    const int i = at && *at ? int(at - alphabet) : 0;
                    const bool append = !s[character];
                    s[character] = alphabet[(i + delta % n + n) % n];
                    if (append) s[character + 1] = 0;
                    if (character && s[character] == ' ' && !s[character + 1]) s[character] = 0;
                }
                return text(row == 1 ? "Player" : "Horse", "%.16s", s);
            }
            if (row == 3) {
                const float t = b.mTime;
                int minutes = t >= 0 && t < 360 ? int(t * 4) : 0;
                if (delta) {
                    minutes = (minutes + delta % 1440 + 1440) % 1440;
                    b.mTime = minutes * 0.25f;
                }
                return text("Time", "%02d:%02d", minutes / 60, minutes % 60);
            }
            if (row == 4) return number("Day", b.mDate, 65535);
            return row == 5 ? number("Transform flags", b.mTransformLevelFlag, 15) :
                              number("Twilight clear flags", b.mDarkClearLevelFlag, 7);
        }
        case 2: {
            static constexpr Choice tunics[] = {{dItemNo_WEAR_CASUAL_e,"Ordon"},{dItemNo_WEAR_KOKIRI_e,"Hero"},
                {dItemNo_WEAR_ZORA_e,"Zora"},{dItemNo_ARMOR_e,"Magic Armor"}};
            static constexpr Choice swords[] = {{255,"None"},{dItemNo_WOOD_STICK_e,"Wooden"},{dItemNo_SWORD_e,"Ordon"},
                {dItemNo_MASTER_SWORD_e,"Master"},{dItemNo_LIGHT_SWORD_e,"Light"}};
            static constexpr Choice shields[] = {{255,"None"},{dItemNo_WOOD_SHIELD_e,"Wooden"},
                {dItemNo_SHIELD_e,"Ordon"},{dItemNo_HYLIA_SHIELD_e,"Hylian"}};
            static constexpr Choice scents[] = {{255,"None"},{dItemNo_SMELL_YELIA_POUCH_e,"Ilia"},
                {dItemNo_SMELL_PUMPKIN_e,"Pumpkin"},{dItemNo_SMELL_POH_e,"Poe"},{dItemNo_SMELL_FISH_e,"Reekfish"},
                {dItemNo_SMELL_CHILDREN_e,"Youth"},{dItemNo_SMELL_MEDICINE_e,"Medicine"}};
            if (row == 0) return choice("Clothes", a.mSelectEquip[row], tunics);
            if (row == 1) return choice("Sword", a.mSelectEquip[row], swords);
            if (row == 2) return choice("Shield", a.mSelectEquip[row], shields);
            if (row == 3) return choice("Scent", a.mSelectEquip[row], scents);
            static const char* const buttons[] = {"X slot", "Y slot", "I slot", "II slot"};
            auto& slot = a.mSelectItem[row - 4];
            if (dir) {
                int next = slot == 255 ? 24 : slot;
                do next = (next + dir + 25) % 25; while (next < 24 && p.mItem.mItems[next] == 255);
                slot = next == 24 ? 255 : next;
                a.mMixItem[row - 4] = 255;
            }
            return slot == 255 ? text(buttons[row - 4], "None") : text(buttons[row - 4], "%d", int(slot));
        }
        case 3: {
            if (row == 0) {
                const auto out = number("Wheel slot", wheel, 23);
                if (wheel != 7) return out;
                // Slot 7 does not occur in the game's wheel order.
                wheel += dir;
                return text("Wheel slot", "%d", wheel);
            }
            if (row == 2) return number("Item ID (decimal)", item, 255);
            if (row == 3) return first("Obtained item ID", item);
            if (row == 4) return flag("Hero clothes", p.mCollect.mItem[COLLECT_CLOTHING], KOKIRI_CLOTHES_FLAG);
            static constexpr Choice defaults[] = {
                {dItemNo_BOOMERANG_e,"Boomerang"},{dItemNo_KANTERA_e,"Lantern"},{dItemNo_SPINNER_e,"Spinner"},
                {dItemNo_HVY_BOOTS_e,"Iron Boots"},{dItemNo_BOW_e,"Bow"},{dItemNo_HAWK_EYE_e,"Hawkeye"},
                {dItemNo_IRONBALL_e,"Ball and Chain"},{255,"None"},{dItemNo_COPY_ROD_e,"Dominion Rod"},
                {dItemNo_HOOKSHOT_e,"Clawshot"},{dItemNo_W_HOOKSHOT_e,"Double Clawshots"}
            };
            static constexpr Choice bottles[] = {{255,"None"},{dItemNo_EMPTY_BOTTLE_e,"Empty bottle"},
                {dItemNo_RED_BOTTLE_e,"Red potion"},{dItemNo_BLUE_BOTTLE_e,"Blue potion"},{dItemNo_MILK_BOTTLE_e,"Milk"},
                {dItemNo_HALF_MILK_BOTTLE_e,"Half milk"},{dItemNo_OIL_BOTTLE_e,"Oil"},{dItemNo_WATER_BOTTLE_e,"Water"},
                {dItemNo_FAIRY_e,"Fairy"},{dItemNo_FAIRY_DROP_e,"Fairy tears"},{dItemNo_BEE_CHILD_e,"Bee larva"},
                {dItemNo_WORM_e,"Worm"},{dItemNo_HOT_SPRING_e,"Hot spring"},{dItemNo_LV1_SOUP_e,"Simple soup"},
                {dItemNo_LV2_SOUP_e,"Good soup"},{dItemNo_LV3_SOUP_e,"Superb soup"},{dItemNo_UGLY_SOUP_e,"Nasty soup"},
                {dItemNo_CHUCHU_RARE_e,"Rare jelly"},{dItemNo_CHUCHU_RED_e,"Red jelly"},{dItemNo_CHUCHU_BLUE_e,"Blue jelly"},
                {dItemNo_CHUCHU_YELLOW_e,"Yellow jelly"},{dItemNo_CHUCHU_PURPLE_e,"Purple jelly"}};
            static constexpr Choice bombs[] = {{255,"None"},{dItemNo_BOMB_BAG_LV1_e,"Empty bag"},
                {dItemNo_NORMAL_BOMB_e,"Bombs"},{dItemNo_WATER_BOMB_e,"Water bombs"},{dItemNo_POKE_BOMB_e,"Bomblings"}};
            static constexpr Choice bows[] = {{255,"None"},{dItemNo_BOW_e,"Bow"},{dItemNo_LIGHT_ARROW_e,"Light arrow"}};
            static constexpr Choice ooccoo[] = {{255,"None"},{dItemNo_DUNGEON_EXIT_e,"Ooccoo"},
                {dItemNo_DUNGEON_BACK_e,"Ooccoo Jr."},{dItemNo_TKS_LETTER_e,"Ooccoo note"},
                {dItemNo_LV7_DUNGEON_EXIT_e,"Sky Ooccoo"}};
            static constexpr Choice notes[] = {{255,"None"},{dItemNo_RAFRELS_MEMO_e,"Auru memo"},
                {dItemNo_ASHS_SCRIBBLING_e,"Ashei sketch"}};
            static constexpr Choice rods[] = {{255,"None"},{dItemNo_FISHING_ROD_1_e,"Rod"},{dItemNo_ZORAS_JEWEL_e,"Earring"},
                {dItemNo_BEE_ROD_e,"Rod + larva"},{dItemNo_WORM_ROD_e,"Rod + worm"},{dItemNo_JEWEL_ROD_e,"Coral rod"},
                {dItemNo_JEWEL_BEE_ROD_e,"Coral + larva"},{dItemNo_JEWEL_WORM_ROD_e,"Coral + worm"}};
            static constexpr Choice trade[] = {{255,"None"},{dItemNo_HORSE_FLUTE_e,"Horse call"},
                {dItemNo_LETTER_e,"Letter"},{dItemNo_BILL_e,"Invoice"},{dItemNo_WOOD_STATUE_e,"Wood statue"},
                {dItemNo_IRIAS_PENDANT_e,"Ilia charm"}};
            static constexpr Choice books[] = {{255,"None"},{dItemNo_ANCIENT_DOCUMENT_e,"Sky book"},
                {dItemNo_AIR_LETTER_e,"Partial book"},{dItemNo_ANCIENT_DOCUMENT2_e,"Filled book"}};
            auto& v = p.mItem.mItems[wheel];
            const auto pick = [&]() {
                if (wheel == SLOT_4) return choice("Item", v, bows);
                if (wheel == SLOT_18) return choice("Item", v, ooccoo);
                if (wheel == SLOT_19) return choice("Item", v, notes);
                if (wheel == SLOT_20) return choice("Item", v, rods);
                if (wheel == SLOT_21) return choice("Item", v, trade);
                if (wheel == SLOT_22) return choice("Item", v, books);
                if (wheel >= SLOT_15 && wheel <= SLOT_17) return choice("Item", v, bombs);
                if (wheel >= SLOT_11 && wheel <= SLOT_14) return choice("Item", v, bottles);
                const Choice basic[] = {{255,"None"}, wheel == SLOT_23 ? Choice{dItemNo_PACHINKO_e,"Slingshot"} : defaults[wheel]};
                return choice("Item", v, basic);
            };
            auto out = pick();
            if (dir) {
                for (int i = 0; i < MAX_SELECT_ITEM; ++i) {
                    if (a.mSelectItem[i] == wheel || a.mMixItem[i] == wheel) a.mMixItem[i] = 255;
                    if (v == 255 && a.mSelectItem[i] == wheel) a.mSelectItem[i] = 255;
                }
                p.mItem.setLineUpItem();
            }
            return out;
        }
        case 4:
            if (row == 0) return number("Arrows", r.mArrowNum, cap[ARROW_MAX]);
            if (row <= 3) {
                static const char* const bags[] = {"Bag 1", "Bag 2", "Bag 3"};
                return number(bags[row - 1], r.mBombNum[row - 1], 99);
            } else {
                static const char* const bottles[] = {"Bottle 1", "Bottle 2", "Bottle 3", "Bottle 4"};
                return number(bottles[row - 4], r.mBottleNum[row - 4], 99);
            }
        case 5:
            switch (row) {
            case 0: return number("Slingshot seeds", r.mPachinkoNum, 50);
            case 1: return number("Arrow capacity", cap[ARROW_MAX], 100, 1);
            case 2: return number("Bomb capacity", cap[NORMAL_BOMB_MAX], 99, 1);
            case 3: return number("Water bomb capacity", cap[WATER_BOMB_MAX], 99, 1);
            default: return number("Bombling capacity", cap[POKE_BOMB_MAX], 99, 1);
            }
        case 6: {
            static const char* const shadows[] = {"Forest shadow", "Mines shadow", "Lakebed shadow"};
            static const char* const shards[] = {"Mirror base", "Snowpeak shard", "Time shard", "Sky shard"};
            if (row < 3) return flag(shadows[row], p.mCollect.mCrystal, row);
            if (row < 7) return flag(shards[row - 3], p.mCollect.mMirror, row - 3);
            return number("Poe souls", p.mCollect.mPohNum, 60);
        }
        case 7: {
            static const char* const skills[] = {"Ending Blow", "Shield Attack", "Back Slice", "Helm Splitter",
                "Mortal Draw", "Jump Strike", "Great Spin"};
            using E = dSv_event_flag_c;
            static constexpr u16 ids[] = {E::F_0339, E::F_0338, E::F_0340, E::F_0341, E::F_0342, E::F_0343, E::F_0344};
            return story(skills[row], ids[row]);
        }
        case 8: {
            if (row == 0) {
                static const char* const bugs[] = {"Beetle","Butterfly","Stag beetle","Grasshopper","Phasmid","Pill bug",
                    "Mantis","Ladybug","Snail","Dragonfly","Ant","Dayfly"};
                if (dir) bug = (bug + dir + 24) % 24;
                return text("Bug", "%s %c", bugs[bug / 2], bug % 2 ? 'F' : 'M');
            }
            if (row == 1) return first("Caught", dItemNo_M_BEETLE_e + bug);
            if (row == 2) {
                using E = dSv_event_flag_c;
                static constexpr u16 ids[] = {E::F_0401,E::F_0402,E::F_0403,E::F_0404,E::F_0405,E::F_0406,
                    E::F_0407,E::F_0408,E::F_0409,E::F_0410,E::F_0411,E::F_0412,E::F_0413,E::F_0414,E::F_0415,
                    E::F_0416,E::F_0417,E::F_0418,E::F_0419,E::F_0420,E::F_0421,E::F_0422,E::F_0423,E::F_0424};
                return story("Given to Agitha", ids[bug]);
            }
            if (row == 3) return number("Letter (0-15)", letter, 15);
            if (row == 4) {
                auto& mail = p.mLetterInfo;
                auto out = flag("Received", mail.mLetterGetFlags[0], letter);
                if (dir) {
                    auto& order = mail.mGetNumber;
                    int n = 0;
                    for (auto id : order) if (id && id != letter + 1) order[n++] = id;
                    if ((mail.mLetterGetFlags[0] & (1u << letter)) && n < 64) order[n++] = letter + 1;
                    std::fill(order + n, order + 64, 0);
                }
                return out;
            }
            if (row == 5) {
                static const char* const species[] = {"Bass", "Loach", "Pike", "Catfish", "Reekfish", "Greengill"};
                if (dir) fish = (fish + dir + 6) % 6;
                return text("Fish", "%s", species[fish]);
            }
            return row == 6 ? number("Caught", p.mFishingInfo.mFishCount[fish], 999) :
                              number("Biggest (cm)", p.mFishingInfo.mMaxSize[fish], 255);
        }
        case 9:
            switch (row) {
            case 0: return number("Save area", area, dSv_save_c::STAGE_MAX - 1);
            case 1: return number("Small keys", region.mKeyNum, 99);
            case 2: return number("Chest number", chest, 63);
            case 3: return flag("Opened", region.mTbox[chest / 32], chest % 32);
            case 4: return number("Switch number", sw, 127);
            case 5: return flag("Enabled", region.mSwitch[sw / 32], sw % 32);
            case 6: return number("Pickup number", pickup, 31);
            default: return flag("Collected", region.mItem[0], pickup);
            }
        case 10: {
            static const char* const flags[] = {"Map", "Compass", "Boss key", "Boss defeated", "Heart container",
                "Boss demo", "Ooccoo note", "Miniboss defeated"};
            return flag(flags[row], region.mDungeonItem, row);
        }
        case 11:
            if (row == 0) return number("Event byte", event, 255);
            if (row == 1) return number("Bit", bit, 7);
            if (row == 2) return flag("Enabled", draft.mEvent.mEvent[event], bit);
            return number("Byte value", draft.mEvent.mEvent[event], 255);
        case 12:
            switch (row) {
            case 0: return number("STAR time (ms)", draft.mMiniGame.mHookGameTime, 3599999);
            case 1: return number("Race time (ms)", draft.mMiniGame.mRaceGameTime, 3599999);
            case 2: return number("Fruit-Pop-Flight", draft.mMiniGame.mBalloonScore, 9999999);
            case 3: return flag("Vibration", p.mConfig.mVibration, 0);
            case 4: return flag("Switch targeting", p.mConfig.mAttentionType, 0);
            default: {
                static constexpr Choice sounds[] = {{0,"Mono"},{1,"Stereo"},{2,"Surround"}};
                return choice("Sound", p.mConfig.mSoundMode, sounds);
            }
            }
        case 14: {
            static constexpr Choice weapons[] = {{dItemNo_WOOD_STICK_e,"Wooden Sword"},{dItemNo_SWORD_e,"Ordon Sword"},
                {dItemNo_MASTER_SWORD_e,"Master Sword"},{dItemNo_LIGHT_SWORD_e,"Light Sword"},
                {dItemNo_WOOD_SHIELD_e,"Wooden Shield"},{dItemNo_SHIELD_e,"Ordon Shield"},{dItemNo_HYLIA_SHIELD_e,"Hylian Shield"}};
            return first(weapons[row].text, weapons[row].id);
        }
        case 15: {
            static constexpr Choice upgrades[] = {{dItemNo_WEAR_CASUAL_e,"Ordon Clothes"},
                {dItemNo_WEAR_KOKIRI_e,"Hero's Clothes"},{dItemNo_WEAR_ZORA_e,"Zora Armor"},
                {dItemNo_ARMOR_e,"Magic Armor"},{dItemNo_BOMB_BAG_LV2_e,"Giant Bomb Bag"},
                {dItemNo_SHADOW_CRYSTAL_e,"Shadow Crystal"}};
            return first(upgrades[row].text, upgrades[row].id);
        }
        default: {
            // A room and spawn are meaningful only for a specific stage. Use
            // complete locations from logs on this card, never arbitrary IDs.
            int& source = row ? horseSource : linkSource;
            if (dir) {
                dSv_player_c from;
                do {
                    source = (source + dir + 3) % 3;
                    std::memcpy(&from, logs + source * QUEST_LOG_SIZE, sizeof from);
                } while (!from.mPlayerInfo.mPlayerName[0]);
                if (row) p.mHorsePlace = from.mHorsePlace;
                else p.mPlayerReturnPlace = from.mPlayerReturnPlace;
            }
            const auto& place = p.mPlayerReturnPlace;
            return row ? text("Horse from log", "%d: %.8s / %d", source + 1, p.mHorsePlace.mName, int(p.mHorsePlace.mRoomNo)) :
                         text("Start from log", "%d: %.8s / %d", source + 1, place.mName, int(place.mRoomNo));
        }
        }
    }
};
} // namespace dusk::native::saves
