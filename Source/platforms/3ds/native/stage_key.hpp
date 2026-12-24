#pragma once
#include "game_source.hpp"
namespace dusk::pica {
// Extend a source identity once per resolved resource in increasing slot order.
// The caller owns the exact, immutable resource bytes and their archive extent.
bool includeStageImage(SourceIdentity&,unsigned slot,std::span<const std::byte> bytes);
// A texture slot filled from another loaded model's texture (mDoExt_setupShareTexture):
// chained once per matching (slot, shareSlot) pair, in the game's loop order. The
// shared model's own source identity names the image bytes.
bool includeShareImage(SourceIdentity&,unsigned slot,unsigned shareSlot,const SourceIdentity& share);
// A J3D file whose extent the caller cannot name exactly (a buffer read from an
// archive): the header's declared length, bounded by the buffer's capacity.
bool identifyDeclaredSource(const void* data,std::size_t capacity,SourceIdentity&);
}
