# Documentation

The [README](../README.md) describes the game and how to install it. These guides describe
the port.

## Playing

| Guide | For |
| --- | --- |
| [Game data and controls](GAME_DATA.md) | Compatible discs, `data.twilight`, saves, buttons |
| [Compatibility](COMPATIBILITY.md) | Consoles, what was checked, known limitations |
| [Known differences](KNOWN_DIFFERENCES.md) | Where the picture differs from the original, and why |
| [Status and measurements](STATUS.md) | Speed of each version and how it was measured |
| [Changelog](../CHANGELOG.md) | What changed in each version |

## Understanding the port

| Guide | For |
| --- | --- |
| [Architecture](ARCHITECTURE.md) | What happens in a picture, cores, memory, loading |
| [Native renderer](NATIVE_RENDERER.md) | From the models of the disc to the PICA200 |
| [PICA200 notes](PICA200_NOTES.md) | What the GPU of the 3DS does and does not do, learned here |
| [Invariants](INVARIANTS.md) | The rules the code relies on, each with its test |
| [GX renderer](GX_RENDERER.md) | The renderer of the betas, kept for comparisons |
| [Decisions](decisions/0001-native-renderer.md) | [Native renderer](decisions/0001-native-renderer.md), [size of enums](decisions/0002-int-sized-enums.md), [reading the picture back](decisions/0003-cpu-readbacks-and-transfer-stops.md) |
| [Test builds](history/TEST_BUILDS.md) | What was tried between the versions |

## Working on it

| Guide | For |
| --- | --- |
| [Building](BUILDING.md) | Toolchain and commands |
| [Configuration](CONFIGURATION.md) | Options of the build |
| [Repository map](REPOSITORY.md) | Where everything is |
| [Testing](TESTING.md) | Tests on a computer, and what only a console shows |
| [Diagnostics](DIAGNOSTICS.md) | Dumps, measurements, guards; [files and switches](DIAGNOSTICS_REFERENCE.md) |
| [Tools](TOOL_REFERENCE.md) | Every script, by task |
| [Desktop converter](../Tools/converter/README.md) | Forge 3DS Converter |
| [Contributing](../CONTRIBUTING.md) | How to propose a change |

## Origin

[Upstream](UPSTREAM.md) lists the pinned sources, and
[Third-party notices](legal/THIRD_PARTY_NOTICES.md) their licenses.
