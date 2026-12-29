# Game data, saves and controls

The game needs data from your own disc. Never upload the disc, the prepared file or saves
to this repository or its issues.

## Compatible discs and `data.twilight`

The game reads one file, `data.twilight`: the files of your disc, its models
ready for the 3DS and a few banks of images made from it
([format](../Source/platforms/3ds/runtime/DATA_FILE_FORMAT.md)). It accepts the
**GameCube disc of the USA (`GZ2E01`) or Europe (`GZ2P01`), revision 0**, and
keeps its identity, file table and files; other revisions and Wii images are
refused. Both have been converted. The grass is read from fixed places of
`d_a_grass.rel`, which are the same bytes in the two discs.

The disc decides the languages. The European one has English, German, French,
Spanish and Italian, and the game takes the language of the console, English if
the console has another one. The USA disc has only English texts.

On Windows, macOS or Linux, open [Forge 3DS Converter](https://github.com/EstebanPdN/forge-3ds-converter/releases/latest)
2.2 or later, choose **Twilight Princess 3D** and drop your ISO or RVZ into the app.
Copy `data.twilight` to `SD:/3ds/zeldatp/`.

### Command-line conversion

The script takes a plain ISO. For RVZ, use the desktop app above.

```sh
python3 -I Tools/3ds/data_twilight.py --iso /path/to/your/game.iso \
  --output /path/to/private/data.twilight
```

It needs Python 3.12 or newer, `clang++`, devkitPro's `libctru`, `lz4`
(Homebrew) and the source of `tex3ds` with `rg_etc1` (`--help` has the options
to say where the last two are); what is missing is said at once. The first run
takes from 3 to 20 minutes and shows how far it is. What it makes on the way
stays in a work folder (3 GB, `~/.cache/dusklight/data-twilight` or `--work`):
the same command goes on where a run was stopped, a later run makes again only
what changed in the converter, and with nothing changed it takes seconds.

Models converted before, for example in parts by several runs of
`compile_native_assets.py`, need no second conversion:

```sh
python3 -I Tools/3ds/data_twilight.py --iso /path/to/your/game.iso \
  --output /path/to/private/data.twilight --banks FOLDER REPORT [REPORT ...]
```

FOLDER has the `.dna` banks and nothing is left out of the reports. Their
archives are taken from there, the others are converted as always, and a second
`--banks` goes over the first one. The command compares each bank with the sum
in its report and refuses a folder that lacks some, has others, or was made for
another version of the game. Looks, images, clouds and grass are always its own.

Before anything else it looks at the image and says in one sentence what is
wrong with it: a packed one (RVZ, GCZ, WBFS, ZIP and others: make a plain ISO of
it first), a Wii disc, another game or revision, an image cut short, or one
whose files are not those of the original USA disc, which means a bad copy or a
changed game. `--any-contents` converts the last kind all the same. There is
no list of sums for the European disc yet, so its contents go unchecked, and the
command says so.

The file gets its name only after a check that reads all of it with the game's
own reader and compares it with the disc. A run that fails says which file it
was working on and leaves the output that was there. The disc image is only
read. `python3 Tools/3ds/test_data_twilight.py` tests the command on a made-up
disc.

### Files of earlier versions

Up to Beta 03 the game read `zelda.twilight` (`Tools/3ds/twilight_pack.py`, or
Forge 3DS Converter before its version 2.0) and, if it was there,
`zelda.lod` (`Tools/3ds/model_lod.py`). This version opens neither, except that
the GX build used for comparisons (`DUSK_PICA_GAME_DRAW=OFF`) still takes its
model levels from `zelda.lod`.

## Saves

| Purpose | Source-defined path |
| --- | --- |
| Game data | `sdmc:/3ds/zeldatp/data.twilight` |
| Save | `sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci` (PAL: `EUR/Card A/01-GZ2P-gczelda2.gci`) |
| The save before it | the same name and `.backup` |
| A file that could not be read when the next one was saved | the same name and `.damaged` |
| The file that was there when the game formatted the card | the same name and `.formatted` |
| Save of the versions before v1.0 | `native-card0.bin` in `sdmc:/3ds/zeldatp/saves/`, `sdmc:/3ds/zeldatp/` or `sdmc:/3ds/DuskLight/saves/` |
| The same file, once it was taken over | `old_native-card0.bin` in the same folder |

The save is the GCI file of Dusklight on a computer or a phone, with its folders
and its name: a 64-byte big-endian directory entry and the game's own 32,768
bytes. Copy it from one to the other as it is; Dolphin reads it too.

The first start that finds no GCI file looks for a save of an older version, in
the three folders in the order of the table (`native-card0.bin`, then
`.pending`, then `.GZ2E.backup`), writes the GCI file, reads it back, and then
renames every old file of that folder: `old_native-card0.bin`, or
`old_2_native-card0.bin` when that name is taken. An old file is never changed
or deleted, and one with `old_` is never read. When a GCI file is there, the old
ones are not looked at. To go back to an old save, take the GCI file and its
`.backup` away and remove `old_` from the name.

Keep the names exactly as they are. A file that belongs to another game or region is
refused and never written over.

One save of the game is one change of the file. It first writes the save
that is on the card to the backup and then the new save, both in place, and the
first eight bytes of a file last (`DSVCARD0` until then): when a write fails or the
power goes, one of the two is complete. A start that finds no complete
GCI file uses the backup, so deleting only that file does not start
over. To start fresh, move both files to a safe place off the card. If the
save on the card has changed since the game read it, the game reads it again
and stops the write to protect your progress.

Whatever the card does, the game's own save and file select windows say when a
save, copy, erase, new file or format did not happen, and the next try starts
from what is on the card. The first save after an update needs about 33 KB for
the backup; a card without room for it keeps the old save and the game says that
there is insufficient space.

The game keeps USA and European saves in separate folders. To use a USA beta
save with European game data, back up the original first. In Forge 3DS
Converter 2.2 or later, choose **Twilight Princess 3D → Convert your save data**
and select `3ds/DuskLight/saves/native-card0.bin` on the SD card.

### Save tools

At file select, highlight a quest log and press **X**. Use the Circle Pad or
D-pad to choose a command, **A** to review it, **X** to confirm and **B** to
cancel. The regular Copy and Erase commands still work on individual logs.

- **Export new backup** writes all three logs to the first free file `01.gci`
  through `10.gci` in a folder named after the active save with `.tools` added.
  For example, a USA backup is `USA/Card A/01-GZ2E-gczelda2.gci.tools/01.gci`.
  Ordinary saves and their rolling `.backup` do not replace these files.
- Use **Left / Right** on Restore or Delete to preview a numbered backup.
  Restore replaces all three logs. Delete removes only that numbered file.
  **Clear all three logs** resets the logs, not the backup folder.
- For a regular game, put a trusted same-region GCI in that folder as
  `import.gci` before starting the game. Choose **Import GCI**. It reads
  the three logs without changing the source file. Make the game file first
  if asked. A GCI does not identify its randomizer seed: loose imports are
  unavailable for seeded runs. Each run uses its own backup folder.
- **Edit selected log** works on a copy. **L / R** change pages, **Up / Down**
  choose a row, **Left / Right** adjust it and **X** changes the step. **A**
  reviews the change and **B** backs out. Names use positions 0–7. Locations
  come from another nonempty log on this card, including its room and spawn.
  Changing items or flags out of story order can block progression.

Editing, importing, restoring and clearing first make and verify a new numbered
backup. If all ten are occupied, move one off the card or delete one before
trying again. A damaged, inconsistent or foreign GCI is not imported. The tools
do not read raw memory card images or desktop mod bundles.

## Controls

| New 3DS | GameCube controller |
| --- | --- |
| Circle Pad | Main stick |
| C-Stick | C-stick |
| A / B / X / Y | Corresponding original face buttons |
| D-pad | Corresponding original directional buttons |
| L / R | Digital shoulder triggers |
| ZL or ZR | Z trigger |
| START | START |

The console has no rumble. L and R have no half press. In first person you can also aim by
moving the console.

In **Options > Buttons**, give first person, Midna, the full map, the minimap and pause
their own ZL, ZR or D-pad button. **Original** keeps the normal controls. The menu skips
buttons already taken and keeps a way to open the item wheel, call Midna and open the map.
START always opens the pause menu. Menu navigation and the touch buttons stay the same.

Press the first-person button again to leave that view. While the lower screen shows
the dashboard, the minimap button switches between its map and the previous tab
(Items on first use). Without the dashboard it shows or hides the top-screen minimap.

With the fishing rod out, the Circle Pad works the rod as the C-Stick does: hold it down to
raise the rod, let go to cast, and pull it down when a fish bites. In the canoe it still
steers.

L+R+SELECT writes a dump for a report ([Diagnostics](DIAGNOSTICS.md#dumps)).

## Achievements

Tap **Collection > Awards** on the lower screen to see the 50 Dusklight achievements,
their goals and your progress. Tap **Prev** or **Next** to change pages, **Alerts** to
hide or show unlock messages, and **Overview** to return. The game keeps running;
pause with START first if you want to read without being attacked.

Unlocks are shared across files on this SD card. Unfinished collection counts follow
the file you are playing. No account or network is needed. Back up both
`3ds/zeldatp/achievements.a` and `3ds/zeldatp/achievements.b` with your saves.
An **SD error** on the Awards page means new progress may last only for this session.
The game save itself is separate.

## Options

Press START, choose Options and press A. L and R change the page, the Circle Pad or the
D-pad chooses a row and changes it, and B saves and goes back.

| Page | Option | Values | At first |
| --- | --- | --- | --- |
| Graphics | Aspect Ratio | 5:3, the whole top screen, or 4:3 with black bars | 5:3 |
| | Frame Rate | 60 FPS or 30 FPS | 60 FPS |
| | Shadows | Normal, Simple (a circle under Link and the characters) or Off | Normal |
| | Show FPS | On or Off | On |
| | FPS position | Any corner of the lower screen | Top left |
| Effects | Bloom | Off, 3DS or Classic | 3DS |
| | Bloom strength | 0 to 100 % | 100 % |
| | Depth of field | Blur distant scenery when the camera focuses | On |
| | Water refraction | Draw the water distortion passes | On |
| | Long draw range | Keep distant actors, grass and flowers visible up to the scene limit | Off |
| Display | HUD scale | Top-screen gameplay HUD, 50 to 200 % | 100 % |
| | Map shadow | Dark outline around field maps | On |
| | Remove bars | Remove letterboxing always, only in gameplay, only in cutscenes, or not at all | Off |
| | 4:3 menus | Fit file select and pause menus to 4:3 even when playing at 5:3 | Off |
| | TV check | Show the original brightness reference screen after file select | Off |
| Sound | Volume | 0 to 200 % | 100 % |
| | Output | Stereo, Mono or Headphones | Stereo |
| | Reverb | On or Off | Off |
| | Menu sounds | On or Off | On |
| Mixer | Main music, Sub music, Fanfare, Sound effects | 0 to 100 % each | 100 % |
| Controls | C Stick X / Y | 30 to 200 % each | 100 % |
| | Invert C Stick | Off, X, Y or X + Y | Off |
| | Lock-on Type | Hold or Switch | As in the save |
| | Rotate Link | Use the C Stick to turn Link on the Collection screen | Off |
| Gyro | Gyro Aim | On or Off | On |
| | Gyro yaw / pitch | 10 to 400 % each | 100 % |
| | Invert gyro | Off, X (yaw), Y (pitch) or X + Y | Off |
| | Gyro viewer | Show the three sensor rates on the lower screen | Off |
| Motion | Gyro dead zone | 0 to 50 % | 0 % |
| | Gyro smoothing | 0 to 100 % | 0 % |
| Touch | Touch controls | Enable lower-screen companion input | On |
| | Touch layout | Native, Pad right or Pad left | Native |
| | Touch L | Hybrid, Hold or Switch | Hybrid |
| | Touch camera X / Y | 25 to 400 % each | 100 % |
| Buttons | First person, Call Midna, Open map, Mini-map, Extra pause | Original, ZL, ZR or a D-pad direction | Original |
| Extras | Autosave | On or Off | Off |
| | Poes on map | Show regional and dungeon Poe counts | Off |
| | HQ map icons | Smoother field map markers instead of the original textures | On |

- **HUD scale** leaves dialogue, menus and the touch targets on the lower screen unchanged.
  At high settings, large groups such as a full row of hearts may overlap other elements.
- **Classic bloom** and **Long draw range** may reduce the frame rate. Turning bloom
  off leaves the game's monochrome filter and heat haze intact.
- **TV check** shows the disc's brightness chart, not a system brightness control.
  Press A or START to continue.

- **Gyro**: the dead zone ignores slow movement separately on each axis (1 % is
  0.01 radians per second). Smoothing reduces jitter but adds lag. The viewer
  shows the raw X, Y and Z rates in degrees per second, or dashes if unavailable.
- **Touch layout**: Pad right or Pad left adds a **C + L** tab alongside Collection,
  Map and Items. Drag from the yellow C pad to steer the camera; in first person,
  swipe to aim even with Gyro Aim off. The side you choose is the C pad's side.
- **Touch L** controls the virtual shoulder button, not the save's Lock-on Type.
  Hold presses L while you touch it; Switch toggles it. Hybrid keeps L held
  while you have a target. With no target, double-tap to hold L. Tap again to
  release it. Leaving the tab releases the virtual controls.

- **60 FPS** is for the 3D slider all the way down. The game still thinks 30 times a second,
  like the original, and draws one more picture between two steps, with the models and the
  camera halfway. The text, the movies and some effects keep the original rate. With the
  slider up the game aims at 30.
- **Volume** over 100 % can distort loud passages.

Builds with optional Dusklight features have extra **Game** and **Cheats** pages.
L and R scroll through them. Each page holds up to five settings. They all
start off (damage starts at 1x). Cheats can affect progression; use a separate save.
These settings apply to all files and both regions, not just the current character.
In builds with **Recording Mode**, the top screen hides routine prompts but keeps
dialogue, cutscene bars, low-health warnings and actions such as wolf jump targets.
It is not a fully HUD-free capture mode.

### Speedrun and practice

Turn on **Speedrun (relaunch)**, save Options and close and reopen the application.
The game uses a separate `-speedrun.gci` file in the same Card A folder, with its own
backup. It does not import old saves. Save tools, autosave, long draw range, cheats,
damage changes, practice controls and turbo are locked for the session, not erased.
To go back to your usual save and settings, switch Speedrun off and relaunch.

The lower screen times the run from file confirmation (after the optional TV check)
to the final blow against Ganondorf. IGT skips scene loads. In builds with **Show RTA**,
turn it on to alternate between IGT and real elapsed time.
Hold SELECT+ZL and tap Y to stop the timer or D-pad Down to clear it.

Each shortcut starts off. Turn on the ones you want, then hold SELECT first during play:

| Shortcut | Action |
| --- | --- |
| SELECT + Y | Toggle Move Link. Move with the Circle Pad, change height with the C-Stick, hold ZL or ZR for double speed. |
| SELECT + D-pad Up / Down | Mark Link's position and facing / return to the mark. It expires when you leave the room or reload. |
| SELECT + X | Toggle Flycam. Circle Pad moves, C-Stick looks, L/R lower or raise, X/Y roll, ZL or ZR speeds up. **Flycam: lock events** freezes actors and blocks new events while flying. |
| SELECT + R or L | Hold R for up to four logic steps per picture or L for quarter speed. Actual speed depends on the scene. Do not hold both: L+R+SELECT takes a diagnostic dump. |
| SELECT + ZL + ZR, then B | Hold all four for two seconds to reset to the title. **Unsaved progress is lost.** Release early to cancel. The shortcut does not arm while the card is busy. |

### Saved options

The game reads `TP1`, both `TP2` variants and `TP3` preferences. Existing sensitivity
settings apply to both axes until you change them. New settings use `TP4` when needed,
keeping the 64 gameplay slots and lock-on gyro preference. Older builds cannot read
`TP4`; keep a copy of your options before downgrading.

The options are in `sdmc:/3ds/zeldatp/options.cfg`, with the previous ones in `options.bak`.
The game can also recover an interrupted write from `options.tmp`. To restore defaults,
close the game and move all three files out of that folder.
Lock-on Type is kept in the save of the game. An empty file `gyro-off.txt` in the same
folder makes Gyro Aim start switched off when there is no `options.cfg` yet.
