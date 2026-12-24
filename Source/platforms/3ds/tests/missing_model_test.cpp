// Models without a usable native asset, through the game's own code: J3DNativePass, game_draw.cpp,
// the asset store and real files. The game people play leaves their shapes out, says so once and
// leaves the card alone; a route and a diagnostic build stop at the first one. The engine starts
// once per process, so Tools/3ds/test_missing_model.py runs every case in its own.
#include "../runtime/left_out_models.hpp"
#include "packet_fixture.hpp"
#include "shader_programs.inc"
#include "native/game_draw.cpp" // For its loader, which only the console starts.
#include "native/pack.hpp"
#if __has_include("native/model_loader.hpp")
#include "native/model_requests.hpp"
#include "data_fixture.hpp"
#include "model_cook.hpp"
#endif
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>
#undef fopen

namespace dusk::pica {
// Found only where the engine has no such thing: an older tree.
inline bool unusableModelStops{};
inline void (*modelLeftOut)(const void*){};
namespace game {
inline bool& stopsAtUnusable(){return unusableModelStops;}
inline auto& leftOutNotice(){return modelLeftOut;}
}
}
using namespace dusk::pica;
namespace f = nativePacketFixture;
using Key = std::array<std::uint8_t, 32>;

namespace {
unsigned checks, failures;
void check(bool ok, const std::string& what) {
    ++checks;
    if (!ok && ++failures <= 8) std::printf("  failed: %s\n", what.c_str());
}
void equal(unsigned long long seen, unsigned long long expected, const char* what) {
    check(seen == expected, std::string(what) + ": " + std::to_string(seen) + ", not " + std::to_string(expected));
}

// What the game wrote in its log.
std::vector<std::string> lines;
std::string once(std::string_view first) {
    std::string found;
    unsigned count = 0;
    for (const auto& line : lines)
        if (line.starts_with(first) && !count++) found = line;
    equal(count, 1, first.data());
    return found;
}

// The models the game was told about, to name them to the player.
std::vector<const void*> named;

// Requests to the card for a model, and the model whose requests fail as a card error does.
unsigned asked;
std::string away;

Key key(unsigned n) {
    Key k{};
    k[0] = 0xa0;
    k[6] = std::uint8_t(n >> 8);
    k[7] = std::uint8_t(n);
    k[31] = 0x5c;
    return k;
}
std::string hex(const Key& k, unsigned bytes = 32) {
    std::string text;
    for (unsigned i = 0; i < bytes; ++i) {
        char two[3];
        std::snprintf(two, sizeof two, "%02x", k[i]);
        text += two;
    }
    return text;
}
// One of the runner's models under this key; `damage` changes it after the checksum.
void put(const Key& k, const char* from = "good.dna", bool external = false, bool damage = false) {
    std::vector<std::byte> bytes;
    if (auto* file = std::fopen(from, "rb")) {
        for (int c; (c = std::fgetc(file)) != EOF;) bytes.push_back(std::byte(c));
        std::fclose(file);
    }
    std::memcpy(bytes.data() + 24, k.data(), 32);
    if (external) bytes[96] = std::byte(1); // Its images depend on the stage: AssetPack::requiresTextureContext.
    const auto sum = crc32(std::span(bytes).first(124), std::span(bytes).subspan(128));
    std::memcpy(bytes.data() + 124, &sum, 4);
    if (damage) bytes.back() ^= std::byte(1);
    auto* file = std::fopen(("sdmc:/3ds/zeldatp/native/" + hex(k) + ".dna").c_str(), "wb");
    std::fwrite(bytes.data(), 1, bytes.size(), file);
    std::fclose(file);
}

C3D_RenderTarget surface{{reinterpret_cast<void*>(1), 240, 400, reinterpret_cast<void*>(2)}};
std::vector<std::vector<std::uint32_t>> queued;
unsigned drains;                       // Times the queue was emptied with something in it.
// What the engine said the last record queued reads of the game's memory: how many were queued then, and which.
struct Lent {std::size_t after; const void *from, *to; bool operator==(const Lent&) const = default;};
std::vector<Lent> lent;
void drain() {
    drains += !queued.empty();
    for (const auto& record : queued)
        if (const char* why = game::runQueued(record.data(), record.size() * 4, &surface)) throw std::runtime_error(why);
    queued.clear();
}

// An actor's model: an address and the model data it shows. Shape 5 has two parts, shape 8 one.
constexpr unsigned whole = 3;
struct Actor {
    f::J3DModelData data;
    f::J3DModel model{.identity = this, .data = &data};
    f::J3DShape five{5}, eight{8};
    f::J3DShapePacket second{&model, &eight}, first{&model, &five, &second};
    f::J3DMatPacket packet{&first};
    explicit Actor(const Key& k, unsigned bytes = 97) { show(k, bytes); }
    Actor(const Actor&) = delete;
    void show(const Key& k, unsigned bytes = 97) {
        data.source.sha256 = k;
        data.source.bytes = bytes;
    }
};
void (*onPicture)(){}; // The start of a picture, nothing queued.
std::function<void()> onQueued; // Its shapes are queued, none is drawn.
std::function<void()> onNext;   // An actor's shapes are queued, the next one's are not.
// One picture: the parts drawn. Its models are one sequence, as J3DDrawBuffer draws a list.
unsigned picture(std::span<Actor* const> scene) {
    struct Frame {
        Frame() {
            Matrix projection{};
            for (unsigned i = 0; i < 4; ++i) projection[i][i] = 1;
            if (!C3D_FrameBegin(C3D_FRAME_NONBLOCK) || !game::beginFrame() ||
                !game::publishCamera(&surface, projection, {608, 448, 0, 0, 608, 448, 0, 1}) || !game::target(&surface))
                throw std::runtime_error("no picture");
            if (onPicture) onPicture();
        }
        ~Frame() {
            queued.clear();
            game::endFrame();
            C3D_FrameEnd(GX_CMDLIST_FLUSH);
            nativeMock::complete();
        }
    } frame;
    const auto before = nativeMock::draws;
    {
        f::J3DNativePass pass;
        for (auto* actor : scene) {
            pass.material(actor->packet);
            if (onNext) onNext();
        }
    }
    if (onQueued) onQueued();
    drain();
    return nativeMock::draws - before;
}
std::string stopOf(std::span<Actor* const> scene) {
    try {
        picture(scene);
    } catch (const std::runtime_error& stop) {
        return stop.what();
    }
    return "no stop";
}

struct Fault {
    std::string_view name;
    unsigned code, asked;
    const char* reason;
};
constexpr Fault faults[]{
    {"missing", 0x1004, 1, "missing"},
    {"damaged", 0x1007, 1, "damaged or of another version"},
    {"refused", 0x100a, 1, "damaged or of another version"},
    {"external", 0x100b, 1, "damaged or of another version"},
    {"nameless", 0x1003, 0, "without a source"},
    {"unreadable", 0x1005, 1, "unreadable for now"},
};
// Drawn or left out next to models that are fine, forty pictures long.
void leavesOut(const Fault& fault) {
    const bool nameless = fault.name == "nameless";
    const Key good = key(1), bad = nameless ? Key{} : key(2);
    put(good);
    if (fault.name == "damaged") put(bad, "good.dna", false, true);
    if (fault.name == "refused") put(bad, "refused.dna");
    if (fault.name == "external") put(bad, "good.dna", true);
    if (fault.name == "unreadable") put(bad), away = hex(bad);
    Actor a(good), broken(bad, nameless ? 0 : 97), b(good);
    Actor* const scene[]{&a, &broken, &b};
    for (unsigned n = 0; n < 40; ++n) {
        const auto askedBefore = asked, leftOut = game::omittedShapes, direct = f::invalidations;
        equal(picture(scene), 2 * whole, "parts drawn of the other models");
        equal(game::omittedShapes - leftOut, 2, "shapes counted as left out in a picture");
        equal(asked - askedBefore, n ? 0 : 1 + fault.asked, "requests to the card in a picture");
        if (n) equal(f::invalidations - direct, 0, "draw queues emptied for a shape");
    }
    auto line = once("Native model ");
    check(line.find(fault.reason) != line.npos && line.find(hex(bad)) != line.npos, "the reason and the model: " + line);
    char expected[128];
    std::snprintf(expected, sizeof expected, "producer line 1, shape 5 (1 left out so far), value 0x%x, model %s", fault.code,
                  hex(bad, 8).c_str());
    line = once("Native shape left out:");
    check(line.find(expected) != line.npos, "the first shape left out: " + line);
    check(named == std::vector<const void*>{&broken.data}, "the player is told about this model, once");
}
// A card that was away gives its model back; until then it is asked less and less. A model that is
// not there is not asked for again.
void asksAgain() {
    put(key(1));
    put(key(2));
    away = hex(key(2));
    Actor a(key(1)), broken(key(2)), absent(key(3));
    Actor* const scene[]{&a, &broken, &absent};
    std::vector<unsigned> when;
    unsigned n = 0;
    const auto run = [&](unsigned end, unsigned parts) {
        for (; n < end; ++n) {
            const auto before = asked;
            equal(picture(scene), parts, "parts drawn");
            if (asked != before) when.push_back(n);
        }
    };
    run(900, whole);
    away.clear();
    run(960, whole);
    run(1100, 2 * whole);
    check(when == std::vector<unsigned>{0, 64, 192, 448, 960}, "the pictures that asked the card");
    equal(asked, 1 + 5 + 1, "requests to the card for the three models");
    once("Native model unreadable for now");
    once("Native model missing");
    check(named == std::vector<const void*>{&broken.data, &absent.data}, "the player is told about both models, once");
}
#if __has_include("native/model_loader.hpp")
// The loader tries a model again whose reads failed (model_loader.hpp). Once it has it, the draws have it,
// however long their pause still is.
void drawnOnceRead() {
    put(key(1));
    put(key(2));
    const SourceIdentity source{key(2), 97};
    {
        ModelCook made;
        made.load("sdmc:/3ds/zeldatp/native", source);
        const auto parts = made.parts();
        const auto bytes = [](const std::vector<std::byte>& of) { return fixture::Bytes(reinterpret_cast<const unsigned char*>(of.data()), reinterpret_cast<const unsigned char*>(of.data() + of.size())); };
        fixture::DataFile file;
        file.modelVersion = cooked::version;
        file.model(source.sha256, source.bytes, bytes(parts.cpu), bytes(parts.gpu));
        file.save("data.twilight");
    }
    namespace data = dusk::native::data;
    check(data::open("data.twilight") == data::Status::ready && !game::useReadyModels(), "the ready model's file");
    const auto damage = [at = long(data::entries()[data::models()[0].entry].offset)] {
        auto* file = std::fopen("data.twilight", "r+b");
        std::fseek(file, at, SEEK_SET);
        const int c = std::fgetc(file);
        std::fseek(file, at, SEEK_SET);
        std::fputc(c ^ 1, file);
        std::fclose(file);
    };
    // In lockstep a picture waits for the threads: its models do not depend on them.
    const models::Host host{+[] { return 32u << 20; }, +[] { return std::uint64_t(game::pictureCount) * 33333; }, +[] { return true; },
                            +[](const char* line) { lines.emplace_back(line); }};
    check(game::nativeLoader.start(game::nativeAssets, host, 5u << 20), "the loader starts");
    onPicture = [] { game::nativeLoader.pump(false); };
    models::hold(&source, source, false);
    damage();
    Actor a(key(1)), broken(key(2));
    Actor* const scene[]{&a, &broken};
    unsigned refusedFrom = 0, drawnFrom = 0;
    for (unsigned n = 1; n <= 700 && !drawnFrom; ++n) {
        if (n == 420) damage(); // The byte is right again. The loader's next try is in picture 451, the draws' pause ends in 660.
        const auto leftOut = game::omittedShapes;
        const auto parts = picture(scene);
        if (!refusedFrom && game::omittedShapes != leftOut) refusedFrom = n;
        if (parts != whole) equal(parts, 2 * whole, "parts drawn once it is there"), drawnFrom = n;
    }
    check(refusedFrom > 200 && refusedFrom < 220, "the draws wait for four reads: " + std::to_string(refusedFrom));
    check(drawnFrom > 440 && drawnFrom < 460, "drawn as soon as it is read: " + std::to_string(drawnFrom));
    for (unsigned n = 0; n < 5; ++n) equal(picture(scene), 2 * whole, "parts drawn from then on");
    equal(asked, 2, "requests for the banks: the first model's, and to make the second one ready");
    once("Native model unreadable for now");
    game::nativeLoader.stop();
}
#endif
// The game reuses an actor's address for another actor (J3DModel has no destructor call there).
void reusedAddress() {
    put(key(1));
    Actor actor(key(1));
    Actor* const scene[]{&actor};
    equal(picture(scene), whole, "parts drawn");
    for (unsigned n = 0; n < 30; ++n) {
        // Five pictures of a missing model, five of the one that is there.
        const bool missing = n / 5 % 2 == 0;
        actor.show(key(missing ? 2 : 1));
        const auto before = asked, leftOut = game::omittedShapes, direct = f::invalidations;
        equal(picture(scene), missing ? 0 : whole, "parts drawn");
        equal(game::omittedShapes - leftOut, missing ? 2 : 0, "shapes counted as left out in a picture");
        equal(asked - before, n % 5 ? 0 : 1, "requests to the card in a picture");
        equal(f::invalidations - direct, n % 5 ? 0 : 1, "draw queues emptied for a shape");
    }
    once("Native model ");
}
// Another instance of a model that is here, and the address of an instance that is gone with another such
// model, are bound on their way into the queue: it goes on. A record names the model, not the instance:
// only the model's end, and that of an image the game paints, wait for the queue.
void boundOnTheWay() {
    put(key(1));
    put(key(2));
    Actor a(key(1)), b(key(2)), moved(key(2)), newcomer(key(1)), late(key(1));
    const auto& s = game::queueStatistics();
    const auto look = [&](std::vector<Actor*> scene, unsigned direct, unsigned here, unsigned emptied, const char* what, unsigned taken = 0) {
        const auto sequences = f::invalidations, notBound = unsigned(s.notBound), bound = unsigned(s.boundHere), before = drains;
        const auto memory = nativeMock::allocationCalls;
        equal(picture(scene), unsigned(scene.size()) * whole, (std::string("parts drawn: ") + what).c_str());
        equal(f::invalidations - sequences, direct, (std::string("draw queues emptied for a shape: ") + what).c_str());
        equal(s.notBound - notBound, direct, (std::string("instances left to the GPU's owner: ") + what).c_str());
        equal(s.boundHere - bound, here, (std::string("instances bound on their way: ") + what).c_str());
        equal(drains - before, emptied, (std::string("times the queue was emptied: ") + what).c_str());
        equal(nativeMock::allocationCalls - memory, taken, (std::string("GPU memory taken: ") + what).c_str());
    };
    picture(std::vector<Actor*>{&a, &b, &moved});
    look({&a, &b, &moved}, 0, 0, 1, "nothing new");
    moved.show(key(1));
    look({&a, &newcomer, &b, &moved, &a}, 0, 2, 1, "a new instance and an address used again");
    game::setBindInQueue(false);
    look({&late, &a}, 1, 0, 1, "the former way");
    game::setBindInQueue(true);

    const auto held = [&](const char* what, bool waits, const std::function<void()>& change) {
        onQueued = [what, waits, change] {
            const auto records = queued.size();
            check(records > 1, "records in the queue");
            change();
            equal(queued.size(), waits ? 0 : records, what);
        };
    };
    held("records left after an instance is forgotten", false, [&] { game::forget(&newcomer); });
    look({&newcomer, &a, &b}, 0, 0, 1, "an instance forgotten while its draws wait");
    held("records left after a model's last instance is forgotten, which unloads it", true, [&] { game::forget(&b); });
    look({&b, &a}, 0, 0, 1, "a model unloaded while its draws wait");
    alignas(32) std::array<std::uint8_t, 32> header{1};
    const std::array<std::uint8_t, 64> dots{};
    const std::array<std::uint32_t, 256> colours{};
    const auto paint = [&] { return game::writeFlatIndexedImage(header.data(), 8, 8, dots.data(), 8, colours.data()); };
    held("records left after an image is painted", false, [&] { check(paint(), "a painted image"); });
    look({&a, &moved}, 0, 0, 1, "an image painted", 1);
    held("records left after it is given back", true, [&] { game::forgetFlatImage(header.data()); });
    look({&a, &moved}, 0, 0, 1, "it is given back while draws wait");
    onQueued = {};

    // The vertices the game deforms are the only memory of its own that a record reads.
    lent.clear();
    const std::array<float, 9> arrays{}; // A position, and two normals behind it.
    moved.model.mDeformData = &arrays;
    moved.model.arrays = {arrays.data(), nullptr, 1, 0};
    look({&a, &moved, &a}, 0, 0, 1, "a model the game deforms");
    check(lent == std::vector<Lent>{{3, &arrays[0], &arrays[0] + 3}, {4, &arrays[0], &arrays[0] + 3}}, "the records that read the game's memory");
    lent.clear();
    moved.model.arrays = {arrays.data(), arrays.data() + 3, 1, 2};
    look({&moved}, 0, 0, 1, "a model the game deforms, with its normals");
    check(lent == std::vector<Lent>{{1, &arrays[0], &arrays[0] + 9}, {2, &arrays[0], &arrays[0] + 9}}, "the memory both arrays take");
}
// The image a refraction's coordinates are made of, by instance: 8 by 8 texels in the actor's own archive.
std::map<const void*, const std::uint8_t*> warpImages;
// As J3DModel.cpp nativeUnitWarp makes it: the record keeps the image's address, not its texels.
UnitWarp warpOf(const std::uint8_t* texels) {
    warp::Image image;
    image.texels = {texels, 64};
    image.width = image.height = 8;
    image.format = 1; // GX_TF_I8
    image.wrapS = image.wrapT = 1;
    image.magFilter = 1;
    UnitWarp out;
    out.setImage(image);
    const float rows[2][3]{{.5f, 0, .25f}, {0, -.75f, 0}};
    check(warp::hardwareMatrix(rows, 1, out.effect.matrix), "a warp's matrix");
    out.width = out.height = 16;
    return out;
}
// The coordinates are made where the records are drawn. An archive that goes, or is written over, while
// one of those waits must wait too, as it does for a deformed model.
void refraction() {
    put(key(1));
    Actor a(key(1)), fire(key(1));
    std::array<std::uint8_t, 64> texels;
    for (unsigned n = 0; n < texels.size(); ++n) texels[n] = std::uint8_t(n * 3);
    warpImages[&fire] = texels.data();
    static std::vector<float> made;
    nativeMock::seen = [] {
        const auto& b = nativeMock::buffer;
        if (const auto* at = static_cast<const float*>(b.warp)) made.insert(made.end(), at, at + 2 * b.warpCount);
    };
    const auto look = [&] {
        made.clear();
        lent.clear();
        equal(picture(std::vector<Actor*>{&a, &fire, &a}), 3 * whole, "parts drawn");
        return made;
    };
    look();
    const auto right = look();
    check(right.size() >= 2 && right[0] != 0, "the refraction moves its coordinates");
    const void *first = texels.data(), *end = texels.data() + texels.size();
    check(lent == std::vector<Lent>{{3, first, end}, {4, first, end}}, "the records that read the image of a refraction");
    onQueued = [&] {
        // native_queue_ctru.cpp overlapSync, all the records still waiting.
        if (!lent.empty()) drain();
        texels.fill(0xe1); // What takes the archive's memory next.
    };
    check(look() == right, "coordinates made of the image the actor had");
    onQueued = {};
    nativeMock::seen = nullptr;
}
// The store has 512 places for instances, and those of a room that was left keep theirs for a while. An
// instance bound on its way into the queue that finds none goes to the GPU's owner, who takes back the
// places of what is not drawn any more: nothing is left out.
void placesTaken() {
    put(key(1));
    std::vector<std::unique_ptr<Actor>> actors;
    std::vector<Actor*> all;
    for (unsigned n = 0; n < 512; ++n) all.push_back(actors.emplace_back(std::make_unique<Actor>(key(1))).get());
    for (unsigned n = 0; n < all.size(); n += 128)
        equal(picture(std::span(all).subspan(n, 128)), 128 * whole, "parts drawn of the room that is left");
    std::vector<Actor*> room(all.begin(), all.begin() + 4);
    for (unsigned n = 0; n < 2; ++n) equal(picture(room), room.size() * whole, "parts drawn of what stays");
    const auto& s = game::queueStatistics();
    for (unsigned n = 0; n < 4; ++n) {
        const auto direct = s.notBound;
        room.push_back(actors.emplace_back(std::make_unique<Actor>(key(1))).get());
        equal(picture(room), room.size() * whole, "parts drawn with a new instance");
        equal(s.notBound - direct, !n, "instances left to the GPU's owner");
    }
    equal(game::omittedShapes, 0, "shapes left out");
    equal(named.size(), 0, "models the player is told about");
}
// The shapes of a model that follow each other in a pass find its binding once: not when another model's
// come between, nor in the next pass, nor when the instance has been forgotten on the way.
void foundOnce() {
    put(key(1));
    put(key(2));
    Actor a(key(1)), another(key(1)), b(key(2)), broken(key(3));
    auto& once = game::boundOnce;
    const auto& s = game::queueStatistics();
    const auto look = [&](std::vector<Actor*> scene, unsigned known, unsigned parts, unsigned here, const char* what) {
        const auto before = once.known, shapes = once.shapes, bound = unsigned(s.boundHere);
        equal(picture(scene), parts, (std::string("parts drawn: ") + what).c_str());
        equal(once.known - before, known, (std::string("shapes of the last one's model: ") + what).c_str());
        equal(once.shapes - shapes, 2 * scene.size(), (std::string("shapes queued: ") + what).c_str());
        equal(s.boundHere - bound, here, (std::string("instances bound on their way: ") + what).c_str());
    };
    picture(std::vector<Actor*>{&a, &another, &b});
    look({&a}, 1, whole, 0, "one model");
    look({&a}, 1, whole, 0, "the same in the next picture");
    look({&a, &a, &b, &a}, 5, 4 * whole, 0, "a model twice, then others");
    look({&a, &broken, &a}, 2, 2 * whole, 0, "a model that is not there");
    once.on = false;
    look({&a, &a, &b}, 0, 3 * whole, 0, "the former way");
    once.on = true;
    onNext = [&] { game::forget(&a); };
    look({&a, &a, &b}, 3, 3 * whole, 1, "forgotten between its shapes");
    onNext = {};
    look({&a, &b}, 2, 2 * whole, 1, "bound again");
}
// A game folder without models: more of them than the engine remembers.
void manyMissing() {
    std::vector<std::unique_ptr<Actor>> actors;
    std::vector<Actor*> all;
    for (unsigned n = 0; n < 300; ++n) all.push_back(actors.emplace_back(std::make_unique<Actor>(key(100 + n))).get());
    const std::span<Actor* const> room = std::span(all).first(200), next = std::span(all).subspan(200);
    unsigned leftOut = 0;
    for (const auto& scene : {room, next, room}) {
        for (unsigned n = 0; n < 3; ++n) {
            const auto before = asked;
            equal(picture(scene), 0, "parts drawn");
            equal(asked - before, n ? 0 : scene.size(), "requests to the card in a picture");
            equal(game::omittedShapes, leftOut += 2 * unsigned(scene.size()), "shapes counted as left out");
        }
    }
}
// Without a draw queue the whole sequence is drawn at once.
void withoutQueue() {
    f::queueOn = false;
    put(key(1));
    Actor a(key(1)), broken(key(2)), b(key(1));
    Actor* const scene[]{&a, &broken, &b};
    for (unsigned n = 0; n < 10; ++n) {
        const auto before = asked, leftOut = game::omittedShapes, direct = f::invalidations;
        equal(picture(scene), 2 * whole, "parts drawn of the other models");
        equal(game::omittedShapes - leftOut, 2, "shapes counted as left out in a picture");
        equal(asked - before, n ? 0 : 2, "requests to the card in a picture");
        equal(f::invalidations - direct, 1, "direct sequences in a picture");
    }
}
// The memory has no room for a model. It gets one more picture, when a load may do without the images
// of texture patterns (GameAssets::sparePatterns, once in 90 pictures). Then the others are drawn
// without it, and it is asked for again soon, and then less and less.
void memoryFull() {
    put(key(1));
    put(key(2));
    Actor a(key(1)), late(key(2));
    Actor* const scene[]{&a, &late};
    equal(picture(std::span(scene).first(1)), whole, "parts drawn of a model that has its memory");
    std::vector<unsigned> when;
    for (unsigned n = 0; n < 200; ++n) {
        // The memory is short for 130 pictures.
        nativeMock::failAllocationAt = n < 130 ? nativeMock::allocationCalls + 1 : 0;
        const auto before = asked, leftOut = game::omittedShapes;
        const unsigned drawn = picture(scene);
        const bool there = n >= 190, waits = n == 0 || n == 125;
        equal(drawn, there ? 2 * whole : whole, "parts drawn");
        equal(game::omittedShapes - leftOut, there || waits ? 0 : 2, "shapes counted as left out in a picture");
        if (asked != before) when.push_back(n);
    }
    check(when == std::vector<unsigned>{0, 1, 5, 13, 29, 61, 125, 126, 190}, "the pictures that asked the card");
    const auto line = once("Native model without room in memory");
    check(line.find(hex(key(2))) != line.npos, "the model without room: " + line);
    check(named == std::vector<const void*>{&late.data}, "the player is told about this model, once");
}
// The first model that finds no room ends the loads of its picture (GameAssets::memoryRefusals). The ones
// after it were not tried: each is, in a later picture, and one that fits is drawn.
void roomForSome() {
    put(key(1));
    put(key(2));
    put(key(3), "small.dna");
    Actor large(key(1)), another(key(2)), small(key(3));
    small.first.next = nullptr; // The small model has no shape 8.
    Actor* const scene[]{&large, &another, &small};
    auto& engine = game::renderer();
    auto extra = engine.limitsInUse().textureBytes - engine.statistics().textureBytes - 512;
    for (unsigned side = 1024; side >= 8; side /= 2)
        for (const std::size_t bytes = side * side; extra >= bytes; extra -= bytes)
            check(bool(engine.createTexture({std::uint16_t(side), std::uint16_t(side), TextureFormat::l8},
                                            std::vector<std::byte>(bytes))), "memory is taken");
    // A picture for each: the one that is waited, and one for each large model.
    for (unsigned n = 0; n < 200; ++n) equal(picture(scene), n > 2, "parts drawn of the model that has room");
    check(named == std::vector<const void*>{&large.data, &another.data}, "the player is told about the two without room, once");
}
// More models in one picture than the engine has places for.
struct Crowd {
    std::vector<std::unique_ptr<Actor>> actors;
    std::vector<Actor*> all;
    Crowd() {
        for (unsigned n = 0; n < 300; ++n) {
            put(key(100 + n), "small.dna");
            all.push_back(actors.emplace_back(std::make_unique<Actor>(key(100 + n))).get());
            all.back()->first.next = nullptr; // The small model has no shape 8.
        }
    }
};
void tooManyModels() {
    Crowd crowd;
    const auto& all = crowd.all;
    const unsigned places = picture(all);
    check(places >= 128 && places < all.size(), "a crowd without a place for all: " + std::to_string(places));
    for (unsigned n = 0; n < 70; ++n) equal(picture(all), places, "models drawn");
    equal(named.size(), all.size() - places, "models the player is told about");
    // Another room with fewer of them.
    for (unsigned n = 0; n < 70; ++n) picture(std::span(all).last(20));
    equal(picture(std::span(all).last(20)), 20, "models drawn in the next room");
}
// A diagnostic build that leaves missing models out (native-missing-skip.txt) still stops for the memory.
void memoryStops() {
    put(key(1));
    Actor broken(key(2)), actor(key(1));
    Actor* const scene[]{&broken, &actor};
    equal(picture(std::span(scene).first(1)), 0, "parts drawn of a missing model");
    const auto leftOut = game::omittedShapes;
    nativeMock::failAllocationAt = nativeMock::allocationCalls + 1;
    equal(picture(scene), 0, "parts drawn in the picture that waits for memory");
    nativeMock::failAllocationAt = nativeMock::allocationCalls + 1;
    const auto why = stopOf(scene);
    check(why.starts_with("Allocation shape 5"), "the stop without memory: " + why);
    equal(picture(scene), whole, "parts drawn when there is memory again");
    const Crowd crowd;
    const auto full = stopOf(crowd.all);
    check(full.starts_with("Asset limit shape 5"), "the stop with every place taken: " + full);
    equal(game::omittedShapes - leftOut, 3 * 2, "shapes counted as left out, the missing model's alone");
    once("Native model ");
}
// The line on the lower screen: the model's file, or how many models there are.
void names() {
    struct Entry { unsigned type_flags_and_name_offset; };
    struct Archive {
        std::vector<Entry> files;
        const char* mStringTable;
        unsigned countFile() const { return unsigned(files.size()); }
        const Entry* findIdxResource(unsigned n) const { return &files[n]; }
    };
    struct Info {
        const char* name;
        Archive* archive;
        void** mRes;
        Archive* getArchive() const { return archive; }
        const char* getArchiveName() const { return name; }
    };
    int one, two, other;
    Archive object{{{0x11000000}, {0x11000008}}, "one.bck\0two.bmd"}, stage{{{0x11000000}}, "model.bmd"};
    void* objects[]{&one, &two};
    void* models[]{&other};
    // An empty place, an archive still loading, and two that are loaded.
    Info infos[]{{"", nullptr, nullptr}, {"Loading", &stage, nullptr}, {"Alink", &object, objects}, {"R01_00", &stage, models}};
    char file[40] = "";
    using dusk::companion::modelFile;
    check(modelFile(infos, &two, file) && !std::strcmp(file, "Alink/two.bmd"), std::string("a model of an object: ") + file);
    check(modelFile(infos, &other, file) && !std::strcmp(file, "R01_00/model.bmd"), std::string("a model of a room: ") + file);
    check(!modelFile(infos, infos, file) && !modelFile(infos, nullptr, file), "a model of no archive");
    dusk::companion::LeftOutModels leftOut;
    std::vector<std::string> shown;
    const auto show = [&](unsigned times) {
        for (unsigned n = 0; n < times; ++n) leftOut.show([&](const char* line) { shown.emplace_back(line); });
    };
    show(2);
    leftOut.add("R01_00/model.bmd");
    show(2);
    leftOut.add("Alink/one.bmd");
    leftOut.add("Alink/two.bmd");
    show(2);
    leftOut.add(std::string(80, 'x').c_str());
    show(2);
    check(shown == std::vector<std::string>{"Not drawn: R01_00/model.bmd", "Not drawn (3): Alink/two.bmd",
                                            "Not drawn (4): " + std::string(48, 'x')}, "the lines on the lower screen");
}
void stops() {
    put(key(1));
    Actor a(key(1)), broken(key(2));
    Actor* const scene[]{&a, &broken};
    const auto why = stopOf(scene);
    check(why.starts_with("Missing model shape 5") && why.find(hex(key(2))) != why.npos, "the stop at a missing model: " + why);
    equal(game::omittedShapes + lines.size() + named.size(), 0, "shapes left out and words about them");
}
}

std::FILE* countedOpen(const char* path, const char* mode) {
    if (std::strstr(path, ".dna")) {
        ++asked;
        if (!away.empty() && std::strstr(path, away.c_str())) {
            errno = EIO;
            return nullptr;
        }
    }
    return std::fopen(path, mode);
}
namespace nativePacketFixture {
void OSReport(const char* format, ...) {
    char line[512];
    va_list values;
    va_start(values, format);
    std::vsnprintf(line, sizeof line, format, values);
    va_end(values);
    lines.emplace_back(line);
}
void OSPanic(const char*, int, const char* format, ...) {
    char line[1024];
    va_list values;
    va_start(values, format);
    std::vsnprintf(line, sizeof line, format, values);
    va_end(values);
    throw std::runtime_error(line);
}
// J3DModel.cpp's nativeGameParameters.
bool parameters(const void* instance, const UniformBinding& binding, DrawUniforms& out, void*) noexcept {
    for (unsigned i = 0; i < 4; ++i) out.viewProjection[i][i] = 1;
    out.palette.count = binding.paletteCount;
    out.material.suppliedMask = 1;
    if (const auto at = warpImages.find(instance); at != warpImages.end()) {
        out.warps[0] = warpOf(at->second);
        out.warpCount = 1;
    }
    return true;
}
}

int main(int, char** argv) {
    const std::string_view name = argv[1];
    if (name == "route") game::stopsAtUnusable() = true; // As a test route does.
    f::surface = &surface;
    f::queueOn = true;
    game::logLine = [](const char* line) { lines.emplace_back(line); };
    game::leftOutNotice() = [](const void* data) { named.push_back(data); };
    const bool started = game::initialize(&surface, 4u << 20); // Room for the draws of more models than it holds.
    game::setDrawQueue([](const void* record, std::size_t bytes) {
        queued.emplace_back(bytes / 4);
        std::memcpy(queued.back().data(), record, bytes);
        return true;
    }, drain, [](const void* from, const void* to) { lent.push_back({queued.size(), from, to}); });
    try {
        if (!started) throw std::runtime_error("the engine did not start");
        if (name == "route" || name == "diagnostic") stops();
        else if (name == "again") asksAgain();
#if __has_include("native/model_loader.hpp")
        else if (name == "read") drawnOnceRead();
#endif
        else if (name == "address") reusedAddress();
        else if (name == "way") boundOnTheWay();
        else if (name == "warp") refraction();
        else if (name == "table") placesTaken();
        else if (name == "once") foundOnce();
        else if (name == "many") manyMissing();
        else if (name == "direct") withoutQueue();
        else if (name == "memory") memoryFull();
        else if (name == "room") roomForSome();
        else if (name == "crowd") tooManyModels();
        else if (name == "shortage") memoryStops();
        else if (name == "names") names();
        else for (const auto& fault : faults)
            if (fault.name == name || (name == "switch" && fault.name == "missing")) leavesOut(fault);
    } catch (const std::runtime_error& stop) {
        check(false, std::string("the game stopped: ") + stop.what());
    }
    std::printf("%s %s: %u checks, %u failed\n", failures || !checks ? "FAIL" : "PASS", argv[1], checks, failures);
    return failures || !checks;
}
