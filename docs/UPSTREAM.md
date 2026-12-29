# Upstream sources

The port starts from these public sources, at these revisions, and changes them. The
repository keeps the files the 3DS build, its tests and its tools read
([map](REPOSITORY.md#what-source-contains)); a component marked "not kept" is only at its
own revision.

| Component | Upstream revision | Local path and scope |
| --- | --- | --- |
| [Dusklight](https://github.com/TwilitRealm/dusklight/tree/422d7bb1b6c8d973cccf8b3d0b226a57ac3cc8c7) | `v2.0.1`, `422d7bb1b6c8d973cccf8b3d0b226a57ac3cc8c7` | `Source/`; game, engine and SDK files the 3DS build uses, with the ARM/native/shared changes |
| [Dusklight practice tools](https://github.com/TwilitRealm/dusklight/tree/b245c6bef8b4a370afb2453104a585dd41c97676) | `v2.0.2`, `b245c6bef8b4a370afb2453104a585dd41c97676` | Speedrun rules and clocks, Move Link, teleport, flycam and shortcuts adapted for the native game and controls |
| [Aurora](https://github.com/encounter/aurora/tree/d0933b745abe0eb9815bedcea8047575da18698d) | `d0933b745abe0eb9815bedcea8047575da18698d` | `Source/extern/aurora/`; the parts the 3DS build uses, with the 3DS adaptations |
| [Borealis](https://github.com/encounter/borealis/tree/0bdba6c50a46409c4862474c72b4a3a631fbe0ec) | `0bdba6c50a46409c4862474c72b4a3a631fbe0ec` | Not kept: desktop UI dependency |
| [Dusklight cosmetics](https://github.com/TwilitRealm/dusklight-cosmetics/tree/fd93491089fa95441789244f2b2fd22a451ecbcc) | `fd93491089fa95441789244f2b2fd22a451ecbcc` | Not kept: desktop mod |
| [Dusklight randomizer](https://github.com/TwilitRealm/dusklight-randomizer/tree/d0ceae8f18bbef4a40287a72a2791a3c06c9aca5) | `d0ceae8f18bbef4a40287a72a2791a3c06c9aca5` | Not kept: desktop mod |
| [OpenDSP](https://github.com/Cellenseres/OpenDSP/tree/781c8a3bf22f3d661b304f309526fb19120caf80) | `781c8a3bf22f3d661b304f309526fb19120caf80` | `Source/platforms/3ds/vendor/opendsp/`; reviewed open firmware |
| [libctru queue](https://github.com/devkitPro/libctru/blob/v2.7.0/libctru/source/gpu/gxqueue.c) | `v2.7.0` | `Source/platforms/3ds/runtime/ctru_gxqueue.c`; provenance and zlib notice retained in source |

The dependencies are ordinary files, with their changes, so a clone has everything. When
one is updated, update its revision, its notice and its tests in the same change.

## What the port adds

`Source/platforms/3ds/` and `Tools/3ds/` are written for this port. Changes inside the
game, JSystem, the SDK and Aurora stay in their original files, behind `DUSK_TARGET_3DS`.

The layout of the lower screen follows [Dusklight Dual-Screen](https://github.com/igawa6/dusklight)
by igawa6 (CC0).

The 50 local achievements follow [Dusklight v2.0.4](https://github.com/TwilitRealm/dusklight/blob/v2.0.4/src/dusk/achievements.cpp)
(CC0), with a native lower-screen view and storage separate from game saves.

## References

The native Save tools use the game data structures and menu controls in this
port. The [Dusklight save manager](https://github.com/TwilitRealm/dusklight/blob/b245c6bef8b4a370afb2453104a585dd41c97676/src/dusk/save_manager.cpp)
and [save editor](https://github.com/TwilitRealm/dusklight/blob/b245c6bef8b4a370afb2453104a585dd41c97676/src/dusk/imgui/ImGuiSaveEditor.cpp)
were the references for the file actions, fields and quest flags. The desktop UI
and its dependencies are not included.

[Melee 3DS](https://github.com/2gifts/melee-3ds/tree/81cd9f05de43435c9cc71972c16862234c616749)
was read to learn how another large GameCube port is organised. None of its code (GPLv3) is
here.
