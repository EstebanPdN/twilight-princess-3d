# Diagnostics

How to see what the port does on a console: the test build, dumps, measurements, the guards
against a stopped GPU or a frozen game, and what to put in a report. Everything stays on the
SD card. The game sends nothing anywhere.

- [Two build flavours](#two-build-flavours)
- [Dumps](#dumps)
- [The automatic test](#the-automatic-test)
- [Measurements](#measurements)
- [GPU guard](#gpu-guard)
- [Freeze guard](#freeze-guard)
- [SD card errors](#sd-card-errors)
- [Reporting a problem](#reporting-a-problem)
- [Where the code is](#where-the-code-is)

The files a run writes and every SD switch are listed column by column in the
[diagnostics reference](DIAGNOSTICS_REFERENCE.md).

## Two build flavours

The CMake option `DUSK_GAME_DIAGNOSTICS` decides what the lower screen shows
([Building](BUILDING.md#two-build-flavours)). The release name comes from
`runtime/release.hpp`; it is on the lower screen and in every dump.

| Flavour | Lower screen |
| --- | --- |
| `OFF`, the public build | The map, the items and the collection (`runtime/companion_view.cpp`), and the crest under the title (`runtime/beta_screen.cpp`) |
| `ON`, the test build | A developer console (`runtime/dev_console.cpp`) with the pages STATS, ZONES and TEST. START+SELECT starts or stops the automatic test; A during a test takes a snapshot |

## Dumps

**L+R+SELECT** writes a dump in every build, and the lower screen shows how far it is. Only
the whole chord takes the buttons: L+R and L+R+A are ordinary play.

Each dump has a folder of its own, `/3ds/zeldatp/dumps/NNN-dump-YYYYMMDD-HHMMSS/`:

| File | Contents |
| --- | --- |
| `dump.dpk` | RAM, VRAM, both LCD buffers, the PICA state sent, shared system pages, recent frame times and the last GPU jobs, compressed |
| `top-screen.bmp`, `bottom-screen.bmp` | Both screens |
| `info.txt` | Build, stage, camera, cutscene, player, heaps, actors and the measurements below |

Read it on a computer (Python 3.14 or later):

```sh
python3 -I Tools/3ds/verify_application_dump.py dump.dpk --extract NEW_FOLDER
```

The memory is read in pieces while the game waits, so it is not one instant of the whole
process, and it has nothing of the system or of other programs. A dump that was cut short
says so and stays partial.

## The automatic test

Only in the test build. START+SELECT, or a file `tour-auto.txt` for a start without
buttons, plays rooms and story scenes by itself and writes a folder
`/3ds/zeldatp/tour/NNN/`:

| File | Contents |
| --- | --- |
| `log.txt` | The log of the run ([lines](DIAGNOSTICS_REFERENCE.md#lines-of-a-diagnostics-run)) |
| `frames.csv` | One row per picture ([columns](DIAGNOSTICS_REFERENCE.md#framescsv)) |
| `cadence.bin` | When each picture was sent, loading and SD work included |
| `story-plan.csv`, `story.csv` | The planned story steps and what was seen |
| `visual/` | Both screens at the entrance and exit of a zone, at marked places of a route, and every ten seconds |
| `<zone>/measure.txt` | The measurements of a room |
| `<zone>/gpu-camera.bin`, `gpu-still.bin` | The command list of one ordinary picture and its GPU jobs |

A story step restores a checkpoint of the story in memory and then plays recorded input
through the original game. It passes only when the game reaches the expected place and draws
it. A test changes the state of the game in memory: do not save afterwards, close the game
and start it again.

| To read | Use |
| --- | --- |
| The speed of every picture | `analyze_cadence.py FOLDER` |
| The results by zone | `analyze_tour.py FOLDER` |
| Story steps against their plan | `analyze_story.py FOLDER` |
| The sampled command lists | `analyze_gpu_lists.py FILE` |
| Time over 1/30 s by room and phase | `stereo_budget.py FOLDER` |

All of them are in `Tools/3ds`.

## Measurements

A dump first measures 26 ordinary pictures, two or three seconds of the game going on: with
the timer of each process, with every named section, and with one draw for each GPU command
list, so the time of a single draw is known. In between it plays the same pictures without
one improvement at a time, which is the only way to know what each one saves the PICA at
that spot. The automatic test does the same in every room.

```sh
python3 -I Tools/3ds/measure_report.py DUMP_OR_TEST_FOLDER
python3 -I Tools/3ds/gpu_jobs_report.py EXTRACTED_DUMP --draws 40
```

Three things to keep in mind:

- The emulator does not measure the GPU. A figure about speed needs a console.
- Timers sit inside one another (`stereo.leftEmit` inside a draw, for example). Do not add
  the parts to the whole.
- Times include waits. How busy a core is comes from the `core0_us`, `core2_us` and
  `core3_us` columns.

## GPU guard

The PICA can stop on a command list that an emulator accepts. A GPU job that says nothing
for six seconds counts as a hang. The guard (`runtime/gpu_canary*`) first asks the PICA by
another way: when it had finished and only the signal was lost, the game goes on and
`gpu-hangs.txt` has a note. Otherwise it writes the evidence and asks for a restart of the
console.

| File in `/3ds/zeldatp/` | Contents |
| --- | --- |
| `gpu-hangs.txt` | Readable history: the silent job, its kind and the last GPU jobs |
| `gpu-hang-NN.bin` | The job's words, the PICA's registers, uniforms, the command list, the last 32 jobs and the memory of the draws. `Tools/3ds/gpu_hang_report.py` decodes it |
| `gpu-skip.txt` | What the next start of this build does in another way |
| `gpu-verified.bin` | Kinds of draw this console has completed |
| `gpu-journal.txt`, `gpu-session.txt` | Marks that let the next start find out about a freeze |

A silent transfer is not a draw: the next start avoids transfers within a picture, and a
second one also leaves out off-screen targets
([ADR 0003](decisions/0003-cpu-readbacks-and-transfer-stops.md)). A stop with no explanation
makes every draw run alone for one start. What another build learned is moved to
`gpu-skip-old.txt`.

## Freeze guard

A thread on another core watches the logic ticks (`runtime/freeze_guard_ctru.cpp`). When the
game completes none for 20 seconds (30 while closing), it writes the lower screen, the log
and `freeze.txt` with the place where the game stood.

In a run started by a test receiver, which leaves the folder `sdmc:/3ds/forge.test/out`,
there is a **last resort** as well: that report may itself wait for a lock the stopped thread
holds. Two more threads, made at the start, use kernel and service calls only, never a lock,
the C library or an allocation. When the report or the exit takes too long they write the
result of the run and return to the receiver, so an unattended console never stays stuck.

| When | Limit |
| --- | --- |
| The report begins | 25 s |
| The exit begins | 50 s |
| The run has a time limit | that limit and 30 s |
| A shutdown that cannot finish | at once |

`Tools/3ds/test_freeze_last_resort.py` stops a model of it at every step of the report and
of the exit; `Tools/3ds/check_freeze_last_resort.py` checks that the source makes only the
allowed calls (I-TEST-18). To see it on a console, a test build reads `stall-test.txt` once
at the start: a mode and the seconds to wait.

| Mode | What stops |
| --- | --- |
| `game` | The game thread, inside a tick and holding the lock of the log |
| `game-free` | The same without the lock |
| `loader` | The first thread that reads the disc |
| `exit` | The game thread as the exit begins, holding the lock |

## SD card errors

The game keeps the save and waits for the card; it does not stop.

| Problem | What happens |
| --- | --- |
| The card does not answer | After about a second the lower screen says so and the sound stops. The game goes on by itself when the card is back. The log has `Native disc: a read of N bytes waits for the SD card` |
| A block of `data.twilight` is damaged | The game waits and the lower screen gives the number of the block. Copy the file again |
| A block of a model is damaged | That model is left out and the lower screen names it |
| Damaged music or film | It plays as it is |
| The card comes back with another `data.twilight` | The game waits for the one it started with. Close it and start it again |
| A save cannot be written | The game's own window says so and the save on the card stays as it was. Saving again starts from it |
| The save is missing or cut short | The save before it is loaded, and the lower screen says so |

[Game data](GAME_DATA.md#saves) describes the save files. The host tests fail every SD
call of the saves (`test_save_path.py`), of the disc reads (`test_disc_wait.py`) and of the
models (`test_missing_model.py`), and cut the power before, within and after each write. Do
not test that by taking the card out of a console: every other file on it is at risk too.

## Reporting a problem

[Open an issue](https://github.com/EstebanPdN/twilight-princess-3d/issues/new) with:

- the version, the console model and the region of your disc;
- where you were and the steps that lead to it;
- what you expected and what happened, with a photo if it is something you see.

For a freeze or a wrong picture a dump helps most. It holds memory of the game: say in the
issue that you have one, and share it in private. Keep dumps, saves and game files out of
public issues.

If you built the game yourself, add the commit, the profile with its options, and the
versions of devkitARM, libctru and Citro3D.

## Where the code is

Paths are relative to `Source/platforms/3ds`, tools to `Tools/3ds`.

| Part | Source | Tools |
| --- | --- | --- |
| Developer console, automatic test | `runtime/dev_console.*`, `runtime/zone_table.inc`, `runtime/story_*` | `analyze_tour.py`, `analyze_story.py`, `generate_zone_table.py` |
| Lower screen, dump screen, messages | `runtime/beta_screen.*`, `runtime/title_screen.*`, `native/lower_screen.zst`, `native/dump_screen.zst` | `make_lower_screen_art.py`, `make_dump_screen_art.py` |
| Dumps | `runtime/application_dump*`, `runtime/dump_io.*`, `runtime/measured_dump.hpp` | `verify_application_dump.py`, `measure_report.py`, `gpu_jobs_report.py` |
| Time of each picture | `runtime/frame_telemetry.*`, `runtime/tour_cadence.*` | `analyze_cadence.py`, `report_frame_seconds.py` |
| Improvement switches | `runtime/perf_features.hpp` | |
| GPU guard | `runtime/gpu_canary*`, `runtime/gpu_sync_ctru.cpp`, `runtime/ctru_gxqueue.c` | `gpu_hang_report.py`, `pica_list_decode.py` |
| Writes that survive a power cut | `runtime/durable_file*` | |
| Reads that wait for the card | `runtime/disc_wait.cpp` | |
| Models left out | `native/game_draw.cpp`, `runtime/left_out_models.hpp` | |
| Sound capture | `runtime/audio_control.*`, `runtime/audio_ndsp.cpp` | `analyze_audio_pcm.py` |
| Emulator | | `run_azahar_smoke.py`, `azahar_debug.py`, `azahar_run_report.py` |
