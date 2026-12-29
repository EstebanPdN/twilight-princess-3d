#pragma once
#include <cerrno>
#include <cstdio>
#include <initializer_list>

namespace dusk::companion::bindings {
// Store inventory positions, not object IDs. Bottles and bomb bags can
// change contents. A paired item (e.g. bomb arrows) can move here from X/Y.
constexpr unsigned empty = 255;
struct Button {
    unsigned slot = empty, mix = empty;
    bool operator==(const Button&) const = default;
    bool contains(unsigned pos) const { return pos != empty && (slot == pos || mix == pos); }
    bool valid() const {
        return (slot == empty && mix == empty) ||
               (slot < 24 && (mix == empty || (mix < 24 && mix != slot)));
    }
};

// A single item moves the target's old binding (including its mix) to the
// vacated button. Combining consumes the bow instead of moving it there.
inline void move(Button (&buttons)[4], int target, Button next, bool oldIsTrade) {
    Button old = buttons[target];
    if (!old.valid() || old.contains(next.slot) || old.contains(next.mix)) old = {};
    buttons[target] = next;
    for (int i = 0; i < 4; ++i) {
        if (i == target) continue;
        auto& b = buttons[i];
        if (b.contains(next.slot) || b.contains(next.mix)) {
            b = i >= 2 && oldIsTrade ? Button{} : old;
            old = {}; // A stale duplicate must not duplicate the displaced item too.
        }
    }
}

struct Pair {
    Button button[2]{};
    bool operator==(const Pair&) const = default;
    bool valid() const {
        if (!button[0].valid() || !button[1].valid()) return false;
        return !button[1].contains(button[0].slot) && !button[1].contains(button[0].mix);
    }
};

// The name check prevents a different quest in the same file slot from
// inheriting preferences. Neither the names nor any save bytes go to disk.
inline unsigned owner(const char* player, const char* horse) {
    unsigned value = 2166136261u;
    for (const char* name : {player, horse}) {
        for (int i = 0; i < 17 && name[i]; ++i)
            value = (value ^ static_cast<unsigned char>(name[i])) * 16777619u;
        value *= 16777619u;
    }
    return value;
}

struct File {
    char path[96]{}, backup[96]{}, temp[96]{};
    unsigned identity;
    File(char region, unsigned index, unsigned id, const char* root = "sdmc:/3ds/zeldatp") : identity(id) {
        if (index >= 3 || (region != 'P' && region != 'E' && region != 'J')) return;
        auto name = [&](char* out, const char* ext) {
            int n = std::snprintf(out, sizeof(path), "%s/bindings-%c%u.%s", root, region, index+1, ext);
            return n > 0 && n < int(sizeof(path));
        };
        if (!name(path,"cfg") || !name(backup,"bak") || !name(temp,"tmp")) path[0] = 0;
    }
    bool read(const char* name, Pair& result, bool* failed = nullptr) const {
        auto* f = std::fopen(name,"rb");
        if (!f) {
            if (failed && errno != ENOENT) *failed = true;
            return false;
        }
        char data[64]{};
        const auto n = std::fread(data,1,sizeof(data)-1,f);
        const bool ok = std::feof(f);
        const bool error = std::ferror(f);
        if (std::fclose(f) || error) {
            if (failed) *failed = true;
            return false;
        }
        Pair p;
        unsigned id = 0;
        int end = 0;
        if (!ok || std::sscanf(data,"TPB1 %8x %3u %3u %3u %3u END%n",&id,
                &p.button[0].slot,&p.button[0].mix,&p.button[1].slot,&p.button[1].mix,&end) != 5 ||
            id != identity || end+1 != int(n) || data[end] != '\n' || !p.valid()) return false;
        result = p;
        return true;
    }
    bool load(Pair& p) const {
        return path[0] && (read(path,p) || read(backup,p) || read(temp,p));
    }
    bool save(const Pair& p) const {
        if (!path[0] || !p.valid()) return false;
        Pair check;
        bool failed = false;
        const bool previous = read(path,check,&failed);
        if (failed) return false;
        if (previous && check == p) return true;
        if (!previous && !read(backup,check,&failed)) {
            const bool pending = read(temp,check,&failed);
            if (failed) return false;
            if (pending) {
                if (std::remove(backup) && errno != ENOENT) return false;
                if (std::rename(temp,backup)) return false;
            }
        }
        auto* f = std::fopen(temp,"wb");
        if (!f) return false;
        const int n = std::fprintf(f,"TPB1 %08x %u %u %u %u END\n",identity,
            p.button[0].slot,p.button[0].mix,p.button[1].slot,p.button[1].mix);
        if (std::fclose(f) || n <= 0 || !read(temp,check) || check != p) return false;
        if (previous) {
            std::remove(backup);
            if (std::rename(path,backup)) return false;
        } else std::remove(path);
        if (!std::rename(temp,path)) return true;
        if (previous) std::rename(backup,path);
        return false;
    }
};
}
