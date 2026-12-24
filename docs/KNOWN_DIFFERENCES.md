# Known differences from the original

During development the port is compared, picture by picture, with the same game
running on a computer. This page lists the differences that are expected. Anything else is worth
[an issue](https://github.com/EstebanPdN/twilight-princess-3d/issues).

## Chosen for the 3DS

- **Layout.** The map, rupees and button prompts are on the lower screen. Text and
  its window are wider on the top screen.
- **Distant detail.** What covers few pixels is drawn with fewer triangles, and
  small grass thins out with distance.
- **Real-time shadows** use smaller images than the original.
- **Motion blur.** Some scenes mix a share of the last picture into the new one
  (Diababa, Morpheel, Stallord, Armogohma, Argorok, and the camera when it shakes).
  The port leaves it out: it needs a copy of the whole screen in every picture
  (`motionBlure()` returns at once).

## Where the computer version is not the reference

In these points the computer version itself differs from the GameCube, so a
difference there is not a fault of the 3DS.

- **Colours of models from BMDE and BMDV files** (174 and 166 on the disc: Chu
  Worm, Freezard, Fyrus, Armos, Argorok's armour). The computer version makes a
  shared display list for every file (`d_resorce.cpp`), the original only for BMDR
  and BMWR. Without one, the whole material is written again at every entry
  (`m_Do_ext.cpp`, `mDoExt_modelUpdateDL`) with the colours the actor has just set.
  Chu Worm's jelly is dark on the computer, and pale on the GameCube and the 3DS.
- **The sun near the left and right edges** (`dKyr_sun_move`,
  `d_kankyo_rain.cpp`). The game asks for the depth under the sun only between 0 and
  608 across, the width of a 4:3 picture. The computer's picture is wider, so in its
  side strips it never sees the sun. On the 3DS 0 to 608 is the whole picture.
- **Leaves in the garden of Hyrule Castle** (`D_MN09`, room 14). The disc places a
  pile of nine leaves in front of the gate. The 3DS draws them; the computer version
  shows the bare floor.
- **Single pictures.** Link, his bow, or the glow of a spirit is missing for one
  picture in a few scenes of the computer version.

## Different at each visit

- **Random and timed effects**: blizzards, mist, dust, the first picture of a scene,
  and the movement of a texture when a scene was entered at another moment.
- **The weather of Hyrule Field** is thrown with dice (`d_a_kytag06.cpp`), from a
  counter of pictures at the moment the field is loaded. Mist on one machine and
  none on the other is not an error.
