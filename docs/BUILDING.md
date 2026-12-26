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

## Optional Dusklight Randomizer build

Choose either **on-device generation** or **one fixed seed**. Both use the
official v1.0.5 randomizer and the ordinary game's `data.twilight`, not desktop
`.dusk` binaries. A normal build does not fetch or compile the randomizer.
Keep the dependency checkouts, seed data and outputs private.

Both options need Git, Python with PyYAML and the game prerequisites. The
generator build downloads hash-checked archives of yaml-cpp, base64pp and
battery-embed. Start with these separate checkouts:

```sh
mkdir -p Build
git clone https://github.com/TwilitRealm/dusklight-randomizer.git Build/rando
git -C Build/rando checkout --detach 275ed8740969f9f418d187f3a333f558cd399874
git clone --depth 1 --branch v2.0.2 https://github.com/TwilitRealm/dusklight.git Build/dusk
git -C Build/dusk submodule update --init --depth 1 extern/aurora
```

### Generate and play in one application

Use the `Build/device-game` command below with `-DDUSK_RANDO_INTEGRATED=ON`
instead of `-DDUSK_RANDO_ON_DEVICE=ON`. Only the game 3DSX is needed.
It opens the seed menu before allocating the game arena. Generate or select
a run, then press **START** to play or **B** to exit. Restart the game to
switch runs. This option trades 3 MiB of cutscene prefetch for the generator.

### Generate and select runs on New 3DS

Build once. The companion uses the console's memory for the world generator
while the game is closed. The first build also downloads a pinned fmt archive.

```sh
cmake -S Tools/3ds/rando/host -B Build/device -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/Source/platforms/3ds/compile/devkitarm.cmake" \
  -DRANDO_SRC="$PWD/Build/rando" -DDUSKLIGHT_DIR="$PWD/Build/dusk"
cmake --build Build/device --target seed_3dsx --parallel 4
python3 Tools/3ds/build_public.py --profile game --build-dir Build/device-game \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=ON --cmake-option=-DDUSK_ACTORS_FOR_SIZE=ON \
  --cmake-option="-DRANDO_SRC=$PWD/Build/rando" \
  --cmake-option="-DDUSKLIGHT_DIR=$PWD/Build/dusk" \
  --cmake-option=-DDUSK_RANDO_ON_DEVICE=ON
```

1. Install `Build/device/dusk_seed.3dsx` and
   `Build/device-game/dusklight-native.3dsx` as separate homebrew apps on the
   same SD card. Use a New 3DS with extended application memory.
2. Open **Dusklight Seeds**. Press **X** to type a seed or **Y** for a random name.
   **R** opens settings. Use **X** to switch between rules, starting inventory,
   excluded locations and mixed entrances. **L/R** pages through a list, the
   D-pad selects and changes values, **Y** resets a row and **B** saves.
3. Press **A** on the main screen to generate and select the run. Leave the SD
   card inserted until the three-word name appears. Percentages show completed
   phases, not time remaining; long searches can stay at one value. **L** selects a previous
   run. Editing settings alone never changes the selected run.
4. Press **START** to exit, then launch the randomizer game. To switch runs,
   close the game and return to Dusklight Seeds. No PC or recompilation is
   needed between runs.

Press **SELECT** in the seed menu for **Standard**, **Quick start**,
**Shops and dungeons**, or **Wide item pool**. Use **X** to save the current
rules, inventory, exclusions, mixed pools and spoiler preference as a named
profile. Choose a new name each time; profiles are not overwritten.
**A** applies the highlighted settings, keeping your seed name and existing
runs. **B** cancels. Custom profiles live under `randomizer/profiles/`.

To reuse just a starting loadout, set quantities in **R → X → Starting
inventory**, save with **B**, then **SELECT → X** to name the preset.
Highlight any saved preset and press **Y** to replace only starting items.
Rules, exclusions, mixed pools, spoiler logging and the seed stay unchanged.
**Y** on Standard clears custom starting items.

Open **L → Saved runs** and press **X** to inspect the highlighted run's
original settings without applying them. Page with **L/R**, return with **B**.
Runs are sorted by the SD timestamp on `run.bin`. Older runs without a
snapshot can still be played; their settings are not guessed.

The companion keeps `settings.yaml`, `preferences.yaml`, `seeds/<hash>/seed.dat`,
the selection `active.txt` and `<id>/run.bin` in `sdmc:/3ds/zeldatp/randomizer/`.
The game checks the selected run before mounting a card; if it is missing or
damaged, select another run or regenerate it. Do not delete a run folder to
clear a selection: it also holds the saves.

### Race mode

Before generating, press **D-pad Left**. Race generation forces the official
spoiler preference off (this changes the world), skips logs and seed.dat,
blocks sharing during setup and disables the chest preview and saved-settings
inspection for that run. The run's race flag persists even when the menu
toggle is off. Use the same mode on each console. Existing runs are unchanged.

This prevents accidental spoilers, not deliberate inspection or cheating.
The game needs placements in `run.bin`, the editable seed is still on SD,
and ordinary in-world hints still exist. Use a fresh SD profile for a race.

### Share the current seed and settings

Press **D-pad Right** in Dusklight Seeds. Scan the QR with another console
(**A**) or export with **X** to `sdmc:/3ds/zeldatp/randomizer/share.txt`.
Copy that file to another SD card and press **Y** to import it. **A** confirms
the new settings and **B** cancels. Generate the run to play it. The code shares
your current settings and name, not save files, placements or a selected older
run. It includes the spoiler preference because that affects generation.
A bare official v1.0.5 permalink in `share.txt` assumes spoiler logging is on.
Plandomizer files are not included.

### Build a fixed seed on a computer

This alternative requires a host C++23 compiler and fmt with its CMake package.

```sh
cmake -S Tools/3ds/rando/host -B Build/generator -DCMAKE_BUILD_TYPE=Release \
  -DRANDO_SRC="$PWD/Build/rando" -DDUSKLIGHT_DIR="$PWD/Build/dusk"
cmake --build Build/generator --target dusk_seed --parallel 4
Build/generator/dusk_seed Build/my-run TP3D105
```

The last line is the path to `seeds/<hash>/seed.dat`. Change `settings.yaml`
in `Build/my-run` and run the last command again to change the rules. You can
also use a trusted `seed.dat` from the same version of the desktop mod.
Keep the file in its original hash folder: the name determines trap disguises.
Use the actual path printed by the generator, including any spaces:

```sh
SEED="$PWD/Build/my-run/seeds/CastleTown Darbus Renado/seed.dat"
python3 Tools/3ds/build_public.py --profile game --build-dir Build/seed-game \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=ON --cmake-option=-DDUSK_ACTORS_FOR_SIZE=ON \
  --cmake-option="-DRANDO_SRC=$PWD/Build/rando" \
  --cmake-option="-DDUSKLIGHT_DIR=$PWD/Build/dusk" \
  --cmake-option="-DDUSK_RANDO_SEED=$SEED"
```

Use `Build/seed-game/dusklight-native.3dsx` for that seed. Its ID is printed
at configure time. This build ignores the companion's selection.

### Track a run

Tap **Track** (the seed name at the top of the lower screen) during play.
The overview shows the active quest's playtime, checked percentage, gear
milestones and defeated dungeon bosses. Time uses the save clock, not the
time spent generating the seed. Each quest log has its own progress.
Tap a category for all, remaining or collected checks or gear. Tap **Overview**
to return. Completion includes unshuffled flag-backed locations;
it does not reveal rewards. **Prev** and **Next** page through each list.
**Entrances** pairs each original destination with its replacement after
you arrive there. Room, spawn point and layer distinguish similar doors.
Discoveries last until you leave the quest. Reverse routes count separately.
**Hints** shows generated clues; **Spoilers** requires a second tap on the
warning before showing placements, the playthrough and shuffled routes.
Both require a new on-device run with spoiler logging enabled. Neither
viewer is available in a race.
**Reachable** filters uncollected checks using the shuffled area graph,
events, form, time and live inventory. It never assumes you collected an
item just because it is accessible. This is a logic estimate, not turn-by-turn
navigation: form, time, and other events
may have to change first. Older runs, fixed builds, No Logic and race runs
do not have this view's data.
Tap the header to close. The tracker reads the active quest's save flags,
including starting grants and checks set by the prologue skip.

### Saves and compatibility

In either mode all three files use the same run. The lower screen shows the
seed name. Saves and backups are separate under `sdmc:/3ds/zeldatp/randomizer/<id>/`,
then the normal region and Card A folders.
Do not import ordinary saves into this folder or share saves across seeds.
Keep a separate build directory for vanilla play.

In randomizer builds, closed treasure chests show a rotating preview of the
reward resolved when the chest loads, using the game's own item models.
Supplies use cool lighting and equipment uses warm lighting. Traps keep their
disguises. A missing preview model does not replace the actual reward.

The game uses the external generator, reward logic, flow and stage edits,
and gameplay callbacks. The desktop seed picker, mod browser, tracker and
replacement item artwork are not included. See [dependency notices](legal/THIRD_PARTY_NOTICES.md)
before distributing any build.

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
