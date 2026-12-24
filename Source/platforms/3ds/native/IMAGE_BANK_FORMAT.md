# Native image bank: `images.dni`

A bank of `data.twilight` (`runtime/DATA_FILE_FORMAT.md`).

The game's own images (2D panes, fonts, particles, effects) reach the native
image cache (`image_cache.hpp`) as GameCube texels. The console no longer
carries the GX texture decoder (`runtime/texture_gx.cpp` is not linked). It
handles them in one of two ways:

- **Packed on the console** (`image_pack.hpp`): I4, I8, IA4, IA8, RGB5A3 and
  RGBA8. These are the formats the game also writes at run time (font atlases
  and cache pages, effect images). Packing them is a single loop per texel,
  which costs less than one SD read.
- **Converted on the Mac** (`image_bank.hpp`, this file): RGB565, CMPR, C4, C8
  and C14X2 images from the disc. The converter is
  `Tools/3ds/image_bank_build.cpp`, run by `Tools/3ds/native_image_bank.py`,
  a step of `Tools/3ds/data_twilight.py`.

Both produce exactly the bytes the old decoder stored for the cache: its
compact plan, with all padding filled by clamping. The host test
`tests/image_bank_test.cpp`, run by `test_native_engine.py`, checks the lean
key, the shape validation and the packers against `texture_gx.cpp`. It also
reads a written bank back, and refuses a bank that is damaged or has another
version.

## Key

An image is found by its content: the key of the `zelda.twilight` texture
section (`runtime/pretexture_store.hpp`). It covers:

- an xxHash32 four-lane 64-bit hash of all GX levels;
- the palette hash;
- the GX byte count;
- width and height;
- the palette entry count;
- the GX format and level count;
- the palette format.

Header offsets and sampler fields do not enter the key. Texture records
(`acquireRaw`) are keyed as one level, so images with several levels are
also stored as their first level alone. When the storage format is the same,
that entry shares the stored bytes.

The disc's model TEX1 images are left out, because models draw from their own
converted packs. Images with a palette that is not their own (a TLUT object)
are only found when that pair is stored. A miss is refused, logged once
(`Native image not in the bank`) and counted in `images::bankStatistics()`.

## Layout (little endian)

```
[header 64][records 40*n][chunks 16*c][pad to 64][chunk data, each chunk 64-aligned]
```

`data.twilight` compresses the bank in blocks of 128 KiB and decodes each whole.
A chunk that would not fit in the rest of a block starts the next one, so a
chunk of up to 128 KiB is in one block. Zeros fill the gaps.

Header:

| at | field |
|---:|---|
| 0 | magic `DUSKIM01` |
| 8 | u32 version (1) |
| 12 | u32 header bytes (64) |
| 16 | u32 records |
| 20 | u32 record bytes (40) |
| 24 | u32 chunks |
| 28 | u32 chunk bytes (16) |
| 32 | u32 window bytes |
| 36 | u32 0 |
| 40 | u64 data offset |
| 48 | u64 file bytes |
| 56 | u32 CRC-32 of the records and chunks |
| 60 | u32 CRC-32 of the header, computed with this field zero |

Record: u64 imageHash, u32 paletteHash, u32 sourceBytes, u16 width,
u16 height, u16 paletteEntries, u8 gxFormat, u8 mipCount, u8 paletteFormat,
u8 stored format, u16 chunk, u32 offset in the chunk, u32 bytes, u32 CRC-32
of the bytes. The stored formats are 0 RGBA8, 1 LA8, 2 LA4, 3 RGB565 and
4 RGBA5551. Records are sorted by the key fields in that order, and each key
appears once.

Chunk: u64 file offset, u32 bytes, u32 CRC-32 of the bytes.

The reader refuses the file in these cases:

- another version, which it reports as `another format version`;
- any CRC or bounds error;
- unsorted keys;
- a record whose byte count is not that of its stored format and extent.

## Reads

At start, the console reads the header and then the whole index, in two reads
of the entry `images.dni` (`data::read`; about 21 KB for the 510 records of the
US disc).

Images are stored grouped by the disc file they come from (one archive is one
screen or one particle set), in walk order. They are cut into chunks of at
most `window` bytes (256 KiB). An image larger than the window has a chunk
of its own.

When an image is missing from the cache, its chunk is read whole into a single
window buffer (`window` bytes, allocated at the first read) by a thread of the
second core; the image is left out of the pictures until then, also while the
card does not answer. A damaged chunk is asked for again every two seconds. The
other images of that screen are then copied from memory. An image larger than
the window is read directly into its texture memory. Each read is logged:

```
Native image bank read: chunk 12 (KiB so far, reads, ms); images from the bank, from memory
```

The totals are in `images::bankStatistics()`.

## US disc numbers (2026-12-21)

- Images walked: 21,969. Of these, 16,784 are model TEX1 (left out), 4,448 are
  packed on the console, and 259 are duplicates.
- Keys: 510, of which 32 are first-level keys that share bytes. Stored images:
  478, in 130 chunks from 74 disc files.
- Size: 40.8 MB, 7.4 MB in `data.twilight`. The largest chunk is a
  single 1 MiB image.
- Stored bytes by format: CMPR 231 images, 27.7 MB; C8 216 images, 4.4 MB;
  RGB565 6 images, 5.2 MB; C4 25 images, 0.1 MB.
