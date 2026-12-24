// Host SDK-substitute inspector; no draws, frames or invented fog environment.
#include "../../Source/platforms/3ds/native/game_assets.hpp"
#include <cstdio>
#include "native/stage_key.hpp"
#include <charconv>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>
alignas(4) extern const unsigned char native_scene_shader[]={0};extern const unsigned int native_scene_shader_size=1;
alignas(4) extern const unsigned char native_scene_rigid_shader[]={1};extern const unsigned int native_scene_rigid_shader_size=1;
alignas(4) extern const unsigned char native_scene_uv_shader[]={2};extern const unsigned int native_scene_uv_shader_size=1;
alignas(4) extern const unsigned char native_scene_rigid_uv_shader[]={3};extern const unsigned int native_scene_rigid_uv_shader_size=1;
alignas(4) extern const unsigned char native_scene_projective_shader[]={4};extern const unsigned int native_scene_projective_shader_size=1;
alignas(4) extern const unsigned char native_scene_rigid_projective_shader[]={5};extern const unsigned int native_scene_rigid_projective_shader_size=1;
alignas(4) extern const unsigned char native_points_projective_shader[]={4};extern const unsigned int native_points_projective_shader_size=1;
alignas(4) extern const unsigned char native_points_rigid_projective_shader[]={5};extern const unsigned int native_points_rigid_projective_shader_size=1;
alignas(4) extern const unsigned char native_short_rigid_shader[]={1};extern const unsigned int native_short_rigid_shader_size=1;
alignas(4) extern const unsigned char native_short_rigid_uv_shader[]={3};extern const unsigned int native_short_rigid_uv_shader_size=1;
alignas(4) extern const unsigned char native_short_rigid_projective_shader[]={5};extern const unsigned int native_short_rigid_projective_shader_size=1;
alignas(4) extern const unsigned char native_fast_rigid_projective_shader[]={5};extern const unsigned int native_fast_rigid_projective_shader_size=1;
alignas(4) extern const unsigned char native_billboard_shader[]={6};extern const unsigned int native_billboard_shader_size=1;
using namespace dusk::pica;
std::vector<std::byte> read(const char* path){std::ifstream f(path,std::ios::binary|std::ios::ate);if(!f)return {};const auto size=f.tellg();if(size<0||static_cast<std::size_t>(size)>AssetPack::maxBytes)return {};f.seekg(0);std::vector<std::byte> data(static_cast<std::size_t>(size));if(!f.read(reinterpret_cast<char*>(data.data()),size))return {};return data;}
int main(int argc,char** argv){
    if(argc<4||(argc-4)%2)return 2;auto original=read(argv[1]),bytes=read(argv[2]);SourceIdentity source;auto asset=std::make_unique<AssetPack>();
    if(!identifySource(original,source))return 3;
    for(int i=4;i<argc;i+=2){
        unsigned slot=0;
        const char* first=argv[i];
        const char* last=argv[i]+std::strlen(argv[i]);
        if(!std::strncmp(first,"share:",6)){
            // share:<slot>:<shared slot>[,<shared slot>...] <shared model file>
            auto parsed=std::from_chars(first+6,last,slot);
            if(parsed.ec!=std::errc{}||parsed.ptr==last||*parsed.ptr!=':')return 3;
            SourceIdentity share;if(!identifySource(read(argv[i+1]),share))return 3;
            const char* at=parsed.ptr+1;
            for(;;){unsigned shared=0;auto next=std::from_chars(at,last,shared);
                if(next.ec!=std::errc{}||!includeShareImage(source,slot,shared,share))return 3;
                if(next.ptr==last)break;if(*next.ptr!=',')return 3;at=next.ptr+1;}
            continue;
        }
        auto parsed=std::from_chars(first,last,slot);
        auto image=read(argv[i+1]);
        if(parsed.ec!=std::errc{}||parsed.ptr!=last||!includeStageImage(source,slot,image))return 3;
    }
    if(AssetPack::open(bytes,source,*asset)!=PackError::none)return 3;
    for(unsigned n=0;n<asset->plan.size();++n){PartBinding p;unsigned pass;MeshView mesh;GeometryInfo info;
        if(!asset->plan.entry(n,p,pass)||asset->meshes.mesh(p.mesh,mesh)!=PackError::none||!inspectPackedGeometry(mesh.vertices,mesh.indices,info))return 4;
        const auto* binding=asset->plan.uniform(p.uniformSlot);if(!binding||binding->paletteCount<=info.highestBone)return 5;
        MaterialView material;if(asset->materials.material(p.material,material)!=PackError::none)return 6;
        // The composite of an intermediate chain (pass 7) samples the runtime's
        // intermediate copy on unit 0: no image, only its sampler (units 1-2
        // sample their images as any other part).
        const bool composite=material.state.route==Route::composite;
        if(composite&&(!(p.samplerMask&1)||!validateSampler(p.samplers[0],1)))return 7;
        for(unsigned unit=composite?1:0;unit<3;++unit)if(p.samplerMask&(1u<<unit)){TextureView image;
            if(asset->images.image(material.imageIds[unit],image)!=PackError::none||!validateSampler(p.samplers[unit],image.image.mipLevels))return 7;}
    }
    // A blend-shape model's map names every vertex of every mesh.
    if(asset->deform.size()&&asset->deform.size()!=asset->meshes.size())return 12;
    for(unsigned n=0;n<asset->deform.size();++n){const auto row=asset->deform.mesh(n);MeshView mesh;
        if(asset->meshes.mesh(row.id,mesh)!=PackError::none||mesh.motionWidth||mesh.vertices.size()!=std::size_t(row.vertices)*sizeof(Vertex))return 12;}
    // A unit of the pattern map samples, in every part of its program, the number
    // it calls its rest; every other number has its image and a sampler for it.
    for(unsigned n=0;n<asset->patterns.units();++n){const auto u=asset->patterns.unit(n);unsigned drawn=0;
        for(unsigned i=0;i<asset->plan.size();++i){PartBinding p;unsigned pass;MaterialView material;
            if(!asset->plan.entry(i,p,pass)||p.material!=u.program)continue;
            if(!(p.samplerMask&(1u<<u.unit))||asset->materials.material(p.material,material)!=PackError::none||material.imageIds[u.unit]!=u.rest+1u)return 13;
            ++drawn;}
        if(!drawn)return 13;
        for(unsigned i=0;i<u.count;++i){PatternMap::Choice c;TextureView image;
            if(!asset->patterns.choice(u.first+i,c)||asset->images.image(c.image,image)!=PackError::none||!validateSampler(c.sampler,image.image.mipLevels))return 13;}}
    auto renderer=std::make_unique<Renderer>();auto draw=std::make_unique<GameDraw>();auto factory=std::make_unique<GameAssets>();
    if(!renderer->initialize({})||!draw->initialize(*renderer)||!factory->initialize(*renderer,*draw,argv[3]))return 8;
    const auto allocations=nativeMock::allocationCalls;unsigned calls=0;int instance{};
    const GameSourceProducer producer=+[](const void*,const UniformBinding&,DrawUniforms&,void* p) noexcept{++*static_cast<unsigned*>(p);return false;};
    const bool admitted=factory->bind(&instance,source,producer,&calls,orderingInput);const auto error=factory->error();
    if(admitted||error!=GameAssetError::inputs||calls||nativeMock::allocationCalls!=allocations||!factory->empty()||!draw->empty())return 9;
    if(asset->requiresTextureContext&&(factory->bind(&instance,source,producer,&calls,63)||factory->error()!=GameAssetError::textureContext||nativeMock::allocationCalls!=allocations||calls||!factory->empty()))return 11;
    if(!renderer->releaseAfterContextDestroyed()||!nativeMock::allocations.empty())return 10;
    std::printf("{\"parts\":%u,\"uniform_slots\":%u,\"required_inputs\":%u,\"deformed_meshes\":%u,\"pattern_units\":%u,\"source_shapes\":[",asset->plan.size(),asset->plan.uniformCount(),asset->plan.requiredInputs(),asset->deform.size(),asset->patterns.units());
    for(unsigned n=0;n<asset->plan.size();++n)std::printf("%s%u",n?",":"",asset->shapes[n]);
    std::printf("],\"requires_texture_context\":%s,\"factory_refused_missing_inputs\":true,\"new_gpu_allocations\":0,\"draws\":0,\"gpu_executed\":false}\n",asset->requiresTextureContext?"true":"false");return 0;
}
