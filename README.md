<h1 align="center">Twilight Princess 3D</h1>

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases"><img src="https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Festebanpdn.github.io%2Fdata%2Fport-downloads.json&amp;query=%24.dusklight.versions%5B0%5D.tag&amp;label=release&amp;color=207451&amp;cacheSeconds=3600" alt="Latest release including prereleases" height="22"></a>
  <a href="docs/COMPATIBILITY.md"><img src="https://img.shields.io/badge/dynamic/xml?url=https%3A%2F%2Festebanpdn.github.io%2Fforge-store.html&amp;query=%28%2F%2F%2A%5B%40data-store-repo%3D%27EstebanPdN%2Ftwilight-princess-3d%27%5D%2F%2F%2A%5B%40class%3D%27store-chip+is-console%27%5D%29%5B1%5D&amp;label=platform&amp;color=466982" alt="3DS compatibility in the Forge catalog" height="22"></a>
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases"><img src="https://img.shields.io/github/downloads/EstebanPdN/twilight-princess-3d/total?label=downloads&amp;color=29698A" alt="Downloads of all GitHub release assets, including checksums and QR codes" height="22"></a>
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/issues"><img src="https://img.shields.io/github/issues/EstebanPdN/twilight-princess-3d?label=issues&amp;color=7559A2" alt="Open issues" height="22"></a>
  <a href="https://github.com/EstebanPdN/twilight-princess-3d"><img src="https://img.shields.io/github/stars/EstebanPdN/twilight-princess-3d?style=flat&amp;color=a56c19&amp;label=stars" alt="GitHub stars" height="22"></a>
</p>

<p align="center">
  <img width="1200" alt="Twilight Princess 3D on a New Nintendo 3DS XL: Link rides Epona across Hyrule Field, with the map on the lower screen" src="docs/images/showcase-rounded.webp">
</p>

<p align="center">
  <strong>A native port of <em>The Legend of Zelda: Twilight Princess</em> for New Nintendo 3DS.</strong>
</p>

<p align="center">
  <a href="#download-and-installation">Download</a> ·
  <a href="#features">Features</a> ·
  <a href="#controls">Controls</a> ·
  <a href="#building">Build guide</a> ·
  <a href="#credits">Credits</a> ·
  <a href="#community-and-bug-reports">Bug reports</a>
</p>

<p align="center">
  <a href="https://estebanpdn.github.io/"><img src="docs/images/website.svg" alt="Website" width="142" height="46"></a>
  <a href="https://estebanpdn.github.io/discord"><img src="docs/images/discord-official.svg" alt="Join Discord" width="166" height="46"></a>
  <a href="https://www.youtube.com/@EstebansForge"><img src="https://raw.githubusercontent.com/EstebanPdN/CitroGX/1954162cdf331aaa0b5793b4b95fcc43497b8c1d/docs/images/youtube.svg" alt="YouTube" width="142" height="46"></a>
  <a href="https://www.patreon.com/c/EstebanPdN"><img src="docs/images/patreon.svg" alt="Support on Patreon" width="216" height="46"></a>
</p>

<p align="center">This project was developed with the help of <a href="https://openai.com/codex/">OpenAI Codex</a> and <a href="https://claude.com/product/claude-code">Claude Code</a>.</p>

## Features

Ride across Hyrule Field while the map tracks Link on the touch screen. Drag items to **X**, **Y**, **I** or **II**.

<p align="center">
  <img src="https://raw.githubusercontent.com/EstebanPdN/estebanpdn.github.io/8a0bf8b0bfa7a591c1e2abbf6f262931583fd488/public/assets/captures/dusklight/v1-hyrule-field.webp" alt="Twilight Princess 3D in Hyrule Field with the touch-screen map" width="720">
</p>

- Aim the bow and other tools by moving the console. Turn on **Lock-on Gyro** in **Options → Controls** to aim while locked on.
- Use the 3D slider for depth at 30 FPS, or lower it for up to 60 FPS in 2D.
- Zoom the map, change dungeon floors and check your collection without opening a separate menu.

<p align="center">
  <img src="docs/images/lower-screen.webp" alt="The three pages of the lower screen: map, items and collection" width="990">
</p>

<a id="controls"></a>

[Controls and settings](docs/GAME_DATA.md#options) · [Known differences](docs/KNOWN_DIFFERENCES.md)

<a id="performance"></a>

<details>
<summary>Frame rates measured on New 3DS</summary>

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

</details>

<a id="installation"></a>
<a id="releases"></a>

## Download and installation

Early betas were called **DuskLight 3DS**.

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/tag/v1.2"><strong>v1.2 files and release notes</strong></a> · <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/latest">Latest stable release</a>
</p>

<p align="center">
  <a href="https://github.com/EstebanPdN/twilight-princess-3d/releases/download/v1.2/Twilight-Princess-3D-v1.2.cia"><img src="docs/images/download-cia.svg" alt="Download CIA (v1.2)" width="210" height="46"></a>
</p>

[Installation guide](https://estebanpdn.github.io/twilight-princess-3d.html#install) · [Project page](https://estebanpdn.github.io/twilight-princess-3d.html)

Use a **New 3DS, New 3DS XL or New 2DS XL** with custom firmware. Allow 1.3 GB free on the SD card, or 2.6 GB for the first launch on a heavily fragmented card.

1. Install the CIA with FBI or scan the QR from the [latest release](https://github.com/EstebanPdN/twilight-princess-3d/releases/latest).
2. In [Forge 3DS Converter](https://github.com/EstebanPdN/forge-3ds-converter/releases/latest) 2.2 or later, choose **Twilight Princess 3D** and open your own GameCube ISO or RVZ, revision 0.
3. Copy `data.twilight` to `sdmc:/3ds/zeldatp/data.twilight`.

The European disc (`GZ2P01`) supports English, German, French, Spanish and Italian. The USA disc (`GZ2E01`) supports English.

<details>
<summary>Upgrading from v1.0 or a DuskLight beta</summary>

### Coming from v1.0

Install the CIA over it. Your `data.twilight` and your save stay as they are.

### Coming from a beta

Install the CIA over it and make `data.twilight`: this version does not read `zelda.twilight` or `zelda.lod`. The first start finds your save and converts it, and your old file stays as `old_native-card0.bin`.

A beta save made with the USA disc is not found when `data.twilight` comes from the European one. In Forge 3DS Converter, choose Twilight Princess 3D, click **Convert your save data** and choose `3ds/DuskLight/saves/native-card0.bin` on your SD card.

The save is now `sdmc:/3ds/zeldatp/USA/Card A/01-GZ2E-gczelda2.gci`, or `EUR/Card A/01-GZ2P-gczelda2.gci` with the European disc. Keep a copy of it before you change files.

</details>

Audio requires a working Nintendo 3DS DSP firmware setup, `sdmc:/3ds/dspfirm.cdc`. If there is no sound, open the Luma3DS Rosalina Menu and use:

```text
Miscellaneous options > Dump DSP firmware
```

## Powered by CitroGX

[CitroGX](https://github.com/EstebanPdN/CitroGX) grew out of this port. The 3DS GPU draws the world, characters, shadows and interface in separate passes. [See how a frame in Faron Woods is drawn](https://github.com/EstebanPdN/CitroGX/blob/main/docs/book/33-woods.md).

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

<a id="documentation"></a>

<details>
<summary>Documentation and guides</summary>

| Guide | Purpose |
| --- | --- |
| [Documentation index](docs/README.md) | Start with the guide for your task. |
| [Game data and controls](docs/GAME_DATA.md) | Compatible discs, SD paths, saves and controls. |
| [Compatibility](docs/COMPATIBILITY.md) | Consoles, what was checked and known limitations. |
| [Status and measurements](docs/STATUS.md) | Speed and checks, with dates. |
| [Known differences](docs/KNOWN_DIFFERENCES.md) | Where the picture differs from the original, and why. |
| [Native renderer](docs/NATIVE_RENDERER.md) | How the picture is prepared and drawn. |
| [Architecture](docs/ARCHITECTURE.md) | What happens in a picture, cores, memory and loading. |
| [Testing](docs/TESTING.md) | Tests on a computer, and what only a console shows. |
| [Repository map](docs/REPOSITORY.md) | Where everything is. |
| [Upstream sources](docs/UPSTREAM.md) | The projects this port starts from. |

</details>

[Changelog](CHANGELOG.md) · [Contributing](CONTRIBUTING.md) · [How I developed this project](AI_DEVELOPMENT.md)

<a id="license-and-legal-notice"></a>

## License

Dusklight and original port contributions follow the upstream [CC0 1.0 dedication](LICENSE.md). Dependencies keep their own licenses and notices, listed in [Third-party notices](docs/legal/THIRD_PARTY_NOTICES.md).

Nintendo owns *The Legend of Zelda*, *Twilight Princess*, and all associated game content. The artwork of this page is described in [Artwork](docs/images/README.md).

This is an unofficial fan-made project and is not affiliated with or endorsed by Nintendo or Twilit Realm.

No disc image, extracted Nintendo game assets, save data, or firmware is distributed with this project.

## Credits

* [Twilit Realm and Dusklight contributors](https://github.com/TwilitRealm/dusklight) — upstream reimplementation
* [zeldaret/tp](https://github.com/zeldaret/tp) and the GameCube/Wii decompilation community — reconstructed engine and research
* [Aurora contributors](https://github.com/encounter/aurora) — GX compatibility and native integration foundations
* [igawa6 / Dusklight Dual-Screen](https://github.com/igawa6/dusklight) — the lower-screen interface layout (CC0)
* [devkitPro](https://devkitpro.org/) — devkitARM, libctru and Citro3D
* [Cellenseres / OpenDSP](https://github.com/Cellenseres/OpenDSP) — open-source NDSP component
* Esteban PDN — New Nintendo 3DS port, project artwork and release maintenance

<a id="bug-reports"></a>

## Community and bug reports

[Join the project Discord](https://estebanpdn.github.io/discord) for updates, testing, suggestions and support. Use [GitHub issues](https://github.com/EstebanPdN/twilight-princess-3d/issues) for reproducible reports, including your version, console model and steps to reproduce the problem.

<a id="diagnostics"></a>

Press **L + R + SELECT** while the problem is visible. Wait for the progress bar to finish. The [diagnostic report](docs/DIAGNOSTICS.md) goes to `sdmc:/3ds/zeldatp/dumps/` and includes game memory. Keep dumps, game data and saves private.
