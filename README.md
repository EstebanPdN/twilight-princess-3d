<h1 align="center">Twilight Princess 3D</h1>

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases"><img src="https://img.shields.io/github/v/release/EstebanPdN/twilight-princess-3d?include_prereleases&amp;sort=date&amp;display_name=tag&amp;label=release&amp;color=207451" alt="Newest release including prereleases" height="22"></a>
  <a href="docs/COMPATIBILITY.md"><img src="https://img.shields.io/badge/dynamic/xml?url=https%3A%2F%2Festebanpdn.github.io%2Fforge-store.html&amp;query=%28%2F%2F%2A%5B%40data-store-repo%3D%27EstebanPdN%2Ftwilight-princess-3d%27%5D%2F%2F%2A%5B%40class%3D%27store-chip+is-console%27%5D%29%5B1%5D&amp;label=platform&amp;color=466982" alt="3DS compatibility in the Forge catalog" height="22"></a>
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases"><img src="https://img.shields.io/github/downloads/EstebanPdN/twilight-princess-3d/total?label=downloads&amp;color=29698A" alt="Downloads of all GitHub release assets, including checksums and QR codes" height="22"></a>
  <a href="LICENSE.md"><img src="https://img.shields.io/github/license/EstebanPdN/twilight-princess-3d?label=base%20license" alt="Base license. See third-party notices for other components." height="22"></a>
  <a href="https://github.com/EstebanPdN/twilight-princess-3d"><img src="https://img.shields.io/github/stars/EstebanPdN/twilight-princess-3d?style=flat&amp;color=a56c19&amp;label=stars" alt="GitHub stars" height="22"></a>
</p>

<p align="center">
  <img width="1200" alt="Twilight Princess 3D on a New Nintendo 3DS XL: Link rides Epona across Hyrule Field, with the map on the lower screen" src="docs/images/showcase-rounded.webp">
</p>

<p align="center">
  <strong>All of Hyrule, on two screens and in 3D.</strong><br>
  Twilight Princess, adapted for New Nintendo 3DS.
</p>

<p align="center">
  <a href="#download-and-installation">Download</a> ·
  <a href="#features">Features</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="CHANGELOG.md">Changelog</a> ·
  <a href="CONTRIBUTING.md">Contribute</a> ·
  <a href="#community-and-bug-reports">Community</a>
</p>

<p align="center">
  <a href="https://estebanpdn.github.io/"><img src="docs/images/website.svg" alt="Website" width="142" height="46"></a>
  <a href="https://estebanpdn.github.io/discord"><img src="docs/images/discord-official.svg" alt="Join Discord" width="166" height="46"></a>
  <a href="https://www.youtube.com/@EstebansForge"><img src="https://raw.githubusercontent.com/EstebanPdN/CitroGX/1954162cdf331aaa0b5793b4b95fcc43497b8c1d/docs/images/youtube.svg" alt="YouTube" width="142" height="46"></a>
  <a href="https://www.patreon.com/c/EstebanPdN"><img src="docs/images/patreon.svg" alt="Support on Patreon" width="216" height="46"></a>
</p>

<!-- <a href="https://ko-fi.com/estebanpdn"><img src="docs/images/kofi.svg" alt="Support EstebanPdN on Ko-fi" width="190" height="46"></a> -->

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
    <td width="50%" valign="top"><strong>Up to 60 FPS</strong><br>Twice the pictures of the original with the 3D slider down, and 30 FPS in 3D, with a renderer written for the GPU of the New 3DS.</td>
    <td width="50%" valign="top"><strong>Stereoscopic 3D</strong><br>The whole game in 3D. The 3D slider sets the depth.</td>
  </tr>
  <tr>
    <td width="50%" valign="top"><strong>Aim by moving the console</strong><br>The gyroscope aims the bow, also on horseback, the slingshot, the clawshot, the Gale Boomerang, the Ball and Chain, the Dominion Rod and the hawk.</td>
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

* **Map:** the area around you with zoom, the floors of a dungeon, and warping.
* **Items:** drag an item onto X, Y, I or II. I and II are two more buttons, on the touch screen.
* **Collection:** sword, shield, clothes, Pieces of Heart, Poe Souls and the rest of what you have found.

### The picture

Glow, blurred backgrounds, heat haze, light shafts, water, fur and the particles of the Twilight were each compared with the original. To keep the speed, shadows have a low resolution, grass fades with distance and there is no motion blur. [Known differences](docs/KNOWN_DIFFERENCES.md) lists the rest.

## Performance

v1.1 draws up to 60 pictures a second with the 3D slider down. On a real New Nintendo 3DS it averages **57 FPS** in 14 places, 45 in the slowest, and **29 FPS** with the 3D on, 27 in the slowest.

The versions before it aim at 30. Measured on a real New Nintendo 3DS, walking and fighting in each room:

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

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/tag/v1.2"><strong>Stable v1.2</strong></a> · <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/latest">Latest stable release</a>
</p>

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/download/v1.2/Twilight-Princess-3D-v1.2.cia"><img src="docs/images/download-cia.svg" alt="Download CIA (v1.2)" width="210" height="46"></a>
</p>

[Project page on Esteban’s Forge](https://estebanpdn.github.io/twilight-princess-3d.html)

You need:

* a **New Nintendo 3DS, New Nintendo 3DS XL or New Nintendo 2DS XL** with custom firmware;
* an ISO or RVZ of your own *Twilight Princess* **GameCube disc, revision 0**: the **European** one (`GZ2P01`) for the five languages, or the **USA** one (`GZ2E01`), only in English;
* about 1.3 GB free on the SD card, or 2.6 GB for the first start if the card is very fragmented.

1. Download the CIA from the [latest release](https://github.com/EstebanPdN/twilight-princess-3d/releases/latest) and install it with FBI, or scan the QR code of the release with FBI.

2. Make `data.twilight` from your disc image with [Forge 3DS Converter](https://github.com/EstebanPdN/forge-3ds-converter/releases/latest) 2.2 or later, on Windows, macOS or Linux: choose Twilight Princess 3D and drop the ISO or RVZ on it. It takes from 3 to 20 minutes, depending on your computer. [Game data](docs/GAME_DATA.md) has the command behind it.

3. Copy it to this folder on your SD card:

```text
sdmc:/3ds/zeldatp/data.twilight
```

### Coming from v1.0

Install the CIA over it. Your `data.twilight` and your save stay as they are.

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

The 3D slider sets the depth, and all the way down the game runs at up to 60 FPS. The gyroscope can be switched off in the pause menu: **Options > Controls**. [Game data and controls](docs/GAME_DATA.md#options) lists every option.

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

## Use of AI

Everyone has explicit permission to let AI tools and agents access, clone and index this repository. You may provide EstebanPdN’s original code and documentation in this repository to any AI system for context, training or fine-tuning. You may also use AI to adapt and reuse those contributions in new projects, including commercial ones, without asking for further permission. Follow the licenses that apply to the code you use and keep all required notices. This permission excludes game data, game images and other third-party materials.

## License and Legal Notice

Dusklight and original port contributions follow the upstream [CC0 1.0 dedication](LICENSE.md). Dependencies keep their own licenses and notices, listed in [Third-party notices](docs/legal/THIRD_PARTY_NOTICES.md).

Nintendo owns *The Legend of Zelda*, *Twilight Princess*, and all associated game content. The artwork of this page is described in [Artwork](docs/images/README.md).

This is an unofficial fan-made project and is not affiliated with or endorsed by Nintendo or Twilit Realm.

No disc image, extracted Nintendo game assets, save data, or firmware is distributed with this project.

## Community and bug reports

[Join the project Discord](https://estebanpdn.github.io/discord) for updates, testing, suggestions and support. Use [GitHub issues](https://github.com/EstebanPdN/twilight-princess-3d/issues) for reproducible reports, including your version, console model and steps to reproduce the problem.

---

<p align="center">
  <a href="https://estebanpdn.github.io/">Esteban’s Forge</a> ·
  <a href="https://estebanpdn.github.io/discord">Discord</a> ·
  <a href="#documentation">Documentation</a> ·
  <a href="docs/legal/THIRD_PARTY_NOTICES.md">License and notices</a><br>
  <sub>An independent fan project. Game names and content belong to their respective owners.</sub>
</p>
