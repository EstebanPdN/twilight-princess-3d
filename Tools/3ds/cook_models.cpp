// Mac-only: .dna packs into ready models (native/cooked_model.hpp), or ready
// models against their packs. cook_models.py builds and feeds it:
//   cook_models cook|check PACKS READY DISC < jobs
// A job is one line. KEY OFFSET SIZE NAME: a model file of the disc, by the
// bytes of the archive that holds it and its name there. KEY alone: such a
// file with images of its stage or of another model. One JSON line per model;
// one the game's loader refuses has the reason in it.
#include "model_cook.hpp"
#include "runtime/resource_archive.hpp"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>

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
namespace {
using Bytes = std::vector<unsigned char>;
constexpr std::size_t largest = 64u << 20;

void writeFile(const std::string& path, const std::vector<std::byte>& bytes) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
    file.close();
    ModelCook::require(bool(file), "cannot write " + path);
}
Bytes plain(const unsigned char* data, std::size_t size) {
    if (size < 4 || std::memcmp(data, "Yaz0", 4)) return {data, data + size};
    std::uint32_t expanded{}; std::size_t written{};
    ModelCook::require(dusk::native::yaz0ExpandedSize(data, size, largest, expanded) == dusk::native::ResourceStatus::ready, "damaged Yaz0 header");
    Bytes out(expanded);
    ModelCook::require(dusk::native::decodeYaz0(data, size, out.data(), out.size(), largest, written) == dusk::native::ResourceStatus::ready &&
                       written == expanded, "damaged Yaz0 data");
    return out;
}
// The archive of the last job: they come archive by archive.
struct Archive {
    std::uint64_t offset = ~0ull;
    Bytes bytes;
    dusk::native::RarcArchive files;
    void open(std::ifstream& disc, std::uint64_t at, std::size_t size) {
        if (at == offset) return;
        offset = ~0ull;
        Bytes stored(size);
        disc.seekg(std::streamoff(at)).read(reinterpret_cast<char*>(stored.data()), std::streamsize(size));
        ModelCook::require(bool(disc), "the disc image ends early");
        bytes = plain(stored.data(), size);
        ModelCook::require(files.open(bytes.data(), bytes.size(), {largest, 4096, 65535, 1u << 20}) == dusk::native::ResourceStatus::ready, "damaged archive");
        offset = at;
    }
    // The file of that name whose bytes have that key (a name can repeat).
    SourceIdentity find(const std::string& name, const std::string& key) const {
        for (unsigned n = 0; n < files.entryCount(); ++n) {
            dusk::native::RarcEntry entry;
            if (files.entry(n, entry) != dusk::native::ResourceStatus::ready || entry.directory || name != entry.name) continue;
            const auto original = plain(entry.contents.data, entry.contents.size);
            SourceIdentity source;
            // This also keeps a face's own texels for the loader, as on the
            // console: the pack only has them compressed twice.
            if (identifySource(std::as_bytes(std::span(original)), source) && ModelCook::keyOf(source) == key) return source;
        }
        throw ModelCook::Refused("no file of the archive has this key: " + name);
    }
};
SourceIdentity variant(const std::string& key, const std::vector<std::byte>& pack) {
    SourceIdentity source;
    ModelCook::require(key.size() == 64 && pack.size() >= 128, "not a pack");
    for (unsigned n = 0; n < 32; ++n) source.sha256[n] = std::uint8_t(std::stoul(key.substr(2 * n, 2), nullptr, 16));
    std::memcpy(&source.bytes, pack.data() + 16, 4); // the original file's length
    return source;
}
}

int main(int argc, char** argv) {
    const std::string mode = argc == 5 ? argv[1] : "";
    if (mode != "cook" && mode != "check") { std::fprintf(stderr, "cook_models cook|check PACKS READY DISC < jobs\n"); return 2; }
    if (!cooked::flagsInPlace()) { std::fprintf(stderr, "This compiler orders bit-fields another way than the console's\n"); return 2; }
    const std::string packs = argv[2], ready = std::string(argv[3]) + '/';
    std::ifstream disc(argv[4], std::ios::binary);
    Archive archive;
    bool failed = false;
    for (std::string line; std::getline(std::cin, line);) {
        std::istringstream job(line);
        std::string key, name;
        std::uint64_t offset{}; std::size_t size{};
        job >> key;
        const bool original = bool(job >> offset >> size);
        std::getline(job >> std::ws, name);
        try {
            if (original) archive.open(disc, offset, size);
            const auto source = original ? archive.find(name, key) : variant(key, ModelCook::fileBytes(packs + '/' + key + ".dna"));
            ModelCook model;
            try { model.load(packs, source); } catch (const ModelCook::Refused& refusal) {
                std::printf("{\"key\":\"%s\",\"refused\":\"%s\"}\n", key.c_str(), refusal.what());
                continue;
            }
            if (mode == "check") {
                const auto differences = model.adopted({ModelCook::fileBytes(ready + key + ".cpu"), ModelCook::fileBytes(ready + key + ".gpu")});
                for (const auto& what : differences) std::fprintf(stderr, "%s: %s\n", key.c_str(), what.c_str());
                failed |= !differences.empty();
                std::printf("{\"key\":\"%s\",\"differences\":%zu}\n", key.c_str(), differences.size());
                continue;
            }
            const auto parts = model.parts();
            writeFile(ready + key + ".cpu", parts.cpu);
            writeFile(ready + key + ".gpu", parts.gpu);
            unsigned fine = 0;
            for (unsigned n = 0; n < model.asset->model.resources().meshes; ++n)
                if (const auto& mesh = model.mesh(n); mesh.fine) fine += visibility::fineCount(mesh.info.indices) * sizeof(visibility::Box);
            const auto& h = *reinterpret_cast<const cooked::Header*>(parts.cpu.data());
            std::printf("{\"key\":\"%s\",\"bytes\":%u,\"cpu\":%u,\"gpu\":%u,\"resident\":%u,\"fine_boxes\":%u,\"boxes\":%u,"
                        "\"parts\":%u,\"slots\":%u,\"meshes\":%u,\"materials\":%u,\"images\":%u,\"deform\":%u}\n",
                        key.c_str(), unsigned(source.bytes), unsigned(h.cpuBytes), unsigned(h.gpuBytes), unsigned(cooked::Layout(h).resident),
                        fine, unsigned(h.boxes), h.parts, h.slots, h.meshes, h.materials, h.images, unsigned(h.deformBytes));
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s: %s\n", key.c_str(), error.what());
            failed = true;
        }
    }
    return failed;
}
