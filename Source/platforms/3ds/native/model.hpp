#pragma once
#include "renderer.hpp"
#include "cooked_model.hpp"
#include "texture_pack.hpp"
#include "level_map.hpp"
#include "material_pack.hpp"
#include "shape_bounds.hpp"
namespace dusk::pica {
struct SourceIdentity;
struct UniformBinding;
class PatternMap;
// Cold diagnostic of the last uniform refusal in drawPartsBySlot (per thread).
struct UniformRefusalDetail {unsigned slot{},count{},highest{};float largest{},largestNormal{};bool finite{true};};
inline thread_local UniformRefusalDetail lastUniformRefusal{};
// The model.cpp line of the last load refused as invalid data (diagnostics).
extern unsigned modelInvalidLine;
struct PartBinding {
    std::uint32_t mesh{},material{};
    unsigned uniformSlot{}; // Native pose/environment parameter block, below maxModelParts.
    std::array<Sampler,3> samplers{}; // Explicit for each consumed material unit.
    std::uint8_t samplerMask{}; // Must exactly match consumed units, no inferred defaults.
};
struct Submission {unsigned submitted{};Error error=Error::none;explicit operator bool()const{return error==Error::none;}};
struct ModelResources {unsigned meshes{},materials{},images{};};
// Native resident model only: no original model parsing, source state stream,
// hierarchy traversal, matrix calculation, animation or CPU vertex work (but
// the copy of a deformed model's positions, Renderer::deformStream).
// Owns resource handles; unload before renderer destruction. No implicit GPU
// work in the destructor. Keep Renderer alive at the same address throughout.
class Model {
public:
    Model()=default;
    ~Model();
    Model(const Model&)=delete;Model& operator=(const Model&)=delete;
    unsigned lastRefusal()const{return refusal;} // Cold diagnostic, see refusal.
    bool load(Renderer&,const MeshPack&,const MaterialPack&,const TexturePack&,
              std::span<const PartBinding>,const FogParameters* environment=nullptr,
              const SourceIdentity* original=nullptr,const DeformMap* deform=nullptr,const PatternMap* patterns=nullptr,
              bool patternsOptional=false,  // Without room, the images only a pattern shows stay out.
              const LevelMap* levels=nullptr);
    // Gives those images back: their parts stay at rest until the next load.
    // Returns how many there were: none in a ready model, whose images are one
    // block of memory.
    unsigned sparePatterns();
    // Takes a ready model instead: its malloc'd block, which shrinks to the
    // tables, and `gpu`, its images and meshes in linear memory. False: both
    // still belong to the caller.
    bool adopt(Renderer&,const cooked::Ready&,std::byte* gpu,bool published=false);
    // The boxes GameDraw::outOfView tests, from the resident vertices. `slots`: the
    // binding of each parameter slot.
    void boundPieces(const UniformBinding* slots);
    // Those of a ready model before its adoption, on any thread.
    static unseen::Boxes boxPieces(const cooked::Ready&,const std::byte* gpu);
    bool unload(); // Retires handles; renderer owns completion-dependent freeing.
    Submission draw(std::span<const DrawUniforms>);
    // Explicit native visibility/order. Repeated indices are separate draws.
    Submission drawParts(std::span<const unsigned> indices,std::span<const DrawUniforms>);
    // The same with each part's parameters found by its slot: slotIds[k]
    // is carried by records[k] (a slot not listed is absent). At most
    // maxShapeParts indices. `arrays`: the instance's vertices, when the game
    // deforms them; every other draw shows the shape at rest.
    Submission drawPartsBySlot(std::span<const unsigned> indices,std::span<const std::uint16_t> slotIds,std::span<const DrawUniforms* const> records,
                               const DeformedArrays* arrays=nullptr);
    // Direct per-instance parameters; ignores the pack's uniform-slot number.
    Submission drawPart(unsigned index,const DrawUniforms&);
    unsigned parts()const{return loaded?partCount:0;}
    ModelResources resources()const{return {meshCount,materialCount,imageCount};}
    Error error()const{return failure;}
private:
    friend class Scene;
    friend class GameAssets;
    friend struct ModelCook;
#if defined(DUSK_GAME_DIAGNOSTICS)
    std::uint64_t profileSource{};
    const detail::Bank* detailBank{};
    MeshHandle chainMesh{};
    void buildChainMesh();
#endif
    friend class GameDraw;
    template<class H>using Resource=cooked::Resource<H>;
    template<class Table>static int index(Table& resources,unsigned& count,std::uint32_t id){
        for(unsigned n=0;n<count;++n)if(resources[n].id==id)return int(n);
        if(count==resources.size())return -1;
        resources[count].id=id;return int(count++);
    }
    using Part=cooked::Part;
    using PatternUnit=cooked::PatternUnit;
    using PatternChoice=cooked::PatternChoice;
    // Part::solid of a later pass: it only adds to what the first one drew.
    static constexpr std::uint8_t laterPart=254;
    static std::uint8_t solidAlpha(const dusk::pica::Material&);
    unsigned drawCost(unsigned index,const DrawUniforms& u)const{
        return 1u+unsigned(u.linearFog.enabled&&sequence[index].fogOverlay);
    }
    // One malloc'd block holds every table below: a ready model's own
    // (cooked_model.hpp), which `place` finds them in, or one that load fills.
    std::byte* tables{};
    void place(std::byte* ready);
    // Per parameter slot (slotCount entries).
    std::span<std::uint8_t> motionCode;
    Error preflightPart(unsigned,const DrawUniforms&,bool uniformsChecked=false,unsigned* line=nullptr)const;
    template<class Slot> Submission drawSelected(std::span<const unsigned>,std::size_t slotCount,Slot,const DeformedArrays* arrays=nullptr);
    bool submitPart(unsigned,const DrawUniforms&,const DeformedArrays* arrays=nullptr);
    // Keeps a copy of the bank's deform map for the resident meshes, in one
    // block: a row a mesh, then the map's bytes.
    bool mapDeform(const DeformMap&);
    void keepDeform(const DeformMap&);
    static std::size_t deformBytes(const DeformMap& map){return map.size()*sizeof(DeformedMesh)+map.data().size();}
    const PatternChoice* patternChoice(const PatternUnit&,unsigned number)const;
    bool fail(Error e){failure=e;return false;}
    bool cancel(Error);
    bool invalid(unsigned line);
    Renderer* renderer{};
    std::span<Resource<MeshHandle>> meshes; // At most one per part.
    std::span<Resource<MaterialHandle>> materials; // At most one per bank entry.
    std::span<Resource<TextureHandle>> images;
    std::span<Part> sequence;
    BlockHandle block{}; // The images and meshes of a ready model.
    DeformedMesh* deformed{}; // Owned (mapDeform), one per mesh; null for every other model.
    unseen::Boxes bounds; // Per mesh (boundPieces, boxPieces).
    std::span<PatternUnit> patternUnits;
    std::span<PatternChoice> patternChoices;
    std::span<std::uint8_t> uniformBones,uniformParameters,uniformTextures;
    std::span<bool> uniformUsed;
    unsigned partCount{},slotCount{},meshCount{},materialCount{},imageCount{};
    unsigned restImages{}; // The images past these are the ones only a pattern shows.
    std::uint8_t facePatterns{};
    bool loaded{},needsDepth{};Error failure=Error::none;
    // Why the last draw was refused (cold path, for the fatal report): a model.cpp
    // source line, or 100000 + the contracts.cpp line validateUniforms failed on.
    unsigned refusal{};std::uint64_t revision{};
};
}
