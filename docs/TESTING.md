# Testing

Most of the port can be tested on a computer, without a console and without the game. What
only a console can show is listed at the end.

## The three commands

```sh
python3 Tools/3ds/check_publication.py
python3 Tools/3ds/test_public_host.py
python3 Tools/3ds/run_host_tests.py
```

| Command | What it does | Needs |
| --- | --- | --- |
| `check_publication.py` | Checks that no private or generated file is tracked, that the links of the guides work and that the DSP firmware is the reviewed one | Python 3 |
| `test_public_host.py` | A short set with address and undefined-behaviour sanitizers: disc reader, texture decoders, PICA maths, start-up, controller, data file, dumps, memory card | A C++20 compiler |
| `run_host_tests.py` | Every test of the port, several at a time | Python 3.14, `clang++`, and devkitPro for the ones that compile for the ARM or read the SDK |

`run_host_tests.py` can run a part of them:

```sh
python3 Tools/3ds/run_host_tests.py --list              # what there is, and what each skipped test needs
python3 Tools/3ds/run_host_tests.py --only shadow save  # the tests with one of these words in their name
python3 Tools/3ds/run_host_tests.py --part 1/4          # one of four equal shares
```

Set `DEVKITPRO` when devkitPro is not in `/opt/devkitpro`. A test that needs something a
clean checkout does not have, such as your own disc image, is skipped and says so. The log
of each test stays in `Diagnostics/host-tests`, which Git ignores.

## What the tests are

- **A fixture** is a C++ program in `Source/platforms/3ds/tests`, compiled together with the
  source it checks. Stand-ins take the place of the console's services.
- **A script** is a `Tools/3ds/test_*.py`. It prepares its inputs, builds what it needs and
  compares the result, often with the original code or with a second way of working it out.

Many plant faults: they change the source on purpose and expect the test to fail. A test
that passes with the fault in place would prove nothing.

| Area | Start with |
| --- | --- |
| Native renderer | `test_native_engine.py`, `test_native_pack.py`, `test_native_material_pack.py`, `test_vertex_variants.py` |
| Conversion of the disc | `test_data_twilight.py`, `test_cooked_model.py`, `test_j3d_native_geometry.py`, `test_j3d_native_materials.py` |
| Faster game logic, same result | `test_repeated_work.py`, `test_native_logic.py`, `test_logic_rows.py` |
| Threads and the drawing queue | `test_first_use_threads.py`, `test_pace_threads.py`, `test_thread_wakes.py` |
| Saves and SD errors | `test_save_path.py`, `test_disc_wait.py`, `test_missing_model.py` |
| Randomizer save IDs | `test_rando_seed.py` (PyYAML, no mod checkout needed) |
| Sound | `test_audio_mixer.py`, `test_audio_pcm.py` |
| A stopped GPU or a frozen game | `test_gpu_canary.py`, `test_freeze_last_resort.py` |

The rules behind them, with the test that guards each one, are in
[Invariants](INVARIANTS.md).

## Checks of the build

The game's CMake target runs these on every build and stops on a finding: an SDK structure
read with the wrong enum size (`check_ctru_abi.py`), a PICA shader output written twice
(`check_pica_shader.py`), and shared state of the wrong thread (`audit_shared_state.py`).
Other `check_*.py` scripts read the source and compare it with a reviewed list next to them
(`*_judged.tsv`). When a change is right, review it and update the list.

## Continuous integration

[`source-checks.yml`](../.github/workflows/source-checks.yml) runs the publication check,
the short set, the property tests that need no SDK and the bank formats on every push and
pull request. It has read-only permission: it builds no release and publishes nothing.

## What only a console can show

| Evidence | Shows | Does not show |
| --- | --- | --- |
| Tests on a computer | That the code keeps its rules | The picture, the speed |
| A build that links | That everything is there for the chosen options | That it starts |
| An emulator | The picture and the course of a scene | The time of the GPU, the caches, a GPU that stops, a slow SD card |
| A New 3DS | How it runs on that console with that build | The places nobody visited |

After a change that touches the picture or the engine, look at several places: a village, a
dungeon, a menu, a cutscene, a fight and a change of area. Compare the same scene at the
same moment before and after. [Diagnostics](DIAGNOSTICS.md) has the automatic test, the
dumps and the measurements, and [Status](STATUS.md) the latest results.
