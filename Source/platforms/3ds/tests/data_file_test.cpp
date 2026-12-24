// Host test of data.twilight's reader (runtime/data_file.cpp) and of its LZ4
// decoder (runtime/lz4_block.hpp), with files made by data_fixture.hpp.
#include "../runtime/lz4_block.hpp"
#include "data_fixture.hpp"
#include <atomic>
#include <memory>
#include <random>
#include <thread>

using namespace fixture;
namespace {
std::mt19937 random32(20261221);
unsigned below(unsigned limit) { return unsigned(random32() % limit); }

Bytes noise(std::size_t size) { Bytes out(size); for (auto& b : out) b = static_cast<unsigned char>(random32()); return out; }
// Words from a small vocabulary with noise between them: matches near and far.
Bytes compressible(std::size_t size) {
    Bytes out;
    const auto words = noise(4096);
    while (out.size() < size) {
        if (below(5)) { const auto at = below(4000), n = 4 + below(92); out.insert(out.end(), words.begin() + at, words.begin() + std::min<unsigned>(at + n, 4096)); }
        else if (below(2)) out.insert(out.end(), 1 + below(700), static_cast<unsigned char>(below(256)));
        else for (unsigned n = below(40); n; --n) out.push_back(static_cast<unsigned char>(random32()));
    }
    out.resize(size);
    return out;
}
// The decoder against exact heap buffers, where the sanitizer sees one byte
// read or written outside.
bool decode(const Bytes& in, Bytes& out) {
    const auto source = std::make_unique<unsigned char[]>(in.size());
    const auto target = std::make_unique<unsigned char[]>(out.size());
    std::copy(in.begin(), in.end(), source.get());
    const bool ok = dusk::native::lz4::decode(source.get(), in.size(), target.get(), out.size());
    std::copy(target.get(), target.get() + out.size(), out.begin());
    return ok;
}
void decoder() {
    unsigned good = 0, damaged = 0, refused = 0;
    // What the fixture's encoder writes.
    for (unsigned n = 0; n < 400; ++n) {
        const auto raw = n % 3 ? compressible(1 + below(20000)) : noise(1 + below(300));
        Bytes out(raw.size());
        assert(decode(lz4(raw.data(), raw.size()), out) && out == raw);
        ++good;
    }
    // Any sequences the format allows, also ones no encoder would choose.
    for (unsigned n = 0; n < 4000; ++n) {
        Bytes in, raw;
        const auto length = [&](std::size_t rest) { for (; rest >= 255; rest -= 255) in.push_back(255); in.push_back(static_cast<unsigned char>(rest)); };
        for (unsigned sequences = below(12) + 1; sequences; --sequences) {
            const std::size_t literals = !raw.size() || below(3) ? 1 + below(below(8) ? 24 : 700) : 0;
            const std::size_t match = sequences == 1 ? 0 : 4 + below(below(8) ? 40 : 900);
            in.push_back(static_cast<unsigned char>(std::min<std::size_t>(literals, 15) << 4 | (match ? std::min<std::size_t>(match - 4, 15) : 0)));
            if (literals >= 15) length(literals - 15);
            for (std::size_t i = 0; i < literals; ++i) { in.push_back(static_cast<unsigned char>(random32())); raw.push_back(in.back()); }
            if (!match) break;
            const std::size_t distance = 1 + below(unsigned(std::min<std::size_t>(raw.size(), below(2) ? 20 : 65535)));
            in.push_back(static_cast<unsigned char>(distance)); in.push_back(static_cast<unsigned char>(distance >> 8));
            if (match >= 19) length(match - 19);
            for (std::size_t i = 0; i < match; ++i) raw.push_back(raw[raw.size() - distance]);
        }
        Bytes out(raw.size());
        assert(decode(in, out) && out == raw);
        ++good;
        // One byte more or less is not this block.
        if (!raw.empty()) { Bytes shorter(raw.size() - 1); assert(!decode(in, shorter)); }
        Bytes longer(raw.size() + 1); assert(!decode(in, longer));
        // Damage: any answer, no byte outside the buffers.
        for (unsigned d = 0; d < 6; ++d) {
            auto bad = in;
            if (d < 4) bad[below(unsigned(bad.size()))] ^= static_cast<unsigned char>(1 + below(255));
            else bad.resize(below(unsigned(bad.size())));
            if (!decode(bad, out)) ++refused;
            ++damaged;
        }
    }
    Bytes none;
    assert(!decode({}, none) && decode({0}, none));
    std::printf("PASS LZ4 blocks: %u decoded exactly, %u damaged ones handled (%u refused)\n", good, damaged, refused);
}

struct Contents { DataFile file; std::vector<std::pair<std::uint32_t, Bytes>> entries; Bytes cpu, gpu, bank; Sha made{}, result{}, source{}; std::uint32_t stage{}; };
Contents contents() {
    Contents c;
    const auto add = [&](const char* name, Bytes bytes, bool plain = false) { c.entries.emplace_back(c.file.file(name, bytes, plain), bytes); };
    c.file.folder("res", [&] {
        add("small", bytesOf("twilight"));
        add("empty", {});
        add("blocks", compressible(3 * data::blockBytes + 4321));
        add("noise", noise(2 * data::blockBytes + 77));
        add("exact", compressible(2 * data::blockBytes));
        c.stage = c.file.folder("Stage", [&] { add("STG_00.arc", compressible(70000)); });
        add("sound", noise(700001), true);
        add("film", noise(513), true);
        add("large", compressible(2'500'000));
    });
    c.made.fill(0x51); c.result.fill(0x52); c.source.fill(0x10);
    c.cpu = compressible(30000); c.gpu = compressible(400000); c.bank = compressible(200000);
    c.file.model(c.made, 1234, c.cpu, c.gpu);
    c.file.model(c.result, 1234, bytesOf("cpu"), {});
    c.file.sourceOnly(c.source, 99);
    c.file.variant(c.made, c.stage, c.result);
    c.file.bank("images.dni", c.bank);
    return c;
}
void everyRead(const Contents& c) {
    for (const auto& [entry, bytes] : c.entries) {
        const auto& row = data::entries()[entry];
        assert(row.raw == bytes.size());
        for (unsigned n = 0; n < 60; ++n) {
            const std::uint32_t offset = !n || bytes.empty() ? 0 : below(4) ? below(unsigned(bytes.size())) : below(unsigned(bytes.size() / data::blockBytes + 1)) * data::blockBytes;
            const std::size_t left = bytes.size() - offset, size = !n || !below(4) ? left : std::min<std::size_t>(left, 1 + below(below(2) ? 600 : 500000));
            const auto out = std::make_unique<unsigned char[]>(size + 1);
            out[size] = 0xa5;
            assert(data::read(entry, offset, out.get(), size) && std::equal(out.get(), out.get() + size, bytes.begin() + offset) && out[size] == 0xa5);
        }
        unsigned char byte;
        assert(!data::read(entry, std::uint32_t(bytes.size()), &byte, 1) && !data::read(entry, 0, &byte, bytes.size() + 1) &&
               !data::read(entry, ~0u, &byte, 1) && data::read(entry, std::uint32_t(bytes.size()), nullptr, 0));
        if (!bytes.empty()) assert(!data::read(entry, 0, nullptr, 1));
        assert(data::alignmentOf(entry) == (row.blocks == data::none ? data::sectorBytes : data::blockBytes));
    }
}
void reading(const std::string& path) {
    const auto c = contents();
    unsigned char byte;
    assert(!data::ready() && !data::read(1, 0, &byte, 1) && data::find("images.dni") == data::none);
    assert(data::open((path + ".absent").c_str()) == data::Status::missing && !data::ready());
    c.file.save(path);
    assert(data::open(path.c_str()) == data::Status::ready && data::ready());
    assert(data::open("not opened twice") == data::Status::ready);
    assert(data::modelVersion() == 7 && !std::memcmp(data::discHeader().data(), "GZ2E01", 6));
    everyRead(c);
    assert(!data::read(std::uint32_t(data::entries().size()), 0, &byte, 1) && !data::read(data::none, 0, &byte, 1));

    // The card is asked for the sectors of the wanted blocks, or for the very bytes of a file stored as it is, and for each once.
    const auto whole = c.file.bytes();
    const auto header = DataFile::headerOf(whole);
    for (const auto& [entry, bytes] : c.entries) for (unsigned n = 0; n < 40 && !bytes.empty(); ++n) {
        const auto& row = data::entries()[entry];
        const std::uint32_t offset = below(unsigned(bytes.size())), size = 1 + below(unsigned(bytes.size() - offset));
        std::uint32_t asked = size;
        if (row.blocks != data::none) {
            auto from = row.offset, to = from;
            for (std::uint32_t b = 0; b * data::blockBytes < offset + size; ++b) {
                data::Block block;
                std::memcpy(&block, whole.data() + header.indexOffset + header.blocks.offset + std::size_t(row.blocks + b) * sizeof block, sizeof block);
                if (b * data::blockBytes <= offset) from = to;
                to += (block.stored() + 3) / 4 * 4;
            }
            asked = std::min((to + data::sectorBytes - 1) / data::sectorBytes * data::sectorBytes, header.fileBytes) - from / data::sectorBytes * data::sectorBytes;
        }
        Bytes out(size);
        data::ReadCost cost{};
        assert(data::read(entry, offset, out.data(), size, cost) && std::equal(out.begin(), out.end(), bytes.begin() + offset));
        assert(cost.bytes == asked && cost.requests <= asked / data::blockBytes + 1);
    }

    const auto bank = data::find("images.dni");
    assert(bank != data::none && data::find("looks.dnl") == data::none && data::find("") == data::none);
    Bytes got(c.bank.size());
    assert(data::entries()[bank].raw == got.size() && data::read(bank, 0, got.data(), got.size()) && got == c.bank);

    data::ModelParts parts;
    assert(data::models().size() == 3 && data::findModel(c.made, parts) && parts.cpuBytes == c.cpu.size() && parts.gpuBytes == c.gpu.size());
    Bytes cpu(c.cpu.size()), gpu(c.gpu.size());
    assert(data::readModel(parts, cpu.data(), gpu.data()) && cpu == c.cpu && gpu == c.gpu);
    data::ReadCost cost{0, 0, 5, 7};
    const auto &first = data::entries()[parts.entry], &second = data::entries()[parts.entry + 1];
    assert(data::readModel(parts, cpu.data(), gpu.data(), cost) && cost.requests == 6 && cost.bytes >= 7 + first.stored + second.stored &&
           cost.bytes < 7 + first.stored + second.stored + 2 * data::sectorBytes);
    assert(!data::readModel(parts, nullptr, gpu.data()) && !data::readModel(parts, cpu.data(), nullptr));
    auto wrong = parts;
    ++wrong.cpuBytes; assert(!data::readModel(wrong, cpu.data(), gpu.data()));
    wrong = parts; ++wrong.entry; assert(!data::readModel(wrong, cpu.data(), gpu.data()));
    wrong = parts; wrong.entry = 1; assert(!data::readModel(wrong, cpu.data(), gpu.data()));
    assert(data::findModel(c.result, parts) && parts.gpuBytes == 0 && data::readModel(parts, cpu.data(), nullptr) && !std::memcmp(cpu.data(), "cpu", 3));
    assert(!data::findModel(c.source, parts) && !data::findModel(Sha{}, parts));
    const auto& variant = data::variants()[0];
    assert(data::variants().size() == 1 && data::models()[variant.model].sha256 == c.made && data::models()[variant.result].sha256 == c.result && variant.stage == c.stage);
    assert(data::models()[0].sha256 == c.source && data::models()[0].entry == data::none && data::models()[0].bytes == 99);
    for (std::uint32_t n = 0; n < 3; ++n) {
        const auto& row = data::models()[n];
        const auto model = [&](std::uint32_t number, const Sha& sha, std::size_t bytes) { std::vector<std::byte> out(bytes); tag(out.data(), number, sha); return data::taggedModel(out); };
        assert(data::numberOf(row.sha256) == n && model(n, row.sha256, row.bytes) == n);
        // A tag of another file, of another model or of other bytes says nothing.
        assert(model(3, row.sha256, row.bytes) == data::none && model(n << 24, row.sha256, row.bytes) == (n ? data::none : 0));
        assert(model(n, data::models()[(n + 1) % 3].sha256, row.bytes) == data::none && model(n, row.sha256, row.bytes + 1) == data::none);
        std::vector<std::byte> plain(row.bytes);
        assert(data::taggedModel(plain) == data::none && data::taggedModel(std::span(plain).first(data::tagAt + data::tagBytes - 1)) == data::none);
    }
    assert(data::numberOf(Sha{}) == data::none && data::numberOf(Sha{0xff}) == data::none);
    assert(data::variantOf(variant.model, c.stage) == variant.result);
    assert(data::variantOf(variant.model, c.stage + 1) == data::none && data::variantOf(variant.result, c.stage) == data::none && data::variantOf(variant.model, data::none) == data::none);

    // Several readers at once: more of them than staging buffers.
    std::atomic<unsigned> done{};
    std::vector<std::thread> threads;
    for (unsigned t = 0; t < 6; ++t) threads.emplace_back([&, t] {
        std::mt19937 own(t);
        Bytes out;
        for (unsigned n = 0; n < 60; ++n) {
            const auto& [entry, bytes] = c.entries[own() % c.entries.size()];
            if (bytes.empty()) continue;
            const std::uint32_t offset = own() % bytes.size();
            out.assign(std::min<std::size_t>(bytes.size() - offset, 1 + own() % 400000), 0);
            assert(data::read(entry, offset, out.data(), out.size()) && std::equal(out.begin(), out.end(), bytes.begin() + offset));
            ++done;
        }
    });
    for (auto& t : threads) t.join();
    data::close();
    assert(!data::ready() && data::entries().empty() && data::find("images.dni") == data::none);
    std::printf("PASS data.twilight: %zu files, 3 models, 1 bank read whole and in parts, %u reads from 6 threads\n", c.entries.size(), done.load());
}
void damage(const std::string& path) {
    const auto c = contents();
    const auto whole = c.file.bytes();
    const auto header = DataFile::headerOf(whole);
    const auto expect = [&](const Bytes& bytes, data::Status status) {
        DataFile::write(path, bytes);
        assert(data::open(path.c_str()) == status && !data::ready());
    };
    for (const std::size_t size : {std::size_t{0}, std::size_t{100}, std::size_t{511}, std::size_t{512}, whole.size() / 2, whole.size() - 1}) {
        auto cut = whole; cut.resize(size); expect(cut, data::Status::malformed);
    }
    { auto more = whole; more.push_back(0); expect(more, data::Status::malformed); }
    const auto refused = [](const std::string& text) { return data::statusText(data::Status::unsupported) == text; };
    { auto other = whole; other[0] = 'X'; expect(other, data::Status::unsupported); }
    assert(refused("data.twilight is not a file of this game.\nMake it with the game's converter."));
    for (const int step : {-1, 1}) { // Which one is old is what the player has to know.
        const auto version = data::fileVersion + step;
        auto other = whole; other[8] = static_cast<unsigned char>(version); expect(other, data::Status::unsupported);
        assert(refused("data.twilight is version " + std::to_string(version) + ",\nthis game reads version " + std::to_string(data::fileVersion) + ".\n" +
                       (step < 0 ? "The file is older than the game:\nmake it again with the new converter." : "The game is older than the file:\ninstall the new version of the game.")));
    }
    for (const std::size_t at : {std::size_t{12}, std::size_t{20}, std::size_t{300}, std::size_t{510}, std::size_t{512}, std::size_t{512 + header.indexBytes - 1}}) {
        auto bad = whole; bad[at] ^= 0x40; expect(bad, data::Status::malformed);
    }
    // Tables with right sums that point outside the file or each other.
    const auto change = [&](std::size_t at, std::uint32_t value) {
        auto bad = whole; std::memcpy(bad.data() + at, &value, 4); DataFile::seal(bad); expect(bad, data::Status::malformed);
    };
    const auto index = std::size_t{data::sectorBytes};
    const auto entryAt = [&](std::uint32_t n) { return index + header.entries.offset + std::size_t(n) * sizeof(data::Entry); };
    const auto large = c.entries.back().first;
    const auto blockAt = [&](std::uint32_t n) { data::Entry e; std::memcpy(&e, whole.data() + entryAt(large), sizeof e); return index + header.blocks.offset + std::size_t(e.blocks + n) * sizeof(data::Block); };
    change(entryAt(large), 0xfffffff0);          // offset
    change(entryAt(large) + 4, 0x7fffffff);      // raw bytes: more blocks than there are
    change(entryAt(large) + 8, 12);              // stored bytes: not the blocks' sum
    change(entryAt(large) + 12, header.blocks.count); // first block
    change(blockAt(1), 0); change(blockAt(1), data::blockBytes + 1);
    change(index + header.models.offset + sizeof(data::Model) + 36, 0x00ffffff);
    change(index + header.variants.offset + 8, 3);
    change(index + header.names.offset + 24, header.entries.count);
    change(index + header.names.offset + 20, 0x41414141); // a name without its end
    // A damaged block is refused, and only it; what is said names it. Another
    // copy of the file under the same handle makes it good.
    auto& card = data::testCard;
    const auto says = [](const std::string& text) { return data::statusText(data::Status::malformed) == text; };
    const auto last = static_cast<std::uint32_t>((c.entries.back().second.size() - 1) / data::blockBytes);
    for (const std::uint32_t n : {0u, 3u, last}) {
        const auto right = (n ? 0 : 1) * data::blockBytes; // two blocks without the damaged one
        auto bad = whole;
        data::Entry e; std::memcpy(&e, whole.data() + entryAt(large), sizeof e);
        std::size_t at = e.offset;
        data::Block row;
        for (std::uint32_t b = 0; std::memcpy(&row, whole.data() + blockAt(b), sizeof row), b < n; ++b) at += (row.stored() + 3) / 4 * 4;
        bad[at + 5] ^= 1;
        DataFile::write(path, bad);
        card.seconds = card.seconds + 10;
        const auto lines = card.damaged.load(), failed = card.lines.load();
        assert(data::open(path.c_str()) == data::Status::ready && data::damagedBlock() == data::none && says("data.twilight is damaged or incomplete"));
        Bytes out(c.entries.back().second.size());
        assert(!data::read(large, 0, out.data(), out.size()) && data::damagedBlock() == e.blocks + n);
        assert(card.damaged == lines + 1 && card.damagedAt == at && card.damagedBytes == row.stored());
        assert(says("data.twilight is damaged (block " + std::to_string(e.blocks + n) + ").\nCopy it to the SD card again."));
        assert(!data::read(large, n * data::blockBytes + 7, out.data(), 100));
        assert(data::read(large, right, out.data(), 2 * data::blockBytes));
        assert(data::damagedBlock() == e.blocks + n && card.damaged == lines + 1 && card.lines == failed && !data::away());
        // It explains a failed read of its own entry, unless the card is out.
        for (std::uint32_t other = 0; other <= header.entries.count; ++other)
            assert(data::damagedBlock(other) == (other == large ? e.blocks + n : data::none));
        card.take();
        assert(!data::read(large, 0, out.data(), out.size()) && data::away() && data::damagedBlock(large) == data::none);
        card.out = false;
        assert(data::read(large, right, out.data(), 2 * data::blockBytes) && data::damagedBlock(large) == e.blocks + n);
        DataFile::write(path, whole);
        assert(data::read(large, 0, out.data(), out.size()) && out == c.entries.back().second && data::damagedBlock() == data::none);
        // Wrong once is not damage.
        card.spoil = 1;
        std::ranges::fill(out, 0);
        assert(data::read(large, 0, out.data(), out.size()) && out == c.entries.back().second && !card.spoil);
        assert(data::damagedBlock() == data::none && card.damaged == lines + 1);
        // The next file starts without it.
        DataFile::write(path, bad);
        assert(!data::read(large, 0, out.data(), out.size()) && data::damagedBlock() != data::none);
        data::close();
        assert(data::damagedBlock() == data::none);
    }
    // The card stops answering while the file is open, and answers again.
    DataFile::write(path, whole);
    assert(data::open(path.c_str()) == data::Status::ready);
    { auto* f = std::fopen(path.c_str(), "r+b"); assert(f && !std::fclose(f)); }
    DataFile::write(path, {});
    Bytes out(c.entries.back().second.size());
    assert(!data::read(large, 0, out.data(), out.size()));
    DataFile::write(path, whole);
    assert(data::read(large, 0, out.data(), out.size()) && out == c.entries.back().second);
    data::close();
    std::puts("PASS data.twilight refused: cut, other version, changed header, index, tables and blocks, each with its number; read again after a card error");
}
// A file under this name that is not the one there was.
void replace(const std::string& path, const Bytes& file) {
    DataFile::write(path + ".other", file);
    assert(!std::rename((path + ".other").c_str(), path.c_str()));
}
// What the start's page says of a bank that did not load.
void causes(const std::string& path) {
    auto& card = data::testCard;
    DataFile file;
    const auto bytes = compressible(3 * data::blockBytes);
    const auto row = file.file("three", bytes);
    auto whole = file.bytes();
    replace(path, whole);
    assert(data::open(path.c_str()) == data::Status::ready && data::failure() == data::Status::ready);
    Bytes out(bytes.size());
    const auto read = [&](std::uint32_t offset, std::size_t size) { return data::read(row, offset, out.data(), size) && std::equal(out.data(), out.data() + size, bytes.begin() + offset); };
    card.out = true;
    assert(!read(0, 10) && data::failure() == data::Status::ioError);
    card.out = false;
    assert(read(0, 10) && data::failure() == data::Status::ready);
    // Part of a block needs memory for the whole; whole blocks go where they belong.
    card.seconds = card.seconds + 10;
    const auto failed = card.lines.load(), rooms = card.noRoom.load();
    card.full = true;
    assert(!read(0, 10) && !read(5, bytes.size() - 5) && data::failure() == data::Status::noMemory && !data::away());
    assert(card.noRoom == rooms + 1 && card.lines == failed && !read(1, 3)); // Said once, and not as an error of the card.
    assert(read(0, bytes.size()) && data::failure() == data::Status::ready);
    card.full = false;
    // A request that is wrong says nothing of the file.
    assert(!data::read(row, 0, out.data(), out.size() + 1) && data::failure() == data::Status::ready);
    data::Entry entry;
    const auto header = DataFile::headerOf(whole);
    std::memcpy(&entry, whole.data() + header.indexOffset + header.entries.offset + row * sizeof entry, sizeof entry);
    whole[entry.offset + 5] ^= 1;
    DataFile::write(path, whole);
    assert(!read(0, 10) && data::failure() == data::Status::malformed && data::damagedBlock() == entry.blocks);
    assert(read(data::blockBytes, 10) && data::failure() == data::Status::ready && data::damagedBlock() == entry.blocks);
    data::close();
    std::puts("PASS data.twilight's failures by their cause: the card, a damaged block, no memory for one");
}
// Music and film are read as they come, damaged or not, but by their sums for ten
// seconds after an error of the card.
void asItIs(const std::string& path) {
    auto& card = data::testCard;
    constexpr auto piece = data::blockBytes;
    const auto song = noise(3 * piece + 4321), jingle = noise(1541), film = noise(piece + 3);
    DataFile file;
    const auto shortOne = file.file("jingle.ast", jingle, true), archive = file.file("one.arc", compressible(piece + 9000));
    file.file("silence.ast", {}, true);
    const auto music = file.file("song.ast", song, true), last = file.file("film.thp", film, true);
    const auto whole = file.bytes();
    const auto header = DataFile::headerOf(whole);
    replace(path, whole);
    assert(data::open(path.c_str()) == data::Status::ready);
    const auto row = data::entries()[music], end = data::entries()[last];
    assert(end.offset + end.raw == header.fileBytes && header.fileBytes % 4); // as the maker leaves it: no word behind the last one
    assert(data::sums().size() == 1 + 4 + 2 && data::sums()[0] == data::sumOf(jingle.data(), jingle.size()));
    for (unsigned n = 0; n < 4; ++n) assert(data::sums()[1 + n] == data::sumOf(song.data() + n * piece, std::min<std::size_t>(piece, song.size() - n * piece)));

    const auto wrong = 2 * piece + 77, block = header.blocks.count + 1 + 2; // the jingle's piece and two of the song before it
    auto bad = whole;
    bad[row.offset + wrong] ^= 1;
    DataFile::write(path, bad);
    Bytes out(song.size());
    const auto read = [&](std::uint32_t offset, std::size_t size) { std::ranges::fill(out, 0); return data::read(music, offset, out.data(), size); };
    const auto right = [&](std::uint32_t offset, std::size_t size) { return read(offset, size) && std::equal(out.data(), out.data() + size, song.begin() + offset); };
    const auto fail = [&] { card.out = true; assert(!read(0, 1)); card.out = false; };
    const auto refused = [&](std::uint32_t offset, std::size_t size) {
        return !read(offset, size) && data::failure() == data::Status::malformed && data::damagedBlock() == block && data::damagedBlock(music) == block && !data::away() &&
               card.damagedAt == row.offset + 2 * piece && card.damagedBytes == piece;
    };
    assert(read(0, song.size()) && !right(0, song.size()) && data::damagedBlock() == data::none);
    out[wrong] ^= 1;
    assert(out == song);
    card.seconds = card.seconds + 100;
    const auto began = card.seconds.load();
    fail();
    assert(refused(0, song.size()) && refused(2 * piece, piece) && refused(3 * piece - 9, 10));
    for (std::uint32_t other = 0; other < data::entries().size(); ++other) assert(data::damagedBlock(other) == (other == music ? block : data::none));
    assert(right(0, 2 * piece) && right(100, 10) && right(2 * piece - 7, 7) && right(3 * piece, 4321) && right(song.size() - 1, 1));
    data::ReadCost cost{};
    assert(data::read(music, 5, out.data(), 10, cost) && cost.requests == 1 && cost.bytes == piece); // the whole piece, once
    Bytes all(film.size()), little(jingle.size());
    assert(data::read(last, 0, all.data(), all.size()) && all == film && data::read(last, piece + 1, all.data(), 2) && all[0] == film[piece + 1] && all[1] == film[piece + 2]);
    assert(data::read(shortOne, 0, little.data(), little.size()) && little == jingle && data::read(archive, 0, all.data(), all.size()));
    // No longer, also when the reader keeps asking: the game goes on with the song as it is.
    card.seconds = began + 9; assert(refused(wrong, 1));
    card.seconds = began + 10; assert(read(wrong, 1) && !right(wrong, 1) && data::failure() == data::Status::ready);
    // With a good copy, or when the card was wrong once, it is right at once.
    fail();
    assert(refused(0, song.size()));
    DataFile::write(path, whole);
    assert(right(0, song.size()) && data::damagedBlock() == data::none && data::failure() == data::Status::ready);
    const auto lines = card.damaged.load();
    card.spoil = 1;
    assert(right(0, song.size()) && !card.spoil && data::damagedBlock() == data::none && card.damaged == lines);
    // The card fails within a read: what came before it is not trusted either.
    card.seconds = card.seconds + 10;
    static std::atomic<unsigned> asked;
    asked = 0;
    card.spoil = 1;
    card.asked = [] { if (const auto n = ++asked; n == 2) data::testCard.take(); else if (n == 3) data::testCard.out = false; };
    assert(right(0, song.size()) && asked > 4 && !card.spoil && !data::away());
    card.asked = nullptr;
    data::close();
    // One sum for each piece, no more and no fewer, and all of them in the index.
    for (const auto& change : {std::pair{std::size_t{124}, header.sums.count - 1}, {std::size_t{124}, header.sums.count + 1}, {std::size_t{120}, header.sums.offset + 2}, {std::size_t{120}, header.indexBytes}}) {
        auto other = whole;
        std::memcpy(other.data() + change.first, &change.second, 4);
        DataFile::seal(other);
        DataFile::write(path, other);
        assert(data::open(path.c_str()) == data::Status::malformed);
    }
    std::puts("PASS data.twilight's music and film: as they come, and by their sums for ten seconds after an error of the card");
}
// The card comes back with another data.twilight. Its index was never read:
// nothing of it may pass for the first one.
void otherFile(const std::string& path) {
    auto& card = data::testCard;
    const auto song = noise(200000), block = noise(1000), arc = compressible(150000);
    DataFile first, sameLength, longer;
    const auto archive = first.file("one.arc", arc), music = first.file("song.ast", song, true);
    first.file("noise", block);
    sameLength.file("one.arc", arc); sameLength.file("song.ast", noise(song.size()), true); sameLength.file("noise", noise(block.size()));
    longer.file("one.arc", compressible(170000)); longer.file("song.ast", noise(song.size()), true); longer.file("noise", block); longer.file("more", bytesOf("more"));
    assert(first.bytes().size() == sameLength.bytes().size() && first.bytes().size() < longer.bytes().size());
    replace(path, first.bytes());
    assert(data::open(path.c_str()) == data::Status::ready);
    Bytes out(song.size()), one(arc.size());
    const auto right = [&] {
        std::ranges::fill(out, 0); std::ranges::fill(one, 0);
        return data::read(music, 0, out.data(), out.size()) && out == song && data::read(archive, 0, one.data(), one.size()) && one == arc;
    };
    assert(right());
    auto cut = first.bytes(); cut.resize(cut.size() - 1); // copied in part: the header is right
    for (const auto& other : {sameLength.bytes(), longer.bytes(), cut}) {
        card.seconds = card.seconds + 10;
        const auto lines = card.others.load();
        card.take(); replace(path, other); card.out = false;
        for (unsigned n = 0; n < 2; ++n) {
            assert(!data::read(music, 0, out.data(), out.size()) && !data::read(archive, 0, one.data(), one.size()));
            assert(data::away() && data::damagedBlock() == data::none && card.others == lines + 1 && card.held == 1);
        }
        card.take(); replace(path, first.bytes()); card.out = false;
        assert(right() && !data::away());
    }
    data::close();
    // Until the index is there, the file that is found is the file.
    replace(path, longer.bytes());
    card.asked = [] { data::testCard.asked = nullptr; data::testCard.take(); data::testCard.out = false; };
    assert(data::open(path.c_str()) == data::Status::ready && data::entries().size() == 5 && !data::away());
    data::close();
    assert(!card.held);
    std::puts("PASS data.twilight replaced by another one, of the same length, longer or cut: not read, and the first one is when it is back");
}
// The card is taken out under three readers, for as long as it likes, and put
// back: what was open stays dead, and every reader goes on with the file.
void cardOut(const std::string& path) {
    const auto c = contents();
    auto& card = data::testCard;
    card.seconds = card.seconds + 100; // The errors above had their line.
    const auto began = card.seconds.load();
    c.file.save(path);
    assert(data::open(path.c_str()) == data::Status::ready && !data::away());
    const auto lines = card.lines.load(), requests = card.requests.load(), files = unsigned(card.files);
    std::atomic<unsigned> good{}, bad{};
    std::atomic<bool> stop{};
    std::vector<std::thread> readers;
    for (unsigned t = 0; t < 3; ++t) readers.emplace_back([&, t] {
        std::mt19937 own(t);
        while (!stop) {
            const auto& [entry, bytes] = c.entries[own() % c.entries.size()];
            Bytes out(bytes.size());
            if (!data::read(entry, 0, out.data(), out.size())) { ++bad; std::this_thread::yield(); continue; }
            assert(out == bytes);
            ++good;
        }
    });
    const auto until = [](std::atomic<unsigned>& count, unsigned more) { for (const unsigned from = count; count < from + more;) std::this_thread::yield(); };
    for (unsigned round = 0; round < 20; ++round) {
        until(good, 5);
        card.take();
        until(bad, 6);
        assert(data::away());
        card.out = false;
        until(good, 5);
        assert(!data::away());
    }
    const auto opened = unsigned(card.files) - files;
    // Now and then it comes back with another file first.
    DataFile other;
    for (const auto& [entry, bytes] : c.entries) other.file(std::to_string(entry).c_str(), noise(bytes.size()), true);
    const auto others = card.others.load();
    for (unsigned round = 0; round < 10; ++round) {
        until(good, 5);
        card.take(); replace(path, other.bytes()); card.out = false;
        until(bad, 6);
        assert(data::away());
        card.take(); replace(path, c.file.bytes()); card.out = false;
        until(good, 5);
    }
    stop = true;
    for (auto& t : readers) t.join();
    // Each time one reader opened it for all three, or two one after the other.
    assert(opened >= 20 && opened <= 40 && card.others == others + 1);
    // One line for all of it, and the next one ten seconds later, for all since.
    const auto entry = c.entries.back().first;
    unsigned char byte;
    assert(card.lines == lines + 1);
    card.take();
    card.seconds = began + 9;
    assert(!data::read(entry, 0, &byte, 1) && card.lines == lines + 1);
    const auto before = card.requests.load();
    card.seconds = began + 10;
    assert(!data::read(entry, 0, &byte, 1) && card.lines == lines + 2 && card.requests > before + 6 && before > requests);
    card.out = false;
    assert(data::read(entry, 0, &byte, 1) && !data::away());
    // A passing error: nothing opens for a while, and then the same handle answers.
    const auto same = card.files.load();
    card.out = true;
    assert(!data::read(entry, 0, &byte, 1) && data::away());
    card.out = false;
    assert(data::read(entry, 0, &byte, 1) && !data::away() && card.files == same);
    data::close();
    std::printf("PASS data.twilight with the card taken out 20 times under 3 readers: %u reads right, %u refused, 1 line in the log\n", good.load(), bad.load());
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    const auto path = std::string(argv[1]) + "/data-file-test.twilight";
    decoder();
    reading(path);
    damage(path);
    causes(path);
    asItIs(path);
    otherFile(path);
    cardOut(path);
    std::remove(path.c_str());
}
