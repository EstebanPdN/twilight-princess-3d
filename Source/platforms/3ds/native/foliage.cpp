#include "foliage.hpp"
#include "game_draw.hpp"
#include "game_draw_api.hpp"
#include "bank_bytes.hpp"
#include "zero_uv.hpp"
#include <cstring>

namespace dusk::pica {
namespace {
struct Plants {
    std::array<MeshHandle,8> meshes{};
    std::array<TextureHandle,4> images{};
    std::array<MaterialHandle,4> materials{};
    bool ready{};
} plants;

Material flowerMaterial(bool fade){
    // The two flower tints are baked per vertex. The shader multiplies that
    // tint by the per-instance lighting before the texture stage.
    auto m=Material::textured();
    m.cull=Cull::none;
    m.alpha=Compare::greaterEqual;m.alphaReference=fade?1:128;
    m.blend=fade?Blend::alpha:Blend::opaque;
    m.perDrawFog=true;
    auto& a=m.stages[0];
    a.rgbScale=2;
    a.alpha={Source::texture0,Source::constant,Source::primary};
    a.constantBindings[3]=8;
    return m;
}
Material grassMaterial(bool fade){
    auto m=Material::textured();
    m.stageCount=3;m.cull=Cull::none;
    m.alpha=Compare::greaterEqual;m.alphaReference=fade?1:128;
    m.blend=fade?Blend::alpha:Blend::opaque;
    m.perDrawFog=true;
    auto& a=m.stages[0];auto& b=m.stages[1];auto& c=m.stages[2];
    a.alpha={Source::primary,Source::constant,Source::primary};
    a.constantBindings[3]=4;
    b.alpha={Source::previous,Source::primary,Source::primary};
    b.alphaFunction=Combine::addSigned;
    c.rgb={Source::constant,Source::previous,Source::previous};
    // The final grass combiner scales the sum of diffuse and glint by four.
    c.rgbScale=2;
    c.rgbOperand[1]=ColorOperand::alpha;c.rgbFunction=Combine::multiplyAdd;
    c.constantBindings={1,2,3,8};
    c.alpha={Source::texture0,Source::constant,Source::primary};
    c.alphaFunction=Combine::modulate;
    return m;
}
}
class InstanceBatch {
public:
    static bool emit(Renderer& r,MeshHandle mesh,MaterialHandle material,TextureHandle texture,
                     unsigned count,const DrawUniforms& u){
        if(!count||count>foliage::copies||!r.owner()||!r.open)return false;
        auto* model=r.lookup(r.meshes,mesh.value);
        auto* program=r.lookup(r.materials,material.value);
        if(!model||!program)return false;
        auto info=model->payload.info;
        if(!info.rigidFirst||info.motionWidth||info.indices%(3*foliage::copies))return false;
        info.indices=info.indices/foliage::copies*count;
        const Renderer::DrawnMesh drawn(r,model->payload,mesh);
        const auto* bytes=static_cast<const std::byte*>(model->payload.data);
        const auto* indices=reinterpret_cast<const std::uint16_t*>(bytes+zero_uv::indexOffset(info));
        return r.emit(reinterpret_cast<const Vertex*>(bytes),indices,info,program->payload,{texture,{},{}},u);
    }
};
bool foliage::initialize(){
    auto& r=game::renderer();
    if(plants.ready||r.frameActive())return false;
    BankBytes geometry,images;MeshPack meshes;TexturePack pixels;
    if(!geometry.open("grass.dnp")||!images.open("grass.dnt")||
       MeshPack::open({geometry.data,geometry.size},meshes)!=PackError::none||
       TexturePack::open({images.data,images.size},pixels)!=PackError::none||
       meshes.size()!=plants.meshes.size()||pixels.size()!=plants.images.size())return false;
    for(unsigned i=0;i<plants.meshes.size();++i){
        MeshView m;
        if(meshes.mesh(i+1,m)!=PackError::none||m.motionWidth||m.indices.size()%(6*copies))return false;
        // Each prefix may reference only the corresponding palette rows.
        const unsigned chunk=m.indices.size()/copies;
        for(unsigned off=0;off<m.indices.size();off+=2){
            std::uint16_t id;std::memcpy(&id,m.indices.data()+off,2);
            if(id>=m.vertices.size()/sizeof(Vertex))return false;
            Vertex v;std::memcpy(&v,m.vertices.data()+id*sizeof(Vertex),sizeof(Vertex));
            if(v.boneRows[0]!=3*(off/chunk)||v.weights[0]!=255)return false;
        }
        plants.meshes[i]=r.createMeshBytes(m.vertices,m.indices);
        if(!plants.meshes[i])return false;
    }
    for(unsigned i=0;i<plants.images.size();++i){
        TextureView image;
        const std::uint16_t w=i<2?32:64,h=i==3?128:w;
        if(pixels.image(i+1,image)!=PackError::none||image.image.width!=w||image.image.height!=h||
           image.image.format!=TextureFormat::rgba8||image.image.mipLevels!=1)return false;
        plants.images[i]=r.createTexture({w,h,TextureFormat::rgba8,
            i<2?Wrap::repeat:Wrap::mirror,i<2?Wrap::clamp:Wrap::mirror,true,1},image.payload);
        plants.materials[i]=r.createMaterial(i<2?grassMaterial(i!=0):flowerMaterial(i==3));
        if(!plants.images[i]||!plants.materials[i])return false;
    }
    plants.ready=true;return true;
}
namespace {
// A queued batch (game::queueRecord): which resident template, material and
// image, and how many palette rows; the parameters follow it.
struct QueuedBatch {std::uint8_t mesh,material,image,count;};
}
static bool drawBatch(unsigned mesh,unsigned texture,unsigned count,unsigned opacity,DrawUniforms& u){
    if(!plants.ready||!opacity||opacity>255||!count||count>foliage::copies||
       !game::applyCamera(u))return false;
    u.palette.count=foliage::copies;
    u.channelMask=4;u.lit=true;
    u.material.suppliedMask=mesh<3?3:2;
    u.material.colors[1]=opacity<<24;
    const unsigned material=(mesh<3?0:2)+(opacity!=255);
    if(game::queuing()){
        // Drawn by the thread that holds the GPU, in queue order.
        const QueuedBatch batch{std::uint8_t(mesh),std::uint8_t(material),std::uint8_t(texture),std::uint8_t(count)};
        return game::queueRecord(QueuedKind::foliage,&batch,sizeof batch,u);
    }
    return InstanceBatch::emit(game::renderer(),plants.meshes[mesh],plants.materials[material],
                               plants.images[texture],count,u);
}
bool foliage::drawQueued(const void* body,std::size_t bytes,const DrawUniforms& parameters){
    QueuedBatch batch;
    if(!plants.ready||bytes!=(sizeof batch+3)/4*4)return false; // The body is padded to words.
    std::memcpy(&batch,body,sizeof batch);
    if(batch.mesh>=plants.meshes.size()||batch.material>=plants.materials.size()||batch.image>=plants.images.size())return false;
    return InstanceBatch::emit(game::renderer(),plants.meshes[batch.mesh],plants.materials[batch.material],
                               plants.images[batch.image],batch.count,parameters);
}
bool foliage::drawGrass(unsigned mesh,unsigned texture,unsigned count,unsigned opacity,DrawUniforms& u){
    return mesh<3&&texture<2&&drawBatch(mesh,texture,count,opacity,u);
}
bool foliage::drawFlowers(unsigned mesh,unsigned count,unsigned opacity,DrawUniforms& u){
    return mesh<5&&drawBatch(3+mesh,mesh<2?2:3,count,opacity,u);
}
}
