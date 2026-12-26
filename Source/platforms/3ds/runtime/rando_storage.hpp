#pragma once

#include "../native/game_source.hpp"
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace dusk::rando::storage {
inline constexpr char root[] = "sdmc:/3ds/zeldatp/randomizer";
inline constexpr char active[] = "sdmc:/3ds/zeldatp/randomizer/active.txt";
inline constexpr size_t maxBytes = 1u << 20;
// High bit of the little-endian name length. Covered by the run ID so a
// menu preference or deleting a sidecar can never unprotect an existing run.
inline constexpr std::uint16_t raceBit = 0x8000;
using Bytes = std::vector<std::uint8_t>;

inline bool validId(std::string_view id) {
    return id.size() == 16 && id.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

inline std::string identity(const Bytes& data) {
    const auto digest = pica::sha256(std::as_bytes(std::span(data)));
    constexpr char digits[] = "0123456789abcdef";
    std::string id;
    id.reserve(16);
    for (unsigned i = 0; i < 8; ++i) {
        id += digits[digest[i] >> 4];
        id += digits[digest[i] & 15];
    }
    return id;
}

inline std::string selected() {
    char buf[18];
    auto* f = std::fopen(active, "rb");
    if (!f) return {};
    const auto n = std::fread(buf, 1, sizeof(buf), f);
    const bool ok = !std::ferror(f) && n == 17 && buf[16] == '\n';
    std::fclose(f);
    const std::string_view id(buf, 16);
    return ok && validId(id) ? std::string(id) : std::string();
}

inline std::string path(const std::string& id) { return std::string(root) + '/' + id + "/run.bin"; }

// Freeze the run before the card mounts. A missing, partial or mismatched
// run must never access a different seed's card (or a vanilla one).
inline bool load(const std::string& id, Bytes& out) {
    if (!validId(id)) return false;
    auto* f = std::fopen(path(id).c_str(), "rb");
    if (!f) return false;
    const auto size = std::fseek(f, 0, SEEK_END) == 0 ? std::ftell(f) : -1L;
    bool ok = size > 0 && size <= long(maxBytes) && std::fseek(f, 0, SEEK_SET) == 0;
    if (ok) {
        out.resize(size);
        ok = std::fread(out.data(), 1, out.size(), f) == out.size() && !std::ferror(f);
    }
    std::fclose(f);
    return ok && identity(out) == id;
}
} // namespace dusk::rando::storage
