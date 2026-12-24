#pragma once
#include "contracts.hpp"
namespace dusk::pica {
// Immutable original-file identity, captured before the game mutates its data.
// bytes==0 means unidentified. No addresses or command state are file keys.
struct SourceIdentity {
    std::array<std::uint8_t,32> sha256{};
    std::uint32_t bytes{};
    bool operator==(const SourceIdentity&)const=default;
};
enum ModelInput:std::uint32_t {poseInput=1,texgenInput=2,lightingInput=4,fogInput=8,orderingInput=16,colorInput=32};
std::array<std::uint8_t,32> sha256(std::span<const std::byte>);
bool identifySource(std::span<const std::byte> original,SourceIdentity&);
// What data.twilight knows of the disc's models (runtime/data_file.hpp), set
// with the ready models. Without it, and for bytes it does not know, every
// identity is hashed.
struct KnownSources {
    // The identity in the tag of a model's header.
    bool(*tagged)(std::span<const std::byte> original,SourceIdentity&){};
    // Changes a model's identity into the one it has with the images of the
    // stage archive that is the disc file `stage`.
    bool(*staged)(SourceIdentity&,std::uint32_t stage){};
    // Diagnostics: this model comes from a .dna bank (duskChangedBank), whose
    // loader takes the face's original image from portrait::cache.
    bool(*banked)(const SourceIdentity&){};
    // Models and stage variants identified without and with a hash.
    unsigned tags{},hashes{},variants{},variantHashes{};
};
inline KnownSources knownSources;
// Native producer inputs, compiled offline; IDs are not hardware matrix slots.
struct UniformBinding {
    // material: the one-based source material the producer reads (see pass).
    std::uint32_t material{},anchor{},paletteCount{};
    std::array<std::uint16_t,paletteSize> palette{};
    // V2 stores only the game parameters consumed by this native program.
    // UV sources are one-based indices into the live material, zero if unused.
    std::array<std::uint8_t,3> coordinates{};
    std::uint8_t parameterColors{};
    // Registers 0-2 the program reads as signed values (bits 0-2, inside
    // parameterColors): the producer also fills MaterialParameters::registers.
    std::uint8_t parameterSigned{};
    bool mapped{};
    std::uint8_t sceneInputs{}; // Per-material lightingInput / fogInput.
    // 0 for the material's own program, k for its k-th extra pass (a multipass
    // material, plan version 3); that pass's native material ID is
    // material | pass<<16.
    std::uint8_t pass{};
    // Set only from the resident mesh validation, never from a disk flag.
    bool independentNormals:1 {};
    unsigned char motionCode:3 {};
    bool phaseAtlas:1 {}; // Sun or barrier atlas driven by the second animated UV transform.
    bool vertexColor:1 {}; // Live channel 0 must remain unlit and vertex sourced.
    bool warpScale7:1 {}; // Codes 4/5: the baked warp track assumes scale 7, not 8. No code: bakedIndirect.
    // Unit 0 projects the game's frame copy (fbtex_dummy/dummy): the asset
    // binds the frame snapshot there and maps its coordinates (game_assets.cpp).
    bool sceneSnapshot:1 {};
    bool depthSnapshot:1 {}; // Bit 30 with a scene snapshot, no motion code.
    bool axialNormals:1 {}; // Derived from validated geometry only.
    // repeatsMaterial(this slot, the one before it), set once at load.
    bool repeats:1 {};
    // The slot's normals come from its position matrices in the vertex program
    // (NormalForm::posed); set at load (game_assets.cpp, posesNormals).
    bool posedNormals:1 {};
    // The texture number + 1 its program shows at rest in GX map 0, when the
    // bank has others a pattern can bring (pattern_map.hpp); 0: it has none.
    std::uint8_t pattern{};
    bool operator==(const UniformBinding&)const=default;
};
// The bank's images hold what the material's indirect stages would read (native_barrier.py): nothing to warp.
constexpr bool bakedIndirect(const UniformBinding& b){return b.warpScale7&&!b.motionCode;}
// The converter splits a skinned shape into groups of at most sixteen joints
// (eight up to plan version 3), a slot each: with eight, 7,608 of the disc's
// 16,917 slots draw what the slot before them draws, posed by other matrices. True when a slot's parameters are those of
// `before` in everything but the palette: the producer reads the same live
// material through the same inputs. The form of the normals
// (independentNormals, axialNormals) belongs to the palette.
constexpr bool repeatsMaterial(const UniformBinding& b,const UniformBinding& before){
    return b.mapped&&before.mapped&&b.material==before.material&&b.anchor==before.anchor&&
        b.coordinates==before.coordinates&&b.parameterColors==before.parameterColors&&
        b.parameterSigned==before.parameterSigned&&b.sceneInputs==before.sceneInputs&&b.pass==before.pass&&
        b.motionCode==before.motionCode&&b.phaseAtlas==before.phaseAtlas&&b.vertexColor==before.vertexColor&&
        b.warpScale7==before.warpScale7&&b.sceneSnapshot==before.sceneSnapshot&&b.depthSnapshot==before.depthSnapshot;
}
// Whether a lit slot of `count` matrices drawn with `indices` indices should
// leave its normals to the vertex program. Always past separateNormals, where
// there are no rows for them. Below: normal rows are three more rows a matrix
// to compose, queue, check and send, the cofactors six instructions an index
// (0.93 ns each on the console); they cost the same near
// 77 indices a matrix. One matrix keeps its rows: the box tests cut its draw
// and the light history compares them.
constexpr bool posesNormals(unsigned count,std::size_t indices){
    return count>separateNormals||(count>1&&indices<=std::size_t(64)*count);
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// A/B "normalrows": B keeps rows for every slot that has room for them (the
// control). Lit slots with room since the last report: left to the vertex
// program, and with rows. Game thread only.
struct NormalRowsTrial {bool rows{};unsigned left{},kept{};};
inline NormalRowsTrial normalRowsTrial;
#endif
// Whether this copy of a lit slot leaves its normals to the vertex program.
inline bool leavesNormals(const UniformBinding& b){
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(auto& trial=normalRowsTrial;b.paletteCount<=separateNormals){
        const bool left=b.posedNormals&&!trial.rows;
        ++(left?trial.left:trial.kept);
        return left;
    }
#endif
    return b.posedNormals;
}
using GameSourceProducer=bool(*)(const void* instance,const UniformBinding&,DrawUniforms&,void* user) noexcept;
// Owner thread, set around one producer call (GameDraw::prepareQueued) for a
// slot that repeats the one before: the record still holds that slot. The
// producer writes the palette and the spot terms taken at it, nothing else.
inline bool matricesOnly{};
// Owner thread, around one producer call too: the model it reads instead of
// the bound instance, another of the same data (an instance batch,
// game::queueSourceShape); null: the bound one.
inline const void* posedInstance{};
// Owner thread, set by a producer whose parameters hold the slot's own
// matrices too (UvTransform::ownNormalSource): the slots that repeat this one
// are produced whole (GameDraw::prepareQueued clears it before each).
inline bool slotSpecific{};
// Copy already-calculated per-joint/per-envelope matrices, never vertices.
// Native palette IDs are one-based draw-matrix identities authored offline.
// Input rows may be unaligned. Failure leaves out empty, never stale/identity.
// No `normal` matrices: the palette leaves them to the vertex program.
bool copyGamePalette(const UniformBinding&,unsigned matrixCount,
                     const float (*position)[3][4],const float (*normal)[3][3],Palette& out);
}
