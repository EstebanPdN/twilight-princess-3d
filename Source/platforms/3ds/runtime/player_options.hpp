#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace dusk::native::prefs {
// Game-thread state. Audio reads a single published word per subframe.
// Separate from the region-specific, interchangeable GameCube save.
inline constexpr unsigned gameplaySlots = 64, mirrorSlot = 37, armorSlot = 38, multiplierSlot = 39;
constexpr unsigned choiceCount(unsigned slot) { return slot == armorSlot ? 5 : slot == multiplierSlot ? 4 : 2; }
struct Settings {
    unsigned classic = 0, unlocked = 1, shadows = 2, counter = 1;
    unsigned volume = 100, mono = 0, gyro = 100, stick = 100, invert = 0, aim = 1;
    unsigned char gameplay[gameplaySlots]{};
    bool operator==(const Settings&) const = default;
    bool valid() const {
        for (unsigned i = 0; i < gameplaySlots; ++i)
            if (gameplay[i] >= choiceCount(i)) return false;
        return classic <= 1 && unlocked <= 1 && shadows <= 2 && counter <= 1 &&
               volume <= 200 && !(volume % 10) && mono <= 1 &&
               aim <= 1 && gyro >= 10 && gyro <= 200 && !(gyro % 10) && stick >= 30 && stick <= 200 &&
               !(stick % 10) && invert <= 3;
    }
    float aspect() const { return classic ? 4.f/3 : 5.f/3; }
    int axis(int raw, unsigned mask) const {
        // Preserve the existing dead zone; never boost idle drift.
        int mag = raw < 0 ? -raw : raw;
        if (mag > 19) mag = 19 + ((mag - 19) * int(stick) + 50) / 100;
        mag = std::min(mag,156);
        return ((raw < 0) != bool(invert & mask)) ? -mag : mag;
    }
};
inline Settings current, saved;
inline unsigned shadowLimit = 2;
inline std::atomic<unsigned> mix{100};
inline constexpr unsigned mirrorPan = 1u << 9;
inline void publishAudio() {
    mix.store(current.volume | (current.mono << 8) | (current.gameplay[mirrorSlot] ? mirrorPan : 0),
              std::memory_order_relaxed);
}
inline constexpr char path[] = "sdmc:/3ds/zeldatp/options.cfg";
inline constexpr char temp[] = "sdmc:/3ds/zeldatp/options.tmp";
inline constexpr char backup[] = "sdmc:/3ds/zeldatp/options.bak";
inline bool read(const char* name, Settings& out) {
    FILE* f = std::fopen(name,"rb");
    if (!f) return false;
    char text[96 + gameplaySlots]{};
    const auto n = std::fread(text,1,sizeof(text)-1,f);
    const bool ok = std::feof(f) && !std::ferror(f);
    std::fclose(f);
    Settings s;
    int end = 0;
    if (!ok || (text[2] != '1' && text[2] != '2') ||
        std::sscanf(text,"TP%*c %3u %3u %3u %3u %3u %3u %3u %3u %3u %3u %n",
            &s.classic,&s.unlocked,&s.shadows,&s.counter,&s.volume,&s.mono,
            &s.gyro,&s.stick,&s.invert,&s.aim,&end) != 10) return false;
    if (text[2] == '2') {
        if (end + gameplaySlots + 5 != n) return false;
        for (auto& value : s.gameplay) value = text[end++] - '0';
        if (text[end++] != ' ') return false;
    }
    if (end + 4 != int(n) || std::memcmp(text + end, "END\n", 4) || !s.valid()) return false;
    out = s;
    return true;
}
inline bool write(const Settings& s) {
    FILE* f = std::fopen(temp,"wb");
    if (!f) return false;
    char flags[gameplaySlots + 1]{};
    for (unsigned i = 0; i < gameplaySlots; ++i) flags[i] = '0' + s.gameplay[i];
    int n = std::fprintf(f,"TP2 %u %u %u %u %u %u %u %u %u %u %s END\n",s.classic,s.unlocked,
        s.shadows,s.counter,s.volume,s.mono,s.gyro,s.stick,s.invert,s.aim,flags);
    Settings check;
    if (std::fclose(f) || n <= 0 || !read(temp,check) || !(check == s)) return false;
    if (read(path,check)) {
        std::remove(backup);
        if (std::rename(path,backup)) return false;
    } else std::remove(path);
    if (std::rename(temp,path)) {
        std::rename(backup,path);
        return false;
    }
    return true;
}
// Returns true when this console had no usable options and got the defaults
// (full screen, 60 FPS, full shadows, gyro aiming) written to its SD card.
inline bool load(unsigned shadows, bool gyroAllowed, bool guard) {
    current = {};
    current.shadows = shadows;
    bool created = false;
    if (!read(path,current) && !read(backup,current)) {
        // The old gyro-off switch seeds the menu until a preference is saved.
        if (!gyroAllowed) current.aim = 0;
        created = write(current);
    }
    shadowLimit = guard ? 1 : 2;
    current.shadows = std::min(current.shadows,shadowLimit);
    saved = current;
    publishAudio();
    return created;
}
inline bool save() {
    const Settings s = current;
    if (s == saved) return true;
    if (!s.valid() || !write(s)) return false;
    saved = s;
    return true;
}
}
