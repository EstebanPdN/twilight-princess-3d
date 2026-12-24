# Build configuration

The options are defined in [CMakeLists.txt](../Source/platforms/3ds/CMakeLists.txt). Use one
folder for each configuration.

## The helper

```sh
python3 Tools/3ds/build_public.py --profile diagnostic
python3 Tools/3ds/build_public.py --profile game --jobs 4
python3 Tools/3ds/build_public.py --profile game --configure-only
```

`DEVKITPRO` defaults to `/opt/devkitpro`; `DEVKITARM` defaults to its `devkitARM`
child. Arguments `--devkitpro` and `--devkitarm` override those environment
values. `--build-dir` is relative to the current directory when not absolute.
The default output is `Build/public-PROFILE`. Extra `--cmake-option=-D...` values
are passed last and override an individual profile setting.

## Important CMake options

| Option | Native CMake default | Meaning |
| --- | --- | --- |
| `DUSK_SCENE_TEXTURES` | ON | Render original material commands in the scene path. |
| `DUSK_SCENE_STARTUP` | OFF | Include the original scoped scene owners. |
| `DUSK_SCENE_ENVIRONMENT_STARTUP` | OFF | Link original scene/environment owners. |
| `DUSK_GAMEPLAY_LINK_GATE` | OFF | Require original player, camera, play-scene and process roots. |
| `DUSK_GAME_STARTUP` | OFF | Run original machine/process startup and the game loop. |
| `DUSK_GAME_DIAGNOSTICS` | OFF | With game startup: `OFF` builds the public version (lower screen with map, items and collection); `ON` builds the test build with the developer console and the automatic test ([Building](BUILDING.md#two-build-flavours)). |
| `DUSK_COMMAND_PROBE_STARTUP` | OFF | Start the synthetic command/GPU diagnostic. |
| `DUSK_SCENE_FOG_INSPECTION` | OFF | Inspection path with fog omitted; changes the rendered workload. |
| `DUSK_SCENE_MATERIAL_INSPECTION` | OFF | Inspection path omitting unsupported materials; not normal gameplay. |
| `DUSK_PROFILE_LINK_SELECTION` | empty | A bounded developer profile list; incompatible with full game startup. |
| `DUSK_DIAGNOSTIC_EXIT_FRAMES` | 0 | Optional diagnostic exit bound. |
| `DUSK_DUMP_BUILD_ID` | unsealed integration label | Fingerprint embedded in diagnostic metadata for game startup. |
| `ICON` | repository `assets/3ds/icon-48.png` | SMDH icon input. |

The `game` helper profile enables scene startup, environment startup, the complete
gameplay link gate and game startup. `diagnostic` explicitly disables those four
paths. Both profiles disable the CMake inspection paths unless overridden.

What can be changed without building again, for comparisons, are the
[SD switches](DIAGNOSTICS_REFERENCE.md#sd-switches).

## The renderer

`DUSK_PICA_GAME_DRAW=ON` builds the native renderer, the one of v1.0. It takes
effect only with `DUSK_GAME_STARTUP=ON`, links `dusk_pica_engine` and leaves the
GX translator out. A model without its native resources is left out of the
picture and named in the log.

It defaults OFF: the GX renderer of the public betas, kept for comparisons. The
public build helper does not set it. This option is a CMake build choice, not an
SD runtime switch.
[Native renderer](NATIVE_RENDERER.md) describes it.
