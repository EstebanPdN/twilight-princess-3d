# The New Nintendo 3DS platform

Everything written for the console. The rest of `Source/` is the original game and its
libraries. [Building](../../../docs/BUILDING.md) has the commands and
[Architecture](../../../docs/ARCHITECTURE.md) how the parts work together.

| Path | Contents |
| --- | --- |
| `CMakeLists.txt` | The only entry point of the build |
| `main.cpp` | Start of the program and its main loop |
| `compile/` | devkitARM toolchain and the lists of original source files |
| `native/` | The PICA200 renderer: models, materials, effects, shaders, bank formats ([guide](native/README.md)) |
| `runtime/` | Threads, disc, sound, input, saves, lower screen, diagnostics ([map](runtime/README.md)) |
| `gx_*_pica.cpp`, `*.v.pica` | The GX renderer of the betas ([guide](../../../docs/GX_RENDERER.md)) |
| `tests/` | Programs that check all this on a computer ([guide](tests/README.md)) |
| `vendor/opendsp/` | The open-source DSP firmware, with its notices and its hash |
