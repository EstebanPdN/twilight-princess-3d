#pragma once
#include <cstddef>
#include <cstdio>

// What the player is told about models that are not drawn: their native file is missing or damaged, or
// the engine has no way to draw a shape of them (J3DNativePass::leftOut). Game thread.
namespace dusk::companion {
// "archive/file" of a model that one of these archives (d_resorce.h dRes_info_c) has loaded.
template <class Info, std::size_t count, std::size_t size>
bool modelFile(Info (&archives)[count], const void* model, char (&out)[size]) {
    for (auto& info : archives) {
        auto* archive = info.getArchive();
        if (!archive || !info.mRes) continue;
        const int files = int(archive->countFile());
        for (int n = 0; n < files; ++n) {
            if (info.mRes[n] != model) continue;
            const auto name = archive->findIdxResource(n)->type_flags_and_name_offset & 0xFFFFFF;
            std::snprintf(out, size, "%s/%s", info.getArchiveName(), archive->mStringTable + name);
            return true;
        }
    }
    return false;
}

// The line for them, until the player can see the lower screen.
class LeftOutModels {
    unsigned models = 0;
    char line[64] = "";
public:
    void add(const char* file) {
        if (++models == 1) std::snprintf(line, sizeof line, "Not drawn: %s", file);
        else std::snprintf(line, sizeof line, "Not drawn (%u): %s", models, file);
    }
    template <class Show> void show(Show&& message) {
        if (!line[0]) return;
        message(line);
        line[0] = 0;
    }
};
}  // namespace dusk::companion
