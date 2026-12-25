# Status and measurements

What was measured, where, and with which result. Sections are newest first.
**Console** means a real New Nintendo 3DS; **emulator** means Azahar, whose times are
not those of a console.

## v1.1 — 2026-12-25

The renderer of v1.0 with one more picture between two steps of the logic. Release
flags as in v1.0. Eight seconds of walking and turning the camera in each place, in
5:3 with normal shadows, first with the 3D slider down and then at 65 %.

| Place (console) | Pictures a second, slider down | With 3D |
|---|---:|---:|
| Ordon Village | 55 | 29 |
| Link's house | 60 | 30 |
| Faron Woods | 60 | 30 |
| Hyrule Field, first place | 59 | 28 |
| Hyrule Field, second place | 52 | 30 |
| Outside Castle Town | 60 | 30 |
| Kakariko Village | 60 | 30 |
| Castle Town | 60 | 30 |
| Lake Hylia | 56 | 30 |
| Zora's Domain | 45 | 29 |
| Fishing Pond | 57 | 27 |
| Snowpeak | 60 | 30 |
| Forest Temple | 60 | 30 |
| Arbiter's Grounds | 59 | 30 |
| **Average of the 14** | **57.2** | **29.4** |

| Check | Result |
|---|---|
| Steps of the logic, all places and both modes (console) | 29.8 to 30.0 a second: the speed of the game does not change |
| What limits the slow places (console) | The GPU: 31 ms of 32.8 at the Fishing Pond with the slider down, 36 with 3D |
| Four quick warps between Lake Hylia and Zora's Domain, eight transformations (console) | no model missing when the curtain opens; the longest picture while transforming took 52 ms |
| The lift of the Goron Mines, arriving at the bottom and at the top (console) | works; it stopped the console in v1.0 |
| Kept draws against the full work, 27 rooms (emulator) | 4.7 million comparisons, no difference |

## v1.0 — 2026-12-23

Native PICA200 renderer (`DUSK_PICA_GAME_DRAW=ON`), built with
`DUSK_GAME_DIAGNOSTICS=OFF` and the counts of a profiled run. The figures come
from test builds of the same source on a New 3DS, the latest
measurement of each place since 2026-12-21. The game aims at 30 pictures a second.

| Check | Result |
|---|---|
| Rooms, a walk with a fight in each (console) | 303 of 303 at 30.0 or more; mean 30.5 |
| Scenes and situations of the story (console) | 282 of 282 at 30.2 or more; mean 31.0 |
| Three rooms with the 3D slider at the top (console) | 30.4 on average; every other figure of this table is with the slider down |
| Pictures over the limit while playing (console) | 0.008 % in the rooms, 0.060 % in the scenes |
| GPU, median of the rooms, and the heaviest (console) | 9.5 ms and 26.5 ms of 32.8 |
| Game's core, median of the rooms, and the heaviest (console) | 13.6 ms and 26.6 ms of 32.8 |
| Sound, 237 tests since the last change to it (console) | 11.9 hours, no gap |
| Entering a room (console) | 3.9 s on average, 5.3 s before the single data file |
| First start with the data file in place (console) | 10.1 s, 13.8 s before |
| A data file of an older version, and one cut short (console) | each said on screen in a sentence; the game ends by itself |
| Pictures against the version for computers | every room and scene; [known differences](KNOWN_DIFFERENCES.md) |

## The speed of the four versions (console)

All on a New Nintendo 3DS, with a limit of 30 pictures a second. An average of
30.5 is that limit as the console's clock counts it.

| Version | Rooms | Average per room | Slowest room | Rooms under 20 | Where the figures come from |
|---|---|---|---|---|---|
| Beta 01 | 277 | 23.4 | 12.5 | 71 | A sweep of all rooms on 2026-11-26, a build made days after the release |
| Beta 02 | 295 | 25.4 | 15.1 | 39 | A sweep of all rooms, 4.9 hours |
| Beta 03 | 80 | 28.0 | 17.9 | 1 | Final measurements of the release |
| v1.0 | 303 | 30.5 | 30.0 | 0 | The latest measurement of each room since 2026-12-21 |

84 rooms were measured in the four versions: 22.9, 24.5, 27.4 and 30.5. In the
slow situations of the Beta 01 sweep (25 FPS or less, one or more in 298 rooms)
the average was 21.

## Public Beta 02 — 2026-12-03

Pre-release `beta-02`, built with `DUSK_GAME_DIAGNOSTICS=OFF` and
`DUSK_PICA_GAME_DRAW=OFF`; title version 6, uncompressed CIA.

| Check | Result |
|---|---|
| All rooms (console), 295 rooms, 4.9 h | 25.4 FPS mean per room, 25.0 time-weighted, 26.0 median (cap 30) |
| Rooms by average (console) | 98 at 28+, 71 at 25-28, 92 at 20-25, 34 at 15-20, 0 under 15 |
| Rooms meeting the full target (console) | 75 of 305: above 25 FPS in every situation, no sustained drop under 20 |
| The same sweep days after Beta 01 (console) | 298 of 303 rooms had a situation at 25 FPS or less |
| Beta 02 CIA (emulator) | boots in New 3DS mode, title to gameplay, PUBLIC BETA 02 lower screen, C-Stick turns the camera the right way |

## What is not promised

- A place or a situation that no test reached may be slower, or show a fault. The
  [issues](https://github.com/EstebanPdN/twilight-princess-3d/issues) are the place
  to say so.
- An Old 3DS or 2DS does not have the memory or the cores the game needs.
- The measurements of the test builds before Beta 02 are in their
  [history](history/TEST_BUILDS.md).
