# Changelog

The versions of the game, newest first. Each one names its release on GitHub. The
builds in between, which the source mentions by names such as `Alpha 21`, are in
[the history of the test builds](docs/history/TEST_BUILDS.md).

## Unreleased

3D
- Less GPU time a picture with the slider up, with the same picture: the commonest world
  meshes use vertex programs without branches, video memory goes to the images that need it
  most, and the GPU no longer stands still between two pictures. On a New 3DS with the
  slider at the top, 25 of 29 outdoor places measured hold 30 FPS. Zora's Domain and one part
  of Hyrule Field still fall a little short.
- The 60 FPS option may also draw a second picture with the slider up, where the measured
  cost of a picture leaves the time. No place measured so far has left it.
- The second picture of a step is drawn while the game computes the next one, instead of
  after it. Nothing in the picture changes.

## v1.2

Install the [v1.2 CIA](https://github.com/EstebanPdN/twilight-princess-3d/releases/download/v1.2/Twilight-Princess-3D-v1.2.cia) over v1.0 or v1.1. Keep the same game data, saves and options.

- **Map.** The zoom buttons are larger. Zoom in to follow Link, then drag to explore. Five seconds after you let go, the map glides back to Link without changing the zoom.
- **Items.** Each save slot remembers the items on I and II, even if you leave a button empty. In human form, hold **ZL** and press **X** or **Y** to use them.
- **Lock-on Gyro.** This setting is off by default. Enable it in **Options → Controls** to move the view with the console while locked on with **L**.
- **Smoother movement.** Shadows move with the characters at up to 60 FPS in 2D. The 60 FPS setting now works on New 2DS XL too.
- **Picture.** Fixed black strips in water in 4:3 mode and dark silhouettes in some conversations. Adjusted the depth of water, stars, mist and dialogue in 3D. Grass now hides rupees, small stones and pots as you approach.
- **Sound.** Loud effects are less likely to crackle. Fixed playback of effects that start partway through a sound.
- **Startup.** If the console gives the game too little memory, you can retry or exit. The game also checks the data file before opening your save and can recover settings after an interrupted write.
- Choose letters with the D-pad or Circle Pad and move the cursor with L and R when entering a name.
- The HOME Menu and launcher show the title *Twilight Princess 3D*.
- Improved frame pacing when the frame rate changes and made the opening respect the selected frame limit.
- Improved the view of the monkey from the hawk grass in Ordon.

## v1.1

Uses the same `data.twilight` and the same save as v1.0: install it over the old version.

New
- Up to 60 FPS with the 3D slider down. The game draws a picture between two steps
  of its logic, with the models and the camera halfway; the speed of the game does
  not change. With the slider up it aims at 30.
- The picture fills the top screen, in 5:3, and shows more of the world on both
  sides. The hearts and the buttons moved towards the edges.
- An options page in the pause menu, in the five languages, with three tabs.
  Graphics: aspect ratio (5:3 or 4:3), frame rate (60 or 30), shadows (normal,
  simple or off) and the FPS counter. Sound: volume from 0 to 200 % and stereo or
  mono. Controls: gyroscope aiming and its sensitivity, speed and inversion of the
  C-Stick, and the type of lock-on. They are kept in `options.cfg`.
- Fishing with the Circle Pad: it raises the rod, casts it and pulls the fish in.
  The C-Stick still works.

3D
- Nothing comes far out of the screen any more: water while swimming, particles and
  whatever passes close to the camera stay near its surface.
- The logo of the title and its words are flat, with the scenery behind
  them.
- The banner of the HOME menu is 10 % smaller and a little lower, so that its top is
  not cut off.

Shadows
- Up to eight characters cast their shadow at once, five before, and those out of
  the picture no longer take the place of one that is in it.
- The shadow of Link has a finer outline, also beside Epona.

Fixed
- The lift between Death Mountain and the Goron Mines stopped the console on
  arriving.
- A gate of Hyrule Field was drawn in plain red.
- A frog that was being eaten went on moving by itself.
- The logo of the title appeared huge for one picture when a button was pressed
  during the opening.
- The Nintendo and Dolby logos at the start are no longer stretched.
- A piece of music could leave its track in use by two owners.

Speed
- The logic and the drawing skip work whose result does not change: repeated
  searches for objects, collision pairs that cannot meet, joints and materials that
  stand still, and pieces out of the picture. The results are the same as before.

## v1.0

The renderer was written again for the New 3DS's own GPU: the game no longer
translates the GameCube's drawing commands picture by picture. Its models,
materials and effects are converted beforehand on a computer. Every room and
every scene of the story was then played on a New 3DS and compared with the
version for computers, picture by picture.

Needs a new data file: `data.twilight`, made from your own disc image, takes the
place of `zelda.twilight` and `zelda.lod`.

The game is now called Twilight Princess 3D, with a new icon and a 3D banner, and
its folder on the SD card is `/3ds/zeldatp/` (before: `/3ds/DuskLight/`).

The save is now the same GCI file as in Dusklight on a computer or a phone, with
the same folders and name (`USA/Card A/01-GZ2E-gczelda2.gci`, `EUR/Card A/` for
PAL). Copy it from one to the other as it is. A save of a beta, in either
folder, is converted at the first start, and its old file stays as
`old_native-card0.bin`.

New
- Stereoscopic 3D on the top screen with the 3D slider, and gyroscope aiming in
  the first-person modes (`stereo-off.txt` and `gyro-off.txt` turn them off).
- The logo of the title screen reads "Twilight Princess 3D", laid out like the logo
  of the HD version: small words under ZELDA and a gold "3D" where that has "HD".
  The HOME banner, the lower screen while files are copied and the converter match it.
- The game starts at the Nintendo logo: no question about the video mode and no
  health warning before it.
- With the European disc the game is in the language of the console: English,
  German, French, Spanish or Italian, the five it has. The words of the lower
  screen follow. The disc of the USA has only English texts.
- The title movie plays from your own disc image.
- One data file with everything, about 1.28 GB. The archives and models that a
  room needs lie together in it, and each block is checked as it is read.
- A save that cannot be read is replaced by the one before it, and the lower
  screen says so.

Looks like the original
- Glow, blurred background, heat haze, light shafts, water, fur, eyes and
  blinking, projected shadows, the Twilight's particles and portals, and the
  golden barrier are drawn by effects made for the 3DS GPU.
- Cutscenes show characters and objects at the original distance.
- Up to eight lights on one model, as in the original.

Fixed
- No music in some scenes after another scene had played its own.
- After the Master Sword scene Link could turn into a wolf for good, without a
  way back. A save that is stuck there is put right when it is loaded.
- White or dark-rimmed eyes, a flickering face of Midna and missing characters
  in some scenes.
- The gyroscope aim no longer creeps while the console is held still, and does
  not lose a part of a turn three times a second.
- The shadow of a character on a rock or another uneven object is whole: no light
  lines along the edges of the object's faces and no face left without shadow.
- Up and down of the Circle Pad are inverted while aiming or looking around in
  first person. The gyroscope is not inverted.
- "save cmdState 1" no longer stands on the lower screen after saving.
- Stops when cutting grass, breaking pots and pumpkins, or meeting something
  for the first time.
- The Bridge of Eldin shows its map on the lower screen and runs like the other
  places; it was taken for the title.
- The boulders of Death Mountain cast their shadow before they fall.
- Black seaweed in the Lakebed Temple, a white stream in the ending, and far
  trees with a spike on their crowns.

On purpose
- The map, rupees and item icons are on the lower screen. Shadows have a low
  resolution and grass fades with distance, for speed. No motion blur.

## Public Beta 03 — 2026-12-13

Pre-release `beta-03` (`DuskLight-Public-Beta-03.cia`, title version 1000).
Still a beta: slow areas and graphical glitches remain.
Same `zelda.twilight`, `zelda.lod` and saves as Beta 02.

New
- Lower-screen interface: hearts, A/B, Midna, Tears of Light,
  and touch pages for items, map and collection.
- Based on [igawa6's Dusklight Dual-Screen](https://github.com/igawa6/dusklight)
  (3.0.3, CC0), redrawn for the 3DS lower screen.
- Dual-screen title: crest below, logo above.
- Top bar: release name and current room.

Faster (real New 3DS, the 80 rooms also measured for Beta 02)
- Average 25.3 → 28.0 FPS; median 25.8 → 28.8.
- Rooms at 30 FPS: 13 → 31. Under 20 FPS: 11 → 1.
- GPU time per picture: 27.5 → 21.8 ms.
- Native Link drawing, ordered index lists, world textures in VRAM,
  earlier culling, profile-guided build.
- CIA: 17.6 → 16.0 MB.

Fixed
- Item wheel freeze.
- Distant NPCs stay visible up to the far plane.
- Small gaps in room meshes.
- Lower screen stays steady through scene changes and pause.

Known
- Large overworld areas: 22-25 FPS. Palace of Twilight: about 18.
- Dumps: the DUMP bar is gone. Put an empty `dev-console.txt` in
  `sdmc:/3ds/DuskLight/` and press L+R+A.

## Repository cleanup — 2026-12-03

The repository now holds only what the New 3DS build, its host tests and its
tools read. About 17,000 upstream files that only the desktop port used are
gone: the desktop CMake build and the other platforms, the desktop interface,
mod system and mods, Borealis, the GameCube/Wii SDK and runtime
decompilations, the desktop parts of Aurora and the resource headers of the
other game versions. They remain at the pinned revisions in
[Upstream](docs/UPSTREAM.md) and in this repository's history. Built from
the same path before and after the removal, the public 3DS executable is
byte-identical.

Six port tools that needed the desktop trace build, Git submodules or
deleted planner snapshots are removed, and `test_native_contracts.py` keeps
its heap contracts. CodeRabbit reviews are no longer configured.

## Public Beta 02 — 2026-12-03

Pre-release `beta-02` (`DuskLight-Public-Beta-02.cia`, title version 6). It
follows Public Beta 01 (2026-11-25) and carries the test builds Alpha 22 to
Alpha 27. Same `zelda.twilight` format: files made by the
Beta 01 converter still work.

Measured on a real New 3DS (295 rooms, 4.9 hours):
average 25.4 FPS per room (25.0 weighted by time, median 26.0, cap 30).
169 rooms average 25 FPS or more and no room averages under 15 FPS. In the
reference sweep taken days after Beta 01, 298 of 303 rooms had at least one
situation at 25 FPS or less. Large overworld areas still dip to 16-20 FPS.

Fixed
- C-Stick: the horizontal camera axis was inverted in Beta 01.
- Shield attack and other L+R moves with L-Targeting set to Hold: holding L
  and R together cut all input in Beta 01 because the full-dump chord
  (L+R+A) took the pad on L+R alone. Only the complete chord does now. While
  the public lower screen is on, dumps come from its DUMP bar only and L+R+A
  stays with the game; an empty `dev-console.txt`, which turns that screen
  off, brings the L+R+A dump back.
- Palace of Twilight freezes (Zant's ground search is bounded) and the Magic
  Armor crash (models without TEX1).
- Console GPU stops from shader outputs written twice; Midna's eye.

Faster
- Disc read-ahead: about 12x fewer SD calls when rooms load.
- Packet and screen tapes, resident culling, material memo, skin matrix runs:
  less CPU per draw on the game thread and the GX worker.
- J2D/J3D: retained screens, packed font pages, cheaper packets.
- Game-side cuts in the slowest rooms (collision reuse, shadows, grass fades,
  dialogue glow, NPC and enemy work that cannot change the picture).
- Optional `zelda.lod` (format 2) adds model levels, joins and mip levels.

Public build
- Bottom screen reads PUBLIC BETA 02 with FPS, speed, frame time and DUMP.
- `DUSK_PICA_GAME_DRAW` defaults OFF; the native model path stays
  experimental.

## Public Beta 01 — 2026-11-25

Pre-release `beta-01`. The first version anyone could install: the whole game on a
New Nintendo 3DS, with data made from the player's own disc.

## First publication of the source — 2026-10-25

The New 3DS platform layer, the changes to the engine, the pinned dependencies, the
tools and the host tests, based on Dusklight v2.0.1. The first parts of the native
PICA200 renderer followed on 2026-10-29.
