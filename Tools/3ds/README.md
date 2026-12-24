# Build, data and test tools

Run them from the root of the repository.

| Command | Use |
| --- | --- |
| `python3 Tools/3ds/build_public.py --profile game --cmake-option=-DDUSK_PICA_GAME_DRAW=ON` | Build the game ([Building](../../docs/BUILDING.md)) |
| `python3 Tools/3ds/data_twilight.py --iso GAME.iso --output data.twilight` | Prepare the data of your disc ([Game data](../../docs/GAME_DATA.md)) |
| `python3 Tools/3ds/run_host_tests.py` | Run the tests ([Testing](../../docs/TESTING.md)) |
| `python3 Tools/3ds/check_publication.py` | Check tracked files and links before a commit |
| `python3 -I Tools/3ds/verify_application_dump.py dump.dpk --extract FOLDER` | Unpack a dump ([Diagnostics](../../docs/DIAGNOSTICS.md)) |

The [tool reference](../../docs/TOOL_REFERENCE.md) lists the rest by task.

`test_*.py` are the tests, `check_*.py` the checks of the source and the build, and
`*_judged.tsv` their reviewed exceptions. What the tools write goes to `Build/` and
`Diagnostics/`, which Git ignores.
