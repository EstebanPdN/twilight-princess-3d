# data.twilight

The one file the game reads from the SD card
(`sdmc:/3ds/zeldatp/data.twilight`): the files of the player's own disc, the
models ready for the PICA and the image, look, cloud and grass banks.
`Tools/3ds/data_twilight.py` makes it from the disc image. `data_file.hpp` is
the reader and `Tools/3ds/data_twilight.cpp` the writer; this file says the same
in words. This is version 2: version 1 had no `sums`.

One file, because the card charges for every request and for every file opened:
a request costs 2.0 ms plus 88 ns a byte wherever it starts, opening one of 697
files in a folder up to 423 ms (New 3DS, 2026-12-21).

Integers are little-endian, but for the disc's own bytes.

```
[header 512][index][zero to 512][data, one entry behind the other]
```

## Header

| At | Bytes | Field |
| --- | --- | --- |
| 0 | 8 | `DUSKDATA` |
| 8 | 4 | `fileVersion`, 2 |
| 12 | 4 | `cooked::version`, the layout of the ready models (`native/COOKED_MODEL_FORMAT.md`) |
| 16 | 4 | Bytes of the file; it stays under 4 GB, the longest a FAT card holds |
| 20 | 4 | Where the index starts, 512 |
| 24 | 4 | Bytes of the index, at most 4 MiB |
| 28 | 4 | Sum of the index |
| 32 | 4 | Decoded bytes of a block, 131072 |
| 36 | 4 | Zero |
| 40 | 6 x 8 | The tables of the index: offset from its start, rows |
| 88 | 32 | The first 32 bytes of the disc |
| 120 | 8 | One more table of the index, `sums` |
| 128 | 380 | Zero |
| 508 | 4 | Sum of the 508 bytes before it |

## Index

It stays in memory as it is. Its tables, each on a word:

| Table | Bytes a row | Row |
| --- | --- | --- |
| entries | 16 | offset in the file, decoded bytes, stored bytes, first row in `blocks` or `none` (0xffffffff) |
| blocks | 8 | stored bytes, with bit 31 when they are not compressed; their sum |
| disc | 1 | the disc's file table, names and order untouched; the row of a file has its entry where its offset was, and its decoded length |
| models | 40 | SHA-256, bytes of the original file, entry of the CPU part or `none` |
| variants | 12 | model, stage, result |
| names | 28 | a name of at most 23 characters, entry |
| sums | 4 | the sum of 128 KiB of an entry stored as it is |

`models` has every model of the disc and every ready one, by ascending SHA-256.
A model that takes images from its stage or from another model is ready under
another SHA-256 for each of them (`game_source.cpp`, `includeStageImage`).
`variants`, by ascending model and stage, names the ones of a stage without
hashing the images: `model` and `result` are rows of `models`, `stage` the entry
of the stage's `STG_00.arc`.

`names`: `images.dni`, `looks.dnl`, `clouds.dnt`, `grass.dnp`, `grass.dnt`.

`sums` has a row for every 128 KiB of every entry stored as it is, the last one
of an entry for what is left: entry by entry, in the order of `entries`. Where an
entry's begin follows from the lengths of those before it. Rows are named after
those of `blocks`, so one number says which piece of the file is damaged.

## Entries

An entry is stored in one of two ways:

- **In blocks.** Every 128 KiB of it are compressed on their own (LZ4 block
  format), so a read may start at any of them. A block that would not get 5 %
  smaller is stored as it is. Blocks follow each other, each on a word; the
  entry's stored bytes count that filling. An entry without bytes has no blocks.
- **As it is**, from a multiple of 512 on: `.ast`, `.aw` and `.thp`, which are
  compressed already and are read as they play.

A disc file's entry is its row in the disc's table; the rows of folders are
empty entries. Files with the same bytes have the same entry in both rows: the
disc has 7 copies. The two parts of a ready model, the CPU's and the GPU's, are
an entry and the next one, stored without a gap: one pass over the card reads
both.
The named banks come last in the table. On the card the order is the disc's
files, the models as the disc first names them, the banks, and then what plays
as it is read.

## What differs from the disc

- `.arc` files are expanded (Yaz0): the block compression does better, and the
  game gets them ready.
- `.map` files are empty. Only the crash screen of the original opened them.
- **Tag.** Bytes 0x10 to 0x1b of a model's header are the same on the whole disc
  (`SVR3` and eight 0xff; `SVR2` in one model) and nothing reads them. Here they
  are `DLID`, the model's row in `models` (big-endian) and the first 4 bytes of
  its SHA-256: the game knows a model without hashing it (`data::taggedModel`).
  Every model in `models` has one, wherever it lies: in an archive, in an archive
  inside another, or packed on its own in one (then its Yaz0 stream is made
  again, in the same place, and the archive's table has its new length).
- **Pictures.** The texels and palettes of a model that is here ready to draw
  are zeros. The renderer draws the images of the ready model. J3D and the actors
  read headers and names of the original: sizes, formats, samplers, texture
  patterns. Two readers do take texels, and what they may ask for stays:
  - `nativeWarpImage` (`J3DModel.cpp`) samples the image of an indirect stage on
    the CPU. A model with a material that has one keeps all its pictures, and so
    does every model of an archive where such a model borrows an image
    (`mDoExt_setupShareTexture`).
  - `portrait::cache` (`native/face_source.hpp`) takes a face's own images when a
    diagnostic console test brings another bank for the model. Those images stay.

  Lengths do not change, so the game needs the same memory as before.
  `data_twilight.py --keep-texels` leaves the pictures.

A model without its pictures no longer has the SHA-256 it is known by. Its
identity is its tag: `identifySource` hashes a model with a tag of another file,
finds no ready model for that sum and does not draw it.

## Sum

Two running sums of the 32-bit words, the last word filled with zeros: `a`
starts as the count of bytes, `b` as 0; for each word `a += word`, `b += a`; the
sum is `a ^ rotl(b, 16)`. A block's sum is of its stored bytes, without filling.

The sums of the index lead to one for every byte of the file. What is stored as
it is, 692 MB of 1,269, is played without them: 1.1 to 1.5 ns a byte are 0.14 to
0.20 ms for 128 KiB, 1.1 to 1.5 % of the time their read takes, and a wrong byte
of a song is not worth stopping the game. For ten seconds after an error of the
card it is read by them too, because a bad contact also gives wrong bytes. The
5,466 rows take 21,864 bytes of memory.

## What the reader refuses

Another magic or version (`unsupported`); a wrong sum of the header or the
index, a length that is not the file's, a table or an entry that leads out of
the index or the file, blocks whose stored bytes are not the entry's, a ready
model whose parts are not together (`malformed`). Models of another
`cooked::version` are for the caller to refuse (`useReadyModels`). The message
for either version has both numbers, the file's and the game's, and says which of
the two is the old one.

A block with a wrong sum is read from the card once more. Wrong again, the file
is damaged there: the read fails, `damagedBlock` names the block by its row, and
the log has its place and its entry. The game waits for another copy of the file
if it was one of the disc's (`disc_wait.cpp`), and leaves a model out.

After a card error the file is opened again. It is read on only with the length
and the header of the first one, whose sums stand for all of the file.

## On the card

The file has to lie in one run: a request far from the last one takes 2 ms there
and 90 to 370 ms in a file of many pieces, as a computer leaves it where the free
room is scattered. The game looks at its start and copies such a file once
(`data_contiguous.cpp`): `data.twilight.new` gets its whole length, the bytes
with a blank header, is read by all of its sums, and gets the header; then the
old file is deleted and the copy gets its name. `data::open` takes a whole
`data.twilight.new` when `data.twilight` is missing or cannot be read. One that
is not whole is deleted at the next start.

## Making it

`data_twilight.py --iso GAME.iso --output data.twilight` runs the converters,
reads each model's bank back with the game's own loader, adds the lists of fewer
triangles for when the model is small (native/LEVEL_MAP_FORMAT.md), makes the
ready models, writes the file under another name, checks it and then gives it its
name. The check reads every entry with the reader above, whole and in parts,
compares it with the disc and the converted parts, and proves that an archive
differs from the disc's by nothing but tags and zeros of the pictures. The bytes
do not depend on the number of processes.

One file holds the ready models of one `cooked::version`, the converter's own:
the writer and the check refuse a plan or a CPU part of another.

`Tools/3ds/test_data_twilight_disc.py` runs all of it on a cut of the real disc
and reads the file with the game's code (`read_data_twilight.cpp`): every byte
against the loose files, and what the game says of a damaged file.

## Changing the layout

Raise `fileVersion` with any change to the header, the index, the blocks or the
tag. A console with another number refuses the file and asks for a new one.
