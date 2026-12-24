// The copy of data.twilight in one run (runtime/data_contiguous.hpp), on a card
// that loses its power, refuses, is full, forgets bytes or is taken out, at
// every moment there is: the game always finds a whole file.
#undef NDEBUG
#include "data_fixture.hpp"
#include "../runtime/data_contiguous.hpp"
#include <cstdlib>
#include <random>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

using namespace dusk::native;
using data::Answer;
using data::Layout;
using data::testCard;
using data::testCopy;

namespace {
std::string path, copy, note;
fixture::Bytes original;
std::mt19937 dice(3);

struct stat statusOf(const std::string& name) { struct stat info{}; return stat(name.c_str(), &info) ? (struct stat){} : info; }
ino_t inode(const std::string& name) { return statusOf(name).st_ino; } // 0: not there
fixture::Bytes read(const std::string& name) {
    fixture::Bytes out;
    if (auto* f = std::fopen(name.c_str(), "rb")) {
        out.resize(std::size_t(statusOf(name).st_size));
        assert(std::fread(out.data(), 1, out.size(), f) == out.size());
        std::fclose(f);
    }
    return out;
}
void write(const std::string& name, const fixture::Bytes& bytes) { fixture::DataFile::write(name, bytes); }

// ---- The card -------------------------------------------------------------
std::set<ino_t> scattered;           // The files that lie in many pieces.
bool nextInPieces;                   // The copy will be one of them.
ino_t unreadable;                    // A file the card opens but does not read,
bool brokenLater;                    // or not beyond its index.
std::string last;                    // What it was asked before, which is done now.
off_t grownFrom;
fixture::Bytes flushed;              // The copy as the card is sure to hold it.
std::vector<std::string> changes;    // What it was asked to change since the start.
std::function<void(const std::string&)> before; // ... each of them.
struct PowerOff {};

void request() {
    const auto file = inode(data::openPath());
    testCopy.clock += scattered.contains(file) ? 200'000 : 2'000;
    if (file == unreadable) testCard.dead = testCard.files.load();
}
void change(const char* what) {
    if (last == "make") { if (nextInPieces) scattered.insert(inode(copy)); else scattered.erase(inode(copy)); }
    // A file that grows has the bytes of the files that lay there: here those of a
    // deleted data.twilight, of which only the first sector is still its own.
    if (last == "grow" && statusOf(copy).st_size > grownFrom) {
        auto bytes = read(copy);
        std::memset(bytes.data() + grownFrom, 0xa5, bytes.size() - std::size_t(grownFrom));
        if (std::size_t(grownFrom) < sizeof(data::Header)) std::memcpy(bytes.data() + grownFrom, original.data() + grownFrom, sizeof(data::Header) - std::size_t(grownFrom));
        write(copy, bytes);
    }
    if (last == "flush" || !inode(copy)) flushed = read(copy);
    last = what;
    changes.emplace_back(what);
    if (last == "grow") grownFrom = statusOf(copy).st_size;
    if (before) before(last);
}
// The power goes: of what the card had not been told to flush, it keeps some.
[[noreturn]] void powerOff() {
    auto now = read(copy);
    if (inode(copy) && now != flushed) {
        if (dice() % 4 == 0) now.resize(flushed.size());
        for (std::size_t at = 0; at < std::min(now.size(), flushed.size()); at += 64 << 10)
            if (dice() % 2) std::copy_n(flushed.begin() + std::ptrdiff_t(at), std::min<std::size_t>({64 << 10, now.size() - at, flushed.size() - at}), now.begin() + std::ptrdiff_t(at));
        write(copy, now);
    }
    throw PowerOff{};
}
void fresh(bool pieces) {
    data::close();
    for (const auto& name : {path, copy, note}) unlink(name.c_str());
    write(path, original);
    scattered.clear();
    if (pieces) scattered.insert(inode(path));
    nextInPieces = brokenLater = false; unreadable = 0; before = nullptr;
    testCopy.room = ~0ull; testCopy.refuses = nullptr;
}

// ---- A start of the game --------------------------------------------------
unsigned pages, lastPercent;
Answer wait(unsigned percent) {
    assert(percent <= 100 && (!pages || percent >= lastPercent));
    lastPercent = percent; ++pages;
    return Answer::goOn;
}
bool whole() {
    testCard.out = false;
    std::vector<unsigned char> some(1000);
    return read(data::openPath()) == original && data::readRaw(4096, some.data(), 1000) && !std::memcmp(some.data(), original.data() + 4096, 1000);
}
Layout start(data::Page page = wait, bool always = false) {
    data::close();
    changes.clear(); last.clear(); flushed = read(copy); pages = 0; testCopy.log.clear();
    assert(data::open(path.c_str()) == data::Status::ready);
    if (brokenLater) unreadable = inode(path);
    const auto layout = data::makeContiguous(page, always);
    assert(whole() && testCard.held == 1);
    return layout;
}
unsigned did(const std::string& what) { return unsigned(std::count(changes.begin(), changes.end(), what)); }
bool said(const std::string& what) { return std::any_of(testCopy.log.begin(), testCopy.log.end(), [&](const auto& line) { return line.find(what) != std::string::npos; }); }
// One file, in one run, and nothing beside it.
bool done() { return read(path) == original && !scattered.contains(inode(path)) && !inode(copy) && !inode(note) && data::openPath() == path; }
bool untouched(ino_t file) { return inode(path) == file && !inode(copy) && data::openPath() == path; }

void once() {
    fresh(false);
    const auto file = inode(path);
    assert(start() == Layout::oneRun && changes.empty() && !pages && untouched(file) && done());
    assert(testCopy.log.size() == 1 && said("it lies in one run; requests far apart took 2000 2000 2000 0 0 us"));
    fresh(true);
    assert(start() == Layout::copied && said("it lies in many pieces") && said("the copy lies in one run") && said("copied in"));
    assert(pages == 1 + 4 * 2 + 4 && lastPercent == 100 && done());
    // Its music is read by the sums only for that.
    auto worn = original;
    const auto song = data::entries()[1].offset;
    worn[song] ^= 1;
    write(path, worn);
    unsigned char first = 0;
    assert(data::read(1, 0, &first, 1) && first == worn[song]);
    write(path, original);
    assert(start() == Layout::oneRun && changes.empty() && !pages && done());
    // The test of the console copies a good file too.
    const auto second = inode(path);
    assert(start(wait, true) == Layout::copied && did("write") > 4 && inode(path) != second && done());
}
// No power after any change, in the middle of any, and in the start after that too.
bool cutAt(unsigned at) {
    before = [at, n = 0u](const std::string&) mutable { if (n++ == at) powerOff(); };
    bool cut = false;
    try { start(); } catch (const PowerOff&) { cut = true; }
    before = nullptr;
    return cut;
}
void power() {
    unsigned moments = 0;
    for (bool cut = true; cut; ++moments) for (unsigned n = 0; n < 8; ++n) {
        fresh(true);
        cut = cutAt(moments);
        const auto layout = start();
        assert((layout == Layout::copied || layout == Layout::oneRun) && done());
    }
    assert(moments > 18);
    for (unsigned n = 0; n < 150; ++n) {
        fresh(true);
        for (unsigned cuts = 1 + dice() % 4; cuts--;) cutAt(dice() % moments);
        start();
        assert(done());
    }
    std::printf("  no power at %u moments, and in 150 random series of them\n", moments - 1);
}
// Between a whole copy and its name. Not one byte is written twice.
void exchange() {
    const auto half = [](std::function<void()> state) {
        fresh(true);
        write(copy, original);
        state();
        assert(start() == Layout::copied && !did("write") && !pages && done());
    };
    half([] {});
    const auto old = [](auto&& change) { auto bytes = original; change(bytes); write(path, bytes); scattered.insert(inode(path)); };
    // The old file is partly deleted. open() already knows, or the first who reads.
    const auto opens = [&](std::function<void()> state) {
        fresh(true);
        write(copy, original);
        state();
        assert(start() == Layout::oneRun && changes.empty() && done());
    };
    opens([] { unlink(path.c_str()); });
    opens([&] { old([](auto& bytes) { bytes.resize(4096); }); });
    opens([&] { old([](auto& bytes) { bytes.resize(100); }); });
    opens([&] { old([](auto& bytes) { bytes.clear(); }); });
    opens([&] { old([](auto& bytes) { std::fill(bytes.begin() + 512, bytes.end(), 0); }); });
    half([&] { old([](auto& bytes) { std::fill(bytes.end() - 100'000, bytes.end(), 0); }); });
    opens([] { unreadable = inode(path); });
    half([] { brokenLater = true; });
    // Without a copy the first who reads says that it cannot be read.
    fresh(true);
    data::close(); changes.clear(); pages = 0;
    assert(data::open(path.c_str()) == data::Status::ready);
    unreadable = inode(path);
    assert(data::makeContiguous(wait) == Layout::oneRun && changes.empty() && !pages);
    // Its version is not this game's: the player is told so, and it stays.
    fresh(true);
    write(copy, original);
    old([](auto& bytes) { auto header = fixture::DataFile::headerOf(bytes); header.version = 9; std::memcpy(bytes.data(), &header, sizeof header); fixture::DataFile::seal(bytes); });
    data::close();
    assert(data::open(path.c_str()) == data::Status::unsupported && inode(path) && read(copy) == original);
    // Two names of the same bytes: to delete one would free them.
    for (const bool pieces : {false, true}) {
        fresh(pieces);
        assert(!link(path.c_str(), copy.c_str()));
        assert(start() == (pieces ? Layout::noRun : Layout::oneRun) && changes.empty() && !pages && inode(copy));
    }
    // A copy of another file is none. Nor is one without its length or its header.
    auto other = original, shorter = original, blank = original;
    other[600] ^= 1;
    { auto header = fixture::DataFile::headerOf(other); header.indexSum ^= 1; std::memcpy(other.data(), &header, sizeof header); }
    shorter.resize(shorter.size() - 1);
    std::fill_n(blank.begin(), 512, 0);
    for (const auto& bytes : {other, shorter, blank, fixture::Bytes(100, 1), fixture::Bytes{}}) for (const bool pieces : {false, true}) {
        fresh(pieces);
        write(copy, bytes);
        assert(start() == (pieces ? Layout::copied : Layout::oneRun) && did("drop") == (pieces ? 2 : 1) && done());
    }
}
// The player does not wait, or leaves the game.
void leaves() {
    static unsigned at;
    static Answer answer;
    constexpr data::Page page = [](unsigned percent) { wait(percent); return pages > at ? answer : Answer::goOn; };
    fresh(true);
    start();
    const auto all = pages;
    for (at = 0; at < all; ++at) {
        answer = Answer::skip;
        fresh(true);
        const auto file = inode(path);
        assert(start(page) == Layout::kept && pages == at + 1 && untouched(file) && inode(note));
        // Never again, but for a test or another file.
        assert(start() == Layout::kept && changes.empty() && !pages && untouched(file));
        if (at % 5 == 0) {
            auto other = original;
            { auto header = fixture::DataFile::headerOf(other); header.reserved = at + 1; std::memcpy(other.data(), &header, sizeof header); fixture::DataFile::seal(other); }
            write(path, other);
            std::swap(original, other);
            assert(start() == Layout::copied && read(path) == original);
            std::swap(original, other);
            write(path, original);
            scattered.insert(inode(path));
        }
        assert(start(wait, true) == Layout::copied);
        answer = Answer::close;
        fresh(true);
        const auto again = inode(path);
        assert(start(page) == Layout::closed && pages == at + 1 && untouched(again) && !inode(note));
        assert(start() == Layout::copied && done());
    }
}
// No room, or none in one run.
void full() {
    const std::uint64_t needed = original.size() + (64u << 20);
    fresh(true);
    const auto file = inode(path);
    testCopy.room = needed - 1;
    for (unsigned n = 0; n < 2; ++n) assert(start() == Layout::noRoom && changes.empty() && !pages && untouched(file) && !inode(note) && said("no room"));
    testCopy.room = needed; // The player made some.
    assert(start() == Layout::copied && done());
    fresh(true);
    nextInPieces = true;
    const auto other = inode(path);
    assert(start() == Layout::noRun && pages == 1 && did("half write") == 2 && untouched(other) && inode(note)); // The blank header and the note.
    assert(start() == Layout::kept && changes.empty() && !pages && untouched(other));
}
// The card refuses once, whatever it is asked, or always.
void refusals() {
    unsigned refused = 0;
    for (bool reached = true; reached; ++refused) {
        fresh(true);
        reached = false;
        std::string at;
        testCopy.refuses = [&, n = 0u](const char* what) mutable { if (n++ != refused) return false; reached = true; at = what; return true; };
        const auto layout = start();
        testCopy.refuses = nullptr;
        if (!reached) { assert(done()); break; }
        if (at == "rename" || (at == "drop" && layout == Layout::copied)) {
            assert(layout == Layout::copied && data::openPath() == copy);
            assert(start() == (at == "drop" ? Layout::copied : Layout::oneRun) && !did("write") && done());
            continue;
        }
        assert(layout == Layout::failed && data::openPath() == path && inode(note) && !inode(copy));
        assert(start() == Layout::kept && changes.empty());
    }
    std::printf("  refused at %u moments\n", refused);
    assert(refused > 20);
    for (const std::string never : {"drop", "rename"}) {
        fresh(true);
        testCopy.refuses = [&](const char* what) { return what == never; };
        assert(start() == Layout::copied && did("write") > 4 && data::openPath() == copy);
        for (unsigned n = 0; n < 2; ++n) {
            const auto layout = start();
            assert(!did("write") && !pages && !scattered.contains(inode(data::openPath())));
            assert(never == "drop" ? layout == Layout::copied && data::openPath() == copy : layout == Layout::oneRun && data::openPath() == path);
        }
    }
}
// The card is taken out, and put back when the game goes on.
void out() {
    unsigned moments = 0;
    for (bool reached = true; reached; ++moments) {
        fresh(true);
        reached = false;
        before = [&, n = 0u](const std::string&) mutable { if (n++ == moments) { reached = true; testCard.take(); } };
        start();
        before = nullptr;
        start();
        assert(done() || (inode(note) && untouched(inode(path))));
    }
    assert(moments > 18);
}
// Whether the game would miss a byte: some lie between two entries or two blocks.
bool matters(std::size_t at) {
    const auto header = fixture::DataFile::headerOf(original);
    if (at < sizeof header || (at >= header.indexOffset && at < header.indexOffset + header.indexBytes)) return true;
    const auto row = [&](data::Header::Table table, std::uint32_t n, auto out) { std::memcpy(&out, original.data() + header.indexOffset + table.offset + n * sizeof out, sizeof out); return out; };
    for (std::uint32_t n = 0; n < header.entries.count; ++n) {
        const auto entry = row(header.entries, n, data::Entry{});
        if (at < entry.offset || at >= entry.offset + entry.stored) continue;
        auto end = entry.offset;
        for (std::uint32_t b = 0; entry.blocks != data::none; ++b) {
            const auto block = row(header.blocks, entry.blocks + b, data::Block{});
            if (at < end + block.stored()) return true;
            end += (block.stored() + 3) / 4 * 4;
            if (at < end) return false;
        }
        return true;
    }
    return false;
}
// The card says that it wrote, and did not.
void forgets() {
    const auto header = fixture::DataFile::headerOf(original);
    for (unsigned n = 0; n < 60; ++n) {
        fresh(true);
        const auto file = inode(path);
        auto at = n < 2 ? n * (original.size() - 1) : n < 6 ? header.indexOffset + dice() % header.indexBytes : dice() % original.size();
        while (!matters(at)) at = dice() % original.size();
        const unsigned flush = at < 512 ? 4 : 3; // After the header, or after the rest.
        before = [&, flushes = 0u, spoilt = false](const std::string& what) mutable {
            if (n % 2 && flushes == 2 && what == "write") { // It failed a while before.
                unsigned char byte;
                testCard.out = true;
                assert(!data::readRaw(0, &byte, 1));
                testCard.out = false;
                testCard.seconds = testCard.seconds + 100;
            }
            if (flushes == flush && !spoilt) { auto bytes = read(copy); bytes[at] ^= 1u << n % 8; write(copy, bytes); spoilt = true; }
            flushes += what == "flush";
            if (flushes == flush && !spoilt) { auto bytes = read(copy); bytes[at] ^= 1u << n % 8; write(copy, bytes); spoilt = true; }
        };
        assert(start() == Layout::failed && said("the copy is not right") && untouched(file) && inode(note));
    }
}
// The card says that it read, and gave a wrong byte: of the old file while it was
// copied, or because that one is damaged. Or it does not read the copy. The old file
// goes only for one that has all of its sums.
void misreads() {
    const auto failed = [](std::function<void()> when, unsigned at) {
        const auto file = inode(path);
        before = [&, n = 0u](const std::string& what) mutable { if (what == "write" && n++ == at) when(); };
        assert(start() == Layout::failed && said("the copy is not right") && inode(path) == file && !inode(copy) && inode(note) && data::openPath() == path);
        assert(data::damagedBlock() == data::none && !testCard.spoil);
        before = nullptr;
    };
    for (unsigned piece = 1; piece < 4; ++piece) { // The write of a piece comes before the read of the next one.
        fresh(true);
        failed([] { testCard.spoil = 1; }, piece);
    }
    fresh(true);
    failed([] { unreadable = inode(copy); }, 4);
    const auto good = original;
    std::size_t at = original.size() / 2;
    while (!matters(at)) ++at;
    original[at] ^= 1;
    fresh(true);
    failed([] {}, 0);
    original = good;
}
}

int main() {
    char folder[] = "/tmp/data-contiguous-XXXXXX";
    assert(mkdtemp(folder));
    path = std::string(folder) + "/data.twilight"; copy = path + ".new"; note = std::string(folder) + "/data-in-pieces.txt";
    fixture::DataFile file;
    std::mt19937 bytes(1);
    fixture::Bytes large(3 * 512 * 1024 + 700); // Four pieces of the copy.
    for (auto& b : large) b = static_cast<unsigned char>(bytes());
    file.file("large.bin", large, true);
    file.model({1}, 32, fixture::Bytes(3000, 7), fixture::Bytes(9000, 9));
    original = file.bytes();
    assert(original.size() > 3 * 512 * 1024 && original.size() < 4 * 512 * 1024);
    testCard.asked = request;
    testCopy.asked = change;
    testCopy.pieces = [](const char* name) { return scattered.contains(inode(name)); };
    once(); std::puts("copied once");
    power(); std::puts("power");
    exchange(); std::puts("exchange");
    leaves(); std::puts("the player leaves");
    full(); std::puts("full card");
    refusals(); std::puts("refusals");
    out(); std::puts("card out");
    forgets(); std::puts("forgotten bytes");
    misreads(); std::puts("wrong bytes read");
    data::close();
    for (const auto& name : {path, copy, note}) unlink(name.c_str());
    rmdir(folder);
    std::puts("data contiguous: ok");
}
