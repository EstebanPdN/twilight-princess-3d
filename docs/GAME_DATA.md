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

### Item shortcuts

Assign or clear I and II on the lower screen. The game remembers the change immediately
in a separate file for that disc and save slot, such as `bindings-E1.cfg` for the first
USA slot or `bindings-P1.cfg` for the first European slot. Reassigning an item does not
save your progress. Use the normal Save menu for that.

## Controls

The game draws New 3DS button symbols in the HUD, menus and dialogue, and
adapts the save prompts to the SD card. Existing `data.twilight` files need
no reconversion. Resetting damaged save data clears this game's slots, not
the SD card.

| New 3DS | GameCube controller |
| --- | --- |
| Circle Pad | Main stick |
| C-Stick | C-stick |
| A / B / X / Y | Corresponding original face buttons |
| D-pad | Corresponding original directional buttons |
| L / R | Digital shoulder triggers |
| ZR | Z trigger |
| ZL + X / ZL + Y | Use item I / II while playing as a human. Hold the buttons to keep using the item. |
| ZL alone | Z trigger on release when shortcuts are available, immediately otherwise |
| D-pad or Circle Pad on the name screen | Choose a letter. L and R move the cursor in the name. |
| START | START |

The console has no rumble. L and R have no half press. In first person you can also aim by
moving the console.

With the fishing rod out, the Circle Pad works the rod as the C-Stick does: hold it down to
raise the rod, let go to cast, and pull it down when a fish bites. In the canoe it still
steers.

L+R+SELECT writes a dump for a report ([Diagnostics](DIAGNOSTICS.md#dumps)).

## Map on the lower screen

Tap **+** to zoom in and follow Link. Drag anywhere on the map to look around.
Five seconds after you lift your finger, the view glides back to Link at the
same zoom. You can interrupt the glide with another drag. **Reset** returns to
the overview and follows Link's floor again. You can still inspect a different
dungeon floor without the view moving to Link on another floor.

## Options

Press START, choose Options and press A. L and R change the page, the Circle Pad or the
D-pad chooses a row and changes it, and B saves and goes back.

| Page | Option | Values | At first |
| --- | --- | --- | --- |
| Graphics | Aspect Ratio | 5:3, the whole top screen, or 4:3 with black bars | 5:3 |
| | Frame Rate | 60 FPS or 30 FPS | 60 FPS |
| | Shadows | Normal, Simple (a circle under Link and the characters) or Off | Normal |
| | Show FPS | On or Off | On |
| Sound | Volume | 0 to 200 % | 100 % |
| | Output | Stereo or Mono | Stereo |
| Controls | Gyro Aim | On or Off | On |
| | Lock-on Gyro | Yes or No | No |
| | Gyro Sensitivity | 10 to 200 % | 100 % |
| | C Stick Sensitivity | 30 to 200 % | 100 % |
| | Invert C Stick | Off, X, Y or X + Y | Off |
| | Lock-on Type | Hold or Switch | As in the save |

- **60 FPS** is for the 3D slider all the way down. The game still thinks 30 times a second,
  like the original, and draws one more picture between two steps, with the models and the
  camera halfway. The text, the movies and some effects keep the original rate. With the
  slider up the game aims at 30.
- **Lock-on Gyro** lets you turn the view a little by moving the console during
  Z-targeting with L. It works with Hold and Switch. The camera returns to its
  usual direction when the lock ends. This setting is independent of first-person
  Gyro Aim. Both use Gyro Sensitivity.
- **Volume** goes up to 200 %. A peak limiter turns down both channels together during
  loud sounds. Lower the volume if your speakers still sound distorted.

The options are in `sdmc:/3ds/zeldatp/options.cfg`, with the previous ones in `options.bak`.
If the main file is unreadable, the game tries the backup, then `options.tmp` from an
interrupted save. To restore the defaults, close the game and move all three options
files out of this folder. Leave the saves and item shortcuts in place.

Turning on Lock-on Gyro adds a field to the options file. If you plan to go back to
v1.1, turn it off and save the options in v1.2 first so the older game can read them.

Lock-on Type is kept in the save of the game. An empty file `gyro-off.txt` in the same
folder makes Gyro Aim start switched off when there is no `options.cfg` yet.
