// Mac-only: reads a data.twilight with the game's own code, for
// test_data_twilight_disc.py, which builds it (cook_models.build):
//   read_data_twilight FILE OUT
// The disc by its paths (runtime/disc.hpp) goes to OUT/disc, the ready models
// (runtime/data_file.hpp), read by a second thread as on the console, to
// OUT/models, and the banks to OUT/small. Every model in the disc's archives is
// identified by its tag (native/game_source.hpp) and taken up by the game's
// asset store. What is stored as it is is read once more by its sums, as after an
// error of the card. One line for each thing the game refuses, with what it says.
#include "model_cook.hpp"
#include "native/game_draw_api.hpp"
#include "native/stage_key.hpp"
#include "runtime/disc.hpp"
#include "runtime/resource_archive.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <thread>

// The stubs read a program's first byte only.
#define BLOB(name, type) \
    alignas(4) extern const unsigned char name[] = {type}; \
    extern const unsigned int name##_size = 1;
BLOB(native_scene_shader, 0)
BLOB(native_short_rigid_shader, 1)
BLOB(native_scene_uv_shader, 2)
BLOB(native_short_rigid_uv_shader, 3)
BLOB(native_points_projective_shader, 4)
BLOB(native_fast_rigid_projective_shader, 5)
BLOB(native_billboard_shader, 6)

using namespace dusk::pica;
namespace data = dusk::native::data;
namespace {
using Bytes = std::vector<unsigned char>;
constexpr std::size_t largest = 64u << 20;
constexpr dusk::native::RarcLimits limits{largest, 4096, 65535, 1u << 20};
std::filesystem::path out;
unsigned files, archives, tagged, taken, refused;

void refuse(const std::string& what, const std::string& why) {
    ++refused;
    std::printf("refused %s: %s\n", what.c_str(), why.c_str());
}
void save(const std::filesystem::path& path, const void* bytes, std::size_t size) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(static_cast<const char*>(bytes), std::streamsize(size));
    file.close();
    if (!file) throw std::runtime_error("cannot write " + path.string());
}
std::string keyOf(const data::Model& model) { return ModelCook::keyOf({model.sha256, model.bytes}); }

// The game's store with the ready models of the file and nothing else.
bool take(const SourceIdentity& source, const std::string& name) {
    ModelCook console;
    console.source = source;
    console.start("no banks");
    console.store->readyModels = {data::findModel, data::readModel};
    if (console.bind()) { ++taken; return true; }
    const auto error = console.store->error();
    refuse(name, error == GameAssetError::missing ? "the file has no ready model with this identity" :
                 error == GameAssetError::io ? "its ready model cannot be read" : console.refusal());
    return false;
}

// One archive: its models by the bytes of their headers. stage: the archive
// that lends images to a room's models, as its disc file; 0: it is no room.
void models(const std::string& path, const Bytes& bytes, std::uint32_t stage, std::map<std::uint32_t, bool>& seen) {
    dusk::native::RarcArchive archive;
    if (const auto status = archive.open(bytes.data(), bytes.size(), limits); status != dusk::native::ResourceStatus::ready)
        return refuse(path, dusk::native::resourceStatusText(status));
    ++archives;
    for (unsigned n = 0; n < archive.entryCount(); ++n) {
        dusk::native::RarcEntry entry;
        if (archive.entry(n, entry) != dusk::native::ResourceStatus::ready || entry.directory || entry.contents.size < 32) continue;
        Bytes whole(entry.contents.data, entry.contents.data + entry.contents.size);
        std::uint32_t expanded{}; std::size_t written{};
        if (!std::memcmp(whole.data(), "Yaz0", 4)) {
            if (dusk::native::yaz0ExpandedSize(entry.contents.data, entry.contents.size, largest, expanded) != dusk::native::ResourceStatus::ready) continue;
            whole.resize(expanded);
            if (dusk::native::decodeYaz0(entry.contents.data, entry.contents.size, whole.data(), whole.size(), largest, written) != dusk::native::ResourceStatus::ready)
                { refuse(path + '/' + entry.name, "damaged Yaz0 data"); continue; }
        }
        SourceIdentity source;
        if (whole.size() < 32 || std::memcmp(whole.data(), "J3D2", 4)) continue;
        const auto name = path + '/' + entry.name;
        const auto tags = knownSources.tags;
        if (!identifyDeclaredSource(whole.data(), whole.size(), source)) { refuse(name, "not a model"); continue; }
        if (knownSources.tags == tags) refuse(name, "its tag is not one of this file");
        else ++tagged;
        const auto number = data::numberOf(source.sha256);
        if (number == data::none) { take(source, name); continue; }
        if (data::models()[number].entry == data::none) std::printf("not ready by itself %s\n", name.c_str());
        else if (!seen[number]) seen[number] = take(source, name);
        // What the model is with the images of each stage that lends it some.
        for (const auto& v : data::variants()) {
            auto lent = source;
            if (v.model != number || seen[v.result] || (stage && stage != v.stage) || !knownSources.staged(lent, v.stage)) continue;
            seen[v.result] = take(lent, name + " with its stage's images");
        }
    }
}

// In the pieces a game asks for: 32 bytes of an archive's header, blocks of
// sound, a whole file. The same ones in every run.
bool read(dusk::native::Disc& disc, const dusk::native::DiscFile& file, Bytes& bytes) {
    constexpr std::uint32_t pieces[]{32, 2048, 8192, 16384, 32768, 131072, ~0u};
    std::minstd_rand dice(file.entryIndex());
    bytes.resize(file.size());
    for (std::uint32_t at = 0, piece = 32; at < bytes.size(); piece = pieces[dice() % std::size(pieces)]) {
        const auto count = std::min<std::uint32_t>(piece, std::uint32_t(bytes.size()) - at);
        if (!disc.readFile(file, at, bytes.data() + at, count)) return false;
        at += count;
    }
    return true;
}
void walk(dusk::native::Disc& disc, const std::string& folder, std::map<std::uint32_t, bool>& seen) {
    dusk::native::DiscDirectory directory;
    dusk::native::DiscDirectoryEntry entry;
    if (disc.findDirectory(folder.empty() ? "/" : folder.c_str(), directory) != dusk::native::DiscFileStatus::ready) return refuse(folder, "no such folder");
    while (disc.readDirectory(directory, entry) == dusk::native::DiscFileStatus::ready) {
        const auto path = folder + '/' + entry.name.data();
        if (entry.directory) { walk(disc, path, seen); continue; }
        dusk::native::DiscFile file, room;
        Bytes bytes;
        ++files;
        if (disc.findFile(path.c_str(), file) != dusk::native::DiscFileStatus::ready || file.entryIndex() != entry.index) { refuse(path, "not found by its path"); continue; }
        if (!read(disc, file, bytes)) { refuse(path, data::statusText(disc.currentStatus())); continue; }
        save(out / "disc" / path.substr(1), bytes.data(), bytes.size());
        if (!path.ends_with(".arc")) continue;
        const bool isRoom = path.starts_with("/res/Stage/") && entry.name[0] == 'R';
        disc.findFile((folder + "/STG_00.arc").c_str(), room);
        models(path, bytes, isRoom ? room.entryIndex() : 0, seen);
    }
}
}

int main(int argc, char** argv) {
    if (argc != 3) { std::fprintf(stderr, "read_data_twilight FILE OUT\n"); return 2; }
    out = argv[2];
    // As dvd_provider.cpp has it.
    static unsigned char windows[4 * data::blockBytes];
    dusk::native::Disc disc;
    disc.configureReadAhead(windows, sizeof windows, 2, 2 * data::blockBytes, data::blockBytes);
    if (const auto status = disc.open(argv[1]); status != data::Status::ready) { refuse("the file", data::statusText(status)); return 1; }
    if (const char* why = game::useReadyModels()) { refuse("the file", why); return 1; }

    std::vector<std::string> unread;
    unsigned ready = 0;
    std::thread loader([&] {
        for (const auto& model : data::models()) {
            data::ModelParts parts;
            if (!data::findModel(model.sha256, parts)) continue;
            Bytes cpu(parts.cpuBytes), gpu(parts.gpuBytes);
            if (!data::readModel(parts, cpu.data(), gpu.data())) { unread.push_back(keyOf(model)); continue; }
            save(out / "models" / (keyOf(model) + ".cpu"), cpu.data(), cpu.size());
            save(out / "models" / (keyOf(model) + ".gpu"), gpu.data(), gpu.size());
            ++ready;
        }
    });
    std::map<std::uint32_t, bool> seen; // by its row in models(): taken up
    walk(disc, "", seen);
    // A model that borrows a neighbour's images is found by a sum of both.
    unsigned borrowing = 0;
    for (std::uint32_t n = 0; n < data::models().size(); ++n) {
        const auto& model = data::models()[n];
        if (model.entry == data::none || seen.contains(n)) continue;
        ++borrowing;
        take({model.sha256, model.bytes}, "ready model " + keyOf(model));
    }
    loader.join();
    for (const auto& key : unread) refuse("ready model " + key, "cannot be read");
    unsigned banks = 0;
    for (const char* name : {"images.dni", "looks.dnl", "clouds.dnt", "grass.dnp", "grass.dnt"}) {
        const auto entry = data::find(name);
        if (entry == data::none) continue;
        Bytes bytes(data::entries()[entry].raw);
        if (!data::read(entry, 0, bytes.data(), bytes.size())) { refuse(name, "cannot be read"); continue; }
        save(out / "small" / name, bytes.data(), bytes.size());
        ++banks;
    }
    data::checkAll();
    unsigned streams = 0;
    for (std::uint32_t n = 0; n < data::entries().size(); ++n) {
        const auto& entry = data::entries()[n];
        if (entry.blocks != data::none || !entry.raw) continue;
        Bytes bytes(entry.raw);
        if (!data::read(n, 0, bytes.data(), bytes.size())) refuse("entry " + std::to_string(n) + " by its sums", data::statusText(data::failure()));
        ++streams;
    }
    std::printf("read %u files, %u archives, %u tags, %u ready models (%u taken up, %u of them with a neighbour's images), %u banks, %u files by their sums; %u refused\n",
                files, archives, tagged, ready, taken, borrowing, banks, streams, refused);
    return refused != 0;
}
