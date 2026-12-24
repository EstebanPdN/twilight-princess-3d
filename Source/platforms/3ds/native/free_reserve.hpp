#pragma once
#include <cstdint>
namespace dusk::pica {
// Round up in bytes. A partial byte cannot be offered to a caller.
inline constexpr unsigned freePercent=30;
constexpr unsigned freeReserve(unsigned bytes){
    return unsigned((std::uint64_t(bytes)*freePercent+99u)/100u);
}
}
