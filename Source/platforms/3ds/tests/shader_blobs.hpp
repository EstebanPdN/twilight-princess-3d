#pragma once
// The renderer's shader programs for a host test that draws nothing: a byte
// each, which the stand-in for Citro3D takes as the program's kind.
#define BLOB(name, type) \
    alignas(4) extern const unsigned char name[] = {type}; \
    extern const unsigned int name##_size = 1;
BLOB(native_scene_shader, 0)
BLOB(native_short_rigid_shader, 1)
BLOB(native_scene_uv_shader, 2)
BLOB(native_short_rigid_uv_shader, 3)
BLOB(native_points_projective_shader, 4)
#if defined(DUSK_GAME_DIAGNOSTICS)
BLOB(native_scene_rigid_shader, 1)
BLOB(native_scene_rigid_uv_shader, 3)
BLOB(native_scene_projective_shader, 4)
BLOB(native_scene_rigid_projective_shader, 5)
BLOB(native_points_rigid_projective_shader, 5)
BLOB(native_short_rigid_projective_shader, 5)
BLOB(native_distance_projective_shader, 11)
BLOB(native_distance_rigid_projective_shader, 12)
BLOB(native_mask_weighted_shader, 13)
BLOB(native_mask_rigid_shader, 14)
BLOB(native_paired_projective_shader, 15)
BLOB(native_paired_rigid_projective_shader, 16)
BLOB(native_fast_rigid_projective_shader, 17)
BLOB(native_billboard_shader, 18)
BLOB(native_fogtable_rigid_projective_shader, 19)
BLOB(native_eachlight_rigid_projective_shader, 20)
#else
BLOB(native_fast_rigid_projective_shader, 5)
BLOB(native_billboard_shader, 6)
#endif
