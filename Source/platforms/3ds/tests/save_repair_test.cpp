#include "save_repair.hpp"

#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <random>

namespace {

// The two flags as d_save_bit_labels.inc has them: byte, then bit.
constexpr std::uint16_t F_0264 = 0x2020;  // Cutscene - Get master sword
constexpr std::uint16_t M_077 = 0x0D04;   // Can now transform

// dSv_event_c's storage and arithmetic (d_save.cpp).
struct Events {
    std::array<std::uint8_t, 256> bytes{};
    void onEventBit(std::uint16_t no) { bytes[no >> 8] |= std::uint8_t(no); }
    void offEventBit(std::uint16_t no) { bytes[no >> 8] &= ~std::uint8_t(no); }
    int isEventBit(std::uint16_t no) const { return bytes[no >> 8] & (no & 0xFF) ? 1 : 0; }
};

void check(Events events, bool scene, bool transform) {
    scene ? events.onEventBit(F_0264) : events.offEventBit(F_0264);
    transform ? events.onEventBit(M_077) : events.offEventBit(M_077);
    Events expected = events;
    if (scene) expected.onEventBit(M_077);
    const bool lost = scene && !transform;

    assert(dusk::save_repair::restoreTransformFlag(events, F_0264, M_077) == lost);
    assert(events.bytes == expected.bytes);
    // Loading the repaired save again changes nothing.
    assert(!dusk::save_repair::restoreTransformFlag(events, F_0264, M_077));
    assert(events.bytes == expected.bytes);
}

}  // namespace

int main() {
    std::mt19937 random(264);
    unsigned saves = 0;
    for (unsigned round = 0; round < 20000; ++round) {
        Events events;
        // An empty save, a full one, then arbitrary ones.
        for (auto& byte : events.bytes) byte = round == 0 ? 0 : round == 1 ? 0xFF : std::uint8_t(random());
        for (unsigned flags = 0; flags < 4; ++flags, ++saves) check(events, flags & 1, flags & 2);
    }
    std::printf("Save repair: %u saves, only the lost transform flag changes\n", saves);
}
