<h1 align="center">Twilight Princess 3D</h1>

<p align="center">
  <strong>All of Hyrule, on two screens and in 3D.</strong><br>
  Twilight Princess, adapted for New Nintendo 3DS.
</p>

<p align="center">
  <a href="#download-and-installation">Download</a> ·
  <a href="#features">Features</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="CHANGELOG.md#v12">Changelog</a> ·
  <a href="CONTRIBUTING.md">Contribute</a> ·
  <a href="#community-and-bug-reports">Community</a>
</p>

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/tag/v1.2"><img src="docs/badges/version.svg" alt="Stable: v1.2" height="22"></a>
  <a href="docs/COMPATIBILITY.md"><img src="docs/badges/platform.svg" alt="Platform: New Nintendo 3DS" height="22"></a>
  <a href="#performance"><img src="docs/badges/speed.svg" alt="Speed: up to 60 FPS" height="22"></a>
  <a href="docs/legal/THIRD_PARTY_NOTICES.md"><img src="docs/badges/license.svg" alt="Component-specific licenses" height="22"></a>
</p>

<p align="center">
  <img width="1200" alt="Twilight Princess 3D on a New Nintendo 3DS XL: Link rides Epona across Hyrule Field, with the map on the lower screen" src="docs/images/showcase-rounded.webp">
</p>

<p align="center">
  <a href="https://estebanpdn.github.io/twilight-princess-3d.html"><img src="docs/images/website.svg" alt="Visit Esteban’s Forge" width="142" height="46"></a>
  <a href="https://discord.com/servers/esteban-s-forge-1533248895663210506"><img src="docs/images/discord-official.svg" alt="Join our Discord community" width="166" height="46"></a>
  <!-- <a href="https://ko-fi.com/estebanpdn"><img src="docs/images/kofi.svg" alt="Support EstebanPdN on Ko-fi" width="190" height="46"></a> -->
  <a href="https://www.patreon.com/c/EstebanPdN"><img src="docs/images/patreon.svg" alt="Support EstebanPdN on Patreon" width="216" height="46"></a>
</p>

*The Legend of Zelda: Twilight Princess*, the GameCube game, running natively on New Nintendo 3DS. The public betas were called DuskLight 3DS.

This project was developed with the help of [OpenAI Codex](https://openai.com/codex/) and [Claude Code](https://claude.com/product/claude-code). Learn more about the development process [here](AI_DEVELOPMENT.md).

This project is based on open-source work from:

* [Dusklight](https://github.com/TwilitRealm/dusklight) — the reimplementation this port starts from
* [zeldaret/tp](https://github.com/zeldaret/tp) — original decompilation
* [igawa6's Dusklight Dual-Screen](https://github.com/igawa6/dusklight) — layout of the lower screen

No disc image or extracted Nintendo game assets are distributed with this project. You must provide your own legally obtained GameCube disc.

## Features

<table>
  <tr>
    <td width="50%" valign="top"><strong>Up to 60 FPS</strong><br>Play at up to 60 FPS on New 2DS XL or with the 3D slider down. In 3D the game aims for 30 FPS.</td>
    <td width="50%" valign="top"><strong>Stereoscopic 3D</strong><br>The whole game in 3D. The 3D slider sets the depth.</td>
  </tr>
  <tr>
    <td width="50%" valign="top"><strong>Aim by moving the console</strong><br>The gyroscope aims the bow, also on horseback, the slingshot, the clawshot, the Gale Boomerang, the Ball and Chain, the Dominion Rod and the hawk. You can also turn the view while locked on.</td>
    <td width="50%" valign="top"><strong>Made for two screens</strong><br>Map, items and collection under your finger, with your rupees, the time of day and Midna always in sight.</td>
  </tr>
  <tr>
    <td width="50%" valign="top"><strong>Five languages</strong><br>English, German, French, Spanish and Italian with the European disc, chosen by the language of your console.</td>
    <td width="50%" valign="top"><strong>One save everywhere</strong><br>The same file as Dusklight on a computer or a phone. Saves of the betas are converted at the first start.</td>
  </tr>
</table>

### The lower screen

<p align="center">
  <img src="docs/images/lower-screen.webp" alt="The three pages of the lower screen: map, items and collection" width="990">
</p>

* **Map** · Zoom in to follow Link. Drag to look around. Five seconds after you let go, the map glides back to Link. You can also change floors in dungeons and warp.
* **Items** · Drag an item onto X, Y, I or II. Or open the wheel with **D-pad Up** and press **X**, **Y**, **ZL** (I) or **ZR** (II). Each save slot remembers I and II. Tap them on the screen or use **ZL + X** and **ZL + Y** in human form.
* **Collection** · Check your sword, shield, clothes, Pieces of Heart, Poe Souls and the rest of what you have found.

### The picture

Glow, blurred backgrounds, heat haze, light shafts, water, fur and the particles of the Twilight were each compared with the original. To keep the speed, shadows have a low resolution, grass fades with distance and there is no motion blur. [Known differences](docs/KNOWN_DIFFERENCES.md) lists the rest.

## Performance

In v1.2, the camera, characters and their shadows move together at up to 60 FPS in 2D. Game logic still runs at 30 steps per second.

For reference, v1.1 averaged **57 FPS** in 2D across 14 locations on a New Nintendo 3DS, with a low of 45. With 3D on, it averaged **29 FPS**, with a low of 27.

Earlier versions aimed for 30 FPS. We measured them on a New Nintendo 3DS while walking and fighting in each room.

| Version | Average per room | Rooms measured | Slowest room |
| --- | --- | --- | --- |
| Beta 01 | 23.4 FPS | 277 | 12.5 FPS |
| Beta 02 | 25.4 FPS | 295 | 15.1 FPS |
| Beta 03 | 28.0 FPS | 80 | 17.9 FPS |
| **v1.0** | **30 FPS** | **303** | **30 FPS** |

Ten demanding places:

| Place | Beta 01 | Beta 02 | Beta 03 | v1.0 |
| --- | --- | --- | --- | --- |
| Ordon Village | 18.0 | 19.1 | 22.8 | **30** |
| Hyrule Field | 18.3 | 18.8 | 24.3 | **30** |
| Kakariko Village | 20.7 | 21.8 | 27.9 | **30** |
| Zora's Domain | 18.6 | 23.3 | 26.9 | **30** |
| Forest Temple | 14.8 | 18.5 | 25.5 | **30** |
| Goron Mines | 15.5 | 20.9 | 23.8 | **30** |
| Lakebed Temple | 16.7 | 19.4 | 21.7 | **30** |
| Mirror Chamber | 12.5 | 17.3 | 22.8 | **30** |
| City in the Sky | 18.4 | 17.4 | 20.2 | **30** |
| Palace of Twilight | 17.2 | 19.2 | 17.9 | **30** |

The 3D was off. With the slider at the top, the three places tested so far (Ordon Village, Kakariko Village and the Forest Temple) also run at 30 FPS. The Beta 01 figures come from a build made a few days after it. [Status and measurements](docs/STATUS.md) has the details, and 282 scenes of the story.

<a id="installation"></a>

## Download and installation

You need:

* a **New Nintendo 3DS, New Nintendo 3DS XL or New Nintendo 2DS XL** with custom firmware;
* an ISO or RVZ of your own *Twilight Princess* **GameCube disc, revision 0**: the **European** one (`GZ2P01`) for the five languages, or the **USA** one (`GZ2E01`), only in English;
* about 1.3 GB free on the SD card, or 2.6 GB for the first start if the card is very fragmented.

1. Install the [v1.2 CIA](https://github.com/EstebanPdN/twilight-princess-3d/releases/download/v1.2/Twilight-Princess-3D-v1.2.cia) with FBI or use FBI to scan the QR code on the [v1.2 release page](https://github.com/EstebanPdN/twilight-princess-3d/releases/tag/v1.2).

2. Make `data.twilight` from your disc image with [Forge 3DS Converter](https://github.com/EstebanPdN/forge-3ds-converter/releases/latest) 2.2 or later, on Windows, macOS or Linux: choose Twilight Princess 3D and drop the ISO or RVZ on it. It takes from 3 to 20 minutes, depending on your computer. [Game data](docs/GAME_DATA.md) has the command behind it.

3. Copy it to this folder on your SD card:

```text
sdmc:/3ds/zeldatp/data.twilight
```

### Coming from v1.0 or v1.1

Install the new CIA over the old one. Keep your `data.twilight`, saves and options on the SD card. You can skip the conversion.

### Coming from a beta

Install the CIA over it and make `data.twilight`: this version does not read `zelda.twilight` or `zelda.lod`. The first start finds your save and converts it, and your old file stays as `old_native-card0.bin`.

A beta save made with the USA disc is not found when `data.twilight` comes from the European one. In Forge 3DS Converter, choose Twilight Princess 3D, click **Convert your save data** and choose `3ds/DuskLight/saves/native-card0.bin` on your SD card.

The save is now `sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci`, or `EUR/Card A/01-GZ2P-gczelda2.gci` with the European disc. Keep a copy of it before you change files.

### Audio

Audio requires a working Nintendo 3DS DSP firmware setup, `sdmc:/3ds/dspfirm.cdc`. If there is no sound, open the Luma3DS Rosalina Menu and use:

```text
Miscellaneous options > Dump DSP firmware
```

### 3D and gyroscope

The 3D slider sets the depth, and all the way down the game runs at up to 60 FPS. In **Options → Controls**, **Gyro Aim** controls aiming and **Lock-on Gyro** lets you look around while locked on with L. Lock-on Gyro is off by default. [Game data and controls](docs/GAME_DATA.md#options) lists every option.

## Diagnostics

If you find a graphical bug, a slow place or anything unusual, press this while it is on the screen:

```text
L + R + SELECT
```

The game stops for a moment and writes a diagnostic dump. The lower screen shows how far it is. Dumps are saved under:

```text
sdmc:/3ds/zeldatp/dumps/
```

It contains the memory of the game, so share it in private and keep game files, saves and dumps out of public issues. [Diagnostics](docs/DIAGNOSTICS.md) explains what it holds.

## Releases

Each release has the installable CIA, its QR code for FBI and its SHA-256 checksums. The three public betas stay on the [releases page](https://github.com/EstebanPdN/twilight-princess-3d/releases).

## Documentation

| Guide | Purpose |
| --- | --- |
| [Documentation index](docs/README.md) | Start with the guide for your task. |
| [Game data and controls](docs/GAME_DATA.md) | Compatible discs, SD paths, saves and controls. |
| [Compatibility](docs/COMPATIBILITY.md) | Consoles, what was checked and known limitations. |
| [Status and measurements](docs/STATUS.md) | Speed and checks, with dates. |
| [Known differences](docs/KNOWN_DIFFERENCES.md) | Where the picture differs from the original, and why. |
| [Native renderer](docs/NATIVE_RENDERER.md) | How the picture is prepared and drawn. |
| [Architecture](docs/ARCHITECTURE.md) | What happens in a picture, cores, memory and loading. |
| [Building](docs/BUILDING.md) | Toolchain and commands. |
| [Testing](docs/TESTING.md) | Tests on a computer, and what only a console shows. |
| [Repository map](docs/REPOSITORY.md) | Where everything is. |
| [Upstream sources](docs/UPSTREAM.md) | The projects this port starts from. |
| [Contributing](CONTRIBUTING.md) | Development guidance. |

## Building

Requirements:

* devkitPro with devkitARM, libctru and Citro3D
* CMake
* Python 3.12 or later, and a C++20 compiler for the tests

```sh
git clone https://github.com/EstebanPdN/twilight-princess-3d.git
cd twilight-princess-3d
python3 Tools/3ds/check_publication.py
python3 Tools/3ds/test_public_host.py
export DEVKITPRO=/opt/devkitpro
python3 Tools/3ds/build_public.py --profile game \
  --cmake-option=-DDUSK_PICA_GAME_DRAW=ON
```

The build is written to `Build/public-game/` and does not include any game data. [Building](docs/BUILDING.md) has the options.

## Credits

* [Twilit Realm and Dusklight contributors](https://github.com/TwilitRealm/dusklight) — upstream reimplementation
* [zeldaret/tp](https://github.com/zeldaret/tp) and the GameCube/Wii decompilation community — reconstructed engine and research
* [Aurora contributors](https://github.com/encounter/aurora) — GX compatibility and native integration foundations
* [igawa6 / Dusklight Dual-Screen](https://github.com/igawa6/dusklight) — the lower-screen interface layout (CC0)
* [devkitPro](https://devkitpro.org/) — devkitARM, libctru and Citro3D
* [Cellenseres / OpenDSP](https://github.com/Cellenseres/OpenDSP) — open-source NDSP component
* Esteban PDN — New Nintendo 3DS port, project artwork and release maintenance

## License and Legal Notice

Dusklight and original port contributions follow the upstream [CC0 1.0 dedication](LICENSE.md). Dependencies keep their own licenses and notices, listed in [Third-party notices](docs/legal/THIRD_PARTY_NOTICES.md).

Nintendo owns *The Legend of Zelda*, *Twilight Princess*, and all associated game content. The artwork of this page is described in [Artwork](docs/images/README.md).

This is an unofficial fan-made project and is not affiliated with or endorsed by Nintendo or Twilit Realm.

No disc image, extracted Nintendo game assets, save data, or firmware is distributed with this project.

## Community and bug reports

[Join the project Discord](https://discord.com/servers/esteban-s-forge-1533248895663210506) for updates, testing, suggestions and support. Use [GitHub issues](https://github.com/EstebanPdN/twilight-princess-3d/issues) for reproducible reports, including your version, console model and steps to reproduce the problem.

---

<p align="center">
  <a href="https://estebanpdn.github.io/">Esteban’s Forge</a> ·
  <a href="https://discord.com/servers/esteban-s-forge-1533248895663210506">Discord</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="docs/legal/THIRD_PARTY_NOTICES.md">License and notices</a><br>
  <sub>An independent fan project. Game names and content belong to their respective owners.</sub>
</p>
