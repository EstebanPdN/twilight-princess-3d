#pragma once
#include "achievements.hpp"
#include "dump_io.hpp"
#include <cerrno>
#include <cstring>

namespace dusk::achievements {
// Two independent slots: a failed write never truncates the last good one.
// No GCI, desktop JSON or options file is opened by this code.
struct Store {
    static constexpr const char* paths[] = {
        "sdmc:/3ds/zeldatp/achievements.a", "sdmc:/3ds/zeldatp/achievements.b"
    };
    struct Record {
        char magic[4] = {'T', 'P', 'A', '1'};
        std::uint32_t generation = 0;
        Progress progress;
        std::uint8_t reserved = 0;
        std::uint32_t checksum = 0;
        std::uint32_t hash() const { return native::dumpHash(this, offsetof(Record, checksum)); }
    };
    static_assert(sizeof(Record) == 64);
    std::uint32_t generation = 0;
    int next = 0;
    bool readOnly = false;

    bool load(Progress& out) {
        int damaged = 0;
        for (int i = 0; i < 2; ++i) {
            auto* f = std::fopen(paths[i], "rb");
            if (!f) {
                if (errno != ENOENT) readOnly = true;
                continue;
            }
            Record r;
            const auto n = std::fread(&r, 1, sizeof(r), f);
            const bool end = std::fgetc(f) == EOF;
            const bool error = std::ferror(f);
            if (std::fclose(f) || error || !end || (n >= 4 && std::memcmp(r.magic, "TPA1", 4))) {
                readOnly = true; // unreadable or a different format: don't replace it
                continue;
            }
            bool valid = n == sizeof(r) && r.generation && r.hash() == r.checksum && r.progress.alerts <= 1;
            for (int j = 0; j < count && valid; ++j) valid = r.progress.value[j] <= catalog[j].goal;
            if (!valid) {
                ++damaged;
                if (!generation) next = 1 - i; // an interrupted first save leaves one empty slot
            } else if (r.generation > generation) {
                generation = r.generation;
                next = 1 - i;
                out = r.progress;
            }
        }
        if (damaged == 2) readOnly = true;
        return !readOnly;
    }
    bool save(const Progress& progress) {
        if (readOnly) return false;
        Record r;
        r.generation = generation + 1;
        r.progress = progress;
        r.checksum = r.hash();
        auto* f = std::fopen(paths[next], "wb");
        if (!f) return false;
        const bool written = std::fwrite(&r, 1, sizeof(r), f) == sizeof(r);
        if (!native::flushDumpFile(f) || !written) return false;
        generation = r.generation;
        next = 1 - next;
        return true;
    }
};
} // namespace dusk::achievements
