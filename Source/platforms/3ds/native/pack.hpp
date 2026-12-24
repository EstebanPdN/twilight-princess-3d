#pragma once
#include "contracts.hpp"
namespace dusk::pica {
constexpr unsigned motionPhases(unsigned width){return !width?0:width==32?128:1024;}
enum class PackError {none,header,bounds,layout,checksum,missing,allocation};
struct MeshView {
    std::uint32_t id{};
    std::span<const std::byte> vertices{},indices{},motion{};
    unsigned motionWidth{};
};
std::uint32_t crc32(std::span<const std::byte>,std::span<const std::byte> second={});
// One sampler as a plan and a pattern map store it (native_model_plan.py sampler_bytes).
constexpr unsigned samplerBytes=12;
bool readSampler(std::span<const std::byte> b,Sampler& out);
// Borrowed native mesh pack. No allocation, vertex casts, decompression or
// command translation. Caller retains file bytes until the chosen mesh uploads.
class MeshPack {
public:
    static PackError open(std::span<const std::byte>,MeshPack&);
    PackError mesh(std::uint32_t id,MeshView&)const;
    unsigned size()const{return count;}
private:
    struct Entry{std::uint32_t id{},vertexOffset{},indexOffset{},vertexBytes{},indexBytes{},checksum{},motionBytes{},motionWidth{};};
    OwnedArray<Entry> entries; // Own metadata; never trust later file-header edits.
    std::span<const std::byte> bytes{};
    unsigned count{};
};
}
