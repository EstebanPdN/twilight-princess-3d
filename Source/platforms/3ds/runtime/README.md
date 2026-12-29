# Runtime

What the original engine expects from its console, made for the 3DS: threads, disc, sound,
input, saves, time and memory; and what the port adds, such as the lower screen and the
diagnostics. The renderer is in [`native/`](../native/README.md).

A file `name.cpp` can usually be built on a computer. `name_ctru.cpp` has the part that
calls the console's services, so a test can put something else in its place.

## The console

| Responsibility | Files |
| --- | --- |
| Start of the game and its main loop | `game_startup`, `bootstrap`, `archive_bootstrap`, `boot_stage` |
| `data.twilight` and disc files | `data_file`, `data_contiguous`, `disc`, `disc_reader`, `disc_read_ahead`, `disc_wait`, `dvd_provider` ([format](DATA_FILE_FORMAT.md)) |
| Buttons, sticks, gyroscope | `pad_*`, `gyro_aim*` |
| Sound | `audio_ndsp`, `audio_control`, `aram`, `jas_critical_section` |
| Saves | `card`, `save_archive`, `save_editor`, `save_tools`, `save_repair`, `durable_file*` |
| Threads and cores | `os_thread`, `os_sync`, `thread_backend*`, `primitives*`, `side_job*`, `core_probe*` |
| Time and pace | `os_time`, `clock`, `logic_pace`, `game_clock_native`, `refresh_lock`, `video_*` |
| Memory | `os_arena`, `native_heap_partition`, `memory_budget`, `memory_peaks*`, `linear_heap_ctru` |
| Limits of the console's SDK | `ctru_abi` ([size of enums](../../../../docs/decisions/0002-int-sized-enums.md)), `eh_globals`, `memory_arm.S` |

## The picture

| Responsibility | Files |
| --- | --- |
| Queue between the game and the drawing thread | `native_queue*` |
| Frame, copies of it and full-screen effects | `native_framebuffer*`, `native_screen_pass_ctru`, `native_bloom`, `native_depth_of_field` |
| Both eyes | `stereo*` |
| Lower screen | `companion_*`, `lower_canvas`, `map_base`, `map_span`, `beta_screen`, `title_screen` |
| Curtain between two places | `scene_transition`, `entry_window` |
| Title film | `movie*` |
| The GX renderer of the betas | `gx_*`, `texture_*`, `font_*`, `screen_*`, `hud_tape*`, `fused_color*` ([guide](../../../../docs/GX_RENDERER.md)) |

## When something goes wrong

| Responsibility | Files |
| --- | --- |
| A GPU that stops | `gpu_canary*`, `gpu_sync*`, `ctru_gxqueue` |
| A game that freezes | `freeze_guard*`, `last_resort` |
| Dumps | `application_dump*`, `dump_io`, `packed_dump_*`, `measured_dump` |
| Test build: console, automatic test, measurements | `dev_console`, `zone_table.inc`, `story_*`, `tour_*`, `frame_telemetry`, `profile*` |
| Models left out of the picture | `left_out_models` |

The picture is read back with the processor and not with a transfer of the GPU
([why](../../../../docs/decisions/0003-cpu-readbacks-and-transfer-stops.md)).

Each header says who owns the data, which thread may call it and what happens when it
fails. Keep that true when you change one.
