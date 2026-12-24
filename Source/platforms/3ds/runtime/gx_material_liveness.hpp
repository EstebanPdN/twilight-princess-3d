#pragma once
#include "gx_material.hpp"
#include "gx_pica_material.hpp"
#include "gx_raster_plan.hpp"
#include "gx_raster_color.hpp"
#include "gx_commands.hpp"
namespace dusk::native::gx {
// TEV alpha can be discarded only when no subsequent RGB computation, alpha
// test, blend or framebuffer write observes it. Raster alpha used by RGB is
// a separate input and is deliberately retained.
inline bool discardUnobservedTevAlpha(MaterialState& state,const RasterPlan& raster){
    if(raster.writeAlpha||raster.blend.mode||raster.alpha.comparison!=7||
       !state.stageCount||state.stageCount>state.stages.size())return false;
    for(unsigned i=0;i<state.stageCount;++i)
        for(auto input:state.stages[i].color)if(input<8&&(input&1))return false;
    for(unsigned i=0;i<state.stageCount;++i){
        state.stages[i].alpha={7,7,7,std::uint8_t(i?0:7)};
        state.stages[i].alphaOp={0,0,0,1,0};
    }
    return true;
}
// Some depth-only passes have no surviving colour or alpha output.
// planRaster already normalized early-Z with both write masks clear:
// in that case GX updates depth before any alpha rejection. A late-Z
// draw qualifies only when its alpha test always passes. The caller
// still validates all original inputs, including textures, first.
inline bool planUnconditionalDepth(const MaterialState& source,const RasterPlan& r,PicaMaterialPlan& out){
    if(r.writeRgb||r.writeAlpha||!r.depth.enabled||!r.depth.write||r.alpha.comparison!=7||
       r.blend.mode||r.subtractBlend||r.alphaUnion||r.alphaInterval.enabled||r.alphaRelaxed||
       r.alphaBand||r.earlyDepthAlpha||r.clipDisabled||source.indirectCount||
       !source.stageCount||source.stageCount>source.stages.size())return false;
    for(unsigned j=0;j<source.stageCount;++j)if(source.stages[j].indirect)return false;
    PicaMaterialPlan p{};
    p.stageCount=1;
    auto& stage=p.stages[0];
    stage.constant={0,0,0,255};
    stage.rgb.inputs[0]={MaterialSource::constant,MaterialOperand::color};
    stage.alpha.inputs[0]={MaterialSource::constant,MaterialOperand::alpha};
    out=p;
    return true;
}
// A depth-only pass with a live alpha test (for example the light
// spirit) needs the exact fragment alpha. The adapter validates all
// original dependencies first. Indirect coordinates have already been
// separated from the equations and are still looked up by the original
// map and coordinate. Refuse compare operations, whose alpha can read RGB.
inline bool planDepthAlpha(const MaterialState& source,const RasterPlan& raster,PicaMaterialPlan& out){
    if(raster.writeRgb||raster.writeAlpha||!raster.depth.enabled||!raster.depth.write||
       raster.blend.mode||raster.subtractBlend||raster.alphaUnion||raster.alphaInterval.enabled||
       raster.alphaRelaxed||raster.alphaBand||raster.earlyDepthAlpha||raster.alpha.comparison==7||
       raster.clipDisabled||source.indirectCount||!source.stageCount||source.stageCount>source.stages.size())
        return false;
    auto state=source;
    state.stageCount=0;
    for(unsigned i=0;i<source.stageCount;++i){
        auto stage=source.stages[i];const auto& op=stage.alphaOp;
        if(stage.indirect||op.operation||op.bias||op.scale||!op.clamp||op.output)return false;
        bool prev=false,tex=false;
        for(unsigned a:stage.alpha){
            if(a>7)return false;
            prev|=a==0;tex|=a==4;
        }
        if(tex&&!stage.textureEnabled)return false;
        // Every accepted stage writes a clamped PREV. A write that does not
        // read PREV kills the entire earlier chain. A pass-through after a
        // clamped predecessor cannot change the stored byte.
        if(!prev)state.stageCount=0;
        else if(state.stageCount&&(stage.alpha==std::array<std::uint8_t,4>{0,7,7,7}||
                                   stage.alpha==std::array<std::uint8_t,4>{7,7,7,0}))continue;
        stage.color={15,15,15,15};stage.colorOp={0,0,0,1,0};
        stage.textureEnabled=tex;
        state.stages[state.stageCount++]=stage;
    }
    PicaMaterialPlan plan{};
    if(!planPicaMaterial(state,plan,nullptr,MaterialPolicy::exactConstants)||plan.quantizedConstants)return false;
    out=plan;
    return true;
}

// Replace a proven, draw-constant primary alpha with per-stage constant
// components. Existing constant operands are preserved, including swizzles.
// On allocation conflict leave the original material completely unchanged.
inline bool substituteConstantPrimaryAlpha(PicaMaterialPlan& material,std::uint8_t value){
    if(!material.stageCount||material.stageCount>material.stages.size())return false;
    auto copy=material;
    auto arity=[](MaterialFunction f)->unsigned{
        switch(f){case MaterialFunction::replace:return 1;
        case MaterialFunction::modulate:case MaterialFunction::add:case MaterialFunction::addSigned:case MaterialFunction::subtract:return 2;
        case MaterialFunction::interpolate:case MaterialFunction::multiplyAdd:return 3;}return 0;
    };
    constexpr MaterialOperand components[]{MaterialOperand::red,MaterialOperand::green,MaterialOperand::blue,MaterialOperand::alpha};
    for(unsigned i=0;i<copy.stageCount;++i){
        auto& stage=copy.stages[i];unsigned used=0;bool needed=false;
        for(unsigned alpha=0;alpha<2;++alpha){const auto& ch=alpha?stage.alpha:stage.rgb;
            const auto n=arity(ch.function);if(!n)return false;
            for(unsigned j=0;j<n;++j){const auto& input=ch.inputs[j];
                const bool a=input.operand==MaterialOperand::alpha||(alpha&&input.operand==MaterialOperand::color);
                needed|=input.source==MaterialSource::primary&&a;
                if(input.source!=MaterialSource::constant)continue;
                if(input.operand==MaterialOperand::color)used|=alpha?8:7;
                else for(unsigned c=0;c<4;++c)if(input.operand==components[c])used|=1u<<c;
            }
        }
        if(!needed)continue;
        unsigned slot=4;
        for(unsigned c=0;c<4;++c)if(stage.constant[c]==value){slot=c;break;}
        if(slot==4)for(unsigned c=0;c<4;++c)if(!(used&(1u<<c))){slot=c;break;}
        if(slot==4)return false;
        stage.constant[slot]=value;
        for(unsigned alpha=0;alpha<2;++alpha){auto& ch=alpha?stage.alpha:stage.rgb;
            for(unsigned j=0;j<arity(ch.function);++j){auto& input=ch.inputs[j];
                if(input.source==MaterialSource::primary&&(input.operand==MaterialOperand::alpha||(alpha&&input.operand==MaterialOperand::color))){
                    input.source=MaterialSource::constant;input.operand=components[slot];
                }
            }
        }
    }
    material=copy;return true;
}

// RGB counterpart: allocate the vector before scalar swizzles, retaining every
// live constant component and every inverse. Alpha/color in the alpha equation
// means primary alpha and is deliberately not replaced. Transactional on failure.
inline bool substituteConstantPrimaryRgb(PicaMaterialPlan& material,const std::array<std::uint8_t,3>& value){
    if(material.rasterCarrier!=RasterCarrier::none||!material.stageCount||material.stageCount>material.stages.size())return false;
    auto copy=material;
    auto arity=[](MaterialFunction f)->unsigned{
        switch(f){case MaterialFunction::replace:return 1;
        case MaterialFunction::modulate:case MaterialFunction::add:case MaterialFunction::addSigned:case MaterialFunction::subtract:return 2;
        case MaterialFunction::interpolate:case MaterialFunction::multiplyAdd:return 3;}return 0;
    };
    constexpr MaterialOperand components[]{MaterialOperand::red,MaterialOperand::green,MaterialOperand::blue,MaterialOperand::alpha};
    for(unsigned i=0;i<copy.stageCount;++i){
        auto& stage=copy.stages[i];unsigned used=0;bool vector=false;
        for(unsigned alpha=0;alpha<2;++alpha){const auto& ch=alpha?stage.alpha:stage.rgb;
            const auto n=arity(ch.function);if(!n)return false;
            for(unsigned j=0;j<n;++j){const auto& input=ch.inputs[j];
                if(unsigned(input.operand)>unsigned(MaterialOperand::blue))return false;
                vector|=!alpha&&input.source==MaterialSource::primary&&input.operand==MaterialOperand::color;
                if(input.source!=MaterialSource::constant)continue;
                if(input.operand==MaterialOperand::color)used|=alpha?8:7;
                else for(unsigned c=0;c<4;++c)if(input.operand==components[c])used|=1u<<c;
            }
        }
        if(vector)for(unsigned c=0;c<3;++c){
            if((used&(1u<<c))&&stage.constant[c]!=value[c])return false;
            stage.constant[c]=value[c];used|=1u<<c;
        }
        for(unsigned alpha=0;alpha<2;++alpha){auto& ch=alpha?stage.alpha:stage.rgb;
            for(unsigned j=0;j<arity(ch.function);++j){auto& input=ch.inputs[j];
                if(input.source!=MaterialSource::primary||input.operand==MaterialOperand::alpha||
                   (alpha&&input.operand==MaterialOperand::color))continue;
                if(input.operand==MaterialOperand::color){input.source=MaterialSource::constant;continue;}
                unsigned component=0;while(component<3&&input.operand!=components[component])++component;
                if(component==3)return false;
                unsigned slot=4;
                for(unsigned c=0;c<4;++c)if(stage.constant[c]==value[component]){slot=c;break;}
                if(slot==4)for(unsigned c=0;c<4;++c)if(!(used&(1u<<c))){slot=c;break;}
                if(slot==4)return false;
                stage.constant[slot]=value[component];used|=1u<<slot;
                input.source=MaterialSource::constant;input.operand=components[slot];
            }
        }
    }
    material=copy;return true;
}

// The volcanic glow uses all three texture units, vertex alpha and
// varying G and B. If the red component is exactly one on every vertex,
// it can transport fog. A leading INTERPOLATE selects (1,G,B) using
// (1,0,0) both as the selector and its first input. This only reroutes
// RGB reads from the original first stage. Alpha remains independent.
inline bool carryFogInConstantRed(PicaMaterialPlan& material){
    if(!material.stageCount||material.stageCount>4||material.textureCount!=3||
       material.bufferUpdateRgb||material.bufferUpdateAlpha||material.rasterCarrier!=RasterCarrier::none)
        return false;
    auto m=material;
    bool replaced=false;
    for(unsigned i=0;i<m.stageCount;++i)for(unsigned alpha=0;alpha<2;++alpha){
        auto& ch=alpha?m.stages[i].alpha:m.stages[i].rgb;
        unsigned count=0;
        switch(ch.function){
        case MaterialFunction::replace:count=1;break;
        case MaterialFunction::modulate:case MaterialFunction::add:case MaterialFunction::addSigned:
        case MaterialFunction::subtract:count=2;break;
        case MaterialFunction::interpolate:case MaterialFunction::multiplyAdd:count=3;break;
        default:return false;
        }
        for(unsigned j=0;j<count;++j){
            auto& a=ch.inputs[j];
            if(!i&&a.source==MaterialSource::previous)return false;
            if(a.source!=MaterialSource::primary)continue;
            if(a.operand==MaterialOperand::red)return false;
            if(!alpha&&a.operand==MaterialOperand::color){
                if(i)return false;
                a.source=MaterialSource::previous;replaced=true;
            }
        }
    }
    if(!replaced)return false;
    for(unsigned i=m.stageCount;i;--i)m.stages[i]=m.stages[i-1];
    ++m.stageCount;
    auto& restore=m.stages[0];restore={};restore.constant={255,0,0,255};
    const MaterialInput mask{MaterialSource::constant,MaterialOperand::color};
    restore.rgb.function=MaterialFunction::interpolate;
    restore.rgb.inputs={mask,MaterialInput{MaterialSource::primary,MaterialOperand::color},mask};
    restore.alpha.inputs[0]={MaterialSource::primary,MaterialOperand::alpha};
    material=m;return true;
}
inline bool proveFullVertexRed(const CommandDraw& draw,const RasterColorPlan& color){
    const auto stride=draw.plan.packedStride();
    if(color.rasterChannel||color.lit||color.ambientVertex||color.required!=3||color.vertex!=3||
       !draw.vertexCount||!stride||draw.vertexCount>draw.vertices.size()/stride)return false;
    for(unsigned i=0;i<draw.vertexCount;++i){
        DecodedVertex v;
        if(!draw.vertex(i,v)||!(v.present&(1u<<GX_VA_CLR0))||v.color[0][0]!=1.f)return false;
    }
    return true;
}

// Proof covers EVERY original vertex, even when the caller's index stream does
// not reference it. Full decode retains validation of other encoded attributes.
// Candidate admission is endpoint-only: intermediate primary transport precision
// has not been established on PICA. This does not assert GPU equivalence.
inline bool proveConstantPrimaryRgb(const CommandDraw& draw,const RasterColorPlan& color,std::array<std::uint8_t,3>& value){
    const auto stride=draw.plan.packedStride();
    if(color.rasterChannel!=0||!(color.required&1)||(color.lit&1)||(color.ambientVertex&1)||
       !draw.vertexCount||!stride||draw.vertexCount>draw.vertices.size()/stride)return false;
    std::array<std::uint8_t,3> proven{};
    for(unsigned i=0;i<draw.vertexCount;++i){
        DecodedVertex vertex;if(!draw.vertex(i,vertex))return false;
        if((color.vertex&1)&&!(vertex.present&(1u<<GX_VA_CLR0)))return false;
        for(unsigned c=0;c<3;++c){
            const float f=(color.vertex&1)?vertex.color[0][c]:color.material[c];
            if(f!=0&&f!=1)return false; // Also rejects nonfinite/non-byte values.
            const auto byte=std::uint8_t(f==1?255:0);
            if(!i)proven[c]=byte;
            else if(proven[c]!=byte)return false;
        }
    }
    value=proven;return true;
}

}
