# Native fragment material pack versions 1 to 5

`DUSKMT01` stores native fragment programs and render states. It contains no
source material records, original enums, source register bank or draw commands.
The renderer prepares Citro3D environments from these native descriptors once
at material creation. It does not run the Mac compiler on the console.

All integers are unsigned little-endian. File size is at most 81,952 bytes.
There are 1..256 records. IDs are nonzero, strictly increasing and may be sparse.
Empty source banks do not need a material file.

The 32-byte header contains magic[8], version=1 or2, file size, record count,
directory offset=32, directory bytes=count*32 and CRC32. Version 3 is
version 2 plus the fog-after flag below; version 4 is version 3 plus the route
byte below; version 5 is version 4 plus the direct pass byte below. Older
runtimes refuse a newer version at the header. CRC is IEEE reflected
`0xedb88320`, initial/final XOR `0xffffffff`, covering the first 28 header bytes
followed by the directory. It is an integrity check, not authentication.

Each 32-byte directory record has eight words: ID, payload offset, payload size,
payload CRC32, three native image IDs and requirements. Requirements bit0 means
an explicit native fog binding is needed. Bit1 marks an initial-state snapshot,
which normal instantiation rejects. Unknown requirement bits reject. Image ID0
means no binding; consumed texture-mask bits require nonzero IDs and vice versa.
The complete payload region immediately follows the directory. Gaps, overlap,
noncanonical positions and trailing bytes reject. Directory metadata is owned;
later edits to borrowed directory bytes cannot enlarge a span or clear a saved
requirement. The caller retains immutable file bytes until records are decoded.

## Native payload

The 32-byte prefix contains these fields:

| Offset | Field |
| --- | --- |
| 0..5 | stage count1..6, texture mask, blend, cull, depth compare, alpha compare |
| 6 | flags: depth test, depth write, color write, alpha write, fog, fog-depth-flip in bits0..5; bit6 fog-after (version 3 and later) |
| 7..9 | alpha reference, RGB buffer-update mask, alpha buffer-update mask |
| 10 | route (version 4 and later, else zero): 0 main, 1 intermediate first, 2 intermediate, 3 composite |
| 11 | direct pass flags (version 5, else zero): bit0 black fog, bit1 later pass, bit2 alpha test only in depth-only draws |
| 12..19 | packed native buffer RGBA8, packed native fog RGBA8 |
| 20..25 | custom blend RGB/alpha equations, RGB source/destination factors, alpha source/destination factors |
| 26..31 | zero |

Routes (version 4). A translucent or non-depth-writing material that needs
more than one native pass draws its passes into the renderer's intermediate
RGBA8 colour buffer (240x400), which borrows the main target's depth buffer
read-only. Intermediate records (routes 1 and 2) have no depth write, alpha
compare `always` and no fog. Route 1 starts a chain; route 2 continues it.
The composite (route 3, record ID `material | 7<<16`) draws the same mesh into
the main target with the authored blend, alpha compare, depth state and fog;
its unit 0 samples the copy of the intermediate at the fragment's own screen
position. The composite's texture mask has bit 0 set and its unit 0 image ID
is 0: the renderer supplies that texture. When the passes cannot carry the
whole expression (a signed add/scale over their sum, or more than three
texture bindings), the passes compute an inner sub-expression and the
composite's stages finish the outer one: units 1 and 2 may then sample the
material's own images (mask bits 1-2, non-projected coordinates), and its
stage count may exceed 1. Exact except where the mesh overlaps itself on
screen (the intermediate keeps the last layer only).

Direct passes (version 5). Most translucent materials over the one-pass
limits need no intermediate: a blend by the draw's alpha distributes over a
sum of passes, `(A+B)*a + D*(1-a) = [A*a + D*(1-a)] + B*a`. All their records
have route 0. The first one is the authored draw (depth, alpha compare, cull,
blend); the later ones (`material | k<<16`) repeat the mesh with bit1 set, no
depth write, and the depth compare `equal` where the first pass writes depth,
else the authored one. Three forms (`j3d_native_materials.direct_multipass`
takes the one with the fewest passes):

- the later pass computes the alpha again and adds its colour by source alpha;
- the first pass writes its alpha to the target (alpha blend one/zero) and the
  later ones add by destination alpha;
- an alpha that needs passes of its own is multiplied together in the target
  first (colour write off), then every colour pass blends by destination alpha.

In the last two forms a pixel that fails the alpha compare must not leave an
older alpha behind for the later passes. Where the first pass writes depth the
`equal` compare keeps them out. Where it does not, the failing alpha is 0 and
bit2 tells the renderer to test it only in depth-only draws: the colour draw
then writes that 0. Bit0 fogs a pass towards black, because the first colour
pass already mixes in the fog colour; it needs the fog requirement. A
depth-only draw and the shadow silhouettes take the first pass only.

The result equals one GX draw within two bytes wherever the passes' colour sum
stays within 1. GX clamps a larger sum before it fogs and blends; the passes
clamp after, so such a pixel is brighter while the draw is also translucent or
fogged. Layers of one part that overlap on screen blend pass by pass.

Paired images need nothing in this format. Before it settles for several passes
the converter looks for two images that one pixel reads at the same coordinates,
one of them for a single number (a mask, the side of a threshold), and stores
that number in the alpha of the other (`native_image_pairs.py`). A pair is an
ordinary image after the model's own. With it the light spirits' bodies are one
pass of five stages and fog instead of two passes and a fog overlay; the
threshold's ramp keeps 32 of its 256 steps there.

Enum domains match `contracts.hpp` in declaration order. Native packed RGBA8
has red in its low byte. The three original authored blend presets retain their
existing semantics; custom blend supplies independent native color/alpha state.
It does not imply that framebuffer or original destination-alpha policy has
been converted.

Exactly `stage count` records follow, each32 bytes: three RGB sources, three
alpha sources, three RGB operands, three alpha operands, RGB/alpha function,
RGB/alpha scale, constant RGBA8 word and12 extension bytes. Version1 requires
all12 to be zero. Versions2 and3 use the first4 for RGBA constant component bindings
and requires the remaining8 to be zero. Binding0 retains that literal component;
binding1..32 selects component `(binding-1)%4` of native color parameter
`(binding-1)/4`. Future versions/unknown selectors reject. Functions/operands/scales
use the native descriptor domains. Missing consumed textures, undefined
first-stage PREVIOUS and unsupported enum combinations reject.

Fog-after marks the last pass of a multipass material (the converter splits an
opaque, depth-writing material over the one-pass limits into passes drawn at
equal depth; `j3d_native_materials.multipass`). It requires the per-draw fog
requirement bit and excludes the fog LUT: the equal-depth fog overlay fogs the
composed passes after this draw, never the pass itself.

If fog is enabled,256 little-endian float32 LUT entries follow. They must be
finite values in[0,1] within the native scalar domain. No source fog conversion
occurs at loading or drawing. Total payload size must equal32+32*stages plus
1024 bytes only when fog is enabled.

`MaterialPack::material()` checks selected payload CRC, reserved bytes, complete
length, native semantic validation and image IDs. It returns an owned
`MaterialView`, not casts or pointers into file structs. Successful `open()`
alone does not establish semantic validity of every payload.

## Instantiation

Call `instantiateMaterial(view, fogParameters, output)`. If fog is required,
the caller must provide an explicit native environment binding, including an
explicit disabled binding when appropriate. Required fog is never silently
removed. Unknown image bindings or invalid native state reject.

Initial snapshots also reject by default. `allowInitialSnapshot=true` is for an
explicitly controlled snapshot/immutable fixture. It is not a way to certify
dynamic original material support. After successful instantiation, create the
renderer material and resolve native image IDs to live texture handles before
submitting native meshes. Normal resource budgets and retirement apply.

For a parameterized material, supply `DrawUniforms::material` with eight packed
native RGBA8 colors and a supplied-mask bit for each required parameter. Values
may change for each draw. Missing required producer values reject before GPU
state submission; they never reuse the last object's colors. Literal component
bytes remain authored. Native fixed component wiring assembles up to six stage
constants; no source register file, expression evaluation, heap allocation or
material recreation occurs per draw. The prepared template stays immutable.
`QuadBatch` captures its parameters at begin, like its other draw uniforms.

## Offline source scope

`native_material_pack.py` writes explicitly authored native descriptors.
`j3d_material_source.py` bounds initial MAT3 declarations. The separate
`j3d_native_materials.py` compiles initial fragment expressions through a
symbolic graph and native accumulator scheduling. It can eliminate dead source
register operations and reorder native texture bindings so one projected input
occupies PICA unit0. Original shader-space/texgen matrices remain separate.

Source compilation always requires `allow_normalized_arithmetic=True`. Choose
exactly one of `specialize_initial_constants=True` or
`preserve_color_parameters=True`; both remain false by default. Snapshot records
are tagged initial snapshots.
They are valid only for those initial register/konst values. Procedural color
updates and original animations are not supplied by that snapshot path. Default
production instantiation refuses those snapshots.

The parameter path preserves unsigned RGBA8 source color dependencies in fixed
native bindings. It does not fold a parameter just because its initial value is
zero/one. The offline receipt maps source colors to native slots; the 3DS file
contains only native bindings. Signed/out-of-byte parameters, live expressions
requiring additional temporary storage and conflicting constants still reject.
The additional default-false `allow_native_temporaries=True` option permits a
bounded Mac-only search for PREVIOUS/delayed-buffer allocation when linear
scheduling cannot retain every live value. It emits the same native sources,
stage constants and RGB/alpha buffer masks; there is no search at load/draw time.
The model makes a stored stage k output available at k+2, with stores limited to
stages0..3. It never reads stage0's buffer or assumes the initial buffer contains
a graph value. Limit:64 candidate nodes,20,000 search states,6 output stages.
Failure to fit rejects. Independent RGB/alpha schedules are merged without
moving their stages. This is experimental until physical buffer timing and
combiner precision are validated. It does not bypass source arithmetic limits.

Native game/animation/environment producers must provide the actual changing
values; this compiler does not implement them. A parameter template is not a
whole source material or a guarantee of complete color-animation support.

Normalized expression checks do not prove integer source TEV equivalence or
PICA precision. Source byte wrapping, compare operations, unsupported bias,
multiple projected bindings, temporary-register pressure, stage limits and
observable pre-alpha depth writes reject rather than silently approximate.
Source dither and framebuffer/destination-alpha requirements remain in the
private receipt and require native render-pass policy/precision validation.
Lighting, texgen, samplers, fog parameters, animations and full model/game
integration remain incomplete. Every source receipt keeps `rendering_ready=false`.
