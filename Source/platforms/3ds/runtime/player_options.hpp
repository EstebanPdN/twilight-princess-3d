#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <iterator>

namespace dusk::native::prefs {
// Game-thread state. Audio reads a single published word per subframe.
// Separate from the region-specific, interchangeable GameCube save.
inline constexpr unsigned gameplaySlots = 64, armorSlot = 38, multiplierSlot = 39;
constexpr unsigned choiceCount(unsigned slot) { return slot == armorSlot ? 5 : slot == multiplierSlot ? 4 : 2; }
struct Settings {
    unsigned classic = 0, unlocked = 1, shadows = 2, counter = 1;
    unsigned volume = 100, mono = 0, gyro = 100, stick = 100, invert = 0, aim = 1, lockGyro = 0;
    unsigned char gameplay[gameplaySlots]{};
    unsigned fpsCorner = 0, hudScale = 100, dollRotation = 0, mapBackground = 1, tvCheck = 0;
    unsigned bloom = 1, bloomStrength = 100, depthOfField = 1, waterRefraction = 1;
    unsigned noActorDistanceCull = 0, removeBars = 0, classicMenus = 0, hqMarkers = 1;
    unsigned mainMusic = 100, subMusic = 100, fanfare = 100, effects = 100, reverb = 0, menuSounds = 1;
    unsigned gyroY = 100, stickY = 100, gyroDeadband = 0, gyroSmoothing = 0, gyroInvert = 0;
    unsigned touchControls = 1, touchLayout = 0, touchTargeting = 0, touchCameraX = 100, touchCameraY = 100;
    unsigned showInputViewerGyro = 0, autoSave = 0, enhancedMapMenus = 0;
    unsigned firstPersonButton = 0, midnaButton = 0, mapButton = 0, minimapButton = 0, pauseButton = 0;
    bool bindingsValid() const {
        unsigned used = 0;
        for (unsigned key : {firstPersonButton, midnaButton, mapButton, minimapButton, pauseButton}) {
            if (!key) continue;
            if (key > 6 || (used & (1u << key))) return false;
            used |= 1u << key;
        }
        // Preserve a way to open the wheel, call Midna and open the map.
        return (used & 0x60) != 0x60 && (midnaButton || (used & 0x06) != 0x06) &&
               (mapButton || (used & 0x18) != 0x18);
    }
    void cycleBinding(unsigned& value, int direction) {
        do value = (int(value) + direction + 7) % 7; while (!bindingsValid());
    }
    bool operator==(const Settings&) const = default;
    bool valid() const;
    float hudFactor() const { return hudScale * .01f; }
    bool hideBars(bool event) const {
        return removeBars == 1 || removeBars == (event ? 3u : 2u);
    }
    float aspect() const { return classic ? 4.f/3 : 5.f/3; }
    int axis(int raw, unsigned mask) const {
        // Preserve the existing dead zone; never boost idle drift.
        int mag = raw < 0 ? -raw : raw;
        if (mag > 19) mag = 19 + ((mag - 19) * int(mask == 2 ? stickY : stick) + 50) / 100;
        mag = std::min(mag,156);
        return ((raw < 0) != bool(invert & mask)) ? -mag : mag;
    }
};
// TP4 retains the complete TP3 prefix. The order here is the wire format,
// independent of the translated menu, its page order and the gameplay slots.
struct Field {
    unsigned Settings::*member;
    unsigned max = 1, min = 0, step = 1;
    constexpr bool accepts(unsigned v) const { return v >= min && v <= max && !((v - min) % step); }
};
inline constexpr Field extra[] = {
    {&Settings::fpsCorner,3}, {&Settings::hudScale,200,50,5}, {&Settings::dollRotation},
    {&Settings::mapBackground}, {&Settings::tvCheck}, {&Settings::bloom,2},
    {&Settings::bloomStrength,100,0,10}, {&Settings::depthOfField}, {&Settings::waterRefraction},
    {&Settings::noActorDistanceCull}, {&Settings::removeBars,3}, {&Settings::classicMenus}, {&Settings::hqMarkers},
    {&Settings::mainMusic,100,0,10}, {&Settings::subMusic,100,0,10},
    {&Settings::fanfare,100,0,10}, {&Settings::effects,100,0,10}, {&Settings::reverb}, {&Settings::menuSounds},
    {&Settings::gyroY,400,10,5}, {&Settings::stickY,200,30,5}, {&Settings::gyroDeadband,50},
    {&Settings::gyroSmoothing,100}, {&Settings::gyroInvert,3}, {&Settings::touchControls},
    {&Settings::touchLayout,2}, {&Settings::touchTargeting,2},
    {&Settings::touchCameraX,400,25,5}, {&Settings::touchCameraY,400,25,5},
    {&Settings::showInputViewerGyro}, {&Settings::autoSave}, {&Settings::enhancedMapMenus},
    {&Settings::firstPersonButton,6}, {&Settings::midnaButton,6}, {&Settings::mapButton,6},
    {&Settings::minimapButton,6}, {&Settings::pauseButton,6}
};
inline bool Settings::valid() const {
    for (unsigned i = 0; i < gameplaySlots; ++i)
        if (gameplay[i] >= choiceCount(i)) return false;
    for (auto f : extra) if (!f.accepts(this->*f.member)) return false;
    return bindingsValid() && classic <= 1 && unlocked <= 1 && shadows <= 2 && counter <= 1 &&
           volume <= 200 && !(volume % 10) && mono <= 2 && aim <= 1 && lockGyro <= 1 &&
           gyro >= 10 && gyro <= 400 && !(gyro % 5) && stick >= 30 && stick <= 200 &&
           !(stick % 5) && invert <= 3;
}
inline Settings current, saved;
// The card thread and the gameplay rules must agree for the whole session.
inline constexpr unsigned speedrunSlot = 54;
inline bool speedrunActive = false;
inline bool longDrawRange() { return current.noActorDistanceCull && !speedrunActive; }
constexpr bool restricted(unsigned slot) {
    // Dusklight speedrun overrides: transitions, movement/mash, spin,
    // drops/death, Sun's Song, recording, armor/damage, cheats and practice.
    return slot == 2 || (slot >= 12 && slot <= 15) || (slot >= 26 && slot <= 28) ||
           slot == 33 || slot == 36 || (slot >= armorSlot && slot < speedrunSlot) ||
           (slot > speedrunSlot && slot <= 59);
}
inline unsigned shadowLimit = 2;
inline std::atomic<unsigned> mix{100};
inline void publishAudio() {
    const unsigned output = current.mono == 2 ? 1024u : current.mono << 8;
    mix.store(current.volume | output | (current.reverb << 9),std::memory_order_relaxed);
}
inline constexpr char path[] = "sdmc:/3ds/zeldatp/options.cfg";
inline constexpr char temp[] = "sdmc:/3ds/zeldatp/options.tmp";
inline constexpr char backup[] = "sdmc:/3ds/zeldatp/options.bak";
enum class Result { missing, unusable, ioError, ready };
inline Result inspect(const char* name, Settings& out) {
    FILE* f = std::fopen(name,"rb");
    if (!f) return errno == ENOENT ? Result::missing : Result::ioError;
    char text[96 + gameplaySlots + 4 * std::size(extra)]{};
    const auto n = std::fread(text,1,sizeof(text)-1,f);
    const bool eof = std::feof(f), error = std::ferror(f);
    if (std::fclose(f) || error) return Result::ioError;
    Settings s;
    const int version = !std::strncmp(text,"TP1 ",4) ? 1
                      : !std::strncmp(text,"TP2 ",4) ? 2
                      : !std::strncmp(text,"TP3 ",4) ? 3
                      : !std::strncmp(text,"TP4 ",4) ? 4 : 0;
    if (!eof || !version) return Result::unusable;
    int numbers = 0;
    if (std::sscanf(text+4,"%3u %3u %3u %3u %3u %3u %3u %3u %3u %3u %n",
            &s.classic,&s.unlocked,&s.shadows,&s.counter,&s.volume,&s.mono,
            &s.gyro,&s.stick,&s.invert,&s.aim,&numbers) != 10 || numbers <= 0) return Result::unusable;
    const char* tail = text + 4 + numbers;
    // TP1: original settings only.
    // TP2: v1.2 lock-on gyro ("TP2 ... <0|1> END"), or the earlier
    //      gameplay-option layout ("TP2 ... <64 flags> END").
    // TP3: lock-on gyro followed by the 64 gameplay option digits.
    if (version == 2 && (tail[0]=='0' || tail[0]=='1') && tail[1]==' ') {
        s.lockGyro = unsigned(tail[0]-'0');
        tail += 2;
    } else if (version >= 2) {
        if (version >= 3) {
            if ((tail[0]!='0' && tail[0]!='1') || tail[1]!=' ') return Result::unusable;
            s.lockGyro = unsigned(tail[0]-'0');
            tail += 2;
        }
        if (int(n) < int(tail - text) + int(gameplaySlots) + 4) return Result::unusable;
        for (unsigned i = 0; i < gameplaySlots; ++i) {
            if (tail[i] < '0' || tail[i] > '9') return Result::unusable;
            s.gameplay[i] = unsigned(tail[i]-'0');
        }
        tail += gameplaySlots;
        if (tail[0] != ' ') return Result::unusable;
        ++tail;
    }
    if (version == 4) {
        for (auto field : extra) {
            unsigned value = 0;
            const char* begin = tail;
            while (*tail >= '0' && *tail <= '9' && tail - begin < 3)
                value = value * 10 + unsigned(*tail++ - '0');
            if (tail == begin || *tail++ != ' ') return Result::unusable;
            s.*field.member = value;
        }
    } else {
        if (s.mono > 1 || s.gyro > 200 || s.gyro % 10 || s.stick % 10) return Result::unusable;
        s.gyroY = s.gyro;
        s.stickY = s.stick;
    }
    const int end = int(tail - text) + 3;
    if (std::strncmp(tail,"END",3) ||
        !((end+1 == int(n) && text[end]=='\n') ||
          (end+2 == int(n) && text[end]=='\r' && text[end+1]=='\n')) || !s.valid())
        return Result::unusable;
    out = s;
    return Result::ready;
}
inline bool read(const char* name, Settings& out) { return inspect(name,out)==Result::ready; }
inline bool anyGameplay(const Settings& s) {
    for (auto value : s.gameplay) if (value) return true;
    return false;
}
inline bool write(const Settings& s) {
    if (!s.valid()) return false;
    Settings check;
    const Result main = inspect(path,check);
    if (main == Result::ioError) return false;
    // Never truncate the only readable settings after an interrupted rename.
    if (main != Result::ready) {
        const auto old = inspect(backup,check);
        const auto pending = inspect(temp,check);
        if (old == Result::ioError || pending == Result::ioError) return false;
        if (old != Result::ready && pending == Result::ready) {
            // FAT does not replace an existing destination on rename.
            if (old == Result::unusable && std::remove(backup)) return false;
            if (std::rename(temp,backup)) return false;
        }
    }
    FILE* f = std::fopen(temp,"wb");
    if (!f) return false;
    int n = 0;
    const bool gameplay = anyGameplay(s);
    Settings legacy;
    legacy.gyroY = s.gyro;
    legacy.stickY = s.stick;
    bool extended = s.mono > 1 || s.gyro > 200 || s.gyro % 10 || s.stick % 10;
    for (auto field : extra) extended |= s.*field.member != legacy.*field.member;
    if (!extended && !gameplay && !s.lockGyro) {
        // Keep writing the original format while the new options are off.
        n = std::fprintf(f,"TP1 %u %u %u %u %u %u %u %u %u %u END\n",
            s.classic,s.unlocked,s.shadows,s.counter,s.volume,s.mono,
            s.gyro,s.stick,s.invert,s.aim);
    } else if (!extended && !gameplay) {
        n = std::fprintf(f,"TP2 %u %u %u %u %u %u %u %u %u %u 1 END\n",
            s.classic,s.unlocked,s.shadows,s.counter,s.volume,s.mono,
            s.gyro,s.stick,s.invert,s.aim);
    } else {
        char flags[gameplaySlots + 1]{};
        for (unsigned i = 0; i < gameplaySlots; ++i) flags[i] = char('0' + s.gameplay[i]);
        n = std::fprintf(f,"TP%d %u %u %u %u %u %u %u %u %u %u %u %s ",extended ? 4 : 3,
            s.classic,s.unlocked,s.shadows,s.counter,s.volume,s.mono,
            s.gyro,s.stick,s.invert,s.aim,s.lockGyro,flags);
        if (extended) {
            for (auto field : extra)
                if (std::fprintf(f,"%u ",s.*field.member) < 0) n = -1;
        }
        if (std::fputs("END\n",f) < 0) n = -1;
    }
    if (std::fclose(f) || n <= 0 || !read(temp,check) || !(check == s)) return false;
    if (main == Result::ready) {
        std::remove(backup);
        if (std::rename(path,backup)) return false;
    } else if (main == Result::unusable && std::remove(path)) return false;
    if (std::rename(temp,path)) {
        if (main == Result::ready) std::rename(backup,path);
        return false;
    }
    return true;
}
inline unsigned preferredShadows = 2;
inline void applyShadowGuard(bool guard) {
    shadowLimit = guard ? 1 : 2;
    current.shadows = std::min(preferredShadows,shadowLimit);
    saved.shadows = current.shadows;
}
// Recover in memory. Until the player explicitly saves, preserve unreadable,
// newer or partial files (and any good backup) exactly as found.
inline bool load(unsigned shadows, bool gyroAllowed, bool guard) {
    current = {};
    current.shadows = std::min(shadows,2u);
    current.aim = gyroAllowed;
    bool created = false;
    const Result main = inspect(path,current);
    if (main != Result::ready) {
        const Result old = inspect(backup,current);
        if (old != Result::ready) {
            const Result pending = inspect(temp,current);
            if (main == Result::missing && old == Result::missing && pending == Result::missing)
                created = write(current);
        }
    }
    // A GPU safety limit applies to this run. Changing e.g. volume should
    // not persist that limit as the player's choice on the next release.
    preferredShadows = current.shadows;
    speedrunActive = current.gameplay[speedrunSlot] != 0;
    saved = current;
    applyShadowGuard(guard);
    publishAudio();
    return created;
}
inline bool save() {
    if (current == saved) return true;
    Settings s = current;
    if (s.shadows == saved.shadows) s.shadows = preferredShadows;
    if (!write(s)) return false;
    preferredShadows = s.shadows;
    saved = current;
    return true;
}
}
