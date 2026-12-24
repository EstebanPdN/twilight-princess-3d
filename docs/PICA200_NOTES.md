# PICA200 and New 3DS notes

What is documented about the speed and the traps of the console, with its sources,
and what this port measured. Collected in December 2026 from 3dbrew, the citro3d,
libctru and Azahar sources, Copetti's hardware write-up and one port post-mortem.

**Labels.** **[F]** documented by a primary source. **[D]** one developer's report.
**[I]** an inference that nobody has tested here. **[M]** measured by this project on
a New 3DS.

The measurements used below: a drawn index costs about 0.155 µs of GPU time with
this port's vertex programs; the GX translator of the betas spent 58 µs of CPU time
per draw; a full screen of one texture costs 0.2 to 0.9 ms when it is magnified and
2 to 6 ms when it is shrunk without smaller levels.

---

## 1. Vertex processing cost

- **[F] Four vertex units, only if the geometry shader is off.** PICA200 has three vertex processors plus the Primitive Engine, which "acts as a fourth vertex processor" when its geometry function is disabled. https://www.3dbrew.org/wiki/Hardware
  - With `GPUREG_VSH_COM_MODE` = 0 and the geometry unit unused, vertex-shader uniforms, outmap mask, code and swizzle data are propagated to that unit. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_VSH_COM_MODE
  - Secondary confirmation: with the geometry stage active "only three processors can be utilised". https://www.copetti.org/writings/consoles/nintendo-3ds/
  - **[I]** A geometry-shader draw costs about a quarter of vertex throughput for that draw. Keep it off for bulk geometry.
- **[F] Shader length and attribute size both cost GPU time.** The hardware hotspot profiler (section 7) has separate counters. https://www.3dbrew.org/wiki/GPU/External_Registers#Hotspot_Profiling
  - "Vertex shader": "can be increased by inserting more operations into the vertex shader".
  - "Array reads": "depends on input primitives and the size of vertex attributes, irrespective of what ends up on screen".
  - **[I]** Shorter shaders and smaller vertices (byte/short components, fewer attributes) should cut the 0.155 µs per index. Nobody has published magnitudes.
- **[F] Fixed attributes.** An attribute constant for a draw can be supplied once through `GPUREG_FIXEDATTRIB_INDEX/DATA` instead of an array or a uniform. The value is always a float24 4-vector. https://www.3dbrew.org/wiki/GPU/Programming_Guide
  - **[I]** This removes that attribute from array reads. Benefit not measured anywhere.
- **[F] A post-transform vertex cache exists.** `GPUREG_POST_VERTEX_CACHE_NUM` sets the "number of entries in the post-vertex cache (usually 0x4 or 0x84)". `GPUREG_VTX_FUNC` clears it. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_POST_VERTEX_CACHE_NUM
  - citro3d clears it after every `C3D_DrawElements`. https://github.com/devkitPro/citro3d/blob/master/source/drawElements.c
  - Copetti gives a vertex cache of 384 bytes, "up to 32 96-bit vectors". https://www.copetti.org/writings/consoles/nintendo-3ds/
  - **[I]** The cache is tiny, so index order probably matters only for immediately repeated vertices (strip-like order). The meaning of bit 7 in 0x84 is not documented.
- **[F] 8-bit indices and strips are supported.** `GPUREG_INDEXBUFFER_CONFIG` bit 31 selects unsigned byte or short. Primitive modes are triangles, strip, fan and "geometry primitive". https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_INDEXBUFFER_CONFIG
  - Strips need `GPUREG_RESTART_PRIMITIVE` between runs. https://www.3dbrew.org/wiki/GPU/Programming_Guide
  - **[I]** If the cost really is per index, strips (about one index per triangle instead of three) are the most direct cut. No hardware measurement of strip vs list or 8-bit vs 16-bit was found.
- **[F] Uniform limits.** 96 float vec4, 8 bool and 4 int registers; at most 512 instructions and 128 operand descriptors. Most instructions accept a float uniform in only one source operand. https://www.3dbrew.org/wiki/GPU/Shader_Instruction_Set
- **[D] GPU-side transforms are not automatically a win.** The F-Zero X port moved position and rotation transforms to the GPU, but its post-mortem also lists a "GPU vertex-transform moonshot built and shelved". https://news.ycombinator.com/item?id=50238656 and https://hypnotize.works/gdx-3ds/postmortem

- **[M] Results (2026-12-20).**
  - Cost per executed instruction: removing 6 instructions from the rigid programs saved about 0.5 ms of GPU at about 100k rigid indices a picture, 0.8 to 1.6 ns per instruction per index. Four vertex units at 268 MHz give 0.93 ns, so the shader runs about once per index: little or no post-transform cache reuse.
  - Executed instructions (host emulator with an instruction counter, counts matching the assembled programs): the dominant world program (rigid, 4 point lights, radial fog) runs 193 instructions a vertex; the room mix about 180. Lighting is 56 %, the radial fog 19 %, compare/branch pairs 39 % of all executed instructions.
  - Exact rewrites (bit-identical in the float32 emulator): bool uniforms (`ifu`) instead of compare + branch, one gate over the rarely used texture-generation tail, a path for lights that are all distance lights, a loop over lights 3 to 6 and a few micro cuts take the mix from about 180 to about 125 (−31 %).
  - Neither Citro3D nor the direct packet sets `GPUREG_POST_VERTEX_CACHE_NUM`, and every draw clears the cache. Whether the cache can be made to work is untested.

## 2. Early depth test (`GPUREG_EARLYDEPTH_*`)

- **[F] Registers.** https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_EARLYDEPTH_FUNC
  - `EARLYDEPTH_FUNC` (0x61): only four functions, >=, >, <=, <.
  - `EARLYDEPTH_TEST1` (0x62) and `EARLYDEPTH_TEST2` (0x118): enable bits.
  - `EARLYDEPTH_CLEAR` (0x63): trigger that clears the early depth data.
  - `EARLYDEPTH_DATA` (0x6A): 24-bit clear value.
- **[F] citro3d exposes it.** `C3D_EarlyDepthTest(enable, func, ref)` writes TEST1, TEST2, FUNC and DATA; it is off by default. https://github.com/devkitPro/citro3d/blob/master/source/effect.c
  - citro3d writes `EARLYDEPTH_CLEAR` on every framebuffer change and frame split. https://github.com/devkitPro/citro3d/blob/master/source/base.c
- **[F] Emulators do not model it.** Azahar's register map has `// TODO: early depth`. https://github.com/azahar-emu/azahar/blob/master/src/video_core/pica/regs_rasterizer.h
  - It can only be evaluated on the console, and a wrong setup will look correct in Azahar.
- **Not confirmed:** how it works internally (resolution, storage), its limits, and any measured gain. No homebrew that enables it with published results was found.
- **[I] Safe trial recipe.** Opaque pass only, drawn front to back, one depth direction for the whole frame, clear value matching the depth clear, clear on every target change. Judge it by the "Rasterizer", "Texture reads" and "Framebuffer operations" counters.
- **[M] Result (2026-12-20).** Early depth with GEQUAL, clear value 0 (reversed depth), on opaque main-pass draws that write depth without an alpha test (95 to 250 draws a picture, game order, Citro3D clearing the early data at each list split and target change) saved nothing (−0.09 to +0.55 ms GPU in five rooms) and blanked two whole 8×8 blocks of a visible wall in one view. Rejected: the early buffer is not a conservative copy of the depth buffer in this setup.

## 3. Fill rate

- **[F] Texel density, combiner stages, lighting and covered area are separate GPU costs.** Profiler counters: https://www.3dbrew.org/wiki/GPU/External_Registers#Hotspot_Profiling
  - "Texture reads": "depends on the density and total amount of texels on screen".
  - "Color combiners": "depends on enabled TexEnv stages".
  - "Lighting calculations": "depends on enabled lighting settings".
  - "Framebuffer operations": "depends on area covered".
- **[F, secondary] The texture cache is very small.** Each texture unit has "256 Bytes of L1 cache" and all share "8 KB of L2 cache". https://www.copetti.org/writings/consoles/nintendo-3ds/
  - **[I]** This explains the 2-6 ms minified vs 0.2-0.9 ms magnified. Mipmaps are a GPU-time fix here, and 4 bpp ETC1 should fit the cache best. No ETC1 vs RGB565 vs RGBA8 measurement was found.
- **[F] Mipmaps.** `GPUREG_TEXUNIT_LOD_ENABLE` enables LOD for units 0-2; level = round(log2(texels per pixel)) + bias. Min/max LOD and mip filters are per unit. Texels are stored in Z-order. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_TEXUNIT_LOD_ENABLE
- **[F] Texture cache clear.** Bit 16 of the texture unit config clears the texture cache. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F] Depth "disabled" still writes.** Clearing the depth-test bit behaves as "Always"; depth writes stop only when the write bit is also off. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F] Framebuffer access can be switched per direction.** `GPUREG_COLORBUFFER_READ/WRITE` and `GPUREG_DEPTHBUFFER_READ/WRITE` enable each access. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_COLORBUFFER_READ
  - **[I]** Disabling colour read for unblended opaque draws, and depth read/write for draws that do not test, should cut framebuffer traffic. Not measured.
- **[F] Raster pixel mask.** `GPUREG_RASTER_PIXEL_MASK` restricts rasterisation to even-X pixels (mode 1) or even-X/odd-Y pixels (mode 2) of each 2x2 block. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_RASTER_PIXEL_MASK
  - Mode 2 is broken when LOD is enabled: fragments are dropped and reappear in later draws.
  - **[I]** Mode 1 is a possible half-fill path for expensive translucent layers. No homebrew using it was found.
- **[F] Display transfer cannot upscale.** "Output dimensions must not be bigger than input ones." Scaling is box downscale only (2x1 or 2x2), used for anti-aliasing. https://www.3dbrew.org/wiki/GPU/External_Registers#Transfer_Engine
  - **Refuted:** rendering low-res and enlarging with the transfer.
  - **[I]** A low-res target would have to be drawn back as a textured quad, about one magnified screen of fill by the numbers above.
- **[F] 32x32 block mode.** `GPUREG_FRAMEBUFFER_BLOCK32`: "It is unknown if there are any advantages to using the 32x32 format." https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_FRAMEBUFFER_BLOCK32
- **[F] Rendering targets must be in VRAM.** Textures and buffers may be in VRAM or FCRAM. Memory fill addresses must be VRAM. There are two fill units. https://zitrus-docs.pages.dev/docs/3ds/pica200 and https://www.3dbrew.org/wiki/GPU/External_Registers#Memory_Fill
- **[F] Transfer and fill speeds used by Azahar, "based on measurements taken from real hardware".** https://github.com/azahar-emu/azahar/blob/master/src/video_core/gpu.cpp

  | Path | Texture copy / transfer / fill | DMA |
  |---|---|---|
  | RAM to RAM | 450 MiB/s | 190 MiB/s |
  | RAM to VRAM | 3100 MiB/s | 310 MiB/s |
  | VRAM to RAM | 5400 MiB/s | 380 MiB/s |
  | VRAM to VRAM | 5400 MiB/s | 380 MiB/s |

  - **[I]** A 400x240 RGBA8 transfer from VRAM is about 0.07 ms, and a colour plus depth clear about 0.14 ms. `GX_DisplayTransfer` and `GX_MemoryFill` are not worth optimising. Transfers from linear RAM are about 12x slower (roughly 0.8 ms), so keep sources in VRAM.
- **Not confirmed:** relative cost of RGB565 vs RGBA8 colour buffers, 16-bit vs 24-bit depth, alpha test vs blending.

## 4. Command lists, submission, pacing

- **[F] Command encoding.** Each command is at least 8 bytes. One header can carry many parameters, either consecutive registers or repeated writes to one register, with a byte mask. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F] The GPU can jump between two command buffers by itself.** `GPUREG_CMDBUF_SIZE0/1`, `ADDR0/1` and `JUMP0/1` trigger execution of another buffer from inside a list. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_CMDBUF_JUMP0
  - **[I]** Prebuilt static sub-lists can be chained without a GSP round trip. It is a jump, not a call, so each sub-list must jump onward itself.
- **[D] One submission beats two.** Chaining both eyes into one submission took the F-Zero X port's Old 3DS 3D menu from 40.2 to 44.6 FPS. https://hypnotize.works/gdx-3ds/postmortem
  - TuxSH names the per-submission overheads: "IRQ dispatching costs as well as shardmem dispatching costs". https://news.ycombinator.com/item?id=50238656
- **[F] GX queue.** At most 15 entries; `TriggerCmdReqQueue` starts processing. https://www.3dbrew.org/wiki/GSP_Shared_Memory
  - libctru submits up to 3 queued commands in parallel. https://github.com/devkitPro/libctru/blob/master/libctru/source/gpu/gxqueue.c
- **[F] Stock citro3d serialises CPU list building and GPU.** `C3D_FrameBegin` waits for the previous frame's queue before resetting its single command buffer, and the queue only runs from `C3D_FrameEnd`. https://github.com/devkitPro/citro3d/blob/master/source/renderqueue.c
  - **[I]** With a command writer of one's own, two alternating buffers let the GPU process list N while the CPU writes N+1.
  - **[D]** The F-Zero X port ran a render thread on another core "one frame ahead" (median 59.6 FPS). https://hypnotize.works/gdx-3ds/postmortem
- **[F] citro3d flushes the whole linear heap every frame** unless `GX_CMDLIST_FLUSH` is passed. https://github.com/devkitPro/citro3d/blob/master/source/renderqueue.c
  - `GX_ProcessCommandList` flag bit 1 flushes just the list. https://github.com/devkitPro/libctru/blob/master/libctru/source/gpu/gx.c
  - **[I]** Flush only the list and the ranges that were rewritten.
- **[F] Interrupt path.** GSP queues interrupts in shared memory (PSC0, PSC1, VBlank top/bottom, PPF, P3D, DMA) and signals one event. https://www.3dbrew.org/wiki/GSP_Shared_Memory
  - libctru handles them on one thread at priority 0x1A on the process default core. https://github.com/devkitPro/libctru/blob/master/libctru/source/services/gspgpu.c
  - **[I]** A busy thread on core 0 at priority 0x1A or better delays P3D handling and the next submission. Keep such threads off core 0 or at a lower priority.
- **[D] Per-draw CPU cost.** "Bypassing Citro3D for raw PICA200 commands cut our per-draw CPU cost by 15x (11 µs to 0.7 µs)", using command data "prepared ahead of time" and triangles grouped by material. https://news.ycombinator.com/item?id=50238656
  - **[I]** 58 µs per draw at 804 MHz is about 29 ms for 500 draws on the game thread. Converting the materials beforehand and writing the registers directly is what the native renderer does.
- **[I] Register-write count is a CPU matter, not a GPU one.** Azahar assumes about 6 GPU cycles (22.4 ns) per command, explicitly "no real measurements". On that assumption 500 draws x 40 writes is about 0.45 ms, against about 23 ms for 150k indices. https://github.com/azahar-emu/azahar/blob/master/src/video_core/pica/pica_core.h
- **[F] Pacing.** citro3d's `C3D_FrameRate(fps)` counts vblanks and `C3D_FRAME_SYNCDRAW` waits for the counter to advance. https://github.com/devkitPro/citro3d/blob/master/source/renderqueue.c
  - **[I]** For steady 30 FPS, present on every second VBlank event rather than by timers.
  - **Not confirmed:** the 59.83 Hz figure and GSP interrupt latency in microseconds.

## 5. CPU side

- **[F] Clock and L2.** New 3DS has four MPCore cores with VFPv2, up to 804 MHz, and an optional 2 MB L2 (L2C-310). https://www.3dbrew.org/wiki/Hardware and https://www.3dbrew.org/wiki/Memory_layout
  - `PTMSYSM:ConfigureNew3DSCPU`: bit 0 = higher clock, bit 1 = L2. https://www.3dbrew.org/wiki/SVC
  - `osSetSpeedupEnable(true)` passes 3. https://github.com/devkitPro/libctru/blob/master/libctru/source/os.c
  - Exheader Flag1 bits `EnableL2Cache` and `cpuspeed_804MHz` do the same at launch. https://www.3dbrew.org/wiki/NCCH/Extended_Header
  - SoC modes are 256/268 MHz or 804 MHz only on retail units. https://www.3dbrew.org/wiki/PDN_Registers
- **[F] Core 1 (syscore).** `APT:SetApplicationCpuTimeLimit` takes 5-89 %, with the maximum set by the exheader. https://www.3dbrew.org/wiki/APT:SetApplicationCpuTimeLimit
  - "Setting a value higher than 30% does not seem to improve performance on Old 3DS, however it definitely does on New 3DS."
  - It cannot be set back to 0, and a high value can hurt service-heavy apps. https://www.3dbrew.org/wiki/Multi-threading
- **[F] Cores 2 and 3.** https://www.3dbrew.org/wiki/Multi-threading
  - Core 2 needs ARM11 kernel flag bit 13 (0x2000, "Process has access to CPU core 2") for non-BASE processes. https://www.3dbrew.org/wiki/NCCH/Extended_Header
  - Core 3 is refused for non-BASE processes with error 0xD9001BEA.
  - Copetti: the fourth core is "solely used for face-tracking" and the third is "predominantly idle". https://www.copetti.org/writings/consoles/nintendo-3ds/
- **[F] Scheduler.** Strict priority pre-emption with no time slices; equal-priority threads on one core never rotate unless one blocks. App priorities are 0x18-0x3F and the main thread is 0x30. https://www.3dbrew.org/wiki/Multi-threading
- **[F] Caches.** L1 is 16 KB instruction plus 16 KB data, 4-way; the New 3DS L2 is shared by the four cores. https://www.copetti.org/writings/consoles/nintendo-3ds/
- **[D] Instruction-cache misses.** On Old 3DS "the limit is instruction-cache misses, not instruction count"; the port sized its race loops "to the 16 KB instruction cache". https://hypnotize.works/gdx-3ds/postmortem
  - **[I]** The New 3DS L2 softens this, but a compact per-draw loop still helps. Section ordering and `-Os` on cold code are untested here.
- **[F] No NEON.** ARMv6 SIMD is integer-only; floating point is scalar VFPv2. https://www.copetti.org/writings/consoles/nintendo-3ds/
  - devkitPro baseline flags: `-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft`, `-O2`. https://github.com/devkitPro/3ds-examples/blob/master/graphics/gpu/simple_tri/Makefile
- **[D] Audio lock.** Narrowing the audio lock saved 20 ms per frame in that port. https://hypnotize.works/gdx-3ds/postmortem
- **[F] Memory.** GX addresses must be in linear, QTM or VRAM memory. https://www.3dbrew.org/wiki/GSP_Shared_Memory
- **Not confirmed:** LTO/PGO gains on ARM11, VFP RunFast/flush-to-zero effects, memcpy behaviour to linear memory, any write-combining mapping, SD streaming advice.

## 6. Draw-call reduction

- **[D] Material batching offline.** "We walk that list the first time and group triangles that share the same material"; track meshes are precomputed at race start; per-frame display-list scanning was "replaced by memoized results". https://news.ycombinator.com/item?id=50238656 and https://hypnotize.works/gdx-3ds/postmortem
- **[D] "A retained renderer wins in the emulator only."** Batching results must be judged on hardware. https://hypnotize.works/gdx-3ds/postmortem
- **[F] Matrix palette capacity.** 96 vec4 uniforms hold up to 32 3x4 matrices minus other constants. https://www.3dbrew.org/wiki/GPU/Shader_Instruction_Set
  - One engine caps at 16 GPU bones on 3DS. https://polyphase-labs.github.io/Polyphase-Engine/Development/Platforms/3DS/Overview/
  - **[I]** Merging several rigid objects into one draw with a per-vertex matrix index trades draws for shader instructions. It saves CPU (58 µs per draw) but not GPU index time.
- **[I] Priority.** Index count dominates the GPU time, so LOD and culling come before draw merging on the GPU side. Draw merging pays on the CPU side.
- **Not confirmed:** culling, portal or occlusion schemes of specific 3DS ports; the searches returned no write-ups.

## 7. Measurement

- **[F] Hardware hotspot profiler.** https://www.3dbrew.org/wiki/GPU/External_Registers#Hotspot_Profiling
  - Registers: 0x1EF00064 bit 0 = enable; 0x1EF00068 = interval count (low 16 bits) and interval length minus 1 in GPU cycles (high 16 bits); 0x1EF0006C = result FIFO, read four times.
  - Each interval increments one of eight counters: array reads, vertex shader, primitive setup/culling, rasteriser, texture reads, lighting, colour combiners, framebuffer operations.
  - The GPU clock is 268 MHz. Interval lengths below 3 always hit the first counter. The stage assignments are 3dbrew's "educated guesses".
  - **[I]** This splits "GPU-bound" rooms into vertex-bound and fill-bound without A/B builds. Addresses are relative to 0x1EB00000 for `GSPGPU:WriteHWRegs`/`ReadHWRegs`.
- **[F] GPU busy bits.** 0x1EF00034: bit 26 = PSC0, bit 27 = PSC1, bit 30 = PPF, bit 31 = P3D. https://www.3dbrew.org/wiki/GPU/External_Registers
- **[F] What the citro3d timers measure.** https://github.com/devkitPro/citro3d/blob/master/source/renderqueue.c and https://github.com/devkitPro/citro3d/blob/master/source/base.c
  - `C3D_GetProcessingTime`: wall time from `C3D_FrameBegin` to the list split in `C3D_FrameEnd`, in ms. It includes everything the app does in between.
  - `C3D_GetDrawingTime`: wall time from queue start in `C3D_FrameEnd` until the whole GX queue finishes, in ms. It includes display transfers and interrupt-thread latency, not just P3D.
  - `C3D_GetCmdBufUsage`: fraction of the command buffer used at the last split.
- **[F] Tick source.** `svcGetSystemTick` counts at 268 MHz even in 804 MHz mode. https://www.3dbrew.org/wiki/Hardware
  - libctru converts with `SYSCLOCK_ARM11` = 268,111,856 Hz. https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/os.h
- **[F] Emulator GPU time is a heuristic.** Azahar delays P3D by 22.4 ns per command plus 400 ns per triangle, with 35 % assumed culled at 20 % cost. Its comment says it lacks the information "to achieve a proper timing estimate". https://github.com/azahar-emu/azahar/blob/master/src/video_core/pica/pica_core.h
  - Fill, texture format, shader length and early depth have no effect on emulator timing.
  - Its calibration point: Mario Kart 7 handles "around 20k triangles per frame", halved to 400 ns per triangle. 0.155 µs per index (0.465 µs per triangle) is the same order.

## 8. Pitfalls that hang or corrupt

- **[F]** Every configured shader output component must be written exactly once, or the PICA freezes. https://www.3dbrew.org/wiki/GPU/Pitfalls
- **[F]** Two consecutive MOVA instructions freeze the PICA; separate them with a NOP. https://www.3dbrew.org/wiki/GPU/Pitfalls
- **[F]** BREAK on an empty LOOP stack hangs the GPU. Stacks are 4-deep CALL, 8-deep IF, 4-deep LOOP; overflow discards the oldest entry; four CALL pops in a row lose one update. https://www.3dbrew.org/wiki/GPU/Shader_Instruction_Set
- **[F]** The vertex stride must equal the real vertex size or the PICA freezes or draws nothing; pad with padding attributes. Attributes are read aligned to their component size and padding to 4 bytes. https://www.3dbrew.org/wiki/GPU/Pitfalls
- **[F]** List size must be 0x10-aligned and end with `GPUREG_FINALIZE`; a list without it hangs the GPU. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F]** NaN or invalid parameters can hang the GPU and then GSP. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F]** Writing 0 to register 0x011F hangs the GPU. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F]** `GPUREG_START_DRAW_FUNC0` must be 0 only around the draw trigger and 1 otherwise, or shader configuration writes are not applied. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_START_DRAW_FUNC0
- **[F]** While `GPUREG_GEOSTAGE_CONFIG2` bit 0 is set, writes outside 0x200-0x254 and 0x280-0x2DF may be processed incorrectly. https://www.3dbrew.org/wiki/GPU/Internal_Registers
- **[F]** A 4-bit texture (L4) in VRAM bound to TEXUNIT1 can destabilise the PICA and corrupt output until reboot. Reported once and hard to reproduce. https://www.3dbrew.org/wiki/GPU/Pitfalls
- **[F]** Toggling fog mid-frame can corrupt alpha test and blend and may freeze. The workaround is `GPUREG_FRAMEBUFFER_FLUSH` before `GPUREG_TEXENV_UPDATE_BUFFER`. https://www.3dbrew.org/wiki/GPU/Pitfalls
- **[F]** `GPUREG_FRAMEBUFFER_INVALIDATE` does not flush; always write FLUSH first when changing or reusing a target. https://www.3dbrew.org/wiki/GPU/Internal_Registers#GPUREG_FRAMEBUFFER_INVALIDATE
- **[F]** GSP bugs: a DMA request with cache flush can deadlock on failure; invalid fill or transfer parameters leave busy flags set and block later commands of that kind. https://www.3dbrew.org/wiki/GSP_Shared_Memory
- **[D]** A hang occurs when one shader program has a geometry part and the next does not; the gist gives no cause or workaround. https://gist.github.com/TheGag96/0b844e7fc7109df54a399beb3182f76f
- **[D]** The TexEnv "previous buffer" update is delayed by one stage. https://gist.github.com/profi200/e31df7d31b8c2cdccc0608aaa71681fc
- **[M]** After the first TexEnv stage a colour sum of three operands reads only two of them from outside the combiners (vertex colour, textures 0 to 2). A third is replaced by the previous stage's colour. Measured on the New 3DS with 9,728 squares of known inputs (`Tools/3ds/tev_probe.py`, 2026-12-22): 1,613 of the 1,620 that ask for three differ (the seven others by chance alike), none of the rest. Give such a sum the first stage. Not in 3dbrew, libctru or Citra/Azahar.

## Not confirmed

- How the early depth test works internally, its limits, and any measured benefit.
- Hardware numbers for strips vs lists, 8-bit vs 16-bit indices, index-order sensitivity, and the meaning of 0x84 in `POST_VERTEX_CACHE_NUM`.
- Relative fill cost of ETC1/ETC1A4 vs RGB565 vs RGBA8, RGB565 vs RGBA8 colour buffers, 16-bit vs 24-bit depth, alpha test vs blending, and any advantage of 32x32 block mode.
- Real GPU cost per register write; the 22.4 ns figure is Azahar's stated guess.
- GSP interrupt latency in microseconds, the exact refresh rate, and whether `GPUREG_CMDBUF_JUMP` chains are safe through GSP in all cases.
- Whether an application can reach core 3 by any route, and how much QTM or system load sits on cores 2 and 3 in practice.
- LTO/PGO benefit on ARM11, VFP RunFast mode, memcpy to linear memory, write-combining.
- DMP papers and presentations; none retrieved. The Copetti cache sizes are secondary and not cross-checked against a DMP source.
