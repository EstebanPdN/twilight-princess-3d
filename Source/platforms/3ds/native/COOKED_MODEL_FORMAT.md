# Ready models

A ready model is what `GameAssets::acquire`, `Model::load` and the renderer's
uploads make of a `.dna` pack. The Mac runs that code once for every pack
(`Tools/3ds/cook_models.py`) and `data.twilight` carries the result, so the
console only reads the bytes to their final place, flushes them and fills the
renderer's slots. `cooked_model.hpp` is the layout; this file says the same in
words. The `.dna` packs still load as before: a model without a ready one comes
from its pack.

Before, the console did it at every load. A 5.55 MB room took 577 ms after its
bytes were read: 83 for the pack's CRC, 31 for its checks and 463 in
`Model::load` (the CRC of a mesh or an image again for every part that used it,
the triangle order, the boxes of the view test, the copies to linear memory).

A model is two parts, stored one after the other (`data::readModel`). All
integers are little-endian, all reals are binary32, and nothing is a pointer.
This is version 5.

## GPU part

One block of linear memory, aligned to 128 bytes. First the images, each at a
multiple of 128: their PICA texels, every mip level behind the one before it,
as `Renderer::createTexture` takes them. Then the meshes, each at a multiple of
16 and each in up to four runs that are padded to 16 bytes:

1. the 60-byte vertices (`Vertex`);
2. the 16-bit indices, in the triangle order `Model::load` chose
   (`runtime/vertex_order.hpp`);
3. the mesh's levels, for a mesh that has any (`LEVEL_MAP_FORMAT.md`);
4. for moving meshes, the phases of the motion table (`motionPhases`), four
   bytes a vertex.

Gaps are zero.

## CPU part

One block that the model keeps. The tables follow each other without gaps, so
the counts of the header say where each one starts (`cooked::Layout`).

| Table | Entries | Bytes each |
| --- | --- | --- |
| Header | 1 | 76 |
| `UniformBinding`: what the game supplies for a uniform slot | slots | 56 |
| Source shape of each part | parts | 4 |
| Meshes: pack number, handle | meshes | 8 |
| Materials: pack number, handle | materials | 8 |
| Images: pack number, handle | images | 8 |
| Boxes of the view test | boxes | 24 |
| `Part`: one draw | parts | 48 |
| `PatternUnit`: a texture unit that follows a texture pattern | pattern units | 6 |
| `PatternChoice`: the image and sampler of a texture number it can bring | pattern choices | 12 |
| Motion code, highest bone, parameters, texture units and light flags, in use: five runs | 5 x slots | 1 |
| *zero to a multiple of 4: the resident part ends here* | | |
| Mesh records | meshes | 36 |
| Image records | images | 12 |
| Material states | materials | 212 |
| Deformation map (`DEFORM_MAP_FORMAT.md`), for a model whose vertices the game rewrites | | |

Handles are zero in the file. The renderer writes them when it takes the model,
and the block shrinks to its resident part.

Header:

| Offset | Bytes | Field |
| --- | --- | --- |
| 0 | 4 | `DLCM` |
| 4 | 4 | `cooked::version` |
| 8 | 4 | Bytes of the CPU part |
| 12 | 4 | Bytes of the GPU part |
| 16 | 4 | Boxes |
| 20 | 4 | Bytes of the deformation map, 0 without one |
| 24 | 2 x 5 | Parts, slots, meshes, materials, images |
| 34 | 1 | Inputs the model needs from its producer (`ModelInput`) |
| 35 | 1 | Eye images of a face (`face::patterns`), 0 for the rest |
| 36 | 1 | Some part tests or writes depth |
| 37 | 1 | Pattern units, 0 for a model no texture pattern reaches |
| 38 | 2 | Pattern choices |
| 40 | 36 | `SourceIdentity`: SHA-256 and length of the original model |

Mesh record: offset in the GPU part (4), vertices (4), indices (2), motion
width (2), highest bone (1), one full weight on every vertex (1), fine boxes
(1), the game moves its vertices (1: of every mesh of a model with a map, of no
other), the sphere around the mesh (centre and radius, 16), and the bytes of its
levels (4: the pack's run for the mesh, `LEVEL_MAP_FORMAT.md`; 0 without). A
negative radius says that the mesh has no boxes. The boxes of the meshes follow
the order of the records: for each mesh one box per 96 indices and then, with
fine boxes, one per 24.

Image record: offset in the GPU part (4), width (2), height (2),
`TextureFormat` (1), mip levels with the first (1), zero (2).

Pattern units and choices: the pack's pattern map (`PATTERN_MAP_FORMAT.md`) in
the numbers of this file. `Part` names its unit by place, from 1, and
`UniformBinding::pattern` holds the texture number at rest + 1. The images a
pattern can bring lie in the GPU part like all others. They share its one block,
so a ready model cannot give them back when memory runs out, as one loaded from
a `.dna` pack does.

Material state: the first 212 bytes of a `Material`, everything before its
baked fog table, with the flags of the direct passes. A model drawn with the
game's live fog has no such table.
`Renderer::createMaterial` makes the combiner words from it on the console, as
before: they are Citro3D's own words, and the Mac's stand-in for Citro3D does
not have them.

`UniformBinding` has bit-fields. The console's compiler proves the bit of each
one when it compiles `cooked_model.hpp`; the cooker asks its own compiler when
it starts.

## What was decided on the Mac

* The game's options: every input available, live fog, the triangle order on,
  and the screen copy present, so the 256x512 capture of screen water is left
  out.
* Fine boxes for every mesh that can have them. The console had room for
  384 KiB of them at a time; the models of one room take 106 KB at most.
* Faces: the original CMPR texels of the eyes as RGBA8, without the generated
  mip levels, and the light flags of the skin. They come from the original
  model file and only belong to a model under its own SHA-256; a variant with
  the images of a stage never had them.
* What `acquire` derives after the load for each uniform slot: every vertex has
  one full weight, every normal lies along an axis, the slot repeats the one
  before it, the vertex program makes its normals from the position matrices
  (`posesNormals`).
* The checks of `AssetPack::open`, `Model::load` and `GameAssets::acquire`. A
  pack that fails one stops the cooker, but for two of a scene the game does
  not play: they have more meshes than the renderer has slots, so no console
  ever drew them. They have no ready model.

`cook_models.py --check` loads every pack again and compares it with the ready
model adopted by the console's own code: tables, vertices, triangles, boxes,
texels, texture headers, compiled materials and the deformation map.

## What the console does

`GameAssets::acquire` asks `readyModels` first; with that unset, or for a model
it does not know, it loads the `.dna` pack.

1. `claim`: finds the model and takes its memory, one `malloc` for the CPU part
   and one block of linear memory for the GPU part. On the renderer's own thread:
   libctru's linear heap has no lock.
2. `readyModels.read` fills both. It touches nothing else, so any thread can run
   it.
3. `take`: `cooked::open` checks the records, `Renderer::adopt` flushes the GPU
   part from the data cache once and gives each mesh, image and material a slot
   that points into it, and `Model::adopt` shrinks the CPU part. A model with a
   deformation map also takes one block for its rows and the map.

Whoever has both parts in memory already calls `GameAssets::adopt` instead of all
three. `cooked::linearBytes` says, from the CPU part, how much linear memory the
GPU part needs; the model takes none after that. After a refusal both blocks
still belong to the caller.

The block of linear memory has a handle of its own. It is retired with the
handles that point into it and freed when the GPU has finished the frame.

`cooked::open` compares the magic, the version, both sizes and the identity,
and refuses counts, offsets, mip levels and material states that would lead out
of the two parts or of a table. It looks at no vertex, index, texel or map
element: `data::readModel` has checked the sum of every block.

## Changing the layout

Raise `cooked::version` with any change to these tables or to the types in them.
The console takes that one number: a model of another version is refused, never
read with the wrong tables. The size and offset assertions of `cooked_model.hpp`
stop the build when a type in the tables moves. A new meaning in an old place
they cannot see: `cooked_model_test.cpp` knows the sum of what the Mac writes for
two made-up packs, and stops when that changes.

A new table needs a count in `Header`, a line in `Layout`, a span in `Tables`
(what the model keeps) or `Ready` (what only the adoption reads), its check in
`cooked::open`, and in `Tools/3ds/model_cook.hpp` the lines that write it
(`parts`) and compare it (`differences`).
