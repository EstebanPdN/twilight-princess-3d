#pragma once

#include <cstdint>

// The fixed parts of the New 3DS application region (124 MB mode: 130,023,424
// bytes). The kernel hands all of them out before main: load image + libc
// heap + linear heap + header stack + one page. What one part gives up, the
// load image (code, .data, .bss) or another part can take; Tools/3ds/
// memory_budget.py computes the sum from the ELF and the packager refuses an
// image that leaves less than 256 KiB of the region free.
//
// Sized from the automatic test's 110-zone plan (the "[memory peaks]" section
// of a zone report and of a dump gives the same figures for any run).
namespace dusk::native::budget {
inline constexpr std::uint32_t MiB = 1024 * 1024;

// Added to the original J2D heap (500 KiB): cycle 1/2 console reports used
// up to 408 KiB of it (zones 248 and 158), 18 % free; with 128 KiB more the
// same peak leaves 36 % free. The game arena grows by the same bytes, so the
// System/Zelda heap keeps its size (m_Do_machine.cpp). Funded
// by the 1.84 MB the load image gave up (lazy capture storage).
inline constexpr std::uint32_t j2dExtraBytes = 128 * 1024;

// The 2026-12 console sweep's lowest sampled Zelda free was 10,620,332
// bytes. The full 2 MiB reduction lands in this heap, leaving about 8 MiB
// sampled free. The default split still leaves at least 16 MiB in System.
// Plus the J2D heap's extra bytes above.
inline constexpr std::uint32_t gameArenaBytes = 38 * MiB + j2dExtraBytes;

// Compare two fixed splits in the same application region. The alternative
// returns 3 MiB to libc and 1 MiB to Archive from the Game reservation.
// Both keep the final System, J2D, ARAM and linear reservations unchanged.
enum class Split { normal, control, balanced };
#if defined(DUSK_GAME_DIAGNOSTICS)
inline Split startupSplit=Split::normal; // Set once before arena creation.
#else
inline constexpr Split startupSplit=Split::normal;
#endif
constexpr std::uint32_t arenaFor(Split s){return gameArenaBytes-(s==Split::balanced?3*MiB:0);}
constexpr std::uint32_t gameFor(Split s){return (s==Split::balanced?8u:12u)*MiB;}
constexpr std::uint32_t archiveExtra(Split s){return s==Split::balanced?MiB:0;}
static_assert(gameFor(Split::control)-gameFor(Split::balanced)==
              arenaFor(Split::control)-arenaFor(Split::balanced)+archiveExtra(Split::balanced));

// The libc heap: the game arena, the 16 MiB ARAM stand-in, and every native
// allocation (8.5 MB at zone 102; the break peaked 28.7 MB above the arena).
// libctru carves the main thread's stack (__stacksize__) from its start.
// Shrink the reservation with the arena to preserve headroom for native
// allocations outside it, including the fixed ARAM stand-in.
// 74 MiB before: 1 MiB more pays the J2D bytes of the arena
// (128 KiB) and the capture storage now allocated at the first capture
// instead of in the load image (benchmark_capture.hpp, up to 1.8 MB, test
// sessions only); cycle 2 console reports had 0.9 MB never claimed at worst
// (zone 175).
// DUSK_PGO=generate (runtime/pgo.hpp, test builds only): the counting build's
// load image is about 8 MiB larger (counters, their tables, longer code); it
// takes 2 MiB here and 6 from the linear heap below, which the rooms of a
// counting run leave free (never claimed 4.5 MB, linear free 14 MB there).
// DUSK_PGO=use: the profile-guided image is about 1.3 MB longer (hot loops
// unrolled and peeled, hot calls inlined); 1 MiB of it comes from here.
#if defined(DUSK_PGO_GENERATE)
inline constexpr std::uint32_t libcHeapBytes = 73 * MiB;
#elif defined(DUSK_PGO_USE)
inline constexpr std::uint32_t libcHeapBytes = 74 * MiB;
#elif defined(DUSK_RANDO_INTEGRATED)
// The in-game generator runs after the arena and ARAM are committed. The
// ordinary 24 MiB linear heap stays; the generator takes the unused tail of
// the application region and the optional cutscene prefetch. Keep at least
// 256 KiB of the region free (the packager's reserve).
inline constexpr std::uint32_t libcHeapBytes = 79 * MiB;
#else
inline constexpr std::uint32_t libcHeapBytes = 75 * MiB;
#endif

// GPU-visible memory: textures, vertex pools, command lists, frame copies.
// The tightest budget: the sweep's info.txt recorded as little as 886,752
// bytes free, and world texture levels are refused under 1.5 MB free.
// 20 MiB until Alpha 26; the 2 MiB added are
// the 2 MiB by which the static geometry pool below grew.
// 22 MiB before: console peaks 16,899 KB (cycle 1, zone 321)
// and 16,303 KB (cycle 2, zone 143) left 25-28 % free; 24 MiB leaves 31-34 %.
// Paid by the load image's 1.84 MB (bytes freed, not moved).
// Models read ahead of their first draw (native/model_loader.hpp) have
// readAheadBytes of their own on top: ordinary play keeps its 24 MiB. 5 MiB
// hold all the models of 80 of the game's 85 cutscene archives, as the GPU
// reads them (median 1.78 MB, largest 10.3; more come while there is room).
// Paid by the region's 7 MB that nothing used. A sixth would hold two more
// archives and leave no room for the function profiler's image.
#if defined(DUSK_PGO_GENERATE)
inline constexpr std::uint32_t readAheadBytes = 0;
inline constexpr std::uint32_t linearHeapBytes = 18 * MiB;
#else
#if defined(DUSK_RANDO_INTEGRATED)
// The in-game generator runs from the libc heap while the game is at file
// select; all optional model prefetch is given to it (the ordinary 24 MiB
// linear budget is unchanged).
inline constexpr std::uint32_t readAheadBytes = 0;
#else
inline constexpr std::uint32_t readAheadBytes = 5 * MiB;
#endif
inline constexpr std::uint32_t linearHeapBytes = 24 * MiB + readAheadBytes;
#endif

// Decoded vertices of unmodified models, bound by the GPU where they lie
// (linear memory). Full means: empty it and decode the scene again.
// 4 MiB until 2026-12-09: the console peak over 55 zone reports was 2.08 MB
// with no reset, so 3 MiB keeps 30 % free and gives 1 MiB back to linear.
inline constexpr std::uint32_t staticGeometryBytes = 3 * MiB;

inline constexpr std::uint32_t mainStackBytes = 256 * 1024;

static_assert(gameArenaBytes + 16 * MiB + mainStackBytes < libcHeapBytes);
}
