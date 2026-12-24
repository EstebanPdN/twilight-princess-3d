#pragma once
#include "native_game_packet_fixture.hpp"
// Link's models on the way through a portal: the stage and the alpha test of
// d_resorce.cpp addWarpMaterial over the converted materials (contracts.hpp
// Dissolve). The actual switches of the game, the actual native pass and the
// renderer; then every fragment is worked out from what the draws leave in
// the PICA (combiners, units, tests, blend) and must be the original's.
namespace {
using Shade=std::array<float,4>;
struct Picture {Shade color{};float depth{};};
// What the PICA holds at one draw.
struct SeenDraw {
    std::array<C3D_TexEnv,6> env=nativeMock::env;std::array<unsigned,2> masks=nativeMock::bufferMasks;u32 bufferColor=nativeMock::bufferColor;
    std::array<C3D_Tex,3> unit{};std::array<std::array<float,4>,96> rows=nativeMock::uniforms;
    nativeMock::c3d::direct::Effect effect=c3dState().effect;unsigned shader=nativeMock::selectedShader;
    SeenDraw(){for(unsigned n=0;n<3;++n)if(nativeMock::textures[n])unit[n]=*nativeMock::textures[n];}
    bool reads(unsigned n)const{
        for(const auto& e:env)for(const unsigned sources:{unsigned(e.srcRgb),unsigned(e.srcAlpha)})for(unsigned k=0;k<3;++k)
            if((sources>>(4*k)&15)==GPU_TEXTURE0+n)return true;
        return false;
    }
    // The six combiners over one fragment; `texel`: what each unit samples.
    Shade combine(const std::array<Shade,3>& texel,const Shade& primary)const{
        const auto bytes=[](u32 c){Shade s;for(unsigned k=0;k<4;++k)s[k]=float(c>>(8*k)&255)/255;return s;};
        const auto unit01=[](float x){return std::clamp(x,0.f,1.f);};
        Shade previous{},buffer{},next=bytes(bufferColor);
        for(unsigned n=0;n<6;++n){
            const auto& e=env[n];Shade out;
            const auto source=[&](unsigned s){
                if(s>=GPU_TEXTURE0&&s<=GPU_TEXTURE2){assert(unit[s-GPU_TEXTURE0].data);return texel[s-GPU_TEXTURE0];}
                assert(s==GPU_PRIMARY_COLOR||s==GPU_PREVIOUS_BUFFER||s==GPU_CONSTANT||s==GPU_PREVIOUS);
                return s==GPU_PRIMARY_COLOR?primary:s==GPU_PREVIOUS_BUFFER?buffer:s==GPU_CONSTANT?bytes(e.color):previous;
            };
            for(unsigned c=0;c<4;++c){
                const bool rgb=c<3;const unsigned f=rgb?e.rgb:e.alpha,sources=rgb?e.srcRgb:e.srcAlpha,operands=rgb?e.rgbOp:e.alphaOp;
                std::array<float,3> x{};
                for(unsigned k=0;k<(f==GPU_REPLACE?1u:f==GPU_INTERPOLATE||f==GPU_MULTIPLY_ADD||f==GPU_ADD_MULTIPLY?3u:2u);++k){
                    const auto s=source(sources>>(4*k)&15);const unsigned op=operands>>(4*k)&15;
                    x[k]=rgb?op<2?s[c]:op<4?s[3]:s[op/4-1]:op<2?s[3]:s[op/2-1];
                    if(op&1)x[k]=1-x[k];
                }
                float y=0;
                switch(f){
                case GPU_REPLACE:y=x[0];break;case GPU_MODULATE:y=x[0]*x[1];break;case GPU_ADD:y=x[0]+x[1];break;
                case GPU_INTERPOLATE:y=x[0]*x[2]+x[1]*(1-x[2]);break;case GPU_SUBTRACT:y=x[0]-x[1];break;
                default:assert(false);
                }
                out[c]=unit01(unit01(y)*float(1u<<(rgb?e.rgbScale:e.alphaScale)));
            }
            previous=out;buffer=next;
            if(n<4&&(masks[0]>>n&1))std::copy_n(out.begin(),3,next.begin());
            if(n<4&&(masks[1]>>n&1))next[3]=out[3];
        }
        return previous;
    }
    // One fragment of a surface, `z` near (greater is nearer).
    void draw(const Shade& s,Picture& p,float z=1)const{
        const auto passes=[](u32 test,float a,float b){
            const unsigned f=test>>4&7;assert(f==GPU_ALWAYS||f==GPU_EQUAL||f==GPU_GREATER||f==GPU_GEQUAL);
            return !(test&1)||f==GPU_ALWAYS||(f==GPU_EQUAL?a==b:f==GPU_GREATER?a>b:a>=b);};
        if(!passes(effect.alphaTest,float(std::lround(s[3]*255)),float(effect.alphaTest>>8&255))||!passes(effect.depthTest,z,p.depth))return;
        const auto under=p.color;const auto b=effect.alphaBlend;assert(!(b&0xffff)); // GPU_BLEND_ADD
        const auto factor=[&](unsigned f,unsigned c){
            assert(f==GPU_ZERO||f==GPU_ONE||f==GPU_DST_COLOR||f==GPU_SRC_ALPHA||f==GPU_ONE_MINUS_SRC_ALPHA);
            return f==GPU_DST_COLOR?under[c]:f==GPU_SRC_ALPHA?s[3]:f==GPU_ONE_MINUS_SRC_ALPHA?1-s[3]:float(f);};
        for(unsigned c=0;c<4;++c)if(effect.depthTest>>(8+c)&1)
            p.color[c]=std::clamp(s[c]*factor(b>>(c<3?16:24)&15,c)+under[c]*factor(b>>(c<3?20:28)&15,c),0.f,1.f);
        if(effect.depthTest>>12&1)p.depth=z;
    }
    bool operator==(const SeenDraw& o)const{
        if(masks!=o.masks||bufferColor!=o.bufferColor||shader!=o.shader||std::memcmp(&effect,&o.effect,sizeof effect))return false;
        for(unsigned n=0;n<6;++n){const auto& a=env[n];const auto& b=o.env[n];
            if(a.srcRgb!=b.srcRgb||a.srcAlpha!=b.srcAlpha||a.rgbOp!=b.rgbOp||a.alphaOp!=b.alphaOp||a.color!=b.color||a.rgb!=b.rgb||a.alpha!=b.alpha||
               a.rgbScale!=b.rgbScale||a.alphaScale!=b.alphaScale)return false;}
        // Row 63 names the units whose coordinate the program transforms; it
        // reads no row of the others (the fog ramp's), and none is sent.
        for(unsigned n=0;n<3;++n)if(reads(n)&&(unit[n].data!=o.unit[n].data||unit[n].param!=o.unit[n].param||
            (rows[63][n]&&(rows[57+2*n]!=o.rows[57+2*n]||rows[58+2*n]!=o.rows[58+2*n]))))return false;
        return rows[63]==o.rows[63];
    }
};
void shapeDissolves(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    namespace p=nativePacketFixture;constexpr unsigned kinds=5;const LinearImages addresses;
    // The scabbard, the Ordon and Master Sword blades, an eyeball, and a
    // material that adds a register below zero to its image.
    const std::array<unsigned,kinds> ids{53,59,61,67,71},masks{1,3,3,7,1};
    FogParameters environment;environment.perDraw=true;std::array<PartBinding,kinds> parts{};std::array<unsigned,kinds> owner{};
    for(unsigned k=0;k<kinds;++k){parts[k].mesh=3;parts[k].material=ids[k];parts[k].uniformSlot=owner[k]=k;parts[k].samplerMask=std::uint8_t(masks[k]);
        parts[k].samplers[0].wrapS=Wrap::mirror;}
    auto resident=std::make_unique<Model>();assert(resident->load(r,geometry,fragments,pixels,parts,&environment));
    static bool fogged;fogged=false;constexpr u32 fogColor=0xff7f3f1f;
    const GameUniformProducer produce=+[](const void*,unsigned k,DrawUniforms& u,void*)noexcept{
        u=uniforms();u.palette.count=3;for(unsigned b=0;b<3;++b)u.palette.position[3*b+2][3]=-30000;
        auto& m=u.material;m.suppliedMask=255;m.colors={0xff102030,0xff0a0a0a,0xffffffff,0xffc0a080,0xff080808,0xff505050,0xffffffff,0xffffffff};
        m.registers={-30,20,-5,255};
        if(k==4){m.colors[0]=0xff000000;m.registers={-20,-40,-63,255};m.belowZero=1;}
        for(unsigned n=0;n<3;++n){u.uvTransforms[n].source=n;u.uvTransforms[n].rows[0][2]=.125f*float(1+n+k);}
        u.linearFog={k!=2,k!=2&&fogged,0,60000,fogColor};return true;
    };
    int identity{},plainIdentity{};auto& bridge=game::bindings();
    assert(bridge.bind(&identity,*resident,owner,produce,nullptr)&&bridge.bind(&plainIdentity,*resident,owner,produce,nullptr));
    // The game's data after its load: the stage is there, switched off, with
    // one matrix for all the materials.
    p::J3DTexMtx warp,own;std::array<p::J3DMaterial,kinds> materials;std::array<p::J3DShape,kinds> shape{};
    for(unsigned k=0;k<kinds;++k){auto& m=materials[k];m.index=k;m.tev.stages=2;m.tev.orders[0].map=m.tev.orders[1].map=0;m.tev.orders[2].map=3;
        m.coordinates.count=1;m.coordinates.matrices[0]=&own;m.coordinates.matrices[1]=&warp;shape[k]={k,&m};}
    p::J3DModelData data,plain;data.materials=materials;p::J3DModel link{&identity},other{&plainIdentity};link.data=&data;other.data=&plain;
    std::array<p::J3DShapePacket,kinds> packet{},otherPacket{};
    for(unsigned k=0;k<kinds;++k){packet[k].model=&link;packet[k].shape=&shape[k];otherPacket[k].model=&other;otherPacket[k].shape=&shape[k];}
    // Images as warp_tex.bti: a header, then IA4 texels in tiles of 8x4.
    struct Image {alignas(4) std::array<std::uint8_t,32+32*32> bytes{};
        Image(unsigned format,unsigned side,unsigned seed){
            bytes[0]=std::uint8_t(format);bytes[1]=1;bytes[3]=bytes[5]=std::uint8_t(side);bytes[6]=1;bytes[20]=bytes[21]=1;bytes[24]=1;bytes[31]=32;
            std::mt19937 random(seed);for(std::size_t n=32;n<bytes.size();++n)bytes[n]=std::uint8_t(random());}
        std::uint8_t at(unsigned x,unsigned y)const{return bytes[32+32*(y/4*4+x/8)+8*(y%4)+x%8];}};
    Image image(2,32,5),later(2,32,6),narrow(2,24,7),unknown(12,32,8);
    // The two issues of a shape: at once, and recorded for the second core,
    // there also with the vertices of a face the game deforms before it.
    static std::vector<std::vector<std::uint32_t>> records;static C3D_RenderTarget* drawOn{};static std::vector<SeenDraw> seen;drawOn=&surface;records.clear();
    static const auto run=+[]{for(auto& w:records){const char* e=game::runQueued(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
    game::setDrawQueue(+[](const void* record,std::size_t bytes){
        std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;},run);
    nativeMock::seen=+[]{seen.push_back(SeenDraw());};
    enum Way {direct,queued,deformed};const std::array<float,3> rest{};
    const auto frame=[&](Way way,auto issue){
        p::queueOn=way!=direct;link.mDeformData=way==deformed?&rest:nullptr;link.arrays=way==deformed?DeformedArrays{rest.data(),nullptr,1,0}:DeformedArrays{};
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);seen.clear();
        issue();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();p::queueOn=false;return std::move(seen);
    };
    const auto drawn=[&](p::J3DShapePacket& q){p::J3DMatPacket{&q}.draw();};
    const auto one=[&](unsigned k,Way way=direct){return frame(way,[&]{drawn(packet[k]);});};
    const auto on=[&](void* resource){p::warpImage=resource;p::dRes_info_c::onWarpMaterial(&data);};const auto off=[&]{p::dRes_info_c::offWarpMaterial(&data);};
    // As setWarpSRT leaves it (Q = 1), then with a Q of its own.
    const auto matrix=[&](float scroll,bool perspective){
        const p::Mtx m{{.004f,.001f,-.003f,scroll},{-.0005f,.005f,.002f,.4f},{perspective?.001f:0.f,0,perspective?-.002f:0.f,1.5f}};
        std::memcpy(warp.m,m,sizeof m);if(!perspective)warp.m[2][3]=1;
        std::array<Row,3> rows;for(unsigned c=0;c<4;++c){rows[0][c]=warp.m[0][c];rows[1][c]=warp.m[2][c]-warp.m[1][c];rows[2][c]=warp.m[2][c];}
        return rows;
    };
    std::array<SeenDraw,kinds> whole,misty;std::array<std::array<void*,3>,kinds> images{};
    for(unsigned k=0;k<kinds;++k){
        fogged=false;auto a=one(k);fogged=true;auto b=one(k);assert(a.size()==1&&b.size()==1);whole[k]=a[0];misty[k]=b[0];
        for(unsigned n=0;n<3;++n)if(masks[k]>>n&1){images[k][n]=whole[k].unit[n].data;assert(whole[k].reads(n)&&images[k][n]);}
    }
    void* const ramp=misty[0].unit[2].data;assert(misty[0].reads(2)&&ramp);
    std::mt19937 random(82);std::uniform_real_distribution<float> any(0,1);unsigned long long fragmentsSeen=0,left=0;
    const auto shade=[&]{return Shade{any(random),any(random),any(random),any(random)};};
    // The draws of shape `k` against the original's one: TEXC x CPREV, TEXA x
    // APREV, drawn above 128, then the fog.
    const auto original=[&](unsigned k,const std::vector<SeenDraw>& draws,bool fog,bool colour){
        const bool constant=masks[k]==3,alphaFog=masks[k]==7;fog=fog&&k!=2;
        if(fog&&constant)assert(draws[0].env[5].color==((fogColor&0xffffffu)|128u<<24)); // Half way at 30000 of 60000.
        for(unsigned n=0;n<4000;++n,++fragmentsSeen){
            std::array<Shade,3> t{shade(),shade(),shade()};Shade w=shade(),primary=shade();const auto back=shade();const float f=fog?constant?128/255.f:any(random):0;
            if(n<300){for(auto& x:t)x[3]=1;primary[3]=1;w[3]=float(n%100+80)/255;} // Around the test's 128.
            const auto m=whole[k].combine(t,primary);const bool stays=std::lround(m[3]*w[3]*255)>128;left+=stays;
            Shade want=back;
            if(stays&&colour)for(unsigned c=0;c<3;++c){
                const auto mist=[&](float x){return float(fogColor>>(8*c)&255)/255*f+x*(1-f);};
                want[c]=alphaFog?mist(m[c])*w[c]:mist(m[c]*w[c]);}
            Picture got{back,0};
            for(const auto& d:draws){
                std::array<Shade,3> texel{};
                for(unsigned u=0;u<3;++u)if(d.reads(u)){const void* at=d.unit[u].data;texel[u]=at==ramp?Shade{f,f,f,f}:w;for(unsigned j=0;j<3;++j)if(at==images[k][j])texel[u]=t[j];}
                auto lit=primary;if(fog&&d.rows[81][3]==2)lit[3]=f; // Fog in the vertex alpha.
                d.draw(d.combine(texel,lit),got);
            }
            for(unsigned c=0;c<3;++c)assert(std::abs(got.color[c]-want[c])<1e-5f);
            assert(got.depth==(stays?1:0));
        }
    };
    // The units: the image projected on unit 0, the material's own images
    // each with its coordinate and sampler, on whichever unit.
    const auto units=[&](unsigned k,const SeenDraw& d,const std::array<Row,3>& rows,bool own){
        const auto& cut=d.unit[0];assert(d.reads(0)&&cut.data&&cut.data!=ramp&&d.rows[67][0]==1&&d.rows[67][1]==1);
        for(unsigned n=0;n<3;++n)assert(d.rows[64+n]==rows[n]&&cut.data!=images[k][n]);
        assert((cut.param>>28&7)==GPU_TEX_PROJECTION&&(cut.param&(GPU_TEXTURE_WRAP_S(3)|GPU_TEXTURE_WRAP_T(3)))==(GPU_TEXTURE_WRAP_S(GPU_REPEAT)|GPU_TEXTURE_WRAP_T(GPU_CLAMP_TO_EDGE)));
        assert((cut.param&(GPU_TEXTURE_MAG_FILTER(1)|GPU_TEXTURE_MIN_FILTER(1)))==(GPU_TEXTURE_MAG_FILTER(GPU_LINEAR)|GPU_TEXTURE_MIN_FILTER(GPU_LINEAR)));
        for(unsigned j=0;j<3;++j)if(own&&images[k][j]){
            unsigned at=3;for(unsigned u=1;u<3;++u)if(d.reads(u)&&d.unit[u].data==images[k][j]){assert(at==3);at=u;}
            assert(at<3&&d.unit[at].param==whole[k].unit[j].param&&d.rows[57+2*at]==whole[k].rows[57+2*j]&&d.rows[58+2*at]==whole[k].rows[58+2*j]&&d.rows[63][at]==1);
        }
    };
    bool perspective=false;std::vector<std::vector<std::uint32_t>> kept;
    for(const Way way:{direct,queued,deformed})for(const bool fog:{false,true})for(unsigned k=0;k<kinds;++k){
        fogged=fog;perspective=!perspective;const auto& before=fog?misty[k]:whole[k];
        on(&image);assert(data.getNativeDissolve()==&image&&materials[k].tev.stages==3&&materials[k].coordinates.count==2);
        const auto rows=matrix(.15f*float(k),perspective);
        // This shape, then the same one of a model that is whole. The issue
        // keeps the matrix of its tick.
        (void)game::takeDeformStatistics();
        const auto draws=frame(way,[&]{drawn(packet[k]);drawn(otherPacket[k]);if(way!=direct)(void)matrix(9,false);kept=records;});
        assert(game::takeDeformStatistics().atRest==(way==deformed?1:0));
        const bool twice=masks[k]==7;assert(draws.size()==(twice?3:2)&&draws.back()==before);
        const std::vector<SeenDraw> cut(draws.begin(),draws.end()-1);original(k,cut,fog,true);units(k,cut[0],rows,!twice);
        // Its cull, depth test, writes and blend stay the material's.
        assert(cut[0].effect.depthTest==before.effect.depthTest&&cut[0].effect.alphaBlend==before.effect.alphaBlend&&cut[0].effect.cullMode==before.effect.cullMode);
        // The joint packets' depth-only pass is cut alike; l_invisibleMat's,
        // whose alpha test is off, is whole.
        game::setShapePixel(depthTested);const auto depth=one(k,way);assert(depth.size()==1&&depth[0].effect.depthTest>>8==16);original(k,depth,false,false);
        game::setShapePixel(depthAlways);const auto invisible=one(k,way);off();const auto same=one(k,way);game::setShapePixel(ownPixels);
        assert(invisible.size()==1&&same.size()==1&&invisible[0]==same[0]);
        assert(!data.getNativeDissolve()&&materials[k].tev.stages==2&&materials[k].coordinates.count==1);
        const auto again=one(k,way);assert(again.size()==1&&again[0]==before);
        if(way==direct)continue;
        // A record cut short, or with more behind it, is refused.
        assert(kept.size()==2&&C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        auto words=kept[0];assert(words.size()*4>=sizeof(QueuedDraw)+sizeof(Dissolve)+(way==deformed?sizeof(DeformedArrays):0));
        assert(!game::runQueued(words.data(),words.size()*4,&surface)&&game::runQueued(words.data(),words.size()*4-4,&surface));
        words.push_back(0);assert(game::runQueued(words.data(),words.size()*4,&surface));
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    }
    assert(left>fragmentsSeen/20&&left<fragmentsSeen/2);
    {   // The picture lies as the original lays it: S repeats, T is clamped.
        fogged=false;on(&image);unsigned looked=0;std::uniform_real_distribution<float> place(-400,400);
        for(const bool q:{false,true}){
            matrix(.3f,q);const auto d=one(0)[0];const auto& t=d.unit[0];assert(t.fmt==GPU_LA4&&t.width==32&&t.height==32);
            const auto dot=[&](const auto& row,const std::array<float,3>& x){return row[0]*x[0]+row[1]*x[1]+row[2]*x[2]+row[3];};
            for(unsigned n=0;n<20000;++n){
                const std::array<float,3> x{place(random),place(random),place(random)};const float w=dot(warp.m[2],x);if(w<.2f)continue;
                // Texel positions, from the top left on both sides.
                const auto column=[](float s){return (s-std::floor(s))*32;};const auto line=[](float v){return std::clamp(v*32,0.f,31.99f);};
                const float gx=column(dot(warp.m[0],x)/w),gy=line(dot(warp.m[1],x)/w),q3=dot(d.rows[66],x),nx=column(dot(d.rows[64],x)/q3),ny=line(1-dot(d.rows[65],x)/q3);
                const auto edge=[](float v){return std::abs(v-std::round(v))<.01f;};if(edge(gx)||edge(gy))continue;
                assert(std::abs(gx-nx)<.01f&&std::abs(gy-ny)<.01f);
                const unsigned i=unsigned(nx),j=unsigned(ny);unsigned morton=0;for(unsigned b=0;b<3;++b)morton|=(i>>b&1)<<(2*b)|(j>>b&1)<<(2*b+1);
                const auto texel=static_cast<const std::uint8_t*>(t.data)[64*(j/8*4+i/8)+morton],source=image.at(unsigned(gx),unsigned(gy));
                assert(texel>>4==(source&15)&&(texel&15)==source>>4);++looked; // IA4 has its alpha in the high half.
            }
        }
        assert(looked>10000);off();
    }
    {   // An image the console has not packed yet: the shapes recorded before
        // it do not wait for it. One that cannot repeat, one of no known
        // format, none, or a matrix without a value: whole.
        fogged=false;matrix(0,false);
        const auto order=frame(queued,[&]{drawn(packet[1]);on(&later);assert(records.size()==1);drawn(packet[0]);assert(records.size()==2&&seen.empty());});
        assert(order.size()==2&&order[0]==whole[1]&&!(order[1]==whole[0]));off();
        for(void* bad:{static_cast<void*>(&narrow),static_cast<void*>(&unknown),static_cast<void*>(nullptr)})for(const Way way:{direct,queued}){on(bad);const auto d=one(0,way);assert(d.size()==1&&d[0]==whole[0]);off();}
        on(&image);warp.m[1][2]=std::numeric_limits<float>::quiet_NaN();const auto d=one(0);assert(d.size()==1&&d[0]==whole[0]);off();
    }
    {   // Nothing of it stays behind for what other code draws next.
        fogged=false;on(&image);matrix(0,false);DrawUniforms u;assert(produce(nullptr,0,u,nullptr));
        for(const Way way:{direct,queued}){
            const auto d=frame(way,[&]{drawn(packet[0]);run();assert(resident->drawPart(0,u));});
            assert(d.size()==2&&!(d[0]==whole[0])&&d[1]==whole[0]);
        }
        off();
    }
    nativeMock::seen=nullptr;game::setDrawQueue(nullptr,nullptr);link.mDeformData=nullptr;
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());for(const auto* i:{&image,&later,&narrow,&unknown})game::forgetFlatImage(i);
    assert(bridge.forget(&identity)&&bridge.forget(&plainIdentity)&&resident->unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS shape dissolve: %u materials (a scabbard, two blades, an eyeball, a register below zero) cut by an image as addWarpMaterial's stage and alpha test cut them, %llu fragments equal to the original's "
                "(with and without fog, at once and queued, with a deformed face, depth-only); own images keep their coordinates, the image lies as the original's, the next shape and a switched-off model are whole\n",
                kinds,fragmentsSeen);
}
}
