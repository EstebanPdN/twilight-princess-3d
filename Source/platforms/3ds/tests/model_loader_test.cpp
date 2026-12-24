// The loader of ready models (native/model_loader.hpp) with the game's own
// asset store and renderer: a small data.twilight on the disk, the loader's
// threads or the test in their place, and every way a read can end.
#undef NDEBUG
#include "native/cooked_model.hpp"
#include "native/game_assets.hpp"
#include "native/model_loader.hpp"
#include "native/model_requests.hpp"
#include "data_fixture.hpp"
#include "shader_blobs.hpp"
#include <cassert>
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <thread>
#include <utility>
#if defined(__has_feature) && __has_feature(address_sanitizer)
#include <sanitizer/allocator_interface.h>
#else
static std::size_t __sanitizer_get_current_allocated_bytes() { return 0; } // The thread sanitizer's count is not exact.
#endif

using namespace dusk::pica;
namespace data = dusk::native::data;
extern "C" bool duskChangedBank(const std::uint8_t*) { return false; }

namespace dusk::pica {
struct ModelCook { // A friend of the store's models.
    static std::span<const unseen::Box> boxes(const GameAssets& store, const SourceIdentity& source, unsigned mesh) { return store.find(source)->model.bounds.of(mesh); }
};
}
namespace dusk::pica::models {
struct LoaderTest {
    Loader& of;
    // The test reads, one model at a time, instead of the threads.
    void still() { of.readers[Loader::far].loader = &of; }
    bool read(Need least = Need::none) {
        auto* job = of.pick(least);
        if (job) of.run(*job);
        return job;
    }
    // Whether that reader was called since the last time.
    bool rang(bool near) { return std::exchange(of.readers[near ? Loader::near : Loader::far].rung, false); }
    bool threads() const { return of.readers[Loader::far].thread.joinable() && of.readers[Loader::near].thread.joinable(); }
    void refuseThreads() { of.refused = true; }
    unsigned waiting() const { unsigned n = 0; for (const auto& j : of.jobs) n += j.row && j.state.load() < Loader::Job::done; return n; }
    unsigned held() const { unsigned n = 0; for (const auto& j : of.jobs) n += j.row != nullptr; return n; }
    const Row& row(unsigned n) const { return of.queue.rows[n]; }
    const Queue& queue() const { return of.queue; }
};
}
using dusk::pica::models::LoaderTest;
using dusk::pica::models::Need;
using dusk::pica::models::Place;
using dusk::pica::models::Queue;

namespace {
constexpr std::uint32_t KiB = 1u << 10, MiB = 1u << 20;

// ---- Models ---------------------------------------------------------------
// One triangle and one material in as much linear memory as the test wants.
struct Made {
    SourceIdentity source;
    std::vector<std::byte> cpu, gpu;
    unsigned meshes = 1; // Each with a material of its own.
};
SourceIdentity named(unsigned n) {
    SourceIdentity source{{}, 1000 + n};
    std::mt19937 random(n * 7919 + 1);
    for (auto& b : source.sha256) b = std::uint8_t(random());
    source.sha256[0] = std::uint8_t(n >> 8); source.sha256[1] = std::uint8_t(n); // In the file's order.
    return source;
}
Made make(unsigned n, std::uint32_t bytes, unsigned meshes = 1) {
    assert(bytes >= 208); // Three vertices and their indices.
    Made out{named(n), {}, {}, meshes};
    cooked::Header h;
    h.magic = cooked::magic; h.version = cooked::version; h.gpuBytes = bytes; h.source = out.source;
    h.parts = h.slots = h.meshes = h.materials = std::uint16_t(meshes);
    h.cpuBytes = cooked::Layout(h).end;
    out.cpu.resize(h.cpuBytes); out.gpu.resize(bytes);
    std::memcpy(out.cpu.data(), &h, sizeof h);
    cooked::Ready ready(out.cpu.data());
    const auto material = Material::vertexColor();
    for (unsigned m = 0; m < meshes; ++m) {
        ready.tables.uniforms[m] = {.material = m + 1};
        ready.tables.parts[m] = {.mesh = std::uint16_t(m), .material = std::uint16_t(m), .uniform = std::uint16_t(m)};
        ready.tables.shapes[m] = m;
        ready.tables.meshes[m].id = ready.tables.materials[m].id = m + 1;
        ready.meshes[m] = {.vertices = 3, .indices = 3, .rigidFirst = true};
        std::memcpy(ready.materials[m].data(), &material, sizeof ready.materials[m]);
    }
    std::mt19937 random(n);
    for (std::size_t at = 0; at < out.gpu.size(); ++at) out.gpu[at] = std::byte(at % 97 < 40 ? random() : at / 256);
    return out;
}
fixture::Bytes plain(const std::vector<std::byte>& of) { const auto* p = reinterpret_cast<const unsigned char*>(of.data()); return {p, p + of.size()}; }
std::string folder;

// The file of a test, open while it lives.
struct Card {
    std::vector<Made> models;
    std::string path;
    explicit Card(std::vector<Made> made, const char* name = "loader.twilight") : models(std::move(made)), path(folder + '/' + name) {
        fixture::DataFile file;
        file.modelVersion = cooked::version;
        for (const auto& m : models) file.model(m.source.sha256, m.source.bytes, plain(m.cpu), plain(m.gpu));
        file.save(path);
        assert(data::open(path.c_str()) == data::Status::ready && data::models().size() == models.size());
        for (unsigned n = 0; n < models.size(); ++n) assert(data::numberOf(models[n].source.sha256) == n);
    }
    ~Card() { data::close(); }
    // A byte of the model's stored GPU part turns over.
    void flip(unsigned n) const {
        const auto& entry = data::entries()[data::models()[n].entry + 1];
        auto* file = std::fopen(path.c_str(), "r+b");
        assert(file && !std::fseek(file, long(entry.offset + entry.stored / 2), SEEK_SET));
        const int c = std::fgetc(file);
        assert(c != EOF && !std::fseek(file, -1, SEEK_CUR) && std::fputc(c ^ 0x10, file) != EOF);
        std::fclose(file);
    }
};

// ---- The game -------------------------------------------------------------
struct Game {
    static Game* now;
    Card& card;
    std::unique_ptr<Renderer> renderer = std::make_unique<Renderer>();
    std::unique_ptr<GameDraw> draw = std::make_unique<GameDraw>();
    std::unique_ptr<GameAssets> store = std::make_unique<GameAssets>();
    std::unique_ptr<models::Loader> loader = std::make_unique<models::Loader>();
    LoaderTest inside{*loader};
    std::uint32_t memory;     // The linear heap.
    std::uint64_t time{}, step{}; // Microseconds; what each look at the clock takes.
    bool lockstep{};
    std::vector<std::string> log;
    std::size_t blocks{};
    std::array<int, 1200> instances{}; // Their addresses name what the game draws.
    C3D_RenderTarget target{{reinterpret_cast<void*>(1), 240, 400, reinterpret_cast<void*>(2)}};
    bool open{};

    explicit Game(Card& of, std::uint32_t linear = 64 * MiB, std::uint32_t pool = 6 * MiB) : card(of), memory(linear) {
        now = this;
        assert(renderer->initialize({.meshBytes = 64u << 20, .textureBytes = 64u << 20}) && draw->initialize(*renderer) && store->initialize(*renderer, *draw, nullptr));
        store->readyModels = {data::findModel, data::readModel};
        blocks = nativeMock::allocations.size();
        assert(loader->start(*store, {+[] { return now->room(); }, +[] { return now->time += now->step; }, +[] { return now->lockstep; },
                                      +[](const char* line) { now->log.emplace_back(line); }}, pool));
        assert(!loader->start(*store, {}, 0) && loader->on() && store->loader == loader.get());
    }
    ~Game() {
        if (open) end();
        loader->stop();
        assert(!loader->on() && !store->loader);
        for (auto& i : instances) assert(store->forget(&i));
        store->dropRetained();
        assert(store->empty() && draw->empty() && renderer->releaseAfterContextDestroyed() && nativeMock::allocations.empty());
        nativeMock::published.clear();
        now = nullptr;
    }
    std::uint32_t used() const { std::size_t all = 0; for (const auto& [p, n] : nativeMock::allocations) all += n; return std::uint32_t(all); }
    std::uint32_t room() const { const auto all = used(); return memory > all ? memory - all : 0; }

    void begin(bool hidden = false) {
        store->advance();
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK) && draw->beginExternalFrame(&target));
        open = true;
        loader->pump(hidden);
        store->readsPending = 0;
    }
    void end() {
        assert(draw->endExternalFrame());
        C3D_FrameEnd(0); nativeMock::complete();
        open = false; time += 33'333;
    }
    void picture(bool hidden = false) { begin(hidden); end(); }
    void pictures(unsigned count) { while (count--) picture(); }
    // The draw of a model: in the picture whole, or left out whole.
    bool drawn(unsigned n) {
        static constexpr FogParameters live{.perDraw = true};
        const auto before = store->readsPending;
        const bool in = store->bind(&instances[n], card.models[n].source, +[](const void*, const UniformBinding&, DrawUniforms&, void*) noexcept { return false; }, nullptr, 63, &live);
        assert(in ? store->error() == GameAssetError::none && store->bound(&instances[n]) : !store->bound(&instances[n]));
        assert(!store->readPending() || (!in && store->error() == GameAssetError::none && store->readsPending == before + 1));
        if (in) same(n);
        return in;
    }
    void same(unsigned n) const {
        const auto& [source, cpu, gpu, meshes] = card.models[n];
        const auto held = [&] {
            for (const auto& [p, bytes] : nativeMock::allocations) if (bytes >= gpu.size() && !std::memcmp(p, gpu.data(), gpu.size())) return true;
            return false;
        };
        assert(held()); // The model's bytes, and its own boxes, whichever thread made them.
        auto block = cpu;
        cooked::Ready ready;
        assert(cooked::open(block.data(), block.size(), gpu.size(), source, ready));
        const auto boxes = Model::boxPieces(ready, gpu.data());
        for (unsigned m = 0; m < meshes; ++m) {
            const auto wanted = boxes.of(m), there = ModelCook::boxes(*store, source, m);
            assert(wanted.size() == 1 && there.size() == 1 && !std::memcmp(wanted.data(), there.data(), sizeof(unseen::Box)));
        }
    }
    bool here(unsigned n) const { return inside.row(n).place == Place::here; }
    unsigned count(const char* tag) const { unsigned n = 0; for (const auto& line : log) n += line.starts_with(tag); return n; }
    void announce(const void* archive, std::initializer_list<unsigned> of, bool cutscene = false) { for (const auto n : of) models::hold(archive, card.models[n].source, cutscene); }
    // The threads have ended what they were given.
    void settle() const {
        for (unsigned n = 0; inside.waiting(); ++n) { assert(n < 20000); std::this_thread::sleep_for(std::chrono::microseconds(500)); }
    }
};
Game* Game::now;
int archives[64]; // Their addresses name archives.

// A room's archive and a cutscene's come: their models are in memory before
// anything draws them, and leave some time after their archives.
void ahead() {
    Card card({make(0, 300 * KiB), make(1, 4000), make(2, 208), make(3, 1 * MiB + 77), make(4, 90000), make(5, 256)});
    Game game(card);
    game.announce(&archives[0], {0, 1, 2});
    game.announce(&archives[1], {3, 4}, true);
    assert(!models::arrived(&archives[0]) && !models::arrived(nullptr));
    game.picture();
    assert(game.inside.threads());
    game.settle();
    assert(!game.here(3)); // Read, but only the game thread puts it into the renderer's tables.
    game.pictures(5);
    for (unsigned n = 0; n < 5; ++n) assert(game.here(n));
    assert(models::arrived(&archives[0]) && models::arrived(&archives[1]) && models::arrived(nullptr) && !game.here(5));
    assert(game.loader->counts.read == 5 && game.loader->counts.placed == 5 && nativeMock::allocations.size() == game.blocks + 5);
    const auto calls = nativeMock::allocationCalls;
    game.begin();
    for (unsigned n = 0; n < 5; ++n) assert(game.drawn(n));
    game.end();
    assert(nativeMock::allocationCalls == calls && !game.loader->counts.late && !game.loader->counts.leftOut && !game.count("DLLATE"));
    // A cutscene ends. What it still draws stays, the rest goes.
    models::release(&archives[1]);
    for (unsigned n = 0; n < Queue::orphanPictures + 10; ++n) { game.begin(); assert(game.drawn(3)); game.end(); }
    assert(game.here(3) && !game.here(4) && game.here(0));
    assert(game.store->forget(&game.instances[3]) && game.here(3)); // An actor less is no reason to read it again.
    game.pictures(Queue::orphanPictures + 10);
    assert(!game.here(3) && game.here(1) && nativeMock::allocations.size() == game.blocks + 3 && game.loader->counts.evicted == 2);
}

// Nobody announced it: its picture is drawn without it, and the draw that
// finds it missing is all it takes to have it in the next ones.
void late() {
    Card card({make(0, 200 * KiB), make(1, 5000), make(2, 5000)});
    Game game(card);
    game.inside.still();
    game.begin();
    const auto calls = nativeMock::allocationCalls;
    assert(!game.drawn(0) && game.store->readPending() && game.loader->leftOut(card.models[0].source));
    assert(nativeMock::allocationCalls == calls && game.loader->counts.late == 1 && game.count("DLLATE") == 1);
    game.end();
    game.begin(true); // Behind the curtain.
    assert(!game.drawn(0) && !game.drawn(1) && game.store->readsPending == 2);
    game.end();
    assert(game.loader->counts.late == 1 && game.loader->counts.lateHidden == 1 && game.count("DLLATE") == 2);
    game.picture();
    assert(game.inside.read(Need::drawn) && game.inside.read(Need::drawn) && !game.inside.read());
    game.begin();
    assert(game.drawn(0) && game.drawn(1) && !game.store->readPending() && !game.loader->leftOut(card.models[0].source));
    game.end();
    assert(game.loader->counts.read == 2 && game.loader->counts.late + game.loader->counts.lateHidden == 2);
    // Another file's model is not the loader's: the store looks for its bank.
    SourceIdentity other{{1, 2, 3}, 99};
    game.begin();
    assert(!game.store->bind(&archives[9], other, +[](const void*, const UniformBinding&, DrawUniforms&, void*) noexcept { return false; }, nullptr, 63, nullptr));
    assert(game.store->error() == GameAssetError::missing && !game.store->readPending() && !game.loader->leftOut(other));
    game.end();
}

// What a draw or an actor needs overtakes what is only read ahead, also when
// that was handed out before. The reader before the disc takes nothing else.
void order() {
    Card card({make(0, 1000), make(1, 1000), make(2, 1000), make(3, 1000), make(4, 1000), make(5, 1000)});
    Game game(card);
    game.inside.still();
    game.announce(&archives[0], {0, 1});
    game.announce(&archives[1], {2}, true);
    game.announce(&archives[0], {3, 4});
    game.picture();
    assert(game.inside.waiting() == 5 && !game.inside.read(Need::created) && game.inside.rang(false) && !game.inside.rang(true));
    const auto next = [&](Need least) {
        assert(game.inside.read(least));
        for (unsigned n = 0; n < 5; ++n) if (game.inside.row(n).place == Place::coming && !game.here(n)) {
            const auto before = game.loader->counts.placed;
            game.picture();
            assert(game.loader->counts.placed == before + 1);
            break;
        }
    };
    game.loader->created(card.models[4].source);
    assert(game.inside.rang(true));
    next(Need::created);
    assert(game.here(4));
    game.begin();
    assert(!game.drawn(3));
    game.end();
    next(Need::created);
    assert(game.here(3) && !game.inside.read(Need::created));
    game.announce(&archives[2], {1}, true); // Another cutscene has it too, and it asked before 2 did.
    game.picture();
    next(Need::none);
    assert(game.here(1));
    next(Need::none);
    assert(game.here(2) && !game.here(0));
    // One that is needed when it is handed out.
    game.inside.rang(true);
    game.loader->created(card.models[5].source);
    assert(!game.inside.rang(true));
    game.picture();
    assert(game.inside.rang(true) && game.inside.read(Need::created));
}

// Placing models takes the game thread's time: a millisecond of each picture,
// but for those it needs, and behind the curtain.
void budget() {
    std::vector<Made> made;
    for (unsigned n = 0; n < 14; ++n) made.push_back(make(n, 2000));
    Card card(std::move(made));
    const auto run = [&](bool hidden, bool created) {
        Game game(card);
        game.inside.still();
        for (unsigned n = 0; n < 14; ++n) game.announce(&archives[0], {n});
        game.picture();
        while (game.inside.read()) {}
        if (created) for (unsigned n = 0; n < 14; ++n) game.loader->created(card.models[n].source);
        game.step = 150; // Three looks at the clock for a model.
        unsigned pictures = 0, most = 0;
        for (unsigned before = 0; before < 14; ++pictures) {
            game.picture(hidden);
            most = std::max(most, game.loader->counts.placed - before);
            before = game.loader->counts.placed;
        }
        assert(created || hidden ? pictures == 1 : pictures == 5 && most == 3);
        assert(hidden == !game.loader->counts.longestPumpUs);
        game.step = 0;
    };
    run(false, false); run(true, false); run(false, true);
    Game game(card);
    game.inside.still();
    for (unsigned n = 0; n < 14; ++n) game.announce(&archives[0], {n});
    game.picture();
    while (game.inside.read()) {}
    game.loader->created(card.models[13].source);
    game.step = 600;
    game.picture();
    assert(game.here(13) && game.loader->counts.placed < 4);
    game.step = 0;
}

// The card's bytes are wrong. The others come; this one is tried again and
// again, always later, and from the fourth time on no draw waits for it. Or
// the card is well again.
void damaged() {
    Card card({make(0, 700 * KiB), make(1, 3000), make(2, 40000)});
    {
        Game game(card);
        game.announce(&archives[0], {0, 1});
        card.flip(0);
        const auto blocks = game.blocks;
        for (unsigned n = 0; n < 400; ++n) {
            game.begin();
            game.drawn(0); game.drawn(1);
            game.end();
            game.settle();
        }
        assert(!game.here(0) && game.here(1) && game.loader->counts.failed == 1 + Queue::maxFailures && game.count("DLFAILED") == 1 + Queue::maxFailures);
        assert(nativeMock::allocations.size() == blocks + 1 && game.store->error() == GameAssetError::none);
        game.begin();
        assert(!game.drawn(0) && game.store->error() == GameAssetError::io && !game.store->readPending()); // As a bank that cannot be read.
        game.end();
        assert(models::arrived(&archives[0]) && game.loader->counts.read == 1 + 1 + Queue::maxFailures);
        card.flip(0);
        for (unsigned n = 0; n < 300 && !game.here(0); ++n) { game.begin(); game.drawn(0); game.end(); game.settle(); }
        game.begin();
        assert(game.drawn(0) && game.store->error() == GameAssetError::none);
        game.end();
        card.flip(0);
    }
    {
        Game game(card);
        game.announce(&archives[0], {0});
        game.pictures(1); game.settle(); game.pictures(3);
        assert(!game.here(0) && game.loader->counts.failed == 1 && models::arrived(&archives[0]));
        card.flip(0);
        for (unsigned n = 0; n < 40 && !game.here(0); ++n) { game.picture(); game.settle(); }
        game.begin();
        assert(game.drawn(0) && game.loader->counts.failed == 1);
        game.end();
    }
}

// The card is out for minutes. The pictures go on without the models that were
// not in memory, nobody is given up, the log says it once, and all are there
// when the card is back.
void cardOut() {
    Card card({make(0, 700 * KiB), make(1, 3000), make(2, 40000), make(3, 2000)});
    for (const bool threads : {true, false}) {
        Game game(card);
        if (!threads) game.inside.refuseThreads();
        const auto show = [&](std::initializer_list<unsigned> of, unsigned pictures) {
            unsigned missing = 0;
            while (pictures--) {
                game.begin();
                for (const auto n : of) { missing += !game.drawn(n); assert(game.store->error() == GameAssetError::none); }
                game.end(); game.settle();
            }
            return missing;
        };
        game.announce(&archives[0], {3});
        show({}, 4);
        data::testCard.take();
        game.announce(&archives[1], {0, 1});
        assert(show({3, 0, 2}, 2000) == 4000 && models::arrived(&archives[1]));
        assert(game.loader->counts.failed > 100 && !game.count("DLFAILED") && game.count("Native models: the SD card is out") == 1);
        assert(nativeMock::allocations.size() == game.blocks + 1);
        data::testCard.out = false;
        for (unsigned n = 0; n < Queue::retryPictures + 5; ++n) { // Whoever asks first finds the card.
            show({3, 0, 2}, 1);
            assert(models::arrived(&archives[1])); // It has been since they did without it.
        }
        assert(show({3, 0, 2}, 1) == 0 && game.here(1) && game.count("Native models: the SD card is back") == 1);
    }
    // Also when the card is back before their models are.
    Game game(card);
    game.inside.still();
    game.announce(&archives[1], {1, 3});
    data::testCard.take();
    for (unsigned n = 0; n < 3; ++n) { game.picture(); while (game.inside.read()) {} }
    assert(game.count("Native models: the SD card is out") == 1 && models::arrived(&archives[1]));
    data::testCard.out = false;
    while (!game.count("Native models: the SD card is back")) { game.picture(); game.inside.read(); }
    assert(game.here(1) != game.here(3) && models::arrived(&archives[1]));
}

// Sound bytes that are not a model of this renderer: read once, never again.
void refused() {
    auto wrong = make(0, 5000);
    wrong.cpu[offsetof(cooked::Header, source)] ^= std::byte{1};
    Card card({wrong, make(1, 5000)});
    Game game(card);
    for (unsigned n = 0; n < 300; ++n) { game.begin(); game.drawn(0); game.drawn(1); game.end(); game.settle(); }
    assert(!game.here(0) && game.here(1) && game.loader->counts.read == 2 && game.loader->counts.failed == 1 && game.count("DLFAILED") == 1);
    game.begin();
    assert(!game.drawn(0) && game.store->error() == GameAssetError::io);
    game.end();
}

// Its archive goes while it waits, while it is read, or when it is ready.
void dropped() {
    Card card({make(0, 5000), make(1, 5000), make(2, 5000)});
    Game game(card);
    game.inside.still();
    game.announce(&archives[0], {0, 1, 2});
    game.picture();
    assert(game.inside.read() && game.inside.waiting() == 2 && game.used() >= 15000);
    models::release(&archives[0]);
    game.pictures(2);
    assert(!game.inside.held() && nativeMock::allocations.size() == game.blocks && game.loader->counts.dropped == 3 && !game.loader->counts.placed);
    assert(game.inside.queue().known().empty());
    // And comes back.
    game.announce(&archives[0], {0});
    game.picture();
    assert(game.inside.read());
    game.picture();
    assert(game.here(0));
}

// Too little linear memory: a model that is drawn takes the place of what is
// not, once, and nothing is read twice for it.
void shortMemory() {
    Card card({make(0, 3 * MiB), make(1, 3 * MiB), make(2, 3 * MiB), make(3, 20 * MiB)});
    Game game(card);
    game.memory = game.used() + 8 * MiB;
    game.announce(&archives[0], {0, 1});
    const auto show = [&](std::initializer_list<unsigned> of, unsigned pictures) {
        unsigned missing = 0;
        while (pictures--) { game.begin(); for (const auto n : of) missing += !game.drawn(n); game.end(); game.settle(); }
        return missing;
    };
    show({}, 5);
    assert(game.here(0) && game.here(1)); // 2 MiB stay free.
    show({0, 1}, 5);
    const auto missing = show({1, 2}, 40);
    assert(missing <= 4 && game.here(1) && game.here(2) && !game.here(0) && game.loader->counts.evicted == 1 && game.loader->counts.read == 3);
    // One that never fits is said once and drives nobody out.
    assert(show({1, 2, 3}, 60) == 60 && game.loader->counts.evicted == 1 && game.count("DLNOROOM") == 1 && game.loader->counts.read == 3);
    // Enough is free, but not in one piece.
    models::release(&archives[0]);
    nativeMock::failAllocationAt = nativeMock::allocationCalls + 1;
    game.announce(&archives[1], {0});
    game.memory += 8 * MiB;
    show({1, 2}, 3);
    assert(nativeMock::allocationCalls == nativeMock::failAllocationAt && !game.here(0) && game.loader->counts.read == 3);
    nativeMock::failAllocationAt = 0;
    models::release(&archives[1]);
    // The draw layer's way out of a full memory: what the last pictures did not draw.
    assert(show({2}, 2) == 0 && game.loader->leave() == 1 && !game.here(1) && game.here(2));
}

// The renderer has no slot for it. The bytes wait in memory, what is not
// drawn leaves, and the next pictures have it. Read ahead, it waits outside.
void noSlots() {
    Card card({make(0, 9000, 60), make(1, 9000, 60), make(2, 9000, 60), make(3, 9000, 210)});
    Game game(card);
    game.inside.still();
    std::vector<MaterialHandle> others; // The 2D images, foliage, effects.
    while (const auto handle = game.renderer->createMaterial(Material::vertexColor())) others.push_back(handle);
    for (unsigned n = 0; n < 150; ++n) { assert(game.renderer->release(others.back())); others.pop_back(); }
    game.announce(&archives[0], {0, 1});
    game.picture();
    while (game.inside.read()) {}
    game.pictures(3);
    assert(game.here(0) && game.here(1) && game.loader->counts.placed == 2);
    const auto shows = [&](bool second, bool other = false) {
        game.begin(); assert(game.drawn(0) && game.drawn(2) == second && (!other || game.drawn(1))); game.end();
    };
    shows(false, true); shows(false, true);
    assert(game.inside.read());
    shows(false, true); shows(false, true); shows(false); // It is ready and finds no slot, nor one that could leave.
    assert(game.loader->counts.refused == 3 && game.inside.held() == 1 && game.here(1));
    assert(game.count("DLNOROOM") == 1 && std::strstr(game.log.back().c_str(), "Material handles"));
    shows(false);
    assert(!game.here(1) && game.loader->counts.evicted == 1);
    shows(true);
    assert(game.loader->counts.read == 3 && game.count("DLNOROOM") == 1);
    for (const auto handle : others) assert(game.renderer->release(handle));
    game.pictures(2);
    // 120 of the models' 400 are taken: read ahead, one may not take 210 more.
    game.announce(&archives[1], {3});
    game.picture();
    assert(game.inside.read());
    game.picture();
    assert(!game.here(3) && !game.inside.held() && game.loader->counts.refused == 5 && models::arrived(&archives[1]));
    game.pictures(20);
    assert(!game.inside.held()); // Nor is it read again at once.
    game.loader->created(card.models[3].source); // One that is made may.
    game.picture();
    assert(game.inside.read());
    game.picture();
    assert(game.here(3));
}

// A stage gives a model its images: the archive's announcement goes on to
// what the model is now.
void variants() {
    Card card({make(0, 1000), make(1, 2000)});
    Game game(card);
    game.inside.still();
    game.announce(&archives[0], {0});
    models::holdToo(card.models[0].source, card.models[1].source);
    models::holdToo(card.models[1].source, card.models[1].source);
    game.picture();
    while (game.inside.read()) {}
    game.pictures(2);
    assert(game.here(0) && game.here(1));
    models::release(&archives[0]);
    game.pictures(Queue::orphanPictures + 20);
    assert(!game.here(0) && !game.here(1) && game.inside.queue().known().empty());
}

// An actor asks for several archives in one step of its creation and may go by
// the answer for the last of them (daObjGraRock_c::create): it is not made
// before the models of the first are here. Another actor whose archive came
// after them is not either. One that is made in a single step of its own does
// not wait at all, within the step of another or not.
void steps() {
    Card card({make(0, 300 * KiB), make(1, 4000)});
    Game game(card);
    game.announce(&archives[1], {1});
    game.picture(); game.settle(); game.pictures(2);
    const auto create = [](std::initializer_list<unsigned> of) {
        const models::CreationStep step;
        bool last = false;
        for (const auto n : of) last = models::arrived(&archives[n]);
        return last;
    };
    assert(create({1, 2}));
    game.announce(&archives[0], {0});
    assert(!create({0}) && !create({0, 2}) && !create({0, 1}) && !create({0, 1, 2}));
    assert(create({1, 2}) && models::arrived(&archives[1]) && models::arrived(&archives[2])); // Nothing of a step stays.
    {
        const models::CreationStep step;
        assert(!models::arrived(&archives[0]) && create({1, 2}) && !models::arrived(&archives[1]) && !models::arrived(nullptr));
    }
    models::enter(&archives[3]);
    assert(!create({3}) && !models::arrived(nullptr));
    {
        const models::CreationStep step;
        assert(!models::arrived(&archives[0]));
        { const models::AtOnce atOnce; { const models::AtOnce inner; } assert(create({0, 3}) && models::arrived(&archives[0]) && models::arrived(nullptr)); }
        assert(!models::arrived(&archives[1]));
    }
    assert(!create({0}) && !create({3})); // Which tells the others nothing.
    game.picture(); game.settle(); game.pictures(2);
    assert(game.here(0) && create({3}) && create({0}) && create({0, 1, 2, 3}));
}

// More models than the loader keeps count of: those beyond are read by the
// store in the picture that draws them, as without a loader, and are the
// loader's from the day it has a place.
void overflow() {
    std::vector<Made> made;
    for (unsigned n = 0; n < 1100; ++n) made.push_back(make(n, 256));
    Card card(std::move(made));
    Game game(card);
    game.inside.still();
    for (unsigned n = 0; n < 1100; ++n) models::hold(&archives[n < 1050 ? 0 : 1], card.models[n].source, false);
    assert(game.inside.queue().overflows == 76);
    game.begin();
    assert(game.drawn(1099) && !game.loader->counts.late);
    game.end();
    models::release(&archives[0]);
    game.pictures(2);
    models::hold(&archives[1], card.models[1099].source, false);
    game.picture();
    while (game.inside.read()) {}
    const auto blocks = nativeMock::allocations.size();
    game.pictures(2);
    assert(game.here(1099) && nativeMock::allocations.size() == blocks - 1 && game.store->residentAssets() == 1);
    game.begin();
    assert(game.drawn(1099));
    game.end();
}

// Two runs of a lockstep test have the same models in memory in each picture,
// whatever time the threads take, and draw them all. Without threads too.
void lockstep() {
    std::vector<Made> made;
    for (unsigned n = 0; n < 60; ++n) made.push_back(make(n, 1000 + 40000 * (n % 7)));
    Card card(std::move(made));
    const auto run = [&](std::uint32_t memory, bool refuse, unsigned haste) {
        Game game(card, memory, 6 * MiB);
        game.lockstep = true;
        game.step = haste * 100;
        if (refuse) game.inside.refuseThreads();
        std::mt19937 random(5), pause(haste);
        std::string seen;
        for (unsigned p = 0; p < 500; ++p) {
            const auto a = random() % 12;
            for (unsigned k = 0; k < 5; ++k) if (random() % 3 == 0) game.announce(&archives[a], {unsigned(a * 5 + k)}, a == 3);
            if (random() % 9 == 0) models::release(&archives[random() % 12]);
            if (p == 250) for (unsigned n = 0; n < 60; ++n) game.announce(&archives[n / 5], {n}); // More than there are jobs.
            assert(models::arrived(&archives[a]));
            game.begin(p % 50 < 5);
            for (unsigned k = 0; k < 3; ++k) seen += game.drawn((p / 40 * 5 + k * k) % 60) ? '+' : '-';
            for (unsigned n = 0; n < 60; ++n) seen += char('0' + unsigned(game.inside.row(n).place));
            game.end();
            assert(game.inside.threads() == !refuse);
            if (haste && pause() % haste == 0) std::this_thread::sleep_for(std::chrono::microseconds(300));
        }
        const auto& c = game.loader->counts;
        for (const auto count : {c.read, c.placed, c.evicted, c.dropped, c.refused, c.leftOut}) seen += ' ' + std::to_string(count);
        game.step = 0;
        return seen;
    };
    for (const auto memory : {900 * KiB + 2 * MiB, 64 * MiB}) for (const bool refuse : {false, true}) {
        const auto first = run(memory, refuse, 0);
        for (const unsigned haste : {1, 3, 40}) assert(run(memory, refuse, haste) == first);
        assert(memory < 4 * MiB || (first.find('-') == std::string::npos && first.ends_with(" 0")));
    }
    {   // What nobody needs any more leaves at its time by the book, whether a thread has begun it or not.
        Game game(card);
        game.lockstep = true;
        game.inside.still();
        for (unsigned n = 0; n < 12; ++n) game.announce(&archives[0], {n});
        game.picture();
        assert(game.inside.held() == 12);
        while (game.inside.waiting() > 1) game.inside.read();
        models::release(&archives[0]);
        game.picture();
        assert(game.inside.waiting() == 1);
        game.inside.read();
        game.pictures(10);
        assert(!game.inside.held() && game.loader->counts.dropped == 12 && game.loader->counts.read == 12);
    }
    Game game(card);
    game.lockstep = true;
    for (unsigned n = 0; n < 40; ++n) game.announce(&archives[0], {n});
    game.begin();
    assert(!game.here(1) && !game.loader->leftOut(card.models[1].source) && !game.here(1)); // Its draw waits for the queue, and then for it.
    assert(game.inside.held() == 16 && game.drawn(39)); // Every job is taken: the first makes place.
    assert(game.drawn(1) && game.drawn(50)); // Nobody announced that one.
    for (unsigned n = 38; n > 25; --n) assert(game.drawn(n));
    game.end();
    const auto late = game.loader->counts.late; // Whoever waited: 1 may have been read already.
    assert(!game.loader->counts.leftOut && (late == 15 || late == 16));
    game.settle();
    game.begin();
    unsigned here = 0;
    for (unsigned n = 0; n < 60; ++n) here += game.here(n);
    assert(here < 25); // The threads have more, but it is not their time by the book.
    for (unsigned n = 0; n < 60; ++n) if (game.inside.row(n).place == Place::coming) { assert(game.drawn(n)); break; }
    game.end();
    assert(game.loader->counts.late == late);
    game.pictures(40);
    for (unsigned n = 0; n < 40; ++n) assert(game.here(n));
    game.loader->report();
    assert(game.log.back().find("in lockstep: waited ") != std::string::npos);
    // One that cannot be read is left out, as it is in the game.
    card.flip(55);
    game.begin();
    assert(!game.drawn(55) && game.store->readPending() && game.drawn(4) && game.loader->counts.leftOut == 1);
    game.end();
    card.flip(55);
}

// Scenes at random with the threads at work, in too little memory and with a
// model that cannot be read: the end finds every block back (Game::~Game),
// some of them stop in the middle of it all.
void scenes() {
    std::mt19937 random(20261221);
    const auto below = [&](unsigned n) { return unsigned(random() % n); };
    std::vector<Made> made;
    for (unsigned n = 0; n < 60; ++n) made.push_back(make(n, 208 + below(n % 6 ? 60000 : 900000), 1 + below(9)));
    Card card(std::move(made));
    card.flip(17);
    unsigned reads = 0, lates = 0, left = 0;
    for (unsigned round = 0; round < 12; ++round) {
        Game game(card, 0, MiB);
        game.memory = game.used() + 5 * MiB;
        std::vector<unsigned> scene;
        for (unsigned p = 0; p < 260 + below(80); ++p) {
            if (p % 40 == 0) {
                scene.clear();
                for (unsigned n = 0; n < 8; ++n) scene.push_back(below(60));
                const auto a = below(6);
                if (below(2)) models::release(&archives[a]);
                for (const auto n : scene) if (below(3)) game.announce(&archives[a], {n}, a == 2);
            }
            if (below(12) == 0) game.loader->created(card.models[below(60)].source);
            models::arrived(&archives[below(6)]);
            game.begin(below(30) == 0);
            for (const auto n : scene) if (below(8)) { const bool in = game.drawn(n); assert(!in || n != 17); }
            if (below(60) == 0) game.loader->leave();
            game.end();
            if (below(3) == 0) std::this_thread::sleep_for(std::chrono::microseconds(below(400)));
        }
        reads += game.loader->counts.read; lates += game.loader->counts.late; left += game.loader->counts.evicted;
        game.loader->report();
        assert(game.log.back().starts_with("DLLOADER ") && game.log.back().ends_with('\n'));
    }
    std::printf("  12 rounds: %u reads, %u left, %u late\n", reads, left, lates);
    assert(reads > 300 && left > 100);
}
}

int main(int argc, char** argv) {
    assert(argc == 2);
    folder = argv[1];
    std::puts("Model loader:"); // Its buffer is not a case's.
    late(); // What the library keeps from its first use is not counted.
    for (const auto test : {ahead, late, order, budget, damaged, cardOut, refused, dropped, shortMemory, noSlots, variants, steps, overflow, lockstep, scenes}) {
        const auto held = __sanitizer_get_current_allocated_bytes();
        test();
        assert(__sanitizer_get_current_allocated_bytes() == held);
    }
    std::puts("PASS model loader");
}
