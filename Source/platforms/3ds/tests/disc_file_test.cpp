// Host test of runtime/disc.cpp: the disc's file table inside data.twilight.
#include "../runtime/disc.hpp"
#include "data_fixture.hpp"
#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <random>
#include <thread>
#include <utility>

using namespace dusk::native;
using namespace fixture;
namespace {
struct Rows { std::uint32_t other, wrongLogo, res, object, logo, empty, sibling, top; };
// The same basename under two parents, an empty file, a sibling after a folder.
Rows sample(DataFile& out, const char* emptyName = "empty", bool plain = false) {
    Rows r{};
    r.other = out.folder("Other", [&] { r.wrongLogo = out.file("LogoUs.arc", bytesOf("bad")); });
    r.res = out.folder("Res", [&] {
        r.object = out.folder("Object", [&] {
            r.logo = out.file("LogoUs.arc", bytesOf("synthetic"), plain);
            r.empty = out.file(emptyName, {});
        });
        r.sibling = out.file("sibling", bytesOf("hello"));
    });
    r.top = out.file("top.bin", bytesOf("topfile"), true);
    return r;
}

int probe(const char* path) {
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    Disc disc;
    if (disc.open(path) != DiscStatus::ready) return 2;
    const auto opened = Clock::now();
    DiscFile file, insensitive, indexed;
    if (disc.findFile("/res/Object/LogoUs.arc", file) != DiscFileStatus::ready ||
        disc.findFile("RES/OBJECT/LOGOUS.ARC", insensitive) != DiscFileStatus::ready ||
        disc.openFile(file.entryIndex(), indexed) != DiscFileStatus::ready ||
        file.entryIndex() != insensitive.entryIndex() || file.size() != indexed.size()) return 3;
    if (disc.sourceReads()) return 6;
    const auto located = Clock::now();
    std::vector<unsigned char> whole(file.size()), part(4096);
    if (whole.size() < part.size() || !disc.readFile(file, 0, whole.data(), whole.size()) || std::memcmp(whole.data(), "RARC", 4) ||
        !disc.readFile(indexed, 0, part.data(), part.size()) || !std::equal(part.begin(), part.end(), whole.begin()) ||
        disc.readFile(file, file.size(), part.data(), 1)) return 4;
    const auto finished = Clock::now();
    const auto ms = [](auto a, auto b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    std::printf("PASS: a real data.twilight: LogoUs.arc of %u bytes by path, by index and in part, an archive without its Yaz0 layer; "
                "lookups read nothing; open_ms=%.3f lookup_ms=%.3f read_ms=%.3f (host timing); no payload saved\n",
                file.size(), ms(started, opened), ms(opened, located), ms(located, finished));
    data::close();
    return 0;
}

void lookups(const std::string& path) {
    DataFile image;
    const auto at = sample(image);
    image.save(path);
    Disc disc;
    DiscFile file, indexed;
    DiscDirectory root, nested;
    DiscDirectoryEntry child;
    char byte;
    assert(disc.currentStatus() == DiscStatus::missing);
    assert(disc.findFile("res/Object/LogoUs.arc", file) == DiscFileStatus::notReady);
    assert(disc.openFile(at.logo, file) == DiscFileStatus::notReady && disc.findDirectory("/", root) == DiscFileStatus::notReady);
    assert(!disc.readFile(DiscFile{}, 0, &byte, 1));
    assert(disc.open(path.c_str()) == DiscStatus::ready && disc.currentStatus() == DiscStatus::ready);
    assert(disc.findDirectory("/", root) == DiscFileStatus::ready && root.entryIndex() == 0);
    for (auto expected : {at.other, at.res, at.top}) assert(disc.readDirectory(root, child) == DiscFileStatus::ready && child.index == expected);
    assert(disc.readDirectory(root, child) == DiscFileStatus::notFound && child.name[0] == 0);
    assert(disc.rewindDirectory(root));
    assert(disc.readDirectory(root, child) == DiscFileStatus::ready && child.index == at.other && child.directory && !std::strcmp(child.name.data(), "Other"));
    assert(disc.findDirectory("RES/OBJECT", nested) == DiscFileStatus::ready && nested.entryIndex() == at.object);
    assert(disc.readDirectory(nested, child) == DiscFileStatus::ready && child.index == at.logo && !child.directory);
    assert(disc.readDirectory(nested, child) == DiscFileStatus::ready && child.index == at.empty);
    assert(disc.readDirectory(nested, child) == DiscFileStatus::notFound);
    assert(disc.openDirectory(at.logo, nested) == DiscFileStatus::notFound && disc.openDirectory(UINT32_MAX, nested) == DiscFileStatus::notFound);
    assert(disc.findDirectory("res/../Object", nested) == DiscFileStatus::invalidPath);
    assert(!disc.directoryValid(DiscDirectory{}) && !disc.rewindDirectory(nested));
    for (unsigned i = 0; i < 100; ++i) {
        assert(disc.findFile("/res/Object/LogoUs.arc", file) == DiscFileStatus::ready);
        assert(disc.findDirectory("/res/Object", nested) == DiscFileStatus::ready && disc.readDirectory(nested, child) == DiscFileStatus::ready);
    }
    assert(disc.sourceReads() == 0); // no request to the card in a lookup
    for (const auto* name : {"/res/Object/LogoUs.arc", "res/object/logous.arc", "RES/OBJECT/LOGOUS.ARC"}) {
        assert(disc.findFile(name, file) == DiscFileStatus::ready && file.entryIndex() == at.logo && file.size() == 9);
        std::array<char, 10> bytes{};
        assert(disc.readFile(file, 0, bytes.data(), 9) && !std::strcmp(bytes.data(), "synthetic"));
        assert(disc.readFile(file, 3, bytes.data(), 3) && !std::memcmp(bytes.data(), "the", 3));
        assert(!disc.readFile(file, 9, bytes.data(), 1) && !disc.readFile(file, 8, bytes.data(), 2) && !disc.readFile(file, UINT64_MAX, bytes.data(), 1));
        assert(!disc.readFile(file, 0, nullptr, 1) && !disc.readFile(file, 0, bytes.data(), SIZE_MAX) && disc.readFile(file, 9, nullptr, 0));
    }
    assert(disc.openFile(file.entryIndex(), indexed) == DiscFileStatus::ready && indexed.size() == file.size());
    for (unsigned index : {0u, at.other, at.res, at.object, at.top + 1, UINT32_MAX}) assert(disc.openFile(index, indexed) == DiscFileStatus::notFound);
    for (const auto* name : {"res", "res/Object", "res/Object/missing", "res/Object/LogoUs.arc/child",
                             "res/LogoUs.arc", "res/Object/sibling", "other/sibling", "missing"})
        assert(disc.findFile(name, indexed) == DiscFileStatus::notFound);
    for (const auto* name : {"", "/", "//res", "res//Object", "res/", ".", "..", "res/./Object",
                             "res/../Object", "res\\Object", "res/\x1f", "res/\x7f"})
        assert(disc.findFile(name, indexed) == DiscFileStatus::invalidPath);
    std::string tooDeep;
    for (unsigned i = 0; i < 65; ++i) { if (i) tooDeep += '/'; tooDeep += 'a'; }
    assert(disc.findFile(nullptr, indexed) == DiscFileStatus::invalidPath);
    for (const auto& name : {std::string(1024, 'a'), std::string(256, 'a'), tooDeep}) assert(disc.findFile(name.c_str(), indexed) == DiscFileStatus::invalidPath);
    assert(disc.findFile("/res/Object/empty", indexed) == DiscFileStatus::ready && indexed.size() == 0);
    assert(disc.readFile(indexed, 0, nullptr, 0) && !disc.readFile(indexed, 0, &byte, 1));
    assert(disc.findFile("res/sibling", indexed) == DiscFileStatus::ready && indexed.entryIndex() == at.sibling);
    assert(disc.findFile("top.bin", indexed) == DiscFileStatus::ready && indexed.entryIndex() == at.top);
    // A second view of the same file, as the title and the game have.
    Disc second;
    assert(second.open(path.c_str()) == DiscStatus::ready && second.readFile(file, 0, &byte, 1) && byte == 's');
    // A failed read says so and the next good one says ready again.
    const auto whole = image.bytes();
    DataFile::write(path, {});
    assert(!disc.readFile(file, 0, &byte, 1) && disc.currentStatus() == DiscStatus::ioError);
    DataFile::write(path, whole);
    assert(disc.readFile(file, 0, &byte, 1) && disc.currentStatus() == DiscStatus::ready);
    // So does a damaged file, which is not the card's error.
    auto bad = whole;
    const auto logo = std::ranges::search(bad, bytesOf("synthetic")).begin();
    assert(logo != bad.end());
    *logo ^= 1;
    DataFile::write(path, bad);
    assert(!disc.readFile(file, 0, &byte, 1) && disc.currentStatus() == DiscStatus::malformed);
    assert(disc.readFile(indexed, 0, &byte, 1) && disc.currentStatus() == DiscStatus::ready);
    DataFile::write(path, whole);
    assert(disc.readFile(file, 0, &byte, 1) && byte == 's' && disc.currentStatus() == DiscStatus::ready);
    data::close();
    // Names that differ only in case under one parent are refused by lookup.
    DataFile twins;
    const auto twin = sample(twins, "LOGOUS.ARC");
    twins.save(path);
    assert(disc.open(path.c_str()) == DiscStatus::ready && disc.findFile("res/Object/LogoUs.arc", file) == DiscFileStatus::malformed);
    assert(disc.openFile(twin.logo, file) == DiscFileStatus::ready);
    data::close();
    assert(disc.open((path + ".absent").c_str()) == DiscStatus::missing && disc.openFile(twin.logo, file) == DiscFileStatus::notReady);
}
void tables(const std::string& path) {
    DataFile image;
    const auto at = sample(image);
    const auto whole = image.bytes();
    const auto header = DataFile::headerOf(whole);
    const auto table = std::size_t{data::sectorBytes} + header.disc.offset;
    const auto names = table + std::size_t(at.top + 1) * 12;
    const auto refused = [&](std::size_t where, std::uint32_t value) {
        auto bad = whole; putBe32(bad.data() + where, value); DataFile::seal(bad); DataFile::write(path, bad);
        Disc disc; DiscFile file;
        assert(disc.open(path.c_str()) == DiscStatus::malformed && disc.currentStatus() == DiscStatus::malformed);
        assert(disc.findFile("res/Object/LogoUs.arc", file) == DiscFileStatus::notReady);
        data::close();
    };
    refused(table, 0);                           // the root is no directory
    refused(table + 8, 65537);                   // more rows than the table has
    refused(table + at.object * 12 + 8, at.top + 1);    // a folder that ends after its parent
    refused(table + at.object * 12 + 8, at.object);     // one that ends before it starts
    refused(table + at.object * 12 + 4, at.other);      // another parent
    refused(table + at.logo * 12, 0x00ffffff);   // a name outside the table
    refused(table + at.logo * 12 + 4, at.logo + 1);     // another file's entry
    refused(table + at.logo * 12 + 8, 10);       // a length that is not the entry's
    refused(names + 1, 0x612f6200);              // a slash in a name
    refused(names + 1, 0x2e2e0000);              // the name ".."
}
// Files damaged at random, by themselves or under right sums, are refused or read,
// and no byte outside a buffer is. Without right sums a read never gives wrong bytes.
void waveBanks(const std::string& path) {
    DataFile image;
    Bytes samples(128*1024,0x5a);
    const auto bank=image.file("Epona.AW",samples,true);
    const auto other=image.file("Village.aw",samples,true);
    image.save(path);
    Disc disc;
    DiscFile file;
    assert(disc.open(path.c_str())==DiscStatus::ready);
    Bytes out(samples.size());
    assert(disc.openFile(bank,file)==DiscFileStatus::ready);
    data::testCard.spoil=1;
    assert(disc.readFile(file,0,out.data(),out.size()) && out==samples);
    assert(disc.openFile(other,file)==DiscFileStatus::ready);
    data::testCard.spoil=2;
    assert(!disc.readFile(file,0,out.data(),out.size()) && disc.currentStatus()==DiscStatus::malformed);
    assert(data::testCard.spoil==0);
    assert(disc.readFile(file,0,out.data(),out.size()) && out==samples);
    data::close();
    std::puts("PASS: wave banks retry silent corruption and reject a second bad block");
}

void damagedFiles(const std::string& path) {
    constexpr std::uint32_t largest = 8u << 20; // a caller could not allocate more
    std::mt19937 random(20261222);
    const auto below = [&](std::size_t limit) { return static_cast<std::uint32_t>(random() % limit); };
    const auto made = [&](std::size_t size) { Bytes out(size); for (std::size_t i = 0; i < size; ++i) out[i] = static_cast<unsigned char>(i / 64 % 3 ? i >> 6 : random()); return out; };
    DataFile image;
    std::vector<std::pair<std::uint32_t, Bytes>> files;
    const auto add = [&](const char* name, std::size_t size, bool plain = false) { const auto bytes = made(size); files.emplace_back(image.file(name, bytes, plain), bytes); };
    image.folder("res", [&] {
        add("one.arc", 3 * data::blockBytes + 777); add("nil", 0);
        image.folder("Stage", [&] { add("STG_00.arc", 140000); add("R00.arc", 1000); });
        add("song.ast", 140000, true); add("film.thp", 1000, true);
    });
    Sha model{}, changed{};
    model.fill(3); changed.fill(9);
    const auto cpu = made(4000), gpu = made(140000);
    image.model(model, 100, cpu, gpu); image.model(changed, 200, made(300), {}); image.variant(model, 5, changed);
    image.bank("images.dni", made(150000));
    const auto whole = image.bytes();
    const auto index = DataFile::headerOf(whole).indexOffset, indexBytes = DataFile::headerOf(whole).indexBytes;
    const auto word = [&](std::uint32_t old) -> std::uint32_t {
        switch (below(6)) {
        case 0: return random();
        case 1: return ~0u - below(9);
        case 2: return below(9);
        case 3: return old + below(9) - 4;
        case 4: return old ^ 1u << below(32);
        default: return std::uint32_t(whole.size()) - below(600);
        }
    };
    const auto walk = [&](const auto& self, Disc& disc, DiscDirectory from) -> void {
        DiscDirectoryEntry child;
        while (disc.readDirectory(from, child) == DiscFileStatus::ready) {
            DiscDirectory inner;
            DiscFile file;
            if (disc.openDirectory(child.index, inner) == DiscFileStatus::ready) self(self, disc, inner);
            if (disc.openFile(child.index, file) != DiscFileStatus::ready || file.size() > largest) continue;
            const auto out = std::make_unique<unsigned char[]>(file.size());
            disc.readFile(file, 0, out.get(), std::min<std::size_t>(file.size(), 32));
            disc.readFile(file, 0, out.get(), file.size());
        }
    };
    static unsigned char windows[2 * 2 * data::blockBytes];
    unsigned refused = 0, unsealed = 0, sealed = 0, discs = 0, failed = 0;
    for (unsigned n = 0; n < 1200; ++n) {
        auto bad = whole;
        const auto kind = n % 4;
        for (auto changes = 1 + below(3); changes; --changes) {
            if (kind == 0) bad[below(bad.size())] ^= static_cast<unsigned char>(1u << below(8));
            else if (kind == 1) { // a lost cluster
                const auto from = below(bad.size());
                std::fill_n(bad.begin() + from, std::min<std::size_t>(1 + below(4096), bad.size() - from), below(2) ? 0 : 0xff);
            } else {
                const auto at = kind == 2 ? index + below(indexBytes / 4) * 4 : 20 + below(27) * 4; // the index, or the header's own numbers
                std::uint32_t value;
                std::memcpy(&value, bad.data() + at, 4);
                value = word(value);
                std::memcpy(bad.data() + at, &value, 4);
            }
        }
        if (kind == 1 && !below(4)) bad.resize(below(bad.size()));
        if (kind >= 2) {
            auto header = DataFile::headerOf(bad);
            if (header.indexOffset <= bad.size() && header.indexBytes <= bad.size() - header.indexOffset) header.indexSum = data::sumOf(bad.data() + header.indexOffset, header.indexBytes);
            header.sum = data::sumOf(&header, sizeof header - 4);
            std::memcpy(bad.data(), &header, sizeof header);
        }
        DataFile::write(path, bad);
        if (data::open(path.c_str()) != data::Status::ready) { ++refused; assert(!data::ready()); continue; }
        ++(kind < 2 ? unsealed : sealed);
        const bool all = below(2);
        if (all) data::checkAll();
        for (std::uint32_t entry = 0; entry < data::entries().size(); ++entry) {
            const auto raw = data::entries()[entry].raw;
            if (!raw || raw > largest) continue;
            const auto from = below(raw), size = 1 + below(raw - from);
            const auto part = std::make_unique<unsigned char[]>(size), one = std::make_unique<unsigned char[]>(raw);
            const bool ok[]{data::read(entry, from, part.get(), size), data::read(entry, 0, one.get(), raw)};
            failed += !ok[0] + !ok[1];
            if (kind >= 2 || (!all && data::entries()[entry].blocks == data::none)) continue;
            for (const auto& [number, bytes] : files) if (number == entry)
                assert((!ok[0] || std::equal(part.get(), part.get() + size, bytes.begin() + from)) && (!ok[1] || std::equal(bytes.begin(), bytes.end(), one.get())));
        }
        for (const auto& row : data::models()) {
            data::ModelParts parts;
            if (!data::findModel(row.sha256, parts) || parts.cpuBytes > largest || parts.gpuBytes > largest) continue;
            const auto a = std::make_unique<unsigned char[]>(parts.cpuBytes), b = std::make_unique<unsigned char[]>(parts.gpuBytes);
            const bool ok = data::readModel(parts, a.get(), b.get());
            failed += !ok;
            if (kind < 2 && ok && row.sha256 == model) assert(std::equal(cpu.begin(), cpu.end(), a.get()) && std::equal(gpu.begin(), gpu.end(), b.get()));
        }
        data::find("images.dni"); data::variantOf(data::numberOf(model), 5);
        Disc disc;
        assert(disc.configureReadAhead(windows, sizeof windows, 2, 2 * data::blockBytes, data::blockBytes));
        DiscDirectory root;
        if (disc.open(path.c_str()) == DiscStatus::ready && disc.findDirectory("/", root) == DiscFileStatus::ready) { ++discs; walk(walk, disc, root); }
        data::close();
    }
    assert(refused && unsealed && sealed && discs && failed);
    std::printf("PASS: 1200 damaged files: %u refused at once, %u opened and %u more with right sums over the damage, %u disc tables walked, %u reads refused\n",
                refused, unsealed, sealed, discs, failed);
}
// What fails while the windows read ahead of the few bytes that were asked for.
void readingAhead(const std::string& path) {
    Bytes bytes(3 * data::blockBytes);
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<unsigned char>((i * 2654435761u) >> 24);
    DataFile image;
    const auto row = image.file("three", bytes);
    auto whole = image.bytes();
    DataFile::write(path, whole);
    static unsigned char storage[2 * 2 * data::blockBytes];
    Disc disc;
    DiscFile file;
    assert(disc.configureReadAhead(storage, sizeof storage, 2, 2 * data::blockBytes, data::blockBytes) && disc.open(path.c_str()) == DiscStatus::ready &&
           disc.openFile(row, file) == DiscFileStatus::ready);
    auto& card = data::testCard;
    static unsigned asked;
    card.asked = [] { ++asked; };
    Bytes out(32);
    const auto right = [&](std::uint32_t offset) { return disc.readFile(file, offset, out.data(), out.size()) && std::equal(out.begin(), out.end(), bytes.begin() + offset); };
    // A card that is out is asked for the window, and not once more for the bytes alone.
    card.out = true;
    assert(!right(0) && asked == 6);
    card.out = false;
    assert(right(0));
    card.asked = nullptr;
    // A damaged block behind the wanted one is nobody's yet: the second window brings two.
    data::Entry entry;
    data::Block first, second;
    const auto header = DataFile::headerOf(whole);
    std::memcpy(&entry, whole.data() + header.indexOffset + header.entries.offset + row * sizeof entry, sizeof entry);
    const auto blocks = whole.data() + header.indexOffset + header.blocks.offset + entry.blocks * sizeof first;
    std::memcpy(&first, blocks, sizeof first); std::memcpy(&second, blocks + sizeof first, sizeof second);
    whole[entry.offset + (first.stored() + 3) / 4 * 4 + (second.stored() + 3) / 4 * 4 + 9] ^= 1;
    DataFile::write(path, whole);
    assert(right(data::blockBytes) && disc.readAheadState().stats().fallbacks.get() == 1 && !right(2 * data::blockBytes));
    data::close();
    std::puts("PASS: a card that is out is asked once for a small read, a damaged block that was only read ahead does not fail one");
}
// The game sees what the observer published, and two loaders read at once: a
// good read ends between a failed one's status and its publishing.
void driveState(const std::string& path) {
    DataFile image;
    const auto at = sample(image);
    image.save(path);
    static Disc* disc;
    static DiscFile file;
    static DiscStatus published;
    static bool overtake;
    Disc one;
    disc = &one;
    assert(one.open(path.c_str()) == DiscStatus::ready && one.openFile(at.logo, file) == DiscFileStatus::ready);
    static const auto read = [] { unsigned char byte; return disc->readFile(file, 0, &byte, 1); };
    one.observeState([](DiscStatus status) {
        if (std::exchange(overtake, false)) { data::testCard.out = false; assert(read()); }
        published = status;
    });
    assert(published == DiscStatus::ready);
    data::testCard.out = true; overtake = true;
    assert(!read() && published == DiscStatus::ioError && one.currentStatus() == DiscStatus::ready); // The older news came last.
    assert(read() && published == DiscStatus::ready);
    one.observeState(nullptr);
    data::close();
    std::puts("PASS: a drive status published out of order by two readers holds until the next read only");
}
// The way the game reads: small steps through the windows, on several threads,
// with a file per thread and one they share.
void readers(const std::string& path) {
    DataFile image;
    std::vector<Bytes> contents;
    std::vector<std::uint32_t> rows;
    for (unsigned f = 0; f < 5; ++f) {
        Bytes bytes(300000 + f * 77777);
        for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<unsigned char>((i >> 7) * 31 + i % 17 + f);
        rows.push_back(image.file("file" + std::to_string(f), bytes, f == 4));
        contents.push_back(std::move(bytes));
    }
    image.save(path);
    static unsigned char storage[2 * 2 * data::blockBytes];
    Disc disc;
    assert(disc.configureReadAhead(storage, sizeof storage, 2, 2 * data::blockBytes, data::blockBytes) && disc.open(path.c_str()) == DiscStatus::ready);
    std::vector<std::thread> threads;
    std::atomic<unsigned> reads{};
    for (unsigned t = 0; t < 4; ++t) threads.emplace_back([&, t] {
        Bytes out(70000);
        for (unsigned which : {t, 4u}) {
            DiscFile file;
            assert(disc.openFile(rows[which], file) == DiscFileStatus::ready);
            const std::size_t step = which == 4 ? 0x4000 : t == 0 ? 32 : t == 1 ? 8192 : t == 2 ? 5000 : 70000;
            for (std::size_t offset = 0; offset < file.size(); offset += step) {
                const auto size = std::min<std::size_t>(step, file.size() - offset);
                assert(disc.readFile(file, offset, out.data(), size) && !std::memcmp(out.data(), contents[which].data() + offset, size));
                ++reads;
            }
        }
    });
    for (auto& t : threads) t.join();
    data::close();
    std::printf("PASS: 4 threads, %u reads of 5 files through 2 windows in %u requests\n", reads.load(), disc.sourceReads());
}
}

int main(int argc, char** argv) {
    if (argc == 3 && !std::strcmp(argv[1], "--data")) return probe(argv[2]);
    assert(argc == 2);
    const auto path = std::string(argv[1]) + "/disc-files-test.twilight";
    lookups(path);
    tables(path);
    waveBanks(path);
    damagedFiles(path);
    readingAhead(path);
    driveState(path);
    readers(path);
    std::remove(path.c_str());
    std::puts("PASS: file table hierarchy, ASCII case folding, indexed opens, extents, empty files, invalid paths, ambiguous names, "
              "folder skipping/rewind, a card error and its end, malformed tables");
}
