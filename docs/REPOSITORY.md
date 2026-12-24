# Repository map

```text
README.md                    the game: download, features, speed
CHANGELOG.md                 what changed in each version
CONTRIBUTING.md              how to propose a change
AI_DEVELOPMENT.md            how AI tools were used
LICENSE.md                   CC0 dedication
.github/                     checks of every push, issue templates
assets/                      logo, icon and banner of the project
docs/                        the guides
  decisions/                 decisions that shaped the port, with their reasons
  history/                   the test builds between the versions
  legal/                     licenses and notices of the components
Source/                      the source of the game
  src/, include/             the game: actors, menus, camera, scenes
  libs/                      JSystem and the other libraries of the original engine
  assets/GZ2E01/             headers with the numbers of the disc's resources
  extern/aurora/             the parts of Aurora the port uses
  platforms/3ds/             everything written for the 3DS
    CMakeLists.txt           the only entry point of the build
    compile/                 toolchain and lists of the source files
    native/                  the PICA200 renderer, its shaders and formats
    runtime/                 threads, disc, sound, input, saves, lower screen
    tests/                   programs that check them on a computer
    vendor/opendsp/          the open-source DSP firmware
Tools/
  3ds/                       build, conversion of the disc, tests, diagnostics
  converter/                 Forge 3DS Converter, the desktop app
```

`Build/` and `Diagnostics/` appear when you build and test. Git ignores them.

## Where to look

| To change | Go to |
| --- | --- |
| How something is drawn | `Source/platforms/3ds/native` ([guide](NATIVE_RENDERER.md)) |
| What is prepared before playing | `Tools/3ds/data_twilight.py`, `compile_native_assets.py`, `j3d_native_*.py` |
| Threads, loading, sound, saves | `Source/platforms/3ds/runtime` ([map](../Source/platforms/3ds/runtime/README.md)) |
| The lower screen | `runtime/companion_*.cpp` |
| 3D and gyroscope | `runtime/stereo*`, `runtime/gyro_aim*` |
| An enemy, an object, a menu | `Source/src/d/actor`, `Source/src/d` |
| The desktop converter | `Tools/converter` ([guide](../Tools/converter/README.md)) |

## What `Source/` contains

The files the 3DS build, its tests and its tools read, at the paths they have upstream, and
nothing else. The desktop port, its interface and its mods are not here; the
[pinned upstream revisions](UPSTREAM.md) have them.

Game files keep the branches of the desktop version (`TARGET_PC && !DUSK_TARGET_3DS`). The
3DS build never compiles them, and they may name modules this repository does not have. They
stay so that a fix from upstream can be compared and applied.

## Conventions

- Code for the 3DS goes in `Source/platforms/3ds`. A change inside the game goes behind
  `DUSK_TARGET_3DS`, or `DUSK_PICA_GAME_DRAW` when it belongs to the native renderer.
- Paths and names of the original stay as they are.
- A format or an interface is described next to the code that owns it (`native/*_FORMAT.md`,
  `native/*_CONTRACT.md`). Change both together.
- A comment says why, not what. A rule that a reader would not guess gets a number in
  [Invariants](INVARIANTS.md) and, when possible, a test.
- New source files are indented with four spaces. Original files keep their own style.
- No disc images, converted data, saves, dumps, build products or credentials.
  [`check_publication.py`](../Tools/3ds/check_publication.py) looks for them.
