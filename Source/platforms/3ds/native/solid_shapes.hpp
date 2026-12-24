#pragma once
#include <array>
#include <cstdint>
// A see-through model drawn as one body (mDoExt_invisibleModel: Midna, the
// light spirits, ghosts) goes to the PICA twice: a packet per joint draws its
// shapes depth only, and its material packets then colour only the nearest
// surface. A shape whose alpha is 1 everywhere needs one draw: its colour
// replaces the picture and writes the depth itself (contracts.hpp
// solidPixels). The joint packet finds that out while the picture is painted
// and leaves the shape to its material packet; a shape already coloured, or
// one that is not solid, is drawn depth only as before.
//
// Game thread only. A model is entered with its two passes in the same list
// and leaves with the list (dDlst_list_c::reset). Shapes past 63 and models
// past the table keep both passes.
namespace dusk::pica {
class SolidShapes {
public:
    struct Model {
        const void* model{};
        std::uint64_t coloured{},solid{}; // Bit n: shape n of this picture.
        std::uint32_t picture{};
    };
    static constexpr unsigned capacity=32,shapes=64;
    void clear(){count=0;filter=0;}
    // The model's joint and material packets were both entered.
    void enter(const void* model){
        if(!model||count==capacity||find(model,0,false))return;
        models[count++]={model,0,0,0};filter|=bit(model);
    }
    // What is known of the model in this picture; null: no depth pass of its
    // own. Most materials of a picture end at the filter.
    Model* find(const void* model,std::uint32_t picture,bool fresh=true){
        if(!(filter&bit(model)))return nullptr;
        for(unsigned i=0;i<count;++i)if(models[i].model==model){
            auto& m=models[i];
            if(fresh&&m.picture!=picture){m.picture=picture;m.coloured=m.solid=0;}
            return &m;
        }
        return nullptr;
    }
    unsigned size()const{return count;}
    // Shapes asked and depth draws left out since the start, for the reports.
    unsigned asked{},merged{};
#if defined(DUSK_GAME_DIAGNOSTICS)
    bool enabled{true}; // A/B "twopass": B draws both passes, as before.
#else
    static constexpr bool enabled=true;
#endif
private:
    static std::uint32_t bit(const void* model){
        const auto n=std::uint32_t(reinterpret_cast<std::uintptr_t>(model)>>5);
        return 1u<<((n^(n>>5)^(n>>10))&31u);
    }
    std::array<Model,capacity> models{};
    unsigned count{};
    std::uint32_t filter{};
};
inline SolidShapes solidShapes{};
}
