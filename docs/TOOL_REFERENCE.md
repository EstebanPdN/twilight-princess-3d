# Tools

Every script of `Tools/3ds`, by task. Run them from the root of the repository; `--help`
says what each one takes. The tests (`test_*.py`) are in [Testing](TESTING.md).

## Build and package

| Tool | Use |
| --- | --- |
| [`build_public.py`](../Tools/3ds/build_public.py) | Configures and builds the game ([Building](BUILDING.md)) |
| [`run_host_tests.py`](../Tools/3ds/run_host_tests.py) | Runs every test a computer can run ([Testing](TESTING.md)) |
| [`test_public_host.py`](../Tools/3ds/test_public_host.py) | The short set of tests, with sanitizers |
| [`check_publication.py`](../Tools/3ds/check_publication.py) | Tracked files, links of the guides and hash of the DSP firmware |
| [`build_identity.py`](../Tools/3ds/build_identity.py) | The number that identifies a build, the same one the game writes in its log |
| [`package_diagnostic.py`](../Tools/3ds/package_diagnostic.py) | Packs a build as a CIA for a test console |
| [`verify_diagnostic_package.py`](../Tools/3ds/verify_diagnostic_package.py) | Checks the structure and hashes of that CIA |
| [`memory_budget.py`](../Tools/3ds/memory_budget.py) | Memory of the application, worked out from the ELF before it is packed |

## Game data

They read your own disc image. Nothing they write belongs in the repository.

| Tool | Use |
| --- | --- |
| [`data_twilight.py`](../Tools/3ds/data_twilight.py) | Makes `data.twilight`, the one file the game reads ([Game data](GAME_DATA.md)) |
| [`data_twilight_steps.py`](../Tools/3ds/data_twilight_steps.py), [`data_twilight.cpp`](../Tools/3ds/data_twilight.cpp) | Its steps, and the program that writes the file |
| [`compile_native_assets.py`](../Tools/3ds/compile_native_assets.py) | Models to banks for the PICA200 |
| [`compile_native_clouds.py`](../Tools/3ds/compile_native_clouds.py), [`compile_native_foliage.py`](../Tools/3ds/compile_native_foliage.py) | The sky, grass and flowers |
| [`cook_models.py`](../Tools/3ds/cook_models.py), [`cook_models.cpp`](../Tools/3ds/cook_models.cpp), [`model_cook.hpp`](../Tools/3ds/model_cook.hpp) | Banks to models that are ready to draw |
| [`native_mesh_levels.py`](../Tools/3ds/native_mesh_levels.py), `mesh_levels.*`, [`mesh_look.hpp`](../Tools/3ds/mesh_look.hpp), [`mesh_shrink.hpp`](../Tools/3ds/mesh_shrink.hpp) | Fewer triangles for what is far away |
| [`native_image_bank.py`](../Tools/3ds/native_image_bank.py), [`image_bank_build.cpp`](../Tools/3ds/image_bank_build.cpp), [`image_bank_write.hpp`](../Tools/3ds/image_bank_write.hpp) | The bank of images |
| [`native_look_bank.py`](../Tools/3ds/native_look_bank.py), [`native_look_shapes.py`](../Tools/3ds/native_look_shapes.py), [`native_blo_looks.py`](../Tools/3ds/native_blo_looks.py), [`native_flat_programs.py`](../Tools/3ds/native_flat_programs.py) | The bank of looks: 2D screens, effects and particles |
| [`twilight_pack.py`](../Tools/3ds/twilight_pack.py) | Makes `zelda.twilight`, the file of the betas |
| [`model_lod.py`](../Tools/3ds/model_lod.py), `model_lod_*` | Makes `zelda.lod`, the levels of detail of the betas |
| [`pretexture_pack.py`](../Tools/3ds/pretexture_pack.py), `pretexture_*` | Images prepared for the GX renderer |

## Inside the conversion

Modules the tools above use.

| Tool | Use |
| --- | --- |
| [`j3d_native_geometry.py`](../Tools/3ds/j3d_native_geometry.py), [`j3d_native_model.py`](../Tools/3ds/j3d_native_model.py), [`j3d_native_pose.py`](../Tools/3ds/j3d_native_pose.py) | Meshes, model and skeleton of a J3D file |
| [`j3d_material_source.py`](../Tools/3ds/j3d_material_source.py), [`j3d_native_materials.py`](../Tools/3ds/j3d_native_materials.py), [`native_alpha_windows.py`](../Tools/3ds/native_alpha_windows.py), [`native_level_light.py`](../Tools/3ds/native_level_light.py) | Materials, and their fit into the stages of the PICA200 |
| [`j3d_native_textures.py`](../Tools/3ds/j3d_native_textures.py), [`j3d_native_samplers.py`](../Tools/3ds/j3d_native_samplers.py), [`j3d_native_world_mips.py`](../Tools/3ds/j3d_native_world_mips.py), [`native_texture_compression.py`](../Tools/3ds/native_texture_compression.py), [`native_image_pairs.py`](../Tools/3ds/native_image_pairs.py) | Textures, their samplers and smaller levels |
| [`native_mesh_pack.py`](../Tools/3ds/native_mesh_pack.py), [`native_texture_pack.py`](../Tools/3ds/native_texture_pack.py), [`native_material_pack.py`](../Tools/3ds/native_material_pack.py), [`native_pose_pack.py`](../Tools/3ds/native_pose_pack.py), [`native_model_plan.py`](../Tools/3ds/native_model_plan.py), [`native_asset_pack.py`](../Tools/3ds/native_asset_pack.py) | Writers of the bank formats |
| [`native_deform_map.py`](../Tools/3ds/native_deform_map.py), [`native_pattern_map.py`](../Tools/3ds/native_pattern_map.py), [`native_far_places.py`](../Tools/3ds/native_far_places.py), [`native_refraction_mesh.py`](../Tools/3ds/native_refraction_mesh.py) | Faces, changing images, far texture places and refracting surfaces |
| [`native_indirect.py`](../Tools/3ds/native_indirect.py), [`native_water.py`](../Tools/3ds/native_water.py), [`native_barrier.py`](../Tools/3ds/native_barrier.py), [`native_portal.py`](../Tools/3ds/native_portal.py), [`native_splash.py`](../Tools/3ds/native_splash.py), [`native_phase_atlas.py`](../Tools/3ds/native_phase_atlas.py), [`native_cursor.py`](../Tools/3ds/native_cursor.py) | Materials that need a conversion of their own |
| `disc_image.*`, [`compile_native_texture.cpp`](../Tools/3ds/compile_native_texture.cpp) | Disc reader and texture encoder |

## Vertex programs

| Tool | Use |
| --- | --- |
| [`compact_rigid.py`](../Tools/3ds/compact_rigid.py), [`fast_world.py`](../Tools/3ds/fast_world.py), [`point_program.py`](../Tools/3ds/point_program.py), [`distance_program.py`](../Tools/3ds/distance_program.py), [`paired_lights.py`](../Tools/3ds/paired_lights.py), [`caster_program.py`](../Tools/3ds/caster_program.py) | Make the shorter forms of a vertex program for the common cases |
| [`pica_shader_disasm.py`](../Tools/3ds/pica_shader_disasm.py), [`pica_shader_paths.py`](../Tools/3ds/pica_shader_paths.py), [`pica_vertex_interp.py`](../Tools/3ds/pica_vertex_interp.py) | Disassemble a program, follow all its paths, and run it |
| [`vertex_variant_cost.py`](../Tools/3ds/vertex_variant_cost.py) | Instructions for each vertex, path by path |

## Checks of the source and the build

Some run in every build, the others in the tests. The reviewed exceptions of each are in the `*_judged.tsv` next to it.

| Tool | Use |
| --- | --- |
| [`check_pica_shader.py`](../Tools/3ds/check_pica_shader.py) | Every output of a vertex program is written exactly once |
| [`check_ctru_abi.py`](../Tools/3ds/check_ctru_abi.py) | No SDK structure is read with another size of its enums |
| [`check_hot_inlining.py`](../Tools/3ds/check_hot_inlining.py), [`check_hot_tls.py`](../Tools/3ds/check_hot_tls.py) | Nothing slow is left in what runs for each vertex |
| [`check_eh_globals.py`](../Tools/3ds/check_eh_globals.py), [`check_memory_functions.py`](../Tools/3ds/check_memory_functions.py), [`check_svc_access.py`](../Tools/3ds/check_svc_access.py) | Exceptions of each thread, memory functions, system calls the title may use |
| [`audit_shared_state.py`](../Tools/3ds/audit_shared_state.py) | Variables that two threads can reach |
| [`audit_native_engine.py`](../Tools/3ds/audit_native_engine.py), [`audit_pica_game.py`](../Tools/3ds/audit_pica_game.py) | The native renderer does not link the GX one |
| [`check_diagnostics_off.py`](../Tools/3ds/check_diagnostics_off.py), [`check_feature_switch_sites.py`](../Tools/3ds/check_feature_switch_sites.py), [`check_learned_strikes.py`](../Tools/3ds/check_learned_strikes.py) | Diagnostics and switches change nothing in the public build |
| [`check_original_only_sites.py`](../Tools/3ds/check_original_only_sites.py), [`check_hidden_statements.py`](../Tools/3ds/check_hidden_statements.py), [`check_save_layout.py`](../Tools/3ds/check_save_layout.py), [`check_logic_rows.py`](../Tools/3ds/check_logic_rows.py) | Original code is kept, and the save has its layout |
| [`check_pace_threads_sources.py`](../Tools/3ds/check_pace_threads_sources.py), [`check_jkr_list_locks.py`](../Tools/3ds/check_jkr_list_locks.py), [`check_sd_writer_sites.py`](../Tools/3ds/check_sd_writer_sites.py), [`check_freeze_last_resort.py`](../Tools/3ds/check_freeze_last_resort.py) | Rules of threads, locks and SD writes |
| [`check_hud_glyph_runs.py`](../Tools/3ds/check_hud_glyph_runs.py), [`check_native_stride.py`](../Tools/3ds/check_native_stride.py), [`check_story_demo_banks.py`](../Tools/3ds/check_story_demo_banks.py), [`verify_gpu_queue_gate.py`](../Tools/3ds/verify_gpu_queue_gate.py) | Text of the HUD, vertex layout, scenes of the story, GPU queue |

## Dumps and tests from a console

[Diagnostics](DIAGNOSTICS.md) explains the files they read.

| Tool | Use |
| --- | --- |
| [`verify_application_dump.py`](../Tools/3ds/verify_application_dump.py) | Checks and unpacks a dump |
| [`measure_report.py`](../Tools/3ds/measure_report.py) | Where the time of a picture goes |
| [`gpu_jobs_report.py`](../Tools/3ds/gpu_jobs_report.py), [`mip_register_check.py`](../Tools/3ds/mip_register_check.py) | Time of each draw on the GPU, and the texture levels it read |
| [`gpu_hang_report.py`](../Tools/3ds/gpu_hang_report.py), [`pica_list_decode.py`](../Tools/3ds/pica_list_decode.py) | Reads the record of a stopped GPU, and any command list |
| [`analyze_tour.py`](../Tools/3ds/analyze_tour.py), [`analyze_story.py`](../Tools/3ds/analyze_story.py), [`analyze_cadence.py`](../Tools/3ds/analyze_cadence.py), [`stereo_budget.py`](../Tools/3ds/stereo_budget.py), [`report_frame_seconds.py`](../Tools/3ds/report_frame_seconds.py) | Results and speed of the automatic test |
| [`analyze_gpu_lists.py`](../Tools/3ds/analyze_gpu_lists.py), [`analyze_texture_dump.py`](../Tools/3ds/analyze_texture_dump.py), [`analyze_depth_audit.py`](../Tools/3ds/analyze_depth_audit.py), [`analyze_audio_pcm.py`](../Tools/3ds/analyze_audio_pcm.py), [`capture_to_png.py`](../Tools/3ds/capture_to_png.py) | Command lists, textures, depth, sound and pictures of a run |
| [`memory_audit.py`](../Tools/3ds/memory_audit.py), [`memory_census.py`](../Tools/3ds/memory_census.py) | What a run used of its memory |
| [`tev_probe.py`](../Tools/3ds/tev_probe.py) | What the colour stages of a real console do with a program |
| [`generate_zone_table.py`](../Tools/3ds/generate_zone_table.py), [`list_stage_spawns.py`](../Tools/3ds/list_stage_spawns.py), [`list_room_actors.py`](../Tools/3ds/list_room_actors.py) | Places, start points and actors of the disc, to plan a test |

## Emulator

| Tool | Use |
| --- | --- |
| [`run_azahar_smoke.py`](../Tools/3ds/run_azahar_smoke.py), [`azahar_run_report.py`](../Tools/3ds/azahar_run_report.py) | Start a build in Azahar for a bounded time and judge the result |
| [`azahar_debug.py`](../Tools/3ds/azahar_debug.py), [`gdb_sampler.py`](../Tools/3ds/gdb_sampler.py), [`compare_native_profiles.py`](../Tools/3ds/compare_native_profiles.py) | Inspect and sample a running game through its debugger |
| [`build_color_lookup_probe.py`](../Tools/3ds/build_color_lookup_probe.py) | A small program without game data that checks colour tables on the GPU |

## Art of the port

| Tool | Use |
| --- | --- |
| [`make_lower_screen_art.py`](../Tools/3ds/make_lower_screen_art.py), [`make_dump_screen_art.py`](../Tools/3ds/make_dump_screen_art.py), [`make_title_words_art.py`](../Tools/3ds/make_title_words_art.py) | Pictures of the lower screen and the words of the title |
| `companion_preview*` | The lower screen, drawn on a computer by the code the console runs |
| [`banner`](../Tools/3ds/banner) | The 3D banner of the HOME Menu |

## Surveys

They answered a question about the disc once and can answer it again.

| Tool | Use |
| --- | --- |
| [`model_prep.py`](../Tools/3ds/model_prep.py), `model_prep_*`, [`model_ranges.py`](../Tools/3ds/model_ranges.py) | What preparing the models beforehand saves |
| [`mip_inventory.py`](../Tools/3ds/mip_inventory.py), [`mip_inventory.cpp`](../Tools/3ds/mip_inventory.cpp) | Textures without smaller levels |
| [`survey_material_refusals.py`](../Tools/3ds/survey_material_refusals.py) | Materials the GX renderer cannot draw |
| `texture_lab_*` | Quality of the texture formats |
| `inspect_native_*.cpp`, [`read_data_twilight.cpp`](../Tools/3ds/read_data_twilight.cpp), [`decode_snapshot_texture.cpp`](../Tools/3ds/decode_snapshot_texture.cpp) | Print what a bank, `data.twilight` or a dumped texture holds |
