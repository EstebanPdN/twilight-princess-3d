#pragma once
// Which ready model the loader (model_loader.hpp) reads next, and which one
// leaves memory first. No file, thread or allocation in here, so that the host
// test plays whole scenes with it (tests/model_queue_test.cpp). Game thread.
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace dusk::pica::models {
// How soon the game wants a model. archive: a resource archive in memory has
// it. scene: that archive is a cutscene's, whose models are made in the very
// tick that first draws them (d_a_demo00.cpp). created: a model of it was
// made. drawn: a draw did not find it.
enum class Need : std::uint8_t { none, archive, scene, created, drawn };
enum class Place : std::uint8_t { out, coming, here };
enum class Start : std::uint8_t { begun, noReader, noMemory };

struct Row {
    void* asset;                    // here: the asset store's.
    std::uint32_t bytes;            // Linear memory it takes.
    std::uint32_t order;            // Its place among the requests.
    std::uint32_t asked;            // The picture it was last asked for by name.
    std::uint32_t used;             // The picture it was last drawn in, or came in.
    std::uint32_t after;            // Not read before this picture.
    std::uint32_t missed;           // The last picture drawn without it.
    std::uint16_t archives, scenes; // Archives in memory that have it, and the cutscenes among them.
    Need ask; Place place;
    std::uint8_t failures;          // Reads that failed, one after another, up to neverAgain.
    std::uint8_t waits;             // Pictures it is needed in and finds no memory, up to noRoomPictures.
    bool listed;
    bool drawn;                     // Since it came.
    bool late;                      // A draw did not find it, since it last left.
    bool orphan;                    // Its last archive left memory.
    bool soon;                      // Out, and its read waits only for a reader or for memory on its way back.
};

class Queue {
public:
    // Stays free for everything else, whatever is read ahead; twice as much
    // is asked for, so that what made room for others does not come back.
    static constexpr std::uint32_t floorBytes = 1u << 20;
    // Beyond the pool, models come ahead only while this much stays free.
    static constexpr std::uint32_t spareBytes = 4u << 20;
    static constexpr unsigned idlePictures = 90, orphanPictures = 150, retryPictures = 30, pausePictures = 300;
    // After so many failures the draws no longer wait for a model, and after
    // so many it is tried once an hour.
    static constexpr unsigned maxFailures = 3, neverAgain = 12;
    static constexpr unsigned noRoomPictures = 4; // In the first one what the picture before drew cannot leave.
    // Percent of the renderer's slots up to which models are read ahead, and a
    // cutscene's: the largest needs 301 of 400 materials (Demo26_00).
    static constexpr unsigned aheadSlots = 70, sceneSlots = 85;
    static constexpr unsigned slotsFor(Need need) { return need == Need::scene ? sceneSlots : aheadSlots; }
    static constexpr std::int32_t gateMilliseconds = 2000;

    Row* rows{};
    std::uint32_t pool{};    // Bytes always granted to models that nothing has drawn yet.
    std::uint32_t clock{1};  // Pictures.
    std::uint32_t changes{}; // Goes up with whatever may start a read.
    std::uint32_t ahead{};   // Bytes here or coming that nothing has drawn.
    std::uint32_t resume{};  // Nothing is read ahead before this picture.
    unsigned overflows{}, gatesTimedOut{};

    // An archive comes into memory, with models or without: its number in their
    // order, or 0 once it has arrived.
    std::uint32_t enter(const void* owner) {
        if (const auto number = numberOf(owner)) return number;
        const auto end = std::remove_if(fresh.begin(), fresh.begin() + news, [this](const Fresh& f) { return f.number <= told; });
        news = unsigned(end - fresh.begin());
        if (news == fresh.size()) return 0; // The game has 192 places for them.
        fresh[news++] = {owner, ++archives};
        return archives;
    }
    // This model is in it (bytes 0: a model that has no ready form; its images
    // may still make it one, see holdToo).
    void hold(const void* owner, unsigned row, std::uint32_t bytes, bool scene) { hold(owner, enter(owner), row, bytes, scene); }
    // The game gave a model of its archives images from elsewhere, and so made
    // it another one (mDoExt_setupStageTexture, mDoExt_setupShareTexture).
    void holdToo(unsigned base, unsigned made, std::uint32_t bytes) {
        for (unsigned n = 0, all = holds; n < all; ++n)
            if (held[n].row == base) hold(held[n].owner, held[n].number, made, bytes, held[n].scene);
    }
    void release(const void* owner) {
        for (unsigned n = 0; n < news; ++n) if (fresh[n].owner == owner) { fresh[n] = fresh[--news]; break; }
        for (unsigned n = 0; n < holds;) {
            if (held[n].owner != owner) { ++n; continue; }
            auto& r = rows[held[n].row];
            r.scenes -= held[n].scene;
            if (!--r.archives) { r.orphan = true; r.ask = Need::none; }
            held[n] = held[--holds];
            ++changes;
        }
    }
    void ask(unsigned row, std::uint32_t bytes, Need need) {
        auto& r = rows[row];
        if (need >= this->need(r)) { r.ask = need; r.asked = clock; }
        if (r.place != Place::out) return;
        if (!r.failures) r.after = 0;
        want(row, bytes);
    }
    // False while a model that `owner` (null: any archive) brought is on its
    // way, or one of an archive that entered before it: what the archive is for
    // waits with being made. The disc brings them one after another, and an
    // actor may look only once for the one whose archive came first (Zant's
    // Hand for its Sol, daE_ZH_c::create). Not for ever, and by the time of
    // day: pictures stand still while nothing is drawn. Once it has arrived it
    // stays so, and all before it, whatever their models do later.
    bool arrived(const void* owner, std::uint32_t milliseconds) {
        const auto number = owner ? numberOf(owner) : archives;
        if (!number) return true;
        bool all = true;
        for (auto& h : std::span(held.data(), holds)) {
            if (h.number > number || (owner && h.number <= told)) continue;
            const auto& r = rows[h.row];
            if (r.place == Place::here || r.failures || (r.place == Place::out && !r.soon)) continue; // A read that failed is not waited for again.
            if (!h.since) h.since = std::max<std::uint32_t>(milliseconds, 1);
            if (std::int32_t(milliseconds - h.since) < gateMilliseconds) all = false;
            else if (!h.over) { h.over = true; ++gatesTimedOut; }
        }
        if (all) tell(owner);
        return all;
    }
    // It has arrived, though nobody looked for its models.
    void tell(const void* owner) { told = std::max(told, owner ? numberOf(owner) : archives); }

    Need need(const Row& r) const {
        // What nothing draws any more, or was made and never drawn, is only what its archive makes it.
        if (r.ask != Need::none && clock - r.asked < (r.ask == Need::drawn ? 60u : 600u)) return r.ask;
        return r.scenes ? Need::scene : r.archives ? Need::archive : Need::none;
    }

    // When a model leaves, if room is made: the lowest first, `stays` never.
    // Nothing that the last picture drew leaves, nor what was just made.
    enum Turn : std::uint8_t { orphaned, unseen, idle, unseenScene, seen, stays };
    Turn turn(const Row& r) const {
        const auto since = clock - r.used;
        if (r.place != Place::here || since < 2) return stays;
        if (r.orphan) return orphaned;
        if (r.drawn) return since < idlePictures ? seen : idle;
        const auto n = need(r);
        return n >= Need::created ? stays : n == Need::scene ? unseenScene : unseen;
    }
    // The first to leave, or null.
    Row* leaver(Turn last) const {
        Row* best = nullptr;
        for (const auto n : known()) {
            auto& r = rows[n];
            const auto t = turn(r);
            if (t > last || (best && (t > turn(*best) || (t == turn(*best) && clock - r.used <= clock - best->used)))) continue;
            best = &r;
        }
        return best;
    }
    // What may leave for a model that is needed this much. What comes ahead
    // pushes out only what is wanted less, so nothing goes back and forth.
    static constexpr Turn last(Need need) { return need >= Need::created ? seen : need == Need::scene ? idle : orphaned; }

    // One picture's reads, the most needed first, and what leaves to make room
    // for them. World: free() is the linear memory models may have; slots() the
    // percent they take of the renderer's; read(Row&) finds memory and a reader
    // for one and calls coming(); evict(Row&); noRoom(Row&), once: a needed
    // model waits for memory. What leaves gives its memory back at the next
    // picture: reads wait until then.
    template<class World> void plan(World& world) {
        auto free = world.free();
        const auto slots = world.slots();
        bool open = true;
        const auto leave = [&](Turn last) -> std::uint32_t {
            auto* r = leaver(last);
            if (!r || !world.evict(*r)) return 0;
            open = false;
            out(*r, clock);
            return r->bytes;
        };
        if (free < floorBytes)
            for (auto back = free; back < 2 * floorBytes;) { const auto bytes = leave(unseenScene); if (!bytes) break; back += bytes; }
        // Long enough for a player who turns round in the door.
        for (Row* r; (r = leaver(orphaned)) && clock - r->used >= orphanPictures && world.evict(*r);) out(*r, clock);
        Room room;
        const auto wait = [&](Row& r) { if (r.waits < noRoomPictures && ++r.waits == noRoomPictures) world.noRoom(r); };
        for (const auto n : line()) {
            auto& r = rows[n];
            const auto needed = need(r);
            const auto limit = last(needed);
            r.soon = !open;
            if (!open || (needed < Need::created && clock < resume)) continue;
            if (needed < Need::created && slots >= slotsFor(needed)) {
                r.soon = leave(limit) != 0;
                continue;
            }
            if (!fits(r, free, ahead)) {
                if (room.last != limit) room = without(limit);
                if (fits(r, free + room.bytes, room.ahead)) // Else nothing leaves in vain.
                    for (auto back = free; !fits(r, back, ahead);) { const auto bytes = leave(limit); if (!bytes) break; back += bytes; }
                else if (needed >= Need::created) wait(r);
                r.soon = !open;
                continue;
            }
            switch (world.read(r)) {
            case Start::begun: free = world.free(); break;
            case Start::noReader: open = false; r.soon = true; break;
            case Start::noMemory: // As much is free, but not in one piece.
                if (needed < Need::created) { r.after = clock + retryPictures; break; }
                wait(r);
                resume = clock + pausePictures; // Or what leaves now would take the place again.
                for (std::uint32_t back = 0; back < r.bytes;) { const auto bytes = leave(limit); if (!bytes) break; back += bytes; }
                r.soon = !open;
                break;
            }
        }
        if (slots > sceneSlots) leave(idle); // One a picture, and nothing waits for it.
    }

    void coming(Row& r) { r.place = Place::coming; r.drawn = r.soon = false; ahead += r.bytes; }
    void came(Row& r, void* asset) {
        r.place = Place::here; r.asset = asset; r.used = clock; r.failures = r.waits = 0; r.late = false;
        ++changes; // A reader is free.
    }
    void seenNow(Row& r) { r.used = clock; if (!r.drawn) { r.drawn = true; ahead -= r.bytes; } }
    // It left, or did not come: to the end of the line.
    void out(Row& r, std::uint32_t after) {
        if (!r.drawn) ahead -= r.bytes;
        r.place = Place::out; r.asset = nullptr; r.drawn = false; r.after = after; r.order = ++serial; ++changes;
        for (auto& h : std::span(held.data(), holds)) if (&rows[h.row] == &r) { h.since = 0; h.over = false; }
    }
    // The read failed. Tried again after a second, and after twice as long each
    // time: a place that the card cannot read holds up every other reader.
    void failed(Row& r) { out(r, clock + (retryPictures << r.failures)); r.failures += r.failures < neverAgain; }
    bool broken(const Row& r) const { return r.failures > maxFailures; }
    // The card is out, which says nothing about the model: tried once a second.
    void unread(Row& r) { out(r, clock + retryPictures); r.failures = std::max<std::uint8_t>(r.failures, 1); }
    // It is back: whatever waits is tried at once.
    void again() {
        for (const auto n : known()) { rows[n].failures = 0; rows[n].after = 0; }
        ++changes;
    }

    // Every model that is wanted, coming or here.
    std::span<const std::uint16_t> known() const { return {list.data(), listed}; }

private:
    struct Fresh { const void* owner; std::uint32_t number; }; // An archive that has not arrived yet.
    struct Held { const void* owner; std::uint32_t number, since; std::uint16_t row; bool scene, over; }; // since: its first wait at arrived().
    struct Room { Turn last{stays}; std::uint32_t bytes{}, ahead{}; };
    std::array<Fresh, 256> fresh{};
    std::array<Held, 1024> held{};
    std::array<std::uint16_t, 1024> list{}, waiting{};
    unsigned news{}, holds{}, listed{};
    std::uint32_t serial{}, archives{}, told{}; // told: the archives up to this number have arrived.

    std::uint32_t numberOf(const void* owner) const {
        for (const auto& f : std::span(fresh.data(), news)) if (f.owner == owner && f.number > told) return f.number;
        return 0;
    }
    void hold(const void* owner, std::uint32_t number, unsigned row, std::uint32_t bytes, bool scene) {
        for (const auto& h : std::span(held.data(), holds)) if (h.owner == owner && h.row == row) return;
        if (holds == held.size()) { ++overflows; return; } // It is read when a model of it is made.
        held[holds++] = {owner, number, 0, std::uint16_t(row), scene, false};
        auto& r = rows[row];
        ++r.archives; r.scenes += scene; r.orphan = false;
        if (bytes) want(row, bytes);
    }

    void want(unsigned row, std::uint32_t bytes) {
        auto& r = rows[row];
        ++changes;
        if (r.listed) return;
        if (listed == list.size()) { ++overflows; return; }
        list[listed++] = std::uint16_t(row);
        r.listed = r.soon = true; r.bytes = bytes; r.order = ++serial;
    }
    // The models to read, the most needed first and then the longest waiting.
    std::span<const std::uint16_t> line() {
        unsigned count = 0;
        for (unsigned n = 0; n < listed;) {
            auto& r = rows[list[n]];
            if (r.place != Place::out) { ++n; continue; }
            if (need(r) == Need::none) {
                r.listed = r.orphan = false;
                r.failures = 0; r.after = 0; // Whoever wants it next tries it anew.
                list[n] = list[--listed];
                continue;
            }
            if (r.after > clock) r.soon = false;
            else waiting[count++] = list[n];
            ++n;
        }
        std::sort(waiting.begin(), waiting.begin() + count, [this](unsigned a, unsigned b) {
            const auto x = need(rows[a]), y = need(rows[b]);
            return x != y ? x > y : rows[a].order < rows[b].order;
        });
        return {waiting.data(), count};
    }
    bool fits(const Row& r, std::uint32_t free, std::uint32_t unseenBytes) const {
        if (need(r) >= Need::created) return free >= r.bytes;
        return free >= r.bytes + 2 * floorBytes && (unseenBytes + r.bytes <= pool || free >= r.bytes + spareBytes);
    }
    // What all that may leave up to `last` would give back.
    Room without(Turn last) const {
        Room room{last, 0, ahead};
        for (const auto n : known())
            if (const auto& r = rows[n]; turn(r) <= last) { room.bytes += r.bytes; if (!r.drawn) room.ahead -= r.bytes; }
        return room;
    }
};
}
