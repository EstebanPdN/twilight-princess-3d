# History of the test builds

Between two public versions the port went through many builds that were only tested,
never released. Comments in the source name them where a measurement or a decision
comes from one: "since Alpha 21" means "since that build". This page says what each
one was about.

The full notes and tables of the Alpha builds are in the repository's history, as
they were written: [changelog](https://github.com/EstebanPdN/twilight-princess-3d/blob/a6f8ab09/CHANGELOG.md)
and [measurements](https://github.com/EstebanPdN/twilight-princess-3d/blob/a6f8ab09/docs/STATUS.md).

## With the GX translator

| Build | Date (2026) | What it was about |
| --- | --- | --- |
| Alpha 0 to 4 | to 15 November | First sessions on a console. One logic step per picture until real speed arrived in Alpha 1; enums of the size the original expects ([decision 0002](../decisions/0002-int-sized-enums.md)); reading pictures back with the CPU ([decision 0003](../decisions/0003-cpu-readbacks-and-transfer-stops.md)); a source cleanup |
| Alpha 5, 6 | 15 to 16 November | A guard that finds the draw that stops the GPU; HUD and menus; the first test of 94 random places: 117.5 ms a picture |
| Alpha 7 | 16 November | First large round of speed work |
| Alpha 8, 9 | 17 November | A crash of Alpha 7, a second round, and the water that Alpha 8 had made worse |
| Alpha 10 | 17 November | Drawing on the second application core |
| Alpha 11 | 18 November | No stop when something is seen for the first time |
| Alpha 12 | 18 November | Zone transitions; cheaper textures and logic |
| Alpha 13 | 18 November | The slowest scenes reported from a console |
| Alpha 14 | 18 November | The sound mixer rewritten; the glow of the file menu |
| Alpha 15 | 18 November | Drawing overlaps the logic of the next picture; sound on core 3 |
| Alpha 16 | 19 November | Flicker, a crash on exit, GPU time |
| Alpha 17 | 19 November | Repeated models drawn together |
| Alpha 18 to 20 | 19 to 20 November | Automatic tours, the minimap, driving the story in tests |
| Alpha 21 | 20 November | Costs measured for each process and each draw |
| **Beta 01** | 25 November | Public |
| Alpha 22 | 21 November | Reading ahead on the SD card: about a twelfth of the requests |
| Alpha 23 | 21 November | What a draw costs the PICA; smaller texture levels |
| Alpha 24 | 21 November | Small things fade with distance; each improvement measured in every room |
| Alpha 25 | 22 November | Midna's eye; levels of detail in the whole game |
| Alpha 26 | 23 November | The game thread: fewer and cheaper packets |
| Alpha 27 | December | Reuse of materials, shadows and HUD work between pictures |
| **Beta 02** | 3 December | Public |
| Alpha 28 to 33 | December | Link drawn natively, ordered triangles, textures in video memory, the lower screen. Alpha 33 became Beta 03 |
| **Beta 03** | 13 December | Public |

## Towards v1.0

Builds with names from E1 on followed Beta 03, at first as "Beta 04".

| Builds | What they were about |
| --- | --- |
| E1 to E8 | Stereoscopic 3D, gyroscope aiming, music streams that were never closed, eyes that looked white on the console |
| E9 to E40 | The limits of the translator: fog, projected shadows, glow, grass and the title movie, tried one by one |
| from E41 | The [native renderer](../NATIVE_RENDERER.md) for the whole game, which became v1.0 |

"The Mac", in comments and tools, is the same game running on a computer. It is what
the pictures of the port were compared with.
