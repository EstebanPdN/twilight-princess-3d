# Native asset envelope v1

`DUSKNA01` is a private authoring/runtime container for exactly one source-model
identity and its already-native banks. It contains no source commands or
runtime source-material expressions. It does not make a model rendering-ready.
`Tools/3ds/native_asset_pack.py` writes it on the Mac; AssetPack validates it
before native resource admission. All integer fields are little-endian.

The fixed128-byte header is:

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 8 | ASCII DUSKNA01 |
| 8 | 4 | Version1 |
| 12 | 4 | Exact total file length,128..16MiB |
| 16 | 4 | Exact original expanded model length |
| 20 | 4 | Part count 1..1024 |
| 24 | 32 | SHA256 of all original model bytes before J3D mutation |
| 56 | 40 | Five pairs of section offset/length |
| 96 | 4 | External-image context required:0 or1 |
| 100 | 8 | Offset/length of the optional deformation map, both0 without one |
| 108 | 8 | Offset/length of the optional pattern map, both0 without one |
| 116 | 8 | Offset/length of the optional level map, both0 without one |
| 124 | 4 | CRC32 of header[0,124) followed by all bytes[128,end) |

Sections occur in this exact order: MeshPack, TexturePack, MaterialPack,
ModelPlan, source-shape ownership. They are contiguous apart from zero16-byte
alignment padding. The image bank alone may have length0, at the current cursor,
for an untextured asset. Every other section is nonempty. Ownership is exactly
partCount unsigned32-bit shape indices0..4095; it names the logical shape index
stored by the original shape factory. Repeated shape indices are intentional
for multiple native groups belonging to one shape. No trailing data is allowed.

A model that a `.bls` of its archive deforms has a sixth section after them, in
the same way aligned and padded: the deformation map (DEFORM_MAP_FORMAT.md). It
names meshes and vertices of this envelope's MeshPack and nothing else, so a
tool that rewrites the other sections copies it through as it is. An envelope
without a map has the same bytes as before the section existed.

A model whose textures a BTP can swap has one more, after that one: the pattern
map (PATTERN_MAP_FORMAT.md). It names materials of this envelope's ModelPlan and
images of its TexturePack. An envelope without one has the same bytes as before,
and a build from before the section refuses an envelope that has one.

A model with lists of fewer triangles has a last one, the level map
(LEVEL_MAP_FORMAT.md). It names meshes and vertices of this envelope's MeshPack
and nothing else. The same two sentences hold for it.

All bank readers retain their independent bounds/checksums/layout rules.
Envelope CRC covers every payload byte, including unreferenced resources. A
ModelPlan must have exactly the envelope part count. Cross-bank references,
sampler/mip coverage and geometry palette admission are checked by the existing
native Model loader before allocation. No bank address or coincidental numeric
ID supplies conversion provenance.

The writer receives immutable source bytes and matching native outputs. Its
generic signature/length checks do not independently prove that a caller chose
the right conversion outputs. The asset-preparation pipeline must retain source
hash receipts, exact native hashes, source-shape correspondence and any external
image dependency identities.

Original file extent is supplied by the resource archive, never inferred from an
unbounded pointer. SourceIdentity verifies the declared big-endian file length
against that actual extent before hashing. Known J3D2 model header signatures
are identity guards only; runtime geometry/material conversion does not occur.
Only fully known expanded files32B..16MiB can be identified. Unsupported loader
routes retain an empty identity and refuse native dispatch.

Source identity alone cannot distinguish identical BMDs whose external images
resolve differently in another stage/archive. The identity of such a model
therefore includes those images (`game_source.cpp`, `includeStageImage`), and the
index of `data.twilight` names the variant of each stage. A bank with the
context-required field set is refused.

Players get these banks inside `data.twilight`, already turned into ready models
(COOKED_MODEL_FORMAT.md). Loose `<sha256>.dna` files are read by development
builds only.

## Optional grouped storage

After converting a private disc, run `Tools/3ds/model_ranges.py` with the
existing native directory and an empty, separate output directory. It
keeps the originals, copies other data and verifies every stored model
against its input before writing the index. Never merge two generations
of the index and chunks. Existing directories without an index continue
to use individual files.

`models.dnx` contains the 8 ASCII bytes `DUSKMR01`, a little-endian
32-bit entry count (1–4096), a 32-bit CRC of all entries and the sorted
40-byte entries. Each entry stores the 32-byte model identity, a 32-bit
location and a 32-bit byte count. The upper 7 location bits select the
decimal suffix of `models.000` onward. The low 25 bits are the byte
offset. Start a new file only if the current one would exceed 32 MiB.

The game thread checks the index and the part sizes once, then supplies a copy of the range
to the reader. Each request gets its own file cursor. Missing keys use
the loose file path. A damaged index or missing or truncated part disables
the table and uses standalone files if present. Without those files the
damaged installation fails initialization. An I/O failure on a grouped read
also retries the standalone file. The normal per-model checksum and identity checks
still apply. For 2,258 models the table uses 90,320 bytes of libc memory.
`data.twilight` replaces this layout for players.
