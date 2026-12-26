# Third-party notices and license scope

The root [LICENSE.md](../../LICENSE.md) preserves Dusklight's **CC0 1.0 Universal**
dedication. Original port contributions follow that scope. Dependencies and
artwork retain their own terms; no blanket license is assigned to Nintendo
content or to every third-party file in this tree.

| Component | Notice location / scope |
| --- | --- |
| Dusklight and reconstructed engine | The root [LICENSE.md](../../LICENSE.md) carries upstream's CC0 dedication unchanged; original upstream notices remain in source. |
| Dusklight Dual-Screen (igawa6) | [CC0-1.0](https://github.com/igawa6/dusklight); the lower-screen layout in [companion_view.cpp](../../Source/platforms/3ds/runtime/companion_view.cpp) adapts its Functional layout (v2.0.3-ds-3.0.3). |
| Aurora | [MIT license](../../Source/extern/aurora/LICENSE). Local native changes do not remove the upstream notice. |
| OpenDSP | [BSD-2-Clause](../../Source/platforms/3ds/vendor/opendsp/LICENSE), [minimp3 notice](../../Source/platforms/3ds/vendor/opendsp/NOTICE.minimp3), [minimp3 dedication](../../Source/platforms/3ds/vendor/opendsp/LICENSE.minimp3). |
| libctru queue adapter | zlib notice and original source attribution in [ctru_gxqueue.c](../../Source/platforms/3ds/runtime/ctru_gxqueue.c). |
| devkitARM, libctru and Citro3D | Installed build dependencies; retain their SDK notices when distributing compiled products. |
| Other engine libraries | Preserve notices under [Source/libs](../../Source/libs/) and dependency directories. |
| Project presentation artwork | [Artwork and presentation notes](../images/README.md); separate from the source-code dedication. |

## Optional randomizer

[Twilit Realm lists Dusklight Randomizer v1.0.5 as MIT](https://twilitrealm.dev/mods/dev.twilitrealm.randomizer/).
The [source repository's license notice remains unresolved](https://github.com/TwilitRealm/dusklight-randomizer/issues/100).
The separate checkout is a build input, not a CC0 contribution to this repository.
Both the seed generator and the game contain randomizer code and data even though this repository
does not vendor those inputs. Confirm the scope of permission and the correct
copyright and license notices before redistributing sources, binaries or seed data.
Keep the generator dependencies' notices as well, including fmt, yaml-cpp,
base64pp and battery-embed.
The New 3DS seed tool also builds [QR Code generator v1.8.0](https://github.com/nayuki/QR-Code-generator/tree/v1.8.0/c)
(MIT, Project Nayuki) and [quirc v1.2](https://github.com/dlbeer/quirc/blob/v1.2/LICENSE)
(ISC, Daniel Beer). Retain the copyright and permission notices from both projects.

## Embedded open-source firmware

`opendsp.cdc` is an unmodified open-source replacement component from OpenDSP,
not a dump of an owner's Nintendo console firmware. Its expected size is
202,196 bytes and SHA-256 is
`1d4f126106e1715eed63393f9787d4fa796412bc60292a23b31b4b6650ca1ab4`.
CMake verifies that hash before embedding it in the game startup target.
The firmware's redistribution notices must accompany derived distributions.

## Game content and affiliation

Nintendo owns *The Legend of Zelda*, *Twilight Princess* and associated game
content and trademarks. This is an independent fan project. It is not endorsed
by Nintendo or Twilit Realm. Upstream links identify the original projects and
do not imply their endorsement of this adaptation or its development method.

No disc image, extracted Nintendo runtime content, prepared game-data bundle,
save or application-memory capture is distributed here. Preparing compatible
input locally does not make it redistributable. Source-code licenses do not
grant rights to Nintendo's original assets.
