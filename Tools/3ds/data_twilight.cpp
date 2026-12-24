// Makes data.twilight (runtime/data_file.hpp, DATA_FILE_FORMAT.md) from the
// player's own disc image and the models and banks converted from it.
// Tools/3ds/data_twilight.py builds this program and writes its plan:
//
//   iso PATH                      the GameCube disc image
//   model-version N               the layout of the ready models
//   model SHA256 BYTES CPU GPU    a ready model: its two parts ("-": none)
//   variant SHA256 STAGE SHA256   model, stage folder, the model it becomes
//   bank NAME PATH                a named file
//   keep-texels                   leave the pictures inside models as they are
//
// The disc files are the disc's own, archives expanded, but for each model's
// tag and the pictures of a ready one, which are zeros (survey).
//
// data_twilight build PLAN OUT THREADS    writes OUT, the same for any THREADS
// data_twilight check PLAN FILE THREADS   reads all of FILE with the game's own
//                                 reader and compares it with the disc and the parts
#include "../../Source/platforms/3ds/native/cooked_model.hpp"
#include "../../Source/platforms/3ds/native/face_source.hpp"
#include "../../Source/platforms/3ds/runtime/data_file.hpp"
#include "../../Source/platforms/3ds/runtime/resource_archive.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <lz4hc.h>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
using namespace dusk::native;
using Bytes = std::vector<unsigned char>;
using Sha = std::array<std::uint8_t, 32>;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

[[noreturn]] void stop(const std::string& why) { throw std::runtime_error(why); }
u32 be32(const unsigned char* p) { return u32(p[0]) << 24 | u32(p[1]) << 16 | u32(p[2]) << 8 | p[3]; }
void putBe32(unsigned char* p, u32 v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
std::string hex(const Sha& sha) {
    std::string text;
    for (auto b : sha) { text += "0123456789abcdef"[b >> 4]; text += "0123456789abcdef"[b & 15]; }
    return text;
}
Sha shaOf(const std::string& text) {
    if (text.size() != 64) stop("not a SHA-256: " + text);
    Sha sha;
    for (unsigned i = 0; i < 32; ++i) sha[i] = std::uint8_t(std::stoul(text.substr(i * 2, 2), nullptr, 16));
    return sha;
}
Bytes contents(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) stop("cannot open " + path);
    Bytes bytes(std::size_t(in.tellg()));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()))) stop("cannot read " + path);
    return bytes;
}
unsigned threadLimit = 1;
void parallel(std::size_t count, const std::function<void(std::size_t)>& work) {
    std::atomic<std::size_t> next{};
    std::vector<std::thread> threads;
    std::mutex lock;
    std::string failure;
    const auto run = [&] {
        for (std::size_t i; (i = next.fetch_add(1)) < count;) {
            try { work(i); } catch (const std::exception& error) {
                std::lock_guard hold(lock);
                if (failure.empty()) failure = error.what();
                next = count;
            }
        }
    };
    for (unsigned i = 0; i < threadLimit; ++i) threads.emplace_back(run);
    for (auto& t : threads) t.join();
    if (!failure.empty()) stop(failure);
}

// ---- The plan -------------------------------------------------------------
struct Ready { u32 bytes{}; std::string cpu, gpu; };
struct Plan {
    std::string iso;
    u32 modelVersion{};
    std::map<Sha, Ready> models;
    struct Variant { Sha model; std::string stage; Sha result; };
    std::vector<Variant> variants;
    std::vector<std::pair<std::string, std::string>> banks;
    bool keepTexels{};
};
Plan planFrom(const std::string& path) {
    std::ifstream in(path);
    if (!in) stop("cannot open " + path);
    Plan plan;
    for (std::string line; std::getline(in, line);) {
        std::vector<std::string> cells;
        std::stringstream row(line);
        for (std::string cell; std::getline(row, cell, '\t');) cells.push_back(cell);
        if (cells.empty()) continue;
        const auto& kind = cells[0];
        const auto want = [&](std::size_t n) { if (cells.size() != n) stop("plan line: " + line); };
        if (kind == "iso") { want(2); plan.iso = cells[1]; }
        else if (kind == "model-version") { want(2); plan.modelVersion = u32(std::stoul(cells[1])); }
        else if (kind == "model") {
            want(5);
            if (!plan.models.emplace(shaOf(cells[1]), Ready{u32(std::stoul(cells[2])), cells[3] == "-" ? "" : cells[3], cells[4] == "-" ? "" : cells[4]}).second)
                stop("model twice: " + cells[1]);
        } else if (kind == "variant") { want(4); plan.variants.push_back({shaOf(cells[1]), cells[2], shaOf(cells[3])}); }
        else if (kind == "bank") { want(3); plan.banks.emplace_back(cells[1], cells[2]); }
        else if (kind == "keep-texels") { want(1); plan.keepTexels = true; }
        else stop("plan line: " + line);
    }
    if (plan.iso.empty()) stop("the plan names no disc image");
    return plan;
}
// The game takes the models of one layout, its own, and the file says which one
// for all of them: none of another may come along.
void requireOneVersion(const Plan& plan) {
    namespace cooked = dusk::pica::cooked;
    const auto other = [](const std::string& what, u32 version) {
        stop(what + " of version " + std::to_string(version) + ", but this converter and its game have version " + std::to_string(cooked::version) +
             ". One file holds one version: make every ready model again (Tools/3ds/cook_models.py)");
    };
    if (plan.modelVersion != cooked::version) other("the plan is for ready models", plan.modelVersion);
    for (const auto& [sha, model] : plan.models) if (!model.cpu.empty()) {
        std::ifstream cpu(model.cpu, std::ios::binary | std::ios::ate), gpu(model.gpu, std::ios::binary | std::ios::ate);
        const auto cpuBytes = u64(cpu.tellg()), gpuBytes = u64(gpu.tellg());
        cooked::Header head;
        if (!cpu || !gpu || !cpu.seekg(0).read(reinterpret_cast<char*>(&head), sizeof head) || head.magic != cooked::magic) stop("not a ready model: " + model.cpu);
        if (head.version != cooked::version) other("ready model " + hex(sha) + " is", head.version);
        if (head.source.sha256 != sha || head.source.bytes != model.bytes || head.cpuBytes != cpuBytes || head.gpuBytes != gpuBytes) stop("ready model " + hex(sha) + " is another one, or cut short");
    }
}

// ---- The disc -------------------------------------------------------------
struct DiscFile { u32 row{}; std::string path; u32 offset{}, bytes{}; };
struct DiscImage {
    std::string path;
    std::array<unsigned char, 32> header{};
    Bytes table;
    std::vector<DiscFile> files;
    u32 rows{};
    Bytes read(u64 offset, u64 bytes) const {
        std::ifstream in(path, std::ios::binary);
        Bytes out(bytes);
        in.seekg(std::streamoff(offset));
        if (!in.read(reinterpret_cast<char*>(out.data()), std::streamsize(bytes))) stop("the disc image ends early");
        return out;
    }
    explicit DiscImage(const std::string& file) : path(file) {
        const auto boot = read(0, 0x440);
        if (std::memcmp(boot.data(), "GZ2E01", 6) && std::memcmp(boot.data(), "GZ2P01", 6)) stop("not the GameCube disc of the game (USA or Europe)");
        if (boot[6] || boot[7] || be32(boot.data() + 0x1c) != 0xc2339f3d) stop("not revision 0 of the disc");
        std::copy_n(boot.begin(), 32, header.begin());
        table = read(be32(boot.data() + 0x424), be32(boot.data() + 0x428));
        rows = be32(table.data() + 8);
        if (u64(rows) * 12 > table.size()) stop("damaged file table");
        std::vector<std::pair<u32, std::string>> open{{rows, ""}};
        for (u32 i = 1; i < rows; ++i) {
            while (i == open.back().first) open.pop_back();
            const auto* row = table.data() + i * 12;
            const std::string name = reinterpret_cast<const char*>(table.data() + rows * 12 + (be32(row) & 0xffffff));
            if (row[0]) open.emplace_back(be32(row + 8), open.back().second + "/" + name);
            else files.push_back({i, open.back().second + "/" + name, be32(row + 4), be32(row + 8)});
        }
    }
};
bool ends(const std::string& text, const char* tail) {
    const std::string end = tail;
    return text.size() >= end.size() && !text.compare(text.size() - end.size(), end.size(), end);
}
// Sound and film are compressed already and are read as they play.
bool streamed(const std::string& path) { return ends(path, ".ast") || ends(path, ".aw") || ends(path, ".thp"); }
// Symbol maps, which only the original's crash screen opened.
bool unused(const std::string& path) { return ends(path, ".map"); }

Bytes expanded(Bytes bytes, const std::string& path) {
    if (bytes.size() < 16 || std::memcmp(bytes.data(), "Yaz0", 4)) return bytes;
    u32 size = 0;
    constexpr std::size_t limit = 64u << 20;
    if (yaz0ExpandedSize(bytes.data(), bytes.size(), limit, size) != ResourceStatus::ready) stop("damaged Yaz0 header: " + path);
    Bytes out(size);
    std::size_t written = 0;
    if (decodeYaz0(bytes.data(), bytes.size(), out.data(), out.size(), limit, written) != ResourceStatus::ready || written != size)
        stop("damaged Yaz0 data: " + path);
    return out;
}

// A Yaz0 stream of `raw`, as short as the format allows: a tagged model has to
// fit where the disc's own packed one was.
Bytes yaz0(const Bytes& raw) {
    constexpr std::size_t window = 4096, longest = 273;
    const std::size_t size = raw.size();
    struct Step { u32 cost; std::uint16_t length, distance; };
    std::vector<Step> best(size + 1);
    std::vector<std::vector<u32>> places(1u << 16); // where each pair of bytes stands, ascending
    for (std::size_t i = 0; i + 1 < size; ++i) places[raw[i] << 8 | raw[i + 1]].push_back(u32(i));
    for (std::size_t i = size; i--;) {
        best[i] = {best[i + 1].cost + 9, 1, 0}; // in bits, with the token's own flag
        std::size_t found = 0, distance = 0;
        if (i + 1 < size) {
            const auto& at = places[raw[i] << 8 | raw[i + 1]];
            for (auto p = std::lower_bound(at.begin(), at.end(), u32(i)); p != at.begin() && i - *std::prev(p) <= window && found < longest;) {
                const std::size_t from = *--p;
                std::size_t n = 2;
                while (n < longest && i + n < size && raw[from + n] == raw[i + n]) ++n;
                if (n > found) { found = n; distance = i - from; }
            }
        }
        for (std::size_t n = 3; n <= found; ++n)
            if (const u32 cost = best[i + n].cost + (n < 18 ? 17 : 25); cost < best[i].cost) best[i] = {cost, std::uint16_t(n), std::uint16_t(distance)};
    }
    Bytes out(16);
    std::memcpy(out.data(), "Yaz0", 4);
    putBe32(out.data() + 4, u32(size));
    std::size_t flags = 0;
    for (std::size_t i = 0, token = 0; i < size; i += best[i].length, ++token) {
        if (token % 8 == 0) { flags = out.size(); out.push_back(0); }
        const auto [cost, length, distance] = best[i];
        if (!distance) { out[flags] |= 0x80 >> token % 8; out.push_back(raw[i]); continue; }
        const unsigned d = distance - 1u;
        out.push_back((length < 18 ? length - 2 : 0) << 4 | d >> 8);
        out.push_back(d & 255);
        if (length >= 18) out.push_back(length - 18);
    }
    return out;
}

// The pictures of a model: the bytes of its TEX1 that the images' headers point
// into. What J3D and the renderer take from there while the game runs:
// - headers and names, which stay: sizes, formats, samplers, patterns;
// - the image that bends another one's coordinates (nativeWarpImage in
//   J3DModel.cpp): `bends`, a material with an indirect stage. Its image can be
//   another model's of the archive (mDoExt_setupShareTexture): `borrows`, an
//   image without texels of its own;
// - a face's own images, when a console test brings another bank for the model
//   (portrait::cache): not among `texels`.
struct Pictures { bool bends{}, borrows{}; std::vector<std::pair<u32, u32>> texels; }; // first byte, count
Pictures picturesOf(const unsigned char* model, u32 bytes, const std::string& name) {
    Pictures out;
    const auto damaged = [&]() { stop("damaged model: " + name); };
    for (u32 at = 32, n = be32(model + 12); n--;) {
        if (at > bytes || bytes - at < 32) damaged();
        const auto* block = model + at;
        const u32 size = be32(block + 4);
        if (size < 32 || size > bytes - at) damaged();
        const auto count = u32(block[8] << 8 | block[9]);
        if (!std::memcmp(block, "MAT3", 4)) {
            // One record of 0x138 bytes for each material; J3D takes the block
            // for a real one when it is past the names (J3DMaterialFactory).
            const u32 names = be32(block + 0x14), stages = be32(block + 0x18);
            if (stages > names + 4) {
                if (stages > size || count * 0x138 > size - stages) damaged();
                for (u32 i = 0; i < count; ++i) out.bends |= block[stages + i * 0x138] != 0;
            }
        } else if (!std::memcmp(block, "TEX1", 4) && count) {
            const u32 first = be32(block + 12) + count * 32, last = be32(block + 16);
            if (first > last || last > size) damaged();
            for (u32 i = 0; i < count; ++i) out.borrows |= !be32(block + first - (count - i) * 32 + 28);
            if (last > first) out.texels.emplace_back(at + first, last - first);
        }
        at += size;
    }
    dusk::pica::portrait::Record face;
    if (dusk::pica::portrait::inspect({model, bytes}, face)) for (const auto& image : face.images) if (image.w) {
        const u32 from = image.offset, count = image.w * image.h / 2;
        for (std::size_t i = 0; i < out.texels.size(); ++i) {
            const auto [start, length] = out.texels[i];
            if (from >= start + length || from + count <= start) continue;
            out.texels[i] = {start, from > start ? from - start : 0};
            if (from + count < start + length) out.texels.emplace_back(from + count, start + length - from - count);
        }
    }
    return out;
}

// Every model of an archive, and of the archives inside it, with its place.
// packed: the length of its Yaz0 stream when the archive packs it on its own,
// room: what it may grow to, sizeAt: where the archive says the length.
struct Found { Sha sha; u32 bytes; std::size_t at; u32 packed{}, room{}; std::size_t sizeAt{}; Pictures pictures{}; };
void modelsIn(const Bytes& whole, std::size_t at, std::size_t bytes, const std::string& path, std::vector<Found>& out) {
    RarcArchive archive;
    const RarcLimits limits{64u << 20, 65536, 65536, 1u << 20};
    if (archive.open(whole.data() + at, bytes, limits) != ResourceStatus::ready) stop("damaged archive: " + path);
    for (u32 i = 0; i < archive.entryCount(); ++i) {
        RarcEntry entry;
        if (archive.entry(i, entry) != ResourceStatus::ready) stop("damaged archive entry: " + path);
        if (entry.directory || entry.contents.size < 32) continue;
        const auto* file = entry.contents.data;
        const auto place = std::size_t(file - whole.data());
        const std::string name = path + "/" + entry.name;
        if (!std::memcmp(file, "RARC", 4)) { modelsIn(whole, place, entry.contents.size, name, out); continue; }
        Bytes own;
        std::size_t size = entry.contents.size;
        const bool packed = !std::memcmp(file, "Yaz0", 4);
        if (packed) {
            own = expanded(Bytes(file, file + size), name);
            file = own.data(); size = own.size();
            if (size >= 32 && !std::memcmp(file, "RARC", 4)) stop("a packed archive inside an archive: " + name);
        }
        if (size < 32 || (std::memcmp(file, "J3D2bmd", 7) && std::memcmp(file, "J3D2bdl", 7))) continue;
        const u32 declared = be32(file + 8);
        if (declared < 32 || declared > size) stop("damaged model: " + name);
        Found model{dusk::pica::sha256({reinterpret_cast<const std::byte*>(file), declared}), declared, place};
        model.pictures = picturesOf(file, declared, name);
        if (packed) { // files start on 32 bytes, so the last few of 32 are nobody's
            model.packed = u32(entry.contents.size);
            model.room = (model.packed + 31) & ~31u;
            model.sizeAt = at + be32(whole.data() + at + 0x2c) + 0x20 + i * 20 + 12;
            if (place % 32 || place + model.room > at + bytes || be32(whole.data() + model.sizeAt) != model.packed) stop("unexpected archive: " + path);
        }
        out.push_back(model);
    }
}
// A model as the file has it: with its number in the table (data::taggedModel),
// without the pictures that nothing reads.
void finish(unsigned char* model, u32 number, const Found& f) {
    std::memcpy(model + data::tagAt, "DLID", 4);
    putBe32(model + data::tagAt + 4, number);
    std::memcpy(model + data::tagAt + 8, f.sha.data(), 4);
    for (const auto& [at, count] : f.pictures.texels) std::fill_n(model + at, count, 0);
}

// ---- What the file holds, in its order on the card ------------------------
struct Table {
    std::vector<data::Model> models;    // sorted by SHA-256
    std::vector<data::Variant> variants;
    u32 numberOf(const Sha& sha) const {
        const auto at = std::lower_bound(models.begin(), models.end(), sha, [](const data::Model& m, const Sha& s) { return m.sha256 < s; });
        if (at == models.end() || at->sha256 != sha) stop("a model is not on the disc or in the plan: " + hex(sha));
        return u32(at - models.begin());
    }
};
struct Survey { std::vector<Sha> order; Table table; std::map<std::string, std::vector<Found>> places; };
Survey survey(const DiscImage& disc, const Plan& plan) {
    Survey out;
    std::vector<std::vector<Found>> found(disc.files.size());
    parallel(disc.files.size(), [&](std::size_t i) {
        const auto& file = disc.files[i];
        if (!ends(file.path, ".arc")) return;
        const auto bytes = expanded(disc.read(file.offset, file.bytes), file.path);
        modelsIn(bytes, 0, bytes.size(), file.path, found[i]);
    });
    std::map<Sha, u32> all; // to source bytes
    const auto add = [&](const Sha& sha, u32 bytes) {
        const auto [at, fresh] = all.emplace(sha, bytes);
        if (fresh) out.order.push_back(sha);
        else if (at->second != bytes) stop("one SHA-256, two sizes: " + hex(sha));
    };
    for (std::size_t i = 0; i < found.size(); ++i) {
        for (const auto& f : found[i]) add(f.sha, f.bytes);
        if (!found[i].empty()) out.places.emplace(disc.files[i].path, found[i]);
    }
    // What is left of `texels` is what the file has zeros for: the pictures of
    // the models that it brings ready to draw, their images converted.
    for (auto& [path, models] : out.places) {
        const bool lends = std::any_of(models.begin(), models.end(), [](const Found& f) { return f.pictures.bends && f.pictures.borrows; });
        for (auto& f : models) if (plan.keepTexels || lends || f.pictures.bends || !plan.models.count(f.sha)) f.pictures.texels.clear();
    }
    for (const auto& [sha, ready] : plan.models) add(sha, ready.bytes);
    for (const auto& [sha, bytes] : all) out.table.models.push_back({sha, bytes, data::none});
    std::map<std::string, u32> stages;
    for (const auto& f : disc.files) if (ends(f.path, "/STG_00.arc")) {
        const auto folder = f.path.substr(0, f.path.size() - 11);
        stages[folder.substr(folder.rfind('/') + 1)] = f.row;
    }
    for (const auto& v : plan.variants) {
        const auto stage = stages.find(v.stage);
        if (stage == stages.end()) stop("no stage " + v.stage);
        out.table.variants.push_back({out.table.numberOf(v.model), stage->second, out.table.numberOf(v.result)});
    }
    const auto key = [](const data::Variant& v) { return std::pair(v.model, v.stage); };
    std::sort(out.table.variants.begin(), out.table.variants.end(), [&](const auto& a, const auto& b) { return key(a) < key(b); });
    for (std::size_t i = 1; i < out.table.variants.size(); ++i) if (key(out.table.variants[i - 1]) == key(out.table.variants[i])) stop("two results for one model and stage");
    return out;
}

struct Piece { u32 entry; bool blocks; std::string label; std::function<Bytes()> load; };
Bytes discFile(const DiscImage& disc, const DiscFile& file, const Survey& known) {
    if (unused(file.path)) return {};
    auto bytes = disc.read(file.offset, file.bytes);
    if (streamed(file.path)) return bytes;
    if (ends(file.path, ".arc")) bytes = expanded(std::move(bytes), file.path);
    if (const auto at = known.places.find(file.path); at != known.places.end())
        for (const auto& f : at->second) {
            auto* model = bytes.data() + f.at;
            const u32 number = known.table.numberOf(f.sha);
            if (!f.packed) { finish(model, number, f); continue; }
            auto plain = expanded(Bytes(model, model + f.packed), file.path);
            finish(plain.data(), number, f);
            const auto stream = yaz0(plain);
            if (stream.size() > f.room) stop("a tagged model outgrew its place in " + file.path);
            std::fill_n(std::copy(stream.begin(), stream.end(), model), f.room - stream.size(), 0);
            putBe32(bytes.data() + f.sizeAt, u32(stream.size()));
        }
    return bytes;
}
struct Layout { std::vector<Piece> pieces; std::vector<data::Name> names; u32 entries{}; };
Layout layoutOf(const DiscImage& disc, const Plan& plan, Survey& known) {
    Layout out;
    u32 next = disc.rows; // a disc file's entry is its row in the file table
    const auto kindOf = [](const std::string& path) {
        const auto folder = path.find('/', path.find('/', 1) + 1);
        return folder == std::string::npos ? path.substr(path.rfind('.')) : path.substr(0, folder);
    };
    std::vector<Piece> streams;
    for (const auto& file : disc.files) {
        auto& to = streamed(file.path) ? streams : out.pieces;
        to.push_back({file.row, !streamed(file.path), kindOf(file.path), [&disc, &file, &known] { return discFile(disc, file, known); }});
    }
    for (const auto& sha : known.order) {
        const auto ready = plan.models.find(sha);
        if (ready == plan.models.end() || ready->second.cpu.empty()) continue;
        known.table.models[known.table.numberOf(sha)].entry = next;
        out.pieces.push_back({next++, true, "models, CPU part", [&path = ready->second.cpu] { return contents(path); }});
        out.pieces.push_back({next++, true, "models, GPU part", [&path = ready->second.gpu] { return contents(path); }});
    }
    for (const auto& [name, path] : plan.banks) {
        data::Name row{};
        if (name.size() >= row.text.size()) stop("bank name too long: " + name);
        std::copy(name.begin(), name.end(), row.text.begin());
        row.entry = next;
        out.names.push_back(row);
        out.pieces.push_back({next++, true, "banks", [&path = path] { return contents(path); }});
    }
    out.pieces.insert(out.pieces.end(), streams.begin(), streams.end());
    out.entries = next;
    return out;
}

// ---- Writing --------------------------------------------------------------
constexpr u32 words(u32 bytes) { return (bytes + 3) & ~3u; }
u32 blockCount(std::size_t raw) { return u32((raw + data::blockBytes - 1) / data::blockBytes); }

struct Packed { data::Block row; Bytes stored; };
Packed pack(const unsigned char* raw, u32 bytes) {
    Packed out;
    out.stored.resize(std::size_t(LZ4_compressBound(int(bytes))));
    const int size = LZ4_compress_HC(reinterpret_cast<const char*>(raw), reinterpret_cast<char*>(out.stored.data()), int(bytes), int(out.stored.size()), LZ4HC_CLEVEL_MAX);
    if (size <= 0) stop("LZ4 failed");
    // Under 5 % smaller, copying the plain bytes is quicker than decoding.
    const bool keep = u64(size) * 100 > u64(bytes) * 95;
    if (keep) out.stored.assign(raw, raw + bytes);
    else out.stored.resize(std::size_t(size));
    out.row = {u32(out.stored.size()) | (keep ? data::Block::kept : 0), data::sumOf(out.stored.data(), out.stored.size())};
    out.stored.resize(words(u32(out.stored.size())));
    return out;
}
template <class Row> void append(Bytes& index, data::Header::Table& at, const std::vector<Row>& rows) {
    index.resize(words(u32(index.size())));
    at = {u32(index.size()), u32(rows.size())};
    const auto* bytes = reinterpret_cast<const unsigned char*>(rows.data());
    index.insert(index.end(), bytes, bytes + rows.size() * sizeof(Row));
}
void build(const Plan& plan, const std::string& path) {
    requireOneVersion(plan);
    const DiscImage disc(plan.iso);
    auto known = survey(disc, plan);
    auto layout = layoutOf(disc, plan, known);
    std::cout << disc.files.size() << " disc files, " << known.table.models.size() << " models, " << known.table.variants.size() << " variants\n";

    std::vector<data::Entry> entries(layout.entries, data::Entry{0, 0, 0, data::none});
    std::vector<data::Block> blocks;
    std::vector<std::vector<u32>> sums(layout.entries); // of what is stored as it is
    auto table = disc.table;
    std::FILE* out = std::fopen(path.c_str(), "wb");
    if (!out) stop("cannot write " + path);
    const auto put = [&](const void* bytes, std::size_t count) { if (count && std::fwrite(bytes, 1, count, out) != count) stop("cannot write " + path); };

    struct Total { u64 raw{}, stored{}; u32 count{}; };
    std::map<std::string, Total> totals;
    std::map<Sha, data::Entry> written; // disc files: 7 of them repeat another, 11 MB of sound
    // The index goes first and depends on the decoded sizes only: leave its
    // room, write the data, then come back for it.
    std::vector<u32> sizes(layout.pieces.size());
    parallel(layout.pieces.size(), [&](std::size_t i) { sizes[i] = u32(layout.pieces[i].load().size()); });
    u32 rows = 0, plain = 0;
    for (std::size_t i = 0; i < sizes.size(); ++i) (layout.pieces[i].blocks ? rows : plain) += blockCount(sizes[i]);
    blocks.reserve(rows);
    const u64 indexBytes = words(layout.entries * sizeof(data::Entry)) + u64(rows) * sizeof(data::Block) + words(u32(table.size())) +
        known.table.models.size() * sizeof(data::Model) + known.table.variants.size() * sizeof(data::Variant) + layout.names.size() * sizeof(data::Name) +
        u64(plain) * sizeof(u32);
    u64 at = (data::sectorBytes + indexBytes + data::sectorBytes - 1) / data::sectorBytes * data::sectorBytes;
    const Bytes gap(at, 0);
    put(gap.data(), gap.size());

    for (std::size_t first = 0; first < layout.pieces.size();) {
        std::size_t last = first;
        u64 raw = 0;
        while (last < layout.pieces.size() && (last == first || raw + sizes[last] <= (256u << 20))) raw += sizes[last++];
        std::vector<Bytes> loaded(last - first);
        parallel(loaded.size(), [&](std::size_t i) { loaded[i] = layout.pieces[first + i].load(); });
        struct Job { std::size_t piece; u32 block; };
        std::vector<Job> jobs;
        std::vector<std::size_t> firstJob(loaded.size());
        for (std::size_t i = 0; i < loaded.size(); ++i) {
            firstJob[i] = jobs.size();
            if (loaded[i].size() != sizes[first + i]) stop("a source changed while it was read");
            if (layout.pieces[first + i].blocks) for (u32 b = 0; b < blockCount(loaded[i].size()); ++b) jobs.push_back({i, b});
        }
        std::vector<Packed> packed(jobs.size());
        parallel(jobs.size(), [&](std::size_t i) {
            const auto& bytes = loaded[jobs[i].piece];
            const std::size_t from = std::size_t(jobs[i].block) * data::blockBytes;
            packed[i] = pack(bytes.data() + from, u32(std::min<std::size_t>(data::blockBytes, bytes.size() - from)));
        });
        for (std::size_t i = 0; i < loaded.size(); ++i) {
            const auto& piece = layout.pieces[first + i];
            auto& entry = entries[piece.entry];
            const auto rawBytes = u32(loaded[i].size());
            auto& total = totals[piece.label];
            ++total.count; total.raw += rawBytes;
            const auto same = piece.entry < disc.rows && rawBytes ?
                &written[dusk::pica::sha256({reinterpret_cast<const std::byte*>(loaded[i].data()), rawBytes})] : nullptr;
            if (!piece.blocks)
                for (u32 b = 0; b < blockCount(rawBytes); ++b)
                    sums[piece.entry].push_back(data::sumOf(loaded[i].data() + b * data::blockBytes, std::min(data::blockBytes, rawBytes - b * data::blockBytes)));
            if (same && same->raw) {
                if ((same->blocks == data::none) == piece.blocks) stop("a file is stored in two ways: entry " + std::to_string(piece.entry));
                entry = *same;
                continue;
            }
            if (piece.blocks) { // an empty one has its place and no blocks
                entry = {u32(at), rawBytes, 0, u32(blocks.size())};
                for (u32 b = 0; b < blockCount(rawBytes); ++b) {
                    const auto& block = packed[firstJob[i] + b];
                    blocks.push_back(block.row);
                    put(block.stored.data(), block.stored.size());
                    entry.stored += u32(block.stored.size());
                }
            } else {
                // Read as it is, in requests that should start on a sector.
                if (rawBytes) { const auto lead = std::size_t(-at % data::sectorBytes); put(gap.data(), lead); at += lead; }
                entry = {u32(rawBytes ? at : 0), rawBytes, rawBytes, data::none};
                put(loaded[i].data(), rawBytes);
            }
            if (same) *same = entry;
            at += entry.stored; total.stored += entry.stored;
            if (at >= (1ull << 32) - (1u << 20)) stop("the file would pass 4 GB");
        }
        first = last;
        std::cout << "  " << (at >> 20) << " MB\n" << std::flush;
    }
    for (const auto& f : disc.files) {
        putBe32(table.data() + f.row * 12 + 4, f.row);
        putBe32(table.data() + f.row * 12 + 8, entries[f.row].raw);
    }
    data::Header header{};
    Bytes index;
    append(index, header.entries, entries);
    append(index, header.blocks, blocks);
    append(index, header.disc, table);
    append(index, header.models, known.table.models);
    append(index, header.variants, known.table.variants);
    append(index, header.names, layout.names);
    std::vector<u32> every;
    for (const auto& own : sums) every.insert(every.end(), own.begin(), own.end());
    append(index, header.sums, every);
    if (index.size() > gap.size() - data::sectorBytes) stop("the index outgrew its room");
    header.magic = data::magic; header.version = data::fileVersion; header.modelVersion = plan.modelVersion;
    header.fileBytes = u32(at); header.indexOffset = data::sectorBytes; header.indexBytes = u32(index.size());
    header.indexSum = data::sumOf(index.data(), index.size()); header.blockSize = data::blockBytes;
    header.discHeader = disc.header;
    header.sum = data::sumOf(&header, sizeof header - 4);
    std::fseek(out, 0, SEEK_SET);
    put(&header, sizeof header);
    put(index.data(), index.size());
    if (std::fclose(out)) stop("cannot write " + path);
    for (const auto& [label, t] : totals)
        std::printf("%-22s %5u files %9.2f MB -> %8.2f MB\n", label.c_str(), t.count, double(t.raw) / 1e6, double(t.stored) / 1e6);
    std::printf("index %zu bytes (%zu entries, %zu blocks, %zu sums of files stored as they are), file %llu bytes\n", index.size(), entries.size(), blocks.size(),
                every.size(), static_cast<unsigned long long>(at));
}

// ---- Checking -------------------------------------------------------------
void check(const Plan& plan, const std::string& path) {
    requireOneVersion(plan);
    const DiscImage disc(plan.iso);
    auto known = survey(disc, plan);
    const auto layout = layoutOf(disc, plan, known);
    if (const auto status = data::open(path.c_str()); status != data::Status::ready) stop(data::statusText(status));
    if (data::modelVersion() != plan.modelVersion) stop("the file says that its models are of version " + std::to_string(data::modelVersion()));
    if (data::entries().size() != layout.entries) stop("entry count");
    if (!std::equal(disc.header.begin(), disc.header.end(), data::discHeader().begin())) stop("disc header");
    // The file table: the disc's own but for a file's offset and length.
    auto table = Bytes(data::discTable().begin(), data::discTable().end());
    if (table.size() != disc.table.size()) stop("file table size");
    for (const auto& f : disc.files) {
        if (be32(table.data() + f.row * 12 + 4) != f.row || be32(table.data() + f.row * 12 + 8) != data::entries()[f.row].raw) stop("file table row: " + f.path);
        std::copy_n(disc.table.begin() + f.row * 12 + 4, 8, table.begin() + f.row * 12 + 4);
    }
    if (table != disc.table) stop("file table");
    const auto models = data::models();
    if (models.size() != known.table.models.size() || std::memcmp(models.data(), known.table.models.data(), models.size_bytes())) stop("model table");
    const auto variants = data::variants();
    if (variants.size() != known.table.variants.size() || std::memcmp(variants.data(), known.table.variants.data(), variants.size_bytes())) stop("variant table");
    for (const auto& v : variants) if (data::variantOf(v.model, v.stage) != v.result) stop("variant lookup");
    for (const auto& name : layout.names) if (data::find(name.text.data()) != name.entry) stop("bank name");
    // Where the sums of an entry begin.
    std::vector<u32> firstSum(layout.entries + 1);
    for (u32 n = 0; n < layout.entries; ++n) firstSum[n + 1] = firstSum[n] + (data::entries()[n].blocks == data::none ? blockCount(data::entries()[n].raw) : 0);
    if (firstSum.back() != data::sums().size()) stop("the number of sums");
    std::atomic<u64> bytes{}, reads{};
    parallel(layout.pieces.size(), [&](std::size_t i) {
        const auto& piece = layout.pieces[i];
        const auto wanted = piece.load();
        const auto& entry = data::entries()[piece.entry];
        if (entry.raw != wanted.size()) stop("size of entry " + std::to_string(piece.entry));
        Bytes got(wanted.size() + 1, 0xa5);
        if (!data::read(piece.entry, 0, got.data(), wanted.size()) || !std::equal(wanted.begin(), wanted.end(), got.begin()) || got.back() != 0xa5)
            stop("contents of entry " + std::to_string(piece.entry) + " (" + piece.label + ")");
        // The reader looks at these after an error of the card only.
        for (u32 n = firstSum[piece.entry], b = 0; n < firstSum[piece.entry + 1]; ++n, ++b)
            if (data::sums()[n] != data::sumOf(wanted.data() + b * data::blockBytes, std::min<std::size_t>(data::blockBytes, wanted.size() - b * data::blockBytes)))
                stop("a sum of entry " + std::to_string(piece.entry));
        ++reads; bytes += wanted.size();
        if (data::read(piece.entry, 0, got.data(), wanted.size() + 1)) stop("a read past the end was served");
        std::mt19937 random(u32(i) * 7919 + 1);
        for (unsigned n = 0; n < 6 && !wanted.empty(); ++n) {
            const u32 offset = random() % wanted.size();
            const auto size = std::min<std::size_t>(wanted.size() - offset, 1 + random() % (n < 3 ? 4096 : 400000));
            std::fill_n(got.begin(), size + 1, 0xa5);
            if (!data::read(piece.entry, offset, got.data(), size) || !std::equal(got.begin(), got.begin() + size, wanted.begin() + offset) || got[size] != 0xa5)
                stop("part of entry " + std::to_string(piece.entry));
            ++reads; bytes += size;
        }
    });
    u32 ready = 0;
    for (const auto& [sha, model] : plan.models) {
        data::ModelParts parts;
        const bool found = data::findModel(sha, parts);
        if (found == model.cpu.empty()) stop("model lookup " + hex(sha));
        if (!found) continue;
        const auto cpu = contents(model.cpu), gpu = contents(model.gpu);
        Bytes a(cpu.size() + 1, 0xa5), b(gpu.size() + 1, 0xa5);
        if (parts.cpuBytes != cpu.size() || parts.gpuBytes != gpu.size() || !data::readModel(parts, a.data(), b.data()) ||
            !std::equal(cpu.begin(), cpu.end(), a.begin()) || !std::equal(gpu.begin(), gpu.end(), b.begin()) || a.back() != 0xa5 || b.back() != 0xa5)
            stop("ready model " + hex(sha));
        ++ready;
    }
    // Nothing but a model's tag and its pictures may differ from the disc.
    std::atomic<u32> tags{}, without{};
    std::atomic<u64> zeros{};
    std::vector<const DiscFile*> archives;
    for (const auto& f : disc.files) if (known.places.count(f.path)) archives.push_back(&f);
    parallel(archives.size(), [&](std::size_t i) {
        const auto& f = *archives[i];
        const auto plain = expanded(disc.read(f.offset, f.bytes), f.path);
        Bytes got(plain.size());
        if (!data::read(f.row, 0, got.data(), got.size())) stop("archive " + f.path);
        for (const auto& m : known.places.at(f.path)) {
            auto* place = got.data() + m.at;
            const auto* original = plain.data() + m.at;
            Bytes own, source;
            if (m.packed) {
                const u32 size = be32(got.data() + m.sizeAt);
                if (size > m.room) stop("length of a packed model in " + f.path);
                own = expanded(Bytes(place, place + size), f.path);
                source = expanded(Bytes(original, original + m.packed), f.path);
                if (own.size() != source.size()) stop("size of a packed model in " + f.path);
            }
            auto* model = m.packed ? own.data() : place;
            const auto* right = m.packed ? source.data() : original;
            const u32 number = data::taggedModel({reinterpret_cast<const std::byte*>(model), m.bytes});
            if (number == data::none || models[number].sha256 != m.sha) stop("model tag in " + f.path);
            std::copy_n(right + data::tagAt, data::tagBytes, model + data::tagAt);
            for (const auto& [at, count] : m.pictures.texels) {
                if (std::any_of(model + at, model + at + count, [](unsigned char b) { return b != 0; })) stop("pictures of a ready model in " + f.path);
                std::copy_n(right + at, count, model + at);
                zeros += count;
            }
            without += !m.pictures.texels.empty();
            if (own != source) stop("a packed model differs from the disc in " + f.path);
            if (m.packed) { std::copy_n(original, m.room, place); putBe32(got.data() + m.sizeAt, m.packed); }
            ++tags;
        }
        if (got != plain) stop("archive differs from the disc: " + f.path);
    });
    std::printf("checked %zu entries, %llu reads, %.1f MB, %u ready models, %u model tags in %zu archives: all equal; %.1f MB of pictures left out of %u models\n",
                layout.pieces.size(), static_cast<unsigned long long>(reads.load()), double(bytes.load()) / 1e6, ready, tags.load(), archives.size(),
                double(zeros.load()) / 1e6, without.load());
}
}

int main(int argc, char** argv) {
    try {
        const std::string mode = argc == 5 ? argv[1] : "";
        if (mode != "build" && mode != "check") { std::cerr << "usage: data_twilight build|check PLAN FILE THREADS\n"; return 2; }
        threadLimit = std::max(1, std::atoi(argv[4]));
        (mode == "build" ? build : check)(planFrom(argv[2]), argv[3]);
    } catch (const std::exception& error) {
        std::cerr << "data_twilight: " << error.what() << '\n';
        return 1;
    }
}
