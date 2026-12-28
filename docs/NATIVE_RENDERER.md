# The native PICA200 renderer

The GameCube draws with a programmable pipeline of its own, GX. The betas of this
port translated its commands while the game ran, which cost most of each picture.
Version 1.0 does that work once, on the computer that converts the disc: the
console receives meshes, images and materials that the PICA200 reads as they are.

`DUSK_PICA_GAME_DRAW=ON` builds the game with this renderer. The
[GX translator](GX_RENDERER.md) of the betas is not compiled into that build.

## From the disc to the screen

```mermaid
flowchart TB
    subgraph Computer
        BMD["Models and images of the disc"] --> Py["j3d_native_*.py: read and convert"]
        Py --> Banks["Banks of each model"]
        Banks --> Cook["cook_models.py: the bytes the console will use"]
        Looks["Combiner programs of menus, fonts and effects"] --> LB["Look bank"]
        Cook --> DT["data.twilight"]
        LB --> DT
    end
    subgraph Console
        DT --> Load["Model loader"]
        Game["The game's draw lists"] --> Rec["Draw records"]
        Load --> Rend["Renderer"]
        Rec --> Rend
        Rend --> CL["PICA200 command list"]
    end
```

1. **Conversion.** `Tools/3ds/data_twilight.py` reads the disc. Each model becomes
   meshes with a small matrix palette, images in PICA formats with their smaller
   levels, and materials written as PICA combiner stages. What the converter
   cannot express exactly it either reports or bakes, never guesses.
2. **Ready models.** `cook_models.py` runs the console's own loading code on the
   computer and keeps the result. On the console a model is read to its final
   place and used ([format](../Source/platforms/3ds/native/COOKED_MODEL_FORMAT.md)).
3. **Records.** The game walks its draw lists as always. Where the original wrote
   GX commands, `game_source.cpp` gathers the values of this moment: matrices,
   colours, lights, fog and texture movement. They go into a record of the draw
   queue ([contract](../Source/platforms/3ds/native/GAME_DRAW_CONTRACT.md)).
4. **Command lists.** The drawing thread on core 2 reads the records in order and
   writes the PICA's registers (`renderer.cpp`, `pica_direct.hpp`). It writes only
   the ones that changed since the last draw.

The original file of a model is recognised by its SHA-256. The game keeps deciding
what is drawn, in which order, and with which values.

## Materials and looks

GX has up to sixteen combiner stages with signed values; the PICA has six, which
clamp every result between 0 and 1. The converter rewrites each material as an
equal sum of PICA stages (`signed_sum.hpp` and `j3d_native_material.py`), and
splits into several passes one that does not fit.

Menus, fonts, particles and hand-written effects describe their combiners in code.
Such a program is a **look**. Its structure is the key into a bank of converted
programs, and its colours travel with the draw. The console never plans a
combiner ([format](../Source/platforms/3ds/native/LOOK_BANK_FORMAT.md)).

## Light and fog

Lighting is computed for each vertex, as on the GameCube, in the vertex programs
(`*.v.pica`). A draw takes up to six lights. Fog is a mix towards the fog colour in
one combiner stage, with the original's radial correction. The game changes both at
every tick, so they are parameters, never part of a converted model.

## Drawing less without showing less

- **Outside the view.** Rooms are divided into pieces with a box each, and a piece
  that no edge of the picture touches is not sent (`split_bounds.hpp`,
  `spatial_visibility.hpp`).
- **Fewer triangles for what is small.** Each mesh carries shorter triangle lists
  over the same vertices, with the size of a pixel from which each may stand for
  the whole ([format](../Source/platforms/3ds/native/LEVEL_MAP_FORMAT.md)). The size
  is taken from the draw's own matrices.
- **Video memory.** The PICA reads its own 6 MB much faster than main memory. What
  the framebuffers leave free holds copies of the images and meshes drawn most for
  each byte (`video_images.hpp`, `mesh_choice.hpp`).
- **Repeated models** share one record with a matrix for each copy.

## Stereoscopic 3D

With the slider up, the top screen is drawn once for each eye from the same
records. Only the projection differs: the horizontal shift of a point depends on
its depth (`runtime/stereo_math.hpp`). With the slider down, none of this runs.

The second picture of a tick (60 a second) is the same commands again with other
matrices, so it has both eyes too. It costs the GPU the whole pair once more:
`runtime/stereo_rate.hpp` asks for it only where the measured cost of the last
pictures leaves the time. With `stereo-detail.txt`, where not even one pair fits, it
lets small models take their shorter triangle lists earlier, up to an error of two
pixels.

The second picture does not wait for the game's logic. The drawing thread, once the
last draw is submitted, waits for the first one, shows it and starts the second
(`stereo::presentAhead`). Both read the same commands and data, which nobody gives
back before the next picture begins. If the game thread needs the GPU meanwhile, the
drawing thread gives up its wait and the picture's close does this work, as in v1.1.

## When something cannot be drawn

A model without usable data, or a draw with a value the renderer refuses, is left
out. It is counted, and named once in the log. There is no second renderer to fall
back to. Test builds can stop there instead.

[Known differences](KNOWN_DIFFERENCES.md) lists where the picture is meant to
differ, and [PICA200 notes](PICA200_NOTES.md) the hardware facts behind the design.
The decision itself is in [decision 0001](decisions/0001-native-renderer.md).

## Build and test it alone

The library needs the toolchain of [Building](BUILDING.md) and no game data.

```sh
export DEVKITPRO=/opt/devkitpro
export DEVKITARM="$DEVKITPRO/devkitARM"
python3 Tools/3ds/build_public.py --profile game --configure-only \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=ON
cmake --build Build/public-game --target dusk_pica_engine --parallel 4
python3 Tools/3ds/audit_native_engine.py \
  --build-dir Build/public-game --output Build/native-audit
python3 Tools/3ds/test_native_engine.py --output Build/native-host
```

`test_native_engine.py` compiles the renderer for the computer with a stand-in for
Citro3D, and needs `clang++` and libctru's headers. With `--negative-controls` it
also breaks the code on purpose and checks that the tests notice.

A linked game can be checked for leftovers of the translator. The command fails if
the program still holds one of its symbols:

```sh
python3 Tools/3ds/audit_pica_game.py \
  --elf Build/public-game/dusklight-native.elf --output Build/dependencies.json
```

These tests run on a computer. They show that the numbers and the rules are right,
not the speed or the last bit of a colour on a console.

## Where to read on

- [Map of the folder and its rules](../Source/platforms/3ds/native/README.md), with
  a link to every format
- [Invariants](INVARIANTS.md): what must stay true, and what breaks when it does not
- [Testing](TESTING.md)
