#include "sky.hpp"
#include "bank_bytes.hpp"
#include "game_draw.hpp"
#include "game_draw_api.hpp"
#include "quad_batch.hpp"
#include "texture_pack.hpp"
#include <cstddef>
#include <cstring>

namespace dusk::pica::sky {
namespace {
std::array<TextureHandle,3> layers{};
std::array<MaterialHandle,2> programs{};
bool ready{};
// Owner thread (direct passes).
QuadBatch& batch(){
    static QuadBatch b(game::renderer());
    return b;
}
// The thread that holds the GPU (queued records, drawQueued).
QuadBatch& drawingBatch(){
    static QuadBatch b(game::renderer());
    return b;
}
// A queued pass: the quads of one layer, at most a batch's capacity per
// record (QueuedKind::clouds), the parameters packed ahead of it.
struct QueuedQuad {std::array<std::array<float,3>,4> corners;std::array<std::uint8_t,4> color;};
struct QueuedClouds {std::uint8_t layer,depthOnly,count,unused;std::array<QueuedQuad,QuadBatch::capacity> quads;};
struct Pending {QueuedClouds record{};DrawUniforms uniforms{};bool active{};};
Pending& pending(){
    static Pending p;
    return p;
}
bool queuePending(){
    auto& p=pending();
    if(!p.record.count)return true;
    const std::size_t bytes=offsetof(QueuedClouds,quads)+p.record.count*sizeof(QueuedQuad);
    const bool queued=game::queueRecord(QueuedKind::clouds,&p.record,bytes,p.uniforms);
    p.record.count=0;
    return queued;
}
Quad quad(const std::array<std::array<float,3>,4>& corners,std::array<std::uint8_t,4> color){
    constexpr float edge=255.f/256.f;
    Quad q;
    q.corners=corners;
    q.colors.fill(color);
    q.uv[1][0]={edge,0};
    q.uv[2][0]={edge,edge};
    q.uv[3][0]={0,edge};
    return q;
}
}
bool initialize(){
    auto& renderer=game::renderer();
    BankBytes bytes;
    TexturePack pack;
    if(ready||renderer.frameActive()||!bytes.open("clouds.dnt")||
       TexturePack::open({bytes.data,bytes.size},pack)!=PackError::none||pack.size()!=layers.size())
        return false;
    for(unsigned i=0;i<layers.size();++i){
        TextureView image;
        if(pack.image(i+1,image)!=PackError::none||image.image.width!=64||image.image.height!=32||
           image.image.format!=TextureFormat::la8||image.image.mipLevels!=1)return false;
        layers[i]=renderer.createTexture({64,32,TextureFormat::la8,Wrap::clamp,Wrap::clamp,true,1},image.payload);
        if(!layers[i])return false;
    }
    for(unsigned depth=0;depth<2;++depth){
        auto material=Material::textured();
        material.cull=Cull::none;
        material.blend=Blend::alpha;
        material.alpha=Compare::greater;
        material.alphaReference=depth?0:4;
        material.depthTest=material.depthWrite=depth;
        material.colorWrite=material.alphaWrite=!depth;
        programs[depth]=renderer.createMaterial(material);
        if(!programs[depth])return false;
    }
    ready=true;
    return true;
}

bool begin(unsigned layer,bool depthOnly,const float view[3][4]){
    if(!ready||layer>=layers.size()||!view)return false;
    auto& p=pending();
    if(p.active)return false;
    DrawUniforms& u=p.uniforms;
    u=DrawUniforms{};
    if(!game::applyCamera(u))return false;
    u.palette.count=1;
    for(unsigned r=0;r<3;++r)for(unsigned c=0;c<4;++c)u.palette.position[r][c]=view[r][c];
    if(game::queuing()){
        // Drawn by the thread that holds the GPU, in queue order.
        if(!validateUniforms(u,0))return false;
        p.record.layer=std::uint8_t(layer);p.record.depthOnly=depthOnly;p.record.count=0;
        p.active=true;
        return true;
    }
    return batch().begin(programs[depthOnly],{layers[layer],{},{}},u);
}

bool append(const std::array<std::array<float,3>,4>& corners,std::array<std::uint8_t,4> color){
    auto& p=pending();
    if(!p.active)return batch().append(quad(corners,color));
    if(p.record.count==QuadBatch::capacity&&!queuePending())return false;
    p.record.quads[p.record.count++]={corners,color};
    return true;
}

bool end(){
    auto& p=pending();
    if(!p.active)return ready&&batch().end();
    p.active=false;
    return queuePending();
}

bool drawQueued(const void* body,std::size_t bytes,const DrawUniforms& parameters){
    QueuedClouds record;
    if(!ready||bytes<offsetof(QueuedClouds,quads)||bytes>sizeof record)return false;
    std::memcpy(&record,body,offsetof(QueuedClouds,quads));
    // The body is padded to words.
    const std::size_t used=offsetof(QueuedClouds,quads)+record.count*sizeof(QueuedQuad);
    if(!record.count||record.count>QuadBatch::capacity||record.layer>=layers.size()||record.depthOnly>1||
       bytes!=(used+3)/4*4)return false;
    std::memcpy(record.quads.data(),static_cast<const std::byte*>(body)+offsetof(QueuedClouds,quads),record.count*sizeof(QueuedQuad));
    auto& b=drawingBatch();
    if(!b.begin(programs[record.depthOnly],{layers[record.layer],{},{}},parameters))return false;
    for(unsigned i=0;i<record.count;++i)
        if(!b.append(quad(record.quads[i].corners,record.quads[i].color))){b.end();return false;}
    return b.end();
}
}
