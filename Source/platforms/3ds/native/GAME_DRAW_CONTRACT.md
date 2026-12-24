# How the game's packets become draws

With `DUSK_GAME_STARTUP` and `DUSK_PICA_GAME_DRAW` on, `J3DMatPacket::draw`,
`J3DShapePacket::draw` and `drawFast` select native models. The original material
load, vertex-array setup and display-list execution are compiled out. A display
list or custom packet without a native form is refused with its reason; nothing
falls back to another renderer.

The game goes on deciding what is drawn, in which order and with which values.
This page is the contract between that code and `GameDraw`.

## Resource/instance binding

GameDraw associates an opaque live game instance with one resident native Model,
a copied shape-to-part ownership map and a native uniform producer. Original
high-level packet order and hidden-shape decisions are retained. The bridge does
not interpret command bytes, source materials or registers. A visible shape
selects all its precompiled native parts, preserving their native order.

Up to 512 live instances may be bound. Each model can contain 1024 parts; one draw (one source shape) selects at most 128
and one queued record carries at most 48 parts and 24 parameter slots (a larger shape
takes several records). Each binding keeps its shape lookup (2 x 16-bit per part) on the heap.
Each mapping entry names an original shape 0 to 4095, matching the game shape object's
index. The converter must verify model identity/ownership and construct
that correspondence from its native model plan/import receipts. It must not guess
IDs from coincidental resource addresses or mix unrelated native asset banks.

A producer receives the opaque game instance and native uniform-slot number and
fills a reset DrawUniforms block. It must be noexcept and make no GPU, registry,
object-destruction or reentrant calls. It must supply actual native game inputs,
not infer success from a default identity camera/unlit pose. The bridge gathers
all selected slots before native model preflight and any geometry submission.
Failed producers and reentry reject rather than reuse a previous instance's data.

A queued record holds each parameter slot whole or, where the slot before it in
the shape has the same material (UniformBinding::repeats), its matrices alone.
An instance batch (J3DNativeInstances.h: bridge planks, cage bars) is a record of
one slot followed by the number and the matrices of each other model of the set,
drawn in turn with everything else as the first. In both cases the producer is called with
matricesOnly set and writes the palette, nothing else; for another model of a
set posedInstance names the one to read.

The number (GameDraw::detailed) is the instance's address. The renderer knows a
model by it from one picture to the next, for its lists of fewer triangles
(LEVEL_MAP_FORMAT.md). It is 0, and the model whole, while a shape scissor is
set (a mirror or a portal shows the models a second time in the picture), for a
producer with a `user` (a loose shape: its place is not its model's, and one
picture may show it in many) and for a model the game deforms.

Model and producer/user storage remain borrowed and alive until forget. Only the
mapping is copied. Successful native Model loads increment a 64-bit resource
revision; exhausted revisions refuse. GameDraw captures that revision and rejects
an unloaded/reloaded resident model before invoking its producer. This protects
resource identity, not the lifetime of a destroyed C++ object. Keep Model storage
alive and stable. Actual J3DModel destruction calls forget for its game identity;
direct GameDraw::forget does not unload the separately owned resident asset.
The global game::forget wrapper also notifies GameAssets: the last bound
instance retires that asset and releases its CPU metadata.

Per-shape budget/parameter/resource preflight remains in Model::drawParts.
Backend failure may follow a submitted prefix, so a submission reports how many
draws it made. Nothing is rolled back and no other renderer takes over: the shape
is left out, and the log and the lower screen name its model once
(`unusableModelStops` in `game_draw_api.hpp` makes test builds stop there
instead). A chain of packets is bounded to 1024, to reject corrupt or cyclic ones.

## Shared SDK frame and state boundary

The existing game GPU queue remains the sole SDK FrameBegin/End owner. The actual
platformBeginGpuFrame first completes prior shared GPU/GSP work, then opens a
nonblocking SDK frame under its existing IRQ gate. Only after success and main
target binding does the game call game::beginFrame. GameDraw then collects retired
native resources and adopts that already-open frame. It never issues a second
SDK FrameBegin or End. Merely flushing a command list is not completion evidence;
calling this API without the external completion guarantee is forbidden.

The source packet boundary explicitly binds the active render target before
drawing. Native model
draws prepare their own shader, native material, samplers and uniforms. Source
framebuffer clears already split previous PICA commands before GSP memory fills.
No existing waits/fences are removed or replaced by a cache-only operation.

At frame end the game releases the native frame bookkeeping, then its original
queue owner submits SDK FrameEnd with command-list flushing. The reset path
also closes an adopted active frame before normal shutdown, rejecting incomplete
stream/target state. The next successful external frame admission supplies the
completion barrier required for native retirement/reuse.

Ordinary `Renderer` use remains exclusive. `GameDraw` is a narrow adapter for the
shared context, not permission to call `Renderer` or `QuadBatch` from anywhere.
Panes, particles and effects enter through their own functions of
`game_draw_api.hpp`, each with its own state.

## Bootstrap, limits and teardown

`main.cpp` starts the session after Citro3D and passes it the size of the command
buffer it gave to `C3D_Init`. All the game's object files are compiled with the
same definition of `DUSK_PICA_GAME_DRAW`: a mix would give inline destructors two
meanings. No switch brings the original model packets back at run time.

The session lives as long as one Citro3D context. Initializing again after teardown
is refused before anything is allocated. Models are forgotten and their assets
unloaded by their owners before the context ends; the resources and shaders go
after the GPU has finished and Citro3D is destroyed. If something is still owned
then, the program ends through the kernel instead of claiming a clean release:
no destructor touches the GPU.

## Which ready model a game model gets

`dRes_info_c::loadResource` takes the size and SHA-256 of a BMD/BDL file before a
J3D loader changes its bytes, and keeps them in `J3DModelData` (`SourceIdentity`,
36 bytes). The resource types are BMDP, BMDR, BMDV, BMDE, BMWR, BMWE, BMDG and
BMDA, and BMDL in debug builds. A model that arrives by another way has no
identity and is not drawn until its loader is given one.

The shape boundary calls `J3DModel::drawNativeShape`, which reaches `GameAssets`
through `game::drawSourceShape`. The key is the content of the original file, never
an address or a name. The answer comes from the index of `data.twilight`; a
development build also accepts a loose `<sha256>.dna` file in
`sdmc:/3ds/zeldatp/native/`.

`GameAssets` uploads on the thread that holds the renderer. A new model may take a
free slot between two shapes; the ones in use do not change, and a retired slot
returns after the next finished frame. The files are read before that, by
`model_loader.*`.

A model that has a ready one (COOKED_MODEL_FORMAT.md) is not loaded from its bank:
its tables stay in the block they were read into and the renderer's slots point
into one block of linear memory. Both ways leave the same model to draw.

The external frame uses the command arena size passed to Citro3D. It reserves
32 KiB and budgets 4096 bytes per draw. Each draw on ARM also checks that
at least 8192 command words remain. The budget is a ceiling, not a guarantee
that the entire scene will fit. Other passes share this command arena.

Bounds: 256 resident assets, 512 instances and 2 MiB of metadata. Meshes and
textures share the linear memory of `runtime/memory_budget.hpp`. Metadata uses
`malloc`, not the game's current heap, which may be gone before the model is. A
loaded asset is shared by its instances. If unloading one fails, it stays owned,
and shutdown does not report success.

The live source adapter supplies poses, ordering, unsigned colors and affine
texture coordinates. It gathers at most sixteen matrices per part, eight where
it also gives their normal matrices. ConcatView
models (flag 0x10) have placeholder draw arrays. For mapped models the
producer combines the active packet view with each indexed joint or envelope
instead. It never transforms individual vertices. Lit ConcatView draws use
an inverse transpose for each palette entry, or the matrix itself for a joint
the game marked unscaled (`loadNrmMtx`) unless joints blend, and reject singular
transforms of joints that blend.
Position projectors of mode 8 use the original position before animation
when the supplied matrix includes model placement. Post projection consumes
the posed point and the matrix with inverse view already applied.

A value that is not a number, a singular view and a calculator the producer does
not know are refused, not guessed. The factory requires every input before it
allocates GPU memory. A material takes up to eight lights; the vertex programs take
six in one draw (`ordinaryLights`, `contracts.hpp`).

Linear perspective fog uses the third texture unit, one free combiner stage
and the existing 8 by 8 placeholder texture filled with an opaque horizontal
ramp. The shader computes distance using the active view and optionally
interpolates the ten radial samples at the vertex. The combiner interpolates
RGB only. Other fog modes and materials without these free resources reject.

An external image can differ across stages even for identical BMD bytes. The
identity of such a model includes its images (`includeStageImage` in
`game_source.cpp`); a bank that is marked as such and has no identity of its own is
refused. Fog values are given for each draw.

## Main-target camera contract

`publishCamera` accepts the authored clip-depth `[-W,0]` projection and continuous
logical canvas/window values on the render owner during an active shared frame.
`prepareCamera` composes the sideways display orientation and viewport/depth
range once per pass. It does not transform mesh vertices or decode GX state.
`target` applies the prepared physical scissor when the main target is bound.
`applyCamera` copies the prepared matrix into a producer's native uniform block.

Frame begin/end, unconverted camera setters and raw display-list execution
invalidate the publication. Offscreen/custom targets are not admitted. Failed
publication clears prior validity; producer-time invalidation poisons the
current preflight. A fresh main-target publication after an offscreen pass
requires a subsequent main-target bind.

A delayed front-end change only sets an atomic invalidation flag. Matrix
publication, binding and draw state belong to the render owner. The owner
clears the flag before preparing a new publication and checks it on target
selection, parameter copy and source draw.

## See-through bodies

`mDoExt_invisibleModel` (Midna, the light spirits, ghosts) draws a model twice:
one packet per joint writes the depth of its shapes, then the material packets
colour the nearest surface. `game::setShapePixel` chooses the pixel operations:
the material's own, depth only with its alpha test, or depth only without one.

A shape whose alpha is 1 at every fragment needs one draw. `Model::solidAlpha`
proves it when the bank loads (every stage passes a constant 1, or one colour
register's alpha that the game sets; the blend is source alpha over the
picture). While the picture is painted, the joint packet asks
`J3DNativeDepthWithColour`: when the register holds 255, no fade thins the
model, and the shape has not been coloured yet, the depth draw is left out and
the shape's first colour pass replaces the picture and writes the depth
(`solidPixels`). Later passes of the shape add to it as before. What another
packet drew behind the shape between both draws is covered either way.
The table (`solid_shapes.hpp`) belongs to the game thread and is cleared with
the draw lists. The log says how many depth draws were asked and left out
(`Native PICA bodies`); the A/B switch `twopass` draws both again.

## Each model's own material values

The models of one data share its materials. The original copies a model's
colours, lights, fog and texture matrices into that model's display list when
it is entered (`J3DModel::diff`, `J3DMaterial::makeDisplayList`); the native
painter reads the material later, when every model of the picture has been
entered. `J3DJoint::entryIn` therefore keeps what it finds in the material
(`J3DNativeValues.h`) and the producer reads it through `J3DNativeMaterial`:

- for a data that has given a second model (`J3DModelData::keepsNativeValues`),
  from the first picture with both on;
- for one model whose actor takes a value back after the entry (a bomb's red
  blink) or sets its tevStr again for the next model (`dKy_tevstr_c::nativeSet`).

Any other model reads the shared material and pays one test per joint. The
light contents are copied, a model's lights once for all its materials. Texture
numbers, stages, blending and the depth mode are still the shared material's.

The store holds 96 KB a picture, belongs to the game thread and starts over
with each draw phase. A model that finds no room shows the shared material; the
log counts it (`Native material values ... without room`, which should stay 0).
An instance batch shows the values of its carrier. The A/B switch
`sharedvalues` paints every model with the last one's values, as before.

## Blend and depth write that an actor writes

The bank holds the pixel operations of a model's file. A few actors write
others while their model fades or turns solid. In the original those reach the
GX with the model's differed list, which sends blend and Z mode of a model made
with `J3DDiffFlag_Blend`, and never the alpha compare. Such an actor calls
`J3DModel::setNativePixels` after it has written a material: the shape's packet
keeps the blend (replace, over, add) and the depth write as one `PixelOverride`
(`writtenPixels`). A model made without the flag keeps the state of its file,
as in the original.

The first colour pass of the shape takes it; a later pass and the passes of an
intermediate chain keep their own, and the chain's composite takes it. In a
model drawn as one body, a material that writes no depth lays none in the joint
packets either (the original sends the differed list after their Z mode), and
one that adds to the picture keeps both of its draws.

The callers are Death Sword, the Bari, the Twilit Bloat, Blizzeta's room,
cutscene actors that turn see-through (`d_a_demo00.cpp`) and the bottom of a
water (`MA01` in `d_kankyo.cpp`).

## Models that dissolve

On the way through a portal the game adds a stage to every material of Link's
models (`d_resorce.cpp addWarpMaterial`): an image laid over the model by a
matrix that moves each tick multiplies colour and alpha, and only alpha above
128 is drawn. The converted materials do not have that stage.
`onWarpMaterial`/`offWarpMaterial` leave the image in the model data
(`J3DModelData::setNativeDissolve`), the native pass gives it and the
material's last matrix to `game::setShapeDissolve` for each shape, and
`Renderer::emitDissolving` adds the stage as it draws.

Only PICA unit 0 can project, so the material's own image there moves to a free
unit. With no unit free (Link's eyeballs) the shape is drawn twice: the image
alone with the alpha test and the depth, then the material at equal depth,
multiplied. A material that keeps two images takes one fog factor for the whole
draw meanwhile. Depth-only passes with an alpha test are cut alike; those
without one and the real shadow stay whole.
