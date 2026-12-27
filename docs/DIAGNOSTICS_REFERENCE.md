# Diagnostics reference

What the test build writes and the files on the SD card that change what it does. The
[diagnostics guide](DIAGNOSTICS.md) says how to take a measurement or a dump.

- [SD switches](#sd-switches)
- [`frames.csv`](#framescsv)
- [Lines of the A/B test](#lines-of-the-ab-test)
- [Lines of a diagnostics run](#lines-of-a-diagnostics-run)
- [Lines that start with `Native`](#lines-that-start-with-native)

In this page, *picture* is a frame shown on the screen, *tick* is one of the 30 logic steps of
a second, and *us* are microseconds. Names such as I-LOGIC-31 are rules of
[Invariants](INVARIANTS.md).

## SD switches

Each switch is a small text file in `/3ds/zeldatp/`; its first word or number is the value.
They are for comparisons during development, not settings: remove them for normal play.
"Diagnostic builds" are those with `DUSK_GAME_DIAGNOSTICS=ON`; a public build ignores the file.

### Speed and pace of the game

| File | Effect |
| --- | --- |
| `real-speed-off.txt` | One logic step per picture (the game slows down with the frame rate). |
| `picture-rate.txt` | Experimental, incomplete picture rate lock: the pictures per second (5 to 30). The start of each picture is held to a whole number of display refreshes after the previous start; pictures are still presented when their painting ends, so the rate on screen is not steady yet. The game speed is the same with or without it. Without the file the rate is unlocked. |
| `draw-every-tick.txt` | Rebuild draw lists on every logic step. |
| `loader-core0.txt` | Keep the DVD thread (archive reads and decompression) on the game's core instead of the second core. |
| `disc-reader.txt` | Diagnostic builds only. `0`: archives and sounds that load while the music plays are unpacked on the game's core, above the game, as before `disc_reader.cpp`, and sounds go into ARAM 8 KiB at a time (I-LOAD-16); the A of its A/B. |
| `data-contiguous.txt` | Diagnostic builds only. `now`: `data.twilight` is copied at the start as if it lay in many pieces. It needs its own length and 64 MB free. Without the word such a build only logs how the file lies. |
| `data-in-pieces.txt` | No switch: the game writes it when `data.twilight` stays in many pieces, with the sum in that file's header and the reason (B pressed, no free room in one run, the card refused). Without it the next start tries again. |
| `tick-logic-off.txt` | The play scene's collision pass, moving backgrounds, particles and frame counter run once per picture again instead of on every logic tick (it leaves colliders of deleted actors registered between ticks). |
| `transition-hold-off.txt` | Zone transitions reveal the new zone as soon as the play scene's create is done, as the original, instead of holding the curtain until the zone is ready. |
| `audio-core.txt` | Where the audio mixer runs: `auto` (no file) or `3` core 3 when a thread there provably runs beside the caller, else core 2; `2` core 2 without a check; `1 [percent]` core 1 under the system's CPU time limit (40 % if not given), else core 2. |
| `lod-read-sync.txt` | Builds without `DUSK_PICA_GAME_DRAW`: model level records of `zelda.lod` are read on the game thread (otherwise a reader thread does it and the model is drawn whole until its record is in). |
| `tick-pace.txt` | `fixed=N` (N logic ticks for every picture, for comparisons) or `cap=N debt=M` (at most N ticks a picture, the rest carried over M pictures), or `timer=1` (30.000 ticks a second of the system's clock instead of one every two refreshes, I-PACE-13). Off by default: the game keeps real time. A cap of two would make the slowest zones run 11 to 16 % slower than real time. `wait=0` lets a picture start before its tick: the game then runs ahead of real time in light scenes. By default the loop waits for the tick, and the 300-picture pace line counts the waits. |

### Improvements of the renderer

| File | Effect |
| --- | --- |
| `features.txt` | The performance improvements of the session (`runtime/perf_features.hpp`), read once at boot: `all`, `none`, or words such as `lod=0 mips=1` for `lod shadow skin vertex mips logic paint litalpha cull crrstore fade memo screen keep crowd farfade bgdist mipsharp foliage directcopy shademips`. Without the file every one is on except `cull` (it costs more than it saves on a console); `all` turns that one on too. The log names the session's choice (`Native improvements: ...`). |
| `features.txt`, more names | `calls` (packet register lists in one pass), `records` (compact worker-queue records), `join` (joined packets; needs `zelda.lod` format 2), `matcolor` (J2D memo without animated colours), `settle` (quiet retained children replayed within 40 draws): on. `paint2` (second painter, also `gx-front.txt`) and `pictape` (retained direct pictures): off, and `all` leaves them as they are. |
| `gpu-arena-256k.txt` | GPU command arena of 256 KiB instead of 1 MiB. |
| `gpu-chunk-draws.txt` | Draws per incremental submission (default 64). |
| `gx-worker.txt` | First character: `0` every draw on the game thread. `w` the worker on core 2 (the default without a file; also turns it on again after it was learned off). `d` the same queue with no second thread: the game thread draws what is queued at each sync, which proves the queue's records apart from the threading. A `v` behind `w` or `d` adds the verify checks: every bank delta is applied to a copy and compared with the bank, the sum of the bank travels with each shape, and a GPU call reached with shapes queued logs the code addresses on its stack. Verify costs about 40 % of a picture. |
| `gx-worker-learned.txt` | Written by the game, not a switch to create: `strikes=N build=<label>; ...`. A start that had the worker's thread drawing and ended on a fatal error, a CPU exception or a GPU stop is one strike; from the second strike of a build on the worker stays off, the STATS page says so in red and every measurement records `second_core=0`. A failure after the worker's thread has ended (the exit barrier) does not count. Delete the file (or put `w` in `gx-worker.txt`) to turn it on again. Another build ignores and removes it. |
| `gx-late-runs-off.txt`, `gx-sections-off.txt`, `gx-bloom-job-off.txt`, `gx-shadow-arm-job-off.txt`, `gx-palette-fast-off.txt`, `gx-rest-measured-off.txt` | Turn off one part of the work of core 2 each: particles after the translucent lists queued, the refraction check as a queued section, bloom as a job, the shadow-caster start as a job, the palette refresh without the GPU, the measured rest trial. |
| `lod.txt` | Level of detail, read once at boot: `none` the original game, `alpha13` an early set of distances, then `key=value` words (`far bg actor parts shadow grass skin census`, `fade` the share of an actor's distance over which it fades, default 0.3; `actorfar` the hard distance of small actors, default 3500; `reach` the size limit of actors as a part of the full distance, 0.2 to 1.5, default 1.15); `census=1` logs the `Native LOD` lines (on without the word only in the test build); the defaults and their meaning are in `include/d/d_native_lod.h`. |
| `batch-instances.txt` | Instance batches: `0` the original per-model draws of the rope bridge and monkey cage, `v` verify (every model also builds its own differed lists, compared byte for byte; log `verify models N differed 0`); no file: on. Log lines `Native instance batches ...` with the native reports (`report-every.txt`). Native build: read by the diagnostic builds only (the play build has the batches on); it has no differed lists, so `v` gives every model its light setup and compares what each leaves in the shared materials (log `verify light setups N differed 0`). A/B `perpiece`: B is the original per-model code (`DLPIECES case block records models alone`). |
| `frame-access.txt` | Diagnostic builds: what a draw does not need of the picture is turned off, `1` the depth, `2` the colour, `3` both (default), `0` nothing. |
| `model-vram.txt` | Diagnostic builds: images copied to VRAM, `2` read there (default), `1` copied and not read, `0` no copies. |
| `mesh-vram.txt` | Diagnostic builds: KiB of the place in VRAM for the copies of the meshes drawn most for each byte (1024 without the file, `0` none, at most 3072). With the native reports, `Native meshes in video memory:` says how many parts have a copy, and what part of the drawn indices would find their vertices and their list in a place of 256 KiB to 3 MiB. |
| `unseen.txt` | Diagnostic builds: pieces of a model that no pixel can show, `1` left out (default), `0` recorded, `2` left out and every vertex of theirs checked (slow). |
| `model-loader.txt` | Diagnostic builds: ready models of `data.twilight`, `1` read ahead of their draws (default), `0` by the picture that draws them. |
| `flat-wait.txt` | Diagnostic builds, a control: a 2D or particle look (`1`), image (`2`) or either (`3`) used for the first time waits for the queued draws, as before. |
| `shape-material.txt` | Native build, diagnostic builds only: what a slot that repeats the material of the slot before it sends. `0` everything, no file or `1` its matrices alone (every build), `2` both built and compared, instance batches included; log every 300 pictures `DLSHAPEMAT mode groups slots attempts hits verified mismatch 0`. A/B `wholeslots`: B is `0` (`DLREPEAT case block repeated whole`). |
| `gx-overlap.txt` | The worker's share of a picture: `0` the former order, `1` within the painter only, `2` (default) the painter ends without a sync and the worker draws on during the next logic tick. |
| `gpu-cull-off.txt` | Off-screen blocks of 64 triangles of resident rigid draws are submitted too. `gpu-cull-refine.txt` uses smaller bounds for large draws instead. |
| `gpu-first-part.txt` | Draws in the first submission of a picture (default 8, then 16, 32, 64); `0` the former fixed size. |
| `gpu-present-flush-off.txt` | The game emits the framebuffer flush, invalidate and early-depth clear before the picture's present when the picture's last draws were raw replays (HUD tape, retained screens), which bypass the Citro3D bit that makes it emit them. The file turns that off, for comparing. |

### Picture

| File | Effect |
| --- | --- |
| `stereo-off.txt` | No stereoscopic 3D. |
| `stereo-60-off.txt` | With the 3D slider up always one picture a tick, 30 a second (v1.1). |
| `stereo-detail.txt` | With the 3D slider up, where the GPU is late, small and distant models use their lists of fewer triangles a little earlier. Without the file the detail is that of v1.1. |
| `replay-ahead-off.txt` | The second picture of a tick starts only when the game's logic is through (v1.1). Without the file it starts as soon as the GPU has finished the first one. The log line `Native second images` counts both. |
| `close-behind-off.txt` | The end of a picture waits for its last list to finish before it is sent to the GPU (v1.2). Without the file it is queued behind the lists. |
| `measure-3d.txt` | Measures the places it names, or a usual set if it is empty, writes a CSV to `3ds/zeldatp/measure/` and closes the game. The file is renamed as it begins. The words it knows are in `runtime/measure_3d.hpp`. |
| `stereo.txt` | Stereoscopic 3D settings, `key=value` words: `pixels=` separation of the eyes at infinity with the 3D slider at the top (default 10, 0 to 40), `screen=` share of the camera's distance to what it looks at that stays at the screen depth (default 0.6: Link a little behind the screen). The hardware slider selects one or two eyes each picture. Legacy `slider=` overrides are ignored. Zero separation also selects one eye. |
| `saturated-projections.txt` | Diagnostic builds. Prove an additive projector always yields white before dropping its texture read and coordinate transform. |
| `spirit-masks.txt` | Diagnostic builds. Check both I4 masks over the complete mesh UV bounds and all stored levels before omitting their inactive highlight branches. Check `Native light spirit masks` for qualified draws. |
| `depth-alpha.txt` | Diagnostic builds. For depth-only passes with live alpha, plan the channels the test reads after validating the original inputs. It also covers unconditional depth writes when all colour writes are masked. |
| `movie-off.txt` | No title film. Without the file, the title plays it (S_MV000, the 608 × 448 THP and its stereo track of the disc) when nobody presses a button for a while, as the original does; any button ends it. |
| `projector-gpu.txt` | Diagnostic builds, off by default. Test PICA position, lighting and coordinates for paired I4 projectors. Add `projector-casters.txt` for shadow casters. The CPU still clips camera crossings. Compare `Native paired mask totals`, both eyes and the shadows against the same route without this switch. |
| `projector-casters.txt` | Diagnostic builds, off by default. Test the two projected masks with the original object-space shadow geometry and bone matrices. Check the colour, the shadow and the caster retention counters. |
| `bloom.txt` | Use `1` for the glow of three small three-tap blurs (the default), `0` to isolate the pass or `2` to test the eight-tap filter at both scales. The latter adds one 32 KiB target in mono and one 64 KiB target in stereo. An allocation failure logs a fallback. The two filters have different sample patterns and require separate visual and timing runs. |
| `geometry-extra.txt` | Diagnostic builds. Try 1536 KiB of transient geometry at startup. If allocation fails the standard 1024 KiB arena remains available. Confirm `geometry_capacity` in bytes. Compare frame demand before shrinking, reclaimed frames, cumulative wait time and minimum free linear memory on matched runs. |
| `gyro-off.txt` | No gyroscope aiming in the first-person aim modes. |
| `refraction.txt`, `particle-mask.txt` | Particle effect levels (see `developer_script.cpp`). |
| `texture-compact-off.txt` | Textures keep their 32-bit storage instead of the 16-bit plans that hold the same picture. |
| `texture-levels-bias.txt` | A number of levels (-2 to 2; default -0.5) added to the level-of-detail choice of the texture levels this port generates: 0 gives way to the smaller levels sooner (softer, cheaper for the PICA), -1 later (sharper). The switch `mips=0` in `features.txt` turns the generated levels off. |

### Sound

| File | Effect |
| --- | --- |
| `mixer-plain.txt` | The audio mixer renders every voice into its own cleared buffer and then adds it, instead of adding it straight to the stereo mix. |
| `mixer-verify.txt` | With the fixed-point mixer, each subframe is also rendered by the float path; the log prints the largest difference and the samples over 1/32768 (must be 0). |
| `mixer-old.txt` | The former mixer: 48 kHz, float. `mixer-48k.txt` keeps 48 kHz only, `mixer-float.txt` keeps the float voices only. |

### Game logic (`logic.txt`)

| File | Effect |
| --- | --- |
| `logic.txt` | Exact game-logic rules (`include/d/d_native_logic.h`), read once: `none` every rule off, `verify` every rule on in verify mode, then `key=N` (`0` off, `1` on, `2` verify) for `procindex actorindex envelope frsqrte fmaf rnd math kytag12 mistlane ccpre ccbox chainrest shoprest weeds lines snowlane snowdraw fishhook doorevents crrskip gdwrite`; `census=1` logs the `Native logic` lines every 300 pictures; without the word only the test build (`DUSK_GAME_DIAGNOSTICS=ON`) and the verify modes do. Verify modes run the original next to each rule and count differences. |
| `logic.txt` words of the models | `anmcache`, `anmheap`, `calcwait`, `rdjoints` (`=0` off, `=1` on, `=2` verify); all on. |
| `logic.txt` word `nodrawtick` | The actors' "not drawn" condition on logic ticks that draw nothing: `=1` makes `fopAc_Draw`'s frustum test there too (no drawing), so each tick's logic reads the condition of the tick before, as on the GameCube; `=2` makes the test and only counts where it differs (`Native logic nodrawtick` line, also turned on by `verify`); `=0` (default) as before. A/B in one run: `ab=logic:nodrawtick`. Its cost is the named timer `tick.notDrawn`. |
| `logic.txt` words `jointmask`, `culljoints` | A model's calculation leaves out the joints that nothing reads; a read of one, a draw or a blend first makes the whole calculation of that tick. `jointmask` (`=1`, default): on ticks that draw nothing. `culljoints` (`=0`, default,): on drawn ticks, for the reviewed actors that the last picture did not show (`cullFields` in `m_Do_ext.cpp`: 14 kinds of enemy without joint callbacks and 21 with them, among them the Bulblins, whose own `rdjoints` then rests; `nativeJointFields` in `d_a_npc.cpp`: 54 kinds of villager; those with callbacks also leave joints out on ticks that draw nothing, seen or not). `=2` makes every such calculation both ways and compares. Every 300 pictures (diagnostics build or `census=1`): `Native logic culljoints, per picture: ...` and the `jointmask` line, whose end stands on the next log line (`Native logic (cont.): ...`). Expected: `lost 0.00`, `mismatches 0` and `draw calcs N/0`; `reads outside` above 0 is no error: that kind of model makes the joint from then on. In the slots line `B1`, `B4` or `B5` after a profile is a difference. A/B in one run: `ab=logic:culljoints` (B on), with `DLJOINTS case block calcs left owed` per block: calculations made in part, joints left out, whole calculations made after all. |
| `logic.txt` word `hiddenmidna` | Midna while nothing shows her, as wherever Link is human (I-LOGIC-44): of her 29 joints only those the game reads are calculated (the head, the first of the hair and their parents: 6), and her mask, hands, hair hand and the light under her shadow are not placed. `=1` (default); `=0` the original; `=2` every such calculation both ways, compared. Every 300 pictures (diagnostics build or `census=1`): `Native logic hiddenmidna, per picture: ticks nothing showed her N; draws that found her parts unplaced 0 (logic.txt hiddenmidna=1; ...)`. The first number is the logic ticks of a picture while Link is human and 0 while he is a wolf or in a cutscene; the second must be 0. Her joints and checks are in the `jointmask` line (expected `mismatches 0`, `lost 0.00`, `draw calcs N/0`; `draw` there also counts the calculations made before one of her animations is loaded), and in the slots line as ` 255:6/29`. A/B in one run: `ab=logic:hiddenmidna`, where A is the new way and B the original's. |
| `logic.txt` word `namesearch` (diagnostics build only) | A search of every process for actors of a few names (`fpcM_SearchNamed`: waterfalls after bombs and arrows, and 13 other actors) asks its judge about those actors alone, from a list kept until a process enters or leaves a layer (I-LOGIC-28). `=1` (default); `=0` every search walks all processes, as the original; `=2` the walk answers and is compared with the list. Every 300 pictures: `Native logic namesearch, per picture: searches by name N, lists made N; verify checks N mismatches 0`; its time is `procSearch` of the sections line. A/B in one run: `ab=logic:namesearch`, where A is the list and B the walk. |
| `logic.txt` word `slotboxes` (diagnostics build only) | A collision query walks a list of the registered collision objects that holds their boxes side by side and stops only at those it reaches; the tests of before follow for these (I-LOGIC-31). `=1` (default); `=0` every registered object is asked, each for the box it keeps; `=2` that walk answers, every object its box test lets through must be one the list stops at, and a wall scan must end on the object the whole scan ends on. Every 300 pictures: `Native logic slotboxes, per picture: objects the collision walks stopped at N of N registered; verify checks N mismatches 0`. A/B in one run: `ab=logic:slotboxes`, where A is the list and B the walk of every registered object. |
| `logic.txt` word `jointwalk` (diagnostics build only) | The walk over a model's joints puts the current matrix and the scales back only where something reads them and stores a joint's matrix to its two places at once (I-LOGIC-32). `=1` (default); `=0` the original's walk for every whole calculation (one of chosen joints, `jointmask` and `culljoints`, always takes the new one). No verify mode: the host test compares every joint. A/B in one run: `ab=logic:jointwalk`, where A is the new walk and B the original's. |
| `logic.txt` word `drawvalues` (diagnostics build only) | The values a native draw takes from its live material (`nativeGameParameters`): a light's falloff read as bits, a colour whose four parts are bytes copied whole, only the scene light that a slot without a light object asks for, and no search for warps in a material without indirect stages (I-LOGIC-36). Unusual values go through the former tests. `=1` (default); `=0` the former tests for all. No verify mode: the host test compares every value. A/B in one run: `ab=logic:drawvalues`, where A is the short ways and B the former tests; the A/B `parts` shows the time by part (`DLPARTS`: lights, fog, tail, warp). |
| `logic.txt` word `actorlights` (diagnostics build only) | The six lights a model takes from its actor's room (`dKy_setLight_nowroom_actor`, `d_kankyo.cpp`) are the last answer of that room while all that it was made from is the same, compared by value on every call: the view, the room's lights and their switches, the sky, the effect lights, the camera and the actor's strength (I-LOGIC-40). `=1` (default); `=0` every call works them out, as the original; `=2` every call works them out and is compared with what the kept answer gives. Every 300 pictures: `Native logic actorlights, per picture: calls for an actor's lights N, of the actor of the call before N, served by a kept answer N; verify checks N mismatches 0`. A/B in one run: `ab=logic:actorlights`, where A is the kept answers and B every call worked out. |
| `logic.txt` word `posework` (diagnostics build only) | The pose of an animated model with the same values for less work (I-LOGIC-41): a curve of a joint animation is asked where it stood last before it is searched, and a rotation is searched and prepared in whole numbers; the matrix of a joint of scale one is made in registers and stored to both its places; a morph makes the quaternions of the pose it keeps when a blend asks for them; the skin products read the model file's words. `=1` (default); `=0` the former ways; `=2` the former ways too, whose values stay, compared with the new ones. Every 300 pictures: `Native logic posework, per picture: joints sampled the short way N, the former way N, quaternions made for a blend N; verify checks N mismatches 0`. The former way above 0 with `=1` is no error: a curve or a frame the short way leaves alone (no curve of the game's disc is one). A/B in one run: `ab=logic:posework`, where A is the new ways and B the former ones. |
| `logic.txt` word `mistlane` | The dark mist of the Palace of Twilight (`d_a_kytag12.cpp`): its particles that only sway and fall are moved in runs by a loop of their own (I-LOGIC-33). `=1` (default); `=0` every particle goes through the original loop's body; `=2` both ways, each particle compared. Every 300 pictures where the mist runs: `Native logic mistlane, per picture: particles taken in runs N of M; verify checks N mismatches 0`. `kytag12=0` turns it off too. A/B in one run: `ab=logic:mistlane`, where A is the runs and B the body. |
| `logic.txt` word `ccbox` | Push colliders (`cCcS::ChkCo`, `c_cc_s.cpp`): the pairs loop goes over a list of the colliders' boxes and stops only at those that touch the first one's box (I-LOGIC-34). `=1` (default); `=0` every pair is looked at, with `ccpre` as before; `=2` every pair is looked at, and each that hits must have boxes that touch. Every 300 pictures the collision line tells the pairs, `collider pairs co N (area M, ...)`, where M with `=1` counts only pairs that pass both tests; in verify mode also `Native logic ccbox: verify checks N (pushes) mismatches 0`. A/B in one run: `ab=logic:ccbox`, where A is the boxes and B every pair. |
| `logic.txt` word `chainrest` | The six chains of a locked door (`d_a_obj_keyhole.cpp`): one whose calculation gave back the places it was given is left as it stands until something it is made from changes (I-LOGIC-35). `=1` (default); `=0` every chain is calculated on every tick; `=2` every chain is calculated, and one at rest must come out with the same places, angles and matrices. Every 300 pictures in a room with a locked door: `Native logic chainrest, per picture: door chains at rest N of M; verify checks N mismatches 0`. A chain that was hit or rolled into, and all six when the lock was touched, are calculated for up to 13 seconds more, until the last of the sway is gone. A/B in one run: `ab=logic:chainrest`, where A leaves them alone and B calculates them. |
| `logic.txt` word `shoprest` | Hena's fishing shop (`d_a_mg_fshop.cpp`, room 86): the 48 lures on the wall while none sways, the three rods and the boards of the marble game that keep their place are left as they stand (I-LOGIC-37). `=1` (default); `=0` all are placed again on every tick; `=2` all are placed, and what one at rest writes must come out as it was. Every 300 pictures in the shop: `Native logic shoprest, per picture: groups of the fishing shop at rest N of M; verify checks N mismatches 0`. A tick has ten groups; all rest but for the 38 ticks after Link rolls into something and while the board is lifted or tilted. A/B in one run: `ab=logic:shoprest`, where A leaves them alone and B places them. |
| `logic.txt` word `weeds` | The 60 weeds in the tank of Hena's fishing shop (`d_a_mg_fshop.cpp`, room 86), 14 links each, which sway on every tick (I-LOGIC-38). `=1` (default): a link's two angles come from one table entry each and move its end without a matrix, and only the fish that move near a clump are asked whether they touch a weed; `=0` the original way; `=2` the original way counts and the new one is compared with it. Every 300 pictures in the shop: `Native logic weeds, per picture: ticks N, links that asked the functions N; verify checks N mismatches 0`. A tick checks 60 weeds. The links that asked the functions are those that lean more than 45 degrees; there should be next to none. A/B in one run: `ab=logic:weeds`, where A is the new way and B the original one. |
| `logic.txt` word `lines` | The lines of the 3D line materials: ropes, reins, hair, threads, the weeds of room 86 (I-LOGIC-39). `=1` (default): the game thread sends the points a material's lines go through, once and by value, and the drawing core makes the strips and lights them (`native/lines.hpp`); `=0` the game thread makes the strips and sends every vertex; `=2` it does so too, and compares each corner with what the points give. Every 300 pictures in a room with lines: `Native logic lines, per picture: line materials N, points N; verify checks N mismatches 0`. Counted are the materials sent as points (and, with `=2`, those compared). A material the renderer refuses is left out whole and counted: `Native queued lines refused: ...` says who sent it and its first point out of range. A/B in one run: `ab=logic:lines`, where A sends points and B vertices; `DLLINES` has the time of both threads. |
| `logic.txt` word `snowlane` | The blowing snow of Snowpeak Ruins (`d_a_kytag13.cpp`): its flakes that fall or fade are moved in runs of eight by a loop of their own (I-LOGIC-42). `=1` (default); `=0` every flake goes through the original loop's body; `=2` both ways, each flake compared. Every 300 pictures where it blows: `Native logic snowlane, per picture: flakes taken in runs N of M; verify checks N mismatches 0`. New flakes, and those that start again from the top, are always the body's. A/B in one run: `ab=logic:snowlane`, where A is the runs and B the body. |
| `logic.txt` word `snowdraw` | The drawing of the snow, blowing or falling (`dKyr_drawSnow`): each flake is first asked by its centre whether the picture can show it, and only one it can show gets a size, a colour and a record (I-LOGIC-43). `=1` (default); `=0` the original's loop; `=2` the loop draws, and the records of each flake are compared. Every 300 pictures with snow: `Native logic snowdraw, per picture: flakes N, quads of them drawn N; verify checks N mismatches 0`. A/B in one run: `ab=logic:snowdraw`, where A is the new way and B the loop; `DLWEATHERAB` has the snow's time in both, and their quads must be as many. |
| `logic.txt` word `fishhook` | Whether one of the fish is on a hook, which each fish (`d_a_mg_fish.cpp`) asks on every tick, is noted once a tick (I-LOGIC-60). `=1` (default); `=0` each fish asks all the others; `=2` it does so too, and must find none where the note says none. Every 300 pictures in a room with fish: `Native logic fishhook, per picture: fish that asked for one on a hook N, answered at once N; verify checks N mismatches 0`. A/B in one run: `ab=logic:fishhook`, where A is the note and B the questions. |
| `logic.txt` word `doorevents` | The events of a door that waits (DOOR20, `d_a_door_shutter.cpp`): the ids it found last are kept while no list of events comes or goes, the door keeps its room and Link his form (I-LOGIC-61). `=1` (default); `=0` it asks for each name on every tick; `=2` it asks, and the kept ids must be the same. Every 300 pictures in a room with such a door: `Native logic doorevents, per picture: doors that asked for their events N, answered with the last ones N; verify checks N mismatches 0`. A/B in one run: `ab=logic:doorevents`, where A keeps the ids and B asks. |
| `logic.txt` word `pcensus` | With `census=1`, times the logic of every picture instead of one in 30: `Native logic sections, timed ticks drawn D undrawn U; ms per tick drawn/undrawn (calls per tick): particle3D ...`. Ticks that draw nothing appear in live runs (`--live`) only. On them the particles leave out the steps only a draw reads (I-LOGIC-26, no switch), so `particle3D`'s second value should be the lower one. |
| `logic.txt` words `drawcalc=0/1/2`, `crowd=0/1/2` | Midna's demo face calculated once per picture instead of once per logic tick (`drawcalc`, exact), Castle Town's walkers making their joints only when drawn (`crowd`, also a `features` switch); `2` is the verify mode (both ways, compared, counted in the log). |

### GPU guard

| File | Effect |
| --- | --- |
| `gx-sync-wait.txt` | GX sync calls wait for the whole GPU again. |
| `readback-transfer.txt` | Read render targets back with the transfer engine. |
| `readback-check.txt` | Read back with both paths and log whether they agree. |
| `gpu-canary-off.txt` | Switch the GPU guard off (and with it the stereoscopic 3D left eye: the guard sends it). |
| `gpu-canary-on.txt` | Run the first draw of each new kind alone again (the canary). Without it the guard keeps the stopped-job watchdog, the stop classes and the learned skips. |
| `one-draw-everywhere.txt` | Keeps the measurement stage with one draw per command list in `F_SP117` room 3 too (left out there: the PICA stopped twice in it). |

### Measurements, checks and logs

| File | Effect |
| --- | --- |
| `screen-walk.txt` | Times the extra pane-tree walk of retained screens in profiled pictures. |
| `paint-ab.txt` | `<name>`: the STATS button toggles that one improvement and logs a numbered record hash per picture. |
| `tev-probe.txt` | Diagnostic builds. Before the game's renderer starts, the console's colour combiners work out the cells of `sdmc:/3ds/forge.test/tev-probe.bin` and the log gives each colour (`DLTEV`): `Tools/3ds/tev_probe.py make` writes the cells and `read` compares the answer. |
| `pane-check.txt` | Diagnostic builds. For the whole run, also make what the 2D panes reuse and compare it: their places (`1`), the draws of the picture panes (`2`) or both (`3`). Slower. |
| `prompt-mode.txt` | Diagnostic builds. The button prompt and the parts of the message windows for the whole run: `0` as shipped (made once for each stage and put back as new at every use), `1` every one made anew, as the original does, `2` kept, and at every use a check that nobody wrote the files and the copies they are made from (`Native kept heap: part N, files and copies as made`, never `CHANGED`). |
| `native-missing-skip.txt` | Diagnostic builds only: a model without a usable native asset is left out and logged once, as in the game people play. Without the file such a build stops there, and so does every test route: a gap in the conversion must not go unnoticed. A model that finds no room in memory stops them with the file too. |
| `strict-draws.txt` | Make an unsupported draw fatal instead of left out and counted. |
| `camera-log.txt` | Log cutscene camera values (slow). |
| `tour-options.txt` | Settings of a test started with START+SELECT: `mode= scale= limit= full= exit= seed=`, `hold=` seconds of the TESTS FINISHED screen before the console powers off (default 900, `0` no screen and no power-off), `menu=0` leaves out the menu phase, `probe=0` the probe of the other cores at the end (`core_probe_*` lines of `tour.txt`: a busy thread on cores 1 to 3 against core 0, GSP request and cache flush times). |
| `dump-level.txt` | zstd level of the packed dump (default 1). |
| `cpu-events.txt` | Diagnostic builds: the ARM11's event counters beside the times (`runtime/profile.hpp`). |
| `map-refresh.txt` | Diagnostic builds: the lower screen's map is drawn again every N pictures (2 to 3000) although nothing it shows changed, and compared with the picture before (`Native lower map: ... again A different D`). With 16 and `ab=mapjob` every block draws the map twice, by core 3 (A) and by the game thread (B). |
| `report-every.txt` | Pictures between two of the native reports (`Native instance batches`, `Native PICA ...`, and `Native LOD` with its census), 30 to 3000. No file: 300 in the test build, no reports in a play build. |
| `gpu-trace.txt` | Lists one picture's draws in the log (`Native GPU trace N: sig= indices= uniforms= ... pixels=`): a picture in the middle of the test's still phase, or with `e` five frames before the end of the last phase. Two logs of the same zone show which draw differs between two modes. |
| `gpu-phases.txt` | Command lists split at every painter phase, so the GPU's time is known per phase. |
| `gpu-draw-times.txt` | One draw per command list in every picture, so each draw is timed (a measurement does this for its own pictures only). |

### The GX renderer of the betas

Read only by builds without `DUSK_PICA_GAME_DRAW`. Each improvement is on without its file.

| File | Effect |
| --- | --- |
| `link-pica.txt` | Enables stereo reuse when Link's direct compiler and PICA replay are enabled and this file is absent. An explicit file takes precedence. Use `0` to disable replay, `1` for mono only, `1 stereo` for both targets, or `v stereo` to compare without replaying. |
| `tev-changes.txt` | Material changes on consecutive draws with identical raster state. The default is off. Use `v` to check all six Citro3D stages against the full material and restore it on a mismatch. Reading the stages dirties them, so use `1` in a separate timing run. The log counts transitions, stage writes, checks and differences. |
| `leaf-index-verify.txt` | Diagnostic builds. Enable leaf indexing and compare every packed corner in triangle order on each submission. Count differences and use the original vertices on a mismatch. Keep the additional checks out of timing runs. |
| `leaf-index.txt` | Diagnostic builds. Index repeated 18-byte corners in individual dynamic foliage triangle batches. Check `Native foliage indexing`, `proc.leafIndex`, both eye captures, geometry high-water marks and the flower and grass GPU measurements around Ordon Village and the spring. |
| `rigid-single-on.txt` | Use the single-texture rigid shader route (A/B). |
| `hud-tape.txt` | Pictures per recording of the 2D pass: `1` draws it in every picture, `2` (default) to `8` run the recorded PICA commands again in between. In a recorded picture the retained screens replay what did not change. |
| `material-memo.txt` | J2D material memo: `0` off, `v` verify every replay. |
| `state-hash.txt` | Native state key: `0` rehash per state epoch, `v` verify the incremental hash. |
| `immediate-shortcuts.txt` | `0`: no unchanged-draw copies or key memo for immediate draws. |
| `native-lean-replay.txt` | `0`: plan every replayed shape the complete way. |
| `fallback-records.txt` | `0`: stand-in and relaxed-alpha draws are not recorded. |
| `palette-split.txt` | `0`: meshes with an overflowing matrix palette take the CPU vertex route. |
| `mt-single-attribute.txt` | `0`: position-only formats take the CPU vertex route. |
| `mt-normal-texgen-off.txt` | Texture coordinates from the normal on the CPU vertex route. |
| `mt-paired-texgen-off.txt` | Environment maps on skinned models (one texture matrix per bone) on the CPU vertex route. |
| `mt-third-coordinate-off.txt` | Materials whose texgens read three GX texture coordinates on the CPU vertex route (plan reject 61), instead of 36-byte GPU records. |
| `swapped-arrays-off.txt` | Indexed vertex arrays stored in the console's byte order (tables built into the game, such as the simple shadow's volume) refused by the multi-texture decoder (decode reject 5, CPU vertex route). |
| `fog-alpha-ramp-off.txt` | A fog curve other than the linear one on a material that leaves the vertex alpha unread is carried in that alpha (CPU vertex route, plan reject 20), instead of the ramp texture. |
| `alpha-union.txt` | `0` one pair of draws per triangle, `1` two mesh passes on the CPU route, `2` (default) two mesh passes on the GPU. |
| `tev-sum-rules.txt` | `0`: the first TEV planner only (three- and four-term sums take the stand-in). |
| `indirect-constant.txt` | Largest warp, in texels, drawn on the GPU vertex route (its mean as a constant offset, the rest per vertex, see `vertex-warp-off.txt`). No file: every warp. `0`: exact plans only, the rest on the CPU vertex route. `-1`: off. |
| `vertex-warp-off.txt` | A warp on the GPU route is its constant offset alone (the distortion no longer changes from vertex to vertex nor moves), instead of the map sampled at every vertex. |
| `warp-repeat-off.txt` | Every warped draw samples its warp map at every vertex in every picture, instead of copying the numbers kept from an earlier draw of the same mesh under the same warp. |
| `arena-shrink-off.txt` | A draw whose compact records are decoded into the frame's geometry arena keeps its whole reservation (60 bytes per vertex for records of 32 or 36). |
| `camera-divisor-off.txt` | A warped unit projected through the camera divides per vertex with a clamped divisor when vertices lie behind the camera plane (the image's border over those triangles), instead of dividing per pixel. |
| `screen-tape.txt` | Retained 2D screens: `0` every J2D screen is drawn in every picture, `1` (default) an unchanged screen replays the PICA commands of its last recording, `v` it is drawn as well and the two command runs are compared (`verified=`, `mismatches=` in the log). |
| `compiled-lists.txt` | Display-list templates: `0` the compiled-list cache, `v` every template replay is checked against the interpreter (`mismatches=` must stay 0). |
| `native-packets.txt` | Native packets, off by default. Letters: `0` off, `b` room models, `a` all models, `d` direct records, `c` captured records, `v` verify. Where the worker shares the game thread's core, packets stay on the original path unless `f` is given. |
| `pica-blocks.txt` | Kept PICA command words for unchanged recorded shapes, off by default: `0` off, `1` on, `v` verify (the normal path draws every shape and its words are compared with the block's). |
| `immediate-fog.txt` | Fogged immediate draws recorded, off by default: `1` on, `v` verify, `0` off. |
| `particle-runs.txt` | Particle emitter loop: `0` every emitter draws on its own, `1` emitters with nothing on screen set no GX state, `2` (default) emitters of one resource also share one batch where that cannot change the picture. `particle-size-cull.txt` (pixels, off by default) also leaves out emitters whose whole footprint is smaller. |
| `skin-matrix-runs-off.txt` | J3D loads the matrices of a skinned shape slot by slot instead of in contiguous runs. |

### Planned faults

These make something fail on purpose, to test what the game does then.

| File | Fault |
| --- | --- |
| `stall-test.txt` | Test builds: a thread stops for good ([Freeze guard](DIAGNOSTICS.md#freeze-guard)) |
| `gpu-canary-test.txt` | Emulator only: report the Nth new draw as a hang |
| `gpu-transfer-test.txt` | Emulator only: `frame=N` reports the next texture copy as a stopped transfer |
| `gpu-lost-list-test.txt` | Emulator only: `frame=N` drops the completion event of one list, which the probe must recover |
| `gx-worker-test.txt` | Emulator only: `fatal=N` raises a fatal error on the Nth shape the worker draws |

## `frames.csv`

One row per picture. Times are in milliseconds with two decimals (`_ms`) or in
microseconds (`_us`). Every build writes the columns up to `gpu_jobs`, a diagnostics build
with the native renderer also the others. A story step has a file of its own
(`case-NNN-frames.csv`), written while the next step runs.

| Column | Meaning |
| --- | --- |
| `frame`, `stage`, `room` | Picture number since the start, and the stage and room Link was in when it was sent |
| `zone`, `phase` | Case of the test (0: ordinary play) and the phase of that case |
| `flags` | 1 a diagnostic picture, left out of the summaries; 2 a capture took time on the drawing thread; 4 sent while the SD writer was busy with a capture; 8 full dump. The bits add up |
| `loop_ms` | The whole turn of the game thread, waits included, up to the moment the picture was sent |
| `exec_ms` | Of it, the game itself: painter, logic ticks and sound step |
| `paint_ms` | Of that, the painter (`cAPIGph_Painter`) |
| `update_ms`, `draw_ms` | Of that, the execute and the draw methods of the processes, over all the ticks of the picture |
| `pace_ms` | Wait for the display inside the game's own frame limiter; 0 when the presentation paces the picture, which `present_ms` shows |
| `gpu_begin_ms` | Wait, before the picture begins, for the PICA to end the one before |
| `gpu_end_ms` | Waits for the PICA while the picture is closed |
| `gpu_complete_ms`, `completes` | Waits for the PICA in the middle of a picture, and how many |
| `present_ms` | Wait for the retrace that shows the picture |
| `gpu_tail_ms` | From the close of the picture to the PICA's last job of it (`C3D_GetDrawingTime`) |
| `audio_mix_ms` | Work of the sound mixer's thread since the picture before, on its own core |
| `draws` | Draw calls sent to the PICA |
| `chunks` | Command lists sent before the picture was closed |
| `reclaims` | Times the command memory was full and the picture waited to use it again |
| `ticks` | Logic ticks (30 a second) run for this picture |
| `nominal_triangles` | Triangles of the meshes drawn, before the visibility boxes leave any out |
| `mesh_bytes`, `texture_bytes` | What the renderer's meshes and textures hold |
| `linear_free` | Free bytes of the linear heap |
| `queue_wait_us`, `queue_syncs` | Time the game thread waited for the drawing thread, and the calls that asked for it |
| `queue_takeover_us` | Time the game thread drew records in the drawing thread's place |
| `worker_records`, `game_records` | Records of the draw queue drawn by the drawing thread and by the game thread |
| `omitted_shapes` | Shapes the native draw refused and left out (`Native shape left out` names each once) |
| `pending_draws` | Draws left out because the reader thread is still reading their bank |
| `deferred_draws` | Draws left out for lack of memory until idle models are released |
| `wall_us`, `core0_us`, `core2_us`, `core3_us` | Time between two readings of the idle counters and how much of it each core worked; -1: the core has no counter or the reading is not valid |
| `sd_reads`, `sd_read_ms` | SD reads of all threads and their time |
| `creates` | Processes created |
| `route_tick` | Logic ticks since the phases of the room case began |
| `ab_block`, `ab_state`, `view` | Block of the A/B test, its side (0 A, 1 B) and the camera view measured; -1 outside |
| `prior_swap_vblanks`, `prior_swap_us` | Retraces and time between the display requests of the two pictures before this one; -1: not known |
| `prior_swap_pending` | 1 when the second of them was made while the request before it had not been shown yet |
| `banks_opened`, `bank_bytes` | Model banks made ready in this picture |
| `bank_prepare_us`, `bank_upload_us` | Time to make them ready once read, and the part of it that uploads meshes and textures |
| `audio_submitted`, `audio_completed`, `audio_underruns` | Sound blocks given to the DSP, played, and times it ran dry, since the start |
| `clock_limit_10us` | The largest time a `_ms` column can hold, in units of 10 us; a column at that value was longer |
| `gpu_idle_first_us` | Part of `gpu_idle_ms` before the picture's first job: the PICA had nothing yet |
| `gpu_idle_last_us` | Part of `gpu_idle_ms` before its closing jobs: what was left to draw and the display transfers came late |
| `first_draw_us`, `first_list_us` | From the picture's begin to its first draw, and to the first list given to the PICA before the close (0: none) |

## Lines of the A/B test

Printed when a block ends (`ab=NAME` in the case list; B is the side with the name's effect).
Every line starts with the case (from 1) and the block (from 0); the columns after those are
below. Counts are totals of the block and times are microseconds, unless "a picture" is said.

| `ab=` | Line | After case and block |
| --- | --- | --- |
| `folded` | `DLGLOW` | Passes of the glow in its folded form |
| `bloomwide` | `DLBLOOMWIDE` | Passes of the one-blur glow (none in A) |
| `focus`, `focusall` | `DLFOCUS` | Passes of the depth of field, their screen quads, passes left out because nothing is far enough to blur |
| `snapshotsize`, `snapshothalf` | `DLSNAPSHOT` | Copies of the frame taken smaller, at the disc's 304 x 224 or, as in every build, at half the screen (none in B), and those as large as the screen. Only a picture's first copy changes, which the refracting water and the heat haze read |
| `faintparticles` | `DLFAINT` | Particles drawn, and those left out because their own alpha fails their shape's alpha test |
| `widetexels` | `DLTEXELS` | Particles drawn, and quads from images of one byte a texel |
| `wholequads` | `DLCUT` | Particles drawn, quads ended where their image can no longer show, quads left out as clear |
| `cornerdivide` | `DLTILTED` | Draws of particles that show the frame copy on a surface turned from the eye (ripples), divided for each pixel; 0 in B, where only the corners are right |
| `particlequads`, `particleverify`, `glyphhalos` | `DLQUADS` | Quads built both ways, and those that differed |
| the same, `flatrecall`, `flatverify`, `hudkeep`, `hudkeepverify`, `parts` | `DLFXPARTS` | Pictures; then a picture: particle lists, particles, time in the lists, in the quads and in their flat draws, corners, 2D draws, 2D corners, time of the 2D draws, then particles by base shape type (0 to 10) and of child lists |
| `flatrecall`, `flatverify` | `DLRECALL` | 2D looks and images worked out both ways, and those that differed |
| `panewalk`, `paneverify` | `DLPANES` | 2D panes visited, placed again, drawn, compared with the walk that places them all, and those that differed (must be 0) |
| `hudkeep`, `hudkeepverify` | `DLHUDKEEP` | Picture panes of the HUD and the menus whose draw was sent again, those made, and of those made both ways the ones that differed (must be 0) |
| `normalrows` | `DLNORMALS` | Slots whose normals the vertex program makes from the positions, and slots that kept rows of their own |
| `eyeboxes` | `DLEYES` | Two eyes in the last picture (1), boxed draws, those left out whole, their indices and the indices kept, then the drawing thread's time and records for models, and its sleep |
| `guardparse` | `DLREAD` | Command words the GPU guard read; then the drawing thread's time and records for models, for flat draws and for billboards, and its sleep |
| `twopass` | `DLSOLID` | Depth draws of see-through bodies asked for, and those left to the colour draw |
| `expandboards` | `DLBOARDS` | Billboards built by the vertex unit and on the CPU; then time and records for billboards, flat draws and models, and the thread's sleep |
| `drawflush` | `DLFLUSH` | Cache flushes and their KiB; then as `DLBOARDS` |
| `loosetarget` | `DLKEEP` | Records drawn without setting the target again |
| `copyrecord` | `DLDRAFT` | Records written in place in the queue, copied into it, and refused |
| `perpiece` | `DLPIECES` | Sets drawn as one record, their pieces, pieces drawn alone |
| `sharedvalues` | `DLVALUES` | Materials whose values were kept, those without room, bytes of the fullest picture since the start |
| `clothcorners` | `DLCLOTH` | Cloth draws, corners lit, time in them, of it in their flat draws, waits for the queue inside them and their time |
| `parts` | `DLPARTS` | Pictures; then a picture: shapes, slots, shapes drawn directly, time in the shapes, the producer, its palette, the packing, the push and the direct draws; draws that reach the visibility boxes, those left empty, their indices, the empty ones' indices; time in the queue call, the preparation and the producer's steps: setup, lights, fog, tail, warp |
| `parts` | `DLWORK` | Pictures; then a picture: the drawing thread's time and records for models, foliage, flat draws, shadow casters, the frame copy, clouds, billboards, glow and lines, and its sleep |
| `parts` | `DLEMIT` | Pictures; then a picture: model draws, and the time of their parts: unpack, validate, visible, enter, check, uniforms, textures, combiner, draw |
| `parts` | `DLDRAW` | Pictures; then a picture: draws that had to flush Citro3D first, program changes (between two world programs, between two plain ones, from one kind to the other), and the time of flush, register groups, sending and issue |
| `parts` | `DLWHY` | Pictures; then a picture: why those draws flushed, in the order of `EmitParts::why`, and the issue's time: guard before, packet, guard after |
| `table` | `DLTABLEAB` | Slots offered to the joint table, filled by it, refused because it was full; its mode, pictures; then a picture: shapes, slots, and the time of shapes, producer, palette, packing, push |
| `weather`, `mistjob`, `mistverify`, `logic:snowdraw` | `DLWEATHERAB` | Candidate on, pictures; then a picture: quads, draws, quads left out, and the time of snow, rain, housi (floating light), dark mist, clouds, sky, the rest, and of their flat draws; last the block's quads through the candidate. With `logic:snowdraw` the last number counts the quads of A, the new way, whose quads left out are all the rest that the snow could have |
| the same | `DLMIST` | Candidate on; then a picture, for the dark mist: time of the first pass and of its flat draws, of the second and of its flat draws, runs of one colour, quads of each pass |
| `mistjob`, `mistverify` | `DLMISTJOB` | Mode, jobs given to core 3, draws that took its records, draws that had to work it out themselves, draws compared, records that differed, time waited for core 3 |
| `mapjob` | `DLMAPJOB` | Maps of the lower screen given to its painter on core 3 (none in B, the former way), drawn on the game thread, drawn again without a change and compared, and those that differed (must be 0). A map that does not change is not drawn: it needs `map-refresh.txt` |
| `weatherwork` | `DLSPORES` | After the two lines above: spores and clouds made the way every build makes them (none in B), ticks of the spores; then a picture: time of those ticks, of the spores' draw and of the clouds' |
| `particlework` | `DLPARTICLES` | Particles that JParticle's one loop calculated (none in B), ticks, time of a tick |
| `fbaccess`, `fbdepth`, `fbcolor` | `DLACCESS` | Times the four registers were written, draws, their indices; draws that leave the depth as it was and their indices, draws that need no colour from the picture and theirs. B turns off what they do not need |
| `vramimages` | `DLVIDEO` | Texture units read from VRAM (none in A), all units, the indices of each; then at the end of the block: images with a copy, their KiB, those refused for lack of room, free VRAM in KiB |
| `overlapsync` | `DLOVERLAP` | Changes of the game's memory that found the drawing core at work and let it go on (none in B, the former way), those that stopped it; instances bound on their way into the queue, shapes drawn on the game thread; takeovers and their microseconds |
| `shortring` | `DLRING` | Laps of the draw queue's ring that ended because the drawing core had caught up (none in B, the former way), the highest word of 262,144 a record reached, all laps, records, their KiB, times the ring was full (must not grow) |
| `drawwords` | `DLWORDS` | Draws that moved the one buffer of the draw before and wrote no new table for it (none in B, the former way), all draws of the direct path. Core 2 alone: the same words go to the PICA |
| `plainrecords` | `DLWRITTEN` | Records of shapes written straight into the draw queue (none in B, the former way through the parameters' producer), all records of shapes. The game's core alone: the same bytes go to the queue. While `wholeslots`, `table`, `joints` or a verifying mode of theirs is on, every record is made the former way, and `logic:drawvalues` acts only on those |
| `boundonce` | `DLBOUND` | Shapes that followed another of their model in a queued pass, whose binding was not looked for again (none in B, the former way), all shapes queued. The game's core alone |
| `particleparts` | `DLFXDRAWS` | GPU draws of the world's particles that share their record with the one before, for another environment colour (none in B, the former way: a record a colour, and emitters whose own colours differ drawn apart), records, all draws; time of JParticle's drawing in a picture |
| `vrammeshes`, `vramlists` | `DLVMESH` | Draws whose vertices the PICA read from a copy in VRAM, all indexed draws, the indices of each, the indices that were themselves read from there; then at the end of the block: the parts of meshes (vertices and lists apart) with a copy, their KiB, how often one found no gap in their place, free VRAM in KiB. A of `vrammeshes` makes the copies and reads none; A of `vramlists` reads the vertices alone (its fifth number is 0). B is what every build does |
| `unseen`, `unseenverify` | `DLUNSEEN` | Shapes queued with their matrices known; of them left out whole with one matrix a piece, with more, and recorded for their shadow alone; triangles and pieces left out; vertices the check posed, and those of them in view (must be 0). B of `unseen` records them all |
| `singlelights` | `DLQUAD` | Draws that took four lights at once (none in B) and their indices, lights left to be taken alone, meshes cut into ranges of matrices |
| `panewalk`, `paneverify` | `DLPANES` | Panes of the 2D screens visited, placed and drawn; places worked out again and those that differed (`paneverify`, must be 0). Then `DLFXPARTS` |
| `inplace` | `DLINPLACE` | Passes of the bloom and of the depth of field that read the picture itself (none in B, which copies it first) |
| `soft` | `DLTEXAB` | Softer level on, pictures; then indices a picture for each PICA texture format (0 to 13), without and with smaller levels; last the samplers changed |
| `trilinear`, `point` | `DLFILTER` | Texture units B changed, indices read between two levels, all the indices of units with levels |
| `beamlevels` | `DLBEAMS` | Texture units of light beams B read one level of (0 in A, where every build blends two), and the indices of all of them |
| `nobeams` | `DLBEAMS` | Draws of light beams B left out (none in A), and the indices of all of them: what the beams cost |
| `emptytest` | `DLBEAMS` | Draws of light beams B gave an alpha test above 0 (none in A), and the indices of all of them. Their pixels of alpha 0 add nothing and go before the blend: both sides show the same picture |
| `early` | `DLEARLY` | Draws made with the early depth test, and draws it could be used for |
| `logic:lines` | `DLLINES` | Line materials sent as their points, and the points (none in B, where the game thread makes the strips); the game thread's microseconds in the lines' updates and draws; the drawing thread's microseconds and records for lines, for flat draws, and its sleep. All of the whole block |
| `meshlevel` | `DLDETAIL` | Case only: distant draws, draws moved to the coarser patches, indices saved |
| `reuse` | `DLBINDS` | Program changes made, and those a kept program saved |
| `distance` | `DLDISTANCE` | Program changes, draws with the light-distance program, their indices |
| `caster` | `DLCASTER` | Draws with the shadow casters' own program, and their indices |
| `continuous` | `DLPASS` | Material packets drawn inside the pass of the packet before |
| `links` | `DLCHAIN` | Chain links that could begin a set of four, sets drawn as one record, links refused (no bank, two eyes), and sets with fewer than four |
| `rigid` | `DLSHORT` | Draws with the compact programs, of them with the world one, their indices |
| `fullrigid` | `DLLONG` | Draws with the original rigid programs, and their indices |
| `slowworld` | `DLFAST` | Draws with the fast rigid world program, and their indices |
| `singlelights` | `DLQUAD` | Draws with four lights at once, their indices, indices times the lights beyond the four, meshes cut for want of rows |
| `fogtable` | `DLRADIAL` | Draws with radial fog in closed form, and their indices |
| `eachlight` | `DLPLAIN` | Draws whose one or two lights without a cone go together, and their indices |
| `warprun` | `DLWARP` | Refractions whose coordinates were worked out for the whole draw in one run (none in B, vertex by vertex as before), their vertices, and those the run handed back |
| `refreshlock` | `DLREFRESH` | Pictures finished with the lock on (none in B: each shown at once, as before), those kept until the one before had been on show for two refreshes, pictures on show for 1, 2, 3, 4 or more refreshes, closes that waited for the picture before to come on show and their microseconds, swaps that had not taken effect a refresh after they were asked for |
| `joints` | `DLJOINTS` | Searches for a joint made before, and those that found it. `ab=logic:culljoints` prints the same name with calculations of unseen actors made in part, joints left out, and whole calculations made after all |
| `lightflags` | `DLPAIRED` | Draws whose light switches were set in pairs, and those with point lights |
| `rowbits` | `DLROWS` | Palettes, and those the common case cleaned |
| `falloff` | `DLFALL` | Indices times lights examined, and those with one distance factor for the draw |
| with `hotspot` in the list | `DLHOT` | Case, switch, block, intervals of 16,384 GPU cycles, then the PICA's own profiler: intervals that array reads, vertex shader, primitive setup, rasteriser, texture reads, lighting, combiners and framebuffer held up, and the first error of the reads. `DLHOTFAIL`: it did not start, with its two results |

`Pair`, `E43` and `Native Mirror draw probe` belong to the switches of
`runtime/room_pipeline.hpp` and of `drawprobe`, and name their fields.

## Lines of a diagnostics run

| Line | Meaning, in the order printed |
| --- | --- |
| `DLINPUT`, `DLCTRL`, `DLVIEW`, `DLPOSE`, `DLPROJ` | `compare-view.txt`: one of each every logic tick, from the tick number on, to lay a console run over one of the computer version. INPUT: the stick (x, y), the C stick (x, y) and the buttons played back, message window drawn, message number, Link's form. CTRL: control angle of the camera, angle and value of the stick, buttons held, buttons pressed, L, R. VIEW: stage, room, start point, layer, demo frame, time of day, Link's position and facing, and the six words of the game's random numbers. POSE: eye, centre, up, field of view, aspect, bank, near, far. PROJ: six terms of the projection |
| `DLOC05`, `DLOC11`, `DLSF`, `DLOT` | `compare-view.txt`, in F_SP108 rooms 5 and 11, D_SB06 and D_MN01B: number of a marked place in the enemies' code and the six words of the random numbers there, to compare with the computer version |
| `DLENV`, `DLROOM` | `environment-trace.txt` with `1`. ENV: tick, colour sets mixed (from, to), weather set, fog density, contrast, mist mode and count, camera under water, mix, fog near and far, colour ratio; then red, green and blue of the scenery's light, the actors' light, the fog and the sky. ROOM, for each room model: tick, room, part (-1: a shared packet), fog start and end, fog colour, ambient colour, shapes, shapes shown, and those shown as bits (first 32) |
| `DLUI` | The same switch: a part of a 2D screen that took 1 ms or more: screen, part, us, three numbers of that part |
| `DLSCENE` | In a story step, one picture in 60: picture, draws, triangles, models; then the seven models with the most triangles as `KEY=triangles/draws/point lights a triangle` (KEY: start of the bank's name), and the rest |
| `DLFXAREA` | One picture in 64 while owners are timed (`owner-spikes.txt`), or in as many as `fx-area.txt` says (0 none): picture, screens of area of all the world's particles; then each resource as `id=quads/left out as too faint/screens/texels a pixel` |
| `DLTWINS` | Particles drawn two in one where they cover a picture a dozen times over (`JPANative.h` Twin; A/B `particletwins`, `twinread`; `particle-twins.txt`): per A/B block, or `f picture` for the last 32 pictures: quads that read their image twice, particles left out; then of one picture (one in 32 is measured) the screens of area with none left out, and those sent. Only emitters that can cover a screen or more count |
| `DLPAINT`, `DLPACKET`, `DLLISTS` | A picture over the limit of `owner-spikes.txt`. PAINT: picture, then the painter's calls of 0.2 ms or more as `name=ms/calls`. PACKET: the packets that drew no model shape as `type=ms/calls` (the address of the type's table: the ELF names it). LISTS: picture, stage, room, the slowest call of the 2D list and of the scene lists with their us |
| `DLLCD` | A `timing_only` run saved the upper screen: case, file, last picture sent, and the picture and tick the saved one shows |
| `DLMENU` | `menus=` in a room case: case, number and letter of the menu, `open=1` when the game was stopped by one as its picture was taken (`case-NNN-menu1w.bmp`) |
| `DLCAPTURE` | `camera-buffer.txt`: mode, pictures kept in RAM, written to the SD, one still in RAM |
| `DLHINT`, `DLDEMAND` | A model bank read by the reader thread. HINT: asked for when the game made the model (`model-prefetch.txt`), then collected after so many pictures. DEMAND (`environment-trace.txt`): asked for by a draw, then collected: pictures waited, bytes |
| `DLPRIME` | `model-prime.txt`: banks loaded at the start: on, count, bytes, us; `hit`: a draw found its bank among them |
| `DLSTAGE`, `DLSTAGE_HIT`, `DLSTAGE_TOTAL` | Banks made ready behind the curtain (`native/entrance_models.hpp`). STAGE: picture, model, done, bytes held in reserve, us, error. HIT: picture and model of a reserve the room used. TOTAL, at the end: on, models announced, made ready, used, passed over, failed, reserves dropped unused |
| `DLNEAR`, `DLORDONPRELOAD` | The same for models of the room outside the first view, and for the fixed list of the opening in Ordon |
| `DLMODELS` | The grouped model file does not match its index: the loose files are read |
| `DLRETRY` | A draw waits for the reader after memory was released (`budget`) or its entry was used again (`recycled`): picture, reason, shape, model |
| `DLTRIMAT`, `DLTRIMBANK`, `DLTRIMPLAN`, `DLTRIMEND`, `DLTRIM`, `DLTRIMRESERVE` | `transition-trim.txt` (0 only looks, 1 releases idle models, 2 chooses whole banks). AT: picture, pictures since the curtain, free and total linear bytes, age released from, uses released. BANK: picture, model, bytes, pictures idle, uses. PLAN: picture, bytes needed, candidates, chosen, released, bytes expected. END: picture, free before, free after, expected. TRIM, at the end: mode, curtains, curtains short of memory, uses released. RESERVE: percent of the linear heap kept free |
| `DLFOG_CHANGE` | The first 12 times an actor's fog is not the one its shared material holds: picture, room, material, then start, end and colour of the material and of the actor |
| `DLJPACLIP`, `DLJPAREFUSED` | CLIP, the first 12 and every failure: resource, faces cut on the CPU, drawn, off screen, failed. REFUSED, once a resource: resource, child list, shape type, known type, colour formula, particles alive, functions, callback |
| `DLJAS`, `DLJAS_WAIT`, `DLJAS_CHECK` | Builds with `DUSK_JAS_HOLD_PROBE`: the sound lock held for 5 ms or more (caller, us); a wait for it (caller, the holder before, us); 2 ms or more spent before asking for it (us) |
| `DLRIDE` | A story step with the horse, at each change: tick, horse there, Link on it, moving, event running, ability seen, Link's action, speed |
| `DLGUARD` | `ab=guardparse`, as the guard stops reading every word: whether Citro3D's own state stands for what was read. Registers that differ, vertex constants that differ and the first one, same program, groups still waiting to be sent; then up to four registers as `number:read/Citro3D's` |
| `DLUNSEEN_TOTAL` | Every 300 pictures: pictures, then the columns of `DLUNSEEN` over them |
| `DLUNSEEN_SCENE` | A story step, with `DLSCENE`: picture, then the first six columns of `DLUNSEEN` for that picture |
| `DLBENCH` | At the start, nanoseconds of one operation (`runtime/primitive_bench.hpp` lists them) |
| `DLHEAP` | `heap-layout.txt`: layout (0 as shipped, 1 balanced) and bytes of the game's memory |
| `DLIDLECAL`, `DLIDLECORE` | `idle-calibration.txt`: its value and the cores counted, as bits. At the end, for each core: the core its counter ran on, and whether it stopped |

At the end of a run, also:

| Line | Meaning, in the order printed |
| --- | --- |
| `DLOVERLAP`, `DLOVERLAP_FROM` | `memcpy` calls whose destination lies inside their source (`runtime/memory_overlap.cpp`): their callers, and calls of callers beyond the 16 kept. FROM, for each caller: return address, calls, bytes and distance of the last one |
| `DLWAITNET` | Waits of idle threads that lasted a second, and those that a signal should have ended. The second must stay 0 |
| `DLCHECKPOINT` | `audio-checkpoint.txt`: its value, and checkpoints of the sound thread that needed no lock |
| `DLQUEUESTART` | Whether a part of the picture starts a stopped GPU queue, parts that found one stopped, starts made |
| `DLJPACHECK` | Particle shapes cut on the CPU, their faces, faces drawn, off screen, failed; then what was refused: material, image, draw, no camera, list, resource |
| `DLLAYOUTLOOKUP` | `layout-lookup.txt` mode, material blocks of 2D screens, lookups, lookups made before, reused, compared, different, not found |
| `DLLOWERMAP` | `lower-tiles.txt` mode, paints of the lower screen, those with nothing to paint and with a part, pixels painted; whole pages compared, a 0 (comparisons lost to a map that changed meanwhile, until the painter drew it itself), wrong, no memory to compare; us painting, screens sent, us sending |
| `DLMINIMAP`, `DLMAPDISPLAY` | Upper map: on, pictures with it fully clear, map images drawn, left out. Then the times it appeared again, was shown, and was shown with a new image |
| `DLINSTANCE` | `instance-index.txt` mode, searches for a model's entry, found at once, compared, wrong, entries not looked at |
| `DLPLAINRECORDS` | `plain-records.txt` mode (0 off, 1 as every build, 2 both ways: the producer's record travels), records of shapes, those written straight into the queue; those made both ways, and of them those that differed (must be 0) |
| `DLJOINTTABLE` | `joint-table.txt` mode, rows, most rows used, slots offered, filled, matrices copied, composed, slots left out (table full, values too large, other), compared, different, slots J3D had composed already, billboards |
| `DLFOG_TRIAL`, `DLLIGHT_TRIAL` | The fog and lights of each actor of scenery (on as in the player's build; `actor-fog.txt`, `actor-light.txt` `0` turn them off): on, actors followed, found again, different, applied, no room, not comparable. Lights: on, lights compared, lights changed, ambient light changed |
| `DLSCENE_PASS`, `DLLIGHT_PROGRAM` | `scene-pass.txt`, printed with the file alone (`0` closes a pass at every packet; without it one pass takes them all, as in the player's build): its value and the packets drawn inside an open pass. `light-program.txt`: its value, draws with the point-light program and with the light-distance one |
| `DLCHANNEL` | Black for a colour the vertices do not have (on as in the player's build; `vertex-default.txt` `0` turns it off): on, draws without a colour in their vertices, draws given black for it |
| `DLTILES` | `i4-tiles.txt` (`0` texel by texel, `1` whole blocks as in the player's build, `2` both and compared): its value, 512x512 I4 images packed, by the direct way, us in all, longest us |
| `Native PICA images packed, last N pictures: I, T texels, X ms, longest Y` | Images of the 2D layer, particles and effects turned into PICA textures at their first use, on the game thread: stored texels and time. With `i4-tiles.txt` `2` also the same images texel by texel, and `different`, which must be 0 |
| `Native lower map: raster WHY after N pictures, list T ms on core C, mode M floor F, S switches, P paths, Q points; drawn in T ms on core C, whole T ms after the list; again A different D` | The lower screen's map was drawn again. First the game thread's part, the list of its paths; then its painter's, which draws from that list at the lowest priority of core 3 and shows the new map when it is whole. Why: `new` another stage, floor or kind of map (`mode` 1 field, 2 dungeon); `view` moved or zoomed (`list kept`: the same paths in another view); `content` the rooms drawn, the colours of one of them or a door; `switch` one of the S switches its paths depend on; `aged` more switches than are watched (`full`), every 45 pictures; `again` `map-refresh.txt`. `(N left out)` after the paths: the list was full, which no map of the disc comes to. `different` must stay 0: an unchanged map gave another picture |
| `DLSPAN`, `DLMAPBASE` | `map-span.txt`: on, maps, triangles, spans, pixels tested without spans, ticks, longest. `map-base.txt` mode: maps begun, taken from the one kept, drawn again, not possible, too many triangles, compared, different, most triangles |
| `DLATTENTION`, `DLLAYERS` | `attention-gate.txt`, `zero-layers.txt`: mode, cases seen, cases the shortcut would answer, compared, wrong |
| `DLBLOOMSTACK` | `bloom-stack.txt`: on, pictures with a glow it can draw, drawn, left to the ordinary glow |
| `DLLIGHTSTORE`, `DLLIGHTSPAN` | `light-history.txt`. STORE: entries and bytes of each. SPAN, for each zone: zone, pictures, lit draws, collisions of the table; then indices times lights: all, of rigid draws, that can be compared, equal to the picture before, nearly equal, so for 30 pictures or more, of these with four lights or fewer |
| `DLQDRAFT` | `draw-draft.txt`: on, records ready, written in place, copied, refused, bytes of all, bytes not copied |
| `DLSTRIPS` | `ordered-strips.txt` mode; meshes looked at, chosen, no room, slower order, not valid, most bytes held; draws, draws with a strip, drawn with it; indices before, possible, sent |
| `DLNORMALQ` | `queued-normals.txt` mode; slots, sent without their normals, slots whose matrices do not allow it; slots and joints worked out by the drawing side, compared, different, of them on the drawing thread |
| `DLVISLIST` | `temporal-clip.txt` mode, bytes, calls, lists tried, built, used, of them kept from a picture before, compared, wrong, no room, failed; indices the boxes left, the same of the draws with a list, and what the lists left of those |
| `DLEDGES` | `edge-planes.txt` mode, draws, compared, wrong; with `2`: small boxes across an edge, planes to test for them all, planes left when the large box had answered the others |
| `DLBILLBOARD` | `billboard-axis.txt`: on, meshes whose normals allow one matrix, draws that used it |
| `DLSPLIT` | `split-bounds.txt`: on, meshes split, draws, indices before, sent |
| `DLUV48`, `DLUVCAST` | `zero-uv.txt`: on, meshes, meshes without texture coordinates, their vertices, bytes saved, draws, with a warp, as shadow casters. CAST: casters by the fast way, all of them |
| `DLMOVIE_TIME`, `DLMOVIE_DEVICE`, `DLMOVIE_QUEUE` | The title film. TIME, for the SD, the decoder and the colours: thread, pictures, mean and longest us, pictures over 33.3 ms. DEVICE: screen changes compared with the sound, without a sound block, not made yet, most pictures the sound was ahead, the image was ahead, deadlines moved. QUEUE: pictures and sound blocks ahead, pictures shown again, of them late, most pictures late, sound held back by the image, samples missing, first and last gap |

## Lines that start with `Native`

Most say in words what they count. Those that need more:

| Line | Meaning |
| --- | --- |
| `Native GPU time`, `Native GPU idle` | Every 300 pictures, a picture: time of the PICA's lists, copies and fills, idle time, time between two jobs, and the longest list. IDLE: the parts of the idle time before the picture's first job and before its closing jobs, and how often the last part of a picture was sent at once although two lists were ahead of it |
| `Native GPU completes`, `Native GPU complete callers` | Waits for the PICA in the middle of a picture: to use the command memory again, for the guard, and others; how often the wait looked every 100 us or every 1 ms. CALLERS: the others by the address that asked (`addr2line` on the ELF), the costliest first |
| `Native GPU guard` | The guard's own work: draws, command words read, of them in blocks, draw kinds worked out, in part, unchanged, draws made to run alone, waits added for that, kinds told apart only by their fragment state, kinds known to be safe, and journal writes to the SD / of them "idle" |
| `Native draw queue`, `Native draw queue sync site` | Totals since the start. SYNC SITE: the address that waited for the drawing thread, its calls, those that drew the rest themselves, and the time of each |
| `Native PICA direct commands`, `Native PICA words ...` | Draws that send their command words directly, those that had to flush Citro3D first, and those handed back to it. WORDS: words of each group (whole groups / groups with only what changed) |
| `Native PICA per picture` | Draws, draws of 9 to 16 matrices, rows of matrices that differ from the draw before, words of vertex constants, bytes of queued records |
| `Native 2D panes since the start` | Draws of picture panes sent again as they were, made, and with `pane-check.txt` made both ways and different; then places of panes compared and different. Both must be 0 |
| `Native prompt`, `Native message window` | The button prompt (`dMeterButtonKeep_c`) and the parts of the message windows (`d_msg_scrn_keep.cpp`): bytes kept of them and the size of their heap, once for each stage, then the time of the tick's work for every one that opens or closes, with the lock and the heaps of the 2D memory. `every one is made anew`: there was no room for it, or `prompt-mode.txt` asks for that |
| `Native kept heap` | With `prompt-mode.txt` = 2, at every use of something kept: whether its files and copies are as they were made. `CHANGED` must not appear. Part 0 to 4 of the windows: frame, text, text of the spirits, arrow, choice menu; the prompt is one part, 0 |
| `Native PICA shadows`, `Native PICA shadow time` | Model shadows: pictures, models that cast one, their parts kept from the scene, drawn, without room; triangles of the ground, round shadows; draws and images refused. TIME: on the game thread, and of the parts' drawing on the core named |
| `Native PICA warps` | Models whose texture moves with another image, and draws that lost that movement, by reason. `moved as a whole`: not lost, a shine made from the normal that takes the mean of the movement (I-PICA-64) |
| `Native PICA faces` | Draws of faces with blend shapes and the vertices written for them. `left at rest`: the face did not move, because its bank has no deform map or there was no room |
| `Native PICA texture patterns` | Draws of eyes, mouths and other parts whose image an animation (BTP) changes. `left at rest`: the animation asks for an image the bank does not have |
| `Native PICA bodies` | See-through bodies: draws that only write depth, and those left out because the shape's colour draw writes the same depth |
| `Native PICA registers below zero` | Combiner stages that added a live colour with a negative channel and kept its sign (`native/signed_sum.hpp`). `left at zero`: those that could not, and added 0 |
| `Native register outside a byte` | Once a material: an animated colour register is below 0 or over 255. Model, material, register, value; the channels used as a factor, which keep the low eight bits as on the GameCube; the channels added with their sign |
| `Native material values` | Materials whose own values were kept, a picture, because several models share their data (`J3DNativeValues.h`). `without room`: a model shows the values of another one. Printed only when one of them moved |
| `Native mesh order` | Meshes loaded and put in the order that suits the PICA's vertex store, and the vertices it would transform before and after |
| `Native asset reads` | Models read by the reader thread, draws left out meanwhile, failures; models kept in reserve, used from it, dropped |
| `Native assets: ... released` | Idle models released, and why: how many now and in all, rounds, draws put off for lack of memory, KB of meshes and textures before, models left |
| `Native frame-copy layer deferred` | Once a reason: a surface that shows the frame behind it was drawn without that layer |
| `Native shape left out` | Once a model and reason: the native draw refused a shape. The line of `J3DModel.cpp` that refused it, the shape, how many so far, the value that did it |
| `Native image bank read by the reader` | An image is left out until its chunk is read: chunk, KiB and ms read so far, uses that waited |
| `Native LOD fade`, `Native LOD groups by process` | Actors dissolving with distance, their models, shadows made round. GROUPS: material groups entered a picture by process (`f_pc_name.h` number) |
| `Native particle emitters`, `Native refraction particles` | Emitters drawn, together with others, left out with nothing on screen. Particles that bend the frame behind them: with a sway, as the original, left out |
| `Native PICA particles (total)` | Since the start: draws, particles, corners, and what was refused (`DLJPACHECK`) |
| `Native sun peek` | One in 30: how visible the sun is, its alpha, points of it seen of the centre and of all, points off screen, the five depths read |
| `Native logic NAME` | Every report period, a picture: the work of the game logic that `logic.txt`'s word NAME cuts. `verify checks/mismatches`: with NAME at 2, cases worked out both ways and those that differed (must be 0) |
| `Native logic collision` | A picture, calls / triangles tested in the ground's own data for lines, ground, wall circles sorted and not, roof and water, corners worked out again; then pairs of colliders (body against body, attack against target): offered, near enough by area, tested; joints calculated |
| `Native logic collision objects` | A picture, searches / collision objects registered at them, for lines, ground, walls (three passes a search), roof, water and the others (spheres, the floor under a shadow, captured polygons, the column of a kept correction); pairs that push each other, and pairs a first test left out |
| `Native logic hot`, `Native logic sections`, `Native logic profiles` | HOT, a picture: the ten costliest pieces of the logic that are timed by name, as `name#number ms (calls)`. The other two are the times of the word `pcensus` (see `logic.txt`): the fixed sections and the processes by profile number, for ticks with and without a picture |
| `Native logic state picture` | One in 30: picture, counter, the six words of the random numbers, Link's position, angle and speed. Two runs with the same input must print the same |
| `Native logic pace` | Pictures by the logic ticks they ran, pictures at the limit, ticks dropped, waits for the next tick and their time |
| `Native entry window`, `pic`, `game`, `bg`, `gpu` | The first pictures after a scene or room change (`runtime/entry_window.hpp`). PIC: the game thread's turn cut in parts that add up to `loop`. GAME: the same time by profile scope, each without the scopes inside it. BG: the other threads. GPU: waits, which are parts of PIC, and the queue's and the textures' counts |
| `Native entry owner` | For such a picture, or one over the limit of `owner-spikes.txt`: the three costliest processes of each kind (execute, draw, paint, submit) by profile number |
| `Native spike part` | With `owner-spikes.txt`: a step of a large piece of work that took 0.5 ms or more, when the whole took 5 ms or more |
| `Native means NAME` | With `owner-spikes.txt`, a line for every 300 runs of that piece of work (`METER2`: the HUD's logic; `HUDPAINT`: its drawing; `BUTTON`, `PROMPTPAINT`: those of the prompt; `MSG_OBJECT`: the text windows): the microseconds a run takes, then each step's, those under 1 us summed as `others`; `more:` goes on with the line above. The mean of all runs, where the line before shows slow ones only |
| `Native visible hitch` | In F_SP103 and F_SP104 (Ordon Village and its spring): a picture over 80 ms while no scene is changing |
| `Native disc reader`, `Native SD file reads` | Who read the disc image: address and thread, reads, KiB, reads that went on from the one before, SD calls, and reads by size. SD: calls, KiB and ms of the card itself |
| `Native disc unpacking` | Time of the sums and LZ4 of what the game read from `data.twilight`: on the game thread, on loaders of its core (above the game: 0.0 while the reader of core 2 does it), on core 2 |
| `Native data file` | At every start, how `data.twilight` lies on the card: microseconds of requests far apart, 2,000 in one run and 90,000 to 370,000 in many pieces. Three of a kind decide, the others stay 0. Then what became of its copy (I-LOAD-17) |
| `Native music queue` | Diagnostic builds, while streamed music plays: the most of its blocks that waited for the disc at once, behind the archives asked for before them. At the number after `of` (8 in stereo, 4.5 s of music) it stands still until they are there; the last number, 0 when all is well, counts that |
| `Native memory peaks`, `Native heap low` | The least free memory since the start: C heap never claimed, linear heap, VRAM, the console's region; and for each game heap its free bytes and largest block |
| `Native audio JAS lock waits` | Waits for the sound lock on the game thread and on the others, times a loader was lent a higher priority to let it go, sound channels whose table did not have to be read again |
| `Native audio underrun` | The DSP ran out of sound: which block, how long it took to make, the silence, and where the time went |
| `Native page probe` | At the start: time of one read when it walks over more and more memory pages, for the three kinds of memory |
