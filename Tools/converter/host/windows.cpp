#include "windows.hpp"
#include <io.h>
#include <cstdint>
#include <vector>
#include <windows.h>

ssize_t pread(int file, void* out, std::size_t bytes, long long offset) {
    OVERLAPPED at{};
    at.Offset = static_cast<DWORD>(offset);
    at.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD done = 0;
    if (!ReadFile(reinterpret_cast<HANDLE>(_get_osfhandle(file)), out, static_cast<DWORD>(bytes), &done, &at)) return GetLastError() == ERROR_HANDLE_EOF ? 0 : -1;
    return static_cast<ssize_t>(done);
}

int posix_memalign(void** out, std::size_t alignment, std::size_t bytes) {
    // free() knows only what malloc() gave: ask until a block lies right, each time for a little more.
    std::vector<void*> others;
    *out = nullptr;
    for (std::size_t more = 0; more < 4096 && !*out; ++more) {
        void* block = std::malloc(bytes + more * 16);
        if (!block) break;
        if (reinterpret_cast<std::uintptr_t>(block) % alignment) others.push_back(block);
        else *out = block;
    }
    for (void* block : others) std::free(block);
    return !*out;
}
