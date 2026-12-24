#pragma once
// Images of the formats the game writes at run time (font atlases and cache
// pages, effect images: I4, I8, IA4, IA8, RGB5A3, RGBA8) packed into PICA
// tiles on the console. Byte for byte what the old GX decoder stored for the
// image cache (texture_gx.cpp decodeNativeTexture with its compact plan, all
// padding filled by clamping to the last column and row): the host test
// compares the two. Every other format comes converted from the image bank.
#include "image_bank.hpp"
#include "image_reach.hpp"

namespace dusk::pica::imagepack {
#if defined(DUSK_GAME_DIAGNOSTICS)
// Render thread only. The selected path remains fixed for a whole boot.
// both: every image also goes texel by texel into a buffer of its own, timed
// and compared (images::takePacking). large to peakUs: 512x512 I4 images.
struct TileTrial {
    bool requested{},enabled{true},both{};
    unsigned large{},converted{},totalUs{},peakUs{};
};
inline TileTrial tileTrial{};
#endif
constexpr bool packable(unsigned gxFormat) { return gxFormat <= 3 || gxFormat == 5 || gxFormat == 6; }
// The storage of a packable image: LA4 (I4, IA4), LA8 (I8, IA8), RGBA5551
// (RGB5A3 with every texel opaque) or RGBA8. texels: all its GX levels.
bool storageOf(const imagebank::Shape&, std::span<const std::uint8_t> texels, imagebank::Stored&);
// out: storedBytes(stored, width, height, mipCount) bytes. Stored::l8 is
// taken for an I8 image in LA8's place. direct: false works out every texel's
// place on its own, the former way and the control; the bytes are the same.
bool pack(const imagebank::Shape&, std::span<const std::uint8_t> texels, imagebank::Stored,
          std::span<std::uint8_t> out, bool direct=true);
// The next smaller level of a level stored as l8: each texel the average of
// four. width, height: the first one's storage, 16 or more; out: a quarter
// of its bytes.
void halve(const std::uint8_t* level, unsigned width, unsigned height, std::uint8_t* out);
// Where a stored level (width x height with its padding, at most 256 a side)
// has how much alpha. False: a format with one bit of alpha or none.
bool reach(imagebank::Stored, const std::uint8_t* level, unsigned width, unsigned height, Reach& out);
// Indexed images (CI4, CI8) the bank does not hold: texels the game writes
// at run time (Ganondorf's torn cape, d_a_mant.cpp) come through their
// palette as the old GX decoder stored them (compact plan: LA8, RGB565 or
// RGBA5551 for a full palette of IA8, RGB565 or opaque RGB5A3 colours,
// else RGBA8; an index past the palette is transparent black). bti: the
// header, texels and palette shapeOf read.
constexpr bool indexedPackable(unsigned gxFormat) { return gxFormat == 8 || gxFormat == 9; }
bool indexedStorageOf(const imagebank::Shape&, std::span<const std::uint8_t> bti, imagebank::Stored&);
bool packIndexed(const imagebank::Shape&, std::span<const std::uint8_t> bti, imagebank::Stored,
                 std::span<std::uint8_t> out);
}
