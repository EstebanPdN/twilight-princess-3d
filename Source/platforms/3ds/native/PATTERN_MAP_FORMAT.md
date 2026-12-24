# Pattern map version 1

A texture pattern animation (BTP) changes a material's texture while it plays:
eyes that close, mouths, the shards of a broken pot. `J3DTexNoAnm::calc` writes
another number of the model's own texture table (TEX1) into GX map 0 of the
material; none of the 2,054 patterns of the disc animates another map. A native
bank holds every image of the table, but its programs name the images shown at
rest. This map names the texture unit that stands for map 0 in each program,
and the image and sampler of each number that can come.

`Tools/3ds/native_pattern_map.py` writes the map while the model is converted;
`pattern_map.hpp` reads it. It is the optional last section of a native asset
envelope (ASSET_PACK_FORMAT.md). All integers are little-endian.

| Header offset | Type | Meaning |
| --- | --- | --- |
| 0 | 8 bytes | ASCII `DUSKTP01` |
| 8 | u32 | Version = 1 |
| 12 | u32 | Exact size in bytes |
| 16 | u32 | Unit count, 1..255 |
| 20 | u32 | Choice count |
| 24 | u32 | Zero |
| 28 | u32 | CRC32 of bytes 0..27 followed by all bytes from 32 on |

Then one row of 16 bytes for each program with such a unit, by ascending ID:

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | u32 | Material ID of the plan (source material, pass index in bits 16-18) |
| 4 | u8 | Texture unit, 0..2 |
| 5 | u8 | GX map it stands for: 0 |
| 6 | u8 | Texture number the program samples at rest |
| 7 | u8 | Zero |
| 8 | u16 | First choice |
| 10 | u16 | Choice count, not zero |
| 12 | u32 | Zero |

Then the choices, 16 bytes each. The choices of a unit ascend by number and do
not hold its rest number. Units with equal choices (the two eyes of a face)
share one list; the lists have no gaps between them.

| Offset | Type | Meaning |
| --- | --- | --- |
| 0 | u8 | Texture number |
| 1 | u8 | Zero |
| 2 | u16 | Image ID of the texture bank |
| 4 | 12 bytes | Sampler, as in the model plan |

A sampler belongs to the texture's entry in the table, as in GX, and has the
world mip levels its unit would ask for. The image ID is not always number + 1:
tables often hold a picture twice, and the map names the resident one.

## Which numbers

A model does not say which patterns play on it; that is in the game's code. Its
texture names do say what a pattern can pick: the numbered siblings of the image
at rest (`wl_eye.1`, `wl_eye.2`, ...). The map lists them, and every number whose
picture some material shows at rest: two patterns of the disc pick a second copy
of one of those, and they cost no memory because the picture is resident anyway.
A number the map does not have leaves the unit as it is at rest.

The images load with the model and are needed like its others. Only with the
memory full and every model in use do models draw without them
(`GameAssets::sparePatterns`).

A unit follows map 0 only when it is that map's plain image. Units whose image
is composed offline (atlases, scene copies), units that stand for two maps and
programs with two units for map 0 are reported by the converter and not listed;
the disc has none.
