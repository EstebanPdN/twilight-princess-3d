# Level map version 1

A mesh that covers few pixels does not need all its triangles. A level is
another triangle list over the vertices the mesh already has, with the size of
a pixel from which on it may stand for the mesh. The renderer takes the coarsest
one that may: no vertex is added, no state changes, and the draw reads fewer
indices.

`Tools/3ds/native_mesh_levels.py` writes the map, for `data_twilight.py` or for
a folder of banks; `level_map.hpp` reads it. It is the optional last section of
a native asset envelope (ASSET_PACK_FORMAT.md) and refers only to mesh ids and
vertex numbers of the same envelope's mesh bank. All integers are little-endian.

| Header offset | Type | Meaning |
| --- | --- | --- |
| 0 | 8 bytes | ASCII `DUSKLV01` |
| 8 | u32 | Version = 1 |
| 12 | u32 | Exact size in bytes |
| 16 | u32 | Mesh count, 1..1024: only meshes with a level that differs |
| 20 | 8 bytes | Zero |
| 28 | u32 | CRC32 of bytes 0..27 followed by all bytes from 32 on |

Then one row of five u32 for each of those meshes, by ascending mesh id: the
mesh's id, its vertices, its indices, and the offset and size of its run. Zero
to 16 bytes, then the runs in the same order without gaps.

A run is what the mesh keeps in linear memory right after its own triangles, 16
bytes aligned and a multiple of 16 long: a head of 8 bytes, the levels of the
picture, those of a shadow caster, a box for each bone, and the lists, each on a
multiple of 16 from the start of the run.

| Head offset | Type | Meaning |
| --- | --- | --- |
| 0 | u8 | Levels of the picture, 0..15 |
| 1 | u8 | Levels of a shadow caster, 0..15 |
| 2 | u8 | Boxes: the bones of the mesh, 0 without a level of the picture |
| 3 | u8 | 1: the meshes of the model that say so change together in the picture, with as many levels each; 0: this one alone |
| 4 | f32 | Reach: how much nearer to the camera than this mesh any other of those may come, whatever the pose; 0 alone |

| Level offset | Type | Meaning |
| --- | --- | --- |
| 0 | f32 | The size of a pixel from which on the list may be drawn, above 0 |
| 4 | u32 | Where the list starts, from the start of the run; 0: the mesh's own list, unchanged at this level |
| 8 | u16 | Indices of the list, a multiple of 3; 0: the mesh is not drawn |
| 10 | u16 | Zero |

The levels of one use lie by ascending size. Two that leave the same triangles
share a list. The triangles keep their winding; the lists of a mesh whose
order cannot be seen lie in one that suits the PICA's vertex store.

A box is six f32, its middle and half its size in the units of the mesh's
vertices; half a size below 0: no vertex hangs on that bone. The nearest corner
of the boxes under a draw's matrices is no farther than its nearest vertex.

Sizes and reach are in the units of the mesh's vertices: the model's own unit
divided by the stretch of the mesh's bones at rest, the longest column of their
matrices. The renderer multiplies them by the same stretch of the bones a draw
has, so an actor's scale and that of a joint are in them.

## The picture: characters and objects

All the meshes of a model that have levels change together: as many levels each,
of the same sizes in the world. They are reduced as one surface: points where
two meet move in both or in none.

What a list looks like decides, not where its points lie: the worst point of a
figure of fifteen pixels may be off by one and nobody sees it, while a stripe on
its coat may not go. `Tools/3ds/mesh_look.hpp` draws the model and each
candidate from twelve sides in nine poses, with the images and fragment stages
of the bank, for pixels of 21 sizes. A list may be drawn from the size on where
it changes no more than **moving the whole model by half a pixel** does: over
all the picture, in the worst 3x3 pixels, and by up to half as much again in the
worst one; in colours over a ground of the model's mean colour, and in what is
covered. From two dozen sides between those, in other poses than they show, it
may change half as much again: as if the model had moved by three quarters of a
pixel. From none of all these may a thin leg or a handle go, or come: what
covers more than a seventh of a pixel where the other has nothing in the 3x3
around it. The smallest pixel looked at covers 2.8 units, where a head is about
ten pixels tall. Candidates come from two reducers: `mesh_levels.hpp`, by the
farthest point, and `mesh_shrink.hpp`, by averages of place, texture, colour and
normal. A list pays with a quarter of the model gone; of all that do, those are
kept that draw the fewest triangles from 2.8 to 64 units a pixel, with a tenth
of a triangle for each one stored.

Whole at every distance: Link and what he wears and holds; the shapes of a model
whose images change while it plays (PATTERN_MAP_FORMAT.md: eyes, mouths), and
the points others share with them; a shape drawn through another image; one that
is clear at rest; and a model that stretches in a pose beyond what a picture
holds, 836 units or one and a half times its size at rest: nobody has looked at
all of it. The open edges of an object that has a collision mesh stay: another
model may go on there.

## The picture: scenery

A room is larger than its distance, so each of its meshes goes alone. A list
here lies nowhere farther from the mesh than its size, both ways and in every
pose the room's animations have. That distance holds how far the texture slides
and what a changed colour or normal shows; a triangle faces the way of the one
it stands for; no surface passes another layer; and a lit triangle that grows
costs a 24th of its longest side, since the lights are per vertex and a lamp's
pool would go with the points inside it. Points two meshes share and open edges
stay, so no gap opens between two levels or two rooms. Each list has a quarter
fewer triangles than the one before; those are kept that are worth their memory
by the measure above, from 1 unit a pixel on.

## Which list the picture gets

`level_choice.hpp` decides at the draw, by the matrices of that very draw: how
much of the mesh a pixel covers at the nearest corner of its boxes, less the
reach, with the camera's zoom and the stretch of the bones in it. A list of a
larger size is never drawn, so a model that comes nearer has its triangles back
in time at any speed. The rest keeps the changes out of sight. A model goes to
its next list where that one's size is 0.8 of the pixel and leaves it past 0.9,
one list a picture; more than one only where a whole pixel would be passed. One
that comes up a second time within eight seconds goes down again only where it
could have for two seconds of pictures in a row: an animation may bring it
nearer over and over. One that was not in the last picture takes the coarsest
within 0.8 at once. Both eyes draw the same list.

Meshes that change together follow the first of them that is drawn. Of a mesh
that goes alone the part in view (`mesh_visibility.hpp`) is drawn instead where
that is less. Any other drawing is of the whole mesh: through a mirror or a
portal, into an image of another size, without perspective, a loose shape
(`J3DModel.h`), which one picture may show in many places, and a model the game
deforms.

## Shadow casters

The shadow image is a mask: only places count, not normals, colours or
textures. A caster's tile spans 0.8 x its size in the world, so one of its
texels is several units wide, whatever the distance to the camera
(`d_drawlist.cpp`), and its level never changes while the player walks. The size
of these levels is the farthest any point lies from the whole mesh, both ways,
at rest and in eight poses. `Renderer::drawCasters` takes the coarsest one
within half a texel.
