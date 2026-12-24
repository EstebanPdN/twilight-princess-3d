#pragma once
#include "game_source.hpp"
#include "packed_uniforms.hpp"
#include <array>
#include <cstddef>
#include <cstring>

namespace dusk::pica::shape_material {
// The console's proof for the slots a record sends as their matrices alone
// (UniformBinding::repeats, GameDraw::prepareQueued), on in every build.
// Diagnostic builds read shape-material.txt and print DLSHAPEMAT at the end
// of the run: 0 every slot whole, as before; 1 the matrices alone; 2 both:
// the record carries the whole slot, and what the drawing side would have
// rebuilt from the matrices is compared with it. On the console 155,555
// slots were compared with an earlier form of this, none different.
//
// Game thread only. Nothing here crosses the queue.
struct Trial {
    bool requested{};
    unsigned mode{1};
    // Records of two or more slots and those slots; slots that repeat, those
    // sent (or proposed, mode 2) as matrices; compared and different ones.
    unsigned groups{},slots{},attempts{},hits{},verified{},mismatch{};
    // The A/B "wholeslots" reads and clears these at every block.
    unsigned whole{},repeated{};
    DrawUniforms rebuilt{};
    // The first record sets it byte for byte: the comparison reads padding.
    packed::Dirty rebuiltDirty{0,0,0,0,true};
    std::array<std::byte,packed::maxMatrixBytes> matrices{};
    bool proposed{};

    void record(unsigned count){
        if(count>1){++groups;slots+=count;}
    }
    // Mode 2: `u` holds the slot before with this slot's palette (the producer
    // ran with matricesOnly), `before` is that slot's whole packed record.
    void propose(const DrawUniforms& u,const std::byte* before){
        const auto bytes=packed::packMatrices(u,matrices.data(),matrices.size());
        proposed=bytes&&packed::unpackMatrices(before,matrices.data(),bytes,rebuilt,rebuiltDirty)==bytes;
        ++hits;
    }
    // Then the same slot from the whole producer.
    void compare(const DrawUniforms& u){
        ++verified;
        if(!proposed||!same(rebuilt,u))++mismatch;
    }
    // Everything a draw can read, byte by byte (rows past the counts are left
    // out).
    static bool same(const DrawUniforms& a,const DrawUniforms& b){
        const auto equal=[](const auto& x,const auto& y){return !std::memcmp(&x,&y,sizeof x);};
        if(a.palette.count!=b.palette.count||a.pointCount!=b.pointCount||a.warpCount!=b.warpCount)return false;
        const auto count=a.palette.count;const auto form=a.palette.form;
        if(form!=b.palette.form||std::memcmp(a.palette.position.data(),b.palette.position.data(),3*packed::bonesOf(count,form)*sizeof(Row))||
           std::memcmp(a.palette.normal.data(),b.palette.normal.data(),3*packed::normalsOf(count,form)*sizeof(Row)))return false;
        for(unsigned n=0;n<packed::pointsOf(a.pointCount);++n)if(!equal(a.points[n],b.points[n]))return false;
        for(unsigned n=0;n<packed::warpsOf(a.warpCount);++n){
            // Field by field: the padding of a UnitWarp is not set.
            const auto& x=a.warps[n];const auto& y=b.warps[n];
            if(!equal(x.texels,y.texels)||x.bytes!=y.bytes||x.imageWidth!=y.imageWidth||x.imageHeight!=y.imageHeight||
               x.format!=y.format||x.mipCount!=y.mipCount||x.wrapS!=y.wrapS||x.wrapT!=y.wrapT||x.minFilter!=y.minFilter||
               x.magFilter!=y.magFilter||x.unit!=y.unit||x.source!=y.source||x.projective!=y.projective||x.width!=y.width||
               x.height!=y.height||!equal(x.minLod,y.minLod)||!equal(x.maxLod,y.maxLod)||!equal(x.lodBias,y.lodBias)||
               !equal(x.effect.matrix,y.effect.matrix)||!equal(x.effect.sourceScale,y.effect.sourceScale)||
               x.effect.bias!=y.effect.bias||!equal(x.rows,y.rows))return false;
        }
        return equal(a.viewProjection,b.viewProjection)&&equal(a.ambient,b.ambient)&&equal(a.lights,b.lights)&&
            a.lit==b.lit&&a.alphaLit==b.alphaLit&&a.alphaAmbient==b.alphaAmbient&&a.sceneSnapshot==b.sceneSnapshot&&
            a.depthSnapshot==b.depthSnapshot&&a.waitingForCopy==b.waitingForCopy&&
            a.channelColor==b.channelColor&&a.channelMask==b.channelMask&&a.motionWidth==b.motionWidth&&
            equal(a.motionPhase,b.motionPhase)&&equal(a.linearFog,b.linearFog)&&equal(a.uvTransforms,b.uvTransforms)&&
            equal(a.projective,b.projective)&&equal(a.material,b.material)&&equal(a.samplers,b.samplers)&&
            a.samplerMask==b.samplerMask&&a.warpRefusals==b.warpRefusals;
    }
};
inline Trial trial;
}
