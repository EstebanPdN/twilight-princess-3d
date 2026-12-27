#include <algorithm>
#include "native/renderer.hpp"
#include "native/zero_uv.hpp"
#include "native/warp_run.hpp"
#include "native/cloth_list.hpp"
#include "native/solid_shapes.hpp"
#include "native/image_cache.hpp"
#include <bit>
#include "native/snapshot_layout.hpp"
#include "native/mesh_visibility.hpp"
#include "native/quad_batch.hpp"
#include "native/pack.hpp"
#include "native/texture_pack.hpp"
#include "native/material_pack.hpp"
#include "native/model.hpp"
#include "native/scene.hpp"
#include "native/pose.hpp"
#include "native/game_draw.hpp"
#include "native/packed_uniforms.hpp"
#include "native/game_setup.hpp"
#include "native/game_assets.hpp"
#include "native/flat_programs.hpp"
#include "native/source_material.hpp"
#include "native/look_bank.hpp"
#include "native_game_packet_fixture.hpp"
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <fstream>
#include "native/light_bound.hpp"
#include <iterator>
#include <numeric>
#include <random>
#include <tuple>
#include <cstring>
#include <map>
#include <vector>

alignas(4) extern const unsigned char native_scene_shader[]={0};
extern const unsigned int native_scene_shader_size=sizeof(native_scene_shader);
alignas(4) extern const unsigned char native_scene_rigid_shader[]={1};
extern const unsigned int native_scene_rigid_shader_size=sizeof(native_scene_rigid_shader);
alignas(4) extern const unsigned char native_scene_uv_shader[]={2};
extern const unsigned int native_scene_uv_shader_size=sizeof(native_scene_uv_shader);
alignas(4) extern const unsigned char native_scene_rigid_uv_shader[]={3};
extern const unsigned int native_scene_rigid_uv_shader_size=sizeof(native_scene_rigid_uv_shader);
alignas(4) extern const unsigned char native_scene_projective_shader[]={4};
extern const unsigned int native_scene_projective_shader_size=sizeof(native_scene_projective_shader);
alignas(4) extern const unsigned char native_scene_rigid_projective_shader[]={5};
extern const unsigned int native_scene_rigid_projective_shader_size=sizeof(native_scene_rigid_projective_shader);
// The regular build loads the point-light programs into slots 4 and 5.
alignas(4) extern const unsigned char native_points_projective_shader[]={4};
extern const unsigned int native_points_projective_shader_size=sizeof(native_points_projective_shader);
alignas(4) extern const unsigned char native_points_rigid_projective_shader[]={5};
extern const unsigned int native_points_rigid_projective_shader_size=sizeof(native_points_rigid_projective_shader);
// and the compact single-weight forms into the rigid slots 1, 3 and 5.
alignas(4) extern const unsigned char native_short_rigid_shader[]={1};
extern const unsigned int native_short_rigid_shader_size=sizeof(native_short_rigid_shader);
alignas(4) extern const unsigned char native_short_rigid_uv_shader[]={3};
extern const unsigned int native_short_rigid_uv_shader_size=sizeof(native_short_rigid_uv_shader);
alignas(4) extern const unsigned char native_short_rigid_projective_shader[]={5};
extern const unsigned int native_short_rigid_projective_shader_size=sizeof(native_short_rigid_projective_shader);
#if !defined(DUSK_GAME_DIAGNOSTICS)
// The regular build loads the fast rigid world program into slot 5.
#include "native/fast_world.hpp"
alignas(4) extern const unsigned char native_fast_rigid_projective_shader[]={5};
extern const unsigned int native_fast_rigid_projective_shader_size=sizeof(native_fast_rigid_projective_shader);
#endif
#if defined(DUSK_GAME_DIAGNOSTICS)
// The diagnostic build's probe programs (slots 11-17 and 19), each its slot number.
#include "native/fast_world.hpp"
#include "native/model_profile.hpp"
alignas(4) extern const unsigned char native_distance_projective_shader[]={11};
extern const unsigned int native_distance_projective_shader_size=sizeof(native_distance_projective_shader);
alignas(4) extern const unsigned char native_distance_rigid_projective_shader[]={12};
extern const unsigned int native_distance_rigid_projective_shader_size=sizeof(native_distance_rigid_projective_shader);
alignas(4) extern const unsigned char native_mask_weighted_shader[]={13};
extern const unsigned int native_mask_weighted_shader_size=sizeof(native_mask_weighted_shader);
alignas(4) extern const unsigned char native_mask_rigid_shader[]={14};
extern const unsigned int native_mask_rigid_shader_size=sizeof(native_mask_rigid_shader);
alignas(4) extern const unsigned char native_paired_projective_shader[]={15};
extern const unsigned int native_paired_projective_shader_size=sizeof(native_paired_projective_shader);
alignas(4) extern const unsigned char native_paired_rigid_projective_shader[]={16};
extern const unsigned int native_paired_rigid_projective_shader_size=sizeof(native_paired_rigid_projective_shader);
alignas(4) extern const unsigned char native_fast_rigid_projective_shader[]={17};
extern const unsigned int native_fast_rigid_projective_shader_size=sizeof(native_fast_rigid_projective_shader);
alignas(4) extern const unsigned char native_fogtable_rigid_projective_shader[]={19};
extern const unsigned int native_fogtable_rigid_projective_shader_size=sizeof(native_fogtable_rigid_projective_shader);
alignas(4) extern const unsigned char native_eachlight_rigid_projective_shader[]={20};
extern const unsigned int native_eachlight_rigid_projective_shader_size=sizeof(native_eachlight_rigid_projective_shader);
#endif
// The billboard program (billboard.v.pica): the last slot of each build.
#if defined(DUSK_GAME_DIAGNOSTICS)
alignas(4) extern const unsigned char native_billboard_shader[]={18};
#else
alignas(4) extern const unsigned char native_billboard_shader[]={6};
#endif
extern const unsigned int native_billboard_shader_size=sizeof(native_billboard_shader);
using namespace dusk::pica;
namespace {
std::array<Vertex,4> vertices(){
    std::array<Vertex,4> v{};
    for(unsigned i=0;i<4;++i){v[i].position={float(i&1),float(i>>1),0};v[i].normal={0,0,1};v[i].uv[0]={float(i&1),float(i>>1)};}
    return v;
}
constexpr std::array<std::uint16_t,6> indices{0,1,2,2,1,3};
Material material(){Material m;m.stages[0].rgb={Source::texture0,Source::primary,Source::constant};m.stages[0].alpha=m.stages[0].rgb;m.stages[0].rgbFunction=m.stages[0].alphaFunction=Combine::modulate;m.textureMask=1;return m;}
DrawUniforms uniforms(){DrawUniforms u;for(unsigned i=0;i<4;++i)u.viewProjection[i][i]=1;return u;}
void contracts(){
    auto v=vertices();GeometryInfo info;
    assert(inspectGeometry(v,indices,info)&&info.highestBone==0&&info.bytes==256&&info.rigidFirst);
    auto wide=v;wide[0].position[0]=-99305.1953125f;wide[0].normal[0]=1.9517822265625f;
    assert(inspectGeometry(wide,indices,info));
    wide[0].position[0]=0x1p20f;wide[0].normal[0]=-2;assert(inspectGeometry(wide,indices,info));
    wide[0].position[0]=std::nextafter(0x1p20f,INFINITY);assert(!inspectGeometry(wide,indices,info));
    wide=v;wide[0].normal[0]=std::nextafter(2.f,INFINITY);assert(!inspectGeometry(wide,indices,info));
    for(auto bits:{1u,0x80000001u,0x7f800001u,0x7fc00000u,0xff800000u}){
        wide=v;wide[0].position[0]=std::bit_cast<float>(bits);assert(!inspectGeometry(wide,indices,info));
    }
    auto broken=v;broken[0].weights={254,0,0,0};assert(!inspectGeometry(broken,indices,info));
    broken=v;broken[0].boneRows[0]=1;assert(!inspectGeometry(broken,indices,info));
    broken=v;broken[0].boneRows[0]=45;assert(inspectGeometry(broken,indices,info)&&info.highestBone==15&&info.rigidFirst);
    broken=v;broken[0].boneRows[0]=48;assert(!inspectGeometry(broken,indices,info));
    broken=v;broken[0].position[0]=std::numeric_limits<float>::infinity();assert(!inspectGeometry(broken,indices,info));
    broken=v;broken[0].uv[0][0]=0x1p-80f;assert(!inspectGeometry(broken,indices,info));
    auto badIx=indices;badIx[5]=4;assert(!inspectGeometry(v,badIx,info));assert(!inspectGeometry(v,std::span(indices).first(5),info));
    broken=v;broken[0].weights={64,64,64,63};broken[0].boneRows={0,3,6,21};assert(inspectGeometry(broken,indices,info)&&info.highestBone==7&&!info.rigidFirst);
    auto u=uniforms();assert(!validateUniforms(u,7));u.palette.count=8;assert(validateUniforms(u,7));
    // Eight matrices with their normal rows, sixteen without: those are neither read nor checked.
    u.palette.count=9;assert(!validateUniforms(u,7));u.palette.form=NormalForm::posed;assert(validateUniforms(u,8)&&!validateUniforms(u,9));
    u.palette.count=16;assert(validateUniforms(u,15));u.palette.form=NormalForm::mirrored;assert(validateUniforms(u,15)&&!validateUniforms(u,16));
    u.palette.position[47][3]=NAN;assert(!validateUniforms(u,15));u.palette.count=15;assert(validateUniforms(u,14));u.palette.position[47][3]=0;
    u.palette.count=17;assert(!validateUniforms(u,15));u.palette.count=8;u.palette.form=NormalForm(3);assert(!validateUniforms(u,7));
    u.palette.form=NormalForm::posed;u.palette.normal[23][0]=300;assert(validateUniforms(u,7));u.palette.form=NormalForm::rows;assert(!validateUniforms(u,7));
    u.palette=Palette::identity();u.palette.count=8;assert(validateUniforms(u,7));
    {   // Matrices without a place become points at the sound one before them,
        // the first ones at the first sound one; a whole palette is left alone.
        for(auto form:{NormalForm::rows,NormalForm::posed}){
            const bool rows=form==NormalForm::rows;Palette p=Palette::identity();p.count=rows?6:14;p.form=form;
            for(unsigned n=0;n<p.count;++n)for(unsigned r=0;r<3;++r){p.position[3*n+r][3]=float(10*n+r);if(rows)p.normal[3*n+r][(r+1)%3]=float(n+1);}
            const Palette whole=p;assert(mendPalette(p)==p.count&&!std::memcmp(&p,&whole,sizeof p));
            p.position[1][2]=NAN;p.position[9][0]=INFINITY;p.position[14][3]=0x1p21f;if(rows)p.normal[13][1]=300;else p.position[12][1]=40000;
            const Palette lost=p;assert(!validPalette(p)&&mendPalette(p)==p.count-3&&validPalette(p));
            for(unsigned n=0;n<p.count;++n){
                const unsigned from=n==0?1:n==3||n==4?2:n;
                for(unsigned r=0;r<3;++r){
                    for(unsigned c=0;c<4;++c)assert(p.position[3*n+r][c]==(from==n?lost.position[3*n+r][c]:whole.position[3*from+r][c]*(c==3?1.f:0x1p-12f)));
                    if(rows)assert(p.normal[3*n+r]==whole.normal[3*from+r]);
                }
            }
            for(unsigned n=0;n<p.count;++n)p.position[3*n][0]=NAN;
            assert(!mendPalette(p)&&validPalette(p));
            for(unsigned n=0;n<p.count;++n)for(unsigned r=0;r<3;++r)assert((p.position[3*n+r]==Row{0,0,0,r==2?1024.f:0.f}));
        }
        Palette p;p.count=0;p.position[0][0]=NAN;assert(mendPalette(p)==0);p.count=9;assert(mendPalette(p)==9&&!validPalette(p)); // Not its business.
        p.position[0][0]=0x1p-70f;p.count=1;p.form=NormalForm::posed;assert(!validPalette(p)&&!mendPalette(p)&&validPalette(p));
    }
    {   // A number under 2^-62 is zero on the PICA, and settled it is written so: every one of a draw's.
        constexpr float least=0x1p-62f;const float under=std::nextafter(least,0.f);
        for(const float sign:{1.f,-1.f}){
            for(const float x:{0.f,least,1.f,40000.f,INFINITY})assert(settled(sign*x)==sign*x);
            for(const float x:{under,0x1p-126f,0x1p-149f})assert(settled(sign*x)==0&&!validRow({0,sign*x,0,0})&&!validRow({0,0,0,sign*x}));
        }
        assert(std::isnan(settled(NAN))&&validRow({0,least,-32768,-0x1p20f})&&!validRow({0,0,32769,0})&&!validRow({0,0,0,NAN}));
        auto whole=uniforms();whole.lit=true;whole.palette.count=2;whole.pointCount=1;
        whole.points[0].position={1,2,3};whole.points[0].color={.5f,.5f,.5f};whole.points[0].direction={0,0,1};whole.points[0].alpha=.5f;
        whole.linearFog.supplied=whole.linearFog.enabled=whole.linearFog.radial=true;whole.linearFog.start=-5;whole.linearFog.end=1000;
        whole.linearFog.center=120;whole.linearFog.canvasWidth=whole.linearFog.viewportWidth=240;whole.linearFog.radius.fill(1);
        auto moving=uniforms();moving.motionWidth=64;moving.motionPhase=.5f;
        const auto numbers=[](DrawUniforms& u){
            std::vector<float*> all;const auto add=[&](auto& list){for(float& x:list)all.push_back(&x);};
            for(unsigned n=0;n<3*u.palette.count;++n){add(u.palette.position[n]);add(u.palette.normal[n]);}
            for(auto& row:u.viewProjection)add(row);
            for(auto& uv:u.uvTransforms){for(auto& row:uv.rows)add(row);add(uv.offset);}
            for(auto& row:u.projective.rows)add(row);
            for(auto& light:u.lights){add(light.toward);add(light.color);}
            auto& p=u.points[0];
            if(u.pointCount){add(p.position);add(p.color);add(p.falloff);add(p.direction);add(p.angle);all.push_back(&p.alpha);}
            if(u.linearFog.enabled)for(float* x:{&u.linearFog.start,&u.linearFog.end,&u.linearFog.center})all.push_back(x);
            if(u.motionWidth)all.push_back(&u.motionPhase);
            add(u.ambient);return all;
        };
        for(auto* sound:{&whole,&moving}){
            const auto kept=*sound;assert(validateUniforms(*sound,sound->palette.count-1)&&!settleUniforms(*sound)&&!std::memcmp(sound,&kept,sizeof kept));
            for(std::size_t n=0;n<numbers(*sound).size();++n){
                auto wanted=*sound,given=*sound;*numbers(wanted)[n]=0;*numbers(given)[n]=n&1?-under:under;
                assert(!validateUniforms(given,0)&&settleUniforms(given)&&!std::memcmp(&given,&wanted,sizeof given));
            }
        }
        // Rows that are not read are left as they are, and so is what is no number.
        whole.palette.normal[23][0]=whole.palette.position[47][0]=under;assert(!settleUniforms(whole)&&whole.palette.position[47][0]==under);
        whole.palette.form=NormalForm::posed;whole.palette.normal[0][1]=under;assert(!settleUniforms(whole)&&validateUniforms(whole,1));
        whole.viewProjection[0][0]=NAN;assert(!settleUniforms(whole)&&!validateUniforms(whole,1));
    }
    u.lights[0].toward={1,1,1};assert(!validateUniforms(u,7));u.lights[0].toward={1,0,0};assert(validateUniforms(u,7));
    u.viewProjection[0][0]=std::numeric_limits<float>::quiet_NaN();assert(!validateUniforms(u,7));
    u=uniforms();u.palette.position[0][3]=0x1p20f;u.viewProjection[0][3]=-0x1p20f;assert(validateUniforms(u,0));
    u.palette.position[0][0]=std::nextafter(32768.f,INFINITY);assert(!validateUniforms(u,0));
    u=uniforms();u.uvTransforms[2].rows[0]={32768,-32768,32768};assert(validateUniforms(u,0));
    u.uvTransforms[2].source=UvTransform::normalSource;assert(validateUniforms(u,0));
    u.uvTransforms[2].offset={0x1p20f,0};assert(!validateUniforms(u,0));u.uvTransforms[2].offset={};
    u.uvTransforms[2].source=UvTransform::colorSource;assert(validateUniforms(u,0));
    u.uvTransforms[2].source=UvTransform::ownNormalSource;assert(validateUniforms(u,0));
    // One normal a draw: posed by the palette or the vertex's own, not both.
    u.uvTransforms[1].source=UvTransform::normalSource;assert(!validateUniforms(u,0));
    u.uvTransforms[1].source=UvTransform::ownNormalSource;assert(validateUniforms(u,0));
    u.projective.enabled=true;u.projective.rows={{{1,0,0,0},{0,1,0,0},{0,0,1,0}}};
    u.projective.source=PositionSource::ownNormal;assert(validateUniforms(u,0));
    u.projective.source=PositionSource::normal;assert(!validateUniforms(u,0));
    u.uvTransforms[1].source=u.uvTransforms[2].source=UvTransform::normalSource;assert(validateUniforms(u,0));
    u.projective={};u.uvTransforms[1]=UvTransform::identity(1);
    u.uvTransforms[2].source=UvTransform::ownNormalSource+1;assert(!validateUniforms(u,0));
    for(auto bits:{1u,0x7f800001u,0x7fc00000u,0xff800000u}){
        u=uniforms();u.uvTransforms[0].rows[1][2]=std::bit_cast<float>(bits);assert(!validateUniforms(u,0));
        u=uniforms();u.projective.rows[2][0]=std::bit_cast<float>(bits);assert(!validateUniforms(u,0));
    }
    u=uniforms();u.projective.source=PositionSource(255);assert(!validateUniforms(u,0));
    u=uniforms();u.projective.enabled=true;u.projective.rows[2]={};assert(!validateUniforms(u,0));
    auto m=material();assert(validateMaterial(m));m.textureMask=0;assert(!validateMaterial(m));
    assert(validateMaterial(Material::vertexColor()));
    for(unsigned i=0;i<3;++i)assert(validateMaterial(Material::textured(i)));
    assert(!validateMaterial(Material::textured(3)));
    m=material();m.stages[0].alphaFunction=Combine::dot3;assert(!validateMaterial(m));
    m=material();m.stages[0].rgb[0]=Source(255);assert(!validateMaterial(m));
    m=material();m.stages[0].rgb[0]=Source::previous;assert(!validateMaterial(m));
    m=material();m.bufferRgbMask=16;assert(!validateMaterial(m));
    m=material();m.fog=true;m.fogValues[1]=-1;assert(!validateMaterial(m));
    m=material();m.customBlend.color=BlendEquation(255);assert(!validateMaterial(m));
    m=material();m.customBlend.alphaSource=BlendFactor(255);assert(!validateMaterial(m));
    // Independent sum of authored mip payloads over all accepted dimensions.
    unsigned cases=0;
    for(unsigned fmt=0;fmt<6;++fmt)for(unsigned w=8;w<=1024;w*=2)for(unsigned h=8;h<=1024;h*=2){
        std::size_t sum=0;unsigned a=w,b=h;
        for(unsigned level=1;a>=8&&b>=8;++level,a/=2,b/=2){
            const unsigned bits[]{32,16,4,8,16,8};sum+=std::size_t(a)*b*bits[fmt]/8;
            TextureInfo t{std::uint16_t(w),std::uint16_t(h),TextureFormat(fmt)};t.mipLevels=level;
            assert(textureBytes(t)==sum);++cases;
            t.mipLevels=9;assert(!textureBytes(t));
        }
    }
    assert(!textureBytes({7,8,TextureFormat::rgba8}));
    std::printf("PASS native asset/uniform/material validation and %u independent mip sizes\n",cases);
}
void renderer(){
    using namespace nativeMock;
    auto r=std::make_unique<Renderer>();Limits limits;limits.meshBytes=4096;limits.textureBytes=4096;limits.transientBytes=16384;limits.drawsPerFrame=4;
    auto tooSmall=limits;tooSmall.textureBytes=1;assert(!r->initialize(tooSmall));assert(allocations.empty());
    for(unsigned shader=1;shader<=6;++shader){
        failParseAt=parseCalls+shader;assert(!r->initialize(limits));assert(liveBinaries==0&&liveShaders==0&&allocations.empty());failParseAt=0;
        failSetShaderAt=setShaderCalls+shader;assert(!r->initialize(limits));assert(liveBinaries==0&&liveShaders==0&&allocations.empty());failSetShaderAt=0;
    }
    failAllocationAt=allocationCalls+1;assert(!r->initialize(limits));assert(allocations.empty());failAllocationAt=0;
    failPublication=true;assert(!r->initialize(limits));assert(allocations.empty());failPublication=false;
    assert(r->initialize(limits));assert(allocations.size()==2&&r->statistics().textureBytes==256);
    auto v=vertices();auto m=material();auto u=uniforms();
    failAllocationAt=allocationCalls+1;
    assert(!r->createMesh(v,indices)&&r->error()==Error::allocation);
    failAllocationAt=0;
    failPublication=true;assert(!r->createMesh(v,indices));assert(r->error()==Error::publication);failPublication=false;
    assert(r->statistics().meshBytes==0&&allocations.size()==2);
    auto mesh=r->createMeshBytes(std::as_bytes(std::span(v)),std::as_bytes(std::span(indices)));assert(mesh&&r->statistics().meshBytes==256);
    std::array<std::byte,256> pixels{};
    assert(!r->createTexture({8,8,TextureFormat::rgba8},std::span(pixels).first(255)));
    for(bool immutable:{false,true}){
        failAllocationAt=allocationCalls+1;
        assert(!r->createTexture({8,8,TextureFormat::rgba8},pixels,immutable)&&r->error()==Error::allocation);
        failAllocationAt=0;
        assert(r->statistics().textureBytes==256);
    }
    auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(tex);
    auto mat=r->createMaterial(m);assert(mat);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    assert(!r->draw(mesh,mat,{tex,{},{}},u)&&r->error()==Error::protocol);
    assert(r->begin(&target));assert(r->clear(0,0));assert(r->scissor(0,0,240,400));assert(!r->scissor(0,0,241,400));
    int other;tls=&other;assert(!r->release(mesh)&&r->error()==Error::wrongThread);tls=&tlsValue;
    assert(r->draw(mesh,mat,{tex,{},{}},u));assert(draws==1&&buffer.stride==60&&attributes.count==8);
    assert(selectedShader==1);
    assert(r->statistics().rigidDraws==1&&r->statistics().weightedDraws==0);
    assert(!r->clear(0,0)&&r->error()==Error::protocol);
    assert(env[0].rgb==GPU_MODULATE&&env[0].srcRgb==GPU_TEVSOURCES(GPU_TEXTURE0,GPU_PRIMARY_COLOR,GPU_CONSTANT));
    assert(nativeMock::uniforms[48][0]==1&&nativeMock::uniforms[52][3]==0); // Native row order and unlit control.
    assert(!r->createMaterial(m)&&r->error()==Error::protocol);
    assert(!r->draw(mesh,mat,{},u)&&r->error()==Error::invalidHandle&&draws==1);
    // One transient batch of 32 native quads, one indexed submission, no CPU
    // transform/command decoding. The mock checks actual publication addresses.
    std::array<Vertex,128> batch{};std::array<std::uint16_t,192> batchIx{};
    for(unsigned q=0;q<32;++q){
        for(unsigned i=0;i<4;++i)batch[4*q+i]=v[i];
        for(unsigned i=0;i<6;++i)batchIx[6*q+i]=std::uint16_t(4*q+indices[i]);
    }
    assert(r->drawTransient(batch,batchIx,mat,{tex,{},{}},u));assert(draws==2&&r->statistics().transientBytes>0);
    failBuffer=true;assert(!r->draw(mesh,mat,{tex,{},{}},u)&&r->error()==Error::backend&&draws==2);failBuffer=false;
    assert(r->draw(mesh,mat,{tex,{},{}},u)&&r->draw(mesh,mat,{tex,{},{}},u));
    assert(!r->draw(mesh,mat,{tex,{},{}},u)&&r->error()==Error::budget&&draws==4);
    auto freeBefore=frees;assert(r->release(mesh)&&r->release(tex)&&r->release(mat));
    assert(frees==freeBefore&&r->statistics().meshBytes==256);assert(r->end());
    assert(!r->begin(&target)&&r->error()==Error::busy&&frees==freeBefore);
    // Exact retirement barrier: a real backend's NONBLOCK FrameBegin must
    // complete the prior queue. No busy call may recycle retired GPU storage.
    complete();assert(r->begin(&target));assert(frees==freeBefore+2&&r->statistics().meshBytes==0&&r->statistics().textureBytes==256);
    assert(!r->draw(mesh,mat,{tex,{},{}},u)&&r->error()==Error::invalidHandle);
    auto mesh2=r->createMesh(v,indices);auto tex2=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    m.fog=true;for(unsigned i=0;i<256;++i)m.fogValues[i]=float(i)/255;
    auto mat2=r->createMaterial(m);assert(mesh2&&tex2&&mat2&&mesh2.value!=mesh.value&&tex2.value!=tex.value&&mat2.value!=mat.value);
    assert(r->draw(mesh2,mat2,{tex2,{},{}},u));assert(fog);
    auto p=reinterpret_cast<std::uintptr_t>(fog),a=reinterpret_cast<std::uintptr_t>(r.get());assert(p>=a&&p-a<sizeof(Renderer));
    QuadBatch ordered(*r);Quad quad;
    for(unsigned i=0;i<4;++i){quad.corners[i]=v[i].position;quad.uv[i]=v[i].uv;quad.colors[i]=v[i].color;}
    assert(ordered.begin(mat2,{tex2,{},{}},u));auto beforeBatch=draws;
    for(unsigned i=0;i<33;++i)assert(ordered.append(quad));
    assert(ordered.pending()==1&&ordered.submissions()==1&&draws==beforeBatch+1);
    assert(ordered.end()&&draws==beforeBatch+2&&ordered.submissions()==2);
    assert(ordered.begin(mat2,{tex2,{},{}},u)&&ordered.append(quad));
    assert(!r->releaseAfterContextDestroyed()&&r->error()==Error::protocol);
    assert(r->end());complete();assert(r->begin(&target));
    assert(!ordered.flush()&&ordered.failed()&&draws==beforeBatch+2); // No packet survives a frame boundary.
    assert(!ordered.end());
    QuadBatch clipped(*r);assert(clipped.begin(mat2,{tex2,{},{}},u)&&clipped.append(quad));
    assert(r->scissor(0,0,100,100));assert(!clipped.end()&&clipped.failed()&&draws==beforeBatch+2);
    QuadBatch interleaved(*r);assert(interleaved.begin(mat2,{tex2,{},{}},u)&&interleaved.append(quad));
    assert(r->draw(mesh2,mat2,{tex2,{},{}},u));
    assert(!interleaved.end()&&interleaved.failed()&&draws==beforeBatch+3); // No transparent-order reordering.
    C3D_RenderTarget depthless{{reinterpret_cast<void*>(3),240,400,nullptr}};
    assert(r->target(&depthless));
    assert(!r->draw(mesh2,mat2,{tex2,{},{}},u)&&r->error()==Error::invalidAsset&&draws==beforeBatch+3);
    const auto queueBefore=queueEvents.size();assert(pendingDraws==1);
    assert(!r->clear(0,0));assert(queueEvents.size()==queueBefore&&pendingDraws==1);
    assert(r->clear(0,0,true,false));
    assert(queueEvents.size()==queueBefore+2&&queueEvents[queueBefore]==1&&queueEvents.back()==2&&pendingDraws==0);
    assert(r->end());complete();contextDestroyed=true; // Test frontend's completed C3D_Fini substitute.
    assert(r->releaseAfterContextDestroyed()&&allocations.empty()&&!liveBinaries&&!liveShaders);assert(!r->begin(&target));
    std::puts("PASS actual native backend against explicit SDK substitutes: publication, ownership, ordered batching, stale handles, retired budgets, NONBLOCK barrier and failure injection");
}
// Intermediate chains (Route): passes into the intermediate colour buffer with
// the main target's depth borrowed, the composite back in the main target with
// its screen-position projection, the scissor kept, and the version 4 pack.
void intermediateChains(){
    using namespace nativeMock;
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();auto mesh=r->createMesh(v,indices);const auto targets=chainTargets;
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    auto first=Material::textured();first.route=Route::intermediateFirst;first.blend=Blend::custom;first.depthWrite=false;
    assert(!validateMaterial([&]{auto x=first;x.depthWrite=true;return x;}()));
    assert(!validateMaterial([&]{auto x=first;x.alpha=Compare::greater;return x;}()));
    auto later=first;later.route=Route::intermediate;later.alphaWrite=false;
    auto composite=Material::textured();composite.route=Route::composite;composite.blend=Blend::alpha;composite.depthWrite=false;
    composite.stages[0].rgbFunction=composite.stages[0].alphaFunction=Combine::replace;composite.stages[0].rgb[0]=composite.stages[0].alpha[0]=Source::texture0;
    assert(!validateMaterial([&]{auto x=composite;x.textureMask=2;return x;}())); // Unit0 must read the intermediate.
    assert(validateMaterial([&]{auto x=composite;x.textureMask=3;return x;}())); // Units 1-2 may finish the expression.
    assert(!validateMaterial([&]{auto x=composite;x.fogAfter=true;return x;}()));
    auto a=r->createMaterial(first),b=r->createMaterial(later),c=r->createMaterial(composite);assert(mesh&&tex&&a&&b&&c);
    // No free slot, as with many models and 2D images: the chains' image has
    // its own since the start.
    while(r->createTexture({8,8,TextureFormat::rgba8},pixels));
    assert(!std::strcmp(r->resourceFailure(),"Texture handles"));
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    auto u=uniforms();
    for(unsigned n=0;n<4;++n)u.viewProjection[n]={float(n)+1,0.5f*float(n),0.25f,float(3-n)};
    assert(!r->draw(mesh,b,{tex,{},{}},u)&&r->error()==Error::protocol);
    assert(!r->draw(mesh,c,{},u)&&r->error()==Error::protocol&&r->statistics().intermediateRefused==2);
    assert(r->scissor(10,20,200,300));
    const auto events=queueEvents.size();
    assert(r->draw(mesh,a,{tex,{},{}},u)&&chainTargets==targets+1&&r->statistics().intermediateChains==0);
    assert((scissor==std::array<unsigned,5>{unsigned(GPU_SCISSOR_NORMAL),10,20,200,300}));
    assert(r->draw(mesh,b,{tex,{},{}},u));
    const auto draws0=draws;
    assert(r->draw(mesh,c,{},u)&&draws==draws0+1&&r->statistics().intermediateChains==1);
    assert(queueEvents.size()>events); // The passes' list went out before the copy read the intermediate.
    assert((scissor==std::array<unsigned,5>{unsigned(GPU_SCISSOR_NORMAL),10,20,200,300}));
    const auto& p=u.viewProjection;
    for(unsigned k=0;k<4;++k){
        assert(nativeMock::uniforms[64][k]==(p[0][k]+p[3][k])*(120.f/256.f));
        assert(nativeMock::uniforms[65][k]==p[1][k]*(200.f/512.f)+p[3][k]*(312.f/512.f));
        assert(nativeMock::uniforms[66][k]==p[3][k]);
    }
    assert(nativeMock::uniforms[67][0]==1.f&&nativeMock::textures[0]->width==256&&nativeMock::textures[0]->height==512);
    assert(!r->draw(mesh,c,{},u)&&r->error()==Error::protocol); // One composite a chain.
    // A chain left without its composite is dropped by the next one.
    assert(r->draw(mesh,a,{tex,{},{}},u)&&r->draw(mesh,a,{tex,{},{}},u)&&r->draw(mesh,c,{},u)&&chainTargets==targets+1&&r->statistics().intermediateChains==2);
    C3D_RenderTarget small{{reinterpret_cast<void*>(3),256,128,reinterpret_cast<void*>(4)}};assert(r->target(&small));
    assert(!r->draw(mesh,a,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    assert(r->end());complete();
    assert(r->releaseAfterContextDestroyed());
    // Version 4 material pack: the route byte; the composite's unit0 has no image ID.
    std::vector<std::byte> pack(32+32+64);
    auto put=[&](std::size_t at,std::uint32_t x){for(unsigned n=0;n<4;++n)pack[at+n]=std::byte((x>>(8*n))&255);};
    std::memcpy(pack.data(),"DUSKMT01",8);put(8,4);put(12,unsigned(pack.size()));put(16,1);put(20,32);put(24,32);
    put(32,7u<<16|5);put(36,64);put(40,64);
    auto payload=std::span(pack).subspan(64);
    payload[0]=std::byte{1};payload[1]=std::byte{1};payload[2]=std::byte(unsigned(Blend::custom));payload[3]=std::byte(unsigned(Cull::back));
    payload[4]=std::byte(unsigned(Compare::greaterEqual));payload[5]=std::byte(unsigned(Compare::greater));payload[6]=std::byte{1|4|8};payload[10]=std::byte(unsigned(Route::composite));
    payload[32+0]=std::byte(unsigned(Source::texture0));payload[32+3]=std::byte(unsigned(Source::texture0));
    auto seal=[&]{put(44,crc32(std::span<const std::byte>(payload)));put(28,crc32(std::span<const std::byte>(pack).first(28),std::span<const std::byte>(pack).subspan(32,32)));};
    seal();MaterialPack bank;MaterialView view;Material out;
    assert(MaterialPack::open(pack,bank)==PackError::none&&bank.material(7u<<16|5,view)==PackError::none&&view.state.route==Route::composite&&view.state.textureMask==1);
    assert(instantiateMaterial(view,nullptr,out)&&out.route==Route::composite);
    put(8,3);seal();assert(MaterialPack::open(pack,bank)==PackError::none&&bank.material(7u<<16|5,view)==PackError::layout); // Version 3 has no route byte.
    std::puts("PASS intermediate chains: passes into the intermediate with the main depth borrowed, composite with screen-position projection, kept scissor, version 4 route byte");
}
// Pixel override (game::setShapePixel, mDoExt_invJntPacket): the depth-only
// pass keeps the material's alpha test and cull and writes depth only with
// GX_LEQUAL (reversed: GEQUAL), no blend; 2 is l_invisibleMat (alpha test off,
// GX_CULL_BACK). An equal/no-update later pass of a split material draws
// nothing; intermediate passes are untouched. Changed state is re-emitted.
void pixelOverrides(){
    using namespace nativeMock;
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();auto mesh=r->createMesh(v,indices);
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    auto cut=Material::textured();cut.alpha=Compare::greater;cut.alphaReference=0x80;cut.cull=Cull::back;cut.blend=Blend::alpha;cut.depthWrite=false;
    auto later=Material::textured();later.depth=Compare::equal;later.depthWrite=false;later.blend=Blend::additive;
    auto first=Material::textured();first.route=Route::intermediateFirst;first.blend=Blend::custom;first.depthWrite=false;
    auto composite=Material::textured();composite.route=Route::composite;composite.blend=Blend::alpha;composite.depthWrite=false;
    composite.stages[0].rgbFunction=composite.stages[0].alphaFunction=Combine::replace;composite.stages[0].rgb[0]=composite.stages[0].alpha[0]=Source::texture0;
    auto rock=cut;rock.blend=Blend::custom;rock.depthWrite=true;
    auto stone=r->createMaterial(rock);assert(stone);
    auto a=r->createMaterial(cut),b=r->createMaterial(later),c=r->createMaterial(first),d=r->createMaterial(composite);assert(mesh&&tex&&a&&b&&c&&d);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    auto u=uniforms();
    const std::array<u32,6> none{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO};
    const u32 cutTest=1u|(u32(GPU_GREATER)<<4)|(0x80u<<8);
    for(unsigned alpha:{24u,128u,254u,255u}){
        r->setShapeOpacity(alpha);
        assert(r->draw(mesh,stone,{tex,{},{}},u)&&writeMask==31&&c3dState().effect.alphaTest==cutTest);
        if(alpha!=255)assert(blendState[2]==GPU_CONSTANT_ALPHA&&blendState[3]==GPU_ONE_MINUS_CONSTANT_ALPHA&&
                             c3dState().effect.blendClr==alpha<<24);
        else assert(blendState==none);
    }
    assert(r->draw(mesh,a,{tex,{},{}},u)&&depthFn==GPU_GEQUAL&&writeMask==15&&blendState!=none);
    r->setPixelOverride(1);auto draws0=draws;
    assert(r->draw(mesh,a,{tex,{},{}},u)&&draws==draws0+1);
    assert(depthFn==GPU_GEQUAL&&writeMask==16&&blendState==none);
    assert(c3dState().effect.alphaTest==cutTest&&c3dState().effect.cullMode==u32(GPU_CULL_BACK_CCW)); // Material's own kept.
    c3dState().flags=0;assert(r->draw(mesh,a,{tex,{},{}},u)&&!(c3dState().flags&nativeMock::c3d::flagEffect)); // Repetition detected.
    draws0=draws;assert(r->draw(mesh,b,{tex,{},{}},u)&&r->error()==Error::none&&draws==draws0); // Later pass: nothing.
    r->setPixelOverride(2);
    assert(r->draw(mesh,a,{tex,{},{}},u)&&depthFn==GPU_GEQUAL&&writeMask==16&&blendState==none);
    assert(c3dState().effect.alphaTest==(u32(GPU_ALWAYS)<<4)&&c3dState().effect.cullMode==u32(GPU_CULL_FRONT_CCW));
    // A chain still fills its intermediate with its own state; the composite takes the override.
    r->setPixelOverride(1);
    assert(r->draw(mesh,c,{tex,{},{}},u)&&writeMask==15); // Colour written: no override.
    assert(r->draw(mesh,d,{},u)&&writeMask==16&&blendState==none&&r->statistics().intermediateChains==1);
    r->setPixelOverride(0);
    assert(r->draw(mesh,a,{tex,{},{}},u)&&writeMask==15&&blendState!=none&&c3dState().effect.alphaTest==cutTest);
    draws0=draws;assert(r->draw(mesh,b,{tex,{},{}},u)&&draws==draws0+1&&depthFn==GPU_EQUAL);
    // Solid: the colour replaces the picture and the depth is written; what the
    // draw leaves in the target's alpha, its test and its cull are its own.
    const auto adds=blendState;const auto addsMask=writeMask;
    r->setPixelOverride(solidPixels);
    assert(r->draw(mesh,a,{tex,{},{}},u)&&depthFn==GPU_GEQUAL&&writeMask==31&&c3dState().effect.alphaTest==cutTest);
    assert((blendState==std::array<u32,6>{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ONE_MINUS_SRC_ALPHA}));
    draws0=draws;assert(r->draw(mesh,b,{tex,{},{}},u)&&draws==draws0+1&&depthFn==GPU_EQUAL&&blendState==adds&&writeMask==addsMask);
    // What an actor wrote (writtenPixels): the colour's blend and the depth
    // write. A chain's passes keep their own, its composite takes them.
    static_assert(writtenPixels(PixelBlend::replace,true)==solidPixels);
    for(const auto blend:{PixelBlend::replace,PixelBlend::over,PixelBlend::add})for(const bool depth:{true,false}){
        const auto written=writtenPixels(blend,depth);assert(writtenBlend(written)==blend&&writtenDepth(written)==depth&&!depthOnlyPixels(written));
        r->setPixelOverride(written);
        const std::array<u32,6> state{GPU_BLEND_ADD,GPU_BLEND_ADD,blend==PixelBlend::replace?u32(GPU_ONE):u32(GPU_SRC_ALPHA),
            blend==PixelBlend::replace?u32(GPU_ZERO):blend==PixelBlend::over?u32(GPU_ONE_MINUS_SRC_ALPHA):u32(GPU_ONE),GPU_ONE,GPU_ONE_MINUS_SRC_ALPHA};
        const u32 mask=depth?31:15;
        assert(r->draw(mesh,a,{tex,{},{}},u)&&depthFn==GPU_GEQUAL&&writeMask==mask&&blendState==state&&c3dState().effect.alphaTest==cutTest);
        assert(r->draw(mesh,b,{tex,{},{}},u)&&depthFn==GPU_EQUAL&&blendState==adds&&writeMask==addsMask);
        assert(r->draw(mesh,c,{tex,{},{}},u)&&writeMask==15&&blendState==none&&r->draw(mesh,d,{},u)&&writeMask==mask&&blendState==state);
    }
    r->setPixelOverride(writtenPixels(PixelBlend::add,false)+1); // Unknown: the material's own.
    assert(r->draw(mesh,a,{tex,{},{}},u)&&writeMask==15&&(blendState==std::array<u32,6>{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ONE_MINUS_SRC_ALPHA}));
    r->setPixelOverride(ownPixels);
    assert(r->end());complete();assert(r->releaseAfterContextDestroyed());
    std::puts("PASS pixel override: depth-only invisible-joint pass keeps alpha test and cull, l_invisibleMat variant, later split passes skipped, chains composite-only, repetition detected, solid colour with its depth, an actor's blend and depth write");
}
// The one alpha of a whole material (contracts.hpp constantAlpha), and the
// see-through bodies whose joint and material packets share one draw.
void solidBodies(){
    Material m=Material::textured();auto& s=m.stages;
    assert(constantAlpha(m)==0); // The texture's.
    const auto alpha=[&](unsigned n,Combine f,Source a,Source b=Source::constant){s[n].alphaFunction=f;s[n].alpha[0]=a;s[n].alpha[1]=b;};
    s[0].constant=0xff000000;alpha(0,Combine::replace,Source::constant);assert(constantAlpha(m)==opaqueAlpha);
    s[0].constant=0xfe000000;assert(constantAlpha(m)==0);
    s[0].constantBindings[3]=12;assert(constantAlpha(m)==12); // Colour 2's alpha.
    s[0].alphaScale=1;assert(constantAlpha(m)==0);s[0].alphaScale=0;
    // Through a second stage: times 1, times another value, times a texture.
    m.stageCount=2;s[1]=s[0];s[1].constantBindings={};s[1].constant=0xff000000;
    alpha(1,Combine::modulate,Source::previous);assert(constantAlpha(m)==12);
    alpha(1,Combine::modulate,Source::constant,Source::previous);assert(constantAlpha(m)==12);
    s[1].constantBindings[3]=16;assert(constantAlpha(m)==0);
    s[1].constantBindings={};alpha(1,Combine::modulate,Source::previous,Source::texture0);assert(constantAlpha(m)==0);
    alpha(1,Combine::add,Source::previous);assert(constantAlpha(m)==0);
    s[1].alphaOperand[0]=AlphaOperand::oneMinusAlpha;alpha(1,Combine::replace,Source::previous);assert(constantAlpha(m)==0);
    s[1].alphaOperand[0]=AlphaOperand::alpha;
    // The buffer holds what the stage two before left in it.
    m.stageCount=3;s[2]=s[1];s[1].constant=0;alpha(1,Combine::replace,Source::constant);alpha(2,Combine::replace,Source::buffer);
    m.bufferColor=0;assert(constantAlpha(m)==0);m.bufferColor=0xff000000;assert(constantAlpha(m)==opaqueAlpha);
    m.bufferAlphaMask=1;assert(constantAlpha(m)==12);
    m.bufferAlphaMask=2;assert(constantAlpha(m)==opaqueAlpha); // Stage 1's is not there yet.

    SolidShapes table;std::array<std::uint32_t,3*8> memory{};
    const auto model=[&](unsigned n)->const void*{return &memory[8*n];};
    assert(!table.find(model(0),1));
    table.enter(model(0));table.enter(nullptr);table.enter(model(0));assert(table.size()==1&&!table.find(model(1),1));
    auto* body=table.find(model(0),1);assert(body&&!body->coloured&&!body->solid);
    body->coloured=5;body->solid=2;assert(table.find(model(0),1)->coloured==5);
    body=table.find(model(0),2);assert(!body->coloured&&!body->solid); // Another picture of the same list.
    table.enter(model(1));assert(table.find(model(1),2)&&table.find(model(0),2)==body);
    table.clear();assert(!table.size()&&!table.find(model(0),2));
    std::vector<std::uint64_t> many(4*(SolidShapes::capacity+4));
    for(unsigned n=0;n<SolidShapes::capacity+4;++n)table.enter(&many[4*n]);
    assert(table.size()==SolidShapes::capacity&&table.find(&many[0],3)&&!table.find(&many[4*SolidShapes::capacity],3)); // Full: both passes.
    std::puts("PASS solid shapes: one alpha through constants, products, stages and the buffer; bodies kept by picture and list");
}
// Direct passes (material pack version 5): a translucent material over the
// one-pass limits drawn straight into the picture. The first pass leaves its
// alpha in the target (the alpha test only in a depth-only pass); a later one
// adds by it, is fogged towards black, and neither a depth-only pass nor the
// shadow silhouettes see it. A distance fade scales the alpha the first pass
// writes, also when it writes nothing else.
void directPasses(){
    using namespace nativeMock;
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();auto mesh=r->createMesh(v,indices);
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    auto first=Material::textured();first.depthWrite=false;first.blend=Blend::custom;first.perDrawFog=true;
    first.customBlend.colorSource=BlendFactor::sourceAlpha;first.customBlend.colorDestination=BlendFactor::oneMinusSourceAlpha;
    first.alpha=Compare::greaterEqual;first.alphaReference=1;first.alphaTestDepthOnly=true;
    auto later=Material::textured();later.depthWrite=later.alphaWrite=false;later.blend=Blend::custom;later.perDrawFog=true;later.fogBlack=later.laterPass=true;
    later.customBlend={BlendEquation::add,BlendEquation::add,BlendFactor::destinationAlpha,BlendFactor::one,BlendFactor::zero,BlendFactor::one};
    auto mask=first;mask.perDrawFog=mask.colorWrite=false;
    const auto changed=[](Material m,auto change){change(m);return validateMaterial(m);};
    assert(validateMaterial(first)&&validateMaterial(later)&&validateMaterial(mask));
    for(auto* m:{&first,&later}){
        assert(!changed(*m,[](Material& x){x.route=Route::intermediate;x.alpha=Compare::always;x.perDrawFog=false;}));
        assert(!changed(*m,[](Material& x){x.fogAfter=true;})&&!changed(*m,[](Material& x){x.perDrawFog=false;x.fog=true;}));
        assert(!changed(*m,[](Material& x){x.depthWrite=true;}));
    }
    assert(!changed(first,[](Material& x){x.alpha=Compare::always;})&&!changed(first,[](Material& x){x.laterPass=true;}));
    auto a=r->createMaterial(first),b=r->createMaterial(later),c=r->createMaterial(mask);assert(mesh&&tex&&a&&b&&c);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    auto u=uniforms();u.linearFog={true,true,0,60000,0xff030201};
    const u32 test=1u|(u32(GPU_GEQUAL)<<4)|(1u<<8);
    r->testCasterSlot(1);(void)r->takeCasterStatistics();
    assert(r->draw(mesh,a,{tex,{},{}},u)&&writeMask==15&&!(c3dState().effect.alphaTest&1)&&env[1].color==0xff030201);
    assert((blendState==std::array<u32,6>{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO}));
    assert(r->draw(mesh,b,{tex,{},{}},u)&&writeMask==7&&depthFn==GPU_GEQUAL&&!(c3dState().effect.alphaTest&1));
    assert(env[1].rgb==GPU_INTERPOLATE&&env[1].color==0xff000000); // The factor's lane is kept.
    assert((blendState==std::array<u32,6>{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_DST_ALPHA,GPU_ONE,GPU_ZERO,GPU_ONE}));
    assert(r->takeCasterStatistics().remembered==1); // One silhouette a material.
    r->testCasterSlot(1|shadowOnly);const auto shown=draws; // For its shadow alone: the silhouette, no pixel.
    assert(r->draw(mesh,a,{tex,{},{}},u)&&r->draw(mesh,b,{tex,{},{}},u)&&r->error()==Error::none&&draws==shown);
    assert(r->takeCasterStatistics().remembered==1);
    r->testCasterSlot(0);
    r->setPixelOverride(1);auto draws0=draws;
    assert(r->draw(mesh,a,{tex,{},{}},u)&&draws==draws0+1&&writeMask==16&&c3dState().effect.alphaTest==test);
    assert(r->draw(mesh,b,{tex,{},{}},u)&&r->error()==Error::none&&draws==draws0+1);
    r->setPixelOverride(0);
    // Fade: the alpha the target keeps is scaled once, after the fog stage.
    r->setShapeOpacity(128);
    const auto scaled=[&](unsigned n){return env[n].alpha==GPU_MODULATE&&env[n].srcAlpha==GPU_TEVSOURCES(GPU_PREVIOUS,GPU_CONSTANT,GPU_PREVIOUS)&&env[n].color==128u<<24;};
    assert(r->draw(mesh,a,{tex,{},{}},u)&&scaled(2));
    assert(r->draw(mesh,b,{tex,{},{}},u)&&!scaled(2)&&blendState[2]==u32(GPU_DST_ALPHA)&&blendState[3]==u32(GPU_ONE));
    u.linearFog={};
    assert(r->draw(mesh,c,{tex,{},{}},u)&&writeMask==8&&scaled(1));
    r->setShapeOpacity(255);
    assert(r->draw(mesh,c,{tex,{},{}},u)&&writeMask==8&&!scaled(1));
    assert(r->end());complete();assert(r->releaseAfterContextDestroyed());
    // Version 5 material pack: byte 11.
    std::vector<std::byte> pack(32+32+64);
    auto put=[&](std::size_t at,std::uint32_t x){for(unsigned n=0;n<4;++n)pack[at+n]=std::byte((x>>(8*n))&255);};
    std::memcpy(pack.data(),"DUSKMT01",8);put(8,5);put(12,unsigned(pack.size()));put(16,1);put(20,32);put(24,32);
    put(32,1u<<16|5);put(36,64);put(40,64);put(48,3);put(60,1);
    auto payload=std::span(pack).subspan(64);
    payload[0]=std::byte{1};payload[1]=std::byte{1};payload[2]=std::byte(unsigned(Blend::custom));
    payload[4]=std::byte(unsigned(Compare::greaterEqual));payload[5]=std::byte(unsigned(Compare::always));payload[6]=std::byte{1|4};
    payload[32]=payload[35]=std::byte(unsigned(Source::texture0));
    MaterialPack bank;MaterialView view;Material out;
    const auto read=[&](unsigned flags){
        payload[11]=std::byte(flags);put(44,crc32(std::span<const std::byte>(payload)));
        put(28,crc32(std::span<const std::byte>(pack).first(28),std::span<const std::byte>(pack).subspan(32,32)));
        assert(MaterialPack::open(pack,bank)==PackError::none);return bank.material(1u<<16|5,view);
    };
    assert(read(3)==PackError::none&&view.state.fogBlack&&view.state.laterPass&&!view.state.alphaTestDepthOnly);
    const FogParameters live{.perDraw=true},none{};
    assert(instantiateMaterial(view,&live,out)&&out.fogBlack&&out.laterPass&&out.perDrawFog&&!instantiateMaterial(view,nullptr,out));
    assert(read(4)==PackError::layout); // No alpha test to defer.
    payload[5]=std::byte(unsigned(Compare::greater));assert(read(4)==PackError::none&&view.state.alphaTestDepthOnly&&!view.state.laterPass);
    assert(read(8)==PackError::layout);
    put(60,0);assert(read(1)==PackError::layout&&read(2)==PackError::none&&instantiateMaterial(view,&none,out)); // Black fog needs the fog.
    put(8,4);assert(read(2)==PackError::layout&&read(0)==PackError::none); // Version 4 has no direct passes.
    std::puts("PASS direct passes: target alpha, deferred alpha test, black fog, one silhouette, no later pass in a depth-only draw, fade of the first alpha, version 5 flags");
}
#if defined(DUSK_TEST_ORDERED_STRIP)
void stripRenderer(){
    using namespace dusk::pica;
    std::array<Vertex,18> v{};
    const auto base=vertices();
    for(unsigned i=0;i<v.size();++i)v[i]=base[i%base.size()];
    std::array<std::uint16_t,48> list{};
    for(unsigned i=0;i<16;++i){
        list[3*i]=std::uint16_t(i+(i&1));list[3*i+1]=std::uint16_t(i+1-(i&1));list[3*i+2]=std::uint16_t(i+2);
    }
    for(unsigned mode:{0u,1u,2u}){
        auto& t=strips::trial;t={};t.requested=true;t.mode=mode;
        auto r=std::make_unique<Renderer>();assert(r->initialize({}));
        auto mesh=r->createMesh(v,list);auto other=r->createMesh(base,indices);
        auto material=r->createMaterial(Material::vertexColor());
        assert(mesh&&other&&material);
        assert(t.upload.selected==1&&t.upload.current==48&&t.upload.peak==48);
        C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
        assert(r->begin(&target));
        nativeMock::traceSize=0;nativeMock::traceDraws=true;
        auto u=uniforms();
        assert(r->draw(mesh,material,{},u)&&r->draw(other,material,{},u));
        nativeMock::traceDraws=false;
        assert(nativeMock::traceSize==2&&t.draw.eligible==1&&t.draw.converted==unsigned(mode==1));
        const auto& first=nativeMock::drawTrace[0];
        assert(first.count==(mode==1?18:48)&&first.primitive==unsigned(mode==1?GPU_TRIANGLE_STRIP:GPU_TRIANGLES));
        if(mode==1)assert(strips::verify(list,{static_cast<const std::uint16_t*>(first.indices),first.count}));
        assert(nativeMock::drawTrace[1].primitive==unsigned(GPU_TRIANGLES));
        assert(t.draw.original==48+indices.size()&&t.draw.possible==18+indices.size());
        assert(t.draw.actual==first.count+indices.size());
        assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed());
        assert(t.upload.current==0&&!t.upload.invalid);
        t={};
    }
    std::puts("PASS ordered strips: exact list, compact and verification draws, full and ordinary mesh, retirement");
}
#endif
void packedRenderer(const char* name){
#if defined(DUSK_TEST_ORDERED_STRIP)
    stripRenderer();
#endif
    std::ifstream input(name,std::ios::binary);assert(input.good());
    std::vector<char> bytes((std::istreambuf_iterator<char>(input)),{});
    MeshPack pack;assert(MeshPack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);
    MeshView view;assert(pack.mesh(3,view)==PackError::none);
    auto renderer=std::make_unique<Renderer>();assert(renderer->initialize({}));
    auto mesh=renderer->createMeshBytes(view.vertices,view.indices);auto material=renderer->createMaterial(Material::vertexColor());assert(mesh&&material);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    assert(renderer->begin(&target));auto u=uniforms();const auto before=nativeMock::draws;
    assert(!renderer->draw(mesh,material,{},u)&&renderer->error()==Error::invalidAsset&&nativeMock::draws==before);
    u.palette.count=3;assert(renderer->draw(mesh,material,{},u)&&nativeMock::draws==before+1);
    assert(nativeMock::selectedShader==0);
    assert(renderer->statistics().weightedDraws==1&&renderer->statistics().rigidDraws==0);
    const auto* uploaded=static_cast<const Vertex*>(nativeMock::buffer.data);
    assert(uploaded[0].weights[0]==128&&uploaded[0].weights[1]==127&&uploaded[0].boneRows[1]==6);
    assert(renderer->end());nativeMock::complete();assert(renderer->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS Python native pack -> C++ bounded view -> checked resident upload -> native submission; palette under-admission refused");
}
void packedTextures(const char* name){
    std::ifstream input(name,std::ios::binary);assert(input.good());
    std::vector<char> bytes((std::istreambuf_iterator<char>(input)),{});
    TexturePack pack;assert(TexturePack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto mesh=r->createMesh(vertices(),indices);auto mat=r->createMaterial(Material::textured());assert(mesh&&mat);
    std::array<TextureHandle,4> handles{};
    for(unsigned id=1;id<=4;++id){
        TextureView v;assert(pack.image(id,v)==PackError::none);
        // Explicit native material sampler. Source sampler conversion is not
        // part of the native image pack and is never inferred by this reader.
        TextureInfo info{v.image.width,v.image.height,v.image.format,Wrap::repeat,Wrap::mirror,false,v.image.mipLevels};
        handles[id-1]=r->createTexture(info,v.payload);assert(handles[id-1]);
    }
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    for(unsigned id=1;id<=4;++id){
        TextureView v;assert(pack.image(id,v)==PackError::none);const auto tex=handles[id-1];
        assert(r->draw(mesh,mat,{tex,{},{}},uniforms()));
        const auto* bound=nativeMock::textures[0];assert(bound->maxLevel==1&&bound->size+bound->size/4==v.payload.size());
        assert(std::memcmp(bound->data,v.payload.data(),v.payload.size())==0);
        assert(r->release(tex)); // Completion-dependent retirement still applies.
    }
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native image pack -> checked mip upload -> explicit native sampler -> four native texture format submissions (SDK substitutes)");
}
void uvRenderer(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto v=vertices();auto mesh=r->createMesh(v,indices);std::array<MaterialHandle,3> materials{};
    for(unsigned n=0;n<3;++n)materials[n]=r->createMaterial(Material::textured(n));
    auto plain=r->createMaterial(Material::vertexColor());std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    assert(mesh&&plain&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    auto u=uniforms();assert(r->draw(mesh,materials[0],{tex,tex,tex},u));assert(nativeMock::selectedShader==1&&r->statistics().uvDraws==0);
    for(unsigned unit=0;unit<3;++unit)for(unsigned source=0;source<3;++source){
        u=uniforms();auto& t=u.uvTransforms[unit];t.source=source;t.rows={{{2,.5f,-.25f},{-.75f,3,.125f}}};
        assert(r->draw(mesh,materials[unit],{tex,tex,tex},u)&&nativeMock::selectedShader==3);
        const auto base=57+2*unit;
        assert((nativeMock::uniforms[base]==Row{2,.5f,-.25f,float(source)}));
        assert((nativeMock::uniforms[base+1]==Row{-.75f,3,.125f,0}));
        for(unsigned n=0;n<4;++n)assert(nativeMock::uniforms[63][n]==(n==unit?1.f:0.f));
    }
    assert(r->statistics().uvDraws==9&&r->statistics().rigidDraws==10);
    u=uniforms();u.uvTransforms[0].source=2;
    assert(r->draw(mesh,plain,{},u)&&nativeMock::selectedShader==1&&r->statistics().uvDraws==9); // Unconsumed UV stays on the original shader.
    v[0].weights={128,127,0,0};assert(r->drawTransient(v,indices,materials[0],{tex,tex,tex},u)&&nativeMock::selectedShader==2);
    assert(r->statistics().weightedDraws==1&&r->statistics().uvDraws==10);
    // Environment map: unit 0 generated from the posed normal, with the
    // matrix translation in .w and u63 = 2 (and .w = 1 for the normal).
    u.uvTransforms[0].source=UvTransform::normalSource;u.uvTransforms[0].rows={{{.5f,0,0},{0,-.5f,0}}};u.uvTransforms[0].offset={.5f,.25f};
    assert(r->drawTransient(v,indices,materials[0],{tex,tex,tex},u)&&nativeMock::selectedShader==2);
    assert((nativeMock::uniforms[57]==Row{.5f,0,0,.5f})&&(nativeMock::uniforms[58]==Row{0,-.5f,0,.25f}));
    assert(nativeMock::uniforms[63][0]==2.f&&nativeMock::uniforms[63][3]==1.f&&nativeMock::uniforms[52][3]==-1.f);
    // From the vertex's own normal: .w = 2, and no normal is posed for it.
    u.uvTransforms[0].source=UvTransform::ownNormalSource;
    assert(r->drawTransient(v,indices,materials[0],{tex,tex,tex},u)&&nativeMock::selectedShader==2);
    assert((nativeMock::uniforms[57]==Row{.5f,0,0,.5f})&&(nativeMock::uniforms[58]==Row{0,-.5f,0,.25f}));
    assert(nativeMock::uniforms[63][0]==2.f&&nativeMock::uniforms[63][3]==2.f&&nativeMock::uniforms[52][3]==0.f);
    u.uvTransforms[0]=UvTransform::identity(0);
    const auto before=nativeMock::draws;u.uvTransforms[0].source=UvTransform::ownNormalSource+1;
    assert(!r->draw(mesh,materials[0],{tex,tex,tex},u)&&r->error()==Error::invalidAsset&&nativeMock::draws==before);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native GPU UV routing, affine/source uniforms, untouched passthrough variants, weighted/rigid statistics and invalid-input refusal");
}
// Indirect warps (DrawUniforms::warps): the warped unit's coordinates are
// computed per vertex into a transient stream that replaces a free UV input.
void warpRenderer(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto v=vertices();
    for(unsigned i=0;i<4;++i){v[i].uv[1]={.25f*i,-.5f*i};v[i].uv[2]={1.5f-i,.75f*i};}
    auto mesh=r->createMesh(v,indices);auto one=r->createMaterial(Material::textured(0));
    auto all=Material::textured(0);all.textureMask=7;auto three=r->createMaterial(all);
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    assert(mesh&&one&&three&&tex);
    std::array<std::uint8_t,32> texels{};for(unsigned k=0;k<32;++k)texels[k]=std::uint8_t(k*29+3); // I8 8x4.
    warp::Image image;image.texels=texels;image.width=8;image.height=4;image.format=1;image.wrapS=image.wrapT=1;image.magFilter=1;
    UnitWarp w;w.setImage(image);
    const float rows[2][3]{{.5f,0,.25f},{0,-.75f,0}};assert(warp::hardwareMatrix(rows,1,w.effect.matrix));
    w.effect.bias=7;w.source=1;w.rows[0]={2,0,.125f,0};w.rows[1]={0,2,0,0};w.width=64;w.height=32;
    auto on=[&](unsigned unit,unsigned source){UnitWarp c=w;c.unit=std::uint8_t(unit);c.source=std::uint8_t(source);return c;};
    // Two bones: vertex 1 blends both, vertex 3 reads the second.
    auto skinned=v;skinned[1].boneRows={0,3,0,0};skinned[1].weights={128,127,0,0};skinned[3].boneRows={3,0,0,0};
    auto skinnedMesh=r->createMesh(skinned,indices);assert(skinnedMesh);
#if defined(DUSK_TEST_ZERO_UV)
    auto zero=skinned;
    for(auto& point:zero)point.uv[1]=point.uv[2]={0,0};
    const auto plain=r->createMesh(zero,indices);
    zero_uv::trial.enabled=true;
    const auto compact=r->createMesh(zero,indices);
    auto otherVertices=zero;otherVertices[0].position[0]=.25f;
    constexpr std::array<std::uint16_t,6> otherIndices{1,2,0,1,3,2};
    const auto otherCompact=r->createMesh(otherVertices,otherIndices);
    const auto rigidCompact=r->createMesh(vertices(),indices);
    const auto full=r->createMesh(skinned,indices);
    zero_uv::trial.enabled=false;
    assert(plain&&compact&&otherCompact&&rigidCompact&&full);
    const auto logical=r->statistics().meshBytesBeforePacking;
    assert(logical==r->statistics().meshBytes+3*48);
    Material white;white.stages[0].rgb=white.stages[0].alpha={Source::constant,Source::constant,Source::constant};
    white.stages[0].constant=0xffffffffu;white.cull=Cull::none;white.depthTest=white.depthWrite=false;
    white.colorWrite=white.alphaWrite=true;
    auto casterMaterial=r->createMaterial(white);assert(casterMaterial);
#endif
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
#if defined(DUSK_TEST_ZERO_UV)
    for(unsigned mask=0;mask<8;++mask){
        auto test=uniforms();test.palette.count=2;
        if(unsigned(std::popcount(mask))>test.warps.size())continue;
        for(unsigned unit=0;unit<3;++unit)if(mask&(1u<<unit))
            test.warps[test.warpCount++]=on(unit,unit);
        assert(r->draw(plain,three,{tex,tex,tex},test));
        const auto ref=nativeMock::buffer;
        assert(ref.stride==60&&ref.warpCount==test.warpCount);
        assert(r->draw(compact,three,{tex,tex,tex},test));
        const auto trial=nativeMock::buffer;
        assert(trial.stride==48&&ref.warpOrder==trial.warpOrder&&ref.warpCount==trial.warpCount);
        if(test.warpCount)assert(!std::memcmp(ref.warp,trial.warp,zero.size()*trial.warpStride));
        assert(r->draw(full,three,{tex,tex,tex},test)&&nativeMock::buffer.stride==60);
    }
    // Compare posed and projected sources, remapped channels and both
    // interleaving orders with their original uncompressed streams.
    auto compareWarp=[&](const DrawUniforms& test){
        assert(r->draw(plain,three,{tex,tex,tex},test));
        const auto ref=nativeMock::buffer;
        assert(ref.warp&&ref.warpCount==test.warpCount);
        assert(r->draw(compact,three,{tex,tex,tex},test));
        const auto trial=nativeMock::buffer;
        assert(trial.warp&&trial.stride==48&&ref.warpOrder==trial.warpOrder&&ref.warpStride==trial.warpStride);
        assert(!std::memcmp(ref.warp,trial.warp,zero.size()*trial.warpStride));
    };
    {
        auto test=uniforms();test.palette.count=2;
        for(unsigned a=0;a<3;++a){test.palette.position[a][a]=1;test.palette.position[3+a][a]=2;}
        test.warpCount=1;test.warps[0]=on(0,UnitWarp::posedSource);
        test.warps[0].projective=1;test.warps[0].rows={{{.5f,0,.25f,.5f},{0,-.5f,0,.25f},{0,0,.125f,2}}};
        compareWarp(test);
        test.projective.enabled=true;test.projective.rows=test.warps[0].rows;
        compareWarp(test);
        test.projective.enabled=false;
        test.warpCount=2;test.warps[0]=on(1,1);test.warps[1]=on(2,2);
        test.uvTransforms[1].source=0;test.uvTransforms[2].source=0;
        compareWarp(test);
        std::swap(test.warps[0],test.warps[1]);
        compareWarp(test);
    }
    (void)r->takeWarpStatistics();
#endif
    // The draw's coordinates come from one run (native/warp_run.hpp): the same
    // numbers as the run's own, near those of each vertex worked out alone
    // (native_warp_test.cpp says how near). `base` null: the offset alone.
    auto check=[&](const UnitWarp& c,const UvTransform* base,const Palette& palette,unsigned count,unsigned slot,bool byVertex=false){
        const auto* stream=static_cast<const float*>(nativeMock::buffer.warp);assert(stream&&nativeMock::visible(stream));
        GeometryInfo info;assert(inspectGeometry(v,indices,info));
        std::array<float,8> run{};assert(warp_run::draw(c,c.image(),base,palette,v.data(),info,run.data(),2));
        for(unsigned i=0;i<4;++i){std::array<float,3> posed;float s,t;
            assert(posedPosition(palette,v[i],posed));
            assert(base?warpCoordinate(c,c.image(),*base,v[i],posed,s,t):warpOffset(c,c.image(),v[i],posed,s,t));
            const float* at=stream+2*(i*count+slot);
            assert(std::abs(at[0]-s)<.05f&&std::abs(at[1]-t)<.07f);
            if(byVertex)assert(at[0]==s&&at[1]==t);
            else assert(at[0]==run[2*i]&&at[1]==run[2*i+1]);}
    };
    // Unit 0 alone: its own channel 0 (input 2) carries the stream and the
    // unit reads it unchanged (the plain program).
    auto u=uniforms();u.uvTransforms[0].rows={{{1.5f,0,.5f},{0,.5f,0}}};u.warpCount=1;u.warps[0]=on(0,1);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&nativeMock::selectedShader==1);
    assert(nativeMock::buffer.order==0x76543d10&&nativeMock::buffer.warpOrder==2&&nativeMock::buffer.warpCount==1&&nativeMock::buffer.warpStride==8);
    check(u.warps[0],&u.uvTransforms[0],u.palette,1,0);
    // A plain draw of the same mesh binds the vertex buffer alone again.
    assert(r->draw(mesh,one,{tex,tex,tex},uniforms())&&!nativeMock::buffer.warp&&nativeMock::buffer.order==0x76543210);

    // Unit 1 warped on channel 0, which unit 0 reads too: the stream takes
    // the first free input (3) and unit 1 reads it as it is. Row 63 leaves the
    // unit off, so the two rows of the draw before stay.
    u=uniforms();u.uvTransforms[1].source=2;u.uvTransforms[1].rows={{{3,0,.5f},{0,3,.25f}}};
    assert(r->draw(mesh,three,{tex,tex,tex},u)&&(nativeMock::uniforms[59]==Row{3,0,.5f,2})&&(nativeMock::uniforms[60]==Row{0,3,.25f,0}));
    u=uniforms();u.uvTransforms[1].source=0;u.uvTransforms[1].rows={{{1,.25f,0},{0,1,-.5f}}};
    u.uvTransforms[2].source=2;u.uvTransforms[2].rows={{{2,0,0},{0,2,0}}};u.warpCount=1;u.warps[0]=on(1,1);
    assert(r->draw(mesh,three,{tex,tex,tex},u)&&nativeMock::selectedShader==3);
    assert(nativeMock::buffer.order==0x7654d210&&nativeMock::buffer.warpOrder==3&&nativeMock::buffer.warpCount==1);
    assert((nativeMock::uniforms[59]==Row{3,0,.5f,2})&&(nativeMock::uniforms[60]==Row{0,3,.25f,0}));
    // Input 3 is unit 1's own input: the stream needs no affine row there.
    assert((nativeMock::uniforms[61]==Row{2,0,0,2})&&nativeMock::uniforms[63][1]==0.f&&nativeMock::uniforms[63][2]==1.f);
    check(u.warps[0],&u.uvTransforms[1],u.palette,1,0);
    // Two warped units: two interleaved streams on inputs 3 and 4, in record
    // order.
    u.warpCount=2;u.warps[1]=on(2,2);u.uvTransforms[2].source=0;
    assert(r->draw(mesh,three,{tex,tex,tex},u));
    assert(nativeMock::buffer.order==0x765dd210&&nativeMock::buffer.warpOrder==0x43&&nativeMock::buffer.warpCount==2&&nativeMock::buffer.warpStride==16);
    check(u.warps[0],&u.uvTransforms[1],u.palette,2,0);check(u.warps[1],&u.uvTransforms[2],u.palette,2,1);
    // Each unit on its own channel, unit 2's warp first: input 4 then 3.
    std::swap(u.warps[0],u.warps[1]);u.uvTransforms[1].source=1;u.uvTransforms[2].source=2;
    assert(r->draw(mesh,three,{tex,tex,tex},u));
    assert(nativeMock::buffer.order==0x765dd210&&nativeMock::buffer.warpOrder==0x34&&nativeMock::buffer.warpStride==16);
    check(u.warps[0],&u.uvTransforms[2],u.palette,2,0);check(u.warps[1],&u.uvTransforms[1],u.palette,2,1);
    {
        const auto taken=r->takeWarpStatistics();assert(taken.draws==4&&taken.vertices==16);
    }
    // One of the two is not for the run (an image read without weights): it
    // alone goes vertex by vertex, over what the run left of it.
    {
        auto mixed=u;mixed.warps[1].magFilter=0;
        assert(r->draw(mesh,three,{tex,tex,tex},mixed)&&nativeMock::buffer.warpStride==16);
        check(mixed.warps[0],&mixed.uvTransforms[2],mixed.palette,2,0);
        const auto* stream=static_cast<const float*>(nativeMock::buffer.warp);
        for(unsigned i=0;i<4;++i){float s,t;assert(warpCoordinate(mixed.warps[1],mixed.warps[1].image(),mixed.uvTransforms[1],v[i],{},s,t));
            assert(stream[2*(2*i+1)]==s&&stream[2*(2*i+1)+1]==t);}
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A/B "warprun", B: every vertex on its own.
    {
        const auto runs=profile::warpRunDraws;profile::warpRun=false;
        assert(r->draw(mesh,three,{tex,tex,tex},u)&&profile::warpRunDraws==runs);
        check(u.warps[0],&u.uvTransforms[2],u.palette,2,0,true);check(u.warps[1],&u.uvTransforms[1],u.palette,2,1,true);
        profile::warpRun=true;
        assert(r->draw(mesh,three,{tex,tex,tex},u)&&profile::warpRunDraws==runs+2);
    }
#endif
    (void)r->takeWarpStatistics();
    // The warp coordinate projected from the posed position (a mode 9 texgen):
    // two bones blend the position as the vertex programs do; q divides.
    auto posedWarp=on(0,UnitWarp::posedSource);posedWarp.projective=1;
    posedWarp.rows={{{.5f,0,.25f,.5f},{0,-.5f,0,.25f},{0,0,.125f,2}}};
    u=uniforms();u.palette.count=2;
    for(unsigned a=0;a<3;++a){u.palette.position[a][a]=1;u.palette.position[3+a][a]=2;u.palette.position[3+a][3]=float(a)+.5f;}
    u.warpCount=1;u.warps[0]=posedWarp;
    assert(r->draw(skinnedMesh,one,{tex,tex,tex},u)&&nativeMock::buffer.warpCount==1);
    std::swap(v,skinned);check(u.warps[0],&u.uvTransforms[0],u.palette,1,0);
    {
        std::array<float,3> posed;assert(posedPosition(u.palette,v[3],posed)&&posed==(std::array<float,3>{2.5f,3.5f,2.5f}));
        auto outside=v[3];outside.boneRows[0]=6;assert(!posedPosition(u.palette,outside,posed));
    }
    std::swap(v,skinned);
    // Behind the projection (q <= 0): the GX route refused it too.
    u.warps[0].rows[2]={0,0,0,-1};
    assert(r->draw(skinnedMesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp);
    {
        const auto taken=r->takeWarpStatistics();
        assert(taken.draws==1&&taken.vertices==4&&taken.refused[unsigned(WarpRefusal::sample)]==1);
    }
    // Unit 0 projected: the offset alone goes to input 2; the program adds it
    // times Q (u94.w = input + 1) and unit 0's affine rows stay unused.
    u=uniforms();u.projective.enabled=true;u.projective.rows={{{.5f,0,0,1},{0,-.5f,0,2},{0,0,.25f,3}}};u.warpCount=1;u.warps[0]=on(0,1);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&nativeMock::selectedShader==5&&nativeMock::uniforms[94][3]==1.f);
    assert(nativeMock::buffer.order==0x76543d10&&nativeMock::buffer.warpOrder==2&&nativeMock::buffer.warpCount==1);
    {
        check(u.warps[0],nullptr,u.palette,1,0);
    }
    u.warpCount=0;assert(r->draw(mesh,one,{tex,tex,tex},u)&&nativeMock::uniforms[94][3]==0.f&&!nativeMock::buffer.warp);
    auto stats=r->takeWarpStatistics();
    assert(stats.draws==1&&stats.vertices==4&&std::all_of(stats.refused.begin(),stats.refused.end(),[](unsigned n){return n==0;}));
    // Refused: the draw goes on without the warp, counted by reason.
    u=uniforms();u.warpCount=1;u.warps[0]=on(0,1);u.warps[0].bytes=0;
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp);
    // Normal-generated UVs keep their normal matrix. The stream only
    // supplies a displacement and the program adds it with Q=1.
    u.warps[0]=on(0,1);u.uvTransforms[0].source=UvTransform::normalSource;
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&nativeMock::buffer.warp);
    assert(nativeMock::selectedShader==5&&nativeMock::uniforms[94][3]==1.f);
    assert(nativeMock::uniforms[63][0]==2.f&&nativeMock::uniforms[63][3]==1.f);
    assert(nativeMock::uniforms[67][1]==0.f);
    check(u.warps[0],nullptr,u.palette,1,0);
    u=uniforms();u.warpCount=1;u.warps[0]=on(0,UvTransform::normalSource+1);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp);
    u=uniforms();u.warpRefusals=1u<<unsigned(WarpRefusal::form)|1u<<unsigned(WarpRefusal::excess);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp);
    stats=r->takeWarpStatistics();
    assert(stats.draws==1&&stats.refused[unsigned(WarpRefusal::image)]==1&&stats.refused[unsigned(WarpRefusal::source)]==1&&
           stats.refused[unsigned(WarpRefusal::form)]==1&&stats.refused[unsigned(WarpRefusal::excess)]==1);
    // A unit outside the material's textures has nothing to warp.
    u=uniforms();u.warpCount=1;u.warps[0]=on(1,1);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp);
    assert(r->takeWarpStatistics().refused==decltype(stats.refused){});
#if defined(DUSK_TEST_ZERO_UV)
    auto pose=uniforms();pose.palette.count=2;
    r->testCasterSlot(1);
    const std::array parts{compact,otherCompact,plain,otherCompact,compact,rigidCompact,rigidCompact,compact};
    nativeMock::traceDraws=true;nativeMock::traceSize=0;
    for(auto part:parts)
        assert(r->draw(part,one,{tex,{},{}},pose));
    assert(nativeMock::traceSize==parts.size());
    const auto recorded=nativeMock::drawTrace;
    nativeMock::traceSize=0;
    r->testCasterSlot(0);
    ShadowTile tile{};tile.used=true;tile.size=32;
    tile.st[0]={1,0,0,0};tile.st[1]={0,1,0,0};
    C3D_RenderTarget shadow{{reinterpret_cast<void*>(3),64,64,nullptr}};
    zero_uv::trial.fastCasters=0;
    assert(r->drawCasters(&shadow,{&tile,1},casterMaterial,true));
    nativeMock::traceDraws=false;
    assert(r->takeCasterStatistics().drawn==parts.size()&&zero_uv::trial.fastCasters==3);
    assert(nativeMock::traceSize==parts.size());
    assert(recorded[0].vertices!=recorded[1].vertices&&recorded[0].indices!=recorded[1].indices);
    for(unsigned i=0;i<parts.size();++i){
        const auto& cast=nativeMock::drawTrace[i];
        assert(cast.vertices==recorded[i].vertices&&cast.indices==recorded[i].indices);
        assert(cast.stride==(i==2?60u:48u)&&cast.shader==recorded[i].shader);
    }
    nativeMock::traceSize=0;
    assert(nativeMock::buffer.stride==48);
    assert(r->release(compact)&&r->release(otherCompact)&&r->release(rigidCompact));
    assert(r->statistics().meshBytesBeforePacking==logical);
    assert(r->end());nativeMock::complete();
    assert(r->begin(&target));
    assert(r->statistics().meshBytesBeforePacking==r->statistics().meshBytes);
    assert(r->statistics().meshBytes==logical-3*256);
#endif
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    // A full transient arena: the draw goes without its warp.
    Limits small;small.transientBytes=256;assert(r->initialize(small));
    mesh=r->createMesh(v,indices);one=r->createMaterial(Material::textured(0));tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
#if defined(DUSK_TEST_ZERO_UV)
    zero_uv::trial.enabled=true;
    const auto smallCompact=r->createMesh(vertices(),indices);
    zero_uv::trial.enabled=false;
#endif
    assert(r->begin(&target)&&r->drawTransient(v,indices,one,{tex,tex,tex},uniforms()));
    u=uniforms();u.warpCount=1;u.warps[0]=on(0,1);
    assert(r->draw(mesh,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp&&r->takeWarpStatistics().refused[unsigned(WarpRefusal::budget)]==1);
#if defined(DUSK_TEST_ZERO_UV)
    assert(r->draw(smallCompact,one,{tex,tex,tex},u)&&!nativeMock::buffer.warp&&nativeMock::buffer.stride==48);
    assert(r->takeWarpStatistics().refused[unsigned(WarpRefusal::budget)]==1);
#endif
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native per-vertex indirect warps: UV and posed-position sources, transient streams on free inputs, padded vertex layout, refusals counted");
}
void projectiveRenderer(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();auto mesh=r->createMesh(v,indices);
    auto m=Material::textured();m.textureMask=7;m.stageCount=3;
    for(unsigned n=1;n<3;++n){auto& s=m.stages[n];s.rgb={Source::previous,Source(unsigned(Source::texture0)+n),Source::primary};s.alpha=s.rgb;s.rgbFunction=s.alphaFunction=Combine::modulate;}
    auto scene=Material::textured();scene.perDrawFog=true;
    auto live=r->createMaterial(scene);assert(live);
    // Three images with a live vertex alpha: no per-vertex fog factor, but a
    // fog route still exists (overlay when opaque, else one factor a draw).
    scene.textureMask=7;assert(fogRoute(scene)!=FogRoute::stage&&fogRoute(scene)!=FogRoute::vertexAlpha&&r->createMaterial(scene));
    auto ground=m;ground.perDrawFog=true;
    auto layered=r->createMaterial(ground);assert(layered);
    auto cutout=ground;
    cutout.stages[0].alpha[0]=Source::constant;
    cutout.alpha=Compare::greaterEqual;
    auto spare=r->createMaterial(cutout);assert(spare);
    // Neither a free vertex alpha nor an exact overlay: one fog factor a draw.
    const auto constantRoute=[&](const Material& x){return fogRoute(x)==FogRoute::constant&&r->createMaterial(x);};
    cutout.stages[0].rgbOperand[0]=ColorOperand::oneMinusAlpha;
    assert(fogRoute(cutout)!=FogRoute::vertexAlpha&&constantRoute(cutout));
    ground.blend=Blend::alpha;assert(constantRoute(ground));
    ground.blend=Blend::opaque;ground.alpha=Compare::greater;assert(constantRoute(ground));
    ground.alpha=Compare::always;ground.depthWrite=false;assert(constantRoute(ground));
    // Six stages leave no stage for fog: an opaque one takes the overlay pass,
    // a translucent one keeps its picture without fog (counted).
    auto six=Material::textured();six.perDrawFog=true;six.stageCount=6;
    for(unsigned n=1;n<6;++n){auto& s=six.stages[n];s.rgb={Source::previous,Source::primary,Source::primary};s.alpha=s.rgb;s.rgbFunction=s.alphaFunction=Combine::replace;}
    six.stages[5].rgbFunction=Combine::modulate;
    six.depthTest=six.depthWrite=six.colorWrite=true;six.depth=Compare::greaterEqual;six.alpha=Compare::always;
    assert(fogRoute(six)==FogRoute::overlay&&r->createMaterial(six));
    six.blend=Blend::alpha;assert(fogRoute(six)==FogRoute::none&&r->createMaterial(six));
    // A sixth stage for the alpha alone (the last one of the Lakebed waves and
    // of the waterfalls' foam) gives its colour half to the fog.
    auto wave=six;
    {auto& s=wave.stages[5];s.rgbFunction=Combine::replace;
     s.alpha={Source::previous,Source::previous,Source::buffer};s.alphaFunction=Combine::addMultiply;s.alphaOperand[2]=AlphaOperand::oneMinusAlpha;}
    wave.bufferAlphaMask=4;
    assert(fogRoute(wave)==FogRoute::stage);
    // Its alpha may read the constant's alpha, which the fog does not need.
    auto scaled=wave;
    {auto& s=scaled.stages[5];s.alpha={Source::previous,Source::constant,Source::primary};s.alphaFunction=Combine::modulate;s.alphaOperand={};s.constant=0x5a332211;s.constantBindings={0,0,0,16};}
    assert(fogRoute(scaled)==FogRoute::stage);
    {const auto kept=[&](auto change){auto x=scaled;change(x.stages[5]);return fogRoute(x);};
     assert(kept([](Stage& s){s.alphaOperand[1]=AlphaOperand::red;})==FogRoute::none);
     assert(kept([](Stage& s){s.alphaOperand[2]=AlphaOperand::red;s.alpha[2]=Source::constant;})==FogRoute::stage); // Not an operand of a product.
     assert(kept([](Stage& s){s.rgbScale=1;})==FogRoute::none);
     assert(kept([](Stage& s){s.rgbOperand[0]=ColorOperand::alpha;})==FogRoute::none);
     assert(kept([](Stage& s){s.rgb[0]=Source::buffer;})==FogRoute::none);}
    // With the ramp's unit taken: the free vertex alpha (Twili Midna's face).
    auto faced=scaled;faced.textureMask=7;faced.blend=Blend::opaque;faced.stages[0].alpha[0]=Source::constant;faced.stages[5].alpha[2]=Source::previous;
    assert(fogRoute(faced)==FogRoute::vertexAlpha);
    const auto foam=r->createMaterial(wave),drop=r->createMaterial(scaled),face=r->createMaterial(faced),bare=r->createMaterial(six);assert(foam&&drop&&face&&bare);
    auto mat=r->createMaterial(m),plain=r->createMaterial(Material::vertexColor());std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&mat&&plain&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));auto u=uniforms();
    const auto allocationCount=nativeMock::allocations.size(),textureBytes=r->statistics().textureBytes;
    for(auto source:{PositionSource::object,PositionSource::posed}){
        u=uniforms();u.projective.enabled=true;u.projective.source=source;u.projective.rows={{{.5f,0,0,1},{0,-.5f,0,2},{0,0,.25f,3}}};
        u.uvTransforms[1].rows[0][2]=.25f;
        assert(r->draw(mesh,mat,{tex,tex,tex},u)&&nativeMock::selectedShader==5);
        for(unsigned n=0;n<3;++n)assert(nativeMock::uniforms[64+n]==u.projective.rows[n]);
        assert(nativeMock::uniforms[67][0]==(source==PositionSource::posed?1.f:0.f));
        assert((nativeMock::uniforms[63]==Row{0,1,0,0}));
        for(unsigned n=0;n<3;++n){
            const auto* view=nativeMock::textures[n];assert(((view->param>>28)&7)==(n==0?GPU_TEX_PROJECTION:GPU_TEX_2D));
            const auto a=reinterpret_cast<std::uintptr_t>(r.get()),p=reinterpret_cast<std::uintptr_t>(view);assert(p>=a&&p-a<sizeof(Renderer));
            assert(view->data==nativeMock::textures[0]->data);
        }
        assert(nativeMock::textures[0]!=nativeMock::textures[1]);
        assert(nativeMock::allocations.size()==allocationCount&&r->statistics().textureBytes==textureBytes);
    }
    for(auto source:{PositionSource::normal,PositionSource::ownNormal}){
        const bool own=source==PositionSource::ownNormal;
        u=uniforms();u.projective.enabled=true;u.projective.source=source;u.projective.rows={{{.5f,0,0,1},{0,-.5f,0,2},{0,0,.25f,3}}};
        assert(r->draw(mesh,mat,{tex,tex,tex},u)&&nativeMock::selectedShader==5&&nativeMock::uniforms[67][0]==2.f);
        assert((nativeMock::uniforms[63]==Row{0,0,0,own?2.f:1.f})&&nativeMock::uniforms[52][3]==(own?0.f:-1.f));
    }
    v[0].weights={128,127,0,0};assert(r->drawTransient(v,indices,mat,{tex,tex,tex},u)&&nativeMock::selectedShader==4);
    assert(r->statistics().projectiveDraws==5&&r->statistics().weightedDraws==1&&r->statistics().rigidDraws==4);
    u=uniforms();assert(r->draw(mesh,mat,{tex,tex,tex},u)&&nativeMock::selectedShader==1);
    for(auto* view:nativeMock::textures)assert(((view->param>>28)&7)==GPU_TEX_2D);
    const auto before=nativeMock::draws;u.projective.enabled=true;u.uvTransforms[0].source=2;
    assert(!r->draw(mesh,mat,{tex,tex,tex},u)&&r->error()==Error::invalidAsset&&nativeMock::draws==before);
    assert(r->draw(mesh,plain,{},u)&&nativeMock::selectedShader==1&&r->statistics().projectiveDraws==5); // Neither coordinate path is consumed.
    // The vertex's own coordinate after the divide (u94.w = 1: UV input 0),
    // with fog and without; the next projection has none of it.
    for(const bool fogged:{false,true})for(const bool own:{true,false}){
        u=uniforms();u.projective={{Row{},Row{},u.viewProjection[3]},PositionSource::posed,true,own};
        if(fogged)u.linearFog={true,true,0,60000,0xff030201};
        assert(r->draw(mesh,fogged?live:mat,{tex,fogged?TextureHandle{}:tex,fogged?TextureHandle{}:tex},u)&&nativeMock::selectedShader==5);
        assert(nativeMock::uniforms[64]==Row{}&&nativeMock::uniforms[65]==Row{}&&nativeMock::uniforms[66]==u.viewProjection[3]);
        assert(nativeMock::uniforms[67][0]==1&&nativeMock::uniforms[67][1]==1&&(nativeMock::uniforms[94]==Row{0,0,0,own?1.f:0.f}));
        assert(((nativeMock::textures[0]->param>>28)&7)==GPU_TEX_PROJECTION);
    }
    // Not without a projection, nor with a warp, which takes the same input.
    u.projective.ownUv=true;assert(validateUniforms(u,0));
    u.projective.enabled=false;assert(!validateUniforms(u,0));
    u.projective.enabled=true;u.warpCount=1;assert(!validateUniforms(u,0));
    assert(!nativeMock::unsupportedUnitBindings);
    u=uniforms();u.lit=true;u.pointCount=1;
    u.points[0]={{1,2,3},{1,0,1},{1,.5f,.25f}};
    assert(!r->draw(mesh,live,{tex,{},{}},u));
    u.linearFog={true,true,0,60000,0xff030201};
    assert(r->draw(mesh,live,{tex,{},{}},u));
    assert(nativeMock::selectedShader==5&&nativeMock::uniforms[67][1]==0);
#if defined(DUSK_GAME_DIAGNOSTICS)
    const auto falloffs=[]{return nativeMock::uniforms[68][1]==.5f&&nativeMock::uniforms[68][2]==.25f;};
#else
    // The fast world program takes one light beside a black one, k1 and k2 of both in row 69.
    const auto falloffs=[]{return nativeMock::uniforms[69]==(Row{.5f,.5f,.25f,.25f})&&nativeMock::uniforms[55][3]==1&&nativeMock::uniforms[56]==Row{};};
#endif
    assert(nativeMock::uniforms[67][2]==.875f/60000&&falloffs());
    assert(nativeMock::env[1].rgb==GPU_INTERPOLATE&&nativeMock::env[1].color==u.linearFog.color);
    assert(nativeMock::env[1].srcRgb==GPU_TEVSOURCES(GPU_CONSTANT,GPU_PREVIOUS,GPU_TEXTURE2));
    u.linearFog.end=0;assert(!r->draw(mesh,live,{tex,{},{}},u));u.linearFog.enabled=false;
    // Only an all-zero falloff is refused (house lamps use k0 = 0).
    u.points[0].falloff={0,0,0};assert(!r->draw(mesh,live,{tex,{},{}},u));
    u.points[0].falloff={1,.5f,.25f};assert(r->draw(mesh,live,{tex,{},{}},u));
    assert(nativeMock::env[1].rgb==GPU_REPLACE);
    // A lit alpha channel (GX ALPHA0): row 68.w = 1 + ambient alpha, each
    // light's alpha in the w of its colour row; an unlit alpha writes 0 there.
    u.alphaAmbient=51;assert(!r->draw(mesh,live,{tex,{},{}},u)); // Ambient alpha without alphaLit.
    u.alphaLit=true;u.points[0].alpha=1.5f;assert(!r->draw(mesh,live,{tex,{},{}},u));
    u.points[0].alpha=.5f;assert(r->draw(mesh,live,{tex,{},{}},u));
    assert(nativeMock::selectedShader==5&&nativeMock::uniforms[68][3]==1.f+51.f*(1.f/255)&&falloffs());
    assert(nativeMock::uniforms[54][3]==.5f&&nativeMock::uniforms[54][0]==1&&nativeMock::uniforms[54][1]==0);
    u.lit=false;u.pointCount=0;assert(!r->draw(mesh,live,{tex,{},{}},u));u.lit=true;u.pointCount=1; // alphaLit needs lit.
    u.alphaLit=false;u.alphaAmbient=0;assert(r->draw(mesh,live,{tex,{},{}},u));
    assert(nativeMock::uniforms[68][3]==0&&nativeMock::uniforms[54][3]==0);
    u.points[0].alpha=0;
    u=uniforms();u.linearFog={true,true,0,60000,0xff030201};
    nativeMock::traceDraws=true;nativeMock::traceSize=0;
    const auto single=r->statistics().frameDraws;
    assert(r->draw(mesh,spare,{tex,tex,tex},u));
    assert(r->statistics().frameDraws==single+1&&nativeMock::uniforms[81][3]==2.f);
    assert(nativeMock::env[3].srcRgb==GPU_TEVSOURCES(GPU_CONSTANT,GPU_PREVIOUS,GPU_PRIMARY_COLOR));
    assert(nativeMock::env[3].rgbOp==GPU_TEVOPERANDS(0,0,2));
    assert(nativeMock::env[3].srcAlpha==GPU_PREVIOUS);
    // The fog in the colour half of a sixth stage: its alpha half, and the
    // constant's alpha with the live value, are the material's own.
    const auto shared=[&](MaterialHandle material,u32 constant,GPU_TEVSRC factor,u32 operands){
        const auto before=r->statistics();
        assert(r->draw(mesh,material,{tex,tex,tex},u));const auto& e=nativeMock::env[5];
        assert(e.rgb==GPU_INTERPOLATE&&e.srcRgb==GPU_TEVSOURCES(GPU_CONSTANT,GPU_PREVIOUS,factor)&&e.rgbOp==operands&&e.color==constant);
        assert(r->statistics().frameDraws==before.frameDraws+1&&r->statistics().fogDropped==before.fogDropped);
    };
    u.linearFog.color=0xff030201;
    shared(foam,0xff000000|0x030201,GPU_TEXTURE2,0);
    assert(nativeMock::env[5].alpha==GPU_ADD_MULTIPLY&&nativeMock::env[5].srcAlpha==GPU_TEVSOURCES(GPU_PREVIOUS,GPU_PREVIOUS,GPU_PREVIOUS_BUFFER)&&nativeMock::env[5].alphaOp==GPU_TEVOPERANDS(0,0,1));
    u.material.suppliedMask=1u<<parameterBit(16);u.material.colors[parameterBit(16)]=0x47998877;
    for(const auto& [material,factor,operands]:{std::tuple{drop,GPU_TEXTURE2,u32(0)},std::tuple{face,GPU_PRIMARY_COLOR,u32(GPU_TEVOPERANDS(0,0,2))}}){
        shared(material,0x47030201,factor,operands);
        assert(nativeMock::env[5].alpha==GPU_MODULATE&&(nativeMock::env[5].srcAlpha&0xff)==(GPU_PREVIOUS|GPU_CONSTANT<<4)&&!(nativeMock::env[5].alphaOp&0xff));
    }
    u.linearFog.enabled=false;
    assert(r->draw(mesh,drop,{tex,tex,tex},u)&&nativeMock::env[5].rgb==GPU_REPLACE&&nativeMock::env[5].color==0x47332211);
    u.linearFog.enabled=true;u.material={};
    {const auto dropped=r->statistics().fogDropped;assert(r->draw(mesh,bare,{tex,tex,tex},u)&&r->statistics().fogDropped==dropped+1&&nativeMock::env[5].rgb==GPU_MODULATE);}
    nativeMock::traceSize=0;
    const auto oldDraws=r->statistics().frameDraws;
    assert(r->draw(mesh,layered,{tex,tex,tex},u));
    assert(nativeMock::traceSize==2&&nativeMock::drawTrace[0].images[2]!=nativeMock::drawTrace[1].images[2]);
    assert(nativeMock::depthFn==GPU_EQUAL&&nativeMock::writeMask==7);
    assert(nativeMock::env[0].color==u.linearFog.color);
    assert(r->statistics().frameDraws==oldDraws+2&&r->statistics().fogPasses==1);
    assert(r->statistics().fogTriangles==indices.size()/3);
    nativeMock::traceDraws=false;
    u.linearFog.enabled=false;
    assert(r->draw(mesh,layered,{tex,tex,tex},u)&&r->statistics().frameDraws==oldDraws+3);
    assert(nativeMock::depthFn==GPU_GEQUAL&&nativeMock::writeMask==31);
    u=uniforms();
    while(r->statistics().frameDraws<63)assert(r->draw(mesh,plain,{},u));
    u.linearFog={true,true,0,60000,0xff030201};
    assert(!r->draw(mesh,layered,{tex,tex,tex},u)&&r->error()==Error::budget&&r->statistics().frameDraws==63);
    assert(r->release(tex));assert(!r->draw(mesh,mat,{tex,tex,tex},uniforms())&&r->error()==Error::invalidHandle);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native projective matrix/source upload, rigid/weighted selection, shared-image sampler views, 2D restoration and explicit conflict/lifetime checks");
}
void packedMaterials(const char* name){
    std::ifstream file(name,std::ios::binary);assert(file.good());std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    MaterialPack pack;assert(MaterialPack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);MaterialView view;assert(pack.material(3,view)==PackError::none&&view.imageIds[0]==17);
    Material state;assert(!instantiateMaterial(view,nullptr,state));FogParameters context;
    assert(instantiateMaterial(view,&context,state)); // Explicit native environment says no fog for this synthetic fixture.
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto mesh=r->createMesh(vertices(),indices);auto mat=r->createMaterial(state);
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&mat&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));assert(r->draw(mesh,mat,{tex,{},{}},uniforms()));
    assert((nativeMock::blendState==std::array<u32,6>{GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA}));
    assert(nativeMock::env[0].rgb==GPU_MODULATE&&nativeMock::env[0].alpha==GPU_MODULATE);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native material pack -> required native environment binding -> native combiner/blend preparation -> Citro3D submission (SDK substitutes)");
}
void sourceCompiledMaterials(const char* name){
    std::ifstream file(name,std::ios::binary);assert(file.good());std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    MaterialPack pack;assert(MaterialPack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);MaterialView view;assert(pack.material(1,view)==PackError::none);
    assert((view.imageIds==std::array<std::uint32_t,3>{2,1,0})&&view.state.stageCount==2&&view.state.depth==Compare::greaterEqual);
    Material state;assert(view.initialSnapshotOnly&&!instantiateMaterial(view,nullptr,state));
    assert(instantiateMaterial(view,nullptr,state,true));auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto mesh=r->createMesh(vertices(),indices);auto mat=r->createMaterial(state);std::array<std::byte,256> pixels{};auto image=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&mat&&image);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));auto u=uniforms();u.projective.enabled=true;
    assert(r->draw(mesh,mat,{image,image,{}},u)&&nativeMock::selectedShader==5);
    assert(nativeMock::env[0].rgb==GPU_MODULATE&&nativeMock::env[1].rgb==GPU_MODULATE&&nativeMock::env[1].rgbScale==2);
    assert(nativeMock::env[0].srcRgb==GPU_TEVSOURCES(GPU_TEXTURE1,GPU_PRIMARY_COLOR,GPU_PRIMARY_COLOR));
    assert(nativeMock::env[1].srcRgb==GPU_TEVSOURCES(GPU_TEXTURE0,GPU_PREVIOUS,GPU_PRIMARY_COLOR));
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS original-format source fixture -> offline native fragment template -> bounded reader -> native PICA program/state submission (SDK substitutes)");
}
void parameterizedMaterials(const char* name){
    std::ifstream file(name,std::ios::binary);assert(file.good());std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    MaterialPack pack;assert(MaterialPack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);MaterialView view;assert(pack.material(7,view)==PackError::none);
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto mesh=r->createMesh(vertices(),indices);assert(mesh);
    Material state;assert(instantiateMaterial(view,nullptr,state)&&state.stages[0].constant==0xa1b2c3d4);
    // Every selector, destination lane and byte value is independent. Verify
    // no truncation, channel alias, signed shift or last-stage special case.
    unsigned cases=0;
    for(unsigned stage=0;stage<6;++stage)for(unsigned lane=0;lane<4;++lane){
        state.stageCount=stage+1;for(auto& s:state.stages)s.constantBindings={};
        state.stages[stage].constant=0xa1b2c3d4;
        for(unsigned selector=1;selector<=32;++selector){
            state.stages[stage].constantBindings[lane]=std::uint8_t(selector);
            auto mat=r->createMaterial(state);assert(mat);
            C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
            auto u=uniforms();const unsigned source=selector-1;u.material.suppliedMask=std::uint8_t(1u<<(source/4));
            // Same prepared handle, changing only the native parameter block.
            for(unsigned value=0;value<256;++value){
                if(r->statistics().frameDraws==64){assert(r->end());nativeMock::complete();assert(r->begin(&target));}
                u.material.colors.fill(0x87654321);u.material.colors[source/4]=(u.material.colors[source/4]&~(255u<<(8*(source%4))))|(value<<(8*(source%4)));
                assert(r->draw(mesh,mat,{},u));
                const auto expected=(0xa1b2c3d4&~(255u<<(8*lane)))|(value<<(8*lane));
                assert(nativeMock::env[stage].color==expected);++cases;
            }
            // Missing producer data cannot silently reuse a prior instance.
            assert(r->end());nativeMock::complete();assert(r->begin(&target));
            const auto draws=r->statistics().draws;const auto before=nativeMock::env;u.material.suppliedMask=0;
            assert(!r->draw(mesh,mat,{},u)&&r->error()==Error::invalidAsset&&r->statistics().draws==draws);
            for(unsigned n=0;n<6;++n)assert(nativeMock::env[n].color==before[n].color);
            assert(r->end());nativeMock::complete();assert(r->release(mat));
            // Recycle retired slots before creating the next handle.
            assert(r->begin(&target));assert(r->end());nativeMock::complete();
        }
    }
    // Signed register forms (vectors 8-16): low byte, positive and negative
    // part of the raw s10 register; the supplied bit is the register's.
    for(unsigned lane=0;lane<4;++lane)for(unsigned selector=33;selector<=maxParameterBinding;++selector){
        state.stageCount=1;for(auto& s:state.stages)s.constantBindings={};
        state.stages[0].constant=0xa1b2c3d4;state.stages[0].constantBindings[lane]=std::uint8_t(selector);
        auto mat=r->createMaterial(state);assert(mat);
        C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
        const unsigned source=selector-1,vector=source/4,channel=source%4,reg=(vector-8)%3,form=(vector-8)/3;
        auto u=uniforms();u.material.suppliedMask=std::uint8_t(1u<<reg);u.material.colors.fill(0x87654321);
        for(int raw:{-1024,-300,-256,-255,-128,-1,0,1,127,128,255,256,300,1023}){
            u.material.registers.fill(std::int16_t(-77));u.material.registers[reg*4+channel]=std::int16_t(raw);
            assert(r->draw(mesh,mat,{},u));
            const int wanted=form==0?(raw&255):form==1?std::clamp(raw,0,255):std::clamp(-raw,0,255);
            assert(nativeMock::env[0].color==((0xa1b2c3d4&~(255u<<(8*lane)))|(unsigned(wanted)<<(8*lane))));++cases;
        }
        u.material.suppliedMask=std::uint8_t(7u&~(1u<<reg));assert(!r->draw(mesh,mat,{},u)&&r->error()==Error::invalidAsset);
        assert(r->end());nativeMock::complete();assert(r->release(mat));
        assert(r->begin(&target));assert(r->end());nativeMock::complete();
    }
    state.stageCount=1;state.stages[0].constantBindings={maxParameterBinding+1,0,0,0};assert(!r->createMaterial(state));
    // Mixed RGB and alpha parameter vectors plus literal retention. Alternating
    // instances must never modify the authored template or one another.
    state.stages[0].constantBindings={1,6,0,32};auto mat=r->createMaterial(state);assert(mat);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));auto a=uniforms(),b=uniforms();
    a.material.colors={0x11223344,0x55667788,0,0,0,0,0,0x99aabbcc};a.material.suppliedMask=0x83;
    b.material.colors.fill(0);b.material.suppliedMask=0x83;
    const auto allocated=nativeMock::allocationCalls;
    assert(r->draw(mesh,mat,{},a)&&nativeMock::env[0].color==0x99b27744);
    assert(r->draw(mesh,mat,{},b)&&nativeMock::env[0].color==0x00b20000);
    assert(r->draw(mesh,mat,{},a)&&nativeMock::env[0].color==0x99b27744&&nativeMock::allocationCalls==allocated);
    QuadBatch batch(*r);assert(batch.begin(mat,{},a));Quad quad;assert(batch.append(quad));
    a.material.colors.fill(0); // Batch owns its parameter snapshot.
    assert(batch.end()&&nativeMock::env[0].color==0x99b27744);
    b.material.suppliedMask=0;assert(batch.begin(mat,{},b)&&batch.append(quad));
    const auto beforeFailure=r->statistics().draws;
    assert(!batch.end()&&batch.failed()&&r->statistics().draws==beforeFailure);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS %u independent native parameter byte/lane/stage emissions, required producers, instance isolation and zero per-draw allocation\n",cases);
}
// signed_sum.hpp: stages that add a live register below zero, against GX's
// clamp((d + x) << scale) with d signed (S10) and x a byte.
void signedSums(){
    const auto byte=[](int v){return std::clamp(v,0,255);};
    const auto pica=[&](unsigned f,int x,int c,unsigned scale){ // The combiner clamps, then scales.
        assert(f==GPU_ADD||f==GPU_SUBTRACT||f==GPU_ADD_SIGNED);
        return byte(byte(f==GPU_ADD?x+c:f==GPU_SUBTRACT?x-c:x+c-128)<<scale);
    };
    // What the game side sends for the raw register `d` (J3DModel.cpp pack).
    const auto live=[&](MaterialParameters& m,unsigned vector,const std::array<int,4>& d){
        m.suppliedMask=7;m.colors[vector]=0;bool below=false;
        for(unsigned c=0;c<4;++c){m.colors[vector]|=std::uint32_t(byte(d[c]))<<(8*c);below|=d[c]<0;}
        if(!below)return;
        m.belowZero=std::uint8_t(m.belowZero|1u<<vector);
        for(unsigned c=0;c<4;++c)m.registers[vector*4+c]=std::int16_t(d[c]<0?d[c]:byte(d[c]));
    };
    const auto boundConstant=[](const Stage& s,const MaterialParameters& m){
        auto color=s.constant;
        for(unsigned c=0;c<4;++c)if(const unsigned b=s.constantBindings[c])color=(color&~(255u<<(8*c)))|(parameterByte(m,b)<<(8*c));
        return color;
    };
    // Every register value and operand byte, each scale, vector and order of
    // the two operands: one value in the three channels (the game's tints).
    unsigned long long sums=0;
    for(unsigned vector=0;vector<3;++vector)for(unsigned place=0;place<2;++place){
        Stage s;s.rgb={Source::texture0,Source::texture0,Source::primary};s.rgb[place]=Source::constant;s.rgbFunction=Combine::add;
        for(unsigned c=0;c<3;++c)s.constantBindings[c]=std::uint8_t(1+4*vector+c);
        const auto stage=signedStage(s);
        assert(stage.rgb.channels==7&&!stage.alpha.channels&&!stage.otherForms&&Source(stage.rgb.other)==Source::texture0);
        for(int d=-1024;d<1024;++d){
            MaterialParameters m;live(m,vector,{d,d,d,255});
            const auto before=boundConstant(s,m);const auto sum=signedSum(stage.rgb,s.constantBindings,m,before);
            assert(sum.exact&&(sum.function==(d<0?Combine::subtract:Combine::replace)));
            const auto color=d<0?sum.constant:before;assert(color>>24==before>>24);
            const unsigned f=d<0?GPU_SUBTRACT:GPU_ADD;
            for(unsigned scale=0;scale<3;++scale)for(int x=0;x<256;++x,++sums)
                assert(pica(f,x,int(color&255),scale)==byte((d+x)*(1<<scale))&&(color&255)==(color>>16&255));
        }
    }
    // Channels of both signs: exact within a byte's reach, else as converted.
    std::mt19937 random(63);std::uniform_int_distribution<int> any(-1024,1023),near(-128,127);
    Stage s;s.rgb={Source::constant,Source::texture0,Source::primary};s.rgbFunction=Combine::add;s.constantBindings={5,6,7,0};
    const auto stage=signedStage(s);unsigned kept=0,mixed=0;
    for(unsigned n=0;n<20000;++n){
        std::array<int,4> d{};for(auto& v:d)v=n&1?near(random):any(random);
        MaterialParameters m;live(m,1,d);const auto before=boundConstant(s,m);const auto sum=signedSum(stage.rgb,s.constantBindings,m,before);
        const int low=std::min({d[0],d[1],d[2],0}),high=std::max({byte(d[0]),byte(d[1]),byte(d[2])});
        assert(sum.exact==(!low||!high||(low>=-128&&high<=127)));
        if(!sum.exact){assert(sum.function==Combine::replace);++kept;continue;}
        mixed+=sum.function==Combine::addSigned;
        const bool changed=sum.function!=Combine::replace;const auto color=changed?sum.constant:before;
        const unsigned f=!changed?GPU_ADD:sum.function==Combine::subtract?GPU_SUBTRACT:GPU_ADD_SIGNED;
        for(unsigned c=0;c<3;++c)for(int x=0;x<256;x+=5)assert(pica(f,x,int(color>>(8*c)&255),0)==byte(d[c]+x));
    }
    assert(kept&&mixed);
    // Forms the file leaves alone, by the vectors they add.
    const auto forms=[](Combine f,std::array<Source,3> rgb,std::array<ColorOperand,3> op,std::array<std::uint8_t,4> bindings){
        Stage x;x.rgbFunction=f;x.rgb=rgb;x.rgbOperand=op;x.constantBindings=bindings;const auto r=signedStage(x);
        return std::pair<unsigned,unsigned>(r.rgb.channels,r.otherForms);};
    using P=std::pair<unsigned,unsigned>;constexpr auto K=Source::constant,T=Source::texture0,B=Source::previous;constexpr auto C=ColorOperand::color,A=ColorOperand::alpha;
    assert(forms(Combine::add,{K,T,T},{},{1,2,3,0})==P(7,0));
    assert(forms(Combine::add,{T,K,T},{C,A,C},{0,0,0,8})==P(8,0));               // C1.a in every channel.
    assert(forms(Combine::add,{T,K,T},{C,ColorOperand::green,C},{0,10,0,0})==P(2,0));
    assert(forms(Combine::add,{K,T,T},{},{13,14,15,0})==P(0,0));                  // A konst has no sign.
    assert(forms(Combine::add,{K,T,T},{},{33,34,35,0})==P(0,0));                  // The converter's own signed forms.
    assert(forms(Combine::add,{K,T,T},{ColorOperand::oneMinusColor,C,C},{1,2,3,0})==P(0,0));
    assert(forms(Combine::modulate,{K,T,T},{},{1,2,3,0})==P(0,0));                // A product reads the low byte.
    assert(forms(Combine::subtract,{K,T,T},{},{1,2,3,0})==P(0,0));                // 0 - x is 0 below zero too.
    assert(forms(Combine::interpolate,{T,K,T},{},{1,2,3,0})==P(0,0));
    assert(forms(Combine::multiplyAdd,{T,B,K},{},{5,6,7,0})==P(0,2));
    assert(forms(Combine::multiplyAdd,{K,B,T},{},{5,6,7,0})==P(0,0));
    assert(forms(Combine::addMultiply,{T,K,B},{},{9,10,11,0})==P(0,4));
    assert(forms(Combine::addSigned,{T,K,B},{},{1,2,3,0})==P(0,1));
    assert(forms(Combine::add,{K,K,T},{C,A,C},{1,2,3,16})==P(0,1));               // Two operands from one constant.
    {   // A byte the other lane reads must keep its value.
        Stage x;x.rgbFunction=Combine::add;x.rgb={K,T,T};x.constantBindings={1,2,3,0};
        x.alphaFunction=Combine::modulate;x.alpha={T,K,T};x.alphaOperand={AlphaOperand::alpha,AlphaOperand::green,AlphaOperand::alpha};
        const auto r=signedStage(x);assert(!r.rgb.channels&&r.otherForms==1);
        x.alphaOperand[1]=AlphaOperand::alpha;assert(signedStage(x).rgb.channels==7);
    }
    // Midna's skin (demo21, demo00_midna_cut00_bd_tmp.bmd material 0) through
    // the renderer: register 0 added before a x4 scale, then the pattern.
    Material skin;skin.stageCount=3;skin.textureMask=1;
    skin.stages[0].rgb=skin.stages[0].alpha={T,Source::primary,Source::primary};skin.stages[0].rgbFunction=Combine::modulate;
    skin.stages[1].rgb={K,B,Source::primary};skin.stages[1].rgbFunction=Combine::add;skin.stages[1].rgbScale=2;skin.stages[1].constantBindings={1,2,3,0};
    skin.stages[2].alpha={T,K,Source::primary};skin.stages[2].alphaFunction=Combine::add;skin.stages[2].constantBindings={0,0,0,12};
    skin.stages[1].alpha=skin.stages[2].rgb={B,Source::primary,Source::primary};
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto mesh=r->createMesh(vertices(),indices);auto mat=r->createMaterial(skin);
    std::array<std::byte,256> pixels{};auto image=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&mat&&image);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    const auto& env=nativeMock::env;
    const auto took=[&](unsigned stages,unsigned kept){const auto n=r->takeSignedStatistics();return n.stages==stages&&n.kept==kept;};
    const auto draw=[&](std::array<int,4> c0,std::array<int,4> c2){auto u=uniforms();live(u.material,0,c0);live(u.material,2,c2);assert(r->draw(mesh,mat,{image,{},{}},u));};
    const auto asConverted=[&]{
        return env[1].rgb==GPU_ADD&&env[1].srcRgb==GPU_TEVSOURCES(GPU_CONSTANT,GPU_PREVIOUS,GPU_PRIMARY_COLOR)&&env[1].rgbScale==2&&
               env[2].alpha==GPU_ADD&&env[2].srcAlpha==GPU_TEVSOURCES(GPU_TEXTURE0,GPU_CONSTANT,GPU_PRIMARY_COLOR);};
    draw({10,20,30,255},{0,0,0,7});assert(asConverted()&&(env[1].color&0xffffff)==0x1e140a&&env[2].color>>24==7&&took(0,0));
    draw({-63,-63,-63,255},{0,0,0,7});
    assert(env[1].rgb==GPU_SUBTRACT&&env[1].srcRgb==GPU_TEVSOURCES(GPU_PREVIOUS,GPU_CONSTANT,GPU_PRIMARY_COLOR)&&env[1].rgbScale==2&&(env[1].color&0xffffff)==0x3f3f3f);
    assert(env[1].alpha==GPU_REPLACE&&env[1].srcAlpha==GPU_TEVSOURCES(GPU_PREVIOUS,GPU_PRIMARY_COLOR,GPU_PRIMARY_COLOR));
    assert(env[2].alpha==GPU_ADD&&env[2].color>>24==7&&env[0].rgb==GPU_MODULATE&&took(1,0));
    draw({10,-20,30,255},{0,0,0,-255});                                          // Both signs, and the alpha lane.
    assert(env[1].rgb==GPU_ADD_SIGNED&&(env[1].color&0xffffff)==((138u)|(108u<<8)|(158u<<16)));
    assert(env[2].alpha==GPU_SUBTRACT&&env[2].srcAlpha==GPU_TEVSOURCES(GPU_TEXTURE0,GPU_CONSTANT,GPU_PRIMARY_COLOR)&&env[2].color>>24==255&&env[2].rgb==GPU_REPLACE);
    assert(took(2,0));
    draw({200,-20,30,255},{0,0,0,0});assert(asConverted()&&(env[1].color&0xffffff)==0x1e00c8&&took(0,1));
    draw({10,20,30,255},{0,0,0,7});assert(asConverted()&&(env[1].color&0xffffff)==0x1e140a&&took(0,0)); // The shared program is untouched.
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS registers below zero keep their sign: %llu sums equal to GX, both signs, forms left alone, Midna's skin through the renderer (SDK substitutes)\n",sums);
}
void bufferedCompiledMaterials(const char* name){
    std::ifstream file(name,std::ios::binary);assert(file.good());std::vector<char> bytes((std::istreambuf_iterator<char>(file)),{});
    MaterialPack pack;assert(MaterialPack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);MaterialView view;assert(pack.material(1,view)==PackError::none&&!view.initialSnapshotOnly);
    Material state;assert(instantiateMaterial(view,nullptr,state)&&state.stageCount==4&&state.bufferRgbMask==1&&state.bufferAlphaMask==0);
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto mesh=r->createMesh(vertices(),indices);auto mat=r->createMaterial(state);auto plain=r->createMaterial(Material::vertexColor());
    std::array<std::byte,256> pixels{};auto image=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&mat&&plain&&image);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));auto u=uniforms();u.projective.enabled=true;
    u.material.colors={0x01020304,0,0,0x11223344,0x55667788,0,0x99aabbcc,0};u.material.suppliedMask=0xff;
    assert(r->draw(mesh,mat,{image,image,{}},u));
    assert((nativeMock::bufferMasks==std::array<unsigned,2>{1,0})&&nativeMock::bufferColor==0&&nativeMock::selectedShader==5);
    assert(nativeMock::env[2].srcRgb==GPU_TEVSOURCES(GPU_PREVIOUS_BUFFER,GPU_CONSTANT,GPU_PREVIOUS)&&nativeMock::env[2].rgb==GPU_INTERPOLATE);
    assert(nativeMock::env[0].color==0xff888888&&nativeMock::env[1].color==0x99ffffff&&nativeMock::env[2].color==0xff223344&&nativeMock::env[3].color==0xff020304);
    assert(r->draw(mesh,plain,{},uniforms())&&(nativeMock::bufferMasks==std::array<unsigned,2>{0,0}));
    u.material.colors.fill(0);assert(r->draw(mesh,mat,{image,image,{}},u));
    assert(nativeMock::env[0].color==0xff000000&&nativeMock::env[1].color==0x00ffffff&&nativeMock::env[2].color==0xff000000&&nativeMock::env[3].color==0xff000000&&nativeMock::bufferMasks[0]==1);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS offline branched source -> native four-stage pack -> immutable dynamic constants and delayed-buffer mask submission; literal material restores masks (SDK substitutes)");
}
// Direct command words (native/pica_direct.hpp): the full forms are Citro3D
// 1.7.1's words (literal headers from its C3Di_BufInfoBind, C3Di_EffectBind,
// C3Di_SetTex, texture status, C3Di_TexEnvBind, C3D_UpdateUniforms and
// C3D_DrawElements), and any sequence of changed-register writes leaves the
// register file a full rewrite leaves. The renderer's direct path itself is
// compared draw by draw with Citro3D's emission by running this whole test
// twice (DUSK_DIRECT=1, Tools/3ds/test_native_engine.py).
void directCommandForms(){
    namespace d=dusk::pica::direct;
    using d::u32;
    std::vector<u32> buffer(4096);
    auto span=[&]{return d::Span{buffer.data(),u32(buffer.size()),0};};
    d::Statistics stats;
    {   // Buffers: LOCATION, then 36 incremental words and one pad word.
        d::Shadow k;auto s=span();d::BufferWords w{};w[0]=0x18000000u>>3;
        const auto put=[&](const d::BufferWords& v,unsigned used){return d::buffers(s,k,v[0],v.data()+1,used,stats);};
        for(unsigned i=1;i<37;++i)w[i]=0x1000u*i;
        assert(put(w,36)&&s.offset==40);
        assert(buffer[0]==0x03000000u&&buffer[1]==0x000F0200u&&buffer[2]==0x1000u&&buffer[3]==0x823F0203u&&buffer[38]==0x24000u&&buffer[39]==0);
        // One offset moved: one write; two words apart: one incremental run.
        auto t=w;t[1]=0x77;s=span();assert(put(t,36)&&s.offset==2&&buffer[0]==0x77&&buffer[1]==0x000F0203u);
        t[4]=0x99;t[6]=0x55;s=span();assert(put(t,36)&&s.offset==4&&buffer[0]==0x99&&buffer[1]==0x802F0206u&&buffer[3]==0x55);
        s=span();assert(put(t,36)&&s.offset==0);
        // One buffer left of twelve: the words of the others go to zero.
        std::fill(t.begin()+4,t.end(),0u);s=span();assert(put(t,3)&&s.offset==34&&buffer[1]==0x820F0206u&&!buffer[0]&&!buffer[32]);
        s=span();assert(put(t,3)&&s.offset==0);
    }
    {   // Effect: C3Di_EffectBind's 14 packets, 34 words.
        d::Shadow k;auto s=span();d::Effect e;e.zBuffer=true;e.cullMode=2;e.alphaTest=0x141;e.depthTest=0x1f41;e.alphaBlend=0x76010000u;e.fragOpMode=0xE40100u;
        const auto v=d::effectWords(e);
        assert(v[8]==(d::gasDepthFunction(4)<<24));
        assert(d::effect(s,k,v,stats)&&s.offset==34);
        const u32 headers[]{0x000F006Du,0x000F0040u,0x801F004Du,0x803F0104u,0x00080126u,0x000F0103u,0x000F0101u,0x000F0102u,0x00070100u,0x000F0130u,0x00010062u,0x000F0118u,0x00010061u,0x0007006Au};
        const unsigned at[]{1,3,5,9,15,17,19,21,23,25,27,29,31,33};
        for(unsigned i=0;i<14;++i)assert(buffer[at[i]]==headers[i]);
        assert(buffer[0]==1&&buffer[2]==2&&buffer[8]==0x141&&buffer[12]==0x1f41&&buffer[18]==0x76010000u);
        auto c=e;c.cullMode=1;c.depthTest=0x1f11;assert(d::effectWords(c)[8]!=v[8]);s=span();assert(d::effect(s,k,d::effectWords(c),stats)&&s.offset==6); // cull, depth, gas function
    }
    {   // A 2D unit: BORDER..ADDR incremental (6 words), TYPE; then the status.
        d::Shadow k;auto s=span();const d::UnitWords w{0,0x01000100u,0x20000006u,0x00040000u,0x03000000u,3};
        assert(d::unit(s,k,1,w,stats)&&s.offset==8&&buffer[1]==0x804F0091u&&buffer[7]==0x000F0096u&&buffer[6]==3);
        s=span();assert(d::status(s,k,0x10007u,0,stats)&&s.offset==6&&buffer[1]==0x000B0080u&&buffer[0]==0x10007u&&buffer[3]==0x00040080u&&buffer[2]==0x10000u&&buffer[5]==0x000F008Bu);
        auto t=w;t[4]=0x03100000u;s=span();assert(d::unit(s,k,1,t,stats)&&s.offset==2&&buffer[1]==0x000F0095u);
        s=span();assert(d::status(s,k,0x10007u,0,stats)&&s.offset==2&&buffer[1]==0x00040080u); // the cache clear only
    }
    {   // TEV stage 4 sits at 0xF0; a new constant colour alone is one write.
        d::Shadow k;auto s=span();const d::StageWords w{0x00e000e0u,0,0,0xffffffffu,0};
        assert(d::stage(s,k,4,w,stats)&&s.offset==6&&buffer[1]==0x804F00F0u);
        auto t=w;t[3]=0x80808080u;s=span();assert(d::stage(s,k,4,t,stats)&&s.offset==2&&buffer[1]==0x000F00F3u&&buffer[0]==0x80808080u);
    }
    {   // Uniform rows: index, then w z y x per row with one pad word; runs stop at 64 rows.
        std::array<Row,96> rows{};for(unsigned i=0;i<96;++i)rows[i]={float(i),float(i)+.25f,float(i)+.5f,float(i)+.75f};
        auto bits=[](float f){u32 b;std::memcpy(&b,&f,4);return b;};
        auto s=span();std::array<u32,3> mask{1u<<5|1u<<6,0,0};
        assert(d::uniforms(s,rows,mask,stats)&&s.offset==12);
        assert(buffer[0]==0x80000005u&&buffer[1]==0x000F02C0u&&buffer[2]==bits(5.75f)&&buffer[3]==0x007F02C1u&&buffer[4]==bits(5.5f)&&buffer[6]==bits(5.f)&&buffer[7]==bits(6.75f)&&buffer[11]==0);
        s=span();mask={~0u,~0u,0x3fu}; // rows 0-69: 64 rows, then 6
        assert(d::uniforms(s,rows,mask,stats)&&s.offset==(4+256)+(4+24));
        assert(buffer[0]==0x80000000u&&buffer[3]==0x0FFF02C1u&&buffer[260]==0x80000040u);
        // Any set of rows: the words that asking for each of the 96 gives.
        std::uint32_t seed=0x9E3779B9u;auto next=[&]{seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
        const bool asked=d::everyWord;std::vector<u32> each;
        for(unsigned step=0;step<20000;++step){
            for(auto& m:mask){m=next();for(unsigned k=next()%4;k;--k)m=next()&1?m&next():m|next();if(next()%5==0)m=0;else if(next()%5==0)m=~0u;}
            d::everyWord=true;s=span();assert(d::uniforms(s,rows,mask,stats));each.assign(buffer.begin(),buffer.begin()+s.offset);
            d::everyWord=false;s=span();assert(d::uniforms(s,rows,mask,stats)&&s.offset==each.size()&&std::equal(each.begin(),each.end(),buffer.begin()));
        }
        d::everyWord=asked;
    }
    {   // The draw: the SDK packet with this draw's index word and count.
        auto s=span();assert(d::drawPacket(s,0x80001230u,96)&&s.offset==dusk::native::pica_indexed::count);
        assert(dusk::native::pica_indexed::matches(buffer.data())&&buffer[4]==0x80001230u&&buffer[6]==96);
    }
    {   // Random changes: register by register equals the full rewrite.
        std::uint32_t seed=0x2545F491u;auto next=[&]{seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed;};
        d::Shadow kept;nativeMock::c3d::Reader byChange,byWhole;
        std::vector<u32> a(8192),b(8192);
        d::BufferWords buffers{};unsigned used=0;d::Effect e{};std::array<d::UnitWords,3> units{};std::array<d::StageWords,6> stages{};u32 config=0;
        for(unsigned step=0;step<4000;++step){
            const unsigned what=next()%8;
            if(what==0){ // A word of the buffers in use, or another number of them: 0 to 12, of three words.
                if(next()%4)buffers[next()%(used+1)]=next()&0xfff;
                else{used=3*(next()%13);std::fill(buffers.begin()+1+used,buffers.end(),0u);}
            }
            else if(what==1){e.cullMode=next()%3;e.depthTest=next()&0x1f71;}
            else if(what==2){e.alphaBlend=next();e.alphaTest=next()&0xff71;}
            else if(what<5)units[next()%3][next()%6]=next()&0xffff;
            else if(what<7)stages[next()%6][next()%5]=next();
            else config=next()&0x7;
            if(next()%50==0)kept.forget();
            d::Span x{a.data(),u32(a.size()),0},y{b.data(),u32(b.size()),0};d::Shadow fresh;
            assert(d::buffers(x,kept,buffers[0],buffers.data()+1,used,stats)&&d::buffers(y,fresh,buffers[0],buffers.data()+1,used,stats));
            assert(d::effect(x,kept,d::effectWords(e),stats)&&d::effect(y,fresh,d::effectWords(e),stats));
            for(unsigned n=0;n<3;++n)assert(d::unit(x,kept,n,units[n],stats)&&d::unit(y,fresh,n,units[n],stats));
            assert(d::status(x,kept,config|0x10000u,0,stats)&&d::status(y,fresh,config|0x10000u,0,stats));
            for(unsigned n=0;n<6;++n)assert(d::stage(x,kept,n,stages[n],stats)&&d::stage(y,fresh,n,stages[n],stats));
            assert(x.offset<=y.offset);
            byChange.read(a.data(),0,x.offset);byWhole.read(b.data(),0,y.offset);
            assert(byChange.registers==byWhole.registers);
        }
    }
    std::puts("PASS direct command words: Citro3D 1.7.1's full forms word for word, changed-register writes equal to full rewrites (4000 random steps)");
}
void samplerRenderer(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto mesh=r->createMesh(vertices(),indices);
    auto m=Material::textured();m.textureMask=7;m.stageCount=3;
    for(unsigned n=1;n<3;++n){m.stages[n].rgb={Source::previous,Source(unsigned(Source::texture0)+n),Source::primary};m.stages[n].alpha=m.stages[n].rgb;m.stages[n].rgbFunction=m.stages[n].alphaFunction=Combine::modulate;}
    // Nearest filters: the unit takes the image itself unless a sampler asks
    // otherwise (a linear blend of levels would get a one-level view, below).
    auto mat=r->createMaterial(m);TextureInfo info{32,32,TextureFormat::rgba8,Wrap::repeat,Wrap::mirror,false,3};std::vector<std::byte> pixels(textureBytes(info));auto image=r->createTexture(info,pixels);assert(mesh&&mat&&image);
    auto blended=r->createTexture(TextureInfo{32,32,TextureFormat::rgba8,Wrap::repeat,Wrap::mirror,true,3},pixels);assert(blended);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));auto u=uniforms();assert(r->draw(mesh,mat,{image,image,image},u));
    auto* owned=nativeMock::textures[0];const auto initial=*owned;const auto allocations=nativeMock::allocationCalls;const auto bytes=r->statistics().textureBytes;
    unsigned cases=0;
    for(unsigned filter=0;filter<12;++filter)for(unsigned s=0;s<3;++s)for(unsigned t=0;t<3;++t)for(unsigned first=0;first<3;++first)for(unsigned last=first;last<3;++last)for(int bias:{-4096,-1,0,1,4095}){
        if(r->statistics().frameDraws==64){assert(r->end());nativeMock::complete();assert(r->begin(&target));}
        u.samplerMask=7;u.projective.enabled=cases&1;
        for(unsigned n=0;n<3;++n)u.samplers[n]={Wrap((s+n)%3),Wrap((t+n)%3),Filter(filter&1),Filter((filter>>1)&1),Filter(filter>>2),std::uint8_t(first),std::uint8_t(last),std::int16_t(bias)};
        assert(r->draw(mesh,mat,{image,image,image},u));
        for(unsigned n=0;n<3;++n){const auto* view=nativeMock::textures[n];const auto& sample=u.samplers[n];assert(view!=owned&&view->data==initial.data);
            // Main-pass units read one level where the sampler blends two, and two where it says blended.
            const bool oneLevel=sample.mipmap==Filter::linear&&first<last&&!(n==0&&u.projective.enabled);
            const unsigned param=GPU_TEXTURE_MAG_FILTER(unsigned(sample.magnify))|GPU_TEXTURE_MIN_FILTER(unsigned(sample.minify))|GPU_TEXTURE_MIP_FILTER(oneLevel||sample.mipmap==Filter::nearest?0u:1u)|
                GPU_TEXTURE_WRAP_S(sample.wrapS==Wrap::clamp?GPU_CLAMP_TO_EDGE:sample.wrapS==Wrap::repeat?GPU_REPEAT:GPU_MIRRORED_REPEAT)|GPU_TEXTURE_WRAP_T(sample.wrapT==Wrap::clamp?GPU_CLAMP_TO_EDGE:sample.wrapT==Wrap::repeat?GPU_REPEAT:GPU_MIRRORED_REPEAT);
            constexpr unsigned mask=GPU_TEXTURE_MAG_FILTER(1)|GPU_TEXTURE_MIN_FILTER(1)|GPU_TEXTURE_MIP_FILTER(1)|GPU_TEXTURE_WRAP_S(3)|GPU_TEXTURE_WRAP_T(3);
            assert((view->param&mask)==param&&view->minLevel==first&&view->maxLevel==last&&view->lodBias==(unsigned(bias)&0x1fff));
            assert(((view->param>>28)&7)==(n==0&&u.projective.enabled?GPU_TEX_PROJECTION:GPU_TEX_2D));
        }
        assert(nativeMock::textures[0]!=nativeMock::textures[1]&&nativeMock::textures[1]!=nativeMock::textures[2]);
        assert(owned->param==initial.param&&owned->maxLevel==initial.maxLevel&&owned->minLevel==initial.minLevel&&owned->lodBias==initial.lodBias);
        assert(nativeMock::allocationCalls==allocations&&r->statistics().textureBytes==bytes);++cases;
    }
    assert(r->end());nativeMock::complete();assert(r->begin(&target));u=uniforms();assert(r->draw(mesh,mat,{image,image,image},u));for(auto* view:nativeMock::textures)assert(view==owned);
    {   // An image whose own filter blends two levels: a one-level view of the same storage.
        assert(r->draw(mesh,mat,{blended,blended,blended},u));
        constexpr unsigned filters=GPU_TEXTURE_MAG_FILTER(GPU_LINEAR)|GPU_TEXTURE_MIN_FILTER(GPU_LINEAR);
        for(auto* view:nativeMock::textures)assert(view!=owned&&view->data!=initial.data&&(view->param&GPU_TEXTURE_MIP_FILTER(GPU_LINEAR))==0&&
                                                    (view->param&filters)==filters&&view->minLevel==0&&view->maxLevel==2);
        assert(r->draw(mesh,mat,{image,image,image},u));for(auto* view:nativeMock::textures)assert(view==owned);
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    {   // The A/Bs of the light beams, whose sampler says blended: B reads one
        // level of them, leaves them out, or drops their pixels of alpha 0.
        using Probe=profile::BeamProbe;auto& beams=profile::beamCensus;beams.on=true;
        auto light=m;light.depthWrite=false;light.blend=Blend::custom; // The state of every beam on the disc.
        light.customBlend={BlendEquation::add,BlendEquation::add,BlendFactor::sourceAlpha,BlendFactor::one,BlendFactor::sourceAlpha,BlendFactor::one};
        assert(r->end());nativeMock::complete();const auto glow=r->createMaterial(light);assert(glow&&r->begin(&target));
        const Sampler beam{Wrap::repeat,Wrap::mirror,Filter::linear,Filter::linear,Filter::blended,0,2,-103};auto wall=beam;wall.mipmap=Filter::linear;
        const auto draw=[&](Probe probe,MaterialHandle with,const Sampler& first){
            const auto before=nativeMock::draws;beams.reset();beams.probe=probe;
            u=uniforms();u.samplerMask=3;u.samplers={first,wall,{}};assert(r->draw(mesh,with,{image,image,image},u));
            return nativeMock::draws-before;
        };
        const auto levels=[](unsigned n){return bool(nativeMock::textures[n]->param&GPU_TEXTURE_MIP_FILTER(GPU_LINEAR));};
        const auto test=[]{return c3dState().effect.alphaTest;};
        constexpr u32 none=u32(GPU_ALWAYS)<<4,above0=1|u32(GPU_GREATER)<<4;
        for(const auto probe:{Probe::none,Probe::single,Probe::left,Probe::tested}){
            assert(draw(probe,glow,wall)==1&&!levels(0)&&test()==none&&!beams.changed&&!beams.indices);
            assert(draw(probe,glow,beam)==(probe==Probe::left?0u:1u)&&beams.indices==indices.size()&&beams.changed==(probe==Probe::none?0u:1u));
            if(probe!=Probe::left)assert(levels(0)==(probe!=Probe::single)&&!levels(1)&&test()==(probe==Probe::tested?above0:none));
        }
        assert(draw(Probe::tested,mat,beam)==1&&test()==none&&!beams.changed); // It writes its depth.
        beams.on=false;assert(draw(Probe::left,glow,beam)==1&&levels(0)&&!beams.changed&&!beams.indices);beams.probe=Probe::none;
    }
#endif
    const auto draws=nativeMock::draws;
    for(unsigned bad=0;bad<7;++bad){u=uniforms();u.samplerMask=1;if(bad==0)u.samplers[0].lastLevel=3;if(bad==1)u.samplers[0].firstLevel=1;if(bad==2)u.samplers[0].lodBias=4096;if(bad==3)u.samplers[0].lodBias=-4097;if(bad==4)u.samplers[0].minify=Filter(2);if(bad==5)u.samplers[0].magnify=Filter(2);if(bad==6)u.samplers[0].mipmap=Filter(3);assert(!r->draw(mesh,mat,{image,image,image},u)&&nativeMock::draws==draws);}
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS %u independent native sampler combinations on three shared-image units, projected/2D views, mip/bias bounds, immutable owned storage and zero per-draw allocation\n",cases);
}
std::vector<char> readFile(const char* path){std::ifstream file(path,std::ios::binary);assert(file.good());return {(std::istreambuf_iterator<char>(file)),{}};}
void nativeModels(const char* meshPath,const char* imagePath,const char* materialPath){
    auto meshBytes=readFile(meshPath),imageBytes=readFile(imagePath),materialBytes=readFile(materialPath);MeshPack geometry;TexturePack pixels;MaterialPack fragments;
    assert(MeshPack::open(std::as_bytes(std::span(meshBytes)),geometry)==PackError::none&&TexturePack::open(std::as_bytes(std::span(imageBytes)),pixels)==PackError::none&&MaterialPack::open(std::as_bytes(std::span(materialBytes)),fragments)==PackError::none);
    std::array<PartBinding,3> bindings{};bindings[0].mesh=3;bindings[0].material=23;bindings[0].samplerMask=1;bindings[0].samplers[0]={Wrap::repeat,Wrap::mirror,Filter::nearest,Filter::nearest,Filter::nearest,0,1,0};
    bindings[1]=bindings[0];bindings[1].mesh=17;bindings[1].uniformSlot=1;bindings[1].samplers[0]={Wrap::mirror,Wrap::clamp,Filter::linear,Filter::linear,Filter::linear,0,0,-1};
    bindings[2].mesh=3;bindings[2].material=29;
    std::array<DrawUniforms,2> parameters{uniforms(),uniforms()};for(auto& u:parameters){u.palette.count=3;u.material.suppliedMask=1;}parameters[0].material.colors[0]=0x11223344;parameters[1].material.colors[0]=0x55667788;parameters[1].viewProjection[0][0]=2;
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto model=std::make_unique<Model>();
    const auto initialAllocations=nativeMock::allocationCalls;
    assert(reuseCheckedViews); // As shipped.
    std::array<PartBinding,65> tooMany{};assert(!model->load(*r,geometry,fragments,pixels,{})&&!model->load(*r,geometry,fragments,pixels,tooMany)&&nativeMock::allocationCalls==initialAllocations);
    for(bool reuse:{false,true})for(unsigned invalid=0;invalid<8;++invalid){auto bad=bindings;
        reuseCheckedViews=reuse;
        if(invalid==0)bad[2].mesh=99;if(invalid==1)bad[2].material=37;if(invalid==2)bad[2].material=41;if(invalid==3)bad[2].material=43;if(invalid==4)bad[2].uniformSlot=maxModelParts;if(invalid==5)bad[0].samplers[0].lastLevel=2;if(invalid==6)bad[0].samplerMask=0;
        if(invalid>=1&&invalid<=3)bad[2].samplerMask=1;
        if(invalid==7)bad[1].samplers[0].lastLevel=2; // same image, different sampler
        assert(!model->load(*r,geometry,fragments,pixels,bad)&&model->error()==Error::invalidAsset&&model->parts()==0&&nativeMock::allocationCalls==initialAllocations);
    }
    {
        // Every call must independently validate even a previously seen
        // buffer address, mesh ID and shared texture ID.
        MeshView mv;TextureView tv;MaterialView state;
        assert(geometry.mesh(3,mv)==PackError::none);
        assert(fragments.material(23,state)==PackError::none);
        assert(pixels.image(state.imageIds[0],tv)==PackError::none);
        auto changed=[&](auto& bytes,std::span<const std::byte> payload){
            auto all=std::as_writable_bytes(std::span(bytes));
            const auto offset=std::size_t(payload.data()-all.data());
            assert(offset<all.size()&&!payload.empty());
            all[offset]^=std::byte{1};
            assert(!model->load(*r,geometry,fragments,pixels,bindings));
            assert(model->error()==Error::invalidAsset&&model->parts()==0&&nativeMock::allocationCalls==initialAllocations);
            all[offset]^=std::byte{1};
        };
        for(bool reuse:{false,true}){
            reuseCheckedViews=reuse;
            changed(meshBytes,mv.vertices);
            changed(meshBytes,mv.indices);
            changed(imageBytes,tv.payload);
        }
    }
    for(unsigned offset=1;offset<=3;++offset){nativeMock::failAllocationAt=nativeMock::allocationCalls+offset;
        assert(!model->load(*r,geometry,fragments,pixels,bindings)&&model->error()==Error::allocation&&model->parts()==0);nativeMock::failAllocationAt=0;
        assert(r->begin(&target));assert(r->statistics().meshBytes==0&&r->statistics().textureBytes==256);assert(r->end());nativeMock::complete();
    }
    nativeMock::failPublicationAt=nativeMock::publicationCalls+3;assert(!model->load(*r,geometry,fragments,pixels,bindings)&&model->error()==Error::publication);nativeMock::failPublicationAt=0;
    assert(r->begin(&target)&&r->statistics().meshBytes==0&&r->statistics().textureBytes==256);assert(r->end());nativeMock::complete();
    assert(model->load(*r,geometry,fragments,pixels,bindings)&&model->parts()==3);auto resources=model->resources();assert(resources.meshes==2&&resources.materials==2&&resources.images==1);
    // Input binding storage is borrowed only during load; subsequent edits do
    // not mutate the prepared order, pose slots or sampler descriptors.
    auto edited=bindings;edited[0].mesh=999;assert(!model->load(*r,geometry,fragments,pixels,edited)&&model->parts()==3);
    std::vector<char>().swap(meshBytes);std::vector<char>().swap(imageBytes);std::vector<char>().swap(materialBytes); // No file spans may survive load.
    auto saved=bindings;bindings[0].uniformSlot=63;bindings[0].samplers[0].wrapS=Wrap::clamp; // Loaded model owns metadata.
    void* owner=nativeMock::tls;int stranger;nativeMock::tls=&stranger;assert(!model->unload()&&model->error()==Error::wrongThread&&model->parts()==3);nativeMock::tls=owner;
    assert(r->begin(&target));auto badParameters=parameters;badParameters[1].palette.count=1;const auto before=nativeMock::draws;
    assert(!model->draw({})&&nativeMock::draws==before);
    auto result=model->draw(badParameters);assert(!result&&result.submitted==0&&result.error==Error::invalidAsset&&nativeMock::draws==before);
    badParameters=parameters;badParameters[1].material.suppliedMask=0;assert(!model->draw(badParameters)&&nativeMock::draws==before);
    badParameters=parameters;badParameters[1].projective.enabled=true;badParameters[1].uvTransforms[0].source=2;assert(!model->draw(badParameters)&&nativeMock::draws==before);
    nativeMock::traceSize=0;nativeMock::traceDraws=true;const auto allocated=nativeMock::allocationCalls;result=model->draw(parameters);assert(result&&result.submitted==3&&nativeMock::traceSize==3);
    const auto& a=nativeMock::drawTrace[0];const auto& b=nativeMock::drawTrace[1];const auto& c=nativeMock::drawTrace[2];
    assert(a.count==6&&b.count==3&&c.count==6&&a.images[0]==b.images[0]&&a.images[0]!=c.images[0]);
    assert(a.constant==0x11223344&&b.constant==0x55667788&&a.projectionX==1&&b.projectionX==2&&a.sampling[0]!=b.sampling[0]);
    assert(nativeMock::allocationCalls==allocated);
    // The first part reuses the vertex buffer the previous draw left bound
    // (emit skips unchanged state), so the next buffer setup is the second part's.
    nativeMock::failBufferAt=nativeMock::bufferCalls+1;result=model->draw(parameters);assert(!result&&result.submitted==1&&result.error==Error::backend);nativeMock::failBufferAt=0;nativeMock::traceDraws=false;
    assert(r->end());const auto retained=r->statistics().textureBytes;assert(model->unload()&&model->parts()==0&&r->statistics().textureBytes==retained);assert(!r->begin(&target)&&r->error()==Error::busy);
    nativeMock::complete();assert(r->begin(&target)&&r->statistics().textureBytes==256&&r->statistics().meshBytes==0);assert(r->end());nativeMock::complete();
    assert(model->unload());assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    meshBytes=readFile(meshPath);imageBytes=readFile(imagePath);materialBytes=readFile(materialPath);
    assert(MeshPack::open(std::as_bytes(std::span(meshBytes)),geometry)==PackError::none&&TexturePack::open(std::as_bytes(std::span(imageBytes)),pixels)==PackError::none&&MaterialPack::open(std::as_bytes(std::span(materialBytes)),fragments)==PackError::none);
    Limits cfg;cfg.drawsPerFrame=2;assert(r->initialize(cfg));assert(model->load(*r,geometry,fragments,pixels,saved));assert(r->begin(&target));
    const auto beforeBudget=nativeMock::draws;result=model->draw(parameters);assert(!result&&result.error==Error::budget&&result.submitted==0&&nativeMock::draws==beforeBudget);
    assert(model->unload()&&r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native resident model: shared resources, independent part samplers/poses/colors, complete dependency preflight, allocation/publication rollback, ordered submission, partial backend failure and GPU-dependent retirement");
}
// A model the game deforms (DEFORM_MAP_FORMAT.md): its positions, and its
// normals when the map names them, come from the game's arrays in a second
// buffer, everything else from the resident vertices.
void deformedModels(const char* meshPath,const char* imagePath,const char* materialPath){
    auto meshBytes=readFile(meshPath),imageBytes=readFile(imagePath),materialBytes=readFile(materialPath);MeshPack geometry;TexturePack pixels;MaterialPack fragments;
    assert(MeshPack::open(std::as_bytes(std::span(meshBytes)),geometry)==PackError::none&&TexturePack::open(std::as_bytes(std::span(imageBytes)),pixels)==PackError::none&&MaterialPack::open(std::as_bytes(std::span(materialBytes)),fragments)==PackError::none);
    std::array<PartBinding,2> bindings{};bindings[0].mesh=3;bindings[0].material=23;bindings[0].samplerMask=1;bindings[1]=bindings[0];bindings[1].mesh=17;bindings[1].uniformSlot=1;
    std::array<DrawUniforms,2> parameters{uniforms(),uniforms()};for(auto& u:parameters){u.palette.count=3;u.material.suppliedMask=1;}
    const std::array<const DrawUniforms*,2> records{&parameters[0],&parameters[1]};const std::array<std::uint16_t,2> slots{0,1};
    std::array<std::vector<Vertex>,2> baked;std::array<std::uint32_t,2> ids{3,17};
    for(unsigned n=0;n<2;++n){MeshView v;assert(geometry.mesh(ids[n],v)==PackError::none);baked[n].resize(v.vertices.size()/sizeof(Vertex));std::memcpy(static_cast<void*>(baked[n].data()),v.vertices.data(),v.vertices.size());}
    // What the PICA reads for one vertex: every buffer's element from its own
    // address, component after component (12-15: 4 to 16 bytes of padding).
    const auto fetch=[](unsigned index){
        Vertex out{};const auto& b=nativeMock::buffer;const auto& attr=nativeMock::attributes;unsigned seen=0;
        const std::array<unsigned,8> at{0,12,24,32,40,48,52,56};
        const auto element=[&](const void* data,unsigned stride,unsigned count,std::uint64_t order){
            const auto* from=static_cast<const std::byte*>(data)+std::size_t(stride)*index;unsigned used=0;
            for(unsigned c=0;c<count;++c){const unsigned k=unsigned(order>>(4*c))&15;if(k>=12){used+=4*(k-11);continue;}
                const unsigned size=attr.size[k]*(attr.type[k]==3?4u:attr.type[k]==2?2u:1u);assert(k<8&&attr.reg[k]==k&&!(seen&(1u<<k)));seen|=1u<<k;
                std::memcpy(reinterpret_cast<std::byte*>(&out)+at[k],from+used,size);used+=size;}
            assert(used==stride);};
        element(b.data,b.stride,b.fields,b.order);if(b.warp)element(b.warp,b.warpStride,b.warpCount,b.warpOrder);assert(seen==255);return out;};
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};unsigned vertices=0;
    for(const bool normals:{false,true}){
        // Both meshes read the same arrays, from the last element backwards.
        const unsigned elements=unsigned(std::max(baked[0].size(),baked[1].size()))+3;std::vector<std::uint32_t> words(8+2*4);
        const auto index=[&](unsigned n,unsigned i,bool normal){return elements-1-i-(normal?2:n);};
        for(unsigned n=0;n<2;++n)for(unsigned lane=0;lane<2;++lane){
            words[8+4*n]=ids[n];words[8+4*n+1]=std::uint32_t(baked[n].size());if(lane&&!normals)continue;
            words[8+4*n+2+lane]=std::uint32_t(words.size()*4);const auto first=words.size();words.resize(first+(baked[n].size()+1)/2);
            for(unsigned i=0;i<baked[n].size();++i)words[first+i/2]|=index(n,i,lane!=0)<<(16*(i&1));}
        std::memcpy(words.data(),"DUSKDM01",8);words[2]=1;words[3]=std::uint32_t(words.size()*4);words[4]=2;words[5]=elements;words[6]=normals?elements:0;
        const auto bytes=std::as_bytes(std::span(words));words[7]=crc32(bytes.first(28),bytes.subspan(32));
        DeformMap map;assert(DeformMap::open(bytes,map)==PackError::none&&map.size()==2);
        auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto model=std::make_unique<Model>();assert(model->load(*r,geometry,fragments,pixels,bindings,nullptr,nullptr,&map));
        std::vector<float> positions(3*elements),directions(3*elements);
        const auto fill=[&](float base){for(unsigned i=0;i<3*elements;++i){positions[i]=base+i;directions[i]=(int(i%5)-2)*.25f;}};
        const auto draw=[&](unsigned n,const DeformedArrays* arrays){const std::array<unsigned,1> part{n};return bool(model->drawPartsBySlot(part,slots,records,arrays));};
        const auto as=[&](unsigned n,bool moved){for(unsigned i=0;i<baked[n].size();++i,++vertices){Vertex want=baked[n][i];
                if(moved){std::memcpy(want.position.data(),&positions[3*index(n,i,false)],12);if(normals)std::memcpy(want.normal.data(),&directions[3*index(n,i,true)],12);}
                const Vertex got=fetch(i);if(std::memcmp(&got,&want,sizeof got))return false;}
            return true;};
        const DeformedArrays arrays{positions.data(),directions.data(),elements,elements};
        for(unsigned picture=0;picture<3;++picture){fill(100.f*picture);assert(r->begin(&target)&&draw(0,&arrays)&&as(0,true)&&draw(1,&arrays)&&as(1,true));
            const auto* stream=nativeMock::buffer.warp;assert(draw(1,&arrays)&&as(1,true)&&nativeMock::buffer.warp==stream); // Once a picture.
            assert(draw(0,nullptr)&&as(0,false)&&draw(0,&arrays)&&as(0,true));const auto s=r->takeDeformStatistics();
            assert(s.draws==4&&s.vertices==2*baked[0].size()+2*baked[1].size()&&!s.atRest&&r->end());nativeMock::complete();}
        // Left at rest and counted: no arrays, arrays shorter than the map
        // needs, a position that is not one.
        const auto rest=[&](DeformedArrays bad){assert(r->begin(&target)&&draw(0,&bad)&&as(0,false)&&r->takeDeformStatistics().atRest==1&&r->end());nativeMock::complete();};
        rest({nullptr,directions.data(),elements,elements});rest({positions.data(),directions.data(),elements-1,elements});
        if(normals){rest({positions.data(),nullptr,elements,elements});rest({positions.data(),directions.data(),elements,elements-1});}
        for(const float wrong:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),2097152.f}){fill(0);positions[3*index(0,1,false)+1]=wrong;rest(arrays);}
        assert(model->unload()&&r->begin(&target)&&r->end());nativeMock::complete();
        // A bank converted before the maps.
        assert(model->load(*r,geometry,fragments,pixels,bindings));fill(5);rest(arrays);
        assert(model->unload()&&r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    }
    std::printf("PASS deformed models: %u vertices read as the PICA does, positions and normals from the game's arrays and the rest from the resident buffer, one copy a picture, at rest without usable arrays (SDK substitutes)\n",vertices);
}
void nativeScenes(const char* meshPath,const char* imagePath,const char* materialPath){
    auto meshBytes=readFile(meshPath),imageBytes=readFile(imagePath),materialBytes=readFile(materialPath);MeshPack geometry;TexturePack pixels;MaterialPack fragments;
    assert(MeshPack::open(std::as_bytes(std::span(meshBytes)),geometry)==PackError::none&&TexturePack::open(std::as_bytes(std::span(imageBytes)),pixels)==PackError::none&&MaterialPack::open(std::as_bytes(std::span(materialBytes)),fragments)==PackError::none);
    std::array<PartBinding,3> bindings{};bindings[0].mesh=3;bindings[0].material=23;bindings[0].samplerMask=1;bindings[1]=bindings[0];bindings[1].mesh=17;bindings[1].uniformSlot=1;bindings[1].samplers[0].wrapS=Wrap::mirror;bindings[2].mesh=3;bindings[2].material=47;
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    auto r=std::make_unique<Renderer>();Limits limits;limits.drawsPerFrame=Scene::capacity;limits.commandBytes=32768+Scene::capacity*4096;assert(r->initialize(limits));
    auto a=std::make_unique<Model>(),b=std::make_unique<Model>();assert(a->load(*r,geometry,fragments,pixels,bindings));bindings[1].uniformSlot=63;assert(b->load(*r,geometry,fragments,pixels,bindings));
    std::vector<std::byte> snapshotPixels(64*64*4);const auto snapshotImage=r->createTexture({64,64,TextureFormat::rgba8},snapshotPixels);assert(snapshotImage);
    std::array<DrawUniforms,8> parameters;
    for(unsigned n=0;n<parameters.size();++n){parameters[n]=uniforms();parameters[n].palette.count=3;parameters[n].material.suppliedMask=1;parameters[n].material.colors[0]=0xff000000|n;parameters[n].viewProjection[0][0]=float(n+1);}
    assert(!a->drawPart(0,parameters[0])&&!a->drawParts({},parameters));
    C3D_RenderTarget colorOnly{{reinterpret_cast<void*>(1),240,400,nullptr}};assert(r->begin(&colorOnly));
    std::array<SceneItem,2> noDepth{{{a.get(),&parameters[0],2,0,0},{a.get(),&parameters[1],1,1,0}}};
    const auto beforeDepth=nativeMock::draws;
    auto depthResult=Scene::draw(*r,noDepth);assert(!depthResult&&depthResult.submitted==0&&depthResult.error==Error::invalidAsset&&nativeMock::draws==beforeDepth);
    assert(Scene::draw(*r,std::span(noDepth).first(1))&&a->drawParts(std::array<unsigned,1>{2},parameters));assert(r->end());nativeMock::complete();
    assert(r->begin(&target));const auto before=nativeMock::draws,allocations=nativeMock::allocationCalls;
    auto invalid=parameters[1];invalid.material.suppliedMask=0;
    assert(!a->drawPart(0,invalid)&&nativeMock::draws==before);
    assert(a->drawPart(2,invalid)); // Unselected material's color input is irrelevant.
    assert(b->drawPart(1,parameters[1])); // Direct input does not use pack slot63.
    assert(!a->drawPart(3,parameters[0]));
    {   // Model plan bit 31: unit 0 reads the game's frame copy (projected or
        // from a UV channel) and samples the renderer's frame snapshot in
        // place of the part's bank image.
        auto snap=parameters[0];snap.sceneSnapshot=true;snap.projective.enabled=true;snap.projective.rows[2]={0,0,1,0};
        const auto drawn=nativeMock::draws;
        assert(!a->drawPart(0,snap)&&nativeMock::draws==drawn); // No snapshot image set.
        auto flat=snap;flat.projective.enabled=false;flat.uvTransforms[0].source=UvTransform::normalSource;r->setSceneSnapshot(snapshotImage);
        assert(!a->drawPart(0,flat)&&nativeMock::draws==drawn); // Through the projection or a UV channel only.
        flat.uvTransforms[0]=UvTransform::identity(0);flat.uvTransforms[0].rows[1]={0,-.5f,1};
        nativeMock::traceSize=0;nativeMock::traceDraws=true;
        assert(a->drawPart(0,snap)&&a->drawPart(0,flat)&&a->drawPart(0,parameters[0])&&nativeMock::traceSize==3);
        assert(nativeMock::drawTrace[0].images[0]==nativeMock::drawTrace[1].images[0]&&nativeMock::drawTrace[0].images[0]!=nativeMock::drawTrace[2].images[0]);
        nativeMock::traceDraws=false;r->setSceneSnapshot({});
    }
    std::array<unsigned,3> selected{1,2,1};nativeMock::traceSize=0;nativeMock::traceDraws=true;
    auto result=a->drawParts(selected,parameters);assert(result&&result.submitted==3);
    assert(nativeMock::drawTrace[0].count==3&&nativeMock::drawTrace[1].count==6&&nativeMock::drawTrace[2].count==3);
    assert(nativeMock::drawTrace[0].projectionX==2&&nativeMock::drawTrace[2].projectionX==2);
    selected[2]=64;const auto afterSelected=nativeMock::draws,afterBuffers=nativeMock::bufferCalls;
    assert(!a->drawParts(selected,parameters)&&nativeMock::draws==afterSelected&&nativeMock::bufferCalls==afterBuffers);
    assert(!b->drawParts(std::array<unsigned,1>{1},parameters));
    nativeMock::traceDraws=false;nativeMock::failBufferAt=nativeMock::bufferCalls+2;selected={0,1,2};result=a->drawParts(selected,parameters);assert(!result&&result.submitted==1&&result.error==Error::backend);nativeMock::failBufferAt=0;assert(r->end());nativeMock::complete();
    // Independent minimum-selection oracle, not the implementation's std::sort.
    assert(r->begin(&target));nativeMock::traceSize=0;nativeMock::traceDraws=true;
    assert(a->drawPart(0,parameters[0])&&b->drawPart(1,parameters[1]));
    const auto imageA=nativeMock::drawTrace[0].images[0],imageB=nativeMock::drawTrace[1].images[0];assert(imageA!=imageB);
    nativeMock::traceDraws=false;assert(r->end());nativeMock::complete();
    unsigned seed=0x5363656e;
    for(unsigned fixture=0;fixture<256;++fixture){assert(r->begin(&target));std::array<SceneItem,8> items;
        for(unsigned n=0;n<items.size();++n){seed=1664525u*seed+1013904223u;items[n]={n&1?b.get():a.get(),&parameters[n],n&1,seed%5,std::uint16_t((seed>>16)%3)};}
        std::array<unsigned,8> expected{};std::array<bool,8> used{};
        for(unsigned out=0;out<items.size();++out){unsigned best=unsigned(items.size());
            for(unsigned n=0;n<items.size();++n)if(!used[n]&&(best==items.size()||items[n].pass<items[best].pass||(items[n].pass==items[best].pass&&items[n].order<items[best].order)))best=n;
            used[best]=true;expected[out]=best;
        }
        nativeMock::traceSize=0;nativeMock::traceDraws=true;result=Scene::draw(*r,items);assert(result&&result.submitted==items.size()&&nativeMock::traceSize==items.size());
        for(unsigned n=0;n<items.size();++n){const unsigned entry=expected[n];const auto& trace=nativeMock::drawTrace[n];assert(trace.constant==(0xff000000|entry)&&trace.projectionX==float(entry+1)&&trace.count==(entry&1?3:6)&&trace.images[0]==(entry&1?imageB:imageA));}
        nativeMock::traceDraws=false;assert(r->end());nativeMock::complete();
    }
    assert(r->begin(&target));std::array<SceneItem,2> items{{{a.get(),&parameters[0],0,1,0},{b.get(),&parameters[1],1,0,0}}};
    for(unsigned bad=0;bad<7;++bad){auto rejected=items;auto wrong=parameters[1];
        if(bad==0)rejected[1].model=nullptr;if(bad==1)rejected[1].parameters=nullptr;if(bad==2)rejected[1].part=64;
        if(bad==3){wrong.palette.count=1;rejected[1].parameters=&wrong;}if(bad==4){wrong.material.suppliedMask=0;rejected[1].parameters=&wrong;}
        if(bad==5){wrong.samplerMask=1;rejected[1].parameters=&wrong;}if(bad==6){wrong.projective.enabled=true;wrong.uvTransforms[0].source=2;rejected[1].parameters=&wrong;}
        const auto draws=nativeMock::draws,buffers=nativeMock::bufferCalls;result=Scene::draw(*r,rejected);assert(!result&&result.submitted==0&&nativeMock::draws==draws&&nativeMock::bufferCalls==buffers);
    }
    Model unloaded;items[1].model=&unloaded;assert(!Scene::draw(*r,items));items[1].model=b.get();
    Renderer foreign;result=Scene::draw(foreign,items);assert(!result&&result.error==Error::protocol);
    int stranger;void* owner=nativeMock::tls;nativeMock::tls=&stranger;result=Scene::draw(*r,items);assert(!result&&result.error==Error::wrongThread);assert(!a->drawPart(0,parameters[0])&&!a->drawParts(std::array<unsigned,1>{0},parameters));nativeMock::tls=owner;
    assert(Scene::draw(*r,{}));assert(r->end());nativeMock::complete();
    // Backend failures are real partial submission, never whole-scene success.
    for(unsigned failure=1;failure<=2;++failure){assert(r->begin(&target));nativeMock::failBufferAt=nativeMock::bufferCalls+failure;
        result=Scene::draw(*r,items);assert(!result&&result.error==Error::backend&&result.submitted==failure-1);nativeMock::failBufferAt=0;assert(r->end());nativeMock::complete();}
    assert(r->begin(&target));std::array<SceneItem,Scene::capacity+1> full;
    for(unsigned n=0;n<full.size();++n)full[n]={n&1?a.get():b.get(),&parameters[n%8],n&1,unsigned(full.size()-n),std::uint16_t(n%2)};
    const auto draws=nativeMock::draws;result=Scene::draw(*r,full);assert(!result&&result.error==Error::budget&&nativeMock::draws==draws);
    result=Scene::draw(*r,std::span(full).first(Scene::capacity));assert(result&&result.submitted==Scene::capacity);
    result=Scene::draw(*r,std::span(full).first(1));assert(!result&&result.error==Error::budget&&result.submitted==0);
    assert(nativeMock::allocationCalls==allocations);assert(r->end());nativeMock::complete();
    assert(!Scene::draw(*r,items));assert(a->unload()&&b->unload());assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native part selection and 256 cross-model scene-order oracles, direct slot-independent instances, full preflight, stable ties, exact partial errors, 1024 capacity and zero GPU allocation");
}
void nativePoseShader(const char* path){
    auto bytes=readFile(path);PosePack pack;assert(PosePack::open(std::as_bytes(std::span(bytes)),pack)==PackError::none);
    std::vector<Affine> world(pack.nodeCount());std::vector<PoseMatrix> matrices(pack.matrixCount());PoseView pose;
    assert(pack.evaluate(PosePack::identity(),{},world,matrices,pose));
    auto u=uniforms();std::array<std::uint32_t,3> bindings{3,1,2};assert(pose.palette(bindings,u.palette));u.lit=true;
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();
    v[0].boneRows={6,0,0,0};v[0].weights={128,127,0,0};auto mesh=r->createMesh(v,indices);auto mat=r->createMaterial(Material::vertexColor());assert(mesh&&mat);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    const auto allocated=nativeMock::allocationCalls;assert(r->draw(mesh,mat,{},u));
    for(unsigned n=0;n<3;++n)for(unsigned row=0;row<3;++row){assert(nativeMock::uniforms[n*3+row]==matrices[bindings[n]-1].position[row]);assert(nativeMock::uniforms[24+n*3+row]==matrices[bindings[n]-1].normal[row]);}
    assert(std::memcmp(nativeMock::buffer.data,v.data(),sizeof(v))==0&&r->statistics().weightedDraws==1&&nativeMock::allocationCalls==allocated);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native pose graph -> native palette IDs -> weighted PICA shader uniform submission; original vertex bytes and zero per-draw GPU allocation (SDK substitutes)");
}


// Packed parameter records (packed_uniforms.hpp): every field the renderer
// reads comes back bit for bit, the reusable records go back to the default
// record, and the GPU sees the same submissions as from the full record.
namespace packedCase {
struct Random {
    std::uint64_t state;
    std::uint32_t next(){state=state*6364136223846793005ull+1442695040888963407ull;return std::uint32_t(state>>33);}
    unsigned below(unsigned n){return next()%n;}
    bool coin(){return next()&1;}
    float any(){ // Ordinary values and the bit patterns that must survive.
        switch(below(8)){case 0:return -0.f;case 1:return std::bit_cast<float>(0x7fc12345u);case 2:return 0x1p-100f;
                         case 3:return 1e30f;default:return float(int(next()%20001)-10000)/64.f;}
    }
    float in(float lo,float hi){return lo+(hi-lo)*float(next()%10001)/10000.f;}
};
bool same(const void* a,const void* b,std::size_t n){return std::memcmp(a,b,n)==0;}
#define SAME(field) same(&a.field,&b.field,sizeof(a.field))
// Every field the renderer, the checks and the models read.
bool sameRead(const DrawUniforms& a,const DrawUniforms& b){
    if(a.palette.count!=b.palette.count||a.palette.form!=b.palette.form)return false;
    const unsigned rows=3*packed::bonesOf(a.palette.count,a.palette.form),normals=3*packed::normalsOf(a.palette.count,a.palette.form);
    if(!same(a.palette.position.data(),b.palette.position.data(),rows*sizeof(Row))||!same(a.palette.normal.data(),b.palette.normal.data(),normals*sizeof(Row)))return false;
    if(!same(a.points.data(),b.points.data(),packed::pointsOf(a.pointCount)*sizeof(PointLight)))return false;
    if(!same(a.warps.data(),b.warps.data(),packed::warpsOf(a.warpCount)*sizeof(UnitWarp)))return false;
    return SAME(viewProjection)&&SAME(ambient)&&SAME(lights)&&a.lit==b.lit&&a.alphaLit==b.alphaLit&&SAME(alphaAmbient)&&a.sceneSnapshot==b.sceneSnapshot&&a.depthSnapshot==b.depthSnapshot&&a.waitingForCopy==b.waitingForCopy&&SAME(channelColor)&&SAME(channelMask)&&SAME(pointCount)&&
           SAME(motionWidth)&&SAME(motionPhase)&&SAME(linearFog)&&SAME(uvTransforms)&&SAME(projective)&&SAME(material)&&SAME(samplers)&&
           SAME(samplerMask)&&SAME(warpCount)&&SAME(warpRefusals);
}
// Every field, rows past the counts too.
bool sameAll(const DrawUniforms& a,const DrawUniforms& b){
    return SAME(palette.position)&&SAME(palette.form)&&SAME(palette.count)&&SAME(points)&&SAME(warps)&&sameRead(a,b);
}
#undef SAME
// The counted rows of a palette in its form, any bit patterns.
void wildRows(Random& g,Palette& p){
    for(unsigned n=0;n<3*packed::bonesOf(p.count,p.form);++n)for(float& x:p.position[n])x=g.any();
    for(unsigned n=0;n<3*packed::normalsOf(p.count,p.form);++n)for(float& x:p.normal[n])x=g.any();
}
// A producer under the contract (counted rows only), any bit patterns:
// pack/unpack must carry them, valid or not.
void wild(Random& g,DrawUniforms& u){
    // Outside 1..8 with normal rows, 1..16 without, is refused, but carried.
    u.palette.form=NormalForm(g.below(3));u.palette.count=g.below(u.palette.form==NormalForm::rows?11:19);
    wildRows(g,u.palette);
    if(g.coin())for(auto& row:u.viewProjection)for(auto& x:row)x=g.any();
    if(g.coin())u.ambient={g.any(),g.any(),g.any()};
    if(g.coin())for(auto& l:u.lights){l.toward={g.any(),g.any(),g.any()};l.color={g.any(),g.any(),g.any()};}
    u.lit=g.coin();
    if(g.coin()){u.alphaLit=g.coin();u.alphaAmbient=std::uint8_t(g.next());}
    u.sceneSnapshot=g.below(4)==0;u.depthSnapshot=g.below(2);u.waitingForCopy=g.below(2);
    if(g.coin())u.channelColor=g.next();
    if(g.coin())u.channelMask=g.below(6);
    u.pointCount=g.below(11); // 9 and 10 are refused, but carried.
    for(unsigned n=0;n<packed::pointsOf(u.pointCount);++n){u.points[n]={{g.any(),g.any(),g.any()},{g.any(),g.any(),g.any()},{g.any(),g.any(),g.any()}};u.points[n].alpha=g.any();}
    if(g.coin()){u.motionWidth=32u<<g.below(4);u.motionPhase=g.any();}
    if(g.coin()){auto& f=u.linearFog;f.supplied=g.coin();f.enabled=g.coin();f.start=g.any();f.end=g.any();f.color=g.next();f.radial=g.coin();
        f.curve=FogCurve(g.below(5));f.center=g.any();f.canvasWidth=g.any();f.viewportWidth=g.any();for(auto& k:f.radius)k=g.any();}
    for(unsigned n=0;n<3;++n)if(g.below(3)==0){auto& t=u.uvTransforms[n];t.source=g.below(6);for(auto& r:t.rows)for(auto& x:r)x=g.any();t.offset={g.any(),g.any()};}
    if(g.coin()){u.projective.enabled=g.coin();u.projective.source=PositionSource(g.below(3));for(auto& r:u.projective.rows)for(auto& x:r)x=g.any();}
    if(g.coin()){for(auto& c:u.material.colors)c=g.next();for(auto& x:u.material.registers)x=std::int16_t(g.next());u.material.suppliedMask=std::uint8_t(g.next());}
    for(unsigned n=0;n<3;++n)if(g.below(3)==0){auto& s=u.samplers[n];s.wrapS=Wrap(g.below(3));s.wrapT=Wrap(g.below(3));s.magnify=Filter(g.below(2));
        s.minify=Filter(g.below(2));s.mipmap=Filter(g.below(3));s.firstLevel=std::uint8_t(g.below(8));s.lastLevel=std::uint8_t(g.below(8));s.lodBias=std::int16_t(g.next());}
    u.samplerMask=std::uint8_t(g.below(9));
    u.warpCount=std::uint8_t(g.below(4));u.warpRefusals=std::uint16_t(g.next());
    for(unsigned n=0;n<packed::warpsOf(u.warpCount);++n){auto& w=u.warps[n];
        for(auto& b:w.texels)b=std::byte(g.next());w.bytes=g.next();w.imageWidth=std::uint16_t(g.next());w.imageHeight=std::uint16_t(g.next());
        w.format=std::uint8_t(g.next());w.mipCount=std::uint8_t(g.next());w.unit=std::uint8_t(g.below(3));w.source=std::uint8_t(g.below(4));w.projective=std::uint8_t(g.below(2));
        w.width=std::uint16_t(g.next());w.height=std::uint16_t(g.next());w.minLod=g.any();w.maxLod=g.any();w.lodBias=g.any();
        for(auto& r:w.effect.matrix)for(auto& x:r)x=g.any();w.effect.sourceScale={g.any(),g.any()};w.effect.bias=g.below(8);for(auto& r:w.rows)for(auto& x:r)x=g.any();}
}
// The state the renderer leaves in the SDK substitutes, per renderer.
struct Mock {
    std::array<std::array<float,4>,96> uniforms{};std::array<C3D_TexEnv,6> env{};std::array<C3D_Tex,3> textures{};std::array<bool,3> bound{};std::array<C3D_Tex*,3> pointers{};
    std::array<unsigned,2> bufferMasks{};u32 bufferColor{};std::array<u32,6> blendState{};GPU_TESTFUNC depthFn{};unsigned writeMask{};
    C3D_BufInfo buffer{};std::vector<float> warp;unsigned shader{},draws{};
    void save(){
        uniforms=nativeMock::uniforms;env=nativeMock::env;pointers=nativeMock::textures;for(unsigned n=0;n<3;++n){bound[n]=nativeMock::textures[n]!=nullptr;if(bound[n]){textures[n]=*nativeMock::textures[n];textures[n].data=nullptr;}}
        bufferMasks=nativeMock::bufferMasks;bufferColor=nativeMock::bufferColor;blendState=nativeMock::blendState;depthFn=nativeMock::depthFn;writeMask=nativeMock::writeMask;
        buffer=nativeMock::buffer;warp.clear();
        if(buffer.warp){const auto* f=static_cast<const float*>(buffer.warp);warp.assign(f,f+2*4*buffer.warpCount);}
        buffer.data=buffer.warp=buffer.motion=nullptr;shader=nativeMock::selectedShader;draws=nativeMock::draws;
    }
    void load()const{
        nativeMock::uniforms=uniforms;nativeMock::env=env;nativeMock::textures=pointers;nativeMock::bufferMasks=bufferMasks;nativeMock::bufferColor=bufferColor;
        nativeMock::blendState=blendState;nativeMock::depthFn=depthFn;nativeMock::writeMask=writeMask;nativeMock::buffer=buffer;
        nativeMock::c3d::contextReplaced();
    }
    bool operator==(const Mock& o)const{
        for(unsigned n=0;n<3;++n)if(bound[n]!=o.bound[n]||(bound[n]&&!same(&textures[n],&o.textures[n],sizeof(C3D_Tex))))return false;
        for(unsigned n=0;n<6;++n){const auto& a=env[n];const auto& b=o.env[n];
            if(a.srcRgb!=b.srcRgb||a.srcAlpha!=b.srcAlpha||a.rgbOp!=b.rgbOp||a.alphaOp!=b.alphaOp||a.color!=b.color||a.rgb!=b.rgb||a.alpha!=b.alpha||a.rgbScale!=b.rgbScale||a.alphaScale!=b.alphaScale)return false;}
        return same(uniforms.data(),o.uniforms.data(),sizeof uniforms)&&bufferMasks==o.bufferMasks&&bufferColor==o.bufferColor&&blendState==o.blendState&&
               depthFn==o.depthFn&&writeMask==o.writeMask&&buffer.stride==o.buffer.stride&&buffer.order==o.buffer.order&&buffer.warpStride==o.buffer.warpStride&&
               buffer.warpCount==o.buffer.warpCount&&buffer.warpOrder==o.buffer.warpOrder&&warp==o.warp&&shader==o.shader;
    }
};
}
void packedUniformRecords(){
    using namespace packedCase;
    static_assert(packed::maxBytes>=sizeof(DrawUniforms));
    // 1. Any bit pattern, any counts, one reusable record on each side.
    Random g{12345};
    packed::Workspace producer;DrawUniforms received;packed::Dirty dirty;
    std::memcpy(static_cast<void*>(&received),&packed::defaults(),sizeof received); // Padding included.
    std::vector<std::uint32_t> words(packed::maxBytes/4);std::size_t smallest=~std::size_t{},largest=0,total=0;
    constexpr unsigned rounds=20000;
    for(unsigned i=0;i<rounds;++i){
        auto& u=producer.fresh();
        assert(sameAll(u,packed::defaults())); // The reusable record is the default again.
        wild(g,u);
        auto* out=reinterpret_cast<std::byte*>(words.data());std::uint32_t sections=0;
        const std::size_t bytes=packed::pack(u,out,packed::maxBytes,&sections);producer.packed(sections);
        assert(bytes&&bytes%4==0&&bytes<=packed::maxBytes&&bytes==packed::bytesOf(u,sections));
        assert(!packed::pack(u,out,bytes-4)); // Too small: refused.
        smallest=std::min(smallest,bytes);largest=std::max(largest,bytes);total+=bytes;
        assert(!packed::unpack(out,bytes-4,received,dirty)&&dirty.everything); // Cut short: refused, whole reset next.
        assert(packed::unpack(out,bytes,received,dirty)==bytes&&sameRead(received,u));
        // The drawing side's record, back to the default in what it held.
        if(i%7==0){auto copy=received;auto d=dirty;packed::reset(copy,d);assert(sameAll(copy,packed::defaults()));}
    }
    {
        // A failed producer leaves unknown fields: the next record is whole default.
        auto& u=producer.fresh();wild(g,u);u.palette.count=0;u.palette.position[23][0]=5;producer.produced(false);
        assert(sameAll(producer.fresh(),packed::defaults()));
        // Malformed heads are refused.
        auto& v=producer.fresh();v.palette.count=2;auto* out=reinterpret_cast<std::byte*>(words.data());
        const std::size_t bytes=packed::pack(v,out,packed::maxBytes);packed::Head h;std::memcpy(&h,out,sizeof h);
        auto broken=h;broken.bytes+=4;std::memcpy(out,&broken,sizeof h);assert(!packed::unpack(out,bytes+4,received,dirty));
        broken=h;broken.sections|=1u<<20;std::memcpy(out,&broken,sizeof h);assert(!packed::unpack(out,bytes,received,dirty));
        broken=h;broken.paletteCount=3;std::memcpy(out,&broken,sizeof h);assert(!packed::unpack(out,bytes,received,dirty));
        // Two matrices with normals are as long as four without: only the
        // flags tell them apart. A form past the last is refused.
        broken=h;broken.flags|=16;std::memcpy(out,&broken,sizeof h);assert(!packed::unpack(out,bytes,received,dirty));
        broken.paletteCount=4;std::memcpy(out,&broken,sizeof h);assert(packed::unpack(out,bytes,received,dirty)==bytes&&received.palette.form==NormalForm::posed);
        broken.flags|=32;std::memcpy(out,&broken,sizeof h);assert(!packed::unpack(out,bytes,received,dirty));
    }
    {
        // A slot that repeats the one before it: its matrices over the packed
        // whole slot, into records left in any state.
        std::array<DrawUniforms,3> sinks;std::array<packed::Dirty,3> states{};
        for(auto& s:sinks)std::memcpy(static_cast<void*>(&s),&packed::defaults(),sizeof s);
        std::vector<std::uint32_t> alone(packed::maxMatrixBytes/4);auto* first=reinterpret_cast<std::byte*>(words.data());auto* out=reinterpret_cast<std::byte*>(alone.data());
        unsigned slots=0,cuts=0;
        for(unsigned i=0;i<rounds/4;++i){
            auto& u=producer.fresh();assert(sameAll(u,packed::defaults()));
            wild(g,u);std::uint32_t sections=0;
            assert(packed::pack(u,first,packed::maxBytes,&sections));producer.packed(sections);
            for(auto& s:sinks){
                u.palette.form=NormalForm(g.below(3));u.palette.count=1+g.below(u.palette.form==NormalForm::rows?8:16);
                wildRows(g,u.palette);
                const auto bytes=packed::packMatrices(u,out,packed::maxMatrixBytes);producer.posed();
                auto& state=states[std::size_t(&s-sinks.data())];
                assert(bytes&&bytes%4==0&&bytes<=packed::maxMatrixBytes&&!packed::packMatrices(u,out,packed::maxMatrixBytes-1));
                assert(packed::unpackMatrices(first,out,bytes,s,state)==bytes&&sameRead(s,u));++slots;
                if(i%16==0)for(std::size_t cut=0;cut<bytes;cut+=4){
                    auto copy=s;auto d=state;assert(!packed::unpackMatrices(first,out,cut,copy,d)&&d.everything);++cuts;
                }
                if(i%7==0){auto copy=s;auto d=state;packed::reset(copy,d);assert(sameAll(copy,packed::defaults()));}
            }
            // No matrices, more than their form can have, no such form.
            for(unsigned head:{0u,9u,1u<<8,17u|1u<<8,17u|2u<<8,1u|3u<<8,1u|1u<<10}){
                u.palette.count=head&255;u.palette.form=NormalForm(head>>8);
                if(head>>8<3)assert(!packed::packMatrices(u,out,packed::maxMatrixBytes));
                std::memcpy(out,&head,sizeof head);auto copy=sinks[0];auto d=states[0];
                assert(!packed::unpackMatrices(first,out,packed::maxMatrixBytes,copy,d)&&d.everything);
            }
        }
        std::printf("PASS repeated slots: %u random matrices over packed whole slots give the whole slots' records bit for bit, defaults restored, %u cut records refused\n",slots,cuts);
    }
    {
        // A record that shares all but its matrices and its material's
        // parameters with the one before (QueuedDraw::rest).
        DrawUniforms sink,whole;packed::Dirty state,fresh;
        std::memcpy(static_cast<void*>(&sink),&packed::defaults(),sizeof sink);std::memcpy(static_cast<void*>(&whole),&packed::defaults(),sizeof whole);
        auto* out=reinterpret_cast<std::byte*>(words.data());unsigned repeats=0,cuts=0,others=0;
        for(unsigned i=0;i<rounds/4;++i){
            auto& u=producer.fresh();wild(g,u);std::uint32_t sections=0;
            auto bytes=packed::pack(u,out,packed::maxBytes,&sections);producer.packed(sections);
            assert(bytes&&packed::unpack(out,bytes,sink,state)==bytes);
            // No warp either, as the producer's slots with a number have none.
            constexpr std::uint32_t moved=packed::uv0*7u|packed::projective,shared=packed::viewProjection|packed::fog|packed::material|moved;
            const bool may=!(sections&~shared)&&!packed::warpsOf(u.warpCount);
            for(unsigned k=0;k<3;++k){
                const auto form=u.palette.form;
                u.palette.count=1+g.below(form==NormalForm::rows?8:16);wildRows(g,u.palette);
                if(g.coin())u.material=packed::defaults().material;else{for(auto& c:u.material.colors)c=g.next();u.material.suppliedMask=7;}
                std::uint32_t now=0;bytes=packed::pack(u,out,packed::maxBytes,&now);producer.packed(now);assert(bytes);
                if(!may){
                    auto copy=sink;auto d=state;
                    if(now&~shared){assert(!packed::unpackSame(out,bytes,copy,d)&&sameAll(copy,sink));++others;}
                    continue;
                }
                // The same coordinates as the record before, never those of another.
                for(std::uint32_t bit=1;bit<=packed::uv0*4u;bit<<=1)if(bit&moved){
                    auto copy=sink;auto d=state;d.sections^=bit;auto kept=copy;
                    assert(!packed::unpackSame(out,bytes,copy,d)&&sameAll(copy,kept));
                }
                if(i%16==0)for(std::size_t cut=0;cut<bytes;cut+=4){auto copy=sink;auto d=state;assert(!packed::unpackSame(out,cut,copy,d)&&sameAll(copy,sink));++cuts;}
                assert(packed::unpackSame(out,bytes,sink,state)==bytes&&packed::unpack(out,bytes,whole,fresh)==bytes&&sameRead(sink,whole)&&sameRead(sink,u));++repeats;
                if(i%7==0){auto copy=sink;auto d=state;packed::reset(copy,d);assert(sameAll(copy,packed::defaults()));}
            }
        }
        assert(repeats>50&&others>50);
        std::printf("PASS records that share the rest: %u with other matrices and parameters as unpacked whole, %u with other sections and %u cut ones refused\n",repeats,others,cuts);
    }
    // A default record and a typical model slot (one bone, lit, fog, colors).
    DrawUniforms typical;for(unsigned i=0;i<4;++i)typical.viewProjection[i][i]=1.5f;typical.lit=true;typical.lights[0].toward={0,0,1};
    typical.lights[0].color={.5f,.5f,.5f};typical.linearFog.supplied=typical.linearFog.enabled=true;typical.linearFog.end=100;
    typical.material.colors[0]=0x11223344;typical.material.suppliedMask=1;
    std::array<std::byte,packed::maxBytes> one{};
    const auto plainBytes=packed::pack(packed::defaults(),one.data(),one.size()),typicalBytes=packed::pack(typical,one.data(),one.size());
    std::printf("PASS packed parameter records: %u wild records bit-exact through one reusable record per side (%zu-%zu bytes, mean %zu; full record %zu, "
                "default %zu, typical lit/fog slot %zu), defaults restored, cut and malformed records refused\n",
                rounds,smallest,largest,total/rounds,sizeof(DrawUniforms),plainBytes,typicalBytes);
    // 2. The GPU sees the same: the same draws from the full records and from
    // the packed ones, each through its own renderer and SDK state.
    auto ra=std::make_unique<Renderer>(),rb=std::make_unique<Renderer>();
    struct Side {Renderer* r;MeshHandle mesh,skinned;MaterialHandle plain,one,three,fog,parameter;TextureHandle tex;Mock mock;};
    auto v=vertices();for(unsigned i=0;i<4;++i){v[i].uv[1]={.25f*i,-.5f*i};v[i].uv[2]={1.5f-i,.75f*i};}
    auto skinnedV=v;for(unsigned i=0;i<4;++i){skinnedV[i].boneRows={std::uint8_t(3*(i*2%8)),std::uint8_t(3*((i*2+1)%8)),0,0};skinnedV[i].weights={128,127,0,0};}
    skinnedV[3].boneRows={21,0,0,0};skinnedV[3].weights={255,0,0,0};
    std::array<std::byte,256> pixels{};for(unsigned k=0;k<pixels.size();++k)pixels[k]=std::byte(k*7);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    std::array<Side,2> sides{};nativeMock::textures={}; // Earlier tests' renderers are gone.
    const auto furnish=[&](Side& s,Renderer& r,bool directCommands){
        Limits limits;limits.directCommands=directCommands;s.r=&r;assert(s.r->initialize(limits));
        s.mesh=s.r->createMesh(v,indices);s.skinned=s.r->createMesh(skinnedV,indices);
        s.plain=s.r->createMaterial(Material::vertexColor());s.one=s.r->createMaterial(Material::textured(0));
        auto all=Material::textured(0);all.textureMask=7;s.three=s.r->createMaterial(all);
        auto fogged=Material::textured(0);fogged.perDrawFog=true;s.fog=s.r->createMaterial(fogged);
        auto parameter=Material::textured(0);parameter.stages[0].rgb[2]=Source::constant;parameter.stages[0].rgbFunction=Combine::addMultiply;
        parameter.stages[0].constantBindings={1,6,11,4};s.parameter=s.r->createMaterial(parameter);
        s.tex=s.r->createTexture({8,8,TextureFormat::rgba8},pixels);
        assert(s.mesh&&s.skinned&&s.plain&&s.one&&s.three&&s.fog&&s.parameter&&s.tex);
    };
    // The two share one SDK state by turns, which direct commands do not allow.
    furnish(sides[0],*ra,false);furnish(sides[1],*rb,false);
    std::array<std::uint8_t,32> texels{};for(unsigned k=0;k<32;++k)texels[k]=std::uint8_t(k*29+3);
    warp::Image image;image.texels=texels;image.width=8;image.height=4;image.format=1;image.wrapS=image.wrapT=1;image.magFilter=1;
    UnitWarp w;w.setImage(image);{const float rows[2][3]{{.5f,0,.25f},{0,-.75f,0}};assert(warp::hardwareMatrix(rows,1,w.effect.matrix));}
    w.effect.bias=7;w.source=1;w.rows[0]={2,0,.125f,0};w.rows[1]={0,2,0,0};w.width=64;w.height=32;
    // A valid draw: what each case changes, the material it needs.
    enum Kind:unsigned{plainKind,oneKind,threeKind,fogKind,parameterKind};
    const auto valid=[&](Random& r,DrawUniforms& u,unsigned& kind,bool& skinned){
        kind=r.below(5);skinned=r.coin();
        // Vertices of one matrix may leave their normals to the program.
        u.palette.form=skinned?NormalForm::rows:NormalForm(r.below(3));
        u.palette.count=skinned?8:1+r.below(u.palette.form==NormalForm::rows?8:16);
        for(unsigned n=0;n<3*u.palette.count;++n)for(unsigned c=0;c<4;++c)u.palette.position[n][c]=r.in(c==3?-500.f:-4.f,c==3?500.f:4.f);
        for(unsigned n=0;n<3*packed::normalsOf(u.palette.count,u.palette.form);++n)for(unsigned c=0;c<3;++c)u.palette.normal[n][c]=r.in(-2,2);
        for(unsigned i=0;i<4;++i)for(unsigned c=0;c<4;++c)u.viewProjection[i][c]=(i==c?1.f:0.f)+r.in(-.25f,.25f);
        if(r.coin())u.ambient={r.in(0,1),r.in(0,1),r.in(0,1)};
        u.lit=r.coin();
        if(u.lit||r.coin())for(auto& l:u.lights)if(r.coin()){const float x=r.in(-1,1),y=r.in(-1,1),z=r.in(.5f,1),n=std::sqrt(x*x+y*y+z*z);l.toward={x/n,y/n,z/n};l.color={r.in(0,1),r.in(0,1),r.in(0,1)};}
        if(u.lit){u.pointCount=r.below(9);for(unsigned n=0;n<u.pointCount;++n)u.points[n]={{r.in(-50,50),r.in(-50,50),r.in(-50,50)},{r.in(0,1),r.in(0,1),r.in(0,1)},{r.in(.5f,2),r.in(0,1),r.in(0,1)}};
            for(unsigned n=0;n<u.pointCount;++n)if(r.below(3)==0){u.points[n].direction={0,r.in(-1,1),1};u.points[n].angle={r.in(-1,1),r.in(-1,1),r.in(0,1)};}
            // A lit alpha channel on some (GX ALPHA0 with the colour's lights).
            if(r.below(4)==0){u.alphaLit=true;u.alphaAmbient=std::uint8_t(r.next());for(unsigned n=0;n<u.pointCount;++n)u.points[n].alpha=r.in(0,1);}}
        if(r.coin()){u.channelMask=r.below(4);u.channelColor=r.next();}
        if(kind==fogKind){auto& f=u.linearFog;f.supplied=true;f.enabled=r.coin();f.start=r.in(0,50);f.end=f.start+r.in(1,100);f.color=r.next();f.curve=FogCurve(r.below(5));
            if(r.coin()){f.radial=true;f.center=r.in(0,320);f.canvasWidth=640;f.viewportWidth=r.in(320,640);for(auto& k:f.radius)k=r.in(1,8);}}
        const unsigned mask=kind==threeKind?7:kind==plainKind?0:1;
        // A coordinate from the normal: the posed one needs its rows.
        const bool own=u.palette.form!=NormalForm::rows||r.coin();
        if(mask&1&&r.below(3)==0){u.projective.enabled=true;u.projective.source=PositionSource(r.below(3));if(own&&u.projective.source==PositionSource::normal)u.projective.source=PositionSource::ownNormal;
            u.projective.rows={{{r.in(-1,1),0,0,1},{0,r.in(-1,1),0,2},{0,0,r.in(.25f,1),3}}};}
        for(unsigned n=0;n<3;++n)if(r.below(3)==0&&!(n==0&&u.projective.enabled)){auto& t=u.uvTransforms[n];
            t.source=r.below(5);if(own&&t.source==UvTransform::normalSource)t.source=UvTransform::ownNormalSource;for(auto& row:t.rows)for(auto& x:row)x=r.in(-2,2);t.offset={r.in(-1,1),r.in(-1,1)};}
        if(kind==parameterKind){for(auto& c:u.material.colors)c=r.next();for(auto& x:u.material.registers)x=std::int16_t(int(r.below(2048))-1024);u.material.suppliedMask=7;}
        else if(r.coin()){u.material.colors[0]=r.next();u.material.suppliedMask=std::uint8_t(r.next());}
        for(unsigned n=0;n<3;++n)if(mask&(1u<<n)&&r.coin()){u.samplerMask|=std::uint8_t(1u<<n);auto& s=u.samplers[n];
            s.wrapS=Wrap(r.below(3));s.wrapT=Wrap(r.below(3));s.magnify=Filter(r.below(2));s.minify=Filter(r.below(2));s.mipmap=Filter(r.below(3));
            s.lodBias=std::int16_t(int(r.below(8191))-4095);}
        if(mask&&r.below(3)==0){u.warpCount=std::uint8_t(1+r.below(mask==7?2:1));
            for(unsigned n=0;n<u.warpCount;++n){u.warps[n]=w;u.warps[n].unit=std::uint8_t(n?2:(mask==7?1+r.below(1):0));u.warps[n].source=std::uint8_t(r.below(3));}}
        if(r.coin())u.warpRefusals=std::uint16_t(r.next()&0x3f);
    };
    Random cases{777};packed::Workspace workspace;DrawUniforms unpacked;packed::Dirty unpackedDirty;
    // Byte for byte the default record, padding included: sameRead compares
    // whole sections (a constructed record's padding is indeterminate).
    std::memcpy(static_cast<void*>(&unpacked),&packed::defaults(),sizeof unpacked);
    std::vector<std::uint32_t> record(packed::maxBytes/4);unsigned drawn=0,refused=0;
    constexpr unsigned perFrame=40,count=2000;
    // A frame of cases: the full records on renderer A, then the packed ones
    // (unpacked in order into one reusable record) on renderer B; the SDK
    // substitutes hold one frame at a time.
    std::vector<DrawUniforms> full(perFrame),fromPacked(perFrame);std::vector<unsigned> kinds(perFrame);std::vector<bool> skins(perFrame);
    std::vector<Mock> after(perFrame);
    for(unsigned first=0;first<count;first+=perFrame){
        for(unsigned i=0;i<perFrame;++i){
            Random a=cases;std::memcpy(static_cast<void*>(&full[i]),&packed::defaults(),sizeof full[i]);unsigned kind;bool skinned;valid(a,full[i],kind,skinned);kinds[i]=kind;skins[i]=skinned;
            auto& u=workspace.fresh();unsigned kindB;bool skinnedB;valid(cases,u,kindB,skinnedB);assert(kind==kindB&&skinned==skinnedB);
            auto* out=reinterpret_cast<std::byte*>(record.data());std::uint32_t sections=0;
            const std::size_t bytes=packed::pack(u,out,packed::maxBytes,&sections);workspace.packed(sections);
            assert(bytes&&packed::unpack(out,bytes,unpacked,unpackedDirty)==bytes&&sameRead(unpacked,full[i]));
            fromPacked[i]=unpacked;
        }
        for(unsigned k=0;k<2;++k){
            auto& s=sides[k];s.mock.load();assert(s.r->begin(&target));
            for(unsigned i=0;i<perFrame;++i){
                const auto material=kinds[i]==plainKind?s.plain:kinds[i]==oneKind?s.one:kinds[i]==threeKind?s.three:kinds[i]==fogKind?s.fog:s.parameter;
                const bool okay=s.r->draw(skins[i]?s.skinned:s.mesh,material,{s.tex,s.tex,s.tex},k?fromPacked[i]:full[i]);
                Mock now;now.save();now.draws=okay; // Whether it drew, in place of the global count.
                if(!k)after[i]=now;
                else{assert(now==after[i]&&now.draws==after[i].draws);okay?++drawn:++refused;}
            }
            assert(s.r->end());s.mock.save();nativeMock::complete();
        }
    }
    assert(drawn>count/2);
    for(auto& s:sides)assert(s.r->releaseAfterContextDestroyed());
    assert(nativeMock::allocations.empty());
    // 3. Kept draws (Renderer::setKeptDraws): a few objects drawn over and over
    // in a loose order, as a game's picture draws them, while now and then a
    // light, a matrix, a parameter, a sampler, an image or a material changes,
    // or its slot is taken by another. test_native_engine.py runs this without
    // the reuse, with it and comparing, and wants the same registers each time.
    {
        // Its own renderer: only direct commands can send what was kept.
        auto rc=std::make_unique<Renderer>();Side s{};furnish(s,*rc,Limits{}.directCommands);
        nativeMock::c3d::keptBehind=true;
        struct Object {DrawUniforms u;unsigned kind;bool skinned;unsigned image,look;bool loose=false;};
        std::vector<Object> objects(24);Random g{31337};
        std::array<TextureHandle,4> images{s.tex};
        for(unsigned n=1;n<4;++n){for(auto& x:pixels)x^=std::byte(n*37);images[n]=s.r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(images[n]);}
        // Looks: the five materials above, and more that change their slot.
        std::array<Material,8> looks{};std::array<MaterialHandle,8> made{};
        const auto look=[&](unsigned n){
            auto m=n%4==0?Material::vertexColor():Material::textured(0);
            if(n%4==1)m.perDrawFog=true;
            if(n%4==2){m.stages[0].rgb[2]=Source::constant;m.stages[0].rgbFunction=Combine::addMultiply;m.stages[0].constantBindings={std::uint8_t(1+g.below(4)),6,11,4};}
            if(n%4==3){m.perDrawFog=true;m.fogBlack=g.coin();m.stages[0].rgb[2]=Source::constant;m.stages[0].rgbFunction=Combine::addMultiply;m.stages[0].constantBindings={1,6,11,4};}
            m.depthWrite=g.coin();m.blend=g.coin()?Blend::alpha:Blend::opaque;
            return m;
        };
        for(unsigned n=0;n<looks.size();++n){looks[n]=look(n);made[n]=s.r->createMaterial(looks[n]);assert(made[n]);}
        const auto renew=[&](Object& o){
            do{std::memcpy(static_cast<void*>(&o.u),&packed::defaults(),sizeof o.u);valid(g,o.u,o.kind,o.skinned);}while(o.kind==threeKind);
            o.look=g.below(3)?g.below(looks.size()):looks.size();
            if(o.look<looks.size()){o.kind=o.look%4==0?plainKind:fogKind;
                if(o.kind==plainKind){o.u.samplerMask=0;o.u.warpCount=0;o.u.projective.enabled=false;for(auto& t:o.u.uvTransforms)t={};}
                o.u.linearFog.supplied=o.look%4!=0;o.u.linearFog.enabled=o.u.linearFog.supplied&&g.coin();o.u.linearFog.start=10;o.u.linearFog.end=g.in(20,200);o.u.linearFog.color=g.next();
                for(auto& c:o.u.material.colors)c=g.next();o.u.material.suppliedMask=7;}
            if(g.below(4)){o.u.warpCount=0;o.u.warpRefusals=0;o.u.projective.enabled=false;} // Most have none.
            o.image=g.below(4);
            // One in four is a flat draw: its vertices come with it, its samplers are its own.
            o.loose=g.below(4)==0;
            if(o.loose&&g.below(4)){o.u.samplerMask=o.kind==plainKind?0:1;o.u.warpCount=0;o.u.warpRefusals=0;}
        };
        for(auto& o:objects)renew(o);
        const auto corners=vertices();
        // Neighbours of one room: the same lights and fog, their own matrices.
        const auto share=[&](Object& to,const Object& from){
            const auto palette=to.u.palette;const auto parameters=to.u.material;const bool skinned=to.skinned;
            to=from;to.skinned=skinned&&palette.form==from.u.palette.form&&from.u.palette.count==8;to.u.palette=from.u.palette;to.u.material=parameters;
            for(unsigned n=0;n<3*to.u.palette.count;++n)to.u.palette.position[n][3]+=float(n+1);
            if(to.kind==parameterKind||to.look<looks.size())to.u.material.suppliedMask=7;
        };
        for(unsigned n=0;n+1<objects.size();n+=3)share(objects[n+1],objects[n]);
        unsigned drew=0,left=0;
        // GameDraw::drawnRest: the record drawn last and the number under
        // which its bytes beside the matrices and parameters were checked.
        auto last=std::make_unique<DrawUniforms>();std::uint32_t checked=0;
        const auto sharesRest=[&](const DrawUniforms& u){
            auto x=std::make_unique<DrawUniforms>(),y=std::make_unique<DrawUniforms>();
            std::memcpy(static_cast<void*>(x.get()),&u,sizeof u);std::memcpy(static_cast<void*>(y.get()),last.get(),sizeof u);
            if(x->palette.form!=y->palette.form)return false;
            for(auto* r:{x.get(),y.get()}){std::memset(static_cast<void*>(&r->palette),0,sizeof r->palette);std::memset(static_cast<void*>(&r->material),0,sizeof r->material);}
            return !std::memcmp(x.get(),y.get(),sizeof u);
        };
        for(unsigned frame=0;frame<200;++frame){
            if(g.below(12)==0){ // Between pictures: a slot taken by another material, an image by another.
                const unsigned n=g.below(looks.size());assert(s.r->release(made[n]));nativeMock::complete();
                looks[n]=look(n);made[n]=s.r->createMaterial(looks[n]);
            }
            assert(s.r->begin(&target));
            for(unsigned i=0;i<perFrame;++i){
                // The one before, its neighbour, or any.
                static unsigned at=0;const unsigned move=g.below(6);
                if(move==1)at=(at+1)%objects.size();else if(move>1)at=g.below(objects.size());
                auto& o=objects[at];
                switch(g.below(24)){
                case 0:renew(o);break;
                case 1:share(o,objects[g.below(objects.size())]);break;
                case 2:o.u.palette.position[1][3]+=1;break;
                case 3:o.u.lights[g.below(2)].color[1]=g.in(0,1);break;
                case 4:if(o.u.pointCount)o.u.points[g.below(o.u.pointCount)].position[g.below(3)]+=1;break;
                case 5:o.u.linearFog.color=g.next();break;
                case 6:o.u.linearFog.end+=1;break;
                case 7:o.u.material.colors[g.below(o.u.material.colors.size())]=g.next();break;
                case 8:o.image=g.below(4);break;
                case 9:if(o.kind!=plainKind){o.u.samplerMask=1;o.u.samplers[0].magnify=o.u.samplers[0].magnify==Filter::linear?Filter::nearest:Filter::linear;}break;
                case 10:o.u.viewProjection[g.below(4)][g.below(4)]+=.01f;break;
                case 11:o.u.ambient[g.below(3)]=g.in(0,1);break;
                case 12:o.u.uvTransforms[0].offset[0]+=.125f;break;
                case 13:s.r->setPixelOverride(g.below(3));break;
                case 14:o.u.linearFog.enabled=o.u.linearFog.supplied&&!o.u.linearFog.enabled;break;
                default:break; // As the last time.
                }
                const auto material=o.look<looks.size()?made[o.look]:o.kind==plainKind?s.plain:o.kind==oneKind?s.one:o.kind==fogKind?s.fog:s.parameter;
                const auto mesh=o.skinned?s.skinned:s.mesh;const std::array<TextureHandle,3> bound{images[o.image],{},{}};
                s.r->forgetRest();
                if(checked&&sharesRest(o.u))s.r->testRest(o.u,checked);
                const unsigned why=s.r->refusalOf(o.u,o.skinned?7:0);
                assert(!why==!uniformsRefusal(o.u,o.skinned?7:0)); // Remembered or not, the same answer.
                // Now and then a draw outside a model (no prepared samplers), which leaves the state to Citro3D's path.
                const bool okay=!why&&(o.loose?s.r->drawTransient(corners,indices,material,bound,o.u):
                                       g.below(16)==0?s.r->draw(mesh,material,bound,o.u):s.r->testModelPart(0,mesh,material,bound,o.u));
                checked=okay?s.r->testRestOf(o.u):0;s.r->testRestDone();
                if(checked)std::memcpy(static_cast<void*>(last.get()),&o.u,sizeof o.u);
                okay?++drew:++left;
            }
            s.r->setPixelOverride(0);
            assert(s.r->end());nativeMock::complete();
        }
        nativeMock::c3d::keptBehind=false;
        assert(drew>4*left);assert(s.r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
        std::printf("PASS kept draws: %u loose repeats of 24 objects with lights, matrices, parameters, samplers, images and materials changing between them, %u refused\n",drew,left);
    }
    std::printf("PASS packed parameter records on the GPU: %u varied draws (1-8 matrices with normal rows, 1-16 without, lit/unlit, 0-8 point lights, fog curves and radial, projective, "
                "uv sources, sampler masks, 0-2 warps, parameters), %u drawn and %u refused alike; same uniforms, combiners, samplers, blend and warp streams as the full records\n",
                count,drawn,refused);
}
// Draws without normal rows (NormalForm): which program draws them, the rows
// the GPU holds then, and where each spot light's two rows went: never on a
// row the draw reads for something else, and never lost while a pair is free.
void posedPalettes(){
    using namespace packedCase;
#if defined(DUSK_GAME_DIAGNOSTICS)
    constexpr unsigned fastShader=17;
#else
    constexpr unsigned fastShader=5;
#endif
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto v=vertices();const auto rigid=r->createMesh(v,indices);
    for(auto& x:v){x.boneRows={0,3,0,0};x.weights={128,127,0,0};}
    const auto weighted=r->createMesh(v,indices);
    auto one=Material::textured(0);one.perDrawFog=true;
    const auto material=r->createMaterial(one),plain=r->createMaterial(Material::vertexColor());
    std::array<std::byte,256> pixels{};const auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    assert(rigid&&weighted&&material&&plain&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    Random g{90125};unsigned draws=0,large=0,spots=0,once=0,free=0,unlit=0;
    const auto& gpu=nativeMock::uniforms;
    for(unsigned frame=0;frame<60;++frame){
        assert(r->begin(&target));
        for(unsigned i=0;i<40;++i){
            DrawUniforms u;for(unsigned k=0;k<4;++k)u.viewProjection[k][k]=1;
            auto& p=u.palette;p.form=NormalForm(1+g.below(2));p.count=1+g.below(16);
            for(unsigned n=0;n<3*p.count;++n)for(float& x:p.position[n])x=g.in(-3,3);
            u.lit=g.below(4)!=0;
            if(u.lit){
                u.pointCount=g.below(7);
                for(unsigned n=0;n<u.pointCount;++n){auto& l=u.points[n];
                    l.position={g.in(-50,50),g.in(-50,50),g.in(-50,50)};l.color={g.in(.1f,1),g.in(.1f,1),g.in(.1f,1)};
                    // No k0 of the game's: such lights go one by one.
                    l.falloff={2,g.in(0,1),0};
                    if(g.below(4)){l.direction={g.in(-1,1),.25f*float(n),1};l.angle={g.in(-1,.5f),g.in(-1,1),float(n+1)};}}
            }
            // Texture units: none, a transform, a coordinate from the vertex's own normal, a projection.
            const unsigned unit=g.below(4);
            if(unit==1)u.uvTransforms[0].rows[0][2]=.5f;
            else if(unit==2){
                // From the posed normal it needs the game's matrices, in rows.
                u.uvTransforms[0].source=UvTransform::normalSource;u.uvTransforms[0].offset={.5f,.5f};assert(!validateUniforms(u,p.count-1));
                u.uvTransforms[0].source=UvTransform::ownNormalSource;
            }
            else if(unit==3){u.projective.enabled=true;u.projective.source=PositionSource::posed;u.projective.rows={{{1,0,0,1},{0,1,0,2},{0,0,1,3}}};}
            u.linearFog.supplied=true;if(g.coin()){u.linearFog.enabled=true;u.linearFog.end=100;}
            assert(validateUniforms(u,p.count-1)&&!validateUniforms(u,p.count));
            const auto before=gpu;
            assert(r->draw(rigid,material,{tex,{},{}},u));++draws;large+=p.count>8;
            for(unsigned n=0;n<3*p.count;++n)assert(gpu[n]==p.position[n]);
            const bool world=u.pointCount||u.linearFog.enabled||unit==3;
            if(unit==2)assert(gpu[63][3]==2.f);
            if(!u.lit){
                // Neither read nor sent: the program it always had.
                assert(nativeMock::selectedShader==(world?fastShader:unit==0?1u:3u));
                for(unsigned n=3*p.count;n<48;++n)assert(gpu[n]==before[n]);
                ++unlit;continue;
            }
            assert(nativeMock::selectedShader==fastShader);
            const unsigned bools=nativeMock::c3d::reader.registers[0x2b0]&0xffffu;
            if(nativeMock::c3d::directCommands)assert(!(bools&1u)&&bools>>13&1u&&(bools>>15&1u)==(p.form==NormalForm::mirrored));
            // Every row the program reads for something else.
            std::array<bool,96> used{};const auto take=[&](unsigned a,unsigned n){for(unsigned k=a;k<a+n;++k){assert(!used[k]);used[k]=true;}};
            take(0,3*p.count);take(48,5);take(53,4);take(63,1);take(67,4);take(81,1);take(94,2);
            if(u.pointCount>2)for(unsigned n=2;n<6;++n)take(82+3*(n-2),n<u.pointCount?3:1);
            const bool tail=unit!=0;
            if(tail){take(57,6);take(64,3);}
            unsigned wanted=0,served=0;
            for(unsigned n=0;n<u.pointCount;++n){
                const auto& l=u.points[n];const unsigned at=n<2?53+2*n:82+3*(n-2),colour=n<2?54+2*n:83+3*(n-2);const float w=gpu[at][3];
                for(unsigned c=0;c<3;++c)assert(gpu[at][c]==l.position[c]);
                if(!l.spot()){assert(w==1.f&&gpu[colour][0]==l.color[0]);continue;}
                ++wanted;
                if(w>1){
                    ++served;const unsigned row=unsigned(w);assert(float(row)==w&&row<95&&gpu[colour][0]==l.color[0]);take(row,2);
                    assert(gpu[row]==(Row{l.direction[0],l.direction[1],l.direction[2],0})&&gpu[row+1]==(Row{l.angle[0],l.angle[1],l.angle[2],0}));
                }else assert(w==1.f&&gpu[colour][0]==l.color[0]*foldedCone(p,l));
            }
            unsigned pairs=6;
            if(p.count>12)pairs=6-std::max(u.pointCount,2u)+(tail?0:4);
            assert(served==std::min(wanted,pairs));spots+=served;once+=wanted-served;free+=p.count>12&&served;
        }
        assert(r->end());nativeMock::complete();
    }
    assert(spots>1000&&once>20&&free>100&&unlit>200);
    assert(r->begin(&target)&&r->takeDirectStatistics().largeDraws==large&&r->end());nativeMock::complete();
    // Vertices of several matrices have no such program: refused when lit.
    DrawUniforms u;for(unsigned k=0;k<4;++k)u.viewProjection[k][k]=1;
    u.palette=Palette::identity();u.palette.count=9;u.palette.form=NormalForm::posed;
    assert(r->begin(&target)&&r->draw(weighted,plain,{},u));
    u.lit=true;assert(!r->draw(weighted,plain,{},u)&&r->error()==Error::invalidAsset);
    assert(r->draw(rigid,plain,{},u)&&nativeMock::selectedShader==fastShader);
    // Normal rows are for eight matrices at most, and sent only where read.
    u.palette.form=NormalForm::rows;assert(!r->draw(rigid,plain,{},u));
    u.palette.count=2;for(unsigned n=0;n<6;++n){u.palette.position[n]={1,2,3,float(n)};u.palette.normal[n]={4,5,6,0};}
    auto before=gpu;u.lit=false;assert(r->draw(rigid,plain,{},u));
    for(unsigned n=0;n<6;++n)assert(gpu[n]==u.palette.position[n]&&gpu[24+n]==before[24+n]);
    u.lit=true;assert(r->draw(rigid,plain,{},u));for(unsigned n=0;n<6;++n)assert(gpu[24+n]==u.palette.normal[n]);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS palettes without normal rows: %u draws of 1-16 matrices, %u spot lights from rows nothing else reads (%u draws past twelve matrices), %u once a draw when no pair is left, %u draws that need no normal\n",
                draws,spots,free,once,unlit);
}
// Every light of a draw reaches the vertex unit with its cone, four at a time
// or one by one, whatever rows its matrices and texture units take
// (light_rows.hpp). At each draw the rows are read back as the vertex program
// reads them: none serves two things. A mesh whose matrices leave no room goes
// out in ranges that keep all its triangles in their order.
struct LightReader {
    const DrawUniforms* u{};unsigned units{}; // Texture units whose coordinate is made.
    std::vector<std::uint16_t> indices{};
    unsigned draws{},quads{},pairs{},singles{},moved{},cones{},odd{};
    nativeMock::DrawRecord last{};bool fogPass{};
    static unsigned matrixOf(const nativeMock::DrawRecord& row,unsigned i){
        return static_cast<const std::uint8_t*>(row.vertices)[i*row.stride+(row.stride==zero_uv::stride?zero_uv::boneRows:offsetof(Vertex,boneRows))]/3u;
    }
    void draw(){
#if defined(DUSK_GAME_DIAGNOSTICS)
        constexpr unsigned fastShader=17;
#else
        constexpr unsigned fastShader=5;
#endif
        const auto row=nativeMock::drawTrace[0];const auto& gpu=nativeMock::uniforms;const auto& p=u->palette;
        assert(nativeMock::traceSize==1);nativeMock::traceSize=0;
        // This material's fog is a second, unlit pass over the same triangles.
        const auto& state=nativeMock::c3d::state;
        if(fogPass){fogPass=false;assert(gpu[52][3]==0&&!(state.bools>>14&1u)&&row.indices==last.indices&&row.count==last.count);return;}
        fogPass=u->linearFog.enabled;last=row;++draws;
        const auto* ix=static_cast<const std::uint16_t*>(row.indices);indices.insert(indices.end(),ix,ix+row.count);
        std::array<bool,96> used{};const auto take=[&](unsigned a,unsigned n){for(unsigned k=a;k<a+n;++k){assert(k<96&&!used[k]);used[k]=true;}};
        const bool rows=p.form==NormalForm::rows;std::uint32_t matrices=0;
        for(unsigned n=0;n<row.count;++n)matrices|=1u<<matrixOf(row,ix[n]);
        for(unsigned m=0;m<16;++m)if(matrices>>m&1u){
            take(3*m,3);for(unsigned k=3*m;k<3*m+3;++k)assert(gpu[k]==p.position[k]);
            if(rows){take(24+3*m,3);for(unsigned k=3*m;k<3*m+3;++k)assert(gpu[24+k]==p.normal[k]);}
        }
        // What the draw reads besides its lights: the camera, the ambient, the
        // switches, the made coordinates, the projection, the fog and its table.
        take(48,5);take(63,1);take(67,1);take(70,12);take(94,1);
        for(unsigned n=0;n<3;++n)if(units>>n&1u)take(57+2*n,2);
        if(u->projective.enabled)take(64,3);
        LightQuad q;
        if(!packLights(*u,q)){
            // The first six. posedPalettes looks where their cones are; one
            // without rows is in the colour. b12: none has any, the first two
            // go as a pair (k0 = 1, more than two only with a lit alpha) with
            // their k1 and k2 in row 69, one alone beside a black one. b5 and i0
            // for those from the third on.
            const unsigned count=std::min(u->pointCount,ordinaryLights);bool cone=false;
            for(unsigned n=0;n<count;++n)cone|=gpu[n<2?53+2*n:82+3*(n-2)][3]>1;
            const bool pair=count&&!cone&&(count<3||u->alphaLit)&&u->points[0].falloff[0]==1&&(count<2||u->points[1].falloff[0]==1);
            assert(count?row.shader==fastShader:true);
            assert(row.shader!=fastShader||(!(state.bools>>14&1u)&&(state.bools>>12&1u)==unsigned(pair)&&(state.bools>>6&1u)==unsigned(u->alphaLit)&&(state.bools>>5&1u)==unsigned(count>2)&&(count<3||state.loop==((count-3)|3u<<16))));
            for(unsigned n=0;n<count;++n){
                const unsigned at=n<2?53+2*n:82+3*(n-2);const auto& l=u->points[n];
                const float scale=l.spot()&&gpu[at][3]<=1?foldedCone(p,l):1.f;
                const Row fall=pair&&n<2?Row{1,gpu[69][n],gpu[69][2+n],0}:gpu[n<2?68+n:at+2];
                for(unsigned c=0;c<3;++c)assert(gpu[at][c]==l.position[c]&&fall[c]==l.falloff[c]&&gpu[at+1][c]==l.color[c]*scale);
                // w = .5 leaves the falloff out one by one, never in a pair.
                assert(pair?gpu[at][3]==1:gpu[at][3]>.5f||(gpu[at][3]==.5f&&l.falloff==std::array<float,3>{1,0,0}));
                assert(gpu[at+1][3]==(u->alphaLit?l.alpha*scale:0.f));
            }
            if(pair&&count==1)assert(gpu[55][3]==1&&gpu[56]==Row{});
            pairs+=pair;return;
        }
        // b14 without the alpha's bit, b5 and i0 for the lights left over, and
        // b12 with a curved cone or a fifth one: three rows each for those.
        unsigned spots=0;bool any=false;for(unsigned n=0;n<u->pointCount;++n)if(u->points[n].spot()){++spots;any|=u->points[n].angle[2]!=0;}
        any|=spots>quadLights;
        const unsigned over=u->pointCount>4?u->pointCount-4:0,each=any?3:2,first=state.loop>>8&255u,step=state.loop>>16&255u;
        assert(row.shader==fastShader&&(state.bools&(1u<<14|1u<<6|1u<<1))==(1u<<14|1u<<1)&&(state.bools>>12&1u)==unsigned(any)&&(state.bools>>5&1u)==unsigned(over!=0));
        assert((state.bools&1u)==unsigned(rows)&&(state.bools>>13&1u)==unsigned(!rows)&&(state.bools>>15&1u)==unsigned(p.form==NormalForm::mirrored));
        take(quadRow,quadRows);if(any)take(68,2);
        if(over){assert((state.loop&255u)==over-1);for(unsigned n=0;n<over;++n)take(first+n*step,each);}
        ++quads;odd+=any;singles+=over;moved+=over&&(first!=53||step!=each);
        // Each light is there once: position, colour, k1, k2, a0 and its cone's
        // direction times a1, or beside `curve` as it is.
        std::array<bool,maxLights> seen{};
        const auto light=[&](std::array<float,3> at,std::array<float,3> colour,float k1,float k2,float a0,std::array<float,3> aim,const std::array<float,2>* curve){
            for(unsigned n=0;n<u->pointCount;++n){
                const auto& l=u->points[n];std::array<float,3> along{};if(l.spot())for(unsigned c=0;c<3;++c)along[c]=l.direction[c]*(curve?1.f:l.angle[1]);
                const bool shape=curve?*curve==std::array<float,2>{l.angle[1],l.angle[2]}:l.angle[2]==0;
                if(!seen[n]&&at==l.position&&colour==l.color&&l.falloff==std::array<float,3>{1,k1,k2}&&a0==l.angle[0]&&aim==along&&shape){seen[n]=true;cones+=l.spot();return;}
            }
            assert(!"a light the draw does not have");
        };
        for(unsigned lane=0;lane<std::min(u->pointCount,quadLights);++lane){
            const auto three=[&](unsigned at){return std::array<float,3>{gpu[at][lane],gpu[at+1][lane],gpu[at+2][lane]};};
            const std::array<float,2> curve{gpu[68][lane],gpu[69][lane]};
            light(three(82),three(91),gpu[89][lane],gpu[90][lane],gpu[88][lane],three(85),any?&curve:nullptr);
        }
        for(unsigned n=0;n<over;++n){
            const auto& a=gpu[first+n*step];const auto& b=gpu[first+n*step+1];const Row c=any?gpu[first+n*step+2]:Row{0,0,0,1};
            light({a[0],a[1],a[2]},{b[0],b[1],b[2]},a[3],b[3],c[3],{c[0],c[1],c[2]},nullptr);
        }
    }
};
LightReader* lightReader{};
void everyLight(){
    using namespace packedCase;
    Limits limits;limits.drawsPerFrame=2048;limits.commandBytes=32768+limits.drawsPerFrame*4096;
    auto r=std::make_unique<Renderer>();assert(r->initialize(limits));Random g{1969};
    // A mesh for each count of matrices, plain and compact: triangles that wander over them.
    std::array<std::array<MeshHandle,2>,17> meshes{};std::array<std::vector<std::uint16_t>,17> lists{};
    for(unsigned count=1;count<=16;++count){
        std::vector<Vertex> v;auto& ix=lists[count];
        for(unsigned n=0;n<4*count+g.below(20);++n){
            const unsigned near=n<count?n:g.below(count);
            for(unsigned k=0;k<3;++k){
                Vertex x{};x.position={float(n),float(k),0};x.normal={0,0,1};x.boneRows[0]=std::uint8_t(3*(k?std::min(near+g.below(3),count-1):near));
                ix.push_back(std::uint16_t(v.size()));v.push_back(x);
            }
        }
        for(unsigned k=0;k<2;++k){
#if defined(DUSK_TEST_ZERO_UV)
            zero_uv::trial.enabled=k;
#endif
            meshes[count][k]=r->createMesh(v,ix);assert(meshes[count][k]);
        }
    }
#if defined(DUSK_TEST_ZERO_UV)
    zero_uv::trial.enabled=false;
#endif
    auto three=Material::textured(0);three.textureMask=7;three.perDrawFog=true;
    std::array<std::byte,256> pixels{};const auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    const auto material=r->createMaterial(three);assert(material&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    LightReader total;unsigned cases=0,cut=0,most=0;
    nativeMock::traceDraws=true;nativeMock::traceSize=0;nativeMock::seen=+[]{lightReader->draw();};
    for(unsigned frame=0;frame<600;++frame){
        assert(r->begin(&target));
        for(unsigned i=0;i<5;++i){
            DrawUniforms u=uniforms();auto& p=u.palette;p.form=NormalForm(g.below(3));
            p.count=g.below(4)==0?16:1+g.below(16);if(p.form==NormalForm::rows)p.count=1+(p.count-1)%8;
            for(unsigned n=0;n<3*p.count;++n)for(float& x:p.position[n])x=g.in(-3,3);
            if(p.form==NormalForm::rows)for(unsigned n=0;n<3*p.count;++n)p.normal[n]={g.in(-1,1),g.in(-1,1),g.in(-1,1),0};
            u.lit=true;u.pointCount=g.below(3)?6+g.below(3):g.below(7);u.alphaLit=g.below(10)==0;
            unsigned narrow=g.below(9);const unsigned straight=g.below(4)?40:3; // A fifth curved one sends them all one by one.
            for(unsigned n=0;n<u.pointCount;++n){auto& l=u.points[n];
                l.position={g.in(-50,50),g.in(-50,50),g.in(-50,50)};l.color={g.in(.1f,1),g.in(.1f,1),g.in(.1f,1)};l.alpha=u.alphaLit?g.in(.1f,1):0.f;
                if(g.below(4))l.falloff={g.below(30)?1.f:2.f,g.in(0,1),g.coin()?g.in(0,.1f):0.f};
                if(narrow&&g.coin()){--narrow;l.direction={g.in(-1,1),.25f*float(n),1};l.angle={g.in(-3,0),g.in(0,5),g.below(straight)?0.f:.5f};}}
            LightReader seen;seen.u=&u;
            for(unsigned n=0;n<3;++n)if(g.below(4)==0){
                u.uvTransforms[n].rows[0][2]=.5f;seen.units|=1u<<n;
                if(g.coin())u.uvTransforms[n].source=UvTransform::ownNormalSource;
            }
            if(!(seen.units&1u)&&g.below(4)==0){u.projective.enabled=true;u.projective.rows={{{1,0,0,1},{0,1,0,2},{0,0,1,3}}};}
            u.linearFog.supplied=true;if(g.coin()){u.linearFog.enabled=u.linearFog.radial=true;u.linearFog.end=100;u.linearFog.canvasWidth=u.linearFog.viewportWidth=640;u.linearFog.radius.fill(1);}
            assert(validateUniforms(u,p.count-1));
            lightReader=&seen;
            // Twice: the second time the cut is known.
            for(unsigned again=0;again<2;++again){
                seen.indices.clear();const unsigned before=seen.draws;
                assert(r->draw(meshes[p.count][i%2],material,{tex,tex,tex},u)&&seen.indices==lists[p.count]);
                assert(!seen.fogPass&&(!again||seen.draws==2*before));
            }
            ++cases;cut+=seen.draws>2;most=std::max(most,seen.draws/2);
            total.draws+=seen.draws;total.quads+=seen.quads;total.pairs+=seen.pairs;total.singles+=seen.singles;total.moved+=seen.moved;total.cones+=seen.cones;total.odd+=seen.odd;
        }
        assert(r->end());nativeMock::complete();
    }
    nativeMock::seen=nullptr;nativeMock::traceDraws=false;
    assert(total.quads>3000&&total.pairs>300&&total.draws-total.quads-total.pairs>1000&&total.singles>5000&&total.moved>300&&total.cones>3000&&total.odd>500&&cut>50);
    // Blended vertices have no program that takes four at once: one by one,
    // the seventh light left out and said so. No record has nine.
    auto v=vertices();v[1].boneRows={0,3,0,0};v[1].weights={128,127,0,0};const auto blended=r->createMesh(v,indices);
    auto u=uniforms();u.linearFog.supplied=true;u.palette.count=2;u.lit=true;u.pointCount=7;
    for(unsigned n=0;n<8;++n)u.points[n]={{1,2,float(n)},{1,1,1},{1,.5f,0},{0,0,1},{-1,2,0}};
    const auto dropped=r->statistics().lightsDropped;const auto& gpu=nativeMock::uniforms;
    assert(r->begin(&target)&&r->draw(blended,material,{tex,tex,tex},u)&&r->statistics().lightsDropped==dropped+1);
    for(unsigned n=0;n<6;++n)assert(gpu[n<2?53+2*n:82+3*(n-2)]==(Row{1,2,float(n),float(12+2*n)})&&gpu[12+2*n]==(Row{0,0,1,0})&&gpu[13+2*n]==(Row{-1,2,0,0}));
    // Radial fog in turns: the ten radii for this program, for the fast one the
    // closed form of the same ten (.8 of .0298 at the edge and .0059 halfway).
    auto& fog=u.linearFog;fog.enabled=fog.radial=true;fog.end=100;fog.canvasWidth=640;fog.viewportWidth=320;fog.center=160;
    for(unsigned n=0;n<10;++n)fog.radius[n]=float(250+10*std::max(n,1u))/64;
    const auto table=[&]{
        bool same=gpu[70]==(Row{-2,1,9,1});
        for(unsigned n=0;n<10;++n)same&=gpu[71+n][0]==fog.radius[n]&&gpu[71+n][0]+gpu[71+n][1]==fog.radius[std::min(9u,n+1)];
        return same;
    };
    const auto closed=[&]{return std::abs(gpu[70][3]-.02857f)<1e-5f&&gpu[70][0]<0&&gpu[70][0]==-2*gpu[70][1]&&std::abs(gpu[70][1]*gpu[70][1]-gpu[70][3])<1e-6f&&gpu[70][2]==0;};
    for(unsigned n=0;n<4;++n)assert(r->draw(n&1?blended:meshes[1][0],material,{tex,tex,tex},u)&&(n&1?table():closed()));
    // A curve reads its span and origin from row 71 there too, and a plain fog
    // takes row 70 back.
    for(const bool radial:{false,true}){
        fog.radial=radial;fog.curve=FogCurve::squared;
        assert(r->draw(blended,material,{tex,tex,tex},u));nativeMock::uniforms[70]=nativeMock::uniforms[71]={9,9,9,9};
        assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&(radial?closed():gpu[70]==Row{})&&gpu[71]==(Row{0,0,.875f,.0625f}));
    }
    fog.curve=FogCurve::linear;
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A/B "fogtable": the same draw by the control program, with the table. The
    // control of A/B "eachlight" has the closed form.
    profile::closedFogDraws=profile::closedFogIndices=0;
    assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==17&&closed()&&profile::closedFogDraws==1&&profile::closedFogIndices==lists[1].size());
    const auto bools=nativeMock::c3d::state.bools;profile::fogTable.store(true);
    assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==19&&table()&&nativeMock::c3d::state.bools==bools&&profile::closedFogDraws==1);
    profile::fogTable.store(false);profile::eachLight.store(true);
    assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==20&&closed());
    profile::eachLight.store(false);
#endif
    fog.enabled=fog.radial=false;
    u.pointCount=9;const auto draws=nativeMock::draws;assert(!r->draw(meshes[1][0],material,{tex,tex,tex},u)&&r->error()==Error::invalidAsset&&nativeMock::draws==draws);
#if defined(DUSK_GAME_DIAGNOSTICS)
    // A/B "eachlight": two lights as a pair and by the control program, each
    // with its falloff in a row; one light beside a black one, and that one's
    // falloff left out there (w = .5).
    for(unsigned n=0;n<8;++n)u.points[n]={{1,2,float(n)},{1,1,1},{1,.5f,.25f*float(n)}};
    for(const unsigned count:{2u,1u}){
        u.pointCount=count;if(count==1)u.points[0].falloff={1,0,0};
        const float k=count==1?0.f:.5f;profile::pairDraws=profile::pairIndices=0;
        // The control of the fog takes them as a pair too.
        for(const bool control:{true,false}){
            profile::fogTable.store(control);
            assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==(control?19:17)&&profile::pairDraws==(control?1:2)&&profile::pairIndices==profile::pairDraws*lists[1].size());
            assert(gpu[53][3]==1&&gpu[55][3]==1&&gpu[69]==(Row{k,k,0,count==1?0.f:.25f})&&nativeMock::c3d::state.bools>>12&1u);
        }
        profile::eachLight.store(true);
        assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==20&&profile::pairDraws==2&&(nativeMock::c3d::state.bools>>12&1u)==unsigned(count==2));
        assert(count==2?gpu[53][3]==1&&gpu[55][3]==1&&gpu[68]==(Row{1,.5f,0,0})&&gpu[69]==(Row{1,.5f,.25f,0}):gpu[53][3]==.5f&&gpu[55][3]==0);
        profile::eachLight.store(false);
    }
    for(unsigned n=0;n<8;++n)u.points[n]={{1,2,float(n)},{1,1,1},{1,.5f,0},{0,0,1},{-1,2,0}};
    // A/B "singlelights": the same mesh both ways, with a curved cone, with a
    // straight one on the third light alone and without. B is the program with
    // every light on its own.
    u.pointCount=3;u.points[1].angle={1,0,0};
    for(const unsigned way:{0u,1u,2u}){
        const bool curved=way==0,plain=way==2;
        u.points[2].angle=curved?std::array<float,3>{0,-1,2}:u.points[0].angle;
        if(!curved)u.points[0].angle={1,0,0};
        profile::quadDraws=profile::quadIndices=0;
        assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::c3d::state.bools>>14&1u&&(nativeMock::c3d::state.bools>>12&1u)==unsigned(curved)&&profile::quadDraws==1&&profile::quadIndices==lists[1].size());
        profile::lightQuad.store(false);
        assert(r->draw(meshes[1][0],material,{tex,tex,tex},u)&&nativeMock::selectedShader==20&&!(nativeMock::c3d::state.bools>>14&1u)&&(nativeMock::c3d::state.bools>>12&1u)==unsigned(plain)&&profile::quadDraws==1&&gpu[53][3]==(curved?12.f:1.f)&&gpu[55][3]==1.f&&gpu[82][3]==(plain?1.f:16.f));
        profile::lightQuad.store(true);
    }
#endif
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS every light: %u meshes of 1-16 matrices under 0-8 lights, twice each in %u draws (%u cut in up to %u ranges); %u draws with four at once (%u with curved cones or more than four), %u cones and %u lights beyond the four (%u draws have those outside their usual rows); %u draws with the first two as a pair, no row read for two things\n",
                cases,total.draws,cut,most,total.quads,total.odd,total.cones,total.singles,total.moved,total.pairs);
}
void nativeCameraFrame(C3D_RenderTarget&);
void nativePatternNumbers();
void nativePatternRoom(C3D_RenderTarget&,const char*);
void repeatedSlots(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void instanceBatches(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void unseenShapes(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void modelValues(C3D_RenderTarget&);
void shapeDissolves(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void actorPixels(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void firstLooks(Renderer&,C3D_RenderTarget&);
void firstImages(Renderer&,C3D_RenderTarget&);
void lineRecords(Renderer&,C3D_RenderTarget&);
void flatParts(Renderer&,C3D_RenderTarget&);
void frameCopies(Renderer&,C3D_RenderTarget&,const MeshPack&,const MaterialPack&,const TexturePack&);
void copyImages(Renderer&,C3D_RenderTarget&);
void imagesWithoutRoom(Renderer&,C3D_RenderTarget&);
void nativeGamePackets(const char* meshPath,const char* imagePath,const char* materialPath,const char* assets){
    auto meshBytes=readFile(meshPath),imageBytes=readFile(imagePath),materialBytes=readFile(materialPath);MeshPack geometry;TexturePack pixels;MaterialPack fragments;
    assert(MeshPack::open(std::as_bytes(std::span(meshBytes)),geometry)==PackError::none&&TexturePack::open(std::as_bytes(std::span(imageBytes)),pixels)==PackError::none&&MaterialPack::open(std::as_bytes(std::span(materialBytes)),fragments)==PackError::none);
    C3D_RenderTarget surface{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    assert(!game::beginFrame()&&!game::initialize(nullptr));assert(game::initialize(&surface,1024u<<10));auto& r=game::renderer();auto model=std::make_unique<Model>();
    std::array<PartBinding,3> parts{};parts[0].mesh=3;parts[0].material=23;parts[0].samplerMask=1;parts[1]=parts[0];parts[1].mesh=17;parts[1].uniformSlot=1;parts[2].mesh=3;parts[2].material=29;
    assert(model->load(r,geometry,fragments,pixels,parts));
    struct Parameters{std::array<DrawUniforms,2> values;unsigned calls{};int failSlot=-1;bool reenter{};};
    Parameters a{{uniforms(),uniforms()}},b=a;for(auto* p:{&a,&b})for(auto& u:p->values){u.palette.count=3;u.material.suppliedMask=1;}
    a.values[0].material.colors[0]=0x11223344;a.values[1].material.colors[0]=0x55667788;b.values[0].material.colors[0]=0xffaabbcc;
    const GameUniformProducer produce=+[](const void* instance,unsigned slot,DrawUniforms& u,void* context)noexcept{
        auto& p=*static_cast<Parameters*>(context);++p.calls;
        if(p.reenter){auto nested=game::bindings().draw(instance,5);assert(!nested&&nested.error==Error::protocol);}
        if(slot>=p.values.size()||int(slot)==p.failSlot)return false;u=p.values[slot];return true;
    };
    int instanceA{},instanceB{},missing{};std::array<unsigned,3> shapeMap{5,5,8};auto& bridge=game::bindings();
    assert(bridge.bind(&instanceA,*model,shapeMap,produce,&a)&&bridge.bind(&instanceB,*model,shapeMap,produce,&b));
    assert(!bridge.bind(&instanceA,*model,shapeMap,produce,&a));auto wrongMap=shapeMap;wrongMap[2]=4096;assert(!bridge.bind(&missing,*model,wrongMap,produce,&a));shapeMap={99,99,99}; // Mapping is owned.
    namespace f=nativePacketFixture;f::surface=&surface;f::J3DShape shape5{5},shape8{8};f::J3DModel modelA{&instanceA},modelB{&instanceB},modelMissing{&missing};
    f::J3DShapePacket hidden{&modelMissing,&shape8,nullptr,true},second{&modelB,&shape8,&hidden,false},first{&modelA,&shape5,&second,false};f::J3DMatPacket packet{&first};
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());const auto allocations=nativeMock::allocationCalls;
    nativeCameraFrame(surface);nativePatternNumbers();
    static_assert(!videoFits(0,6u<<20)&&!videoFits(24,6u<<20)&&!videoFits(16,0)&&!videoFits(~std::size_t(15),6u<<20));
    static_assert(!videoFits(65536,videoReserve+65535)&&videoFits(65536,videoReserve+65536));
    static_assert(unitReadsVideo(0,GPU_ETC1)&&!unitReadsVideo(1,GPU_ETC1)&&unitReadsVideo(2,GPU_ETC1)&&unitReadsVideo(1,GPU_ETC1A4));
    const auto countersBefore=game::frameCounters();
    nativeMock::traceDraws=true;nativeMock::traceSize=0;packet.draw();
    const auto countersAfter=game::frameCounters();
    assert(countersAfter.draws==countersBefore.draws+3);
    assert(countersAfter.triangles==countersBefore.triangles+5);
    assert(countersAfter.meshBytes==r.statistics().meshBytes);
    assert(countersAfter.textureBytes==r.statistics().textureBytes);
    assert(nativeMock::traceSize==3&&nativeMock::drawTrace[0].count==6&&nativeMock::drawTrace[1].count==3&&nativeMock::drawTrace[2].count==6);
    assert(nativeMock::drawTrace[0].constant==0x11223344&&nativeMock::drawTrace[1].constant==0x55667788&&a.calls==2&&b.calls==1&&f::invalidations==1&&f::j3dSys.model==&modelB);
    nativeMock::traceDraws=false;
    {
        const auto before=nativeMock::draws;
        f::J3DNativePass pass;
        pass.material(packet);
        pass.material(packet);
        assert(nativeMock::draws==before+6&&f::invalidations==1);
        pass.finish();pass.finish();
        assert(f::invalidations==2);
        pass.shape(hidden);
        pass.shape(second);
        assert(f::invalidations==2&&nativeMock::draws==before+7);
        const CameraRegion none{608,448,609,449,0,0,0,1}; // The portal's opening is out of view.
        assert(game::setShapeScissor(&none));pass.material(packet);
        assert(nativeMock::draws==before+7&&game::setShapeScissor(nullptr));
    }
    assert(f::invalidations==3);
    {
        // A shape its joint packet left to the colour draw takes the solid
        // state once; the material packets tell which shapes have colour.
        const auto before=nativeMock::draws;
        solidShapes.enter(&modelA);auto* body=solidShapes.find(&modelA,f::J3DModel::sNativePaintSerial);
        assert(body);body->solid=1u<<5;
        const auto mask=[&]{f::J3DNativePass pass;pass.material(packet);return nativeMock::writeMask;};
        game::setShapePixel(depthAlways);mask();
        assert(nativeMock::draws==before+3&&body->coloured==1u<<5&&!body->solid);
        const auto own=mask(); // The override went back to the material's own.
        assert(nativeMock::draws==before+6&&own!=GPU_WRITE_DEPTH&&body->coloured==1u<<5);
        solidShapes.clear();
    }
    assert(f::invalidations==5);f::invalidations=3;
    {
        // Queued (gxJobNativeDraw): the parameters are built when the shape
        // is issued and drawn when the queue runs, in issue order, with the
        // same submissions as the direct path; a refused push draws directly.
        static std::vector<std::vector<std::uint32_t>> queued;static bool accept=true;static C3D_RenderTarget* drawOn{};
        queued.clear();drawOn=&surface;
        const auto run=+[]{for(auto& w:queued)assert(!game::runQueued(w.data(),w.size()*4,drawOn));queued.clear();};
        game::setDrawQueue(+[](const void* record,std::size_t bytes){
            if(!accept||bytes%4)return false;
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);queued.push_back(std::move(words));return true;
        },run);
        f::queueOn=true;
        const auto callsA=a.calls,callsB=b.calls,draws=nativeMock::draws,invalid=f::invalidations;
        nativeMock::traceDraws=true;nativeMock::traceSize=0;packet.draw();
        assert(nativeMock::draws==draws&&queued.size()==2&&f::queuedEnds==1&&f::invalidations==invalid);
        assert(a.calls==callsA+2&&b.calls==callsB+1&&game::submittedParts()==1);
        a.values[0].material.colors[0]=0x01010101; // Issued records keep their own parameters.
        run();
        assert(nativeMock::traceSize==3&&nativeMock::drawTrace[0].count==6&&nativeMock::drawTrace[1].count==3&&nativeMock::drawTrace[2].count==6);
        assert(nativeMock::drawTrace[0].constant==0x11223344&&nativeMock::drawTrace[1].constant==0x55667788);
        a.values[0].material.colors[0]=0x11223344;
        accept=false;nativeMock::traceSize=0;packet.draw(); // Refused: each shape alone on this thread.
        assert(queued.empty()&&nativeMock::traceSize==3&&f::invalidations==invalid+2&&f::queuedEnds==1);
        nativeMock::traceDraws=false;
        {
            // A model the game deforms hands its vertices to its own shapes
            // only, issued or drawn directly. This bank names no vertex
            // sources, so each of its two parts is drawn at rest and counted
            // (deformedModels draws one that has a map).
            const std::array<float,3> position{};
            modelA.mDeformData=&position;modelA.arrays={position.data(),nullptr,1,0};
            for(const bool issued:{true,false}){
                accept=issued;(void)game::takeDeformStatistics();
                const auto before=nativeMock::draws;packet.draw();run();
                const auto faces=game::takeDeformStatistics();
                assert(nativeMock::draws==before+3&&faces.atRest==2&&!faces.draws&&!faces.vertices);
            }
            modelA.mDeformData=nullptr;accept=true;packet.draw();run();
            assert(!game::takeDeformStatistics().atRest);
        }
        {
            // A shape all of whose matrices are beyond the PICA's numbers is
            // refused when its turn comes: the queue's runner leaves it out
            // (as the direct path does) and draws the next. A record that is
            // not whole is still the end of the game.
            const auto kept=a.values;for(auto& value:a.values)for(auto& row:value.palette.position)row[3]=0x1p21f;
            packet.draw();a.values=kept;
            assert(queued.size()==2&&game::runQueued(queued[0].data(),queued[0].size()*4,drawOn));
            const auto draws=nativeMock::draws;const auto left=game::drawsLeftOut();
            for(auto& w:queued)assert(!game::runQueuedOrLeaveOut(w.data(),w.size()*4,drawOn));
            assert(nativeMock::draws==draws+1&&game::drawsLeftOut()==left+1);
            assert(game::runQueuedOrLeaveOut(queued[1].data(),sizeof(unsigned),drawOn)&&game::drawsLeftOut()==left+1);
            queued.clear();
        }
        f::queueOn=false;game::setDrawQueue(nullptr,nullptr);
        std::puts("PASS queued native shapes: parameters built at issue, drawn in order on the queue's run, refused pushes drawn directly");
    }
    const auto rejects=[&](auto fn){const auto before=nativeMock::draws;bool threw=false;try{fn();}catch(const std::runtime_error&){threw=true;}assert(threw&&nativeMock::draws==before);};
    f::J3DShapePacket absent{&modelMissing,&shape5,nullptr,false};rejects([&]{absent.draw();});
    // A producer's refusal is left out: nothing
    // drawn, no stop; the other refusals below stay fatal.
    a.failSlot=1;
    {
        const auto before=game::frameCounters();
        f::J3DModelData current{};
        current.source.sha256[0]=0x12;
        f::g_j3dNativeRefusalSource=~0ull;
        modelA.data=&current;
        first.drawFast();first.drawFast();
        assert(f::g_j3dNativeRefusalSource==0x1200000000000000ull);
        modelA.data=nullptr;
        const auto after=game::frameCounters();
        assert(after.draws==before.draws&&game::submittedParts()==0);
        assert(after.omitted==before.omitted+2); // even when the log suppresses repeats
    }
    a.failSlot=-1;
    a.reenter=true;rejects([&]{first.drawFast();});a.reenter=false;
    f::J3DDrawPacket rawPacket;f::J3DDisplayListObj rawList;rejects([&]{rawPacket.draw();});rejects([&]{rawList.callDL();});
    f::copySafe=false;rejects([&]{first.draw();});f::copySafe=true;
    hidden.next=&hidden;f::J3DMatPacket cycle{&hidden};rejects([&]{cycle.draw();});hidden.next=nullptr;
    assert(nativeMock::allocationCalls==allocations);assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);
    const auto resident=r.statistics().meshBytes;assert(resident&&model->unload()&&r.statistics().meshBytes==resident);assert(!C3D_FrameBegin(C3D_FRAME_NONBLOCK));
    nativeMock::complete();assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame()&&r.statistics().meshBytes==0);
    assert(model->load(r,geometry,fragments,pixels,parts));const auto staleCalls=a.calls;rejects([&]{first.draw();});assert(a.calls==staleCalls); // Same C++ address, newer resident generation.
    assert(bridge.forget(&instanceA));std::array<unsigned,3> restored{5,5,8};assert(bridge.bind(&instanceA,*model,restored,produce,&a));first.next=nullptr;first.drawFast();
    nativeMock::failBufferAt=nativeMock::bufferCalls+2;const auto before=nativeMock::draws;bool threw=false;try{first.draw();}catch(const std::runtime_error&){threw=true;}assert(threw&&nativeMock::draws==before+1&&game::submittedParts()==1);nativeMock::failBufferAt=0;
    game::forget(&instanceA);game::forget(&instanceB);game::forget(&missing);assert(bridge.empty()&&model->unload());assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    // A single model can straddle four 32-bit slot masks. Keep producer order,
    // reject the whole shape on the last missing input, then draw all parts.
    std::array<PartBinding,maxShapeParts> expanded;
    std::array<unsigned,maxShapeParts> shapes{};
    for(unsigned i=0;i<expanded.size();++i){expanded[i]=parts[0];expanded[i].uniformSlot=i;}
    struct Visit {unsigned next;bool rejectLast;} visit{0,true};
    auto supply=+[](const void*,unsigned slot,DrawUniforms& u,void* ptr) noexcept {
        auto& v=*static_cast<Visit*>(ptr);
        assert(slot==v.next++);u=uniforms();u.palette.count=3;u.material.suppliedMask=1;
        return !(v.rejectLast&&slot==maxShapeParts-1);
    };
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
    assert(model->load(r,geometry,fragments,pixels,expanded));
    assert(bridge.bind(&instanceA,*model,shapes,supply,&visit));
    const auto initial=nativeMock::draws;
    assert(!bridge.draw(&instanceA,0)&&visit.next==maxShapeParts&&nativeMock::draws==initial);
    visit={0,false};
    assert(bridge.draw(&instanceA,0).submitted==maxShapeParts&&visit.next==maxShapeParts);
    assert(nativeMock::draws-initial==maxShapeParts);
    {
        // Queued, the 128 slots take several bounded records, in part order.
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete(); // A fresh draw budget.
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
        static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
        const auto run=+[]{for(auto& w:records){const char* e=game::runQueued(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
        game::setDrawQueue(+[](const void* record,std::size_t bytes){
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
        },run);
        nativeCameraFrame(surface);assert(game::beginQueuedPass(&surface));
        visit={0,false};const auto before=nativeMock::draws;
        assert(game::queueShape(&instanceA,0)==game::Queued::queued&&records.size()>1&&nativeMock::draws==before);
        assert(game::submittedParts()==maxShapeParts&&visit.next==maxShapeParts);
        run();assert(nativeMock::draws-before==maxShapeParts);
        // A rejection in the last chunk must not be classified as a
        // zero-submission omission. It must not be retried as a direct draw.
        visit={0,true};
        assert(game::queueShape(&instanceA,0)==game::Queued::failed && !records.empty());
        assert(game::submittedParts()>0 && game::submittedParts()<maxShapeParts);
        assert(!game::refusedBeforeSubmit());
        records.clear(); // discard the failed fixture queue
        game::endQueuedPass();game::setDrawQueue(nullptr,nullptr);
    }
    assert(bridge.forget(&instanceA)&&model->unload()&&game::endFrame());
    C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::puts("PASS 128 native parts and uniform slots, all-or-nothing producer preflight; queued in several bounded records");
    {
        // Past the 8-bit part and slot indices: 300 parts in three shapes,
        // each part its own slot. Shape 2 draws parts 200-299 (slots
        // 200-299) direct and queued, the producer visiting its slots in order.
        constexpr unsigned big=300;
        std::vector<PartBinding> many(big);std::vector<unsigned> owners(big);
        for(unsigned i=0;i<big;++i){many[i]=parts[0];many[i].uniformSlot=i;owners[i]=i/100;}
        struct Range {unsigned next;} range{200};
        auto ordered=+[](const void*,unsigned slot,DrawUniforms& u,void* ptr) noexcept {
            auto& v=*static_cast<Range*>(ptr);
            assert(slot==v.next++);u=uniforms();u.palette.count=3;u.material.suppliedMask=1;return true;
        };
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
        assert(model->load(r,geometry,fragments,pixels,many));
        assert(bridge.bind(&instanceA,*model,owners,ordered,&range));
        const auto initial=nativeMock::draws;
        assert(bridge.draw(&instanceA,2).submitted==100&&range.next==300&&nativeMock::draws-initial==100);
        static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
        const auto run=+[]{for(auto& w:records){const char* e=game::runQueued(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
        game::setDrawQueue(+[](const void* record,std::size_t bytes){
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
        },run);
        nativeCameraFrame(surface);assert(game::beginQueuedPass(&surface));
        range={200};const auto before=nativeMock::draws;
        assert(game::queueShape(&instanceA,2)==game::Queued::queued&&records.size()>1&&nativeMock::draws==before);
        assert(game::submittedParts()==100&&range.next==300);
        run();assert(nativeMock::draws-before==100);
        game::endQueuedPass();game::setDrawQueue(nullptr,nullptr);
        assert(bridge.forget(&instanceA)&&model->unload()&&game::endFrame());
        C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        std::puts("PASS 300 native parts and slots: 16-bit part and slot indices, direct and queued");
    }
    {
        // Every build: a record of another pass keeps the
        // drawing side's target while nothing else drew in between
        // (enterQueued). Two rounds of three passes on one target, the second
        // after resumeQueued (something else drew): kept, the frame buffer is
        // bound once a round, and every draw sees the same registers and
        // uniform rows as with the target set at every pass change
        // (keep-target-off.txt, A/B loosetarget).
        std::array<unsigned,3> oneShape{0,0,0};
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
        assert(model->load(r,geometry,fragments,pixels,parts));
        assert(bridge.bind(&instanceA,*model,oneShape,produce,&a));
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
        const auto run=+[]{for(auto& w:records){const char* e=game::runQueued(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
        game::setDrawQueue(+[](const void* record,std::size_t bytes){
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
        },run);
        struct Rounds {std::vector<unsigned long long> hashes;unsigned long long binds{};unsigned kept{},draws{};};
        const auto rounds=[&](bool keep){
            game::setKeepTarget(keep);(void)game::takeKeptTargets();
            auto& reader=nativeMock::c3d::reader;
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
            nativeCameraFrame(surface);
            const auto hashes=reader.hashes.size();const auto binds=reader.writes[0x11c];const auto draws=nativeMock::draws;
            for(unsigned round=0;round<2;++round){
                game::resumeQueued();
                for(unsigned pass=0;pass<3;++pass){
                    assert(game::beginQueuedPass(&surface));
                    assert(game::queueShape(&instanceA,0)==game::Queued::queued&&game::submittedParts()==3);
                    game::endQueuedPass();
                }
                run();
            }
            Rounds out;
            out.hashes.assign(reader.hashes.begin()+std::ptrdiff_t(hashes),reader.hashes.end());
            out.binds=reader.writes[0x11c]-binds;out.kept=game::takeKeptTargets();out.draws=nativeMock::draws-draws;
            assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
            return out;
        };
        (void)rounds(false); // The same register file before both runs.
        const auto kept=rounds(true),set=rounds(false);
        assert(kept.draws==18&&set.draws==18&&kept.hashes.size()==18&&set.hashes.size()==18);
        assert(kept.hashes==set.hashes);
        assert(kept.kept==4&&set.kept==0);
        assert(kept.binds==2&&set.binds==6);
        game::setKeepTarget(true);
        game::setDrawQueue(nullptr,nullptr);
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
        assert(bridge.forget(&instanceA)&&model->unload()&&game::endFrame());
        C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        std::puts("PASS queued passes keep the target: one frame buffer bind a round, the same registers and rows at every draw as a bind at every pass change");
    }
    {
        // Every build: billboard records are drawn by the
        // vertex unit (billboard.v.pica) from four copies of each record;
        // boards-off.txt (A/B expandboards) expands their corners on the CPU
        // for the plain rigid program. The same quads, one draw either way.
        std::array<std::byte,256> image{};auto tex=r.createTexture({8,8,TextureFormat::rgba8},image);
        auto mat=r.createMaterial(Material::textured(0));assert(tex&&mat);
        game::FlatDraw d;d.material=mat;d.textures={tex,{},{}};d.samplerMask=1;d.scissor={0,0,240,400};
        for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
        BillboardFrame f;f.axisX={1,0,0};f.axisY={0,1,0};assert(billboards::prepare(f));
        std::array<Billboard,2> quads{};
        quads[0].centre={0,0,-5};quads[0].size=1;quads[1].centre={2,1,-6};quads[1].size=.5f;
        quads[0].color=quads[1].color={255,255,255,255};
        const auto once=[&](bool vertex){
            game::setVertexBoards(vertex);unsigned built,expanded;game::takeBoardCounts(built,expanded);
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
            nativeCameraFrame(surface);
            nativeMock::traceDraws=true;nativeMock::traceSize=0;const auto before=nativeMock::draws;
            assert(game::drawBillboards(d,f,quads));
            assert(nativeMock::draws==before+1&&nativeMock::traceSize==1&&nativeMock::drawTrace[0].count==12);
            const std::array<unsigned,2> drawn{unsigned(nativeMock::drawTrace[0].shader),unsigned(nativeMock::drawTrace[0].stride)};
            nativeMock::traceDraws=false;
            game::takeBoardCounts(built,expanded);
            assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
            return std::array<unsigned,4>{drawn[0],drawn[1],built,expanded};
        };
        const auto onGpu=once(true),onCpu=once(false);
        assert(onGpu[0]==native_billboard_shader[0]&&onGpu[1]==sizeof(Billboard)&&onGpu[2]==2&&onGpu[3]==0);
        assert(onCpu[0]==1&&onCpu[1]==sizeof(Vertex)&&onCpu[2]==0&&onCpu[3]==2);
        game::setVertexBoards(true);
        assert(r.release(tex)&&r.release(mat));
        std::puts("PASS billboard records: built by the vertex unit by default, expanded on the CPU under boards-off (the same two quads, one draw each)");
    }
    lineRecords(r,surface); // before the next: the log names only the first refusals
    {
        // A flat draw whose coordinates are places in the picture (screenUv):
        // the drawing side has unit 0 divided by the corner's W for each
        // pixel and adds nothing else; the next flat draw is a plain one.
        std::array<std::byte,256> image{};auto tex=r.createTexture({8,8,TextureFormat::rgba8},image);
        auto mat=r.createMaterial(Material::textured(0));assert(tex&&mat);
        static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
        const auto run=+[]{for(auto& w:records)assert(!game::runQueued(w.data(),w.size()*4,drawOn));records.clear();};
        const auto push=+[](const void* record,std::size_t bytes){
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
        };
        game::FlatDraw d;d.material=mat;d.textures={tex,{},{}};d.samplerMask=1;d.scissor={0,0,240,400};
        d.viewProjection={{{1,0,0,.5f},{0,2,0,0},{0,0,.5f,0},{.25f,0,-1,3}}};
        for(const bool queued:{false,true}){
            if(queued)game::setDrawQueue(push,run);
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
            // Two ground marks must travel in one flat record. The following
            // ordinary draw returns to one identity matrix and no owners.
            std::array<Vertex,8> marks{};
            std::array<std::uint16_t,12> markIx{};
            for(unsigned i=0;i<8;++i)marks[i]=vertices()[i%4];
            for(unsigned i=0;i<12;++i)markIx[i]=indices[i%6]+4*(i/6);
            const std::uint32_t ids[]={10,11};
            const auto startMarks=nativeMock::draws;
            assert(game::drawGroundMarks(d,marks,markIx,ids));
            if(queued){
                assert(records.size()==1);
                assert(game::runQueued(records[0].data(),records[0].size()*4-4,drawOn)!=nullptr);
                run();
            }
            assert(nativeMock::draws==startMarks+1);
            for(unsigned i=0;i<6;++i)assert(nativeMock::uniforms[i]==Palette::identity().position[i]);
            assert(!game::drawGroundMarks(d,vertices(),indices,ids));
            for(const bool screen:{false,true,false}){
                d.screenUv=screen;const auto before=nativeMock::draws;
                assert(game::drawFlat(d,vertices(),indices));
                assert(records.size()==queued&&nativeMock::draws==before+!queued);
                if(queued)run();
                assert(nativeMock::draws==before+1&&nativeMock::selectedShader==(screen?5:1));
                assert(((nativeMock::textures[0]->param>>28)&7)==(screen?GPU_TEX_PROJECTION:GPU_TEX_2D));
                for(unsigned n=0;n<4;++n)assert(nativeMock::uniforms[48+n]==d.viewProjection[n]);
                if(screen)assert(nativeMock::uniforms[64]==Row{}&&nativeMock::uniforms[65]==Row{}&&nativeMock::uniforms[66]==d.viewProjection[3]&&
                                 (nativeMock::uniforms[67]==Row{1,1,0,0})&&(nativeMock::uniforms[94]==Row{0,0,0,1})&&nativeMock::uniforms[63]==Row{});
            }
            game::resumeQueued();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        }
        game::setDrawQueue(nullptr,nullptr);
        assert(r.release(tex)&&r.release(mat));
        std::puts("PASS flat draws straight on the screen: unit 0 divided by W for each pixel, with the corners' own coordinates; a plain draw before and after, queued or not");
    }
    {
        // A flat draw the renderer refuses ends nothing: the queue's runner
        // leaves it out, counts it and names the first in the log with what
        // was wrong. The others of its picture and the next picture are drawn.
        static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
        static std::vector<std::string> lines;lines.clear();
        const auto run=+[]{for(auto& w:records){const char* e=game::runQueuedOrLeaveOut(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
        const auto say=game::logLine;game::logLine=+[](const char* t){lines.push_back(t);};
        game::setDrawQueue(+[](const void* record,std::size_t bytes){
            std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
        },run);
        const auto mat=r.createMaterial(Material::vertexColor());assert(mat);
        game::FlatDraw d;d.material=mat;d.scissor={0,0,240,400};for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
        const auto corner=[&](float x){auto v=vertices();v[2].position[0]=x;assert(game::drawFlat(d,v,indices));};
        const auto open=[&]{assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);};
        const auto close=[&]{game::resumeQueued();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();};
        const auto left=game::drawsLeftOut();assert(left<4);
        open();auto draws=nativeMock::draws;
        corner(1);corner(std::numeric_limits<float>::quiet_NaN());corner(2);corner(0x1p21f);corner(3);run();
        assert(nativeMock::draws==draws+3&&game::drawsLeftOut()==left+2&&lines.size()==2);
        for(const auto& t:lines)assert(t.starts_with("Native draw left out: Native queued flat draw refused:")&&t.find("bad vertex 2")!=t.npos&&t.ends_with("in all)\n"));
        // The picture's room for corners used up: what no longer fits is left
        // out, and only the first are looked at for the log.
        unsigned sent=0;draws=nativeMock::draws;
        while(game::drawsLeftOut()==left+2&&sent<8192){corner(1);run();++sent;}
        assert(sent>1&&sent<8192&&nativeMock::draws==draws+sent-1&&lines.back().find("error 6 (")!=std::string::npos);
        for(unsigned n=0;n<20;++n)corner(1);
        run();assert(nativeMock::draws==draws+sent-1&&game::drawsLeftOut()==left+23&&lines.size()==8-left);
        close();open();draws=nativeMock::draws;corner(1);close();
        assert(nativeMock::draws==draws+1&&game::drawsLeftOut()==left+23);
        game::setDrawQueue(nullptr,nullptr);game::logLine=say;assert(r.release(mat));
        std::puts("PASS refused draws are left out and counted: a corner without a place, a picture without room; the others and the next picture are drawn");
    }
    flatParts(r,surface);
    repeatedSlots(r,surface,geometry,fragments,pixels);
    instanceBatches(r,surface,geometry,fragments,pixels);
    unseenShapes(r,surface,geometry,fragments,pixels);
    nativePatternRoom(surface,assets);
    modelValues(surface);
    shapeDissolves(r,surface,geometry,fragments,pixels);
    actorPixels(r,surface,geometry,fragments,pixels);
    firstLooks(r,surface);
    firstImages(r,surface);
    frameCopies(r,surface,geometry,fragments,pixels);
    copyImages(r,surface);
    imagesWithoutRoom(r,surface);
    assert(game::releaseAfterContextDestroyed()&&nativeMock::allocations.empty());assert(!game::initialize(&surface));
    std::puts("PASS actual game material/shape/fast packet bodies -> native shape ownership and parameter producer -> native model -> Citro3D submission; hidden ownership, strict missing inputs, reentry, expired bindings, partial errors, cache invalidation and shared-frame retirement (SDK substitutes)");
}

}
// For a test that knows its images, or its meshes, by their addresses: no copy in VRAM.
struct LinearImages {
    VideoImages level=videoImages.exchange(VideoImages::off);
    ~LinearImages(){videoImages=level;}
};
struct LinearMeshes {
    VideoMeshes level=videoMeshes.exchange(VideoMeshes::off);
    ~LinearMeshes(){videoMeshes=level;}
};
#include "native_game_assets_cases.hpp"
#include "native_pattern_cases.hpp"
#include "native_camera_cases.hpp"
#include "native_repeat_cases.hpp"
#include "native_instance_cases.hpp"
#include "native_unseen_cases.hpp"
#include "native_values_cases.hpp"
#include "native_dissolve_cases.hpp"
#include "native_written_cases.hpp"
#include "native_first_use_cases.hpp"
#include "native_copy_cases.hpp"
#include "native_video_cases.hpp"
#include "native_index_cases.hpp"
#include "native_line_cases.hpp"
#include "native_part_cases.hpp"

// The fixed 2D looks converted offline (flat_programs.inc): every program
// compiles natively, the picture table answers each shape with its own
// entry, and the draw's colours reach the bound stage constants.
void flatPrograms(){
    using namespace dusk::pica;
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    for(unsigned n=0;n<flat::programCount();++n){
        const auto& program=flat::program(n);
        assert(program.stageCount>=1&&program.stageCount<=6&&!program.perDrawFog);
        CompiledSource compiled;SourceError error;
        assert(compileNative(*r,program,blendedPixel(),compiled,&error)&&compiled.material&&!compiled.nothing);
        assert(compiled.units==std::popcount(unsigned(program.textureMask)));
        for(unsigned u=0;u<compiled.units;++u)assert(compiled.maps[u]==u&&compiled.coordinates[u]==u);
    }
    std::vector<const NativeProgram*> seen;
    for(unsigned count=1;count<=3;++count)for(unsigned mask=0;mask<(1u<<count);++mask)for(unsigned ramp=0;ramp<2;++ramp)for(unsigned color=0;color<2;++color){
        const NativeProgram* p=flat::picture(count,mask|(0xf0u<<count),ramp,color);
        assert(p&&std::popcount(unsigned(p->textureMask))==int(count));
        assert(std::find(seen.begin(),seen.end(),p)==seen.end());seen.push_back(p);
    }
    assert(!flat::picture(0,0,false,false)&&!flat::picture(4,0,false,false));
    assert(&flat::fill()!=&flat::font(false)&&flat::fill().textureMask==0&&flat::font(true).textureMask==1);
    // Red-high game colours become native low-byte-red parameter vectors.
    MaterialParameters p{};flat::setVector(p,3,0x11223344u);assert(p.colors[3]==0x44332211u&&p.suppliedMask==8);
    flat::setVector(p,7,0xffffffffu);assert(p.suppliedMask==8);
    const auto picture=flat::pictureParameters(0x01020304u,0x05060708u,0x090a0b0cu,0x0d0e0f10u);
    assert(picture.colors[0]==0x0c0b0a09u&&picture.colors[1]==0x100f0e0du&&picture.colors[2]==0xffffffffu&&picture.colors[3]==0x04030201u&&picture.colors[5]==0x08070605u);
    assert(picture.suppliedMask==0x2f);
    NativeProgram interval;
    interval.stageCount=2;interval.textureMask=3;interval.perDrawFog=true;
    interval.stages[0].rgb[0]=Source::primary;
    interval.stages[0].alphaFunction=Combine::modulate;
    interval.stages[0].alpha={Source::primary,Source::texture0,Source::primary};
    interval.stages[1].alphaFunction=Combine::modulate;
    interval.stages[1].alpha={Source::texture1,Source::previous,Source::primary};
    SourcePixel gate=blendedPixel();gate.blendDestination=1;
    gate.alphaCompare0=6;gate.alphaReference0=185;gate.alphaOp=3;gate.alphaCompare1=3;gate.alphaReference1=100;
    CompiledSource masked;
    assert(compileNative(*r,interval,gate,masked)&&masked.material&&masked.units==2&&!masked.nothing);
    // Font ramp: stage 0 holds white (C1), stage 1 black (C0), from the draw.
    auto mesh=r->createMesh(vertices(),indices);assert(mesh);
    CompiledSource compiled;assert(compileNative(*r,flat::font(true),blendedPixel(),compiled));
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    auto u=uniforms();u.material=flat::fontParameters(0x10203040u,0xc0d0e0f0u);
    std::vector<std::byte> pixels(8*8*4);const auto texture=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(texture);
    assert(r->draw(mesh,compiled.material,{texture,{},{}},u));
    assert(nativeMock::env[0].color==0xf0e0d0c0u&&nativeMock::env[1].color==0x40302010u);
    auto water=uniforms();water.linearFog.supplied=true;
    for(bool fogOn:{false,true}){
        water.linearFog.enabled=fogOn;water.linearFog.end=256;
        assert(r->draw(mesh,masked.material,{texture,texture,{}},water));
        const auto& env=nativeMock::env;
        assert(env[2].alpha==GPU_SUBTRACT && env[3].alpha==GPU_ADD && env[4].alpha==GPU_ADD);
        assert(env[5].alpha==GPU_SUBTRACT && env[5].rgb==(fogOn?GPU_INTERPOLATE:GPU_REPLACE));
        const auto alphaTest=c3dState().effect.alphaTest;
        assert((alphaTest>>8)==100 && ((alphaTest>>4)&7)==GPU_GREATER);
        for(int x=0;x<256;++x){
            const int delta=std::max(0,x-int(env[2].color>>24));
            const int result=std::max(0,x-std::min(255,delta*4*8*8));
            assert((result>100)==((x>=185)==(x<=100)));
            assert(result<=100 || result==x);
        }
    }
    std::puts("PASS particle alpha window: all 256 coverage and blend values with and without fog");
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS fixed 2D looks converted offline: 59 native programs compile, distinct picture shapes, red-high colours bound to the stage constants");
}
#include "native_look_cases.hpp"
// recallLook against the whole path (the key, the banks, the native program
// and the cache), over more materials than the cache holds: every answer it
// gives is the one the whole path gives at that moment, also when only the
// program's values, one stage, the pixel operations or a register's sign
// changed since it was remembered.
static void recalledLooks(dusk::pica::Renderer& r,const std::vector<dusk::pica::LookSource>& programs){
    using namespace dusk::pica;
    const auto whole=[&](const LookSource& c,const SourcePixel& p,CompiledSource& out){
        NativeProgram n;MaterialParameters values;std::array<std::uint8_t,3> maps{},coordinates{};
        if(!lookProgram(c,p,n,values,maps,coordinates)||!compileNative(r,n,p,out))return false;
        out.maps=maps;out.coordinates=coordinates;return true;
    };
    // A picture's end gives the slots of released materials back.
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    const auto picture=[&]{assert(r.begin(&target)&&r.end());nativeMock::complete();};
    std::mt19937 random(5);
    unsigned recalled=0,checked=0;
    std::vector<unsigned> order(programs.size()*7);
    for(unsigned round=0;round<4;++round){
        std::iota(order.begin(),order.end(),0u);
        if(round&1)std::shuffle(order.begin(),order.end(),random);
        for(unsigned at:order)for(unsigned again=0;again<2;++again){
            LookSource c=programs[at/7];SourcePixel p=blendedPixel();
            switch(at%7){
            case 1:for(auto& k:c.konst)k[0]^=0x55;for(unsigned i=1;i<4;++i)c.colors[i][2]^=3;break;
            case 2:for(unsigned i=1;i<4;++i)c.colors[i][random()%4]=random()%2?-1:256;break;
            case 3:p.alphaCompare0=4;p.alphaOp=1;p.alphaCompare1=4;break;
            case 4:p.blendDestination=1;break;
            case 5:{auto& s=c.stages[random()%c.stageCount];s.texture^=1;break;}
            case 6:for(auto& t:c.swaps)t=std::array<std::uint8_t,4>{0,1,2,3};break;
            }
            CompiledSource quick,full;
            if(!(checked&63))picture();
            const bool answer=recallLook(r,c,p,quick),has=whole(c,p,full);
            assert(has||at%7==2||at%7>4);
            assert(!answer||(has&&quick.material.value==full.material.value&&quick.maps==full.maps&&quick.coordinates==full.coordinates&&
                             quick.units==full.units&&quick.rasterRead==full.rasterRead&&quick.nothing==full.nothing));
            // The same program twice in a row is known the second time.
            assert(!again||!has||c.stageCount>4||at%7==2||at%7==5||answer);
            recalled+=answer;++checked;
            if(has)rememberLook(c,p,full);
        }
    }
    assert(sourceStatistics().evicted&&recalled);
    // One drawn all along is not the oldest: it stays while others come and go.
    const LookSource kept=modulateTexture();CompiledSource first,again;
    assert(whole(kept,blendedPixel(),first));rememberLook(kept,blendedPixel(),first);
    const auto evicted=sourceStatistics().evicted;
    for(unsigned n=0;n<200;++n){
        SourcePixel p=blendedPixel();p.alphaCompare0=4;p.alphaReference0=std::uint8_t(n+1);
        if(!(n&63))picture();
        CompiledSource other;assert(whole(kept,p,other)&&recallLook(r,kept,blendedPixel(),again)&&again.material.value==first.material.value);
    }
    assert(sourceStatistics().evicted>=evicted+100);
    std::printf("PASS remembered looks: %u of %u programs answered at once, each as the whole path\n",recalled,checked);
}
// The look banks (look_bank.hpp): the console's key of every authored program
// equals the Mac's (native_look_fixture.py), the built-in and card banks hold
// what the Mac put there, a damaged card bank is refused, and a found look
// compiles and binds the program's values.
void lookBanks(){
    using namespace dusk::pica;
    auto u16=[](const unsigned char* p){return unsigned(p[0])|unsigned(p[1])<<8;};
    // Card bank checks: refused whole when damaged or of another version.
    std::vector<std::uint8_t> card(lookCases::card,lookCases::card+sizeof(lookCases::card));
    {LookBank b;LookBankError e;
     assert(b.open(card.data(),card.size(),&e)&&e==LookBankError::none&&b.count()==5);
     auto bad=card;bad[40]^=1;assert(!b.open(bad.data(),bad.size(),&e)&&e==LookBankError::crc&&!b.ready());
     bad=card;bad[8]=2;assert(!b.open(bad.data(),bad.size(),&e)&&e==LookBankError::version);
     bad=card;bad[0]='X';assert(!b.open(bad.data(),bad.size(),&e)&&e==LookBankError::magic);
     assert(!b.open(card.data(),card.size()-1,&e)&&e==LookBankError::layout);
     assert(!b.open(card.data(),16,&e)&&e==LookBankError::size);}
    assert(looks::initializeFrom(card.data(),card.size())&&looks::ready());
    const auto first=looks::statistics();assert(first.card==5&&first.builtin>=100);
    const unsigned char* at=lookCases::cases;
    unsigned found[3]{};
    std::vector<LookSource> known;
    for(unsigned n=0;n<lookCases::count;++n){
        LookSource s{};
        s.stageCount=at[0];s.texgenCount=at[1];s.channelCount=at[2];s.colorValid=at[3];s.konstValid=at[4];s.swapValid=at[5];at+=6;
        for(auto& st:s.stages){
            std::memcpy(st.color.data(),at,4);std::memcpy(st.alpha.data(),at+4,4);
            st.colorOp={at[8],at[9],at[10],at[11],at[12]};st.alphaOp={at[13],at[14],at[15],at[16],at[17]};
            st.coordinate=at[18];st.texture=at[19];st.raster=at[20];st.rasterSwap=at[21];st.textureSwap=at[22];
            st.konstColor=at[23];st.konstAlpha=at[24];st.textureEnabled=at[25];st.indirect=at[26];at+=27;
        }
        for(auto& r:s.colors)for(auto& v:r){v=std::int16_t(u16(at));at+=2;}
        for(auto& k:s.konst){std::memcpy(k.data(),at,4);at+=4;}
        for(auto& w:s.swaps){std::memcpy(w.data(),at,4);at+=4;}
        const unsigned size=u16(at),where=at[2];at+=3;
        LookKey key;LookKeyError error;
        const bool has=lookKey(s,key,&error);
        assert(has==(size!=0)&&(has||error!=LookKeyError::none));
        if(has){assert(key.size==size&&!std::memcmp(key.bytes.data(),at,size));}
        at+=size;
        std::uint32_t hash;std::memcpy(&hash,at,4);at+=4;
        if(has)assert(key.hash==hash);
        LookEntry e;
        assert(looks::find(s,e)==(where!=0));
        ++found[where];
        if(where){
            known.push_back(s);
            assert(e.stageCount>=1&&e.stageCount<=6&&e.units==std::popcount(unsigned(e.textureMask)));
            for(unsigned u=0;u<e.units;++u)assert(e.maps[u]<8&&e.coordinates[u]<8);
        }
    }
    assert(at==lookCases::cases+sizeof(lookCases::cases));
    const auto st=looks::statistics();
    assert(st.found==found[1]+found[2]&&st.missing+st.noKey==found[0]&&st.noKey==7);
    // Every built-in look compiles to a native material.
    forgetCompiledSources();
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    for(unsigned n=0;n<looks::builtinBank().count();++n){
        LookEntry e;const std::uint8_t* key=nullptr;std::uint16_t keySize=0;
        assert(looks::builtinBank().entry(n,e,&key,&keySize)&&key&&keySize>=33);
        NativeProgram program;program.stageCount=e.stageCount;program.textureMask=e.textureMask;
        for(unsigned i=0;i<e.stageCount;++i)program.stages[i]=e.stages[i];
        program.bufferRgbMask=e.bufferRgbMask;program.bufferAlphaMask=e.bufferAlphaMask;program.bufferColor=e.bufferColor;
        CompiledSource compiled;SourceError error;
        assert(compileNative(*r,program,blendedPixel(),compiled,&error)&&compiled.material);
    }
    // The values of a program travel as parameters.
    LookSource c=passColor();
    c.colors[1]={-5,300,7,255};c.colors[2]={1,2,3,4};c.colors[3]={255,0,0,0};c.colorValid=0xe;
    c.konst[0]={9,8,7,6};c.konst[3]={1,1,1,1};c.konstValid=9;
    MaterialParameters p;lookParameters(c,p);
    assert(p.colors[0]==0xff07ff00u&&p.colors[1]==0x04030201u&&p.colors[2]==0x000000ffu);
    assert(p.registers[0]==-5&&p.registers[1]==300&&p.colors[3]==0x06070809u&&p.colors[6]==0x01010101u&&p.suppliedMask==(7|(9<<3)));
    // A found look: native program, parameters and authored maps.
    NativeProgram program;MaterialParameters values;std::array<std::uint8_t,3> maps{},coords{};
    SourcePixel fogged=blendedPixel();fogged.perDrawFog=true;
    assert(lookProgram(modulateTexture(),fogged,program,values,maps,coords)&&program.perDrawFog&&program.textureMask==1&&maps[0]==0&&coords[0]==0);
    CompiledSource compiled;
    assert(compileNative(*r,program,fogged,compiled)&&compiled.material&&compiled.units==1&&(compiled.rasterRead&1));
    recalledLooks(*r,known);
    LookSource none=passColor();none.stages[0].color={15,15,15,0};
    LookKey miss;assert(!lookProgram(none,blendedPixel(),program,values,maps,coords,&miss)&&miss.size==0);
    forgetCompiledSources();
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    looks::reset();assert(!looks::ready());
    std::printf("PASS look banks: %u programs keyed as on the Mac, %u built-in and %u card looks found, %u without a look, damaged card banks refused\n",
                lookCases::count,found[1],found[2],found[0]);
}
static void visibleBlocks(){
    using namespace dusk::pica;
    namespace vis=dusk::pica::visibility;
    DrawUniforms u;
    u.palette=Palette::identity();
    u.viewProjection={Row{1,0,0,0},Row{0,1,0,0},Row{0,0,1,0},Row{0,0,0,1}};
    vis::Frustum view(u);
    assert(!view.outside({{-1.f,0,0},{-1.f,0,0}}));
    assert(!view.outside({{-2.f,-2.f,0},{2.f,2.f,0}}));
    std::array<Vertex,4> v{};
    v[0].position={2,0,0};v[1].position={0,0,0};v[2].position={-2,0,0};v[3].position={1,0,0};
    std::array<std::uint16_t,3*vis::block+3> ix{};
    for(unsigned i=0;i<ix.size();++i)ix[i]=i/vis::block;
    vis::Box boxes[4]{};
    vis::build(boxes,std::as_bytes(std::span(v)),std::as_bytes(std::span(ix)));
    vis::Selection sel;
    sel.select(view,boxes,ix.size());
    assert(sel.begin==vis::block&&sel.end==ix.size()&&sel.size==vis::block+3);
    std::array<std::uint16_t,vis::block+3> compact{};
    sel.copy(compact.data(),ix.data());
    for(unsigned i=0;i<compact.size();++i)assert(compact[i]==(i<vis::block?1:3));
    // The diagnostic fine pass must keep winding and order, including a
    // short last block and gaps on both sides of the mask word boundary.
    {
        constexpr auto n=vis::maxBlocks*vis::block-3;
        std::vector<std::uint16_t> original(n),expected;
        for(unsigned i=0;i<n;++i){
            const auto index=(i/vis::fineBlock)%3==1?0u:(i/3%2?1u:3u);
            original[i]=std::uint16_t(index);
            if(index)expected.push_back(original[i]);
        }
        std::vector<vis::Box> fine(vis::fineCount(n));
        vis::build<vis::fineBlock>(fine.data(),std::as_bytes(std::span(v)),std::as_bytes(std::span(original)));
        vis::FineSelection exact;
        exact.select(view,fine.data(),n);
        assert(exact.size==expected.size() && exact.size%3==0 && exact.begin==0 && exact.end==n);
        std::vector<std::uint16_t> actual(exact.size);
        exact.copy(actual.data(),original.data());
        assert(actual==expected);
        for(auto& b:fine)b={{9,0,0},{10,2,1}};
        vis::FineSelection hidden;
        hidden.select(view,fine.data(),n);
        assert(!hidden.size);
    }
    // Every rejected box must lie completely beyond one of the side
    // planes under the uncombined view and clip transforms.
    // With the eye plane, also beyond clip w = 0 (bit 4).
    unsigned seed=15,rejected=0,behind=0;
    auto rnd=[&](){seed=seed*1664525u+1013904223u;return float(int(seed>>16)-32768)/8192.f;};
    for(unsigned k=0;k<8000;++k){
        const bool eye=k&1;
        for(unsigned i=0;i<3;++i)for(auto& x:u.palette.position[i])x=rnd();
        for(auto& row:u.viewProjection)for(auto& x:row)x=rnd();
        vis::Box b{};
        for(unsigned j=0;j<3;++j){b.lo[j]=rnd()*80;b.hi[j]=b.lo[j]+std::abs(rnd())*4;}
        if(eye&&k%4==1){
            // A perspective view (w = -z) and a box on the axis near the
            // eye plane, often across it: only the eye plane can reject it.
            for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)u.palette.position[i][j]=(i==j)+rnd()/32;
            for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)u.viewProjection[i][j]=(i<3&&i==j)-(i==3&&j==2)+rnd()/32;
            for(unsigned j=0;j<3;++j){b.lo[j]=rnd()/2-(j<2?1.f:0.f);b.hi[j]=b.lo[j]+(j<2?2.f:0.f)+std::abs(rnd())/4;}
        }
        if(!vis::Frustum(u,0,eye).outside(b))continue;
        ++rejected;
        behind+=eye&&!vis::Frustum(u).outside(b);
        unsigned sides=eye?31:15;
        for(unsigned corner=0;corner<8;++corner){
            double p[4]{},eye[4]{},clip[4]{};
            p[3]=eye[3]=1;
            for(unsigned j=0;j<3;++j)p[j]=(corner>>j)&1?b.hi[j]:b.lo[j];
            for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)eye[i]+=u.palette.position[i][j]*p[j];
            for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)clip[i]+=u.viewProjection[i][j]*eye[j];
            sides&=unsigned(clip[0] < -clip[3]) | (unsigned(clip[0]>clip[3])<<1) |
                   (unsigned(clip[1] < -clip[3])<<2) | (unsigned(clip[1]>clip[3])<<3) | (unsigned(clip[3]<0)<<4);
        }
        assert(sides);
    }
    assert(rejected>2000&&behind>20);
    // A box judged inside has every corner within all four side planes, and
    // side() agrees with outside() on every box.
    unsigned inside=0;
    for(unsigned k=0;k<4000;++k){
        for(unsigned i=0;i<3;++i)for(auto& x:u.palette.position[i])x=rnd()/4;
        for(auto& row:u.viewProjection)for(auto& x:row)x=rnd()/4;
        u.viewProjection[3][3]=8+std::abs(rnd());
        vis::Box b{};
        for(unsigned j=0;j<3;++j){b.lo[j]=rnd()*2;b.hi[j]=b.lo[j]+std::abs(rnd())/2;}
        const vis::Frustum f(u);
        const auto where=f.side(b);
        assert((where==vis::Frustum::Side::outside)==f.outside(b));
        if(where!=vis::Frustum::Side::inside)continue;
        ++inside;
        for(unsigned corner=0;corner<8;++corner){
            double p[4]{},eye[4]{},clip[4]{};
            p[3]=eye[3]=1;
            for(unsigned j=0;j<3;++j)p[j]=(corner>>j)&1?b.hi[j]:b.lo[j];
            for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)eye[i]+=u.palette.position[i][j]*p[j];
            for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)clip[i]+=u.viewProjection[i][j]*eye[j];
            assert(clip[0]>-clip[3]&&clip[0]<clip[3]&&clip[1]>-clip[3]&&clip[1]<clip[3]);
        }
    }
    assert(inside>200);
    // The nested pass (96-index boxes first) keeps exactly the 24-index
    // blocks that the 24-index pass alone keeps, in the same order, with
    // and without the eye plane.
    unsigned nestedViews=0,partly=0,eyeOnly=0;
    for(unsigned k=0;k<1200;++k){
        // A strip of nearby points, as in an ordered mesh: neighbouring
        // indices name neighbouring vertices, so blocks cover small areas.
        std::vector<Vertex> points(256);
        const float spread=1+float(k%7);
        for(unsigned i=0;i<points.size();++i){
            const float t=(float(i)/points.size()-.5f)*4*spread;
            points[i].position={t+rnd()/8,t*rnd()/4+rnd()/8,rnd()/8};
        }
        const unsigned n=3*(1+(seed>>8)%700);
        std::vector<std::uint16_t> order(n);
        for(unsigned i=0;i<n;++i){rnd();order[i]=std::uint16_t((i*points.size()/n+(seed>>8)%5)%points.size());}
        std::vector<vis::Box> coarse(vis::count(n)),fine(vis::fineCount(n));
        vis::build(coarse.data(),std::as_bytes(std::span(points)),std::as_bytes(std::span(order)));
        vis::build<vis::fineBlock>(fine.data(),std::as_bytes(std::span(points)),std::as_bytes(std::span(order)));
        // Views near the identity: the mesh spans the side planes.
        for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)u.palette.position[i][j]=(i==j)+rnd()/16;
        for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)u.viewProjection[i][j]=(i==j)*(i==3?spread/2:1)+rnd()/16;
        // Odd views: clip w = x + 1/2 crosses zero along the strip, so the
        // eye plane alone rejects the boxes on one side.
        const bool eye=k&1;
        if(eye)for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j){
            constexpr float look[4][4]{{0,.2f,0,0},{0,0,.2f,0},{0,0,1,0},{1,0,0,.5f}};
            u.viewProjection[i][j]=look[i][j]+rnd()/64;
        }
        const vis::Frustum f(u,0,eye);
        vis::FineSelection alone,nested;
        alone.select(f,fine.data(),n);
        nested.select(f,coarse.data(),fine.data(),n);
        assert(alone.begin==nested.begin&&alone.end==nested.end&&alone.size==nested.size);
        assert(std::equal(std::begin(alone.mask),std::end(alone.mask),std::begin(nested.mask)));
        std::vector<std::uint16_t> a(alone.size),b(nested.size);
        alone.copy(a.data(),order.data());nested.copy(b.data(),order.data());
        assert(a==b);
        ++nestedViews;partly+=alone.size&&alone.size<n;
        if(eye){
            vis::FineSelection sides;
            sides.select(vis::Frustum(u),fine.data(),n);
            eyeOnly+=sides.size>alone.size;
        }
    }
    assert(partly>100&&eyeOnly>4);
    std::printf("PASS conservative mesh visibility: 4000 transforms, clipping margin, contiguous and fragmented ranges, "
                "%u inside boxes, %u nested selections (%u partial, %u smaller with the eye plane), %u boxes only behind the eye\n",
                inside,nestedViews,partly,eyeOnly,behind);
}
// A fixed distance factor stays within the tolerance at every point of the
// draw's sphere, and the view sphere holds every transformed model point.
static void boundedFalloff(){
    namespace lb=dusk::pica::lightBound;
    unsigned seed=91,fixedCount=0,refused=0;
    auto rnd=[&](){seed=seed*1664525u+1013904223u;return float(int(seed>>16)-32768)/32768.f;};
    for(unsigned k=0;k<20000;++k){
        dusk::pica::Palette palette=dusk::pica::Palette::identity();
        const float scale=.25f+std::abs(rnd())*4;
        for(unsigned r=0;r<3;++r)for(unsigned c=0;c<4;++c)palette.position[r][c]=(r==c)*scale+rnd()*(c==3?5000:.5f);
        const std::array<float,4> model{rnd()*3000,rnd()*3000,rnd()*3000,std::abs(rnd())*(k%3?200.f:3000.f)};
        const auto view=lb::inView(model,palette);
        assert(view.radius>=0);
        const std::array<float,3> light{rnd()*20000,rnd()*20000,rnd()*20000};
        // The game's falloffs: reference brightness 0.99999 at distances
        // from tiny to 10000, gentle, medium or steep; some steeper ones.
        const float ref=std::pow(10.f,1+std::abs(rnd())*3.f),br=k%5?.99999f:.5f;
        std::array<float,3> falloff{1,0,0};
        switch(k%3){
        case 0:falloff[1]=(1-br)/(br*ref);break;
        case 1:falloff[1]=(1-br)*.5f/(br*ref);falloff[2]=(1-br)*.5f/(br*ref*ref);break;
        default:falloff[2]=(1-br)/(ref*br*ref);break;
        }
        const float strongest=std::abs(rnd());
        const float factor=lb::fixed(falloff,light,view,strongest);
        if(factor<0){++refused;continue;}
        ++fixedCount;
        for(unsigned t=0;t<16;++t){
            // A model point inside the sphere, through the palette.
            std::array<float,3> dir{rnd(),rnd(),rnd()};
            const float len=std::sqrt(dir[0]*dir[0]+dir[1]*dir[1]+dir[2]*dir[2]);
            if(len<1e-3f)continue;
            const float at=model[3]*std::abs(rnd());
            double p[3]{},q[3];
            for(unsigned j=0;j<3;++j)q[j]=model[j]+dir[j]/len*at;
            for(unsigned r=0;r<3;++r)p[r]=palette.position[r][0]*q[0]+palette.position[r][1]*q[1]+palette.position[r][2]*q[2]+palette.position[r][3];
            const double centre=std::sqrt((p[0]-view.centre[0])*(p[0]-view.centre[0])+(p[1]-view.centre[1])*(p[1]-view.centre[1])+(p[2]-view.centre[2])*(p[2]-view.centre[2]));
            assert(centre<=view.radius);
            const double d=std::sqrt((p[0]-light[0])*(p[0]-light[0])+(p[1]-light[1])*(p[1]-light[1])+(p[2]-light[2])*(p[2]-light[2]));
            const double exact=1/(falloff[0]+falloff[1]*d+falloff[2]*d*d);
            assert(std::abs(exact-factor)*strongest<=lb::tolerance*1.001+1e-7);
        }
    }
    assert(fixedCount>2000&&refused>2000);
    std::printf("PASS bounded light falloff: %u fixed factors within %.5f at sampled vertices, %u kept per vertex\n",
                fixedCount,lb::tolerance,refused);
}
static void snapshotLayout(){
    namespace sc=dusk::pica::snapshot;
    const auto scale=sc::layout(304,224);
    // Pixel centres must read the same colour sample after the portrait
    // framebuffer rotation. Check all columns and rows, including padding.
    for(int axis=0;axis<2;++axis){
        const float screen=axis?240.f:400.f, logical=axis?224.f:304.f;
        const float storage=axis?float(sc::storageH):float(sc::storageW);
        const float extent=logical*(axis?scale.y:scale.x);
        assert(std::abs(extent-screen)<.0001f && extent<=storage);
        for(int i=0;i<int(screen);++i){
            const float src=(i+.5f)*screen/extent;
            assert(int(src)==i && int(screen-src)==int(screen)-1-i);
        }
        const float step=(axis?sc::drawn.y:sc::drawn.x)/storage;
        assert(std::abs(step*storage/screen-1.f/logical)<.000001f);
    }
    const auto other=sc::layout(128,64);
    assert(other.x==1 && other.y==1);
    assert(std::abs(14.f*scale.y-15.f)<.0001f);
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// Control "slowworld" (diagnostic build): with profile::fastWorld on (the default;
// the regular build always draws it in slot 5), what slot 8
// (the compact rigid world program; shader stub 5) would draw goes through
// slot 17 (stub 17), its bool uniforms and i0 from the draw's own rows
// (native/fast_world.hpp), each word only when it differs from what the GPU
// holds, again after forgetApplied (a new target) and i0 again after a
// program upload. Off, slot 8 draws as before and no i0 word is written.
// Run with DUSK_DIRECT=0 and 1: Tools/3ds/test_native_engine.py compares the
// register state after every draw.
void fastWorldRenderer(){
    namespace profile=dusk::pica::profile;namespace fast_world=dusk::pica::fast_world;
    auto& gpu=nativeMock::c3d::reader;
    // The bool and i0 words the GPU received since the last call.
    unsigned long long bools0=0,loops0=0;
    const auto sent=[&](unsigned long long bools,unsigned long long loops){
        const auto b=gpu.writes[0x2b0]-bools0,l=gpu.writes[0x2b1]-loops0;bools0+=b;loops0+=l;
        if(b!=bools||l!=loops)std::printf("fast world words: %llu bool, %llu i0 (expected %llu, %llu)\n",b,l,bools,loops);
        return b==bools&&l==loops;
    };
    // What the GPU holds now equals flags() of the rows the GPU holds.
    const auto holds=[&](bool loopRead){
        const auto f=fast_world::flags(nativeMock::uniforms.data(),false);
        if((gpu.registers[0x2b0]&0xffffu)!=f.bools||(gpu.registers[0x2b0]>>16)!=0x7fffu||f.loopRead!=loopRead)return false;
        return !f.loopRead||gpu.registers[0x2b1]==f.loop;
    };
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));auto v=vertices();auto mesh=r->createMesh(v,indices);
    auto scene=Material::textured();scene.perDrawFog=true;
    auto live=r->createMaterial(scene),plain=r->createMaterial(Material::vertexColor());
    auto layered=Material::textured();layered.textureMask=7;layered.stageCount=3;layered.perDrawFog=true;
    for(unsigned n=1;n<3;++n){auto& s=layered.stages[n];s.rgb={Source::previous,Source(unsigned(Source::texture0)+n),Source::primary};s.alpha=s.rgb;s.rgbFunction=s.alphaFunction=Combine::modulate;}
    auto overlay=r->createMaterial(layered);
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);assert(mesh&&live&&plain&&overlay&&tex);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    // directDraw compares its first 256 draws with Citro3D's context; the
    // host's C3D_TexEnv is not Citro3D's packed form, so only replace stages
    // compare equal: those draws come first, and with DUSK_DIRECT=1 the
    // direct path stays on for the draws below (checked at the end).
    for(unsigned frame=0;frame<5;++frame){
        assert(r->begin(&target));
        for(unsigned i=0;i<60;++i)assert(r->draw(mesh,plain,{},uniforms()));
        assert(r->end());nativeMock::complete();
    }
    assert(r->begin(&target));(void)r->takeDirectStatistics();
    bools0=gpu.writes[0x2b0];loops0=gpu.writes[0x2b1];
    // Four distance lights (falloff not {1,0,0}, no cone), a lit alpha, which
    // four at once do not take, and linear fog.
    auto u=uniforms();u.lit=true;u.pointCount=4;
    const auto alpha=[&](bool on){u.alphaLit=on;u.alphaAmbient=on?51:0;for(unsigned i=0;i<4;++i)u.points[i].alpha=on?.5f:0.f;};
    for(unsigned i=0;i<4;++i)u.points[i]={{float(i),2,3},{1,0,1},{1,.5f,.25f}};
    alpha(true);
    u.linearFog={true,true,0,60000,0xff030201};
    // On by default; the "slowworld" control turns it off (A).
    assert(profile::fastWorld.load()&&profile::pointProgram.load()&&profile::compactRigid.load());
    profile::fastWorld.store(false);
    const unsigned calls=profile::fastCalls,fastIndices=profile::fastIndices;
    // A: slot 8; Citro3D's bind sends its bool copy (0), no i0.
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==5&&profile::fastCalls==calls);
    assert(sent(1,0)&&gpu.registers[0x2b0]==0x7fff0000u);
    // B: slot 17, b0 b1 b5 b6 b8 b12 and i0 = two loop lights from aL 0 in steps of 3.
    profile::fastWorld.store(true);
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17);
    assert(profile::fastCalls==calls+1&&profile::fastIndices==fastIndices+indices.size());
    assert(sent(1,1)&&holds(true)&&gpu.registers[0x2b0]==(0x7fff0000u|1u|2u|32u|64u|256u|4096u)&&gpu.registers[0x2b1]==0x00030001u);
    // The same draw again: nothing to send.
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17&&sent(0,0)&&holds(true));
    // Three distance lights: the loop shrinks, the bools stay.
    u.pointCount=3;assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(0,1)&&holds(true)&&gpu.registers[0x2b1]==0x00030000u);
    // A spot light: the general light path (no b12), the same loop.
    u.points[1].angle={.5f,.5f,0};assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(true));
    // Two lights, radial fog, no lit alpha: each a new bool word.
    u.points[1].angle={1,0,0};u.pointCount=2;assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(false));
    u.linearFog.radial=true;u.linearFog.canvasWidth=u.linearFog.viewportWidth=400;u.linearFog.center=200;
    for(unsigned i=0;i<10;++i)u.linearFog.radius[i]=1+i*.125f;
    assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(false));
    alpha(false);assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(false));
    u.linearFog.radial=false;
    // Unlit: none of the lit bits b1, b4, b5, b6 and b12.
    u.lit=false;u.pointCount=0;assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(false)&&!(gpu.registers[0x2b0]&0x1072u));
    // The fog overlay's second pass (rows 52, 63, 67 change): its own bools.
    u.lit=true;u.pointCount=4;alpha(true);
    nativeMock::traceDraws=true;nativeMock::traceSize=0;
    assert(r->draw(mesh,overlay,{tex,tex,tex},u)&&nativeMock::traceSize==2&&nativeMock::drawTrace[0].shader==17&&nativeMock::drawTrace[1].shader==17);
    nativeMock::traceDraws=false;
    assert(sent(2,1)&&holds(false)&&(gpu.registers[0x2b0]&256u));
    // Another writer of Citro3D's copies (the GX path's b0, b1 and i0, sent
    // by Citro3D): compared with them, the fast draw sets its own again.
    assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(1,0)&&holds(true));
    auto& copies=nativeMock::c3d::state;
    copies.bools=2;copies.boolDirty=true;copies.loop=0x00040002u;copies.loopDirty=true;nativeMock::c3d::flush();
    assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(2,2)&&holds(true));
    // Another program in between: the bind sends Citro3D's bool copy, the
    // fast program's bind sends i0 again.
    assert(r->draw(mesh,plain,{},uniforms())&&nativeMock::selectedShader!=17&&sent(1,0));
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17&&sent(1,1)&&holds(true));
    // A: back to slot 8, which reads no bool; nothing of i0.
    profile::fastWorld.store(false);
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==5&&sent(1,0));
    profile::fastWorld.store(true);
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17&&sent(1,1)&&holds(true));
    assert(r->end());nativeMock::complete();
    // A new target forgets what was applied: both go out once more.
    assert(r->begin(&target));
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17&&sent(1,1)&&holds(true));
    assert(r->draw(mesh,live,{tex,{},{}},u)&&sent(0,0));
    assert(r->end());nativeMock::complete();
    assert(r->begin(&target));
    // Four lights at once are this program's alone, with the switch off too.
    alpha(false);profile::fastWorld.store(false);
    assert(r->draw(mesh,live,{tex,{},{}},u)&&nativeMock::selectedShader==17&&(gpu.registers[0x2b0]>>fast_world::quadBit&1u));
    profile::fastWorld.store(true);
    const auto path=r->takeDirectStatistics();
    assert(path.on==nativeMock::c3d::directCommands&&(!path.on||(path.draws>path.flushes&&!path.fallbacks)));
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native fast world program: slot 17 only under fastworld, bools and i0 from the draw's rows, sent only on change, after another writer, a bind or a new target");
}
#endif
// Billboards drawn by the vertex unit (Renderer::drawBillboards, A/B
// "boards"): the billboard program, its rows (billboards::rows) and the
// projection, four copies of each 28-byte record, the static corner numbers
// and triangles; refused where the plain rigid program would compute more,
// and for records the expanded corners would break.
void billboardRenderer(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    std::array<std::byte,256> pixels{};auto tex=r->createTexture({8,8,TextureFormat::rgba8},pixels);
    auto plain=r->createMaterial(Material::vertexColor());auto textured=r->createMaterial(Material::textured(0));
    auto mesh=r->createMesh(vertices(),indices);
    assert(tex&&plain&&textured&&mesh);
    BillboardFrame f;f.axisX={.8f,.1f,-.2f};f.axisY={-.1f,.9f,.3f};f.axisZ={.2f,-.3f,.9f};
    f.corner={{{1,1,-1,.5f},{-1,1,0,-1},{-1,-1,0,1},{1,-1,-1,0}}};
    for(unsigned k=0;k<4;++k)f.uv[k]={{{float(k&1),float(k>>1)},{.25f*float(k),.5f},{.75f,.125f*float(k)}}};
    assert(billboards::prepare(f));
    std::array<Billboard,3> quads{};
    for(unsigned q=0;q<3;++q){quads[q].centre={10.f*float(q),-5.f,-200.f-float(q)};quads[q].size=4.f+float(q);quads[q].skew=.5f*float(q);quads[q].turn=-float(q);
        quads[q].color={std::uint8_t(q),40,200,255};}
    const auto* records=reinterpret_cast<const std::byte*>(quads.data());
    auto u=uniforms();u.viewProjection[0][3]=.25f;u.viewProjection[3][2]=-1;
    // Outside a frame.
    assert(!r->drawBillboards(f,records,3,textured,{tex,{},{}},u)&&r->error()==Error::protocol);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};assert(r->begin(&target));
    assert(r->billboardsPlain(textured,u)&&r->billboardsPlain(plain,u));
    // What the plain rigid program would not draw alone.
    {
        auto x=u;x.lit=true;assert(!r->billboardsPlain(textured,x));
        x=u;x.linearFog.enabled=true;assert(!r->billboardsPlain(textured,x));
        x=u;x.palette.position[0][3]=1;assert(!r->billboardsPlain(textured,x));
        x=u;x.palette.count=2;assert(!r->billboardsPlain(textured,x));
        x=u;x.channelMask=1;assert(!r->billboardsPlain(textured,x));
        x=u;x.uvTransforms[0].rows[0][2]=.5f;assert(!r->billboardsPlain(textured,x)&&r->billboardsPlain(plain,x));
        assert(!r->billboardsPlain(MaterialHandle{},u));
    }
    nativeMock::traceDraws=true;nativeMock::traceSize=0;
    const auto before=nativeMock::draws;const auto bytes=r->statistics().transientBytes;
    assert(r->drawBillboards(f,records,3,textured,{tex,{},{}},u));
    assert(nativeMock::draws==before+1&&nativeMock::selectedShader==native_billboard_shader[0]);
    assert(r->statistics().transientBytes==bytes+3*4*sizeof(Billboard));
    // Four copies of each record, the corner stream (k, 0, 0, 0), the triangles 0 1 2, 0 2 3.
    const auto& b=nativeMock::buffer;
    assert(b.stride==sizeof(Billboard)&&b.order==0x210&&b.fields==3&&b.motion&&b.motionOrder==3);
    const auto* copies=static_cast<const std::byte*>(b.data);
    for(unsigned q=0;q<3;++q)for(unsigned k=0;k<4;++k)assert(!std::memcmp(copies+(4*q+k)*sizeof(Billboard),&quads[q],sizeof(Billboard)));
    const auto* corners=static_cast<const std::uint8_t*>(b.motion);
    for(unsigned n=0;n<12;++n)assert(corners[4*n]==n%4&&!corners[4*n+1]&&!corners[4*n+2]&&!corners[4*n+3]);
    assert(nativeMock::traceSize==1&&nativeMock::drawTrace[0].count==18);
    const auto* ix=static_cast<const std::uint16_t*>(nativeMock::drawTrace[0].indices);
    for(unsigned q=0;q<3;++q){const unsigned want[6]{0,1,2,0,2,3};for(unsigned i=0;i<6;++i)assert(ix[6*q+i]==4*q+want[i]);}
    const auto rows=billboards::rows(f);
    for(unsigned n=0;n<rows.rows.size();++n)assert(nativeMock::uniforms[n]==rows.rows[n]);
    for(unsigned n=0;n<4;++n)assert(nativeMock::uniforms[48+n]==u.viewProjection[n]);
    // The next model draw sends its own palette and attributes again.
    assert(r->draw(mesh,textured,{tex,{},{}},u)&&nativeMock::selectedShader!=native_billboard_shader[0]);
    assert(b.stride==sizeof(Vertex)&&!b.motion&&nativeMock::attributes.count==8);
    for(unsigned n=0;n<3;++n)assert(nativeMock::uniforms[n]==u.palette.position[n]);
    // The same records again, after the model: the record stream and rows return.
    assert(r->drawBillboards(f,records,2,plain,{},u)&&nativeMock::selectedShader==native_billboard_shader[0]);
    assert(b.stride==sizeof(Billboard)&&b.motionOrder==3&&nativeMock::drawTrace[2].count==12);
    for(unsigned n=0;n<rows.rows.size();++n)assert(nativeMock::uniforms[n]==rows.rows[n]);
    nativeMock::traceDraws=false;
    // Refusals draw nothing and keep the transient bytes.
    const auto drawn=nativeMock::draws;const auto kept=r->statistics().transientBytes;
    assert(!r->drawBillboards(f,records,0,textured,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    assert(!r->drawBillboards(f,records,maxBillboards+1,textured,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    assert(!r->drawBillboards(f,nullptr,1,textured,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    auto broken=quads;broken[1].centre[2]=std::nanf("");
    assert(!r->drawBillboards(f,reinterpret_cast<const std::byte*>(broken.data()),3,textured,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    broken=quads;broken[2].size=2e6f;
    assert(!r->drawBillboards(f,reinterpret_cast<const std::byte*>(broken.data()),3,textured,{tex,{},{}},u)&&r->error()==Error::invalidAsset);
    assert(!r->drawBillboards(f,records,3,MaterialHandle{},{tex,{},{}},u)&&r->error()==Error::invalidHandle);
    {auto x=u;x.lit=true;assert(!r->drawBillboards(f,records,3,textured,{tex,{},{}},x)&&r->error()==Error::invalidAsset);}
    assert(nativeMock::draws==drawn&&r->statistics().transientBytes==kept);
    assert(r->end());nativeMock::complete();assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS native billboards on the vertex unit: billboard program, rows and projection, four record copies, static corners and triangles, plain-only admission, refusals");
}
// The corner-by-corner draw's triangles (m_Do_ext.cpp mDoExt_nativeClothDraw
// with cloth-corners.txt): each triangle's three (position, normal, coordinate)
// triples in order. False: a list cut inside a primitive.
bool clothCorners(const std::uint8_t* dl,std::uint32_t size,std::vector<std::array<std::uint8_t,3>>& out){
    const std::uint8_t* end=dl+size;
    const auto corner=[&](const std::uint8_t* v){out.push_back({v[0],v[1],v[2]});};
    while(dl+3<=end){
        const std::uint8_t op=dl[0]&0xf8;
        if(op!=cloth::triangleStrip&&op!=cloth::triangles&&op!=cloth::triangleFan)break;
        const std::uint32_t vertices=(std::uint32_t(dl[1])<<8)|dl[2];
        const std::uint8_t* v=dl+3;dl=v+vertices*3;if(dl>end)return false;
        const std::uint32_t triangles=op==cloth::triangles?vertices/3:vertices>=3?vertices-2:0;
        for(std::uint32_t t=0;t<triangles;++t){
            if(op==cloth::triangles){corner(v+(t*3)*3);corner(v+(t*3+1)*3);corner(v+(t*3+2)*3);}
            else if(op==cloth::triangleFan){corner(v);corner(v+(t+1)*3);corner(v+(t+2)*3);}
            else if((t&1)==0){corner(v+t*3);corner(v+(t+1)*3);corner(v+(t+2)*3);}
            else{corner(v+(t+1)*3);corner(v+t*3);corner(v+(t+2)*3);}
        }
    }
    return true;
}
void clothLists(){
    auto indexed=std::make_unique<cloth::Indexed>();
    const auto same=[&](const std::vector<std::uint8_t>& dl){
        std::vector<std::array<std::uint8_t,3>> corners;
        const bool whole=clothCorners(dl.data(),std::uint32_t(dl.size()),corners);
        const bool ok=cloth::index(*indexed,dl.data(),std::uint32_t(dl.size()));
        assert(ok==whole);if(!ok)return false;
        assert(indexed->indices==corners.size()&&indexed->indices%3==0);
        std::vector<bool> used(indexed->unique);
        for(unsigned i=0;i<indexed->indices;++i){
            const auto u=indexed->index[i];assert(u<indexed->unique);used[u]=true;
            const auto* k=indexed->key[u];assert(k[0]==corners[i][0]&&k[1]==corners[i][1]&&k[2]==corners[i][2]);
        }
        for(unsigned u=0;u<indexed->unique;++u){
            assert(used[u]);
            for(unsigned w=0;w<u;++w)assert(std::memcmp(indexed->key[u],indexed->key[w],3)!=0);
        }
        return true;
    };
    // The cape's form: twelve strips of 26 over a 13 by 13 grid, the same
    // index for the three arrays, then GX_NOP padding.
    std::vector<std::uint8_t> cape;
    for(unsigned row=0;row<12;++row){
        cape.push_back(cloth::triangleStrip);cape.push_back(0);cape.push_back(26);
        for(unsigned col=0;col<13;++col)for(unsigned k=0;k<2;++k){
            const auto i=std::uint8_t((row+k)*13+col);cape.push_back(i);cape.push_back(i);cape.push_back(i);
        }
    }
    cape.resize(cape.size()+20,0);
    assert(same(cape)&&indexed->unique==169&&indexed->indices==12*24*3);
    // Separate normals and coordinates (seams), the three primitive kinds
    // with the vertex-format bits set, short and trailing vertices.
    std::vector<std::uint8_t> mixed{
        std::uint8_t(cloth::triangles|1),0,7, 1,2,3, 4,5,6, 7,8,9, 1,2,4, 4,5,6, 7,8,9, 9,9,9,
        cloth::triangleFan,0,5, 1,2,3, 7,8,9, 4,5,6, 1,2,4, 10,0,0,
        cloth::triangleStrip,0,2, 1,2,3, 4,5,6,
        cloth::triangleStrip,0,6, 4,5,6, 1,2,3, 7,8,9, 1,2,4, 4,5,6, 11,1,1,
        cloth::triangleStrip,0,0};
    assert(same(mixed));
    // A list that ends at another command, an empty list, a cut primitive
    // (refused by both), and lists larger than the indexed form.
    std::vector<std::uint8_t> stop{cloth::triangleFan,0,3, 1,1,1, 2,2,2, 3,3,3, 0x61,0,3, 4,4,4, 5,5,5, 6,6,6};
    assert(same(stop)&&indexed->indices==3&&indexed->unique==3);
    {
        const std::uint8_t none[1]{};std::vector<std::array<std::uint8_t,3>> corners;
        assert(clothCorners(none,0,corners)&&corners.empty()&&cloth::index(*indexed,none,0)&&indexed->indices==0&&indexed->unique==0);
    }
    std::vector<std::uint8_t> cut{cloth::triangleStrip,0,4, 1,1,1, 2,2,2, 3,3,3};
    assert(!same(cut));
    std::vector<std::uint8_t> wide{cloth::triangles,std::uint8_t((3*300)>>8),std::uint8_t(3*300)};
    for(unsigned t=0;t<300;++t)for(unsigned k=0;k<3;++k){wide.push_back(std::uint8_t(t));wide.push_back(std::uint8_t(k));wide.push_back(0);}
    assert(!cloth::index(*indexed,wide.data(),std::uint32_t(wide.size())));
    std::vector<std::uint8_t> run{cloth::triangleStrip,std::uint8_t(600>>8),std::uint8_t(600&0xff)};
    for(unsigned i=0;i<600;++i){run.push_back(std::uint8_t(i%7));run.push_back(0);run.push_back(0);}
    assert(!cloth::index(*indexed,run.data(),std::uint32_t(run.size())));
    std::puts("PASS cloth lists indexed: the cape's 169 corners and 864 indices, seams, strips, fans and triangles as the corner draw orders and winds them, stops, cuts and oversize lists refused");
}
Renderer* deferredRenderer{};
void deferredPublication(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    auto plain=r->createMaterial(Material::vertexColor());assert(plain);
    const auto v=vertices();const auto u=uniforms();
    // The console's list wrapper runs the hook before each list; the mock
    // runs it at every split and then checks that every draw of the list
    // reads published bytes.
    deferredRenderer=r.get();nativeMock::listPublish=+[]{assert(deferredRenderer->publishPending());};
    unsigned flushes,kib;r->takePublishCounts(flushes,kib);
    // Nothing marked: no request.
    auto calls=nativeMock::publicationCalls;assert(r->publishPending()&&nativeMock::publicationCalls==calls);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    // Direct (the default): one request per draw.
    assert(r->begin(&target));calls=nativeMock::publicationCalls;
    assert(r->drawTransient(v,indices,plain,{},u)&&r->drawTransient(v,indices,plain,{},u));
    assert(nativeMock::publicationCalls==calls+2);
    r->takePublishCounts(flushes,kib);assert(flushes==2);
    assert(r->end());assert(nativeMock::publicationCalls==calls+2);nativeMock::complete();
    // Deferred: the draws only mark their bytes; the list's hook makes one
    // request for all of them, and the split's check sees every draw covered.
    r->setDeferredPublish(true);
    assert(r->begin(&target));calls=nativeMock::publicationCalls;
    const auto before=r->statistics().transientBytes;
    for(unsigned n=0;n<3;++n)assert(r->drawTransient(v,indices,plain,{},u));
    assert(nativeMock::publicationCalls==calls&&!nativeMock::pendingVisible.empty());
    const auto marked=r->statistics().transientBytes-before;assert(marked>0);
    assert(r->end());assert(nativeMock::publicationCalls==calls+1&&nativeMock::pendingVisible.empty());
    r->takePublishCounts(flushes,kib);assert(flushes==1&&kib==unsigned(marked>>10));
    nativeMock::complete();
    // The flag turned off inside a list: the next draw flushes its own bytes
    // and the earlier marks still go out with the list.
    assert(r->begin(&target));calls=nativeMock::publicationCalls;
    assert(r->drawTransient(v,indices,plain,{},u)&&nativeMock::publicationCalls==calls);
    r->setDeferredPublish(false);
    assert(r->drawTransient(v,indices,plain,{},u)&&nativeMock::publicationCalls==calls+1);
    assert(r->end()&&nativeMock::publicationCalls==calls+2);nativeMock::complete();
    // Nothing left to publish afterwards.
    calls=nativeMock::publicationCalls;assert(r->publishPending()&&nativeMock::publicationCalls==calls);
    nativeMock::listPublish=nullptr;deferredRenderer=nullptr;
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS deferred transient publication: marks only while deferred, one cache flush per command list covering every draw, direct flushes otherwise, marks kept across a switch");
}
unsigned imageDrains{};
void indexedImages(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    // Ganondorf's cape: C8 texels at 128x128 indexing 48 RGB5A3 colours, held
    // by no image bank (none is open here), packed on the console instead.
    std::vector<std::uint8_t> texels(128*128),colors(48*2);
    for(std::size_t n=0;n<texels.size();++n)texels[n]=std::uint8_t((n*7+n/128)%48);
    for(unsigned n=0;n<48;++n){const auto c=std::uint16_t(0x8000u|(n*683u));colors[2*n]=std::uint8_t(c>>8);colors[2*n+1]=std::uint8_t(c);}
    const images::Palette palette{colors,2,48};
    const auto drain=+[]{++imageDrains;};
    images::View view;const auto before=images::statistics();
    assert(images::acquireRaw(*r,texels.data(),9,128,128,view,true,drain,&palette));
    assert(imageDrains==0&&view.texture&&view.width==128&&view.height==128&&!view.padded);
    assert(images::statistics().converted==before.converted+1);
    // Cached: no conversion.
    assert(images::acquireRaw(*r,texels.data(),9,128,128,view,true,drain,&palette));
    assert(imageDrains==0&&images::statistics().converted==before.converted+1);
    // The cape tearing rewrites its texels: one drain before the old texture goes.
    for(auto& t:texels)t=std::uint8_t((t+1)%48);
    assert(images::acquireRaw(*r,texels.data(),9,128,128,view,true,drain,&palette));
    assert(imageDrains==1&&images::statistics().converted==before.converted+2);
    // An image neither packed here nor in a bank is refused without waiting
    // for the queue (it used to drain at every draw).
    std::vector<std::uint8_t> cmpr(64*64/2,0x55);
    const auto refused=images::statistics().refused;
    for(unsigned n=0;n<3;++n)assert(!images::acquireRaw(*r,cmpr.data(),14,64,64,view,false,drain,nullptr));
    assert(imageDrains==1&&images::statistics().refused==refused+3);
    images::invalidate(texels.data());images::forgetAll();
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS indexed images: a C8 image outside the bank packs through its palette and hits without a queue drain, a rewrite drains once, refusals never drain");
}
// The bytes of an image are sampled at its first use in a picture. Another
// header, palette or size at its address, a forget and an image that says it
// changes are seen at once; a rewrite nobody announced, in the next picture.
// again: the same with a second renderer, whose pictures count from the start.
void imageSamples(bool again=false){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    unsigned converted=0;images::View view;
    const auto now=[&]{const auto n=unsigned(images::statistics().converted);const unsigned d=n-converted;converted=n;return d;};
    (void)now();
    const auto next=[&]{assert(r->end());nativeMock::complete();assert(r->begin(&target));};
    assert(r->begin(&target));
    // I4, 16 by 16: header, four tiles; a second image of the same shape after it.
    alignas(4) std::array<std::uint8_t,32+256> bti{};
    bti[3]=16;bti[5]=16;bti[24]=1;bti[31]=32;
    for(unsigned n=0;n<256;++n)bti[32+n]=std::uint8_t(n*5);
    const auto use=[&](bool changes=false){assert(images::acquire(*r,bti.data(),view,nullptr,changes)&&view.texture);return now();};
    assert(use()==1&&use()==0);
    for(unsigned n=0;n<128;++n)bti[32+n]^=0x3c;
    assert(use()==0);next();assert(use()==1&&use()==0);
    // The last sampled word alone.
    next();assert(use()==0);bti[32+127]^=1;assert(use()==0);next();assert(use()==1);
    bti[31]=32;bti[30]=0;bti[31]=std::uint8_t(32+128);assert(use()==1&&use()==0); // the other texels
    bti[5]=8;assert(use()==1);                                                    // another height
    for(auto& t:bti)if(&t>=bti.data()+32)t^=0x55;
    images::forget(bti.data());assert(use()==1);                                  // announced
    for(auto& t:bti)if(&t>=bti.data()+32)t^=0x33;
    assert(use(true)==1&&use(true)==0);                                           // an image that changes
    for(auto& t:bti)if(&t>=bti.data()+32)t^=0x0f;
    assert(use()==1);                                                             // stays one that changes
    // I8, 16 by 16: two equal bytes a texel, or its one channel for a caller
    // that reads the alpha from it. One header, two images.
    bti[0]=1;bti[5]=16;bti[30]=0;bti[31]=32;
    const auto stored=[&](bool intensity){
        assert(images::acquire(*r,bti.data(),view,nullptr,false,nullptr,intensity));
        std::size_t bytes{};const auto* p=static_cast<const std::uint8_t*>(r->textureStorage(view.texture,bytes));
        return std::vector<std::uint8_t>(p,p+bytes);};
    const auto twice=stored(false);assert(!view.intensity&&!view.halved&&twice.size()==512);
    const auto once=stored(true);assert(view.intensity&&view.halved&&view.mipLevels==1&&once.size()==256+64&&now()==2);
    for(unsigned n=0;n<256;++n)assert(twice[2*n]==once[n]&&twice[2*n+1]==once[n]);
    for(unsigned n=0;n<16;++n)assert(once[256+n]==(once[4*n]+once[4*n+1]+once[4*n+2]+once[4*n+3]+2)/4); // and its half-size level
    assert(stored(false)==twice&&!view.intensity&&stored(true)==once&&view.intensity&&now()==0);
    images::invalidate(bti.data());(void)stored(true);(void)stored(false);assert(now()==2);
    bti[3]=bti[5]=8;assert(stored(true).size()==64&&view.intensity&&!view.halved);bti[3]=bti[5]=16;(void)now(); // no level under 8 by 8
    // The other formats have no such storage: one image whoever asks.
    bti[0]=2;(void)stored(true);assert(!view.intensity&&now()==1);(void)stored(false);assert(now()==0);
    // Raw texels: the size and the palette are part of what is asked.
    std::array<std::uint8_t,256> raw{};for(unsigned n=0;n<256;++n)raw[n]=std::uint8_t(n%48);
    std::array<std::uint8_t,96> one{},two{};for(unsigned n=0;n<96;++n){one[n]=std::uint8_t(0x80|n);two[n]=std::uint8_t(0x80|(n*3));}
    const auto rawUse=[&](unsigned w,unsigned h,const std::array<std::uint8_t,96>& colors){
        const images::Palette palette{colors,2,48};
        assert(images::acquireRaw(*r,raw.data(),9,w,h,view,false,nullptr,&palette)&&view.width==w&&view.height==h);return now();};
    assert(rawUse(16,16,one)==1&&rawUse(16,16,one)==0&&rawUse(16,16,two)==1&&rawUse(8,16,two)==1&&rawUse(8,16,two)==0);
    raw[0]^=1;assert(rawUse(8,16,two)==0);next();assert(rawUse(8,16,two)==1);
    // Where an image can show: its one bright texel, looked for again when the
    // image was rewritten, also once 64 others were asked for.
    const auto brightAt=[&](const images::View& v,unsigned x,unsigned y){
        const Reach* known=images::reach(*r,v);assert(known&&known==images::reach(*r,v));
        for(unsigned step=0;step<reachSteps;++step){
            const auto& box=known->boxes[step];
            assert(step>reachStep(200)?box.none():box.left==x&&box.right==x&&box.top==y&&box.bottom==y);
        }};
    const auto rewritten=[&](unsigned texel){
        std::fill(bti.begin()+32,bti.end(),std::uint8_t(0));bti[32+texel]=200;images::invalidate(bti.data());(void)stored(true);};
    bti[0]=1;rewritten(19+again);brightAt(view,3+again,2);rewritten(5*32+12);brightAt(view,12,9);
    (void)stored(false);brightAt(view,12,9);
    struct alignas(4) Small {std::uint8_t bti[32+64];};
    std::vector<Small> many(70);std::vector<images::View> views(many.size());next();
    for(unsigned turn=0;turn<2;++turn)for(unsigned n=0;n<many.size();++n){
        auto* b=many[n].bti;b[0]=1;b[3]=b[5]=8;b[24]=1;b[31]=32;b[32+n%64]=200;
        assert(images::acquire(*r,b,views[n],nullptr,false,nullptr,true));brightAt(views[n],n%8,n%64/8);
    }
    // Not of an image with levels of its own or one bit of alpha, or of none.
    next();alignas(4) std::array<std::uint8_t,32+256+64> levels{};
    levels[0]=1;levels[3]=levels[5]=16;levels[24]=2;levels[31]=32;
    assert(images::acquire(*r,levels.data(),view)&&view.mipLevels==2&&!images::reach(*r,view));
    bti[0]=5;bti[3]=bti[5]=8;for(unsigned n=0;n<128;n+=2)bti[32+n]=0x80;
    images::invalidate(bti.data());(void)stored(false);assert(!images::reach(*r,view)&&!images::reach(*r,view)&&!images::reach(*r,{}));
    assert(r->end());nativeMock::complete();images::forgetAll();
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    if(!again)return imageSamples(true);
    // The next renderer gives the same handles to other images.
    std::uint32_t handle{};
    for(const unsigned x:{2u,5u}){
        r=std::make_unique<Renderer>();assert(r->initialize({})&&r->begin(&target));
        std::fill(bti.begin()+32,bti.end(),std::uint8_t(0));bti[0]=1;bti[32+x]=200;
        assert(images::acquire(*r,bti.data(),view));
        const Reach* known=images::reach(*r,view);assert(known&&known->boxes[0].left==x&&(!handle||handle==view.texture.value));
        handle=view.texture.value;assert(r->end());nativeMock::complete();images::forgetAll();
        assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    }
    std::puts("PASS image samples: once a picture, a changed header, size, palette or announced rewrite at once; an I8 image's one channel; where an image can show");
}
// A shadow caster takes the coarsest of its mesh's lists (level_map.hpp) that
// lies within casterTexels of its tile, by the tile's size and the longest
// column of its bones: the distance to the picture's camera says nothing.
void casterChoice(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    {
        // The shadow image is GPU_RGBA4; a format no colour buffer has makes none.
        C3D_RenderTarget *image{},*none=reinterpret_cast<C3D_RenderTarget*>(1);
        assert(r->createRenderTexture(256,256,image,GPU_RGBA4)&&image&&image->frameBuf.width==256&&image->frameBuf.height==256);
        assert(!r->createRenderTexture(256,256,none,GPU_ETC1)&&!none&&r->error()==Error::invalidAsset);
    }
    auto v=vertices();v[3].boneRows={3,0,0,0};
    // A list no caster takes, then casters' of 1 unit (the mesh's own), 2 (one
    // triangle) and 4 (nothing).
    const LevelRun head{.pictures=1,.casters=3,.bones=2};
    const std::array<Level,4> levels{{{.5f,112,3},{1,0,6},{2,128,3},{4,144,0}}};
    const std::array<std::uint16_t,16> lists{0,1,2,0,0,0,0,0,2,1,3};
    alignas(16) std::array<std::byte,144> run{};
    std::memcpy(run.data(),&head,sizeof head);std::memcpy(run.data()+sizeof head,levels.data(),sizeof levels);std::memcpy(run.data()+112,lists.data(),sizeof lists);
    GeometryInfo info;assert(inspectGeometry(v,indices,info)&&info.highestBone==1);
    const std::span<const std::byte> bytes=std::as_bytes(std::span(v)),triangles=std::as_bytes(std::span(indices));
    const auto before=r->statistics().meshBytes;
    const auto mesh=r->testLevels(bytes,triangles,info,run);
    assert(mesh&&r->statistics().meshBytes==before+info.bytes+run.size());
    const auto plain=r->createMesh(v,indices);
    // A moving mesh has no level: its other phases would tear.
    auto moving=info;moving.motionWidth=32;assert(!r->testLevels(bytes,triangles,moving,run)&&r->error()==Error::invalidAsset);
    Material white;white.stages[0].rgb=white.stages[0].alpha={Source::constant,Source::constant,Source::constant};
    white.cull=Cull::none;white.depthTest=white.depthWrite=false;
    const auto material=r->createMaterial(white);assert(plain&&material);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}},shadow{{reinterpret_cast<void*>(3),256,256,nullptr}};
    unsigned drawn=0,gone=0;
    for(const bool fast:{true,false})for(const float texels:{0.f,.5f,1.f})for(const unsigned size:{64u,128u})for(const float scale:{.25f,1.f,3.f}){
        casterTexels=texels;
        assert(r->begin(&target));
        auto pose=uniforms();pose.palette.count=2;
        // The longest column belongs to the second bone; far away, as the camera sees it.
        for(unsigned row=0;row<3;++row){pose.palette.position[row]={};pose.palette.position[row][row]=scale/2;pose.palette.position[row][3]=-9000;}
        pose.palette.position[3]={0,0,scale,-9000};pose.palette.position[4]={.1f*scale,0,0,0};pose.palette.position[5]={0,scale*.5f,0,0};
        ShadowTile tile{};tile.used=true;tile.size=std::uint16_t(size);
        // A tile over 96 units, its rows turned against the view's.
        tile.st[0]={.6f/96,0,.8f/96,.5f};tile.st[1]={0,1.f/96,0,.5f};
        (void)r->takeCasterStatistics();
        r->testCasterSlot(1);
        for(const auto part:{mesh,plain,mesh})assert(r->draw(part,material,{},pose));
        r->testCasterSlot(0);
        nativeMock::traceDraws=true;nativeMock::traceSize=0;
        assert(r->drawCasters(&shadow,{&tile,1},material,fast));
        nativeMock::traceDraws=false;
        const float unit=scale*size/96;
        const unsigned expected=4*unit<=texels?0:2*unit<=texels?3:6;
        const auto taken=r->takeCasterStatistics();
        assert(taken.remembered==3&&taken.whole==18&&taken.indices==2*expected+6&&taken.drawn==(expected?3u:1u));
        assert(nativeMock::traceSize==taken.drawn);
        const auto& whole=nativeMock::drawTrace[expected?1:0];
        assert(whole.count==6&&!std::memcmp(whole.indices,indices.data(),sizeof indices));
        if(expected)for(const unsigned n:{0u,2u}){
            const auto& cast=nativeMock::drawTrace[n];
            assert(cast.count==expected&&!std::memcmp(cast.indices,expected==6?indices.data():lists.data()+8,2*expected));
            assert(cast.vertices!=whole.vertices&&cast.shader==whole.shader);
        }
        drawn+=expected==3;gone+=!expected;
        // In the picture the mesh is whole.
        assert(r->draw(mesh,material,{},pose)&&nativeMock::buffer.data);
        assert(r->end());nativeMock::complete();
    }
    assert(drawn&&gone);
    casterTexels=.5f;
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS caster levels: by the tile's texel and the longest bone, both ways of drawing, a mesh with nothing left, off, never in the picture");
}
// A camera that comes to rest along an axis leaves the tiles of the shadows numbers
// under 2^-62 for some pictures: zero on the PICA, and so they are sent. A tile with
// what is no number at all is left out, and no other with it.
void casterNumbers(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    const auto mesh=r->createMesh(vertices(),indices);
    Material white;white.stages[0].rgb=white.stages[0].alpha={Source::constant,Source::constant,Source::constant};
    white.cull=Cull::none;white.depthTest=white.depthWrite=false;
    const auto material=r->createMaterial(white);assert(mesh&&material);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}},shadow{{reinterpret_cast<void*>(3),256,256,nullptr}};
    // At each draw: the tile's rows, the mesh's place, the tile's square.
    struct Seen{std::array<std::array<float,4>,3> rows;std::array<unsigned,5> square;bool operator==(const Seen&)const=default;};
    static std::vector<Seen> seen;
    nativeMock::seen=+[]{seen.push_back({{nativeMock::uniforms[48],nativeMock::uniforms[49],nativeMock::uniforms[0]},nativeMock::scissor});};
    std::array<ShadowTile,3> sound{};
    for(auto& t:sound){t.used=true;t.size=64;t.st[0]={.01f,.002f,.003f,.5f};t.st[1]={.001f,.01f,.004f,.25f};}
    sound[1].x=sound[1].y=128;sound[2].x=64; // The second at the image's centre: its rows add nothing to the last number.
    const auto cast=[&](const std::array<ShadowTile,3>& tiles,bool fast,unsigned drawn,unsigned lost){
        assert(r->begin(&target));(void)r->takeCasterStatistics();
        for(unsigned turn=0;turn<2;++turn)for(unsigned n=0;n<3;++n){
            auto pose=uniforms();pose.palette.position[0][3]=float(10*turn+n);
            r->testCasterSlot(std::uint8_t(n+1));assert(r->draw(mesh,material,{},pose));
        }
        r->testCasterSlot(0);seen.clear();
        assert(r->drawCasters(&shadow,tiles,material,fast)&&r->error()==Error::none);
        const auto taken=r->takeCasterStatistics();
        assert(taken.remembered==6&&taken.drawn==drawn&&taken.lost==lost&&seen.size()==drawn);
        const auto now=seen;assert(r->end());nativeMock::complete();return now;
    };
    for(const bool fast:{true,false}){
        const auto whole=cast(sound,fast,6,0);auto others=whole;others.erase(others.begin()+4);others.erase(others.begin()+1);
        assert(whole[0]!=whole[1]&&whole[1]!=whole[4]);
        for(unsigned row=0;row<2;++row)for(unsigned c=0;c<4;++c){
            auto given=sound,wanted=sound;wanted[1].st[row][c]=0;
            const auto zero=cast(wanted,fast,6,0);assert(zero!=whole);
            // One the PICA takes, but not half of it, which is what the tile's size makes of it.
            for(const float x:{0x1p-62f,-0x1p-62f,0x1p-149f}){given[1].st[row][c]=x;assert(cast(given,fast,6,0)==zero);}
            for(const float x:{float(NAN),float(-INFINITY),0x1p22f}){given[1].st[row][c]=x;assert(cast(given,fast,4,1)==others);}
        }
        auto none=sound;for(auto& t:none)t.st[0][0]=NAN;
        assert(cast(none,fast,0,3).empty()&&cast(sound,fast,6,0)==whole);
    }
    nativeMock::seen=nullptr;assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS caster numbers: under 2^-62 as zero, by either way of drawing; a tile that is no place takes its own shadow alone");
}
// The picture draws a model with the list its pixels allow (level_choice.hpp), by
// the matrices of the draw: one for all meshes that change together, for one that
// goes alone its own.
void pictureChoice(){
    auto r=std::make_unique<Renderer>();assert(r->initialize({}));
    // 64 quads in a row along x, a unit each; lists for pixels of 1 unit (every
    // other quad) and of 4 (nothing is left).
    std::vector<Vertex> v;std::vector<std::uint16_t> ix;
    for(unsigned q=0;q<64;++q){
        for(const auto& corner:vertices()){v.push_back(corner);v.back().position[0]+=float(q);}
        for(const auto i:indices)ix.push_back(std::uint16_t(4*q+i));
    }
    GeometryInfo info;assert(inspectGeometry(v,ix,info)&&info.indices==384);
    const auto part=[&](bool together,float reach){
        const LevelRun head{.pictures=2,.casters=0,.bones=1,.together=together,.reach=reach};
        const std::array<Level,2> levels{{{1,64,192},{4,448,0}}};const BoneBox box{{32,.5f,0},{32,.5f,0}};
        std::array<std::byte,448> run{};
        std::memcpy(run.data(),&head,sizeof head);std::memcpy(run.data()+8,levels.data(),sizeof levels);std::memcpy(run.data()+32,&box,sizeof box);
        for(unsigned n=0;n<192;++n)std::memcpy(run.data()+64+2*n,&ix[2*(n/6*6)+n%6],2);
        const auto mesh=r->testLevels(std::as_bytes(std::span(v)),std::as_bytes(std::span(ix)),info,run);assert(mesh);return mesh;
    };
    const auto one=part(true,0),other=part(true,34),alone=part(false,0),apart=part(false,0);
    Material white;white.stages[0].rgb=white.stages[0].alpha={Source::constant,Source::constant,Source::constant};white.cull=Cull::none;
    const auto material=r->createMaterial(white);assert(material);
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}},small{{reinterpret_cast<void*>(3),120,200,reinterpret_cast<void*>(4)}};
    // A unit at depth 1 is 340 pixels up the screen, so this is a pixel of `size` units at the row.
    const auto at=[&](float size,float x=-32,float scale=1){
        DrawUniforms u;u.viewProjection={Row{1.2f,0,0,0},Row{0,1.7f,0,0},Row{0,0,0,-1},Row{0,0,-1,0}};
        u.palette=Palette::identity();for(unsigned k=0;k<3;++k)u.palette.position[k][k]=scale;
        u.palette.position[0][3]=x*scale;u.palette.position[2][3]=-size*340*scale;return u;
    };
    const auto traced=[&](auto draw){
        nativeMock::traceDraws=true;nativeMock::traceSize=0;assert(draw());nativeMock::traceDraws=false;
        assert(nativeMock::traceSize<=1);return nativeMock::traceSize?nativeMock::drawTrace[0].count:0u;
    };
    const auto drawn=[&](std::uint32_t model,MeshHandle mesh,const DrawUniforms& u){return traced([&]{return r->testModelPart(model,mesh,material,{},u);});};
    const auto picture=[&](auto body,C3D_RenderTarget* to=nullptr){assert(r->begin(to?to:&target));body();assert(r->end());nativeMock::complete();};
    std::uint32_t model=1000;
    // One that has just come: the coarsest that is well within a pixel, whatever its scale.
    for(const float scale:{.25f,1.f,3.f})picture([&]{
        assert(drawn(++model,one,at(1.2f,-32,scale))==384&&drawn(++model,one,at(1.3f,-32,scale))==192);
        assert(drawn(++model,one,at(4.9f,-32,scale))==192&&!drawn(++model,one,at(5.1f,-32,scale)));
        // The rest of the model may lie 34 units nearer than this mesh.
        assert(drawn(++model,other,at(1.3f,-32,scale))==384&&drawn(++model,other,at(1.4f,-32,scale))==192);
    });
    // Whole: no number, a part Model did not send, another image, no perspective, the switch off.
    const auto far=at(5.1f);
    picture([&]{
        assert(drawn(0,one,far)==384&&traced([&]{return r->draw(one,material,{},far);})==384);
        auto flat=far;flat.viewProjection={Row{.02f,0,0,0},Row{0,.02f,0,0},Row{0,0,0,-1},Row{0,0,0,1}};assert(drawn(++model,one,flat)==384);
        pictureLists=false;assert(drawn(++model,one,far)==384);pictureLists=true;
    });
    picture([&]{assert(drawn(++model,one,far)==384);},&small);
    // Together: the first one drawn chooses. Alone: each its own.
    ++model;
    picture([&]{assert(drawn(model,one,at(1.3f))==192&&drawn(model,other,at(.5f))==192&&drawn(model,alone,at(.5f))==384&&drawn(model,apart,far)==0&&drawn(model,one,at(.5f))==192);});
    picture([&]{assert(drawn(model,other,at(.9f))==384&&drawn(model,one,far)==384&&drawn(model,alone,at(1.3f))==192&&drawn(model,apart,far)==0&&drawn(model,alone,at(.5f))==192);});
    // From picture to picture: a band between its two changes, one list at a time
    // unless a pixel would be passed; one that was away for a picture is new.
    ++model;
    const auto next=[&](float size){unsigned count=0;picture([&]{count=drawn(model,one,at(size));});return count;};
    const auto rests=[&](float size,unsigned count){for(unsigned n=1;n<level_choice::rest;++n)if(next(size)!=count)return false;return true;};
    assert(next(1.2f)==384&&next(1.24f)==384&&next(1.26f)==192&&next(1.2f)==192&&next(1.12f)==192&&next(1.1f)==384&&next(1.24f)==384);
    // Once it came up twice within eight seconds it goes down only where it could have for two in a row.
    assert(next(9)==192&&next(9)==0&&next(4.5f)==0&&next(4.4f)==192&&rests(9,192)&&next(4.9f)==192&&rests(9,192)&&next(9)==0);
    assert(next(3.9f)==192&&rests(5.1f,192)&&next(5.1f)==0&&next(.99f)==384&&rests(1.26f,384)&&next(1.26f)==192&&next(1.2f)==192);
    picture([]{});assert(next(1.2f)==384&&next(1.26f)==192&&next(1.1f)==384);picture([]{});assert(next(1.26f)==192&&next(5.1f)==0);
    for(const unsigned away:{level_choice::watch-1u,level_choice::watch+0u}){ // The second time in the last picture of the eight seconds, and in the next.
        picture([]{});assert(next(5.1f)==0&&next(4.4f)==192&&next(5.1f)==0);
        for(unsigned n=2;n<away+1;++n)assert(next(5.1f)==0);
        assert(next(4.4f)==192&&next(5.1f)==(away<level_choice::watch?192:0));
    }
    // The four quads of the row that are in view are fewer than its list; one that
    // changes with its model takes that list all the same.
    ++model;
    const auto edge=at(1.3f,1.3f*340/1.2f-1.5f);
    picture([&]{
        assert(drawn(model,alone,edge)==24);
        const auto* own=static_cast<const std::uint16_t*>(nativeMock::drawTrace[0].indices);assert(own[6]==4&&own[23]==15);
        assert(drawn(model,one,edge)==192&&!drawn(model,apart,at(5.1f,9000)));
    });
    // One of which nothing is left still casts its shadow.
    (void)r->takeCasterStatistics();
    // But not with a matrix the PICA does not take: that is refused, as in any draw.
    picture([&]{
        r->testCasterSlot(1);assert(!drawn(++model,one,far)&&drawn(++model,one,at(1))==384);
        auto small=far;small.palette.position[1][0]=0x1p-70f;
        assert(!r->testModelPart(++model,one,material,{},small)&&r->error()==Error::invalidAsset);
        r->testCasterSlot(0);assert(r->takeCasterStatistics().remembered==2&&!drawn(++model,one,small)&&r->error()==Error::none);
    });
#if defined(DUSK_GAME_DIAGNOSTICS)
    assert(profile::levelParts&&profile::levelDrawn<profile::levelWhole&&profile::levelLeaps==1&&profile::levelSteps>profile::levelLeaps);
#endif
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS picture levels: by the draw's own matrices, a band and one list a picture, together or alone, the part in view where that is less, a mesh with nothing left, whole in any other draw");
}
// DUSK_MESHES=1: every mesh the tests draw twice is read from its copy. Without
// it none is (but in the tests of the copies): pictures compared by all their
// registers would see one move from one to the next.
void meshCopies(){
    videoMeshes=VideoMeshes::off;
    if(const char* on=std::getenv("DUSK_MESHES");!on||*on!='1')return;
    videoMeshes=VideoMeshes::read;videoMeshPlace=2u<<20;meshChoicePeriod=1;
    std::atexit(+[]{const auto& k=nativeMock::copyDraws;
        std::printf("COPIES draws %u compact %u samples %u streams %u own-list %u\n",k.draws,k.compact,k.samples,k.streams,k.ownList);});
}
#if defined(DUSK_GAME_DIAGNOSTICS)
int main(){meshCopies();fastWorldRenderer();casterChoice();casterNumbers();pictureChoice();posedPalettes();everyLight();samplerRenderer();billboardRenderer();deferredPublication();clothLists();indexedImages();imageSamples();imagesMakeWay();imagesInVideoMemory();imagesInLentMemory();meshesInVideoMemory();meshesShareTheirPlace();gameDrawsAlone();}
#else
int main(int argc,char** argv){assert(argc==8);meshCopies();loanedMemory();instanceIndex();visibleBlocks();boundedFalloff();snapshotLayout();nativeCameraContracts();contracts();renderer();packedRenderer(argv[1]);packedTextures(argv[2]);uvRenderer();warpRenderer();casterChoice();casterNumbers();pictureChoice();packedUniformRecords();posedPalettes();everyLight();projectiveRenderer();intermediateChains();pixelOverrides();solidBodies();directPasses();packedMaterials(argv[3]);sourceCompiledMaterials(argv[4]);flatPrograms();lookBanks();parameterizedMaterials(argv[3]);signedSums();bufferedCompiledMaterials(argv[5]);directCommandForms();samplerRenderer();nativeModels(argv[1],argv[2],argv[3]);deformedModels(argv[1],argv[2],argv[3]);nativeScenes(argv[1],argv[2],argv[3]);nativePoseShader(argv[6]);nativeGameSources(argv[7]);nativeGameAssets(argv[7]);nativePatterns(argv[7]);nativeGamePackets(argv[1],argv[2],argv[3],argv[7]);billboardRenderer();deferredPublication();clothLists();indexedImages();imageSamples();imagesMakeWay();imagesInVideoMemory();imagesInLentMemory();meshesInVideoMemory();meshesShareTheirPlace();
    if(const auto& k=dusk::pica::Renderer::keptCounts;std::getenv("DUSK_KEPT_DRAWS"))
        std::printf("KEPT draws=%u states=%u rows=%u rests=%u checks=%u wrong=%u quick=%u\n",k.draws,k.states,k.rows,k.rests,k.checks,k.wrong,k.quick);
}
#endif
