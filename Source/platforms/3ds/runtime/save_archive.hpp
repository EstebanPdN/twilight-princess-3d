#pragma once
#include <cstdint>
#include <vector>

namespace dusk::native::archive {
// Each mounted GCI has its own directory. The ten numbered exports are never
// rotated by a normal save. Slot zero is an inbox, not a writable backup.
constexpr int active = -1, inbox = 0, count = 10;
struct Snapshot {
    std::vector<unsigned char> data;
    std::uint32_t time = 0;
};
Snapshot read(int slot);
int create(const Snapshot& current); // first free slot, zero on failure
bool erase(int slot, const Snapshot& preview);
bool acceptsImports();
}
