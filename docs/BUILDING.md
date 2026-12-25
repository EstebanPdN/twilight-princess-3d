# Building

Run every command from the root of the repository. Compiling needs no game data; playing
does ([Game data](GAME_DATA.md)).

## Prerequisites

| Tool | Purpose | Verification |
| --- | --- | --- |
| Python 3.12+ (3.14 for every test) | Build helper and source checks | `python3 --version` |
| CMake 3.25+ | Native build graph | `cmake --version` |
| devkitARM | ARM11 cross compiler | `"$DEVKITARM/bin/arm-none-eabi-g++" --version` |
| libctru | 3DS services and linker specs | `$DEVKITPRO/libctru/include/3ds.h` |
| Citro3D | PICA200 submission | `$DEVKITPRO/libctru/lib/libcitro3d.a` |
| picasso, smdhtool, 3dsxtool | Shader and homebrew packaging | `$DEVKITPRO/tools/bin/` |
| zstd (3DS portlibs) | Dumps and the pictures of the lower screen | `$DEVKITPRO/portlibs/3ds/include/zstd.h` |
| C++20 compiler | Tests on the computer | `c++ --version` |

The port is developed with devkitARM GCC 16.1.0, libctru 2.7.0 and Citro3D 1.7.1. Other
versions may work; say which ones you have when you report a build.

## Clean checkout

```sh
git clone https://github.com/EstebanPdN/twilight-princess-3d.git
cd twilight-princess-3d
python3 Tools/3ds/check_publication.py
python3 Tools/3ds/test_public_host.py
```

The other dependencies are in the repository: there are no submodules to fetch.

## The game

```sh
export DEVKITPRO=/opt/devkitpro
export DEVKITARM="$DEVKITPRO/devkitARM"
python3 Tools/3ds/build_public.py --profile game --jobs 4 \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=ON
```

Set `DEVKITPRO` to your own directory if it is another one. The helper turns on everything
the whole game needs.

`-DDUSK_PICA_GAME_DRAW=ON` selects the native renderer, the one of v1.0: the
game draws only through it and the GX translator is not compiled. It reads
`data.twilight` ([Game data](GAME_DATA.md)). The option defaults OFF, which
builds the GX renderer of the public betas, kept for comparisons. The release
also uses the counts of a profiled run (`DUSK_PGO=use`), which are not in the
repository: a build without them draws the same and is slower. To compile only
the renderer, use
[the native library instructions](NATIVE_RENDERER.md#build-and-test-it-alone).

Outputs are `Build/public-game/dusklight-native.elf`, `.3dsx`, `.smdh` and `.map`.
Copy the `.3dsx` to the SD card and start it from the Homebrew Launcher. The ELF and map
files are for debugging.

## Two build flavours

`DUSK_GAME_DIAGNOSTICS` selects what the lower screen shows:

| Option | Build | Lower screen |
| --- | --- | --- |
| `OFF` (default) | The public build (**v1.1** in this source) | Map, items and collection (`runtime/companion_view.cpp`), over the crest of the title (`runtime/beta_screen.cpp`). No automatic test. |
| `ON` | The test build | The developer console with the automatic test (START+SELECT) and its pages (`runtime/dev_console.cpp`). |

```sh
python3 Tools/3ds/build_public.py --profile game \
  --build-dir Build/test-game --cmake-option=-DDUSK_PICA_GAME_DRAW=ON \
  --cmake-option=-DDUSK_GAME_DIAGNOSTICS=ON
```

The release name comes from `runtime/release.hpp` and is written into every
dump; [Diagnostics](DIAGNOSTICS.md#two-build-flavours) describes both screens.

## The GX renderer of the betas

To compare a picture with the [renderer of the betas](GX_RENDERER.md), build it in a folder
of its own:

```sh
python3 Tools/3ds/build_public.py --profile game \
  --build-dir Build/compatibility-game \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=OFF
```

It reads the model levels of `zelda.lod` and is slower than v1.0.

## Without the game

```sh
python3 Tools/3ds/build_public.py --profile diagnostic --jobs 4
```

A small program in `Build/public-diagnostic/` that starts the console's services and draws
a test. It is quick to build and shows whether the toolchain works.

## With CMake directly

```sh
cmake -S Source/platforms/3ds -B Build/manual-game \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/Source/platforms/3ds/compile/devkitarm.cmake" \
  -DDEVKITPRO="$DEVKITPRO" -DDEVKITARM="$DEVKITARM" \
  -DDUSK_SCENE_STARTUP=ON -DDUSK_SCENE_ENVIRONMENT_STARTUP=ON \
  -DDUSK_GAMEPLAY_LINK_GATE=ON -DDUSK_GAME_STARTUP=ON \
  -DDUSK_PICA_GAME_DRAW=ON
cmake --build Build/manual-game --parallel 4
```

The helper takes `--build-dir PATH` for another folder and `--cmake-option=-DNAME=VALUE`, as
often as needed, for any option of [Configuration](CONFIGURATION.md). Use one folder for
each configuration.

## CIA

CMake makes a `.3dsx`. The CIA of a release is packed from the same ELF with `makerom` and
`bannertool`, which this repository does not include; releases are published by hand.

## Troubleshooting

| Symptom | Check |
| --- | --- |
| Compiler not found | Verify `DEVKITARM`, including its `bin/` directory. |
| picasso or smdhtool missing | Verify the devkitPro `tools/bin` installation. |
| `3dsx.specs` or libctru missing | Use the matching devkitARM and libctru SDK. |
| Missing Aurora headers | Clone the whole repository instead of a part of it. |
| Full link requires scene/environment | Use the game profile or all four direct CMake options. |
| The game says that a file is missing | Make `data.twilight` ([Game data](GAME_DATA.md)). |

In a report, include the first error of the compiler or linker and the options of the build.
