// The order in which models are read and in which they leave (model_queue.hpp),
// played picture by picture against a heap and readers of the test's own.
#undef NDEBUG
#include "../native/model_queue.hpp"
#include <cassert>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>
using namespace dusk::pica::models;

namespace {
constexpr std::uint32_t MiB = 1u << 20;

struct World {
    std::vector<Row> rows;
    std::unique_ptr<Queue> queue = std::make_unique<Queue>();
    std::uint32_t total, used{}, leaving{}, longest{~0u}; // longest: the largest free piece
    unsigned readers{16}, pictures{1};                    // pictures: how long a read takes
    unsigned each{}, others{};                            // percent of the renderer's slots: a model's, and what is taken anyway
    struct Reading { Row* row; unsigned left; };
    std::vector<Reading> reading;
    std::vector<unsigned> reads, evictions;
    unsigned refusals{}, tries{}, planned{~0u};
    Row* fails{};
    bool cardOut{};

    World(unsigned count, std::uint32_t memory, std::uint32_t pool) : rows(count), total(memory) { queue->rows = rows.data(); queue->pool = pool; }
    unsigned number(const Row& r) const { return unsigned(&r - rows.data()); }

    std::uint32_t free() const { return total - used; }
    unsigned slots() const { unsigned all = others; for (const auto& r : rows) if (r.place == Place::here) all += each; return all; }
    Start read(Row& r) {
        assert(r.place == Place::out && r.after <= queue->clock && r.listed);
        if (reading.size() == readers) return Start::noReader;
        assert(free() >= r.bytes);
        if (r.bytes > longest) { ++tries; return Start::noMemory; }
        used += r.bytes; queue->coming(r); reading.push_back({&r, pictures}); reads.push_back(number(r));
        return Start::begun;
    }
    bool evict(Row& r) {
        assert(r.place == Place::here && queue->clock - r.used >= 2);
        assert(r.drawn || queue->need(r) < Need::created);
        leaving += r.bytes; evictions.push_back(number(r));
        return true;
    }
    void noRoom(Row&) { ++refusals; }

    void picture() {
        auto& q = *queue;
        ++q.clock;
        used -= leaving; leaving = 0;
        for (std::size_t n = 0; n < reading.size();) {
            if (--reading[n].left) { ++n; continue; }
            auto& r = *reading[n].row;
            if (q.need(r) == Need::none) { used -= r.bytes; q.out(r, q.clock); }
            else if (cardOut) { used -= r.bytes; q.unread(r); }
            else if (&r == fails) { used -= r.bytes; q.failed(r); }
            else q.came(r, &r);
            reading.erase(reading.begin() + long(n));
        }
        if (q.changes != planned || q.clock % 8 == 0) { planned = q.changes; q.plan(*this); }
        std::uint32_t ahead = 0, memory = leaving;
        for (const auto& r : rows) {
            assert((r.place == Place::here) == (r.asset != nullptr));
            if (r.place != Place::out) { memory += r.bytes; assert(r.listed && !r.soon); if (!r.drawn) ahead += r.bytes; }
        }
        assert(ahead == q.ahead && memory == used && used <= total);
    }
    void run(unsigned count) { while (count--) picture(); }
    // The game draws it: true when it is there.
    bool draw(unsigned n, std::uint32_t bytes) {
        auto& r = rows[n];
        if (r.place == Place::here) { queue->seenNow(r); return true; }
        r.missed = queue->clock; queue->ask(n, bytes, Need::drawn);
        return false;
    }
    bool here(unsigned n) const { return rows[n].place == Place::here; }
};
int archives[64]; // Their addresses name archives.

void order() {
    World w(8, 32 * MiB, 6 * MiB);
    auto& q = *w.queue;
    w.readers = 1;
    q.hold(&archives[0], 0, 1000, false); q.hold(&archives[0], 1, 1000, false);
    q.hold(&archives[1], 2, 1000, true); q.hold(&archives[1], 3, 1000, true);
    q.ask(4, 1000, Need::created);
    q.ask(5, 1000, Need::drawn);
    q.ask(1, 1000, Need::created); // Its archive asked before 4 did.
    w.run(12);
    assert((w.reads == std::vector<unsigned>{5, 1, 4, 2, 3, 0}));
    for (unsigned n = 0; n < 6; ++n) assert(w.here(n));
    assert(w.evictions.empty() && q.ahead == 6000);
}

void archivesCount() {
    World w(4, 32 * MiB, 6 * MiB);
    auto& q = *w.queue;
    q.hold(&archives[0], 0, 5000, false); q.hold(&archives[0], 0, 5000, false); // The same file twice in one archive.
    q.hold(&archives[1], 0, 5000, true);
    q.hold(&archives[1], 1, 0, true); // No ready form of its own ...
    q.holdToo(1, 2, 7000);            // ... but one with the stage's images.
    assert(w.rows[0].archives == 2 && w.rows[0].scenes == 1 && !w.rows[1].listed && w.rows[2].scenes == 1);
    w.run(3);
    assert(w.here(0) && !w.here(1) && w.here(2) && w.reads.size() == 2);
    q.release(&archives[1]);
    assert(q.need(w.rows[0]) == Need::archive && q.need(w.rows[2]) == Need::none && w.rows[2].orphan && !w.rows[0].orphan);
    w.run(Queue::orphanPictures - 10);
    assert(w.here(2)); // The archive may come back.
    q.hold(&archives[2], 2, 7000, false);
    w.run(2 * Queue::orphanPictures);
    assert(w.here(2) && w.evictions.empty());
    q.release(&archives[2]); q.release(&archives[0]);
    w.run(Queue::orphanPictures);
    assert(!w.here(0) && !w.here(2) && w.used == 0 && q.known().empty());
    q.ask(0, 5000, Need::created); // Made without its archive: nobody's orphan.
    w.run(3);
    w.draw(0, 5000);
    w.run(3 * Queue::orphanPictures);
    assert(w.here(0));
}

void gate() {
    World w(8, 8 * MiB, 6 * MiB);
    auto& q = *w.queue;
    w.pictures = 3;
    q.hold(&archives[0], 0, 1000, false);
    assert(!q.arrived(&archives[0], 0) && !q.arrived(&archives[0], 0)); // The clock starts there.
    assert(!q.arrived(&archives[0], 100) && q.arrived(&archives[1], 100) && !q.arrived(nullptr, 100));
    w.run(3);
    assert(!q.arrived(&archives[0], 200));
    w.run(1);
    assert(q.arrived(&archives[0], 200) && q.arrived(nullptr, 200));
    // Another archive's model has the only reader: this one's turn comes.
    w.readers = 1;
    q.hold(&archives[3], 4, 1000, false); q.hold(&archives[4], 5, 1000, false);
    w.run(1);
    assert(w.rows[4].place == Place::coming && w.rows[5].place == Place::out && !q.arrived(&archives[4], 200));
    w.run(6);
    assert(q.arrived(&archives[4], 200));
    w.readers = 16;
    // One that finds no room is not waited for.
    q.hold(&archives[1], 1, 9 * MiB, false);
    w.run(1);
    assert(q.arrived(&archives[1], 200));
    // Nor is any for longer than the limit, though no picture is drawn.
    q.hold(&archives[2], 2, 1000, false);
    assert(!q.arrived(&archives[2], 1000) && !q.arrived(&archives[2], 1000 + Queue::gateMilliseconds - 1));
    assert(q.arrived(&archives[2], 1000 + Queue::gateMilliseconds) && q.gatesTimedOut == 1);
    assert(q.arrived(&archives[2], 1000 + Queue::gateMilliseconds) && q.gatesTimedOut == 1);
    // One that left and comes back: its archive stays here, as in the original,
    // and so it does when its model gets images from elsewhere later. The next
    // archive that brings it waits, with the whole time again, and who asks for
    // all of them does.
    w.run(5);
    w.total = 2 * MiB; // Others took it.
    q.ask(3, 2 * MiB, Need::created);
    w.run(1);
    assert(!w.here(2) && q.arrived(&archives[2], 9000));
    w.total = 8 * MiB;
    for (unsigned n = 0; n < 12 && w.rows[2].place != Place::coming; ++n) w.run(1);
    assert(w.rows[2].place == Place::coming && q.arrived(&archives[2], 9000));
    q.holdToo(2, 6, 1000);
    assert(w.rows[6].soon && q.arrived(&archives[2], 9000));
    q.hold(&archives[5], 2, 1000, false);
    assert(!q.arrived(&archives[5], 9000) && !q.arrived(nullptr, 9000));
    assert(!q.arrived(&archives[5], 10999) && !q.arrived(nullptr, 10999));
    assert(q.arrived(&archives[5], 11000) && q.arrived(nullptr, 11000));
    // It is another one when it comes back into memory.
    w.run(5);
    q.release(&archives[2]);
    q.hold(&archives[2], 7, 1000, false);
    assert(!q.arrived(&archives[2], 12000));
}

// Archives arrive in the order in which they came into memory, as from the
// disc: Zant's Hand looks for the Sol once, when it is made (daE_ZH_c::create),
// and gives up without it. The Sol's archive came before its own.
void inTurn() {
    World w(8, 8 * MiB, 6 * MiB);
    auto& q = *w.queue;
    w.pictures = 3;
    q.hold(&archives[1], 1, 1000, false);
    w.run(4);
    assert(q.arrived(&archives[1], 1));
    q.release(&archives[1]);
    q.enter(&archives[0]); q.hold(&archives[0], 0, 1000, false); // The Sol's.
    q.enter(&archives[1]); q.hold(&archives[1], 1, 1000, false); // The Hand's: its model is here since the last room.
    q.enter(&archives[2]);                                       // One without models.
    assert(w.here(1) && !q.arrived(&archives[2], 100) && !q.arrived(&archives[1], 100) && !q.arrived(&archives[0], 100));
    w.run(4);
    assert(q.arrived(&archives[1], 200));
    // They wait for nothing that comes later, however often it does.
    for (unsigned n = 0; n < 1000; ++n) {
        q.enter(&archives[3]); q.hold(&archives[3], 3, 1000, false);
        assert(!q.arrived(&archives[3], 300) && q.arrived(&archives[0], 300) && q.arrived(&archives[1], 300) && q.arrived(&archives[2], 300));
        q.enter(&archives[4]);
        assert(!q.arrived(&archives[4], 300));
        q.release(&archives[3]); // Nor for one that left.
        assert(q.arrived(&archives[4], 300));
        q.release(&archives[4]);
    }
    // One that left before it had arrived comes back as the last one.
    q.enter(&archives[3]); q.release(&archives[3]);
    q.enter(&archives[4]); q.hold(&archives[3], 3, 1000, false);
    assert(!q.arrived(&archives[3], 300) && q.arrived(&archives[4], 300));
    q.release(&archives[3]); q.release(&archives[4]);
    // Two seconds are the limit for all that came before together.
    w.readers = 0;
    q.hold(&archives[3], 3, 1000, false); q.hold(&archives[4], 4, 1000, false); q.enter(&archives[5]);
    assert(!q.arrived(&archives[5], 1000) && !q.arrived(&archives[5], 2999) && !q.gatesTimedOut);
    assert(q.arrived(&archives[5], 3000) && q.gatesTimedOut == 2);
    assert(q.arrived(&archives[3], 3000) && q.arrived(&archives[4], 3000));
    // Whoever waits for all of them waits for those nobody asks for by name
    // (Always, Alink); from then on they have arrived. So have those that a test
    // in lockstep does not wait for.
    q.hold(&archives[6], 5, 1000, false);
    q.hold(&archives[7], 6, 1000, false);
    assert(!q.arrived(nullptr, 4000) && !q.arrived(&archives[6], 4000));
    w.readers = 16;
    w.run(4);
    assert(q.arrived(nullptr, 4000));
    q.holdToo(5, 7, 1000);
    assert(w.rows[7].soon && q.arrived(&archives[6], 4000) && !q.arrived(nullptr, 4000));
    q.hold(&archives[8], 2, 1000, false);
    assert(!q.arrived(&archives[8], 4000));
    q.tell(&archives[8]);
    assert(w.rows[2].soon && q.arrived(&archives[8], 4000));
}

void admission() {
    World w(8, 12 * MiB, 3 * MiB);
    auto& q = *w.queue;
    q.hold(&archives[0], 0, 3 * MiB, false); // The pool.
    q.hold(&archives[0], 1, 2 * MiB, false); // 9 MiB free, 4 of them spare.
    q.hold(&archives[0], 2, 4 * MiB, false); // 7 free: not beyond the pool.
    q.hold(&archives[0], 3, 1 * MiB, false); // Smaller ones behind it still come.
    w.run(4);
    assert(w.here(0) && w.here(1) && !w.here(2) && w.here(3) && w.evictions.empty());
    q.ask(2, 4 * MiB, Need::created);        // A model of it was made: it only has to fit.
    w.run(3);
    assert(w.here(2) && w.evictions.empty() && w.free() == 2 * MiB);
    q.hold(&archives[0], 4, 1000, false);    // Never into what stays free for others.
    w.run(20);
    assert(!w.here(4) && w.refusals == 0);
    for (unsigned n = 0; n < 4; ++n) assert(w.draw(n, w.rows[n].bytes)); // Drawn, they are the scene's and not ahead.
    assert(q.ahead == 0);
}

// Who leaves first, and for whom.
void leaving() {
    World w(12, 10 * MiB, 8 * MiB);
    auto& q = *w.queue;
    q.hold(&archives[0], 0, MiB, false); // Never drawn.
    q.hold(&archives[0], 1, MiB, false); // Drawn long ago.
    q.hold(&archives[1], 2, MiB, true);  // A cutscene's, never drawn.
    q.hold(&archives[0], 3, MiB, false); // Drawn a moment ago.
    q.hold(&archives[2], 4, MiB, false); // Its archive goes.
    q.hold(&archives[0], 5, MiB, false); // In the picture.
    q.ask(6, MiB, Need::created);
    w.run(3);
    w.draw(1, MiB);
    w.run(Queue::idlePictures);
    w.draw(3, MiB); w.draw(5, MiB);
    q.release(&archives[2]);
    w.picture(); w.draw(5, MiB); w.picture(); w.draw(5, MiB);
    assert(w.free() == 3 * MiB && w.evictions.empty());
    // An archive's model takes the place of what no archive has any more, and of nothing else.
    q.hold(&archives[3], 7, 1536 * 1024, false); q.hold(&archives[3], 8, 1536 * 1024, false);
    w.picture(); w.draw(5, MiB); w.picture(); w.draw(5, MiB); w.picture(); w.draw(5, MiB);
    assert((w.evictions == std::vector<unsigned>{4}) && w.here(7) && !w.here(8));
    // A cutscene's: also of what was only read ahead, or is not drawn any more.
    q.hold(&archives[4], 9, 1536 * 1024, true);
    for (unsigned n = 0; n < 4; ++n) { w.picture(); w.draw(5, MiB); }
    assert((w.evictions == std::vector<unsigned>{4, 0}) && w.here(9));
    // What a draw waits for: of all but the picture's and what was just made.
    w.evictions.clear();
    for (unsigned n = 0; n < 4; ++n) { w.draw(10, 5 * MiB); w.picture(); w.draw(5, MiB); }
    assert(w.here(10) && w.here(5) && w.here(6) && w.refusals == 0);
    assert((w.evictions == std::vector<unsigned>{7, 1, 2}) || (w.evictions == std::vector<unsigned>{7, 1, 2, 9}));
    // One that has no room though all of them left is said once, and drives nobody out.
    w.evictions.clear();
    for (unsigned n = 0; n < 40; ++n) { w.draw(11, 9 * MiB); w.picture(); w.draw(5, MiB); w.draw(10, 5 * MiB); w.draw(6, MiB); }
    assert(w.refusals == 1 && w.evictions.empty() && !w.here(11));
}

// The picture turns to a model that has no room: what it showed a moment ago
// leaves for it, and nothing that waits behind it takes the memory first.
void turning() {
    World w(4, 8 * MiB + MiB / 2, 6 * MiB);
    auto& q = *w.queue;
    for (unsigned n = 0; n < 6; ++n) { w.draw(0, 3 * MiB); w.draw(1, 3 * MiB); w.picture(); }
    assert(w.here(0) && w.here(1) && w.evictions.empty());
    w.reads.clear();
    q.hold(&archives[0], 3, 65536, false);
    for (unsigned n = 0; n < 5; ++n) { w.draw(1, 3 * MiB); w.draw(2, 4 * MiB); w.picture(); }
    assert((w.evictions == std::vector<unsigned>{0}) && w.reads.front() == 2 && w.here(2) && w.here(1) && w.refusals == 0);
}

// Others need the memory: what was read ahead goes until there is some again,
// and does not come back at once.
void pressure() {
    World w(8, 12 * MiB, 8 * MiB);
    auto& q = *w.queue;
    for (unsigned n = 0; n < 6; ++n) q.hold(&archives[0], n, MiB, n > 3);
    w.run(4);
    assert(w.reads.size() == 6);
    w.total = 6 * MiB + MiB / 2; // Half a mebibyte left.
    w.run(20);
    assert((w.evictions == std::vector<unsigned>{0, 1}) || (w.evictions == std::vector<unsigned>{0, 1, 2}));
    const auto reads = w.reads.size(), evictions = w.evictions.size();
    w.run(500);
    assert(w.reads.size() == reads && w.evictions.size() == evictions);
}

// The renderer has slots for so many models, whatever their bytes.
void slots() {
    World w(17, 64 * MiB, 32 * MiB);
    auto& q = *w.queue;
    w.readers = 1; w.each = 10;
    const auto rests = [&] {
        w.run(Queue::idlePictures + 30);
        const auto reads = w.reads.size(), left = w.evictions.size();
        w.run(200);
        assert(w.reads.size() == reads && w.evictions.size() == left);
    };
    for (unsigned n = 0; n < 9; ++n) q.hold(&archives[0], n, 1000, false);
    rests();
    assert(w.slots() == Queue::aheadSlots && w.evictions.empty() && q.arrived(&archives[0], 5)); // Nobody waits for the rest.
    // Who waits for slots that are on their way back waits for its model.
    w.others = 20;
    q.hold(&archives[2], 16, 1000, true);
    w.run(1);
    assert(!w.evictions.empty() && !w.here(16) && !q.arrived(&archives[2], 100));
    w.run(5);
    assert(w.here(16) && q.arrived(&archives[2], 200));
    w.others = 0;
    q.release(&archives[2]);
    rests();
    // A cutscene's models go further, and take the slots of what is not drawn.
    for (unsigned n = 9; n < 14; ++n) q.hold(&archives[1], n, 1000, true);
    rests();
    for (unsigned n = 9; n < 14; ++n) assert(w.here(n));
    assert(w.slots() <= Queue::sceneSlots && w.slots() >= Queue::sceneSlots - w.each);
    assert(q.arrived(&archives[1], 5));
    // A model that is made or drawn is always tried, at once: what is idle makes room beside it.
    w.others = 100;
    q.ask(14, 1000, Need::created);
    w.draw(15, 1000);
    w.run(2);
    assert(w.here(15));
    w.run(1);
    assert(w.here(14));
    rests();
    for (unsigned n = 0; n < 9; ++n) assert(!w.here(n));
    for (unsigned n = 9; n < 15; ++n) assert(w.here(n)); // Idle, not a cutscene's nor just made.
    w.others = 0;
    q.release(&archives[1]);
    rests();
    assert(w.slots() == Queue::aheadSlots && !w.here(9));
}

void pieces() {
    World w(8, 16 * MiB, 8 * MiB);
    auto& q = *w.queue;
    w.longest = 2 * MiB;
    q.hold(&archives[0], 0, 3 * MiB, false); // Tried once a second, and nobody has to leave.
    q.hold(&archives[0], 1, MiB, false);
    w.run(10 * Queue::retryPictures);
    assert(!w.here(0) && w.here(1) && w.evictions.empty() && w.refusals == 0 && w.tries >= 5 && w.tries <= 10);
    w.picture(); w.tries = 0;
    q.ask(2, 4 * MiB, Need::created); // This one makes the others leave, and they stay away for a while.
    w.run(40);
    assert((w.evictions == std::vector<unsigned>{1}) && w.refusals == 1);
    w.longest = 8 * MiB;
    w.run(10);
    assert(w.here(2) && !w.here(1) && q.resume > q.clock);
    w.run(Queue::pausePictures + 8);
    assert(w.here(1) && w.here(0) && w.refusals == 1);
    // A model that waits for its next try is tried at once when it is made.
    w.longest = MiB;
    q.hold(&archives[0], 3, 2 * MiB, false);
    w.run(2);
    assert(w.rows[3].after > q.clock + 1);
    w.longest = 8 * MiB;
    q.ask(3, 2 * MiB, Need::created);
    w.run(2);
    assert(w.here(3));
}

// Nobody waits for a model whose read failed, not even while it is tried again,
// nor for the archives that came after its own.
void failed() {
    World w(4, 16 * MiB, 8 * MiB);
    auto& q = *w.queue;
    q.hold(&archives[0], 0, MiB, false); q.enter(&archives[1]);
    w.fails = &w.rows[0];
    w.run(1);
    assert(w.rows[0].place == Place::coming && !q.arrived(&archives[0], 5) && !q.arrived(&archives[1], 5));
    w.run(1);
    assert(w.rows[0].failures == 1 && q.arrived(&archives[1], 5));
    q.hold(&archives[2], 0, MiB, false); q.enter(&archives[3]);
    for (unsigned n = 0; w.rows[0].place != Place::coming; ++n) { assert(n < 100); w.run(1); }
    assert(q.arrived(&archives[3], 5) && !q.gatesTimedOut);
    // The card is back: it can come now, and who brings it waits.
    w.run(1);
    w.fails = nullptr;
    q.again();
    q.hold(&archives[4], 0, MiB, false);
    w.run(1);
    assert(w.rows[0].place == Place::coming && !q.arrived(&archives[4], 5));
    w.run(1);
    assert(w.here(0) && q.arrived(&archives[4], 5));
}

void failing() {
    World w(4, 16 * MiB, 8 * MiB);
    auto& q = *w.queue;
    q.hold(&archives[0], 0, MiB, false); q.hold(&archives[0], 1, MiB, false);
    w.fails = &w.rows[0];
    w.run(2);
    assert(w.here(1) && !w.here(0) && q.arrived(&archives[0], 5)); // Nobody waits for the next try.
    for (unsigned n = 0; n < 400; ++n) { w.draw(0, MiB); w.picture(); }
    assert(w.reads.size() == 1 + 1 + Queue::maxFailures && q.broken(w.rows[0]) && w.used == MiB && w.evictions.empty());
    // Nor does it ask for ever: a dozen reads in an hour, and then one.
    w.run(30 * 3600);
    assert(w.reads.size() == 13);
    w.run(30 * 3600 * 3);
    assert(w.reads.size() >= 15 && w.reads.size() <= 16);
    // It can be read again: at its next turn, or at once when somebody comes for it anew.
    const auto broken = [&] { w.fails = &w.rows[0]; w.rows[0].failures = 0; w.rows[0].after = 0; ++q.changes; w.run(400); assert(q.broken(w.rows[0]) && !w.here(0)); w.fails = nullptr; };
    broken();
    w.run(100);
    assert(w.here(0) && !w.rows[0].failures);
    q.release(&archives[0]);
    w.run(Queue::orphanPictures + 10);
    q.hold(&archives[0], 0, MiB, false);
    w.fails = &w.rows[0];
    w.run(400);
    assert(q.broken(w.rows[0]));
    q.release(&archives[0]);
    w.run(2);
    w.fails = nullptr;
    q.hold(&archives[0], 0, MiB, false);
    w.run(2);
    assert(w.here(0));
}

// The card is out for as long as it likes: each model is tried once a second,
// none is given up, nobody waits for them, and all come when it is back.
void cardOut() {
    World w(6, 16 * MiB, 8 * MiB);
    auto& q = *w.queue;
    for (unsigned n = 0; n < 3; ++n) q.hold(&archives[0], n, MiB, false);
    w.cardOut = true;
    w.fails = &w.rows[2];
    w.run(2);
    assert(q.arrived(&archives[0], 5));
    for (unsigned n = 0; n < 9000; ++n) { w.draw(3, MiB); w.picture(); }
    assert(w.reads.size() >= 4 * 9000 / (Queue::retryPictures + 9) && w.reads.size() <= 4 * 9000 / Queue::retryPictures + 4);
    for (unsigned n = 0; n < 4; ++n) assert(!w.here(n) && !q.broken(w.rows[n]));
    assert(w.used == 0 && w.evictions.empty());
    w.cardOut = false;
    q.again();
    w.run(2);
    assert(w.here(0) && w.here(1) && !w.here(2) && w.here(3));
    // One that was broken before has its tries again too.
    w.run(400);
    assert(q.broken(w.rows[2]));
    w.fails = nullptr;
    q.again();
    w.run(2);
    assert(w.here(2) && !w.rows[2].failures);
}

// Its archive goes while it is on its way: nobody waits for it, its memory comes back.
void cancelled() {
    World w(4, 16 * MiB, 8 * MiB);
    w.pictures = 5;
    w.queue->hold(&archives[0], 0, MiB, true);
    w.run(2);
    assert(w.rows[0].place == Place::coming);
    w.queue->release(&archives[0]);
    assert(w.queue->arrived(nullptr, 5));
    w.run(10);
    assert(w.used == 0 && w.queue->known().empty() && !w.rows[0].listed);
}

// Rooms, actors and cutscenes at random in too little memory. What picture()
// and evict() assert holds all the time, every quiet scene comes to rest, and
// in it everything drawn is there or has no room.
void scenes() {
    std::mt19937 random(20261221);
    const auto below = [&](unsigned n) { return unsigned(random() % n); };
    constexpr unsigned models = 220;
    World w(models, 20 * MiB, 6 * MiB);
    auto& q = *w.queue;
    w.readers = 6; w.pictures = 2;
    std::vector<std::uint32_t> bytes(models);
    for (auto& b : bytes) b = below(12) ? 4096 + below(240 * 1024) : 256 * 1024 + below(3 * MiB);
    std::vector<std::vector<unsigned>> contents(std::size(archives));
    for (auto& c : contents) for (unsigned n = 1 + below(14); n--;) c.push_back(below(models));
    std::vector<bool> loaded(std::size(archives));
    std::vector<unsigned> drawn;
    unsigned crowded = 0;
    for (unsigned scene = 0; scene < 120; ++scene) {
        for (unsigned a = 0; a < std::size(archives); ++a) {
            if (loaded[a] && below(3) == 0) { q.release(&archives[a]); loaded[a] = false; }
            else if (!loaded[a] && below(6) == 0) {
                for (const auto n : contents[a]) q.hold(&archives[a], n, bytes[n], a % 7 == 0);
                loaded[a] = true;
            }
        }
        drawn.clear();
        std::uint32_t wanted = 0;
        for (unsigned a = 0; a < std::size(archives); ++a) if (loaded[a]) for (const auto n : contents[a])
            if (below(2) && std::find(drawn.begin(), drawn.end(), n) == drawn.end()) { drawn.push_back(n); wanted += bytes[n]; }
        for (const auto n : drawn) if (below(2)) q.ask(n, bytes[n], Need::created);
        std::size_t reads = 0, evictions = 0;
        for (unsigned p = 0; p < 900; ++p) {
            if (p == 700) { reads = w.reads.size(); evictions = w.evictions.size(); }
            w.picture();
            for (const auto n : drawn) w.draw(n, bytes[n]);
        }
        assert(w.reads.size() == reads && w.evictions.size() == evictions);
        std::uint32_t least = ~0u;
        for (const auto n : drawn) if (!w.here(n)) least = std::min(least, bytes[n]);
        if (wanted <= w.total) assert(least == ~0u);
        else { ++crowded; assert(least == ~0u || w.free() < least); }
        for (const auto n : q.known()) assert(!w.rows[n].orphan || !w.here(n)); // They had 900 pictures.
    }
    std::printf("  120 scenes, %u of them larger than the memory: %zu reads, %zu left, %u refused\n", crowded, w.reads.size(), w.evictions.size(), w.refusals);
    assert(crowded > 30 && crowded < 90);
}
}

int main() {
    order(); archivesCount(); gate(); inTurn(); admission(); leaving(); turning(); pressure(); slots(); pieces(); failed(); failing(); cardOut(); cancelled(); scenes();
    std::puts("PASS model queue");
}
