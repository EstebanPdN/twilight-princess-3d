# Native model plan versions 1 to 4

DUSKML01 contains native resource associations, uniform-slot requirements and
samplers. No original hierarchy commands, source material enums, texture
headers or GPU packet stream cross this boundary. The Mac source assembler
emits original **enqueue order**, before draw-buffer sorting. This is not a
render-ready scene or a substitute for native pose/texgen/lighting producers.

## File structure

All integers are little-endian. Maximum size 114,736 B with 1..1024 parts and 1..1024 uniform
slots. The48-byte header consists of magic[8], version 1 to 4, total file size, part
count, uniform count, required-input mask, part offset48, uniform-table offset,
uniform-table bytes, zero reserved word and CRC32. CRC is IEEE reflected with
initial/final XOR0xffffffff, covering header bytes0..43 followed by all bytes
from48 to EOF. CRC is an integrity check, not authentication.

Parts immediately follow,64B each. Each has six32-bit words: mesh ID, material
ID, uniform slot, sampler mask, pass and entry ordinal. IDs are nonzero; slot
indices are0-based; pass0 means opaque/texture-edge queue and1 means alpha
queue; ordinal must equal the record index. Three12-byte native samplers follow,
then one zero word. A sampler contains S/T wrap, magnify/minify/mipmap filters,
first/last mip levels, zero byte, signed16-bit LOD bias and two zero bytes.
Enum domains match contracts.hpp. Actual resident mip validation occurs when
Model loads the corresponding image, not in this metadata-only decoder.

Uniform records follow all parts,48B each: material ID, anchor node ID1..4096,
palette count1..8, eight native pose-matrix IDs and a binding word (version 4:
count1..16 and sixteen16-bit IDs in the same32 bytes). Used matrix IDs
are1..65535; unused palette entries must be zero. Every slot must be referenced;
its material must match each referring part. Matrix IDs are opaque native table
references, not hardware matrix slots. This file contains no pose matrices or
animation. Native producers populate DrawUniforms from those bindings.

Version 3 is version 2 for multipass materials (older runtimes refuse it at
the header). A uniform material ID is then the one-based source material in
bits 0–15 and a pass index 0–7 in bits 16–18 (higher bits zero); the producer
reads the source material, and the parts of pass k use the native material ID
`material | k<<16`. The converter emits the parts of the later passes right
after the first pass's part, on the same mesh and shape, each with its own
uniform slot (its own coordinates, colors and scene inputs; only the last
pass requests fog). A pass index may also name the program of one piece of the
shape: the triangles with one alpha in all three vertices, which no other part
draws (j3d_native_materials.py fog_in_parts).
Pass index 7 is the composite of an intermediate chain (material pack route
3): its part has sampler mask bit 0 set and coordinate 0 on unit 0 (unit 0
samples the renderer's intermediate copy at screen position; the plan's unit
0 sampler is clamp/nearest). Units 1 and 2 follow the ordinary rule: a mask
bit exactly when the unit has a one-based coordinate (a composite that
finishes the material's expression samples its own images there). Intermediate passes request no fog; the
composite requests the authored fog.

Version 4 is version 3 with the sixteen-ID palette above. The converter writes
it only for a model with a slot of more than eight matrices, so that older
runtimes, whose draws hold eight, refuse that model at the header and keep
reading the others. A draw of more than eight matrices has no normal matrices:
the vertex program takes the normals from the positions (contracts.hpp
`NormalForm`), which needs vertices of one matrix each.

Version 1 requires a zero binding word. Version 2 uses bits 0–2 for animated
register colors and 3–6 for constant colors. Bits 8–11, 12–15 and 16–19 select
one-based coordinate generators for texture units 0, 1 and 2 respectively.
Each selector must be 1–8 for a sampled unit and zero otherwise. Bit 20 requires an authored vertex color
and unlit channel 0 RGB and alpha, both sourced from the vertices. The live
producer checks both declarations again in case the game changed them.
Bit 21 selects a phase atlas on unit 0. Coordinates [2,0,0] use the
64-phase sun atlas. Coordinates [2,3,0] select the 16-phase Obj_gb
refraction sheet (256 × 1024 LA8). Unit 1 keeps the unmodified edge fade. Bits 22 and 23 request live
lighting and fog respectively. The header must declare the corresponding
inputs. Bit 22 is incompatible with bit 20. Bit 31 marks a unit 0 that
reads the game's frame copy (a TEX1 image named fbtex_dummy or dummy, which
the game replaces with mDoGph_gInf_c's frame copy at load) through a
projection or an MTX2x4 texgen from a UV channel: the runtime binds its frame
snapshot there in place of the bank image and maps the producer's GX
coordinates onto it (game_assets.cpp sceneSnapshot). The part's unit-0
sampler is the frame copy's own (clamp, linear, one level). It needs a
unit-0 coordinate and no motion code or atlas; runtimes older than this bit
refuse the plan. With bit 31 set, bit 30 selects a second depth-copy
sampler. Its only accepted coordinates are [1,3,0] and signed mask 1.
The depth pass reads inverted G and B from the tiled D24S8 copy. Without
bit 31, bit 30 retains its motion 4/5 scale-7 meaning. All other bits
must be zero.
Recompile private banks to supply these bindings before loading lit or fogged
models. The live model producer requires version 2 or 3. A valid mapping
does not imply the producer supports the requested transformation.

No gaps, noncanonical offsets, trailing data, unknown versions/reserved fields
or invalid native sampler values are accepted. ModelPlan copies all validated
metadata, including requirements, pass labels, bindings and palettes. Input file
storage may be released after open. Failed opens expose zero records/slots.

## Producer requirements and order

Required input bits: poses1, texgen2, lighting4, fog8, ordering16 and colors32.
Unknown bits reject. bindings(providedInputs) returns an empty span until all
required producers have been declared supplied. entry()/uniform() permit
inspection and resource preparation without that declaration. A supplied bit
is a caller contract, **not proof of correct original behavior or GPU fidelity**.
Model draw validation still checks actual native parameters and resource limits.

The returned bindings retain enqueue order. An ordering declaration does not
sort them. A native scene queue must supply final pass/camera ordering before
actual game integration. Initial source hierarchy order alone is insufficient
for translucent sorting or cross-model material queues. Other unresolved
framebuffer/render-pass, precision, animation and callback policies remain
outside this metadata format; provided flags do not certify them.

Resource IDs are local to the companion mesh/material/image packs. The source
preparation receipt pins their source/content hashes. The asset loader must
keep the correct companions together; independent valid CRCs do not establish
that arbitrary packs belong to the same model. A full native asset container
and runtime manifest binding remain future integration work.

## Source compiler scope

j3d_native_model.py resolves original parent-joint material attachment, material
prepend order and shape/group correspondence only on the Mac. It assigns native
uniform slots using material, anchor and local pose-palette identity. Source
correspondence, transform style and unresolved pose recipes stay in the private
receipt. They are not original commands interpreted by the native reader.

j3d_native_samplers.py requires explicit allow_sdk_sampler_model selection.
It maps the modeled SDK's float32 LOD scaling/clamping/quantization into exactly
representable native control constants. Edge LOD, bias clamp, anisotropy,
fractional mip clamps and nonresident ranges reject until an explicit native
policy exists. This does not prove physical derivative/filtering equivalence.
Source fragment compilation retains its own explicit normalized-arithmetic
selection and existing refusals. All source receipts keep rendering_ready=false.
