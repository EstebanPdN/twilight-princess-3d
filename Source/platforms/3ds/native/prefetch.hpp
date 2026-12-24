#pragma once
#include "game_source.hpp"
#include <array>
#include <cstdint>

namespace dusk::pica::prefetch {
// Selection is a hint only. The actual read uses all 32 bytes from the
// live model, and admission still verifies the entire pack and its source.
constexpr std::array<std::uint64_t,6> lateModels{
    0x74e9e07d0c6304efULL, // lock cursor
    0x17f7bbf6c80343a4ULL, // fr
    0x69a68d2d0a99f399ULL, // cf
    0xca986d3aeb99cb9aULL, // al_kantera
    0xaf16a1107ecdf830ULL, // tks
    0x22f5db5d3608c0c0ULL  // t_lock_normal
};
constexpr unsigned capacity=3, maxBytes=320u<<10, lifetime=360;
constexpr bool candidate(const SourceIdentity& source) {
    if (!source.bytes) return false;
    std::uint64_t key{};
    for (unsigned i=0;i<8;++i) key=(key<<8)|source.sha256[i];
    for (auto known:lateModels) if (key==known) return true;
    return false;
}
#if defined(__3DS__)
void hint(const SourceIdentity&);
#endif
}
