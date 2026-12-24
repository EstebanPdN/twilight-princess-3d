// The player's save while SD calls fail and the power goes. The real card.cpp runs on an SD card in
// memory (sd_card_model.hpp). One save is made with a fault at every SD call, and with a second one at
// every call after it. Then the card works again, and the game must find the old or the new save,
// complete, and be able to save. The card may start with what an older version of the container left on
// it. save_path_test.cpp has the game's part: its menus, messages and save slots.
#include <dolphin/card.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include "../runtime/card_batch.hpp"
#include "../runtime/tour_card.hpp"
#ifndef CARD_SOURCE // or another version of it, to see what the test finds
#define CARD_SOURCE "../runtime/card.cpp"
#endif
#include "sd_card_model.hpp"

extern "C" {
void OSReport(const char*, ...) {}
void OSInitMutex(OSMutex*) {}
void OSLockMutex(OSMutex*) {}
void OSUnlockMutex(OSMutex*) {}
}
#include CARD_SOURCE
#undef remove

namespace {
constexpr char name[] = "gczelda2";
constexpr s32 length = 8192, half = 1024, dataAt = 4096, copyAt = 6144;

bool start() {
    CARDInit("GZ2E", "01");
    return CARDMount(0, nullptr, nullptr) == CARD_RESULT_READY && CARDCheck(0) == CARD_RESULT_READY;
}
// The card calls of m_Do_MemCard.cpp store() and m_Do_MemCardRWmng.cpp.
s32 writeSave(CARDFileInfo& file, unsigned char number) {
    static std::array<unsigned char, 4096> block;
    block.fill(number);
    s32 ret = CARDWrite(&file, block.data(), 4096, 0);
    CARDStat stat{};
    if (ret == CARD_RESULT_READY) ret = CARDGetStatus(0, 0, &stat);
    if (ret == CARD_RESULT_READY && stat.commentAddr != 0x2400) {
        std::array<unsigned char, half> zero{};
        ret = CARDWrite(&file, zero.data(), half, dataAt);
        if (ret == CARD_RESULT_READY) ret = CARDWrite(&file, zero.data(), half, copyAt);
    }
    for (const s32 at : {dataAt, copyAt}) {
        if (ret == CARD_RESULT_READY) ret = CARDWrite(&file, block.data(), half, at);
        std::array<unsigned char, half> back{};
        if (ret == CARD_RESULT_READY) ret = CARDRead(&file, back.data(), half, at);
        if (ret == CARD_RESULT_READY && std::memcmp(back.data(), block.data(), half)) ret = CARD_RESULT_IOERROR;
    }
    if (ret == CARD_RESULT_READY) ret = CARDGetStatus(0, 0, &stat);
    stat.commentAddr = 0x2400;
    return ret == CARD_RESULT_READY ? CARDSetStatus(0, 0, &stat) : ret;
}
bool hadSave, offeredNewFile; // "There is no save file" is only right when there never was one, or the card hides it
bool startedOver;             // with a new file
bool save(unsigned char number, bool batched) {
    startedOver = false;
    std::unique_ptr<dusk::native::CardBatch> batch;
    if (batched) batch = std::make_unique<dusk::native::CardBatch>();
    CARDFileInfo file{};
    s32 ret = CARDOpen(0, name, &file);
    if (ret == CARD_RESULT_NOFILE) {
        offeredNewFile |= hadSave;
        ret = CARDCreate(0, name, length, &file);
        startedOver = true;
        if (ret == CARD_RESULT_READY) ret = CARDOpen(0, name, &file);
    }
    if (ret == CARD_RESULT_READY) ret = writeSave(file, number);
    if (ret == CARD_RESULT_READY && batched) ret = batch->commit();
    CARDClose(&file);
    return ret == CARD_RESULT_READY;
}
// What the game would show: 0 no file, a save number, or -1 an error or a file it calls corrupt. In a
// batch the parts of a file must also belong to one save. The game would not notice when only one of
// its two copies does not, or when that is the picture.
int look(bool batched) {
    CARDFileInfo file{};
    const s32 opened = CARDOpen(0, name, &file);
    if (opened == CARD_RESULT_NOFILE) offeredNewFile |= hadSave;
    if (opened != CARD_RESULT_READY) return opened == CARD_RESULT_NOFILE ? 0 : -1;
    CARDStat stat{};
    static std::array<unsigned char, length> all;
    if (CARDGetStatus(0, 0, &stat) != CARD_RESULT_READY || stat.commentAddr != 0x2400) return -1;
    if (CARDRead(&file, all.data(), length, 0) != CARD_RESULT_READY) return -1;
    const auto number = [&](s32 at, s32 size) {
        const auto* part = all.data() + at;
        return std::all_of(part, part + size, [&](unsigned char byte) { return byte == part[0]; }) && part[0] ? part[0] : -1;
    };
    const int first = number(dataAt, half), second = number(copyAt, half);
    if (batched && (first != second || first != number(0, 4096))) return -1;
    return first > 0 ? first : second;
}
int load(bool batched) { return start() ? look(batched) : -1; }

// The save is a GCI file. The versions before v1.0 had native-card0.bin, .pending and .GZ2E.backup, and the
// ones before v1.0 had them in another folder.
std::string path(const std::string& type) {
    if (type.starts_with("gci")) return "sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2." + type;
    if (type.starts_with("beta ")) return "sdmc:/3ds/DuskLight/saves/native-card0." + type.substr(5);
    if (type.starts_with("loose ")) return "sdmc:/3ds/zeldatp/native-card0." + type.substr(6); // copied by hand
    return "sdmc:/3ds/zeldatp/saves/native-card0." + type;
}
Bytes oldFile(const Bytes& gci) {
    OldHeader old{};
    std::memcpy(old.magic, complete, 8);
    old.version = 1;
    decode(gci.data(), old.stat);
    old.stat.time = 0;
    Bytes all(sizeof(old) + gci.size() - gciHeader);
    std::memcpy(all.data(), &old, sizeof(old));
    std::copy(gci.begin() + gciHeader, gci.end(), all.begin() + sizeof(old));
    return all;
}
// What the player's old files held is never changed or deleted: it is under the old name, or one with old_ before it.
bool keepsOldFiles(const std::map<std::string, Bytes>& files) {
    return std::all_of(files.begin(), files.end(), [](const auto& file) {
        return file.first.starts_with("gci") || std::any_of(card.begin(), card.end(), [&](const auto& entry) {
            return entry.first.find("native-card0.") != std::string::npos && entry.second->bytes == file.second;
        });
    });
}
struct Start { const char* what; std::map<std::string, Bytes> files; int save; int unfinished = 0; bool linked = false, older = false; };
void insert(const Start& from) {
    card.clear();
    handles.clear();
    deaf = 0;
    for (const auto& [type, bytes] : from.files) card[path(type)] = std::make_shared<Chain>(Chain{bytes});
    if (from.linked) card[path("pending")] = card.at(path("bin"));
}
constexpr int newSave = 7, laterSave = 9;

// A player loads and saves. A failed save is asked for again, with and without the attach that the
// save menu makes when it opens. A power cut, or a save that cannot be loaded, ends the session.
// Says whether the last session is still running.
bool play(bool batched, bool attachAgain, bool& reported) {
    for (int session = 0; session < 3; ++session) {
        deaf = 0;
        try {
            if (load(batched) < 0) continue;
            for (int attempt = 0; attempt < 2; ++attempt) {
                if (attempt && attachAgain) start();
                if (save(newSave, batched)) { reported = true; break; }
            }
            return true;
        } catch (const PowerCut&) {}
    }
    return false;
}
unsigned scenarios, failures;
unsigned run(const Start& from, bool batched, bool attachAgain) {
    ++scenarios;
    insert(from);
    calls = 0;
    trace.clear();
    offeredNewFile = false;
    hadSave = from.save != 0;
    bool reported = false;
    const bool running = play(batched, attachAgain, reported);
    const unsigned made = calls;
    const bool oneFault = !faults[1].at || faults[1].at > made;
    if (hides(faults[0].kind) || hides(faults[1].kind)) offeredNewFile = false;
    deaf = 0;
    for (auto& fault : faults) fault.at = 0;
    const int seen = running ? look(batched) : 0;
    // Another program writes files.
    for (const auto& [name, chain] : card) if (chain->freed) std::fill(chain->bytes.begin(), chain->bytes.end(), 0xee);
    const int found = load(batched);
    const char* wrong = nullptr;
    if (offeredNewFile) wrong = "the game found no save and offered a new file";
    else if (reported && found != newSave) wrong = "the game said saved, but the new save is not there";
    else if (reported && hadSave && startedOver) wrong = "a new file took the place of a save that the card had hidden";
    else if (from.save && found != newSave && found != from.save && (!from.unfinished || found != from.unfinished)) wrong = found == 0 ? "the save is gone" : "what is left is not a save";
    else if (running && seen > 0 && seen != found) wrong = "the game sees a save that is not on the card";
    else {
        // The game offers to format a damaged file. Only a first save that was cut short twice may need it.
        if (!from.save && !oneFault && CARDCheck(0) == CARD_RESULT_BROKEN) CARDFormat(0);
        // A damaged directory can still spoil one save: the player is told, and nothing is lost.
        bool saved = save(laterSave, batched);
        if (!saved && from.save && load(batched) != found) wrong = "a save that failed lost the one before it";
        if (!saved) saved = save(laterSave, batched);
        if (!wrong && (!saved || load(batched) != laterSave)) wrong = "saving does not work any more";
        if (!wrong && !keepsOldFiles(from.files)) wrong = "an old save file was changed or lost";
    }
    if (!wrong) return made;
    ++failures;
    if (!tracing && failures <= 3) {
        std::printf("%s, %s%s%s: %s (found %d)\n", from.what, batched ? "one write per save" : "one write per card call",
                    attachAgain ? "" : ", same session", usesFree ? ", free clusters used" : "", wrong, found);
        return ~0u;
    }
    return made;
}
void explain(const Start& from, bool batched, bool attachAgain, Planned one, Planned two) {
    faults[0] = one; faults[1] = two;
    tracing = true;
    run(from, batched, attachAgain);
    tracing = false;
    --scenarios; --failures;
    std::fputs(trace.c_str(), stdout);
}
}

// With a number it only runs that starting state, so that several can run at the same time; "count" says how many there are.
int main(int count, char** arguments) {
    const auto container = [](unsigned char number) { insert({}); start(); save(number, true); return card.at(path("gci"))->bytes; };
    const auto one = container(1), two = container(2), three = container(3);
    const Bytes torn(two.begin(), two.begin() + long(two.size() / 2));
    const auto old1 = oldFile(one), old2 = oldFile(two), old3 = oldFile(three);
    const Bytes oldTorn(old2.begin(), old2.begin() + long(old2.size() / 2));
    const std::vector<Start> starts{
        {"no save yet", {}, 0},
        {"one save", {{"gci", one}}, 1},
        {"a save and the one before", {{"gci", two}, {"gci.backup", one}}, 2},
        {"a damaged save and the one before", {{"gci", torn}, {"gci.backup", one}}, 1, 0, false, true},
        {"an old save", {{"bin", old1}}, 1},
        {"an old save of a beta", {{"beta bin", old1}}, 1},
        {"an old save copied next to the data", {{"loose bin", old1}}, 1},
        {"old saves in both folders", {{"bin", old2}, {"beta bin", old1}}, 2},
        {"a damaged save and an old one", {{"gci", torn}, {"beta bin", old1}}, 1, 0, false, true},
        {"an old save and the one before", {{"bin", old2}, {"GZ2E.backup", old1}}, 2},
        {"a damaged old save and the one before", {{"bin", oldTorn}, {"GZ2E.backup", old1}}, 1, 0, false, true},
        // Before v1.0 the new save went to .pending, the save was removed and .pending took its name.
        {"an older version stopped before it removed the save", {{"beta bin", old2}, {"beta pending", old3}}, 2, 3},
        {"an older version stopped after it removed the save", {{"beta pending", old1}}, 1},
        {"an older version stopped in the rename", {{"bin", old1}}, 1, 0, true},
        {"an older version was used again and stopped", {{"pending", old2}, {"GZ2E.backup", old1}}, 2},
    };
    if (count > 1 && !std::strcmp(arguments[1], "count")) { std::printf("%zu\n", starts.size()); return 0; }
    // An old save becomes a GCI file at the first look, without a save of the player, and its file gets another name once.
    for (const auto& from : starts) {
        if (from.files.contains("gci") || !from.save) continue;
        insert(from);
        const int found = load(true);
        const auto made = card.find(path("gci"));
        const auto left = [&] { unsigned count = 0; for (const auto& [name, chain] : card) count += name.find("/native-card0.") != name.npos; return count; };
        const bool other = from.files.contains("bin") && from.files.contains("beta bin"); // not the one that was taken over
        const auto expected = from.save == 1 ? one : two;
        if (found != from.save || made == card.end() || made->second->bytes.size() != expected.size() ||
            !std::equal(expected.begin() + gciHeader, expected.end(), made->second->bytes.begin() + gciHeader) ||
            left() != unsigned(other) || !keepsOldFiles(from.files) || load(true) != from.save) {
            std::printf("FAIL %s: not taken over (found %d, %u old names)\n", from.what, found, left());
            return 1;
        }
    }
    dusk::native::takeOlderSaveLoaded();
    // The player is told, once, when the game has the save before the last one: only when that is what it has.
    for (const auto& from : starts) for (const bool cut : {false, true}) {
        insert(from);
        if (cut) {  // the power goes while the last save is written, with the one before it already kept
            if (from.save != 2 || from.files.size() != 2 || from.files.contains("beta pending") || from.files.contains("pending")) continue;
            auto& bytes = card.at(path(from.files.contains("gci") ? "gci" : "bin"))->bytes;
            bytes.resize(bytes.size() / 3);
        }
        const int found = load(true);
        const bool older = cut || from.older;
        const bool said = dusk::native::takeOlderSaveLoaded(), again = dusk::native::takeOlderSaveLoaded();
        const bool saved = save(3, true), after = load(true) == 3 && dusk::native::takeOlderSaveLoaded();
        if (said != older || again || !saved || after || (older && found != 1)) {
            std::printf("FAIL %s%s: an older save %s\n", from.what, cut ? ", cut short" : "", said ? "was announced" : "was not announced, or twice");
            return 1;
        }
    }
    std::printf("SD calls for a save:");
    for (const bool batched : {true, false}) {
        insert(starts[2]); start(); calls = 0; save(3, batched);
        std::printf(" %u %s", calls, batched ? "in a batch," : "without");
    }
    std::printf("\n");
    const long only = count > 1 ? std::atol(arguments[1]) : -1;
    for (const auto& from : starts) for (const bool batched : {true, false}) for (const bool attachAgain : {true, false})
        for (const bool uses : {true, false}) {
            if (only >= 0 && &from != &starts[std::size_t(only) % starts.size()]) continue;
            usesFree = uses;
            faults[0] = faults[1] = {};
            const unsigned last = run(from, batched, attachAgain);
            if (last == ~0u) { explain(from, batched, attachAgain, {}, {}); continue; }
            for (unsigned first = 1; first <= last; ++first) for (const auto kind : everyFault) {
                const Planned one{first, kind};
                faults[0] = one; faults[1] = {};
                const unsigned made = run(from, batched, attachAgain);
                if (made == ~0u) { explain(from, batched, attachAgain, one, {}); continue; }
                // The card was away from any call to any other.
                if (batched && (kind == Fault::glitch || kind == Fault::hidden)) for (unsigned next = 0; next <= last; ++next) {
                    faults[0] = {first, kind, next};
                    if (run(from, batched, attachAgain) == ~0u) explain(from, batched, attachAgain, {first, kind, next}, {});
                }
                // Without a batch the same steps come again for every card call. A card that drops writes
                // does so with every one. One that uses free clusters loses a file to other programs when
                // a second fault comes right after a removal that was cut short, whatever is done here.
                if (!batched || kind == Fault::dropped || uses) continue;
                for (unsigned second = first + 1; second <= made; ++second) for (const auto other : everyFault) {
                    if (other == Fault::dropped) continue;
                    for (const unsigned next : {5u, 0u}) {
                        if (!next && other != Fault::hidden) continue; // the others do that already
                        const Planned two{second, other, next};
                        faults[0] = one; faults[1] = two;
                        if (run(from, batched, attachAgain) == ~0u) explain(from, batched, attachAgain, one, two);
                    }
                }
            }
        }
    std::printf("%s card commit: %u of %u fault scenarios lost the save\n", failures ? "FAIL" : "PASS", failures, scenarios);
    return failures ? 1 : 0;
}
