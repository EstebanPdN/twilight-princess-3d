# Deformation map version 1

A blend-shape model (a `.bls` in its archive: the faces of 29 cutscene
archives, nine different models) has its vertices rewritten by the game while
it runs. `J3DDeformer::deform` writes one element of the model's position
array for every position its clusters move, and of the normal array when that
one holds floats and the clusters have normals. The original's display lists
index those arrays. The native vertices were expanded from the lists offline,
so the map says which array element each native vertex came from, and the
renderer reads the arrays again in every picture (`Renderer::deformStream`).

`Tools/3ds/native_deform_map.py` writes the map while the model is converted;
`deform_map.hpp` reads it. It is the optional last section of a native asset
envelope (ASSET_PACK_FORMAT.md) and refers only to mesh ids and vertex numbers
of the same envelope's mesh bank. All integers are little-endian.

| Header offset | Type | Meaning |
| --- | --- | --- |
| 0 | 8 bytes | ASCII `DUSKDM01` |
| 8 | u32 | Version = 1 |
| 12 | u32 | Exact size in bytes |
| 16 | u32 | Mesh count, 1..1024 |
| 20 | u32 | Position elements the map needs: the highest index + 1 |
| 24 | u32 | The same for normals; 0: the normals stay as baked |
| 28 | u32 | CRC32 of bytes 0..27 followed by all bytes from 32 on |

Then one row of four u32 for each mesh, by ascending mesh id:

| Word | Meaning |
| --- | --- |
| 0 | Mesh id of the mesh bank |
| 1 | Vertex count, the mesh's own |
| 2 | Offset of its position indices |
| 3 | Offset of its normal indices; 0 when header word 24 is 0 |

Then, in the same order, each mesh's position indices and its normal indices:
one u16 a vertex, padded with zero to four bytes, without gaps.

Every mesh of the bank has a row and none has a motion track. Vertices whose
bytes are equal are only merged offline when their array elements are the same
too, because the game moves each element on its own. The baked vertices hold the
undeformed arrays: they are what a draw without arrays shows.

## Drawing

The draw has two vertex buffers. The stream holds each vertex's position (and
its normal, when the map has normals) for this picture. The baked vertices give
the rest: their pointer starts after the baked position (and normal), so the
next vertex's 12 (24) bytes close the element as padding components. The order
matters: with the padding first the New 3DS read the normals and coordinates of
other vertices, and Midna's face came out crumpled (INVARIANTS.md I-PICA-42).
