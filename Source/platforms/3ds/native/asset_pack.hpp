#pragma once
#include "model_plan.hpp"
#include "deform_map.hpp"
#include "level_map.hpp"
#include "pattern_map.hpp"
namespace dusk::pica {
// One source-identified, immutable native asset. Bank bytes are borrowed until
// Model::load completes; plan/shape ownership metadata is copied.
class AssetPack {
public:
    static constexpr std::size_t maxBytes=16u<<20;
    // checksumChecked: the whole-file CRC was already found right by
    // checksumMatches (the reader thread, game_assets.cpp), so open skips it.
    static PackError open(std::span<const std::byte>,const SourceIdentity& expected,AssetPack&,bool checksumChecked=false);
    static bool checksumMatches(std::span<const std::byte>);
    MeshPack meshes;TexturePack images;MaterialPack materials;ModelPlan plan;
    OwnedArray<unsigned> shapes; // One source shape per plan part.
    bool requiresTextureContext{}; // Static source hash alone cannot select external image variants.
    DeformMap deform; // Empty unless a .bls moves the model's vertices.
    PatternMap patterns; // Empty unless a BTP can swap the model's textures.
    LevelMap levels; // Empty unless a list of fewer triangles pays for its memory.
};
}
