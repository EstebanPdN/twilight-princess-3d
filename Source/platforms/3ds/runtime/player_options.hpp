#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cerrno>
#include <cstdio>
#include <cstring>

namespace dusk::native::prefs {
// Game-thread state. Audio reads a single published word per subframe.
// Separate from the region-specific, interchangeable GameCube save.
struct Settings {
    unsigned classic = 0, unlocked = 1, shadows = 2, counter = 1;
    unsigned volume = 100, mono = 0, gyro = 100, stick = 100, invert = 0, aim = 1, lockGyro = 0;
    bool operator==(const Settings&) const = default;
    bool valid() const {
        return classic <= 1 && unlocked <= 1 && shadows <= 2 && counter <= 1 &&
               volume <= 200 && !(volume % 10) && mono <= 1 &&
               aim <= 1 && lockGyro <= 1 && gyro >= 10 && gyro <= 200 && !(gyro % 10) && stick >= 30 && stick <= 200 &&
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
inline void publishAudio() { mix.store(current.volume | (current.mono << 8),std::memory_order_relaxed); }
inline constexpr char path[] = "sdmc:/3ds/zeldatp/options.cfg";
inline constexpr char temp[] = "sdmc:/3ds/zeldatp/options.tmp";
inline constexpr char backup[] = "sdmc:/3ds/zeldatp/options.bak";
enum class Result { missing, unusable, ioError, ready };
inline Result inspect(const char* name, Settings& out) {
    FILE* f = std::fopen(name,"rb");
    if (!f) return errno == ENOENT ? Result::missing : Result::ioError;
    char text[96]{};
    const auto n = std::fread(text,1,sizeof(text)-1,f);
    const bool eof = std::feof(f), error = std::ferror(f);
    if (std::fclose(f) || error) return Result::ioError;
    Settings s;
    int end = 0;
    // Legacy TP1 has no lock-on motion preference. A partial TP2 must
    // not masquerade as a valid TP1 setting after an interrupted write.
    const bool legacy = !std::strncmp(text,"TP1 ",4);
    if (!eof || (!legacy && std::strncmp(text,"TP2 ",4))) return Result::unusable;
    int numbers = 0;
    if (std::sscanf(text+4,"%3u %3u %3u %3u %3u %3u %3u %3u %3u %3u %n",
            &s.classic,&s.unlocked,&s.shadows,&s.counter,&s.volume,&s.mono,
            &s.gyro,&s.stick,&s.invert,&s.aim,&numbers) != 10 || numbers <= 0) return Result::unusable;
    const char* tail = text+4+numbers;
    if (!legacy) {
        if ((tail[0]!='0' && tail[0]!='1') || tail[1]!=' ') return Result::unusable;
        s.lockGyro = unsigned(tail[0]-'0');
        tail += 2;
    }
    end = int(tail-text) + 3;
    if (std::strncmp(tail,"END",3) ||
        !((end+1 == int(n) && text[end]=='\n') ||
          (end+2 == int(n) && text[end]=='\r' && text[end+1]=='\n')) || !s.valid())
        return Result::unusable;
    out = s;
    return Result::ready;
}
inline bool read(const char* name, Settings& out) { return inspect(name,out)==Result::ready; }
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
    // Keep writing the original format while the new option is off.
    int n = std::fprintf(f,"%s %u %u %u %u %u %u %u %u %u %u %sEND\n",
        s.lockGyro ? "TP2" : "TP1",s.classic,s.unlocked,s.shadows,s.counter,s.volume,
        s.mono,s.gyro,s.stick,s.invert,s.aim,s.lockGyro ? "1 " : "");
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
    shadowLimit = guard ? 1 : 2;
    current.shadows = std::min(preferredShadows,shadowLimit);
    saved = current;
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
