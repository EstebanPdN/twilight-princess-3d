#pragma once

#include <dolphin/mtx.h>

#include <cstdint>
#include <memory>

#ifdef __cplusplus
namespace dusk::interp {

void begin_record();
void end_record();
void begin_sim_tick();
uint64_t sim_tick_seq();
void begin_frame(float step);
float get_interpolation_step();

void request_presentation_sync();
bool presentation_sync_active();

#if defined(DUSK_TARGET_3DS)
// The 3DS draws each tick's own pose and keeps no history of matrices: these
// answers are fixed, and a call for every joint of every model must cost nothing.
inline bool is_enabled() { return false; }
#else
bool is_enabled();
#endif

bool should_capture();

#if defined(DUSK_TARGET_3DS)
inline void record_final_mtx(Mtx, const void*) {}
inline void record_final_mtx(Mtx) {}
inline void forget_mtx(const void*) {}
inline bool lookup_replacement(const void*, Mtx) { return false; }
inline bool lookup_concat_replacement(const void*, const void*, Mtx) { return false; }
#else
void record_final_mtx(Mtx m, const void* key);
void record_final_mtx(Mtx m);

void forget_mtx(const void* key);

bool lookup_replacement(const void* key, Mtx out);
bool lookup_concat_replacement(const void* lhs, const void* rhs, Mtx out);
#endif

void begin_presentation(float step);
void end_presentation();
#if defined(DUSK_TARGET_3DS)
inline bool is_presentation_active() { return false; }
#else
bool is_presentation_active();
#endif

typedef void (*InterpolationCallBack)(void* pUserWork);
void add_interpolation_callback(InterpolationCallBack pCallBack, void* pUserWork);
void add_interpolation_callback(InterpolationCallBack pCallBack, void* pUserWork, std::shared_ptr<void> owner);

}  // namespace dusk::interp
#endif
