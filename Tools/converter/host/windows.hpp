// What the converter's programs use of POSIX and Windows does not have. twilight_tools.py
// puts it before every unit of a Windows build; no source of the game knows of it.
#pragma once
// Before the library's own headers, which take it from here. free() takes it back; 16 bytes
// is what malloc() gives and all that these programs' instructions need.
extern "C" inline void* aligned_alloc(__SIZE_TYPE__, __SIZE_TYPE__ bytes) { return __builtin_malloc(bytes); }
#include <cstdlib>
#include <fcntl.h>
#include <sys/types.h>

// Every file that they open this way is binary.
#undef O_RDONLY
#define O_RDONLY (_O_RDONLY | _O_BINARY)

// windows.cpp
ssize_t pread(int file, void* out, std::size_t bytes, long long offset);
int posix_memalign(void** out, std::size_t alignment, std::size_t bytes); // free() takes it back
