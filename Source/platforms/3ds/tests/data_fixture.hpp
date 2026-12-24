#pragma once
// Small data.twilight files for the host tests (runtime/data_file.hpp): a disc
// tree, ready models and banks, stored as Tools/3ds/data_twilight.cpp does but
// with a plain LZ4 encoder, so that a test needs no library.
#include "../runtime/data_file.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace fixture {
namespace data = dusk::native::data;
using Bytes = std::vector<unsigned char>;
using Sha = std::array<std::uint8_t, 32>;

inline Bytes bytesOf(const char* text) { return Bytes(text, text + std::strlen(text)); }
inline void putBe32(unsigned char* p, std::uint32_t v) { for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<unsigned char>(v >> (24 - 8 * i)); }
// A model's number in its header (data::taggedModel), as Tools/3ds/data_twilight.cpp writes it.
inline void tag(void* model, std::uint32_t number, const Sha& sha) {
    auto* const at = static_cast<unsigned char*>(model) + data::tagAt;
    std::memcpy(at, "DLID", 4); putBe32(at + 4, number); std::memcpy(at + 8, sha.data(), 4);
}

// One LZ4 block, greedily: valid, with literals, matches and overlaps.
inline Bytes lz4(const unsigned char* in, std::size_t size) {
    Bytes out;
    const auto length = [&](std::size_t rest) { for (; rest >= 255; rest -= 255) out.push_back(255); out.push_back(static_cast<unsigned char>(rest)); };
    const auto sequence = [&](std::size_t from, std::size_t literals, std::size_t distance, std::size_t match) {
        const auto high = std::min<std::size_t>(literals, 15), low = match ? std::min<std::size_t>(match - 4, 15) : 0;
        out.push_back(static_cast<unsigned char>(high << 4 | low));
        if (high == 15) length(literals - 15);
        out.insert(out.end(), in + from, in + from + literals);
        if (!match) return;
        out.push_back(static_cast<unsigned char>(distance)); out.push_back(static_cast<unsigned char>(distance >> 8));
        if (low == 15) length(match - 19);
    };
    std::vector<std::size_t> seen(4096, SIZE_MAX);
    std::size_t from = 0, at = 0;
    while (size >= 13 && at + 12 <= size) { // the last match starts 12 bytes before the end or earlier
        std::uint32_t word;
        std::memcpy(&word, in + at, 4);
        auto& slot = seen[(word * 2654435761u) >> 20];
        const auto before = slot;
        slot = at;
        if (before == SIZE_MAX || at - before > 65535 || std::memcmp(in + before, in + at, 4)) { ++at; continue; }
        std::size_t match = 4;
        while (at + match < size - 5 && in[before + match] == in[at + match]) ++match; // the last 5 bytes are literals
        sequence(from, at - from, at - before, match);
        from = at += match;
    }
    sequence(from, size - from, 0, 0);
    return out;
}

class DataFile {
    struct Row { std::string name; bool directory; std::uint32_t parent, end; Bytes contents; bool plain; };
    struct Ready { Sha sha; std::uint32_t bytes; Bytes cpu, gpu; bool made; };
    struct Variant { Sha model; std::uint32_t stage; Sha result; };
    std::vector<Row> rows{{"", true, 0, 1, {}, false}};
    std::uint32_t open = 0;
    std::vector<Ready> ready;
    std::vector<Variant> variants;
    std::vector<std::pair<std::string, Bytes>> banks;
public:
    std::uint32_t modelVersion = 7;
    std::string gameId = "GZ2E01";

    std::uint32_t folder(const std::string& name, const std::function<void()>& fill = [] {}) {
        const auto index = static_cast<std::uint32_t>(rows.size()), parent = open;
        rows.push_back({name, true, parent, 0, {}, false});
        open = index;
        fill();
        rows[index].end = static_cast<std::uint32_t>(rows.size());
        open = parent;
        return index;
    }
    // plain: stored as it is, like the disc's sound and film.
    std::uint32_t file(const std::string& name, Bytes contents, bool plain = false) {
        rows.push_back({name, false, 0, 0, std::move(contents), plain});
        return static_cast<std::uint32_t>(rows.size() - 1);
    }
    void model(const Sha& sha, std::uint32_t bytes, Bytes cpu, Bytes gpu) { ready.push_back({sha, bytes, std::move(cpu), std::move(gpu), true}); }
    void sourceOnly(const Sha& sha, std::uint32_t bytes) { ready.push_back({sha, bytes, {}, {}, false}); }
    void variant(const Sha& model, std::uint32_t stage, const Sha& result) { variants.push_back({model, stage, result}); }
    void bank(const std::string& name, Bytes contents) { banks.emplace_back(name, std::move(contents)); }

    // After a change of a whole file's header or index: its sums again.
    static void seal(Bytes& whole) {
        auto header = headerOf(whole);
        header.indexSum = data::sumOf(whole.data() + header.indexOffset, header.indexBytes);
        header.sum = data::sumOf(&header, sizeof header - 4);
        std::memcpy(whole.data(), &header, sizeof header);
    }
    static data::Header headerOf(const Bytes& whole) { data::Header header; std::memcpy(&header, whole.data(), sizeof header); return header; }

    Bytes bytes() const {
        std::vector<data::Entry> entries;
        std::vector<data::Block> blocks;
        std::vector<std::uint32_t> sums;
        Bytes body;
        const auto store = [&](const Bytes& contents, bool plain) {
            data::Entry entry{0, static_cast<std::uint32_t>(contents.size()), 0, data::none};
            if (plain) {
                while (body.size() % data::sectorBytes) body.push_back(0);
                entry.offset = static_cast<std::uint32_t>(body.size());
                entry.stored = entry.raw;
                body.insert(body.end(), contents.begin(), contents.end()); // the file may end here, off a word
                for (std::size_t at = 0; at < contents.size(); at += data::blockBytes)
                    sums.push_back(data::sumOf(contents.data() + at, std::min<std::size_t>(data::blockBytes, contents.size() - at)));
            } else {
                while (body.size() % 4) body.push_back(0);
                entry.offset = static_cast<std::uint32_t>(body.size());
                entry.blocks = static_cast<std::uint32_t>(blocks.size());
                for (std::size_t at = 0; at < contents.size(); at += data::blockBytes) {
                    const auto size = std::min<std::size_t>(data::blockBytes, contents.size() - at);
                    auto packed = lz4(contents.data() + at, size);
                    const bool keep = packed.size() >= size;
                    if (keep) packed.assign(contents.begin() + std::ptrdiff_t(at), contents.begin() + std::ptrdiff_t(at + size));
                    blocks.push_back({static_cast<std::uint32_t>(packed.size()) | (keep ? data::Block::kept : 0), data::sumOf(packed.data(), packed.size())});
                    body.insert(body.end(), packed.begin(), packed.end());
                    while (body.size() % 4) body.push_back(0);
                }
                entry.stored = static_cast<std::uint32_t>(body.size()) - entry.offset;
            }
            entries.push_back(entry);
            return static_cast<std::uint32_t>(entries.size() - 1);
        };
        Bytes table(rows.size() * 12), names{0};
        for (std::uint32_t i = 0; i < rows.size(); ++i) {
            const auto& row = rows[i];
            if (row.directory) entries.push_back({0, 0, 0, data::none});
            else store(row.contents, row.plain);
            auto* out = table.data() + std::size_t(i) * 12;
            putBe32(out, (row.directory ? 1u << 24 : 0) | static_cast<std::uint32_t>(i ? names.size() : 0));
            putBe32(out + 4, row.directory ? row.parent : i);
            putBe32(out + 8, !i ? static_cast<std::uint32_t>(rows.size()) : row.directory ? row.end : static_cast<std::uint32_t>(row.contents.size()));
            if (i) { names.insert(names.end(), row.name.begin(), row.name.end()); names.push_back(0); }
        }
        table.insert(table.end(), names.begin(), names.end());
        std::vector<data::Model> models;
        for (const auto& m : ready) {
            data::Model model{m.sha, m.bytes, data::none};
            if (m.made) { model.entry = store(m.cpu, false); store(m.gpu, false); }
            models.push_back(model);
        }
        std::sort(models.begin(), models.end(), [](const auto& a, const auto& b) { return a.sha256 < b.sha256; });
        const auto number = [&](const Sha& sha) {
            const auto at = std::find_if(models.begin(), models.end(), [&](const auto& m) { return m.sha256 == sha; });
            assert(at != models.end());
            return static_cast<std::uint32_t>(at - models.begin());
        };
        std::vector<data::Variant> changes;
        for (const auto& v : variants) changes.push_back({number(v.model), v.stage, number(v.result)});
        std::sort(changes.begin(), changes.end(), [](const auto& a, const auto& b) { return a.model != b.model ? a.model < b.model : a.stage < b.stage; });
        std::vector<data::Name> named;
        for (const auto& [name, contents] : banks) {
            data::Name row{};
            assert(name.size() < row.text.size());
            std::copy(name.begin(), name.end(), row.text.begin());
            row.entry = store(contents, false);
            named.push_back(row);
        }
        data::Header header{};
        Bytes index;
        const auto append = [&](data::Header::Table& at, const auto& values) {
            while (index.size() % 4) index.push_back(0);
            at = {static_cast<std::uint32_t>(index.size()), static_cast<std::uint32_t>(values.size())};
            const auto* first = reinterpret_cast<const unsigned char*>(values.data());
            index.insert(index.end(), first, first + values.size() * sizeof values[0]);
        };
        const auto bodyAt = (data::sectorBytes + entries.size() * sizeof(data::Entry) + blocks.size() * sizeof(data::Block) + table.size() + 4 +
                             models.size() * sizeof(data::Model) + changes.size() * sizeof(data::Variant) + named.size() * sizeof(data::Name) +
                             sums.size() * 4 + data::sectorBytes) /
                            data::sectorBytes * data::sectorBytes;
        for (std::size_t i = 0; i < entries.size(); ++i) if (i >= rows.size() || !rows[i].directory) entries[i].offset += static_cast<std::uint32_t>(bodyAt);
        append(header.entries, entries); append(header.blocks, blocks); append(header.disc, table);
        append(header.models, models); append(header.variants, changes); append(header.names, named); append(header.sums, sums);
        header.magic = data::magic; header.version = data::fileVersion; header.modelVersion = modelVersion;
        header.fileBytes = static_cast<std::uint32_t>(bodyAt + body.size()); header.indexOffset = data::sectorBytes;
        header.indexBytes = static_cast<std::uint32_t>(index.size()); header.blockSize = data::blockBytes;
        std::copy(gameId.begin(), gameId.end(), header.discHeader.begin());
        Bytes whole(bodyAt, 0);
        std::memcpy(whole.data(), &header, sizeof header);
        std::copy(index.begin(), index.end(), whole.begin() + data::sectorBytes);
        whole.insert(whole.end(), body.begin(), body.end());
        seal(whole);
        return whole;
    }
    void save(const std::string& path) const { write(path, bytes()); }
    static void write(const std::string& path, const Bytes& bytes) {
        auto* out = std::fopen(path.c_str(), "wb");
        assert(out);
        const bool ok = std::fwrite(bytes.data(), 1, bytes.size(), out) == bytes.size();
        assert(!std::fclose(out) && ok);
    }
};
}
