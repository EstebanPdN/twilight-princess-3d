# Upstream sources

The port starts from these public sources, at these revisions, and changes them. The
repository keeps the files the 3DS build, its tests and its tools read
([map](REPOSITORY.md#what-source-contains)); a component marked "not kept" is only at its
own revision.

| Component | Upstream revision | Local path and scope |
| --- | --- | --- |
| [Dusklight](https://github.com/TwilitRealm/dusklight/tree/422d7bb1b6c8d973cccf8b3d0b226a57ac3cc8c7) | `v2.0.1`, `422d7bb1b6c8d973cccf8b3d0b226a57ac3cc8c7` | `Source/`; game, engine and SDK files the 3DS build uses, with the ARM/native/shared changes |
| [Aurora](https://github.com/encounter/aurora/tree/d0933b745abe0eb9815bedcea8047575da18698d) | `d0933b745abe0eb9815bedcea8047575da18698d` | `Source/extern/aurora/`; the parts the 3DS build uses, with the 3DS adaptations |
| [Borealis](https://github.com/encounter/borealis/tree/0bdba6c50a46409c4862474c72b4a3a631fbe0ec) | `0bdba6c50a46409c4862474c72b4a3a631fbe0ec` | Not kept: desktop UI dependency |
| [Dusklight cosmetics](https://github.com/TwilitRealm/dusklight-cosmetics/tree/fd93491089fa95441789244f2b2fd22a451ecbcc) | `fd93491089fa95441789244f2b2fd22a451ecbcc` | Not kept: desktop mod |
| [Dusklight randomizer](https://github.com/TwilitRealm/dusklight-randomizer/tree/d0ceae8f18bbef4a40287a72a2791a3c06c9aca5) | `d0ceae8f18bbef4a40287a72a2791a3c06c9aca5` | Not kept: desktop mod |
| [OpenDSP](https://github.com/Cellenseres/OpenDSP/tree/781c8a3bf22f3d661b304f309526fb19120caf80) | `781c8a3bf22f3d661b304f309526fb19120caf80` | `Source/platforms/3ds/vendor/opendsp/`; reviewed open firmware |
| [libctru queue](https://github.com/devkitPro/libctru/blob/v2.7.0/libctru/source/gpu/gxqueue.c) | `v2.7.0` | `Source/platforms/3ds/runtime/ctru_gxqueue.c`; provenance and zlib notice retained in source |

The dependencies are ordinary files, with their changes, so a clone has everything. When
one is updated, update its revision, its notice and its tests in the same change.

## Optional randomizer dependencies

The optional seed build uses separate, pinned source checkouts. These are not
part of the base game's dependencies above.

| External source | Use |
| --- | --- |
| [Dusklight Randomizer v1.0.6](https://github.com/TwilitRealm/dusklight-randomizer/tree/1f24e81303536db4b77f49d057a8ec1f11162000) | New 3DS and host generation, settings and version 3 seed codec; native progression, items, hooks, messages and stage data |
| [Dusklight v2.0.4](https://github.com/TwilitRealm/dusklight/tree/cc279a3f3098c91caedced0031e3462bdfa2373b) | Matching service records, flow definitions and on-disc formats; its [bundled randomizer](https://github.com/TwilitRealm/dusklight/tree/v2.0.4/mods) and [Aurora headers](https://github.com/encounter/aurora/tree/f5a0dd4a593ddb100f99e36492f67d0110923d50) are pinned by this revision |

[Build instructions](BUILDING.md#optional-dusklight-randomizer-build) describe the inputs.
Build-time exports stay inside the selected build directory. The New 3DS
companion writes settings and generated runs to the player's SD card.

## What the port adds

`Source/platforms/3ds/` and `Tools/3ds/` are written for this port. Changes inside the
game, JSystem, the SDK and Aurora stay in their original files, behind `DUSK_TARGET_3DS`.

The layout of the lower screen follows [Dusklight Dual-Screen](https://github.com/igawa6/dusklight)
by igawa6 (CC0).

## References

[Melee 3DS](https://github.com/2gifts/melee-3ds/tree/81cd9f05de43435c9cc71972c16862234c616749)
was read to learn how another large GameCube port is organised. None of its code (GPLv3) is
here.
