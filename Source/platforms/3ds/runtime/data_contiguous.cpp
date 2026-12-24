#include "data_contiguous.hpp"
#include "data_file.hpp"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#if defined(__3DS__)
#include "benchmark_input.hpp"
#include "beta_screen.hpp"
#include "gx_profile.hpp"
#include <3ds.h>
extern "C" void OSReport(const char*, ...);
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace dusk::native::data {
namespace {
constexpr std::uint32_t pieceBytes = 512u << 10;
constexpr std::uint64_t spareBytes = 64u << 20; // What the copy leaves free for everything else on the card.
constexpr std::uint32_t slowRequest = 10'000;   // Microseconds: five times one in a file in one run.

// ---- The card -------------------------------------------------------------
#if defined(__3DS__)
std::uint64_t now() { return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1'000'000); } // Microseconds.
std::uint64_t room() {
    FS_ArchiveResource card{};
    return R_SUCCEEDED(FSUSER_GetSdmcArchiveResource(&card)) ? std::uint64_t(card.clusterSize) * card.freeClusters : 0;
}
bool drop(const char* name) { return !std::remove(name); }
bool giveName(const char* from, const char* to) { return !std::rename(from, to); }
class CardFile {
    Handle file{};
    bool open(const char* name, u32 how) {
        return R_SUCCEEDED(FSUSER_OpenFileDirectly(&file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""), fsMakePath(PATH_ASCII, name + 5), how, 0)); // Without "sdmc:".
    }
public:
    CardFile() = default;
    CardFile(const CardFile&) = delete;
    CardFile& operator=(const CardFile&) = delete;
    ~CardFile() { close(); }
    bool make(const char* name) { return open(name, FS_OPEN_READ | FS_OPEN_WRITE | FS_OPEN_CREATE); }
    bool grow(std::uint32_t bytes) { return R_SUCCEEDED(FSFILE_SetSize(file, bytes)); }
    bool openTo(const char* name, bool write) { return open(name, write ? FS_OPEN_READ | FS_OPEN_WRITE : FS_OPEN_READ); }
    std::uint64_t size() { u64 bytes = 0; return R_SUCCEEDED(FSFILE_GetSize(file, &bytes)) ? bytes : 0; }
    bool read(std::uint32_t at, void* to, std::uint32_t bytes) { u32 got = 0; return R_SUCCEEDED(FSFILE_Read(file, &got, at, to, bytes)) && got == bytes; }
    bool write(std::uint32_t at, const void* from, std::uint32_t bytes) { u32 put = 0; return R_SUCCEEDED(FSFILE_Write(file, &put, at, from, bytes, 0)) && put == bytes; }
    bool flush() { return R_SUCCEEDED(FSFILE_Flush(file)); }
    void close() { if (file) FSFILE_Close(file); file = 0; }
};
#else
std::uint64_t now() { return testCopy.clock; }
std::uint64_t room() { return testCopy.room; }
bool taken(const char* what) { if (testCopy.asked) testCopy.asked(what); return !testCard.out && (!testCopy.refuses || !testCopy.refuses(what)); }
bool drop(const char* name) { return taken("drop") && !std::remove(name); }
bool giveName(const char* from, const char* to) { return taken("rename") && access(to, F_OK) && !std::rename(from, to); } // The console's card replaces no file.
class CardFile {
    int file = -1;
    std::string path;
public:
    CardFile() = default;
    CardFile(const CardFile&) = delete;
    CardFile& operator=(const CardFile&) = delete;
    ~CardFile() { close(); }
    bool make(const char* name) { path = name; return (file = taken("make") ? ::open(name, O_RDWR | O_CREAT, 0644) : -1) >= 0; }
    bool grow(std::uint32_t bytes) { return taken("grow") && !ftruncate(file, bytes); }
    bool openTo(const char* name, bool write) { path = name; return !testCard.out && (file = ::open(name, write ? O_RDWR : O_RDONLY)) >= 0; }
    std::uint64_t size() { struct stat info{}; return fstat(file, &info) ? 0 : std::uint64_t(info.st_size); }
    bool read(std::uint32_t at, void* to, std::uint32_t bytes) {
        testCopy.clock += testCopy.pieces && testCopy.pieces(path.c_str()) ? 200'000 : 2'000;
        return !testCard.out && (!testCopy.refuses || !testCopy.refuses("read")) && pread(file, to, bytes, at) == ssize_t(bytes);
    }
    bool write(std::uint32_t at, const void* from, std::uint32_t bytes) {
        if (!taken("write") || pwrite(file, from, bytes / 2, at) != ssize_t(bytes / 2) || !taken("half write")) return false;
        const auto* rest = static_cast<const char*>(from) + bytes / 2;
        return pwrite(file, rest, bytes - bytes / 2, at + bytes / 2) == ssize_t(bytes - bytes / 2);
    }
    bool flush() { return taken("flush"); }
    void close() { if (file >= 0) ::close(file); file = -1; }
};
#endif
void say(const char* format, ...) {
    char text[200];
    va_list values;
    va_start(values, format);
    std::vsnprintf(text, sizeof text, format, values);
    va_end(values);
#if defined(__3DS__)
    OSReport("Native data file: %s\n", text);
#else
    testCopy.log.emplace_back(text);
#endif
}

// How a file lies, by requests far from one another: of five, three decide.
enum class Lies : std::uint8_t { inOneRun, inPieces, unreadable };
template <class Read> Lies lies(const char* what, Read read) {
    alignas(32) unsigned char sector[sectorBytes];
    const auto fifth = fileHeader().fileBytes / 5;
    std::uint32_t took[5]{};
    unsigned slow = 0, fast = 0;
    while (slow < 3 && fast < 3) {
        const auto n = slow + fast;
        const auto begun = now();
        if (!read((n * 3 + 1) % 5 * fifth / sectorBytes * sectorBytes, sector, sizeof sector)) return Lies::unreadable;
        took[n] = std::uint32_t(now() - begun);
        ++(took[n] >= slowRequest ? slow : fast);
    }
    say("%s lies in %s; requests far apart took %u %u %u %u %u us", what, slow == 3 ? "many pieces" : "one run",
        unsigned(took[0]), unsigned(took[1]), unsigned(took[2]), unsigned(took[3]), unsigned(took[4]));
    return slow == 3 ? Lies::inPieces : Lies::inOneRun;
}
Lies opened() { return lies("it", readRaw); }
Lies liesOf(CardFile& copy) { return lies("the copy", [&](std::uint32_t at, void* to, std::uint32_t bytes) { return copy.read(at, to, bytes); }); }

// ---- What was tried before ------------------------------------------------
// data-in-pieces.txt beside the file: the sum in the header of the one that
// stays so, and why. Another file has its own turn.
Path noteName() {
    Path name;
    const char* const path = openPath();
    const char* const leaf = std::strrchr(path, '/');
    std::snprintf(name.data(), name.size(), "%.*sdata-in-pieces.txt", leaf ? int(leaf + 1 - path) : 0, path);
    return name;
}
bool triedBefore() {
    CardFile note;
    char sum[9]{};
    return note.openTo(noteName().data(), false) && note.read(0, sum, 8) && std::strtoul(sum, nullptr, 16) == fileHeader().sum;
}
Layout stays(Layout layout, const char* why) {
    say("it stays in pieces: %s", why);
    char text[80];
    const std::uint32_t length = std::snprintf(text, sizeof text, "%08x %s\n", unsigned(fileHeader().sum), why);
    CardFile note;
    if (note.make(noteName().data()) && note.grow(length) && note.write(0, text, length)) note.flush();
    return layout;
}

// ---- The copy -------------------------------------------------------------
// What an earlier start left. Its header is the last thing a copy gets.
enum class Found : std::uint8_t { nothing, part, whole };
Found look(const char* name) {
    CardFile copy;
    if (!copy.openTo(name, false)) return Found::nothing;
    Header header;
    return copy.size() == fileHeader().fileBytes && copy.read(0, &header, sizeof header) && !std::memcmp(&header, &fileHeader(), sizeof header) ? Found::whole : Found::part;
}
// The copy by the sums of the file, index and entries, as the game would read it.
// To compare it with what was read of the old file is not enough: a wrong byte that
// came without an error would stay, and the old file goes. `goesOn` every 512 KiB.
template <class Step> bool right(const char* copy, const char* old, unsigned char* memory, Step goesOn) {
    letGo();
    bool good = openAgain(copy) && readRaw(fileHeader().indexOffset, memory, fileHeader().indexBytes) &&
                sumOf(memory, fileHeader().indexBytes) == fileHeader().indexSum;
    checkAll(true);
    std::uint64_t all = 0, done = 0;
    for (const auto& entry : entries()) all += entry.raw;
    for (std::uint32_t n = 0; good && n < entries().size(); ++n)
        for (std::uint32_t at = 0, raw = entries()[n].raw; good && at < raw;) {
            const auto size = std::min(pieceBytes, raw - at);
            good = read(n, at, memory, size);
            at += size; done += size;
            if (good && (done == all || done / pieceBytes != (done - size) / pieceBytes)) good = goesOn(done, all);
        }
    checkAll(false);
    letGo();
    return openAgain(old) && good;
}
// Everything but its name.
Layout write(const char* copy, const char* old, Page page) {
    const auto bytes = fileHeader().fileBytes, pieces = (bytes + pieceBytes - 1) / pieceBytes;
    if (const auto free = room(); free < bytes + spareBytes) {
        say("no room for a copy in one run: %u MB free, %u MB needed", unsigned(free >> 20), unsigned((bytes + spareBytes) >> 20));
        return Layout::noRoom;
    }
    const auto most = std::max(pieceBytes, (fileHeader().indexBytes + 31) / 32 * 32);
    const std::unique_ptr<unsigned char, void (*)(void*)> memory{static_cast<unsigned char*>(std::aligned_alloc(32, most)), std::free};
    CardFile file;
    const auto undo = [&](Layout layout) { file.close(); drop(copy); return layout; };
    const auto failed = [&](const char* why) { return undo(stays(Layout::failed, why)); };
    if (!memory) return failed("no memory");
    // Reading, writing and checking take about 1, 2 and 1 of 4 parts of the time.
    auto answer = Answer::goOn;
    const auto goesOn = [&](std::uint32_t done) { return (answer = page(done * 25 / pieces)) == Answer::goOn; };
    const auto stop = [&] { return undo(answer == Answer::close ? Layout::closed : stays(Layout::kept, "the player did not wait")); };
    if (!goesOn(0)) return stop();
    // Its place may be that of a deleted data.twilight, whose header must not pass for its own:
    // that goes before the file has its length. The rest at once, so that the card can lay it out in one run.
    const Header none{};
    if (!file.make(copy) || !file.write(0, &none, sizeof none) || !file.flush() || !file.grow(bytes) || !file.flush()) return failed("the card does not take the copy");
    file.close();
    if (!file.openTo(copy, true)) return failed("the card does not take the copy");
    if (const auto how = liesOf(file); how != Lies::inOneRun)
        return how == Lies::unreadable ? failed("the copy cannot be read") : undo(stays(Layout::noRun, "the free room of the card is in pieces too"));
    say("copying %u MB", unsigned(bytes >> 20));
    const auto sizeOf = [&](std::uint32_t n) { return std::min(pieceBytes, bytes - n * pieceBytes); };
    const auto begun = now();
    for (std::uint32_t n = 0; n < pieces; ++n) {
        if (!readRaw(n * pieceBytes, memory.get(), sizeOf(n))) return failed("it cannot be read");
        if (!n) std::memset(memory.get(), 0, sizeof(Header));
        if (!goesOn(3 * n + 1)) return stop();
        if (!file.write(n * pieceBytes, memory.get(), sizeOf(n))) return failed("the card does not take the copy");
        if (!goesOn(3 * n + 3)) return stop();
    }
    if (!file.flush()) return failed("the card does not take the copy");
    file.close();
    const auto written = now();
    if (!right(copy, old, memory.get(), [&](std::uint64_t done, std::uint64_t all) { return goesOn(3 * pieces + std::uint32_t(done * pieces / all)); }))
        return answer == Answer::goOn ? failed("the copy is not right") : stop();
    if (!file.openTo(copy, true) || !file.write(0, &fileHeader(), sizeof(Header)) || !file.flush()) return failed("the card does not take the copy");
    file.close();
    if (look(copy) != Found::whole) return failed("the copy is not right");
    say("copied in %u s, checked in %u s", unsigned((written - begun) / 1'000'000), unsigned((now() - written) / 1'000'000));
    return Layout::copied;
}
}

bool contiguous() { return opened() != Lies::inPieces; }
Layout makeContiguous(Page page, bool always) {
    Path path;
    std::snprintf(path.data(), path.size(), "%s", openPath());
    const auto copy = copyName(path.data());
    const auto how = opened();
    if (const auto found = look(copy.data()); found == Found::whole) {
        // The power went before the old file was gone, or while the copy got its name.
        // Then both names mean the same bytes, one is as fast as the other, and neither may go.
        if (how == Lies::inOneRun) return Layout::oneRun;
        CardFile file;
        if (!file.openTo(copy.data(), false) || liesOf(file) != Lies::inOneRun) return Layout::noRun;
    } else {
        if (found == Found::part) drop(copy.data()); // Of a start that was cut short.
        if (how != Lies::inPieces && !always) return Layout::oneRun; // Or it cannot be read: whoever reads next says why.
        if (!always && triedBefore()) return Layout::kept;
        if (const auto layout = write(copy.data(), path.data(), page); layout != Layout::copied) return layout;
    }
    // The card exchanges no two names. As soon as the old file is gone, open() finds the
    // copy by itself. When it does not go, the copy is used by its own name until it does.
    letGo();
    const bool named = drop(path.data()) && giveName(copy.data(), path.data());
    if (!named) say("the copy keeps its own name");
    openAgain(named ? path.data() : copy.data());
    if (opened() == Lies::inPieces) stays(Layout::copied, "the copy is no better");
    return Layout::copied;
}

#if defined(__3DS__)
namespace {
bool shown;
Answer ask(unsigned percent) {
    if (!shown) aptSetSleepAllowed(false); // A closed lid does not stop it.
    shown = true;
    freezeHeartbeat = freezeHeartbeat + 1; // forge.test ends a run that stands still for three minutes.
    showPreparing(percent);
    if (!aptMainLoop()) return Answer::close;
    scanNativeGameInput();
    return nativeGameInput().down & KEY_B ? Answer::skip : Answer::goOn;
}
}
bool prepareData() {
    bool always = false;
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A test finds its card as it was: this build only says how the file lies, unless the switch has the word.
    if (auto* const file = std::fopen("sdmc:/3ds/zeldatp/data-contiguous.txt", "rb")) {
        char word[4]{};
        always = std::fscanf(file, "%3s", word) == 1 && !std::strcmp(word, "now");
        std::fclose(file);
    }
    if (!always) { contiguous(); return true; }
#endif
    const auto layout = makeContiguous(ask, always);
    if (shown) { endPreparing(); aptSetSleepAllowed(true); }
    return layout != Layout::closed;
}
#endif
}
