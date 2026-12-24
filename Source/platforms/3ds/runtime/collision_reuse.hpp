#pragma once
// The pure rules of the collision walks and of the collision reuse (logic.txt
// crrskip and crrall, d_bg_s_acch.cpp; the shadow floor search,
// d_drawlist.cpp): the slots in use with their boxes, the slot versions of the
// collision world (d_bg_s.cpp) and the two stored calls of an acch. No game
// types, so tests/collision_reuse_property_test.cpp and
// tests/shadow_reuse_property_test.cpp check the code the game runs.
#include <bit>
#include <cstdint>

namespace dusk::native::collision_reuse {

// Bounds as integers that keep the order of the floats: a walk compares two per
// object and axis, and the ARM11 core compares integers without waiting for the
// VFP. Zeros and denormals of both signs are one value (the console's VFP
// flushes denormals), so two bounds in strict order are floats in strict order.
struct Span {
    std::int32_t low, high;
};
struct Extent {
    Span x, z, y;
};
constexpr Span unbounded = {INT32_MIN, INT32_MAX};

inline std::int32_t ordered(std::uint32_t bits) {
    if ((bits & 0x7f800000u) == 0) {
        return 0;
    }
    return std::int32_t(bits >> 31 ? 0x80000000u - bits : bits);
}
inline bool isNaN(std::uint32_t bits) {
    return (bits << 1) > 0xff000000u;
}
// What a query reaches on an axis. The game's box tests refuse nothing by a
// comparison with a NaN, so a NaN leaves that side open.
inline Span span(float low, float high) {
    const auto l = std::bit_cast<std::uint32_t>(low), h = std::bit_cast<std::uint32_t>(high);
    return {isNaN(l) ? INT32_MIN : ordered(l), isNaN(h) ? INT32_MAX : ordered(h)};
}
inline Span point(float v) {
    const auto bits = std::bit_cast<std::uint32_t>(v);
    if (isNaN(bits)) {
        return unbounded;
    }
    const std::int32_t at = ordered(bits);
    return {at, at};
}
// A segment is refused only when both its ends lie on one side of the box.
inline Span segment(float a, float b) {
    const Span from = point(a), to = point(b);
    if (from.low == INT32_MIN || to.low == INT32_MIN) {
        return unbounded;
    }
    return {from.low < to.low ? from.low : to.low, from.low < to.low ? to.low : from.low};
}
// The box of an object. One that is not min <= max on every axis (an empty
// group, a NaN) is met by every query and left to the exact test.
inline Extent boxExtent(const float min[3], const float max[3]) {
    if (!(min[0] <= max[0] && min[1] <= max[1] && min[2] <= max[2])) {
        return {unbounded, unbounded, unbounded};
    }
    return {span(min[0], max[0]), span(min[2], max[2]), span(min[1], max[1])};
}

// The slots in use, in ascending order, with the boxes of their objects side by
// side. cBgS::Regist hands slots out with a counter that goes round the table,
// so after a few rooms the objects of a room can all sit near the end: walks up
// to one past the last slot in use then visited 242 slots for a dozen objects
// (76 of 2,642 console census windows; median 12). A walk goes i = from(0),
// then i = from(i + 1), until 0x100, and reads the list at each step, so a slot
// registered or released during the walk is met or missed exactly as by a walk
// over all 256 slots. meeting() passes over the slots whose box the query does
// not reach: in the fishing shop (240 objects) reading each object's box where
// it lies took 17 % of the game thread (function profiler).
struct UsedSlots {
    static constexpr int end = 0x100;
    int count = 0;
    std::uint16_t place[end + 1] = {};  // the slots in use below i, so the place of the first at or after i
    std::uint8_t slots[end] = {};
    // By place. x stands apart because it settles most objects.
    Span x[end] = {};
    struct {
        Span z, y;
    } rest[end] = {};

    void clear() {
        for (auto& p : place) {
            p = 0;
        }
        count = 0;
    }
    bool has(int slot) const { return place[slot + 1] != place[slot]; }
    int from(int i) const {
        const int at = place[i];
        return at < count ? slots[at] : end;
    }
    // The first slot in use in [i, to) whose box meets the reach, else end.
    int meeting(int i, int to, const Extent& reach) const {
        const int last = place[to];
        for (int at = place[i]; at < last; at++) {
            if (x[at].low <= reach.x.high && x[at].high >= reach.x.low && rest[at].z.low <= reach.z.high &&
                rest[at].z.high >= reach.z.low && rest[at].y.low <= reach.y.high &&
                rest[at].y.high >= reach.y.low) {
                return slots[at];
            }
        }
        return end;
    }
    // The object of a slot in use got another box.
    void set(int slot, const Extent& box) {
        if (has(slot)) {
            x[place[slot]] = box.x;
            rest[place[slot]] = {box.z, box.y};
        }
    }
    void add(int slot, const Extent& box) {
        if (!has(slot)) {
            for (int k = count++; k > place[slot]; k--) {
                slots[k] = slots[k - 1];
                x[k] = x[k - 1];
                rest[k] = rest[k - 1];
            }
            slots[place[slot]] = std::uint8_t(slot);
            for (int i = slot + 1; i <= end; i++) {
                place[i]++;
            }
        }
        set(slot, box);
    }
    void remove(int slot) {
        if (!has(slot)) {
            return;
        }
        count--;
        for (int k = place[slot]; k < count; k++) {
            slots[k] = slots[k + 1];
            x[k] = x[k + 1];
            rest[k] = rest[k + 1];
        }
        for (int i = slot + 1; i <= end; i++) {
            place[i]--;
        }
    }
};

// Every collision slot gets a version from one clock when its object changes
// (registration, release, Move, flags...: version = ++clock). A stored query
// keeps the clock and the mask of the slots that could reach its XZ column.
// next(i): the first slot at or after i that may touch it, else 0x100 or more;
// touches(i): the slot is in use now and its root box meets the column.
template <class Next, class Touches>
inline void columnMask(Next next, Touches touches, std::uint32_t o_mask[8]) {
    for (int k = 0; k < 8; k++) {
        o_mask[k] = 0;
    }
    for (int i = next(0); i < UsedSlots::end; i = next(i + 1)) {
        if (touches(i)) {
            o_mask[i >> 5] |= 1u << (i & 31);
        }
    }
}

// The version of a change. The u32 clock never wraps: just before the top it
// starts again at 1 with every slot version at 1, and a stored clock above the
// clock (stored before that restart) counts as changed in columnUnchanged().
// Before this, a wrap made changed objects look unchanged (counterexample
// I-CRR-W of tests/collision_reuse_property_test.cpp). Bound: a stored call can
// still be judged wrongly only if it is left untouched for clockLimit more
// changes after a restart (about 4 billion collision changes).
constexpr std::uint32_t clockLimit = 0xfffffff0u;
inline std::uint32_t nextVersion(std::uint32_t& clock, std::uint32_t* versions, unsigned count) {
    if (clock >= clockLimit) {
        for (unsigned i = 0; i < count; i++) {
            versions[i] = 1;
        }
        clock = 1;
    }
    return ++clock;
}

// True when no slot that touched the column at the stored call (mask) and no
// slot that touches it now (touchesNow, over slots below endNow or the stored
// end) has changed since the stored clock; otherwise the first such slot in
// o_slot (-1 when the clock restarted since the stored call).
template <class Touches>
inline bool columnUnchanged(std::uint32_t clockNow, std::uint32_t storedClock, const std::uint32_t mask[8],
                            int storedEnd, int endNow, const std::uint32_t* versions, Touches touchesNow,
                            int* o_slot) {
    *o_slot = -1;
    if (storedClock > clockNow) {
        return false;  // stored before the clock restarted (nextVersion)
    }
    if (clockNow == storedClock) {
        return true;
    }
    const int end = storedEnd > endNow ? storedEnd : endNow;
    for (int i = 0; i < end; i++) {
        if (versions[i] <= storedClock) {
            continue;
        }
        if ((mask[i >> 5] & (1u << (i & 31))) || touchesNow(i)) {
            *o_slot = i;
            return false;
        }
    }
    return true;
}

// The wall scan of a CrrPos (dBgS::WallCorrect and WallCorrectSort, run
// unless the acch has FLAG_WALL_NONE) calls SetNowActorInfo for every slot it
// visits, wherever that slot's object is, before the box test that limits the
// query to the column. So the acch leaves the call holding the slot, object and
// actor id of the last slot visited (m_bg_index, field_0x7c, field_0x80): a
// value that depends on slots outside the column (stored 00, real 0d at
// m_bg_index, a slot registered or released far away). A stored call is
// served only when this mark is the same now as at the stored call
// (counterexample I-CRR-S of tests/collision_reuse_property_test.cpp).
// lastVisited: the last slot the scan visits, -1 when it visits none. The
// passes run priority 0, 1, 2 in that order, each in ascending slot order over
// its range ([begin, end)), and visit a slot when visits(priority, slot) holds,
// so the last visit is the first one found backwards from the last pass.
template <class Range, class Visits>
inline int lastVisited(const Range (&ranges)[3], Visits visits) {
    for (int priority = 2; priority >= 0; priority--) {
        const Range& range = ranges[priority];
        for (unsigned j = range.end; j > range.begin; j--) {
            if (visits(priority, int(j - 1))) {
                return int(j - 1);
            }
        }
    }
    return -1;
}

// An acch keeps its last two calls (Slot: .valid and an input). A call is
// compared with the newest slot unless only the older one holds its input.
struct SlotChoice { unsigned index; bool matched; };
template <class Slot, class SameInput>
inline SlotChoice pickSlot(const Slot (&slot)[2], unsigned newest, SameInput sameInput) {
    if (slot[newest].valid && sameInput(slot[newest])) return {newest, true};
    const unsigned older = newest ^ 1;
    if (slot[older].valid && sameInput(slot[older])) return {older, true};
    return {newest, false};
}

// The slot the call is kept in: the matched slot refreshed in place,
// otherwise the older slot is replaced.
inline unsigned storeSlot(bool matched, unsigned picked, unsigned newest) {
    return matched ? picked : newest ^ 1;
}

// Index the large correction snapshots without probing their entire table.
// A full table used to replace the home entry on every miss. Two actors
// with the same low address bits could then evict each other indefinitely,
// even with most entries still belonging to a previous room.
template <unsigned N>
class EntryIndex {
    static_assert(N > 0 && N <= 255 && (N & (N - 1)) == 0);
    // Zero is an empty link. A nonzero link is the entry index plus one.
    std::uint8_t head[N]{}, next[N]{}, bucket[N]{};
    bool recent[N]{};
    unsigned used{}, hand{}, stride{1};

    unsigned advance() {
        const unsigned index = hand;
        hand = (hand + stride) % N;
        // A fixed sweep can evict the next actor in traversal order on
        // every lookup when the room has N+1 actors. Each odd stride
        // visits all N entries once. Change it after every full sweep.
        if (!hand) stride = (stride + 2) % N;
        return index;
    }

    unsigned claim() {
        if (used < N) return used++;
        // Second chance for active actors. One full sweep clears every
        // remaining mark even when the first sweep starts partway through.
        unsigned victim = advance();
        while (recent[victim]) {
            recent[victim] = false;
            victim = advance();
        }
        auto* link = &head[bucket[victim]];
        while (*link != victim + 1) link = &next[*link - 1];
        *link = next[victim];
        return victim;
    }

public:
    template <class Entry, class Key>
    Entry* findEntry(Entry (&table)[N], Key key, unsigned home, bool create) {
        for (unsigned at = head[home]; at; at = next[at - 1]) {
            if (table[at - 1].key == key) {
                recent[at - 1] = true;
                return &table[at - 1];
            }
        }
        if (!create) return nullptr;
        const unsigned index = claim();
        Entry& e = table[index];
        e.key = key;
        e.newest = 0;
        e.slot[0].valid = e.slot[1].valid = false;
        bucket[index] = home;
        next[index] = head[home];
        head[home] = index + 1;
        return &e;
    }
};

}  // namespace dusk::native::collision_reuse
