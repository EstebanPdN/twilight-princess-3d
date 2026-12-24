#pragma once
#include "native_dissolve_cases.hpp"
#include <string>
// What actors write into the blend and the Z mode of their models
// (J3DModel::setNativePixels). The draw methods' own loops, the joint and
// material packets, the native pass and the renderer; then a stack of
// surfaces, one of each shape, is worked out from what the draws leave in the
// PICA and must be the original's: the state of the file and, in a model made
// with J3DDiffFlag_Blend, the differed blend and Z mode over it
// (J3DPEBlockFull::diff), which has no alpha compare. A model without a shared
// list has the whole material as the actor left it.
namespace {
// A material as its file has it; `id`: its converted state.
struct Authored {unsigned id;nativePacketFixture::J3DBlendInfo blend;nativePacketFixture::J3DZModeInfo z;long leastAlpha;};
enum class Lists {differed,file,own}; // Made with J3DDiffFlag_Blend; without it; no shared list.
struct Body {
    std::vector<Authored> files;Lists sent;Model resident;
    std::vector<nativePacketFixture::J3DMaterial> materials;std::vector<nativePacketFixture::J3DShape> shapes;
    std::vector<nativePacketFixture::J3DShapePacket> packets;std::vector<nativePacketFixture::J3DMatPacket> lists;
    nativePacketFixture::J3DModelData data;nativePacketFixture::J3DJoint joint;nativePacketFixture::J3DModel model;
};
void actorPixels(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    namespace p=nativePacketFixture;const LinearImages addresses;
    const p::J3DBlendInfo over{1,4,5,3},none{0,1,0,3};const p::J3DZModeInfo writes{1,3,1,0},reads{1,3,0,0};
    const Authored ghost{73,over,reads,1},glass{79,over,reads,0},cutout{83,none,writes,128},shore{89,over,writes,0},tile{97,over,reads,0};
    const GameUniformProducer produce=+[](const void* instance,unsigned k,DrawUniforms& u,void*)noexcept{
        const auto& m=static_cast<const p::J3DModel*>(instance)->data->materials[k];
        const auto packed=[](const p::J3DColor& c){return u32(c.r&255)|u32(c.g&255)<<8|u32(c.b&255)<<16|u32(c.a&255)<<24;};
        u=uniforms();u.palette.count=3;for(unsigned b=0;b<3;++b)u.palette.position[3*b+2][3]=-30000;
        u.material.suppliedMask=255;for(unsigned n=0;n<3;++n)u.material.colors[n]=packed(m.tevColor[n]);for(unsigned n=0;n<4;++n)u.material.colors[3+n]=packed(m.tevKColor[n]);
        u.uvTransforms[0].source=0;u.uvTransforms[0].rows[0][2]=.125f*float(1+k);return true;
    };
    auto& bridge=game::bindings();std::mt19937 random(83);
    const auto make=[&](std::vector<Authored> files,Lists sent){
        auto b=std::make_unique<Body>();const auto count=unsigned(files.size());b->files=std::move(files);b->sent=sent;
        b->materials.resize(count);b->shapes.resize(count);b->packets.resize(count);b->lists.resize(count);
        std::vector<PartBinding> parts(count);std::vector<unsigned> owner(count);
        b->model.identity=&b->model;b->model.data=&b->data;b->model.packets=b->packets.data();b->model.materials=b->lists.data();
        if(sent!=Lists::own){b->model.mFlags=p::J3DMdlFlag_DifferedDLBuffer;b->model.mDiffFlag=0x11000084|(sent==Lists::differed?p::J3DDiffFlag_Blend:0);}
        b->data.materials=b->materials;b->data.joints=&b->joint;b->joint.mesh=&b->materials[0];
        for(unsigned k=0;k<count;++k){
            auto& m=b->materials[k];m.index=k;m.shape=&b->shapes[k];m.next=k+1<count?&b->materials[k+1]:nullptr;m.pe.blend.info=b->files[k].blend;m.pe.z.info=b->files[k].z;
            for(auto* c:{m.tevColor,m.tevColor+1,m.tevKColor,m.tevKColor+1,m.tevKColor+2,m.tevKColor+3})*c={int(random()&255),int(random()&255),int(random()&255),255};
            b->shapes[k]={k,&m};b->packets[k].model=&b->model;b->packets[k].shape=&b->shapes[k];b->lists[k].shape=&b->packets[k];
            parts[k].mesh=3;parts[k].material=b->files[k].id;parts[k].uniformSlot=owner[k]=k;parts[k].samplerMask=1;
        }
        assert(b->resident.load(r,geometry,fragments,pixels,parts)&&bridge.bind(&b->model,b->resident,owner,produce,nullptr));
        return b;
    };
    static std::vector<std::vector<std::uint32_t>> records;static C3D_RenderTarget* drawOn{};static std::vector<SeenDraw> seen;drawOn=&surface;records.clear();
    static const auto run=+[]{for(auto& w:records)assert(!game::runQueued(w.data(),w.size()*4,drawOn));records.clear();};
    game::setDrawQueue(+[](const void* record,std::size_t bytes){
        std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;},run);
    nativeMock::seen=+[]{seen.push_back(SeenDraw());};
    // The shapes in the order of `order`; a model drawn as one body
    // (mDoExt_invisibleModel) with its joint's packet before them.
    const auto draw=[&](Body& b,const std::vector<unsigned>& order,bool invisible,bool queued,Body* next){
        p::queueOn=queued;assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);seen.clear();++p::J3DModel::sNativePaintSerial;
        if(invisible){solidShapes.enter(&b.model);p::mDoExt_invJntPacket joint;joint.field_0x10=&b.model;joint.draw();}
        for(const unsigned k:order)b.lists[k].draw();
        if(next)next->lists[0].draw();
        run();solidShapes.clear();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();p::queueOn=false;return std::move(seen);
    };
    auto rest=make({cutout},Lists::differed);const auto untouched=draw(*rest,{0},false,false,nullptr);assert(untouched.size()==1);
    std::uniform_real_distribution<float> any(0,1);unsigned long long stacks=0;
    const auto shade=[&]{return Shade{any(random),any(random),any(random),any(random)};};
    // One state of a model: the draws of a frame against the original's lists.
    // Returns in how many stacks the files' own state would show another picture.
    const auto compare=[&](Body& b,bool invisible,bool queued){
        const auto count=unsigned(b.files.size());assert(!invisible||b.sent!=Lists::own);
        std::vector<unsigned> order(count);std::iota(order.begin(),order.end(),0u);std::shuffle(order.begin(),order.end(),random);
        auto draws=draw(b,order,invisible,queued,rest.get());
        assert(draws.size()>count&&draws.back()==untouched[0]);draws.pop_back(); // The next shape keeps its own.
        const auto shapeOf=[&](const SeenDraw& d){const float k=d.rows[57][2]/.125f-1;assert(k>=0&&k<float(count)&&k==float(unsigned(k)));return unsigned(k);};
        unsigned other=0;
        for(unsigned n=0;n<200;++n,++stacks){
            struct Surface {Shade texel,primary;float depth;};std::vector<Surface> at(count);std::vector<Shade> color(count);
            for(auto& s:at){s={shade(),shade(),any(random)};if(n&1)s.texel[3]=1;}
            for(const auto& d:draws){const unsigned k=shapeOf(d);const auto s=d.combine({at[k].texel,Shade{},Shade{}},at[k].primary);color[k]=s;}
            const Shade back=shade();Picture got{back,0};
            for(const auto& d:draws){const unsigned k=shapeOf(d);d.draw(color[k],got,at[k].depth);}
            const auto original=[&](bool written){
                Picture want{back,0};
                for(const bool joint:{true,false}){
                    if(joint&&!invisible)continue;
                    std::vector<unsigned> visit=order;if(joint)std::iota(visit.begin(),visit.end(),0u);
                    for(const unsigned k:visit){
                        const auto& file=b.files[k];const auto& blend=written?b.materials[k].pe.blend.info:file.blend;const auto& z=written?b.materials[k].pe.z.info:file.z;
                        assert(z.field_0x0==1&&z.field_0x1==3); // GX_LEQUAL, nearer is greater here.
                        if(std::lround(color[k][3]*255)<file.leastAlpha||at[k].depth<want.depth)continue;
                        const float a=color[k][3];
                        const auto factor=[&](unsigned f){assert(f==0||f==1||f==4||f==5);return f<2?float(f):f==4?a:1-a;};
                        if(!joint)for(unsigned c=0;c<3;++c)
                            want.color[c]=blend.mType?std::clamp(color[k][c]*factor(blend.mSrcFactor)+want.color[c]*factor(blend.mDstFactor),0.f,1.f):color[k][c];
                        // GFSetZMode(1, GX_LEQUAL, 1), then the shape's differed list.
                        if(joint&&!written?true:z.field_0x2!=0)want.depth=at[k].depth;
                    }
                }
                return want;
            };
            const auto same=[](const Picture& x,const Picture& y){for(unsigned c=0;c<3;++c)if(std::abs(x.color[c]-y.color[c])>1e-5f)return false;return x.depth==y.depth;};
            assert(same(got,original(b.sent!=Lists::file)));other+=!same(got,original(false));
        }
        return other;
    };
    const auto byte=[&]{return int(random()&255);};unsigned alone=0;std::string otherwise;
    // `write` runs the actor's loop for state n and tells whether the model is
    // drawn as one body then.
    const auto site=[&](const char* name,const std::vector<Authored>& files,unsigned states,auto write,std::vector<Lists> made={Lists::differed,Lists::file}){
        unsigned other=0;
        for(const auto sent:made){
            auto b=make(files,sent);
            for(unsigned n=0;n<states;++n)for(const bool queued:{false,true}){
                const bool invisible=write(b->model,n);const auto changed=compare(*b,invisible,queued);
                if(sent!=Lists::file)other+=changed;else{assert(!changed);++alone;}
            }
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame()&&bridge.forget(&b->model)&&b->resident.unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        }
        assert(other);otherwise+=std::string(otherwise.empty()?"":", ")+name+" "+std::to_string(other);
    };
    const std::array<int,6> alphas{255,254,128,60,1,0};
    site("Death Sword",{ghost,ghost,glass},24,[&](p::J3DModel& m,unsigned n){
        p::daE_VA_c a;a.mAlphaType=int(n%4);a.mEyeAlpha=alphas[n%6];a.mGlowLightR=byte();a.mGlowLightG=byte();a.mGlowLightB=byte();a.mGlowLightA=alphas[(n/4)%6];
        a.field_0x1318=byte();a.field_0x1380=byte();a.draw(&m);return true;});
    site("Bari",{ghost,ghost},12,[&](p::J3DModel& m,unsigned n){p::daE_DK_c a;a.field_0x692=alphas[n%6];a.field_0x691=alphas[n/2%6];a.draw(&m);return false;});
    site("Twilit Bloat",{glass,ghost,glass,cutout,glass},12,[&](p::J3DModel& m,unsigned n){
        p::daE_YMB_c a;a.field_0x6d8=float(alphas[n%6]);a.field_0x6dc=alphas[n/2%6];a.field_0x6e0=byte();a.draw(&m);return a.field_0x6d8<255;});
    site("Blizzeta's room",{tile,tile},12,[&](p::J3DModel& m,unsigned n){p::daB_YO_c a;a.mRoomAlpha[0]=float(alphas[n%6]);a.draw(&m,0);return false;});
    site("cutscene actors",{glass,cutout,shore},6,[&](p::J3DModel& m,unsigned n){p::daDemo00_c a;a.field_0x6a5=int(1+n%2);a.mModel.field_0x5d4=&m;a.draw();return false;});
    site("bottom of a water",{shore,tile},4,[&](p::J3DModel& m,unsigned n){p::waterBottom a;a.under=n&1;for(auto& at:m.data->materials)a.draw(&m,&at);return false;});
    site("Deku Toad's spit",{tile,tile},6,[&](p::J3DModel& m,unsigned n){p::daE_DT_c a;a.mSpitFade[0]=float(alphas[n])/255;a.mpSpitModel=&m;a.draw();return false;},{Lists::own});
    nativeMock::seen=nullptr;game::setDrawQueue(nullptr,nullptr);
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame()&&bridge.forget(&rest->model)&&rest->resident.unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS actors' pixels: the blend and depth write of seven draw methods, %llu stacks of surfaces equal to the original's (at once and queued, joint packets too); "
                "the files' own state shows others (%s) and is what %u pictures of models made without the flag have; the next shape has its own\n",stacks,otherwise.c_str(),alone);
}
}
