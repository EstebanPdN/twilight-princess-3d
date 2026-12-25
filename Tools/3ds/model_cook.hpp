#pragma once
// Mac-only: makes a ready model (Source/platforms/3ds/native/cooked_model.hpp)
// by binding its .dna bank in the game's own asset store, over the tests'
// stubs of Citro3D, and writing down what that left; and compares such a load
// with what the store makes of the ready bytes. Shared by the cooker
// (cook_models.cpp) and the host tests.
#include "native/asset_pack.hpp"
#include "native/game_assets.hpp"
#include <algorithm>
#include <cstring>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace dusk::pica {
struct CookedParts { std::vector<std::byte> cpu, gpu; };
// Ready models in memory, and the asset store's reader of them.
struct ShelvedModel { SourceIdentity source; CookedParts parts; };
inline std::vector<ShelvedModel> shelf;
inline bool shelfReadFails = false;
inline const GameAssets::ReadyModels shelfModels{
    [](const std::array<std::uint8_t, 32>& sha256, dusk::native::data::ModelParts& out) {
        for (std::size_t n = 0; n < shelf.size(); ++n)
            if (shelf[n].source.sha256 == sha256) {
                out = {std::uint32_t(n), std::uint32_t(shelf[n].parts.cpu.size()), std::uint32_t(shelf[n].parts.gpu.size())};
                return true;
            }
        return false;
    },
    [](const dusk::native::data::ModelParts& model, void* cpu, void* gpu) {
        if (shelfReadFails) return false;
        std::memcpy(cpu, shelf[model.entry].parts.cpu.data(), model.cpuBytes);
        std::memcpy(gpu, shelf[model.entry].parts.gpu.data(), model.gpuBytes);
        return true;
    }};

// One model in a store of its own, bound as the game binds it: every producer
// input there, the live fog, and a scene copy taken (so the empty 256x512
// captures stay out). Friend of the renderer, the model and the asset store.
struct ModelCook {
    struct Refused : std::runtime_error { using std::runtime_error::runtime_error; };
    static void require(bool ok, const std::string& what) { if (!ok) throw Refused(what); }
    static std::vector<std::byte> fileBytes(const std::string& path) {
        std::ifstream file(path, std::ios::binary | std::ios::ate);
        std::vector<std::byte> bytes(file ? std::size_t(file.tellg()) : 0);
        file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), std::streamsize(bytes.size()));
        require(bool(file) && !bytes.empty(), "cannot read " + path);
        return bytes;
    }
    static std::string keyOf(const SourceIdentity& source) {
        std::string out;
        for (const auto b : source.sha256) for (const unsigned n : {b >> 4, b & 15}) out += "0123456789abcdef"[n];
        return out;
    }

    static constexpr FogParameters liveFog{.perDraw = true};
    static constexpr Limits limits{.meshBytes = 64u << 20, .textureBytes = 64u << 20};

    SourceIdentity source{};
    std::unique_ptr<Renderer> renderer = std::make_unique<Renderer>();
    std::unique_ptr<GameDraw> draw = std::make_unique<GameDraw>();
    std::unique_ptr<GameAssets> store = std::make_unique<GameAssets>();
    int instance{};
    const GameAssets::Asset* asset{};
    std::vector<Material> states;       // by the model's material number
    std::vector<TextureFormat> formats; // by its image number
    std::vector<std::byte> map;         // the bank's deformation map

    ModelCook() = default;
    ModelCook(const ModelCook&) = delete;
    ModelCook& operator=(const ModelCook&) = delete;
    ~ModelCook() { store->forget(&instance); store->dropRetained(); renderer->releaseAfterContextDestroyed(); }

    // `folder`: where the .dna banks lie; a store of ready models has none.
    void start(const std::string& folder) {
        require(renderer->initialize(limits) && draw->initialize(*renderer) && store->initialize(*renderer, *draw, folder.c_str()), "the asset store does not start");
        renderer->setSceneSnapshot({1});
    }
    bool bind() {
        const GameSourceProducer producer = +[](const void*, const UniformBinding&, DrawUniforms&, void*) noexcept { return false; };
        if (!store->bind(&instance, source, producer, nullptr, 63, &liveFog)) return false;
        for (const auto* a : store->assets) if (a && a->source == source) asset = a;
        return asset;
    }
    std::string refusal() const {
        const auto error = store->error();
        if (error == GameAssetError::pack) return "refused, game_assets.cpp:" + std::to_string(store->packLine);
        if (error != GameAssetError::backend) return "refused, asset error " + std::to_string(unsigned(error));
        if (store->admissionError() == Error::budget) return renderer->resourceFailure();
        return "refused, error " + std::to_string(unsigned(store->admissionError())) + ", model.cpp:" + std::to_string(modelInvalidLine);
    }

    // The bank `folder`/KEY.dna. A face needs its original file seen by
    // identifySource first, as on the console.
    void load(const std::string& folder, const SourceIdentity& identity) {
        source = identity;
        start(folder);
        require(bind(), refusal());
        const auto& model = asset->model;
        require(model.slotCount == asset->uniformCount, "a parameter slot no part uses");
        const auto bytes = fileBytes(folder + '/' + keyOf(source) + ".dna");
        AssetPack pack;
        require(AssetPack::open(bytes, source, pack) == PackError::none, "the pack changed");
        for (unsigned n = 0; n < model.materialCount; ++n) {
            MaterialView view;
            require(pack.materials.material(model.materials[n].id, view) == PackError::none &&
                    instantiateMaterial(view, &liveFog, states.emplace_back()) && !states.back().fog, "a material with its own fog table");
        }
        for (unsigned n = 0; n < model.imageCount; ++n) {
            TextureView view;
            require(pack.images.image(model.images[n].id, view) == PackError::none, "an image went");
            // A face's image was made again from the disc's own colours.
            formats.push_back(texture(n).value.fmt == GPU_RGBA8 ? TextureFormat::rgba8 : view.image.format);
        }
        for (unsigned n = 0; n < model.meshCount; ++n) {
            const auto& m = mesh(n);
            const bool boxed = m.info.rigidFirst && !m.info.highestBone && !m.info.motionWidth && !m.info.deformed && m.info.indices >= 96 &&
                               visibility::count(m.info.indices) <= visibility::maxBlocks;
            require(bool(m.bounds) == boxed && m.fine == (boxed && m.info.indices >= 384), "a mesh without its boxes");
        }
        map.assign(pack.deform.data().begin(), pack.deform.data().end());
        require(bool(model.deformed) == !map.empty(), "a deformation map the model does not keep");
    }

    CookedParts parts() const {
        const auto& model = asset->model;
        std::vector<cooked::Image> images;
        std::vector<cooked::Mesh> meshes;
        std::uint32_t at = 0, boxes = 0;
        for (unsigned n = 0; n < model.imageCount; ++n) {
            const auto& t = texture(n);
            auto& i = images.emplace_back();
            i.offset = at = (at + cooked::imageAlignment - 1) & ~(cooked::imageAlignment - 1);
            i.width = std::uint16_t(t.value.width); i.height = std::uint16_t(t.value.height);
            i.format = formats[n]; i.levels = std::uint8_t(t.value.maxLevel + 1);
            at += std::uint32_t(t.bytes);
        }
        for (unsigned n = 0; n < model.meshCount; ++n) {
            const auto& m = mesh(n);
            auto& r = meshes.emplace_back();
            r.offset = at = (at + cooked::meshAlignment - 1) & ~(cooked::meshAlignment - 1);
            r.vertices = m.info.vertices; r.indices = std::uint16_t(m.info.indices);
            require(r.indices == m.info.indices, "a mesh of more than 65535 indices");
            r.motionWidth = std::uint16_t(m.info.motionWidth); r.highestBone = std::uint8_t(m.info.highestBone);
            r.rigidFirst = m.info.rigidFirst; r.fine = m.fine; r.deformed = m.info.deformed; r.levelBytes = std::uint32_t(m.info.levelBytes);
            if (m.bounds) r.sphere = m.sphere;
            require(cooked::geometry(r) == m.info, "a mesh the format has no numbers for");
            at += std::uint32_t(m.info.bytes);
            boxes += cooked::boxesOf(r);
        }
        cooked::Header h;
        h.magic = cooked::magic; h.version = cooked::version; h.gpuBytes = at; h.boxes = boxes; h.deformBytes = std::uint32_t(map.size());
        h.parts = std::uint16_t(model.partCount); h.slots = std::uint16_t(model.slotCount); h.meshes = std::uint16_t(model.meshCount);
        h.materials = std::uint16_t(model.materialCount); h.images = std::uint16_t(model.imageCount);
        h.patternUnits = std::uint8_t(model.patternUnits.size()); h.patternChoices = std::uint16_t(model.patternChoices.size());
        h.inputs = std::uint8_t(asset->requiredInputs); h.facePatterns = model.facePatterns; h.needsDepth = model.needsDepth; h.source = source;
        h.cpuBytes = cooked::Layout(h).end;

        CookedParts out;
        out.cpu.resize(h.cpuBytes); out.gpu.resize(h.gpuBytes);
        std::memcpy(out.cpu.data(), &h, sizeof h);
        const cooked::Ready ready(out.cpu.data());
        const auto& t = ready.tables;
        for (unsigned n = 0; n < model.slotCount; ++n) {
            t.uniforms[n] = asset->uniforms[n];
            auto* raw = reinterpret_cast<std::uint8_t*>(&t.uniforms[n]);
            raw[53] &= 15; raw[55] = 0;
            t.motionCode[n] = model.motionCode[n]; t.uniformBones[n] = model.uniformBones[n];
            t.uniformParameters[n] = model.uniformParameters[n]; t.uniformTextures[n] = model.uniformTextures[n];
            t.uniformUsed[n] = model.uniformUsed[n];
        }
        for (unsigned n = 0; n < model.partCount; ++n) {
            t.shapes[n] = asset->shapes[n]; t.parts[n] = model.sequence[n];
            clear(&t.parts[n], {17, 27, 37});
        }
        std::ranges::copy(model.patternUnits, t.patternUnits.begin());
        std::ranges::copy(model.patternChoices, t.patternChoices.begin());
        for (auto& choice : t.patternChoices) clear(&choice, {9});
        auto* box = t.boxes.data();
        for (unsigned n = 0; n < model.meshCount; ++n) {
            t.meshes[n].id = model.meshes[n].id; ready.meshes[n] = meshes[n];
            const auto& m = mesh(n);
            const auto count = cooked::boxesOf(meshes[n]);
            if (count) std::memcpy(box, m.bounds, count * sizeof *box);
            box += count;
            for (const auto& run : runs(m.info))
                if (run.bytes) std::memcpy(out.gpu.data() + meshes[n].offset + run.at, static_cast<const std::byte*>(m.data) + run.at, run.bytes);
        }
        for (unsigned n = 0; n < model.imageCount; ++n) {
            t.images[n].id = model.images[n].id; ready.images[n] = images[n];
            std::memcpy(out.gpu.data() + images[n].offset, texture(n).value.data, texture(n).bytes);
        }
        for (unsigned n = 0; n < model.materialCount; ++n) {
            t.materials[n].id = model.materials[n].id;
            auto& state = ready.materials[n];
            std::memcpy(state.data(), &states[n], sizeof state);
            for (unsigned stage = 0; stage < 6; ++stage) clear(state.data() + stage * sizeof(Stage), {14, 15, 26, 27});
            clear(state.data(), {193, 194, 195});
        }
        if (!map.empty()) std::memcpy(ready.deform.data(), map.data(), map.size());
        return out;
    }

    // Every difference between this model and the same one in another store, in
    // all that a draw or the store's accounts can read.
    std::vector<std::string> differences(const ModelCook& other) const {
        std::vector<std::string> found;
        const auto same = [&](bool ok, const char* what, int n = -1) {
            if (!ok) found.push_back(n < 0 ? std::string(what) : std::string(what) + " " + std::to_string(n));
        };
        if (!other.asset) return {"no model in the store"};
        const auto& model = asset->model; const auto& there = other.asset->model;
        same(other.asset->partCount == asset->partCount && there.partCount == model.partCount, "part count");
        same(other.asset->uniformCount == asset->uniformCount && there.slotCount == model.slotCount, "slot count");
        same(there.meshCount == model.meshCount, "mesh count");
        same(there.materialCount == model.materialCount, "material count");
        same(there.imageCount == model.imageCount, "image count");
        if (!found.empty()) return found;
        same(other.asset->requiredInputs == asset->requiredInputs && other.asset->perDraw == asset->perDraw && !other.asset->environment && !asset->environment, "inputs");
        same(other.asset->metadata == asset->metadata, "metadata bytes");
        same(there.facePatterns == model.facePatterns, "face patterns");
        same(there.needsDepth == model.needsDepth, "depth need");
        same(there.loaded && there.parts() == model.parts() && there.error() == model.error() && there.refusal == model.refusal, "state");
        for (unsigned n = 0; n < model.slotCount; ++n) {
            same(other.asset->uniforms[n] == asset->uniforms[n], "uniform binding", int(n));
            same(there.motionCode[n] == model.motionCode[n] && there.uniformBones[n] == model.uniformBones[n] &&
                 there.uniformParameters[n] == model.uniformParameters[n] && there.uniformTextures[n] == model.uniformTextures[n] &&
                 there.uniformUsed[n] == model.uniformUsed[n], "slot flags", int(n));
        }
        for (unsigned n = 0; n < model.partCount; ++n) {
            same(other.asset->shapes[n] == asset->shapes[n], "source shape", int(n));
            same(there.sequence[n] == model.sequence[n], "part", int(n));
        }
        same(std::ranges::equal(there.patternUnits, model.patternUnits) && std::ranges::equal(there.patternChoices, model.patternChoices), "texture patterns");
        same(bool(there.deformed) == bool(model.deformed), "deformation rows there");
        if (there.deformed && model.deformed && other.asset->metadata == asset->metadata) // the map's bytes are in both sizes
            same(!std::memcmp(model.deformed + model.meshCount, there.deformed + there.meshCount, map.size()), "deformation map");
        for (unsigned n = 0; n < model.meshCount; ++n) {
            const auto* slot = Renderer::lookup(other.renderer->meshes, there.meshes[n].handle.value);
            if (!slot || there.meshes[n].id != model.meshes[n].id) { same(false, "mesh handle", int(n)); continue; }
            const auto& a = mesh(n); const auto& b = slot->payload;
            same(a.info == b.info, "mesh numbers", int(n));
            same(a.fine == b.fine && !std::memcmp(&a.sphere, &b.sphere, sizeof a.sphere), "sphere", int(n));
            same(bool(a.bounds) == bool(b.bounds), "boxes there", int(n));
            // By the resident mesh, and by the ready one's record.
            same(std::ranges::equal(model.bounds.of(n), there.bounds.of(n), [](const auto& x, const auto& y) { return x.centre == y.centre && x.half == y.half; }), "boxes of its matrices", int(n));
            if (there.deformed && model.deformed) same(sameRow(model.deformed[n], there.deformed[n]), "deformation row", int(n));
            if (!(a.info == b.info) || bool(a.bounds) != bool(b.bounds) || a.fine != b.fine) continue;
            same(reinterpret_cast<std::uintptr_t>(b.data) % 16 == 0, "mesh alignment", int(n));
            const auto boxes = !a.bounds ? 0 : visibility::count(a.info.indices) + (a.fine ? visibility::fineCount(a.info.indices) : 0);
            same(!boxes || !std::memcmp(a.bounds, b.bounds, boxes * sizeof *a.bounds), "boxes", int(n));
            for (const auto& run : runs(a.info))
                same(!run.bytes || !std::memcmp(static_cast<const std::byte*>(a.data) + run.at, static_cast<const std::byte*>(b.data) + run.at, run.bytes), run.name, int(n));
        }
        for (unsigned n = 0; n < model.imageCount; ++n) {
            const auto* slot = Renderer::lookup(other.renderer->textures, there.images[n].handle.value);
            if (!slot || there.images[n].id != model.images[n].id) { same(false, "image handle", int(n)); continue; }
            const auto& a = texture(n); const auto& b = slot->payload;
            const auto& x = a.value; const auto& y = b.value;
            same(x.size == y.size && x.maxLevel == y.maxLevel && x.width == y.width && x.height == y.height && x.param == y.param &&
                 x.minLevel == y.minLevel && x.lodBias == y.lodBias && x.fmt == y.fmt, "image header", int(n));
            same(reinterpret_cast<std::uintptr_t>(y.data) % 128 == 0, "image alignment", int(n));
            same(a.bytes == b.bytes && !std::memcmp(x.data, y.data, a.bytes), "texels", int(n));
        }
        for (unsigned n = 0; n < model.materialCount; ++n) {
            const auto* a = Renderer::lookup(renderer->materials, model.materials[n].handle.value);
            const auto* b = Renderer::lookup(other.renderer->materials, there.materials[n].handle.value);
            same(a && b && there.materials[n].id == model.materials[n].id && sameMaterial(a->payload, b->payload), "material", int(n));
        }
        const auto& a = renderer->stats; const auto& b = other.renderer->stats;
        same(a.meshBytes == b.meshBytes && a.textureBytes == b.textureBytes && a.meshBytesBeforePacking == b.meshBytesBeforePacking, "renderer totals");
        return found;
    }

    // This model against its ready one, handed to another store as a reader
    // hands it over: every difference, and whether its one block of linear
    // memory lives until the picture after its last instance and no longer.
    std::vector<std::string> adopted(const CookedParts& ready) const {
        const auto before = nativeMock::allocations.size();
        std::vector<std::string> found;
        {
            ModelCook other;
            other.source = source;
            other.start("no banks");
            const auto blocks = [&] { return nativeMock::allocations.size(); };
            const auto started = blocks();
            const auto linear = cooked::linearBytes(ready.cpu);
            std::span<std::byte> cpu{static_cast<std::byte*>(std::malloc(ready.cpu.size())), ready.cpu.size()};
            std::span<std::byte> gpu{static_cast<std::byte*>(linearMemAlign(ready.gpu.size(), cooked::imageAlignment)), ready.gpu.size()};
            std::memcpy(cpu.data(), ready.cpu.data(), cpu.size()); std::memcpy(gpu.data(), ready.gpu.data(), gpu.size());
            if (linear != gpu.size()) found.push_back("wrong linear memory asked for");
            if (!other.store->adopt(source, cpu, gpu)) {
                found.push_back(other.refusal());
                std::free(cpu.data()); linearFree(gpu.data());
            } else if (!other.bind()) found.push_back("not found by its instance: " + other.refusal());
            else {
                for (auto& what : differences(other)) found.push_back(std::move(what));
                if (blocks() != started + 1) found.push_back("not one block");
                const auto flushed = nativeMock::published.find(gpu.data());
                if (flushed == nativeMock::published.end() || flushed->second != gpu.size()) found.push_back("not flushed whole");
                C3D_RenderTarget target{{reinterpret_cast<void*>(1), 240, 400, reinterpret_cast<void*>(2)}};
                if (!other.store->forget(&other.instance) || !other.store->empty() || blocks() != started + 1) found.push_back("freed before the picture ended");
                if (!other.renderer->begin(&target) || blocks() != started) found.push_back("kept after the picture ended");
                if (other.renderer->end()) nativeMock::complete();
            }
        }
        if (nativeMock::allocations.size() != before) found.push_back("linear memory lost");
        return found;
    }

    const Renderer::Mesh& mesh(unsigned n) const { return Renderer::lookup(renderer->meshes, asset->model.meshes[n].handle.value)->payload; }
    const Renderer::Texture& texture(unsigned n) const { return Renderer::lookup(renderer->textures, asset->model.images[n].handle.value)->payload; }
    // A mesh in memory: what lies between two runs is nobody's.
    struct Run { const char* name; std::size_t at, bytes; };
    static std::array<Run, 4> runs(const GeometryInfo& g) {
        const auto indices = align16(std::size_t(g.vertices) * sizeof(Vertex)), levels = indices + align16(std::size_t(g.indices) * 2), motion = levels + g.levelBytes;
        return {{{"vertices", 0, std::size_t(g.vertices) * sizeof(Vertex)}, {"triangles", indices, std::size_t(g.indices) * 2},
                 {"levels", levels, g.levelBytes}, {"motion", motion, g.bytes - motion}}};
    }

private:
    static void clear(void* value, std::initializer_list<unsigned> padding) {
        for (const auto n : padding) static_cast<std::byte*>(value)[n] = {};
    }
    static bool sameRow(const DeformedMesh& x, const DeformedMesh& y) {
        const auto& a = x.map; const auto& b = y.map;
        const auto indices = [&](const std::uint16_t* p, const std::uint16_t* q) { return bool(p) == bool(q) && (!p || !std::memcmp(p, q, a.vertices * sizeof *p)); };
        return a.id == b.id && a.vertices == b.vertices && a.positionCount == b.positionCount && a.normalCount == b.normalCount &&
               indices(a.positions, b.positions) && indices(a.normals, b.normals) && !y.source && !y.picture && !y.stream.data && !y.stream.inputs;
    }
    // The combiner words, the fog table and the draw state lie before `added`;
    // a SignedStage ends in a byte of padding.
    static bool sameMaterial(const Renderer::Prepared& a, const Renderer::Prepared& b) {
        for (unsigned n = 0; n < a.added.size(); ++n) {
            const auto& x = a.added[n]; const auto& y = b.added[n];
            if (std::bit_cast<std::uint16_t>(x.rgb) != std::bit_cast<std::uint16_t>(y.rgb) ||
                std::bit_cast<std::uint16_t>(x.alpha) != std::bit_cast<std::uint16_t>(y.alpha) || x.otherForms != y.otherForms) return false;
        }
        constexpr auto from = offsetof(Renderer::Prepared, state); // Behind the number each one has of its own.
        return !std::memcmp(reinterpret_cast<const char*>(&a) + from, reinterpret_cast<const char*>(&b) + from, offsetof(Renderer::Prepared, added) - from);
    }
};
}
