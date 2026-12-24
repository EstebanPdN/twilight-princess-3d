# Native PICA200 renderer

This library draws *Twilight Princess 3D* v1.0. It takes meshes, images and
materials that were converted on a computer, plus the values the game changes
while it runs, and writes PICA200 command lists. It has no GameCube command
interpreter, no register bank and no material translation. The CPU transforms no
vertices.

The [renderer guide](../../../../docs/NATIVE_RENDERER.md) explains how it works
from the disc to the screen. This page is the map of the folder and the rules for
changing it.

Build only this library, after configuring a game build
([Building](../../../../docs/BUILDING.md)):

```sh
cmake --build Build/public-game --target dusk_pica_engine --parallel 4
```

It is compiled with strict warnings, without C++ exceptions or RTTI.

## File map

| Responsibility | Files |
| --- | --- |
| The interface the game calls | `game_draw_api.hpp`, `game_draw.*` |
| Drawing side: resources, state, submission | `renderer.*`, `pica_direct.hpp` (command words), `contracts.*` (every structure that crosses into it) |
| Which ready model belongs to a game model | `game_source.*`, `game_assets.*`, `asset_pack.*`, `stage_key.hpp`, `instance_hints.hpp`, `entrance_models.hpp`, `transition_trim.hpp`, `game_setup.hpp` |
| A model and its parts | `model.*`, `model_plan.*`, `cooked_model.*`, `scene.*`, `shape_material.hpp` |
| Reading models before they are drawn | `model_loader.*`, `model_queue.*`, `model_requests.*`, `model_ranges.hpp`, `prefetch.hpp`, `warm_banks.hpp` |
| Banks of the converter | `pack.*` (meshes), `texture_pack.*`, `material_pack.*`, `image_bank.*`, `look_bank.*`, `image_pack.*`, `image_cache.*`, `bank_bytes.hpp` |
| Materials and combiners | `source_material.*`, `signed_sum.hpp`, `flat_programs.*`, `channel_default.hpp`, `color_lookup.hpp`, `solid_shapes.hpp`, `fast_world.hpp` |
| Bones and matrices | `pose.*`, `joint_table.hpp`, `joint_reuse.hpp`, `queued_normals.hpp`, `packed_uniforms.hpp` |
| Light and fog | `light_rows.hpp`, `light_bound.hpp`, `actor_lights.hpp`, `actor_fog.hpp`, `face_light.hpp`, `fog_mode.hpp` |
| Leaving out what cannot be seen | `mesh_visibility.hpp`, `spatial_visibility.hpp`, `temporal_visibility.hpp`, `vertex_visibility.hpp`, `split_bounds.hpp`, `edge_planes.hpp`, `shape_bounds.hpp`, `orientation_bounds.hpp`, `image_reach.hpp` |
| Fewer triangles for what is small | `level_map.*`, `level_choice.hpp`, `distance_detail.hpp`, `strip_draw.hpp` |
| Eyes, faces, moving water, warps | `pattern_map.*`, `face_patterns.hpp`, `face_source.hpp`, `deform_map.*`, `vertex_warp.hpp`, `warp_run.hpp`, `normal_coordinates.hpp` |
| 2D panes, particles, weather, grass, clouds, lines, cloth | `quad_batch.*`, `particle_batch.hpp`, `particle_twins.hpp`, `projected_particle.hpp`, `billboards.hpp`, `billboard_axis.hpp`, `foliage.*`, `sky.*`, `lines.hpp`, `cloth_list.hpp`, `chain_draw.hpp`, `snapshot_layout.hpp` |
| Copies in video memory | `video_images.hpp`, `mesh_choice.hpp`, `free_reserve.hpp`, `zero_uv.hpp` |
| Camera | `camera.*` |
| Measurements, in test builds only | `model_profile.hpp`, `light_history.hpp`, `ordon_entrance.hpp` |
| Vertex programs | `*.v.pica` |

## Formats and contracts

Each format has its page, with every field and what the reader refuses.

| Page | About |
| --- | --- |
| [COOKED_MODEL_FORMAT](COOKED_MODEL_FORMAT.md) | A model as the game loads it from `data.twilight` |
| [ASSET_PACK_FORMAT](ASSET_PACK_FORMAT.md) | The banks of one model and the identity of its original |
| [PACK_FORMAT](PACK_FORMAT.md) | Meshes |
| [TEXTURE_PACK_FORMAT](TEXTURE_PACK_FORMAT.md) | Textures |
| [MATERIAL_PACK_FORMAT](MATERIAL_PACK_FORMAT.md) | Materials |
| [MODEL_PLAN_FORMAT](MODEL_PLAN_FORMAT.md) | Which parts a model has and what each one needs |
| [LEVEL_MAP_FORMAT](LEVEL_MAP_FORMAT.md) | Lists of fewer triangles |
| [PATTERN_MAP_FORMAT](PATTERN_MAP_FORMAT.md) | Images that change: eyes and mouths |
| [DEFORM_MAP_FORMAT](DEFORM_MAP_FORMAT.md) | Faces the game reshapes |
| [IMAGE_BANK_FORMAT](IMAGE_BANK_FORMAT.md) | Images of panes, effects and particles |
| [LOOK_BANK_FORMAT](LOOK_BANK_FORMAT.md) | Combiner programs of panes, effects and particles |
| [GAME_DRAW_CONTRACT](GAME_DRAW_CONTRACT.md) | How the game's packets become draws |
| [MODEL_CONTRACT](MODEL_CONTRACT.md) | Who owns a model, and until when |
| [SCENE_CONTRACT](SCENE_CONTRACT.md) | Drawing parts of several models in a given order |
| [POSE_CONTRACT](POSE_CONTRACT.md) | Bones to matrices |

## Rules

- **One thread has the renderer at a time.** Workers may prepare plain data. Only
  the thread that holds the GPU may call `Renderer`, `QuadBatch` or `Model`.
- **Nothing is freed while the GPU may read it.** Releasing a resource ends its
  handle at once. The memory returns when the picture that used it has ended.
- **Nothing is left out in silence.** A draw that cannot be made is refused with
  its reason, counted, and named once in the log.
- **Each output of a vertex program is written exactly once.** The PICA of a real
  console stops otherwise; an emulator does not. `Tools/3ds/check_pica_shader.py`
  checks it in every build.
- **Order is kept.** Transparent geometry is drawn in the order of the original.
- **Every shortcut that changes the picture has a switch**, so it can be compared
  with the exact way.

The end of a session is ordered too: end the frame, let the queue finish, destroy
the Citro3D context, and only then call `releaseAfterContextDestroyed()`.

## Tests

`Tools/3ds/test_native_*.py` compile this folder on a computer with stand-ins for
Citro3D and check results, limits, refusals and lifetimes under the address and
undefined-behaviour sanitizers. The vertex programs run in an interpreter of
their instructions. None of this shows a PICA's precision or speed: that takes a
console. [Testing](../../../../docs/TESTING.md) lists the commands.
