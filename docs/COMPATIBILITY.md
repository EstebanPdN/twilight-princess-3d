# Compatibility

## Consoles and discs

| | |
| --- | --- |
| Target consoles | New Nintendo 3DS, New Nintendo 3DS XL, New Nintendo 2DS XL |
| Old 3DS, Old 2DS | Not supported: the game needs the processor and memory of the New models |
| Picture | 400×240 top screen, with stereoscopic 3D; map, rupees and items on the lower screen |
| Speed | 30 pictures a second at most, as the original; [measured rooms and scenes](STATUS.md) |
| Game data | `data.twilight`, made from the GameCube disc, revision 0: the European one (`GZ2P01`) in English, German, French, Spanish and Italian, the USA one (`GZ2E01`) in English |
| Other revisions, Japanese and Wii discs | Not supported |

## What was checked, and what was not

| System | Checked on a New 3DS | Not checked |
| --- | --- | --- |
| Rooms and scenes | Each room and each chosen scene of the story, started directly, with the picture beside the one of the version for computers | One playthrough from beginning to end |
| Graphics | The native renderer for the whole game; the GX renderer of the betas stays for comparisons | Every angle of every room |
| Controls | Buttons, Circle Pad, C-Stick and lower screen | Aiming with the gyroscope in every mode, long sessions |
| Sound | The original mixer in software, hours of tests without a gap | Each sound against the original |
| Saves | A small file on the SD card with the save before it beside it | Many hours of one save |
| 3D | Both pictures, and the speed with the slider at the top | Every scene |

## Known limitations

- The first picture of a menu, and a change of area, can take two or three times
  as long as the others.
- Some effects are made another way than in the original because the 3DS GPU has
  fewer steps for each point. They were compared by eye and by number and can
  still differ a little.
- Files of the betas (`zelda.twilight`, `zelda.lod`) are not read.

[Status and measurements](STATUS.md) has the figures, and
[Known differences](KNOWN_DIFFERENCES.md) where the picture differs from the original.
