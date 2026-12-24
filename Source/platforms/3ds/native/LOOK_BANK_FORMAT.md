# Look bank format (DUSKLK01, version 1)

A look bank holds combiner programs converted on the Mac into native PICA
stages. The console never plans a combiner: the game's 2D panes, fonts,
particles and hand-made effects still describe a look as the original
program (`LookSource`, look_bank.hpp), the console computes that program's
key, finds the converted look and draws it with the program's register and
konst values as draw parameters.

Two banks exist:

| Bank | Where | Made by | Holds |
| --- | --- | --- | --- |
| built in | `look_bank_builtin.inc`, compiled into the program | `Tools/3ds/native_look_shapes.py --write` | the programs the game code writes (J2DNativeLook, dnativefx effects, JPA particles, J2DPicture, fonts, the Ex pane rewrites) |
| card | `looks.dnl`, a bank of `data.twilight` (`runtime/DATA_FILE_FORMAT.md`) | `Tools/3ds/native_blo_looks.py`, a step of `Tools/3ds/data_twilight.py` | the programs of the disc's BLO screens (MAT1 materials and the Ex pane rewrites of each) the built-in bank lacks |

Both are required: the game stops at start with "data.twilight: look bank
missing or invalid" when the card bank is missing, of another version or
damaged. A program neither bank holds is not drawn; the
log names its key once ("Native look missing: <hex key>").

## Keys

The key of a program is its structure, never its values:

```
u8 stageCount            1..16
u8 signedMask            bit r-1: register r (1..3) is read before any stage
                         writes it and one of its channels is outside 0..255
stageCount x 31 bytes:
  u8 color[4]            authored colour inputs (0..15)
  u8 alpha[4]            authored alpha inputs (0..7)
  u8 colorOp[5]          operation, bias, scale, clamp, output register
  u8 alphaOp[5]
  u8 texture, coordinate  0xff 0xff when the stage samples no texture
  u8 textureSwap[4]      the texture swap table it uses (zeros when none)
  u8 raster              0xff when the stage reads no raster colour
  u8 rasterSwap[4]       the raster swap table (zeros when none)
  u8 konstColor          selector, 0xff when no colour input reads KONST
  u8 konstAlpha          selector, 0xff when no alpha input reads KONST
```

A program has no key (it is refused) when its stage count is out of range,
a stage is indirect, a used swap table or konst colour is unset, a stage
reads the initial PREV, or a register read before it is written is unset.
`native_look_bank.key_bytes` (Python) and `lookKey` (C++) compute the same
bytes; the host test compares them on every built-in program and more.

The hash is FNV-1a 32 over the key bytes.

## File layout (little endian)

```
0   char[8] "DUSKLK01"
8   u32 version              1
12  u32 total bytes          the file size
16  u32 count                1..65535 looks
20  u32 key blob offset      32 + 168 * count
24  u32 key blob bytes
28  u32 CRC32                of bytes [0,28) then [32,end) (pack.hpp crc32)
32  count x 168-byte records, sorted by (hash, key bytes), no key twice
    then the key blob
```

Record:

```
0   u32 hash                 FNV-1a of the key
4   u32 key offset           into the key blob
8   u16 key bytes            2 + 31 * key[0]
10  u8  native stage count   1..6
11  u8  texture mask         0, 1, 3 or 7
12  u8  buffer RGB mask      Material::bufferRgbMask
13  u8  buffer alpha mask
14  u8  maps[3]              authored map of texture unit 0..2
17  u8  coordinates[3]       authored coordinate of texture unit 0..2
20  u32 buffer colour        native RGBA8, low byte red
24  6 x 24-byte stages (unused ones: the native Stage defaults)
```

Stage:

```
0   u8 rgb[3], alpha[3]                  Source
6   u8 rgbOperand[3]                     ColorOperand
9   u8 alphaOperand[3]                   AlphaOperand
12  u8 rgbFunction, alphaFunction        Combine
14  u8 rgbScale, alphaScale              0..2 (1x, 2x, 4x)
16  u32 constant                         native RGBA8, low byte red
20  u8 constantBindings[4]               0, or 1 + vector * 4 + channel (<= 68)
```

A binding reads the draw's `MaterialParameters` (contracts.hpp). The console
fills them from the program's values (`lookParameters`): vectors 0..2 are
registers 0..2 as bytes, 3..6 konst colours 0..3, the signed vectors 8..16
read registers 0..2 as they are.

The reader refuses the whole file on a wrong magic, an unknown version, a
size or offset that does not match, a CRC mismatch, records out of order or
any field out of range.

## Conversion

`native_look_bank.lower` compiles a program with the converter's material
compiler (`j3d_native_materials.compile_material`, register and konst values
kept as parameters) and checks the result against a GX TEV reference
(swap tables, zero raster, signed registers, compare operations) for random
values, texels and raster colours: at most one byte off on exact values, and
at most one byte (two when a later stage scales by 4, where GX rounds before
the scale and the single native stage does not) with every stage rounded.
Approximations are refused unless a shape names them as exact under a rule
the game keeps (J2DPictureEx's blend weights sum to at most 255, so its
unclamped sums never overflow).
