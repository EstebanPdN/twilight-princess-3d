# Architecture

The game is the original one: the reconstructed code of *Twilight Princess* under
`Source/src`, `Source/include` and `Source/libs`, as [Dusklight](UPSTREAM.md)
prepared it for other machines. This port adds what a New Nintendo 3DS needs
around it, almost all of it in `Source/platforms/3ds`:

- **`runtime/`** gives the game what the GameCube's system gave it: threads,
  clock, memory, disc, controller, sound output and memory card.
- **`native/`** draws the game on the PICA200, the GPU of the 3DS. It never sees a
  GameCube drawing command.
- **`Tools/3ds/`** converts the player's disc on a computer, once, into
  `data.twilight`.

```mermaid
flowchart LR
    ISO["Your disc image"] --> Conv["Converter (computer)"]
    Conv --> Data["data.twilight (SD card)"]
    Data --> Disc["Disc and archives"]
    Data --> Models["Ready models, images and looks"]
    Disc --> Game["Original game logic"]
    Pad["Buttons, sticks, gyroscope"] --> Game
    Game -->|"draw records"| Queue["Draw queue"]
    Queue --> Renderer["Native renderer"]
    Models --> Renderer
    Renderer --> GPU["PICA200"]
    Game --> Mixer["Original sound mixer"] --> DSP["NDSP"]
    Game --> Card["Save (GCI file)"]
```

## What happens in a picture

1. `main.cpp` reads the pad once and gives it to the game (`runtime/pad_native.cpp`).
2. The game runs its logic at the original 30 ticks a second. When a picture took
   longer than a tick, the next one runs two, so the game keeps its real speed
   (`runtime/logic_pace.hpp`).
3. The game's own painter walks its draw lists. Where the original wrote GX
   commands, the port writes **draw records**: which ready mesh, which material,
   and the matrices, colours, lights and fog of this moment
   (`native/game_draw_api.hpp`).
4. A thread on another core takes the records in order and writes the PICA's
   command lists (`runtime/native_queue.hpp`, `native/renderer.cpp`). The game
   thread goes on with the next logic tick meanwhile.
5. The picture is shown at the second retrace, for 30 pictures a second.

## Cores and threads

| Core | Work |
| --- | --- |
| 0 | The game: logic, draw lists, records. Also the readers of the SD card, which sleep nearly always |
| 1 | The console's own system. The game only keeps a small watchdog there, in test builds |
| 2 | The draw queue: records to command lists |
| 3 | The sound mixer; below it, the particles of the dark mist (`runtime/side_job.hpp`) and the lower screen (`runtime/companion_game.cpp`) |

One rule holds the renderer together: **one thread at a time has the GPU.** The
drawing thread has it by default. The game thread takes it back with a sync
wherever it needs a result or frees something that a queued record reads. The
build checks the rule: `Tools/3ds/audit_shared_state.py` reads the object files,
lists every writable variable that both threads can reach without a sync between
them, and stops the build when one has no written verdict.

## Data

`data.twilight` holds the files of the disc, the models ready for the PICA, and
the banks of images, looks (combiner programs), clouds and grass. It is one file
because the SD card charges for every file opened and every request.
[DATA_FILE_FORMAT.md](../Source/platforms/3ds/runtime/DATA_FILE_FORMAT.md) is its
layout, [Game data](GAME_DATA.md) how to make it.

- `runtime/data_file.*` finds and reads an entry, from any thread, and checks each
  block's sum.
- `runtime/disc.*` and `dvd_provider.*` present the entries to the game as the
  files of its disc.
- `native/model_loader.*` reads the ready models before they are first drawn, so a
  new enemy does not stop the picture.

A model is found by the SHA-256 of its original file, never by its address or
name. A model without usable data is left out and named once in the log; the
game goes on.

## Memory

A New 3DS gives an application 124 MB. `runtime/memory_budget.hpp` divides them
when the program is compiled:

| Part | Size | Holds |
| --- | --- | --- |
| Program | about 20 MB | Code, constants and static data |
| Heap | 75 MiB (74 in the release) | The game's own heaps (38 MiB), the 16 MiB that stand in for the GameCube's audio memory, and the port's tables |
| Linear memory | 29 MiB | What the GPU reads: meshes, textures and command lists; 5 MiB of them for models read ahead |

`Tools/3ds/memory_budget.py` adds the parts up from the finished program and
refuses one that would not fit.

A texture or mesh the GPU may still read is not freed at once: it is retired, and
its memory returns when the GPU has finished the picture that used it.

## Zone transitions

`runtime/scene_transition.*` keeps the curtain closed until a new zone is ready:
nothing is being created, the disc thread has no work, and two pictures in a row
were steady (45 pictures or 4 seconds at most). The original fade then plays in
full. `transition-hold-off.txt` restores the original moment.

## Screens

- **Stereoscopic 3D** (`runtime/stereo.hpp`). With the slider down there is one
  picture and no extra work. Above it, every draw of the top screen is sent a
  second time for the left eye.
- **Lower screen** (`runtime/companion_*`): the map, the items and the collection,
  drawn by a thread of its own from a snapshot of the game.
- **Title movie** (`runtime/movie*`): decoded from the player's disc on two cores.

## Sound, input and saves

- The original mixer runs in software, with its output sent to NDSP
  (`runtime/audio_ndsp.cpp`). The DSP program is the open-source
  [OpenDSP](../Source/platforms/3ds/vendor/opendsp/), so nothing has to be dumped
  from the console.
- `runtime/gyro_aim.*` adds the console's rotation to the aim in the first-person
  modes.
- The save (`runtime/card.cpp`) is the GCI file that Dusklight and Dolphin use. A
  save writes the backup first and then the file, so one of the two is always
  complete.

## When something goes wrong

- `runtime/disc_wait.cpp`: an SD card that does not answer is asked again, with a
  message on the lower screen.
- `runtime/gpu_canary*`: a GPU that stops leaves a record that says which draw it
  was.
- `runtime/freeze_guard*`: a game that stops advancing leaves a report. Only test
  builds may restart the console.

[Diagnostics](DIAGNOSTICS.md) explains the files they write.

## Where the port touches the original code

Changes inside the original files are between `#if defined(DUSK_TARGET_3DS)`
guards, so they can be compared with upstream. The names in their comments:

| Name | Meaning |
| --- | --- |
| `I-PICA-59`, `I-MEM-13`... | A rule in [Invariants](INVARIANTS.md), with the check that watches it |
| `Alpha 21`... | A test build between two betas, in [the history of the test builds](history/TEST_BUILDS.md) |
| `F_SP103`, `D_MN09` room 14 | The game's own names of its stages |
| A/B "name" | A comparison the test build can run on the console ([Diagnostics](DIAGNOSTICS.md)) |
| `something-off.txt` | A file that, put on the SD card, turns that part off ([SD switches](DIAGNOSTICS_REFERENCE.md#sd-switches)) |
