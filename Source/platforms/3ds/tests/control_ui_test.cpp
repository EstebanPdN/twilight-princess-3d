// Standalone host test: c++ -std=c++20 control_ui_test.cpp && ./a.out
#include "../runtime/control_glyph.hpp"
#include "../runtime/storage_prompts.hpp"
#include <array>
#include <cassert>
#include <cstring>

using namespace dusk::native;

int main() {
    using namespace control;
    static_assert(pictureKey(7) == Key::ZR && pictureKey(2) == Key::CStick);
    static_assert(pictureKey(10) == Key::None && pictureKey(13) == Key::None);
    static_assert(pictureKey(14) == Key::Stick && pictureKey(19) == Key::Stick);
    // The second stick frame must lean left before J2D applies direction;
    // a symmetric cap in both frames loses the tutorial's direction cue.
    assert(pixel(Key::Stick, 2, 12, 24, 24) == pixel(Key::Stick, 21, 12, 24, 24));
    assert(pixel(Key::StickTilt, 2, 12, 24, 24) != pixel(Key::StickTilt, 21, 12, 24, 24));
    for (int n : {9, 13, 24}) {
        // The caps must remain distinguishable by shape, not colour alone.
        for (Key key : {Key::A, Key::B, Key::X, Key::Y}) {
            assert(!pixel(key, 0, 0, n, n));
            for (Key other : {Key::A, Key::B, Key::X, Key::Y}) {
                if (other >= key) continue;
                bool different = false;
                for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
                    const auto bright = [](unsigned c) { return (c >> 24) + ((c >> 16) & 255) + ((c >> 8) & 255) > 360; };
                    different |= bright(pixel(key, x, y, n, n)) != bright(pixel(other, x, y, n, n));
                }
                assert(different);
            }
        }
    }
    // A synthetic Western message: a colour, its reset and the key wait all
    // have embedded zero bytes. They must survive the single-byte translation.
    constexpr std::array<std::uint8_t, 30> source = {
        'a','b','c','d', 26,6,255,0,0,1, 'x','x','x','x','x','x',
        26,6,255,0,0,0, 26,7,0,0,54,0,30, 0};
    auto slot = source;
    assert(storage::replace(slot, "Été", "¡Sí!"));
    constexpr unsigned char expected[] = {
        201,'t',233, 26,6,255,0,0,1, 161,'S',237,'!',
        26,6,255,0,0,0, 26,7,0,0,54,0,30, 0};
    assert(!std::memcmp(slot.data(), expected, sizeof expected));
    slot = source;
    assert(!storage::replace(slot, "Too long for the slot", "x"));
    for (unsigned end = 0; end < slot.size(); ++end)
        assert(!storage::replace({slot.data(), end}, "a", "b"));
    assert(slot == source);

    // A valid short bank with room for prompt 1 only. Never write through
    // the next entry, or use a forged DAT1 extent as writable space.
    std::array<std::uint8_t, 144> bank{};
    std::memcpy(bank.data(), "MESGbmg1", 8);
    bank[16] = 1;
    std::memcpy(bank.data()+32, "INF1", 4);
    bank[39] = 56; bank[41] = 2; bank[43] = 20;
    bank[51] = 1; bank[53] = 1; bank[71] = 40;
    std::memcpy(bank.data()+88, "DAT1", 4);
    bank[95] = 48;
    std::memset(bank.data()+97, 'x', 38);
    bank[136] = '!';
    assert(storage::adapt(bank, 1) == 1);
    assert(!std::strcmp(reinterpret_cast<const char*>(bank.data()+97), "Pr\xfc" "fe SD-Karte..."));
    assert(bank[136] == '!');
    bank[95] = 49;
    const auto before = bank;
    assert(storage::adapt(bank, 0) == 0 && bank == before);
}
