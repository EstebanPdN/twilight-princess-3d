#pragma once
#include "native_game_source_fixture.hpp"
// The models of one data share its materials; each is painted with what its
// own entry found in them (J3DNativeValues.h). With the actual entryIn of
// J3DJoint.cpp, the actual producer of J3DModel.cpp and the native blocks of
// the two light functions of d_kankyo.cpp.
namespace {
void modelValues(C3D_RenderTarget& surface){
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface); // The producer's camera.
    namespace s=nativeSourceFixture;
    constexpr unsigned pieces=3;
    auto& store=s::j3dNativeValues;store.begin();
    struct Piece {
        s::TestMatrix joints[3]{},envelope{};s::Buffer buffer{};s::Packet packets[2]{};s::J3DModel model{};
        s::dKy_tevstr_c record{};s::MaterialInput::Animation animation{};
    };
    s::TestMatrix view{{1,0,0,0},{0,1,0,0},{0,0,1,-50}};
    // A data of two materials and the models made of it, as entryModelData leaves them.
    struct Set {
        s::Data data{};std::array<Piece,pieces> piece{};s::J3DJoint joint{};
        Set(s::TestMatrix& view){
            data.flags=0x10;data.count=3;data.materials=2;data.second.index=1;data.material.next=&data.second;joint.mMesh=&data.material;
            for(auto* m:{&data.material,&data.second}){
                m->channels[0].enabled=1;m->channels[0].source=m->channels[1].source=0;m->coord[0].selector=30;m->fog.mType=2;m->fog.mEndZ=1000;
                for(unsigned r=0;r<2;++r)m->matrices[0].m[r][r]=1;
            }
            for(unsigned n=0;n<pieces;++n){
                auto& p=piece[n];
                for(auto* m:{&p.joints[0],&p.joints[1],&p.joints[2],&p.envelope}){for(unsigned r=0;r<3;++r)(*m)[r][r]=1;(*m)[0][3]=float(n)*5+1;}
                p.buffer.mpUserAnmMtx=p.joints;p.buffer.mpWeightEvlpMtx=&p.envelope;p.packets[0].base=p.packets[1].base=&view;
                p.model.mModelData=&data;p.model.mMtxBuffer=&p.buffer;p.model.mShapePacket=p.packets;
                p.model.matPackets[0].material=&data.material;p.model.matPackets[1].material=&data.second;
            }
        }
        // An actor's draw: its values into the shared materials, then the entry.
        void values(unsigned n,int red){
            auto& p=piece[n];int c=red;
            for(auto* m:{&data.material,&data.second}){
                m->ambient={c++,20,30,255};m->materialColor={c++,1,2,c++};m->fog.mStartZ=float(c++);m->fog.mEndZ=float(60000+c++);m->fog.mColor={c++,2,3,255};
                for(auto& color:m->colors)color={c++,3,4,5};
            }
            s::settingTevStruct(red,&p.record);s::setLightTevColorType_MAJI(&data,&p.record);
        }
        void enter(unsigned n){s::j3dSys.model=&piece[n].model;joint.entryIn();}
        void draw(unsigned n,int red){values(n,red);enter(n);}
        // All the painter hands to the renderer for one of its materials.
        std::vector<std::byte> shown(unsigned n,unsigned material=1){
            UniformBinding b{};b.mapped=true;b.material=material;b.anchor=1;b.paletteCount=1;b.palette[0]=1;b.coordinates={1,0,0};
            b.sceneInputs=lightingInput|fogInput;b.parameterColors=255;
            DrawUniforms u;std::memcpy(static_cast<void*>(&u),&packed::defaults(),sizeof u); // Its padding too.
            assert(s::nativeGameParameters(&piece[n].model,b,u,nullptr)&&u.pointCount==1&&u.linearFog.enabled);
            std::vector<std::byte> out(packed::maxBytes);out.resize(packed::pack(u,out.data(),out.size()));assert(!out.empty());return out;
        }
        std::array<std::vector<std::byte>,2> both(unsigned n){return {shown(n,1),shown(n,2)};}
    };
    unsigned compared=0;
    {   // The first picture with a second model is right, and the ones after it.
        auto set=std::make_unique<Set>(view);auto& f=*set;
        // Alone: the shared material, nothing kept.
        store.begin();f.data.countNativeModel();const auto before=store.kept;f.draw(0,10);
        const auto alone=f.both(0);assert(store.kept==before&&!store.of(f.piece[0].model.getMatPacket(0)));
        f.data.countNativeModel();f.data.countNativeModel();
        std::array<std::array<std::vector<std::byte>,2>,pieces> own;
        for(unsigned picture=0;picture<4;++picture){
            store.begin();for(auto& p:f.piece)assert(!store.of(p.model.getMatPacket(0))); // The last picture's are over.
            const auto kept=store.kept;
            for(unsigned k=0;k<pieces;++k){
                const unsigned n=picture&1?pieces-1-k:k;
                f.draw(n,int(10+picture+60*n));own[n]=f.both(n); // The material still holds them: the original's own list.
            }
            assert(store.kept==kept+pieces*2);
            if(!picture)assert(own[0]==alone); // Kept or not, one model alone is the same.
            for(unsigned n=0;n<pieces;++n){
                assert(f.both(n)==own[n]);compared+=2;
                for(unsigned m=0;m<n;++m)assert(own[m][0]!=own[n][0]&&own[m][1]!=own[n][1]);
            }
            // The light is copied: its record serves another model meanwhile.
            for(auto& p:f.piece)p.record.light.mColor={99,98,97,255};
            for(unsigned n=0;n<pieces;++n)assert(f.both(n)==own[n]);
        }
        // An empty light slot stays empty, a black one gives no light.
        f.data.material.channels[0].mask=2;f.data.material.lights[1].mColor={0,0,0,0};
        store.begin();f.enter(0);UniformBinding b{};b.mapped=true;b.material=1;b.anchor=1;b.paletteCount=1;b.palette[0]=1;b.sceneInputs=lightingInput;
        DrawUniforms u{};assert(s::nativeGameParameters(&f.piece[0].model,b,u,nullptr)&&u.lit&&!u.pointCount);
    }
    {   // Each model's animation writes its frame in calc, before the list.
        auto set=std::make_unique<Set>(view);auto& f=*set;for(unsigned n=0;n<pieces;++n)f.data.countNativeModel();
        store.begin();std::array<std::vector<std::byte>,pieces> own;
        for(unsigned n=0;n<pieces;++n){
            f.piece[n].animation.red=int(50+n);f.data.material.animation=&f.piece[n].animation;f.draw(n,7);own[n]=f.shown(n);}
        for(unsigned n=0;n<pieces;++n)assert(f.shown(n)==own[n]);
        assert(own[0]!=own[1]&&own[1]!=own[2]);
    }
    {   // Texture matrices: calc leaves each model's own in the material. A
        // model with lists of its own, or whose differed lists hold matrices,
        // shows its own; any other the shared material's.
        auto set=std::make_unique<Set>(view);auto& f=*set;for(unsigned n=0;n<pieces;++n)f.data.countNativeModel();
        for(unsigned kind=0;kind<4;++kind){
            for(auto& p:f.piece){
                p.model.flags=kind==0?0:kind==3?s::J3DMdlFlag_UseSharedDL:s::J3DMdlFlag_DifferedDLBuffer;p.model.mDiffFlag=kind==2?0x100:0;}
            store.begin();for(unsigned n=0;n<pieces;++n)f.draw(n,5);
            const auto offset=[&](unsigned n){
                UniformBinding b{};b.mapped=true;b.material=1;b.anchor=1;b.paletteCount=1;b.palette[0]=1;b.coordinates={1,0,0};
                DrawUniforms u{};assert(s::nativeGameParameters(&f.piece[n].model,b,u,nullptr));return u.uvTransforms[0].rows[0][2];};
            for(unsigned n=0;n<pieces;++n)assert(offset(n)==float(kind==0||kind==2?n*5+1:(pieces-1)*5+1));
        }
    }
    {   // A colour taken back after the entry (a bomb's red blink), one model alone.
        auto set=std::make_unique<Set>(view);auto& f=*set;f.data.countNativeModel();
        store.begin();f.values(0,200);f.data.keepNativeValues();f.enter(0);const auto lit=f.shown(0);
        for(auto& color:f.data.material.colors)color={};
        assert(f.shown(0)==lit);
        f.data.countNativeModel();assert(f.data.keepsNativeValues());
    }
    {   // One tevStr for two datas in one picture (a platform and its chains):
        // from the second picture on the first model keeps its own light. A
        // record set once in a picture never asks for it.
        auto platform=std::make_unique<Set>(view),chain=std::make_unique<Set>(view);
        for(auto* f:{platform.get(),chain.get()})f->data.countNativeModel();
        s::dKy_tevstr_c record{};auto& serial=s::J3DModel::sNativePaintSerial;const auto start=serial;
        const auto draw=[&](Set& f,int red){
            for(auto* m:{&f.data.material,&f.data.second})for(auto& color:m->colors)color={red,1,1,1};
            s::settingTevStruct(red,&record);s::setLightTevColorType_MAJI(&f.data,&record);f.enter(0);return f.shown(0);};
        for(unsigned picture=0;picture<300;++picture){++serial;store.begin();(void)draw(*platform,30);}
        assert(!platform->data.keepsNativeValues());
        for(unsigned picture=0;picture<3;++picture){
            ++serial;store.begin();const auto a=draw(*platform,30),b=draw(*chain,90);
            assert(a!=b&&platform->data.keepsNativeValues()==(picture>0)&&chain->shown(0)==b);
            assert((platform->shown(0)==a)==(picture>0));
        }
        serial=start;
    }
    {   // Without room a model shows the shared material and is counted.
        auto set=std::make_unique<Set>(view);auto& f=*set;f.data.countNativeModel();f.data.countNativeModel();
        store.begin();const auto full=store.full;unsigned entered=0;
        while(store.full==full){f.draw(0,10);assert(++entered<2000);}
        f.draw(1,90);const auto last=f.shown(1);
        assert(!store.of(f.piece[1].model.getMatPacket(0))&&store.full>full+1&&f.shown(1)==last);
        f.values(2,40);assert(f.shown(1)!=last); // The shared material's, whatever it holds.
        store.begin();assert(store.most>s::J3DNativeValueStore::capacity*9/10&&store.most<=s::J3DNativeValueStore::capacity);
        const auto left=store.full;f.draw(1,90);f.values(2,40);assert(f.shown(1)==last&&store.full==left);
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    {   // A/B "sharedvalues", B: the last model's values for all, as before.
        auto set=std::make_unique<Set>(view);auto& f=*set;f.data.countNativeModel();f.data.countNativeModel();
        store.off=true;store.begin();f.draw(0,10);const auto own=f.shown(0);f.draw(1,90);assert(f.shown(0)!=own);
        store.off=false;store.begin();f.draw(0,10);f.draw(1,90);assert(f.shown(0)==own);
    }
#endif
    store.begin();s::j3dSys.model=nullptr;assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS model values: %u materials of models of one data shown as their own entry left them from the first picture with a second model on, through the actual entryIn and producer "
                "(colours, ambient, light contents, fog, animation, matrices by the lists' kind); a model alone keeps nothing unless its actor takes a value back or its light record is set again; a full store is counted\n",
                compared);
}
}
