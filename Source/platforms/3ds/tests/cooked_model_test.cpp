// Ready models (native/cooked_model.hpp) of the made-up packs of
// Tools/3ds/test_cooked_model.py: what the Mac writes, what the console makes
// of it, every damaged byte, and every refusal with nothing left behind.
#include "../../../../Tools/3ds/model_cook.hpp"
#include "native/face_light.hpp"
#include "native/face_source.hpp"
#include "data_fixture.hpp"
#include "shader_blobs.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>


using namespace dusk::pica;
const std::uint8_t* broughtBank{};
extern "C" bool duskChangedBank(const std::uint8_t* sha256) { return broughtBank && !std::memcmp(sha256, broughtBank, 32); }
namespace {
SourceIdentity identityOf(const char* path) {
    SourceIdentity source;
    assert(identifySource(ModelCook::fileBytes(path), source));
    return source;
}
// The two parts in memory of the kinds the console reads them into.
struct InMemory {
    std::span<std::byte> cpu, gpu;
    explicit InMemory(const CookedParts& parts):
        cpu(static_cast<std::byte*>(std::malloc(parts.cpu.size())), parts.cpu.size()),
        gpu(static_cast<std::byte*>(linearMemAlign(parts.gpu.size(), cooked::imageAlignment)), parts.gpu.size()) {
        std::memcpy(cpu.data(), parts.cpu.data(), cpu.size());
        std::memcpy(gpu.data(), parts.gpu.data(), gpu.size());
    }
    void free() { std::free(cpu.data()); linearFree(gpu.data()); }
};
// A renderer with its draw and asset store, and the one binding of a test.
struct Console {
    std::unique_ptr<Renderer> renderer = std::make_unique<Renderer>();
    std::unique_ptr<GameDraw> draw = std::make_unique<GameDraw>();
    std::unique_ptr<GameAssets> store = std::make_unique<GameAssets>();
    std::size_t blocks{}, textures{};
    int instance{};
    explicit Console(const Limits& limits = {}, const char* banks = "no banks") {
        assert(renderer->initialize(limits) && draw->initialize(*renderer) && store->initialize(*renderer, *draw, banks));
        store->readyModels = shelfModels;
        blocks = nativeMock::allocations.size(); textures = renderer->statistics().textureBytes;
    }
    ~Console() { assert(store->forget(&instance)); store->dropRetained(); assert(renderer->releaseAfterContextDestroyed()); }
    bool bind(const SourceIdentity& source, unsigned inputs = 63, const FogParameters* fog = &ModelCook::liveFog) {
        return store->bind(&instance, source, +[](const void*, const UniformBinding&, DrawUniforms&, void*) noexcept { return false; }, nullptr, inputs, fog);
    }
    void nothingLeft() {
        assert(store->empty() && draw->empty() && nativeMock::allocations.size() == blocks);
        assert(!renderer->statistics().meshBytes && renderer->statistics().textureBytes == textures);
    }
    void refuses(const SourceIdentity& source, GameAssetError asset, Error admission = Error::none, unsigned inputs = 63) {
        assert(!bind(source, inputs) && store->error() == asset && store->admissionError() == admission);
        nothingLeft();
    }
    void picture() {
        C3D_RenderTarget target{{reinterpret_cast<void*>(1), 240, 400, reinterpret_cast<void*>(2)}};
        assert(renderer->begin(&target) && renderer->end());
        nativeMock::complete();
        store->advance();
    }
};
// The triangles of a list, each from its lowest corner: the order may change,
// the winding may not.
std::vector<std::array<std::uint16_t, 3>> triangles(const std::byte* data, unsigned indices) {
    std::vector<std::array<std::uint16_t, 3>> out(indices / 3);
    std::memcpy(out.data(), data, indices * 2);
    for (auto& t : out) std::rotate(t.begin(), std::min_element(t.begin(), t.end()), t.end());
    return out;
}
// A bank's vertices, motion and triangles, found again in its ready model.
void sameMeshes(const AssetPack& bank, const CookedParts& parts, const cooked::Ready& ready) {
    for (unsigned n = 0; n < ready.header().meshes; ++n) {
        const auto& m = ready.meshes[n];
        const auto id = ready.tables.meshes[n].id;
        MeshView view;
        assert(bank.meshes.mesh(id, view) == PackError::none && m.vertices * sizeof(Vertex) == view.vertices.size() && m.indices * 2u == view.indices.size());
        const auto runs = ModelCook::runs(cooked::geometry(m));
        const auto* base = parts.gpu.data() + m.offset;
        assert(!std::memcmp(base, view.vertices.data(), view.vertices.size()) && runs[3].bytes == view.motion.size());
        assert(view.motion.empty() || !std::memcmp(base + runs[3].at, view.motion.data(), view.motion.size()));
        const auto fewer = bank.levels.find(id).run;
        assert(runs[2].bytes == fewer.size() && fewer.empty() == (id != 1 && id != 3) && (fewer.empty() || !std::memcmp(base + runs[2].at, fewer.data(), fewer.size())));
        auto before = triangles(view.indices.data(), m.indices), after = triangles(base + runs[1].at, m.indices);
        // Blended (2, 3), short (5) and moving (6) meshes keep the pack's
        // order; the large opaque one does not.
        if (id == 1) assert(before != after);
        else if (id == 2 || id == 3 || id > 4) assert(before == after);
        std::sort(before.begin(), before.end()); std::sort(after.begin(), after.end());
        assert(before == after);
    }
}

// Damages one byte after another: each is refused or seen as a difference,
// but for those that say nothing: zeros by definition, padding, places for
// handles, and the combiner stages after a material's last.
struct Damage { unsigned seen{}, quiet{}; };
Damage damage(const ModelCook& pack, const CookedParts& parts) {
    Damage count;
    auto bad = parts;
    const cooked::Ready ready(bad.cpu.data());
    const auto& h = ready.header();
    const cooked::Layout at(h);
    const auto silent = [&](unsigned n) {
        const auto in = [&](unsigned table, unsigned end, unsigned each, std::initializer_list<unsigned> bytes) {
            return n >= table && n < end && std::find(bytes.begin(), bytes.end(), (n - table) % each) != bytes.end();
        };
        if (n >= at.materialStates && n < at.deform) {
            const auto of = (n - at.materialStates) % sizeof(cooked::MaterialState), material = (n - at.materialStates) / sizeof(cooked::MaterialState);
            if (of < 6 * sizeof(Stage) && of / sizeof(Stage) >= pack.states[material].stageCount) return true;
            if (of < 6 * sizeof(Stage)) return of % sizeof(Stage) == 14 || of % sizeof(Stage) == 15 || of % sizeof(Stage) >= 26;
            if (of == offsetof(Material, fogAfter)) return fogRoute(pack.states[material]) == FogRoute::overlay;
        }
        return in(at.uniforms, at.shapes, 56, {55}) || in(at.meshes, at.boxes, 8, {4, 5, 6, 7}) || in(at.parts, at.patternUnits, 48, {17, 27, 37}) ||
               in(at.patternChoices, at.flags, 12, {9}) || (n >= at.flags + 5u * h.slots && n < at.resident) ||
               in(at.imageRecords, at.materialStates, 12, {10, 11}) || in(at.materialStates, at.deform, 212, {193, 194, 195});
    };
    for (unsigned n = 0; n < parts.cpu.size(); n += n >= at.boxes && n < at.parts ? 37 : 1) {
        bad.cpu[n] ^= std::byte{1};
        const bool seen = !pack.adopted(bad).empty();
        if (seen == silent(n)) { std::printf("CPU byte %u of %zu: seen %d\n", n, parts.cpu.size(), seen); std::abort(); }
        bad.cpu[n] = parts.cpu[n];
        ++(seen ? count.seen : count.quiet);
    }
    const auto texel = [&](std::size_t n) {
        bad.gpu[n] ^= std::byte{1};
        assert(pack.adopted(bad).size() == 1);
        bad.gpu[n] = parts.gpu[n]; ++count.seen;
    };
    for (const auto& i : ready.images) for (const unsigned n : {i.offset, i.offset + unsigned(textureBytes(cooked::texture(i))) - 1}) texel(n);
    for (const auto& m : ready.meshes) for (const auto& run : ModelCook::runs(cooked::geometry(m)))
        if (run.bytes) for (const auto n : {run.at, run.at + run.bytes - 1}) texel(m.offset + n);
    return count;
}
// A number that a table read or the PICA would follow out of the two parts is
// refused by open(), before anything follows it.
template<class F> void refused(CookedParts parts, const SourceIdentity& source, F change, int line = __builtin_LINE()) {
    cooked::Ready ready(parts.cpu.data()), out;
    change(ready, *reinterpret_cast<cooked::Header*>(parts.cpu.data()));
    if (cooked::open(parts.cpu.data(), parts.cpu.size(), parts.gpu.size(), source, out)) { std::printf("Line %d: opened\n", line); std::abort(); }
}
}

int main(int argc, char** argv) {
    assert(argc == 5 && cooked::flagsInPlace());
    const std::string banks = argv[1];
    const auto source = identityOf(argv[2]), face = identityOf(argv[3]), wrong = identityOf(argv[4]);
    const auto bankOf = [&](const SourceIdentity& of) { return ModelCook::fileBytes(banks + '/' + ModelCook::keyOf(of) + ".dna"); };
    Damage all;

    std::uint32_t written = 0;

    // A scene model: every table but the deformation map.
    ModelCook pack;
    pack.load(banks, source);
    const auto parts = pack.parts();
    {
        auto copy = parts;
        cooked::Ready ready;
        assert(cooked::open(copy.cpu.data(), copy.cpu.size(), copy.gpu.size(), source, ready));
        const auto packed = bankOf(source);
        AssetPack bank;
        assert(AssetPack::open(packed, source, bank) == PackError::none);
        const auto& h = ready.header();
        assert(h.parts == 9 && h.slots == 9 && h.meshes == 6 && h.materials == 8 && h.images == 8 && !h.deformBytes && h.needsDepth);
        assert(h.inputs == (poseInput | texgenInput | fogInput | colorInput));
        sameMeshes(bank, parts, ready);
        for (unsigned n = 0; n < h.meshes; ++n) {
            const auto& m = ready.meshes[n];
            const auto id = ready.tables.meshes[n].id;
            // One box per 96 triangles' corners, and per 24 from 384 on; none for a posed or moving mesh.
            assert(cooked::boxesOf(m) == (id <= 2 ? 12u + 48u : id == 3 ? 1u : 0u) && m.fine == (id <= 2) && (m.motionWidth == 64) == (id == 6) && m.rigidFirst == (id != 4));
        }
        constexpr TextureFormat stored[]{TextureFormat::rgba8, TextureFormat::rgba8, TextureFormat::rgb565, TextureFormat::la8, TextureFormat::l8, TextureFormat::rgba8, TextureFormat::etc1, TextureFormat::etc1};
        for (unsigned n = 0; n < h.images; ++n) {
            const auto id = ready.tables.images[n].id;
            TextureView view;
            assert(bank.images.image(id, view) == PackError::none && ready.images[n].format == stored[id - 1] && ready.images[n].levels == view.image.mipLevels);
            const auto* texels = copy.gpu.data() + ready.images[n].offset;
            if (id > 2) assert(!std::memcmp(texels, view.payload.data(), view.payload.size()));
            else { // the skin and the eye, from the file's own texels
                auto* own = portrait::cache.rgba(source, id, 16, 16);
                assert(own && !std::memcmp(texels, own, 16 * 16 * 4));
                std::free(own);
            }
        }
        for (unsigned n = 0; n < h.slots; ++n) {
            const auto& u = ready.tables.uniforms[n];
            const auto& p = ready.tables.parts[n];
            assert(face_light::enabled(ready.tables.uniformTextures[n]) == (n == 0) && ready.tables.shapes[n] == bank.shapes[n]);
            assert(u.independentNormals == (n != 3 && n != 4) && u.repeats == (n == 4) && u.pass == (n == 8));
            assert(u.paletteCount == (n == 2 ? 12u : n == 3 || n == 4 ? 2u : 1u) && u.posedNormals == (n == 2));
            // The even alpha of material 2, and the pass that only adds.
            assert(p.solid == (n == 1 ? opaqueAlpha : n == 8 ? 254 : 0));
            // The parts of materials 3 and 7, and the number + 1 each shows at rest.
            assert(p.pattern == (n == 2 ? 1 : n == 7 ? 2 : 0) && u.pattern == (n == 2 ? 4 : n == 7 ? 7 : 0));
        }
        const auto units = ready.tables.patternUnits;
        const auto choices = ready.tables.patternChoices;
        const auto shows = [&](unsigned n, unsigned number, unsigned image) { return choices[n].number == number && ready.tables.images[choices[n].image].id == image; };
        assert(units.size() == 2 && units[0].unit == 1 && !units[0].first && units[0].count == 2 && !units[1].unit && units[1].first == 2 && units[1].count == 1);
        assert(choices.size() == 3 && shows(0, 4, 5) && shows(1, 7, 8) && shows(2, 7, 8) && choices[1].sampler.wrapT == Wrap::mirror && choices[1].sampler.lastLevel == 1);
        const auto state = [&](unsigned n) { Material m; cooked::restore(ready.materials[n], m); return m; };
        assert(state(6).alphaTestDepthOnly && !state(6).laterPass && state(7).laterPass && state(7).fogBlack && !state(7).alphaTestDepthOnly);
    }
    const auto differences = pack.adopted(parts);
    for (const auto& what : differences) std::printf("difference: %s\n", what.c_str());
    assert(differences.empty());
    written = crc32(parts.cpu, parts.gpu);
    all = damage(pack, parts);
    refused(parts, source, [](auto& r, auto& h) { r.tables.parts[8].mesh = h.meshes; });
    refused(parts, source, [](auto& r, auto& h) { r.tables.parts[8].material = h.materials; });
    refused(parts, source, [](auto& r, auto& h) { r.tables.parts[8].uniform = h.slots; });
    refused(parts, source, [](auto& r, auto& h) { r.tables.parts[8].images[2] = h.images; });
    refused(parts, source, [](auto& r, auto&) { r.tables.parts[0].samplers[0].lastLevel = 1; }); // An image of one level.
    refused(parts, source, [](auto& r, auto&) { r.tables.parts[0].samplers[2].wrapS = static_cast<Wrap>(4); });
    refused(parts, source, [](auto& r, auto&) { r.tables.parts[8].pattern = 3; });
    refused(parts, source, [](auto& r, auto&) { r.tables.parts[8].pattern = 1; }); // Its program has no texture there.
    refused(parts, source, [](auto& r, auto&) { r.tables.patternUnits[0].unit = 3; });
    refused(parts, source, [](auto& r, auto&) { r.tables.patternUnits[1].count = 0; });
    refused(parts, source, [](auto& r, auto&) { r.tables.patternUnits[1].count = 2; });
    refused(parts, source, [](auto& r, auto&) { r.tables.patternUnits[0].first = 65535; });
    refused(parts, source, [](auto& r, auto& h) { r.tables.patternChoices[2].image = h.images; });
    refused(parts, source, [](auto& r, auto&) { r.tables.patternChoices[0].sampler.lastLevel = 1; }); // An image of one level.
    refused(parts, source, [](auto& r, auto& h) { r.images[0].offset = h.gpuBytes; });
    refused(parts, source, [](auto& r, auto&) { r.images[1].offset += 16; });
    refused(parts, source, [](auto& r, auto&) { r.images[0].width = r.images[0].height = 1024; });
    refused(parts, source, [](auto& r, auto&) { r.images[0].width = 24; });
    refused(parts, source, [](auto& r, auto& h) { r.meshes[0].offset = h.gpuBytes + 16; });
    refused(parts, source, [](auto& r, auto&) { r.meshes[1].offset += 8; });
    refused(parts, source, [](auto& r, auto& h) { r.meshes[h.meshes - 1].vertices = 65536; });
    refused(parts, source, [](auto& r, auto& h) { r.meshes[h.meshes - 1].indices = 65535; });
    refused(parts, source, [](auto& r, auto&) { --r.meshes[0].indices; }); // No whole triangles.
    for (const std::uint16_t width : {16, 33, 512}) refused(parts, source, [&](auto& r, auto&) { r.meshes[0].motionWidth = width; });
    refused(parts, source, [](auto& r, auto&) { r.meshes[0].levelBytes += 8; });
    refused(parts, source, [](auto& r, auto& h) { r.meshes[0].levelBytes = h.gpuBytes; });
    refused(parts, source, [](auto& r, auto& h) { auto& m = r.meshes[h.meshes - 1]; m.levelBytes = 16; m.indices -= 6; }); // The moving one.
    refused(parts, source, [](auto& r, auto&) { r.meshes[0].fine = false; }); // Boxes left for the next mesh.
    refused(parts, source, [](auto& r, auto&) { r.meshes[0].deformed = true; }); // There is no map.
    refused(parts, source, [](auto&, auto& h) { ++h.boxes; });
    refused(parts, source, [](auto&, auto& h) { h.boxes += 1u << 29; }); // Wraps to the same size.
    refused(parts, source, [](auto&, auto& h) { h.facePatterns = 255; });
    refused(parts, source, [](auto& r, auto&) { r.materials[0][offsetof(Material, stageCount)] = std::byte{7}; });

    // A face whose vertices the game moves: its bank's map, whole.
    {
        ModelCook moved;
        moved.load(banks, face);
        const auto cooked = moved.parts();
        auto copy = cooked;
        cooked::Ready ready;
        assert(cooked::open(copy.cpu.data(), copy.cpu.size(), copy.gpu.size(), face, ready));
        const auto packed = bankOf(face);
        AssetPack bank;
        assert(AssetPack::open(packed, face, bank) == PackError::none);
        assert(ready.header().meshes == 2 && ready.header().boxes == 0 && !ready.header().images && std::ranges::equal(ready.deform, bank.deform.data()));
        assert(ready.meshes[0].deformed && ready.meshes[1].deformed && ready.map.mesh(0).positions[0] == 17 && ready.map.mesh(1).normals[3] == 8);
        sameMeshes(bank, cooked, ready);
        assert(moved.adopted(cooked).empty());
        written = written * 31 + crc32(cooked.cpu, cooked.gpu);
        const auto count = damage(moved, cooked);
        refused(cooked, face, [](auto& r, auto&) { r.meshes[1].deformed = false; });
        refused(cooked, face, [](auto& r, auto&) { r.meshes[1].motionWidth = 32; });
        refused(cooked, face, [](auto& r, auto&) { --r.meshes[1].vertices; });
        refused(cooked, face, [](auto& r, auto&) { ++r.tables.meshes[1].id; }); // The map has no such mesh.
        refused(cooked, face, [](auto& r, auto&) { r.deform[0] ^= std::byte{1}; });
        all.seen += count.seen; all.quiet += count.quiet;
    }

    // The same packs must give the same bytes for as long as the version stays:
    // the console reads the models on a card by that number alone.
    if (written != 0x11ceb5d7) {
        std::printf("Version %u writes other bytes than before (sum %08x). Raise cooked::version, then put the new sum here.\n", cooked::version, written);
        return 1;
    }

    // Refusals: no block, slot or byte count stays behind.
    const auto shelved = [&] { shelf = {{source, parts}}; };
    const auto header = [&](unsigned at, std::uint32_t value) { std::memcpy(shelf[0].parts.cpu.data() + at, &value, 4); };
    shelved();
    {
        Console console;
        auto other = source; other.sha256[0] ^= 1;
        console.refuses(other, GameAssetError::missing);
        other = source; ++other.bytes;
        console.refuses(other, GameAssetError::pack);
        for (const auto version : {cooked::version - 1, cooked::version + 1}) { header(4, version); console.refuses(source, GameAssetError::pack); }
        shelved(); shelf[0].parts.cpu.resize(parts.cpu.size() - 4); console.refuses(source, GameAssetError::pack);
        shelved(); shelf[0].parts.gpu.resize(parts.gpu.size() - 1); console.refuses(source, GameAssetError::pack);
        shelved(); shelfReadFails = true; console.refuses(source, GameAssetError::io); shelfReadFails = false;
        console.refuses(source, GameAssetError::inputs, Error::none, poseInput | texgenInput);
        nativeMock::failPublicationAt = nativeMock::publicationCalls + 1;
        console.refuses(source, GameAssetError::backend, Error::publication);
        nativeMock::failPublicationAt = 0;
        // No linear memory: nothing more is read in this picture.
        nativeMock::failAllocationAt = nativeMock::allocationCalls + 1;
        console.refuses(source, GameAssetError::backend, Error::allocation);
        nativeMock::failAllocationAt = 0;
        const auto calls = nativeMock::allocationCalls;
        console.refuses(source, GameAssetError::budget);
        assert(console.store->memoryRefusals == 1 && nativeMock::allocationCalls == calls);
        console.picture();
        const auto flushed = nativeMock::publicationCalls;
        assert(console.bind(source) && nativeMock::allocationCalls == calls + 1 && nativeMock::publicationCalls == flushed + 1);
        assert(console.renderer->statistics().meshBytes + console.renderer->statistics().textureBytes - console.textures <= parts.gpu.size());
    }
    {   // A renderer with too few bytes, then one with too few handles.
        Console console({.meshBytes = 40u << 10});
        console.refuses(source, GameAssetError::backend, Error::budget);
        assert(!std::strcmp(console.renderer->resourceFailure(), "Mesh bytes"));
    }
    {
        Console console;
        std::vector<MaterialHandle> taken;
        while (const auto handle = console.renderer->createMaterial(Material::vertexColor())) taken.push_back(handle);
        for (unsigned n = 0; n < 7; ++n) { assert(console.renderer->release(taken.back())); taken.pop_back(); }
        console.picture();
        console.refuses(source, GameAssetError::backend, Error::budget);
        assert(!std::strcmp(console.renderer->resourceFailure(), "Material handles"));
        assert(console.renderer->release(taken.back()));
        console.picture();
        assert(console.bind(source));
    }

    // A model handed over already read. A refusal leaves it with the caller.
    {
        Console console;
        InMemory model(parts);
        assert(cooked::linearBytes(model.cpu) == model.gpu.size() && !cooked::linearBytes(model.cpu.first(8)));
        const auto keeps = [&](GameAssetError why, std::span<std::byte> cpu, std::span<std::byte> gpu) {
            assert(!console.store->adopt(source, cpu, gpu) && console.store->error() == why);
        };
        model.cpu[4] ^= std::byte{1};
        assert(!cooked::linearBytes(model.cpu));
        keeps(GameAssetError::pack, model.cpu, model.gpu);
        model.cpu[4] ^= std::byte{1};
        keeps(GameAssetError::pack, model.cpu, model.gpu.subspan(16));
        nativeMock::failPublicationAt = nativeMock::publicationCalls + 1;
        keeps(GameAssetError::backend, model.cpu, model.gpu);
        nativeMock::failPublicationAt = 0;
        auto calls = nativeMock::allocationCalls;
        const auto flushed = nativeMock::publicationCalls;
        assert(console.store->adopt(source, model.cpu, model.gpu) && console.store->retainedCount() == 1);
        assert(nativeMock::allocationCalls == calls && nativeMock::publicationCalls == flushed + 1);
        InMemory again(parts);
        keeps(GameAssetError::identity, again.cpu, again.gpu);
        again.free();
        // Its first instance finds it, with nothing to read.
        shelf.clear();
        calls = nativeMock::allocationCalls;
        assert(console.bind(source) && !console.store->retainedCount() && nativeMock::allocationCalls == calls);
    }

    // A model that no ready one exists of comes from its bank, as ever: here in
    // the slots that a ready one left. A second instance takes what is there.
    {
        Console console({}, banks.c_str());
        shelved();
        assert(console.bind(source) && nativeMock::allocations.size() == console.blocks + 1);
        assert(console.store->forget(&console.instance));
        console.picture(); console.nothingLeft();
        shelf.clear();
        assert(console.bind(source) && nativeMock::allocations.size() == console.blocks + 14);
        shelved();
        int second{};
        assert(console.store->bind(&second, source, +[](const void*, const UniformBinding&, DrawUniforms&, void*) noexcept { return false; }, nullptr, 63, &ModelCook::liveFog));
        assert(nativeMock::allocations.size() == console.blocks + 14);
        assert(console.store->forget(&second) && console.store->forget(&console.instance));
        console.picture(); console.nothingLeft();
    }
    {   // Levels of another mesh than their own: their list could name vertices this one has not.
        Console console({}, banks.c_str());
        shelf.clear();
        console.refuses(wrong, GameAssetError::backend, Error::invalidAsset);
    }
    {   // A game without a folder of banks has the ready models alone.
        Console console({}, nullptr);
        shelf.clear();
        console.refuses(source, GameAssetError::missing);
        shelved();
        assert(console.bind(source));
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    for (const bool brought : {false, true}) { // The bank a console test brings goes before the ready model.
        broughtBank = brought ? source.sha256.data() : face.sha256.data();
        Console console({}, banks.c_str());
        assert(console.bind(source) && nativeMock::allocations.size() == console.blocks + (brought ? 14 : 1));
    }
    broughtBank = nullptr;
#endif
    {   // Out of data.twilight itself, if its models are of this version.
        namespace data = dusk::native::data;
        const auto path = banks + "/data.twilight";
        const auto bytes = [](const std::vector<std::byte>& of) { const auto* p = reinterpret_cast<const unsigned char*>(of.data()); return fixture::Bytes(p, p + of.size()); };
        fixture::DataFile file;
        file.model(source.sha256, source.bytes, bytes(parts.cpu), bytes(parts.gpu));
        for (const auto version : {cooked::version - 1, cooked::version + 1, cooked::version}) {
            file.modelVersion = version;
            file.save(path);
            assert(data::open(path.c_str()) == data::Status::ready);
            const char* why = game::useReadyModels();
            assert(!why == (version == cooked::version));
            if (why) assert(std::strstr(why, ("data.twilight has models of version " + std::to_string(version) + ",\n").c_str()) == why && std::strstr(why, ("reads version " + std::to_string(cooked::version) + ".\n").c_str()) &&
                            std::strstr(why, version < cooked::version ? "The file is older" : "The game is older"));
            if (why) { data::close(); continue; }
            Console console({}, nullptr);
            console.store->readyModels = {data::findModel, data::readModel};
            console.refuses(face, GameAssetError::missing);
            assert(console.bind(source));
        }
        data::close();
    }
    {   // The identity in a model's header, and what a model is with its stage's images.
        namespace data = dusk::native::data;
        const auto path = banks + "/tags.twilight";
        const auto model = [](char kind, const char* disc) {
            std::vector<std::byte> out(96, std::byte{0x37});
            std::memcpy(out.data(), "J3D2bmd3\0\0\0\x60\0\0\0\1", 16); std::memcpy(out.data() + 16, disc, 4);
            std::fill_n(out.begin() + 20, 8, std::byte{0xff}); out[7] = std::byte(kind);
            return out;
        };
        const auto identity = [](std::span<const std::byte> bytes, bool tagged) {
            const auto before = knownSources;
            SourceIdentity out;
            assert(identifySource(bytes, out) && out.bytes == 96);
            assert(knownSources.tags == before.tags + tagged && knownSources.hashes == before.hashes + !tagged);
            return out;
        };
        knownSources = {};
        const auto disc = model('3', "SVR3"), old = model('2', "SVR2");
        const auto first = identity(disc, false), second = identity(old, false);
        assert(first.sha256 == sha256(disc) && second.sha256 == sha256(old) && first != second);
        auto staged = first; staged.sha256[0] ^= 1;
        fixture::DataFile file;
        file.modelVersion = cooked::version;
        for (const auto& s : {first, second, staged}) file.sourceOnly(s.sha256, 96);
        file.variant(first.sha256, 4, staged.sha256);
        file.save(path);
        assert(data::open(path.c_str()) == data::Status::ready && !game::useReadyModels() && !knownSources.tags);
        for (const auto& [bytes, is] : {std::pair{disc, first}, std::pair{old, second}}) {
            assert(identity(bytes, false) == is); // The disc without a tag.
            auto own = bytes; fixture::tag(own.data(), data::numberOf(is.sha256), is.sha256);
            own.back() = std::byte{1}; // Not hashed: the tag is what counts.
            assert(identity(own, true) == is);
            for (const auto& [number, sha] : {std::pair{3u, is.sha256}, std::pair{data::numberOf(is.sha256), staged.sha256}, std::pair{data::numberOf(staged.sha256), is.sha256}}) {
                auto other = bytes; fixture::tag(other.data(), number, sha);
                assert(identity(other, false) == is); // Of another file: hashed as on the disc.
            }
        }
        auto of = first;
        assert(!knownSources.staged(of, 5) && of == first && knownSources.staged(of, 4) && of == staged && !knownSources.staged(of, 4) && of == staged);
        of.sha256[1] ^= 1;
        assert(!knownSources.staged(of, 4));
        data::close();
    }
    std::printf("PASS ready models: %zu CPU and %zu GPU bytes adopted with no difference; %u damaged bytes seen, %u that say nothing; refusals leave nothing behind\n",
                parts.cpu.size(), parts.gpu.size(), all.seen, all.quiet);
}
