#pragma once
#include "native_game_packet_fixture.hpp"
#include "native_repeat_cases.hpp"
// An instance batch (J3DNativeInstances.h): the pieces of a set, models of
// one data under one light, in one record: the carrier's slot whole, then
// every other piece's matrices. With the actual game producer and the actual
// native pass: the same draws in the same order, each with the registers and
// uniform rows it has when every piece is queued on its own.
namespace {
struct InstanceFixture {
    static constexpr unsigned pieces=24;
    struct Piece {
        nativeSourceFixture::TestMatrix joints[3]{},envelope{};
        nativeSourceFixture::Buffer buffer{};nativeSourceFixture::Packet base{};
        nativeSourceFixture::J3DModel model{};
        nativePacketFixture::J3DShapePacket packets[5]{};nativePacketFixture::J3DModel entry{};
        nativePacketFixture::J3DMatPacket materials[5]{}; // One per shape, as on the disc.
    };
    nativeSourceFixture::Data data{};
    std::array<Piece,pieces> piece{};
    // Shape 0: a rigid quad with one matrix, as every plank, knot and cage
    // bar. Shape 1: six matrices, so its spot terms are each piece's own.
    // Shape 2: two slots. Shape 3: two parts on one slot. Shape 4: thirteen
    // matrices, their normals left to the vertex program.
    std::array<UniformBinding,6> table{};
    float drift{}; // Nonzero: an ambient of its own for every piece.
    unsigned whole{},matrices{};
    InstanceFixture(){
        data.flags=0x10;data.count=3; // ConcatView: the view composed at the draw.
        for(unsigned n=0;n<pieces;++n){
            auto& p=piece[n];
            for(unsigned j=0;j<4;++j){
                auto& m=j<3?p.joints[j]:p.envelope;
                for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)m[r][c]=(r==c?1.f:0.f)+.01f*float(n+1)*float(1+j+r+2*c);
                m[0][3]=float(n)*3-30;m[1][3]=float(j)*2-float(n&3);m[2][3]=-40-float(n)*5;
            }
            p.buffer.mpUserAnmMtx=p.joints;p.buffer.mpWeightEvlpMtx=&p.envelope;
            p.model.mModelData=&data;p.model.mMtxBuffer=&p.buffer;p.model.mShapePacket=&p.base;
        }
        const std::array<std::vector<std::uint16_t>,6> palettes{{{1},{1,2,3,3,1,2},{1,2,3},{3,2,1},{2,3,1},{1,2,3,3,1,2,1,2,3,3,1,2,2}}};
        table[5].independentNormals=table[5].posedNormals=true;
        for(unsigned n=0;n<table.size();++n){
            auto& b=table[n];b.mapped=true;b.material=1;b.anchor=1;b.coordinates={1,0,0};b.parameterColors=1;
            b.sceneInputs=fogInput|lightingInput;b.paletteCount=unsigned(palettes[n].size());
            for(unsigned i=0;i<b.paletteCount;++i)b.palette[i]=palettes[n][i];
        }
        auto& m=data.material;m.fog={0,2,0,60000,{1,2,3,255}};m.colors[0]={10,20,30,40};
        m.channels[0].enabled=1;m.ambient={19,17,91,255};
        m.lights[0].mColor={90,80,70,255};m.lights[0].mDistAtten={1,.1f,.2f};m.lights[0].mLightPosition={4,5,60};
        m.lights[3].mColor={0,155,12,99};m.lights[3].mLightPosition={-40,50,6};
        m.lights[3].mCosAtten={.125f,.5f,.25f};m.lights[3].mLightDirection={-.6f,.8f,0};
    }
    static inline InstanceFixture* own{}; // For a producer without a `user`, as a game model's.
    static bool produce(const void* instance,unsigned slot,DrawUniforms& u,void* user) noexcept {
        auto& f=user?*static_cast<InstanceFixture*>(user):*own;
        ++(matricesOnly?f.matrices:f.whole);
        if(!nativeSourceFixture::nativeGameParameters(instance,f.table[slot],u,nullptr))return false;
        if(f.drift&&!matricesOnly)
            for(unsigned n=0;n<pieces;++n)if(&f.piece[n].model==(posedInstance?posedInstance:instance))u.ambient[1]=f.drift*float(1+n);
        return true;
    }
};
// packWithQuad's quad with one of its triangles left where a pixel is `size` wide.
std::vector<std::byte> levelsOfQuad(float size){
    std::vector<std::byte> out(128);
    const std::array<std::uint32_t,5> row{50,4,6,64,64};const std::array<std::uint16_t,3> list{0,1,2};
    const LevelRun head{.pictures=1,.casters=0,.bones=1,.together=1,.reach=0};const Level level{size,48,3};const BoneBox box{{.5f,.5f,0},{.5f,.5f,0}};
    std::array<std::uint32_t,8> top{0,0,1,128,1,0,0,0};std::memcpy(top.data(),"DUSKLV01",8);
    std::memcpy(out.data()+32,row.data(),sizeof row);std::memcpy(out.data()+64,&head,sizeof head);std::memcpy(out.data()+72,&level,sizeof level);
    std::memcpy(out.data()+84,&box,sizeof box);std::memcpy(out.data()+112,list.data(),sizeof list);
    top[7]=crc32(std::as_bytes(std::span(top)).first(28),std::span<const std::byte>(out).subspan(32));std::memcpy(out.data(),top.data(),sizeof top);
    return out;
}
void instanceBatches(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    namespace p=nativePacketFixture;
    auto fixture=std::make_unique<InstanceFixture>();auto& f=*fixture;constexpr unsigned n=InstanceFixture::pieces;
    MeshView three,seventeen;assert(geometry.mesh(3,three)==PackError::none&&geometry.mesh(17,seventeen)==PackError::none);
    const auto bytes=packWithQuad({three,seventeen});MeshPack meshes;assert(MeshPack::open(bytes,meshes)==PackError::none);
    FogParameters environment;environment.perDraw=true;
    std::array<PartBinding,7> parts{};const std::array<unsigned,7> shapes{0,1,2,2,3,3,4};
    for(unsigned k=0;k<parts.size();++k){
        parts[k].mesh=k%6==0?50:k==4?17:3;parts[k].material=41;parts[k].samplerMask=1;parts[k].uniformSlot=k<5?k:k-1;}
    auto model=std::make_unique<Model>();assert(model->load(r,meshes,fragments,pixels,parts,&environment));
    std::array<const void*,n-1> others;std::array<p::J3DModel*,n> set;
    std::array<p::J3DMaterial,5> own{{{0},{1},{2},{3},{4}}};std::array<p::J3DShape,5> shape{{{0,&own[0]},{1,&own[1]},{2,&own[2]},{3,&own[3]},{4,&own[4]}}};p::Mtx mirrored{{-1,0,0,4},{0,1,0,2},{0,0,1,-3}};
    for(unsigned i=0;i<n;++i){
        auto& piece=f.piece[i];
        assert(game::bindings().bind(&piece.model,*model,shapes,InstanceFixture::produce,&f,f.table.data()));
        piece.entry.identity=&piece.model;piece.entry.packets=piece.packets;piece.entry.materials=piece.materials;set[i]=&piece.entry;
        for(unsigned s=0;s<5;++s){auto& packet=piece.packets[s];packet.model=&piece.entry;packet.shape=&shape[s];packet.posedOn=&piece.base.base;}
        if(i<n-1)others[n-2-i]=&piece.model;
    }
    for(unsigned r0=0;r0<3;++r0)p::j3dSys.view[r0][r0]=1;
    const p::J3DNativeInstances batch{set.data(),n};
    static std::vector<std::vector<std::uint32_t>> records;static bool accept=true;static C3D_RenderTarget* drawOn{};static const char* refusedText{};
    drawOn=&surface;
    static const auto drain=+[]{
        for(auto& w:records)if(const char* e=game::runQueued(w.data(),w.size()*4,drawOn))refusedText=e;
        records.clear();
    };
    game::setDrawQueue(+[](const void* record,std::size_t size){
        if(!accept)return false;
        std::vector<std::uint32_t> words(size/4);std::memcpy(words.data(),record,size);records.push_back(std::move(words));return true;
    },drain);
    auto& trial=shape_material::trial;
    struct Built {std::vector<std::vector<std::uint32_t>> records;std::vector<unsigned long long> hashes;std::size_t bytes{};shape_material::Trial counts;
                  unsigned whole{},matrices{};p::J3DNativeInstanceStats stats{};};
    // One frame of `issue`, drawn when the queue runs.
    const auto frame=[&](unsigned mode,auto issue){
        trial={};trial.mode=mode;records.clear();f.whole=f.matrices=0;p::instanceStats={};refusedText=nullptr;Built out;
        for(auto& piece:f.piece)for(auto& packet:piece.packets)packet.setBaseMtxPtr(nullptr);
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        auto& reader=nativeMock::c3d::reader;const auto first=reader.hashes.size();
        issue();
        out.records=records;
        // Without the number of the pass, which every pass has its own.
        static_assert(offsetof(QueuedDraw,instance)+4==offsetof(QueuedDraw,revision)); // No padding there.
        for(auto& w:out.records){out.bytes+=w.size()*4;w[offsetof(QueuedHead,pass)/4]=0;}
        drain();if(refusedText){std::puts(refusedText);assert(false);}
        out.hashes.assign(reader.hashes.begin()+std::ptrdiff_t(first),reader.hashes.end());
        assert(!matricesOnly&&!posedInstance&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        out.counts=trial;out.whole=f.whole;out.matrices=f.matrices;out.stats=p::instanceStats;return out;
    };
    // The entries' own packets, the last entered first, or the carrier's.
    const auto entered=[&](unsigned s,p::Mtx* base,bool together){
        for(unsigned i=0;i<n;++i){
            auto& packet=f.piece[i].packets[s];packet.next=i&&!together?&f.piece[i-1].packets[s]:nullptr;
            if(!together||i==n-1)packet.setBaseMtxPtr(base); // The others had no viewCalc.
        }
        // The material values the carrier's entry kept (J3DNativeValues.h)
        // are those of the whole set, on whichever way it is drawn.
        for(auto& piece:f.piece)piece.materials[s]={};
        auto& carrier=f.piece[n-1].materials[s];static const int kept{};carrier.mNativeValues=&kept;carrier.mNativeValuesPicture=7;carrier.mNativePattern=9;
        p::instanceCarrier=together?set[n-1]:nullptr;p::instanceBatch=&batch;p::queueOn=true;
        p::J3DMatPacket material{&f.piece[n-1].packets[s]};material.draw();
        assert(p::j3dSys.model==(together?set[n-1]:set[0]));
        for(unsigned i=0;i<n-1;++i){auto& m=f.piece[i].materials[s];assert((m.mNativeValues==&kept&&m.mNativeValuesPicture==7&&m.mNativePattern==9)==together);}
        p::instanceCarrier=nullptr;p::queueOn=false;
    };
    const auto scene=[&]{return &p::j3dSys.view;};
    std::size_t pieceBytes=0,batchBytes=0,draws=0;
    for(unsigned s:{0u,1u,3u,4u})for(p::Mtx* base:{scene(),&mirrored}){
        (void)frame(1,[&]{entered(s,base,false);}); // The same register file before the runs compared.
        const auto apart=frame(1,[&]{entered(s,base,false);}),one=frame(1,[&]{entered(s,base,true);}),both=frame(2,[&]{entered(s,base,true);});
        assert(apart.records.size()==n&&apart.whole==n&&!apart.matrices&&!apart.stats.draws&&!apart.stats.alone);
        assert(one.records.size()==1&&one.whole==1&&one.matrices==n-1&&one.stats.draws==1&&one.stats.instances==n&&!one.stats.alone);
        assert(!one.hashes.empty()&&one.hashes==apart.hashes&&one.hashes==both.hashes);
        assert(both.records==one.records&&both.counts.verified==n-1&&both.counts.hits==n-1&&!both.counts.mismatch);
        // The pieces really differ: no two draws of a shape alike.
        auto sorted=one.hashes;std::sort(sorted.begin(),sorted.end());assert(std::adjacent_find(sorted.begin(),sorted.end())==sorted.end());
        QueuedDraw head;std::memcpy(&head,one.records[0].data(),sizeof head);assert(head.copies==n-1&&head.slots==1&&head.parts==(s==3?2:1));
        pieceBytes+=apart.bytes;batchBytes+=one.bytes;draws+=one.hashes.size();
        {   // The verify mode counts pieces whose other parameters differ.
            f.drift=.01f;const auto wrong=frame(2,[&]{entered(s,base,true);});f.drift=0;
            assert(wrong.counts.verified==n-1&&wrong.counts.mismatch==n-1);
        }
    }
    const auto alone=[&](unsigned s,const char* why,unsigned recordCount){
        (void)frame(1,[&]{entered(s,scene(),false);});
        const auto apart=frame(1,[&]{entered(s,scene(),false);}),one=frame(1,[&]{entered(s,scene(),true);});
        assert(one.hashes==apart.hashes&&one.records==apart.records&&one.records.size()==recordCount);
        assert(!one.stats.draws&&one.stats.alone==n&&!std::strcmp(one.stats.why,why));
        return one;
    };
    // Each piece on its own: a shape of two slots, a caster among them (its
    // slot in its own record), a piece the queue cannot take (drawn here).
    (void)alone(2,"not queued",n);
    f.piece[5].entry.mNativeShadowSlot=3;
    const auto casters=alone(0,"shadow caster",n);f.piece[5].entry.mNativeShadowSlot=0;
    for(unsigned i=0;i<n;++i){QueuedDraw head;std::memcpy(&head,casters.records[i].data(),sizeof head);assert(head.casterSlot==(i==n-1-5?3:0)&&!head.copies);}
    accept=false;(void)alone(0,"not queued",0);accept=true;
    {   // A piece that cannot be posed is left out on its own, as before.
        f.piece[7].model.mMtxBuffer=nullptr;p::g_j3dNativeRefusalLine=0;
        const auto before=game::frameCounters().omitted;unsigned left=0;
        const auto one=frame(1,[&]{p::g_j3dNativeRefusalLine=1;entered(0,scene(),true);left=game::frameCounters().omitted-before;});
        f.piece[7].model.mMtxBuffer=&f.piece[7].buffer;
        assert(left==1&&one.records.size()==n-1&&one.stats.alone==n&&!one.stats.draws);
    }
    {   // Records a queue could never hold: copies cut short, bytes after the
        // last, copies of a shape with more slots, a copy without a palette.
        const auto one=frame(1,[&]{entered(0,scene(),true);}),two=frame(1,[&]{entered(2,scene(),false);});
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        const auto refused=[&](auto change,const std::vector<std::uint32_t>* from=nullptr){
            auto words=from?*from:one.records[0];QueuedDraw head;std::memcpy(&head,words.data(),sizeof head);
            change(head,words);std::memcpy(words.data(),&head,sizeof head);
            return game::runQueued(words.data(),words.size()*4,&surface)!=nullptr;
        };
        assert(!refused([](QueuedDraw&,auto&){}));
        assert(refused([](QueuedDraw&,auto& w){w.pop_back();}));
        assert(refused([](QueuedDraw&,auto& w){w.push_back(0);}));
        assert(refused([](QueuedDraw& h,auto&){--h.copies;}));
        assert(refused([](QueuedDraw& h,auto&){++h.copies;}));
        assert(refused([](QueuedDraw& h,auto&){h.copies=0;}));
        assert(refused([](QueuedDraw&,auto& w){w[w.size()-25]=0;})); // The last copy's matrix count.
        assert(refused([](QueuedDraw&,auto& w){w[w.size()-25]=9;}));
        assert(!refused([](QueuedDraw&,auto&){},&two.records[0]));
        // A number and its first slot's matrices once more: right for a copy but for the slots.
        DrawUniforms first;packed::Dirty dirty;std::array<std::uint32_t,packed::maxMatrixBytes/4> again{};
        const auto body=std::as_bytes(std::span(two.records[0])).subspan(sizeof(QueuedDraw));
        assert(packed::unpack(body.data(),body.size(),first,dirty));
        const auto words=packed::packMatrices(first,std::as_writable_bytes(std::span(again)).data(),sizeof again)/4;assert(words);
        assert(refused([&](QueuedDraw& h,auto& w){h.copies=1;w.push_back(1);w.insert(w.end(),again.begin(),again.begin()+std::ptrdiff_t(words));},&two.records[0]));
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    }
    unsigned few=0;
    {   // Each piece takes its own list: the quad keeps one triangle from a pixel on
        // that some of them have. As on its own, and by its own number.
        const auto map=levelsOfQuad(.14f);LevelMap levels;assert(LevelMap::open(map,levels)==PackError::none);
        const auto bound=[&](void* user,bool load){
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
            for(auto& piece:f.piece)assert(game::bindings().forget(&piece.model));
            if(load)assert(model->unload()&&model->load(r,meshes,fragments,pixels,parts,&environment,nullptr,nullptr,nullptr,false,&levels));
            for(auto& piece:f.piece)assert(game::bindings().bind(&piece.model,*model,shapes,InstanceFixture::produce,user,f.table.data()));
            assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        };
        const auto seen=[&](unsigned s,bool together){
            return frame(1,[&]{
                const Matrix perspective{Row{1.2f,0,0,0},Row{0,2,0,0},Row{0,0,-1,-2},Row{0,0,-1,0}};
                assert(game::publishCamera(&surface,perspective,{608,448,0,0,608,448,0,1})&&game::target(&surface));
                entered(s,scene(),together);nativeMock::traceDraws=true;nativeMock::traceSize=0;
            });
        };
        const auto lists=[&]{std::vector<unsigned> out;for(unsigned i=0;i<nativeMock::traceSize;++i)out.push_back(nativeMock::drawTrace[i].count);nativeMock::traceDraws=false;return out;};
        // One whose place its producer's `user` brings may be in many places, and
        // one the game deforms is not as it was judged: whole.
        const auto whole=[&](bool together){(void)seen(0,together);assert(lists()==std::vector<unsigned>(n,6));};
        bound(&f,true);whole(false);whole(true);
        InstanceFixture::own=&f;bound(nullptr,false);
        const float rest[3]{};game::bindings().setDeformed({rest,nullptr,1,0});whole(false);
        game::bindings().setDeformed({});assert(game::takeDeformStatistics().atRest==n);
        for(unsigned s:{0u,4u}){
            (void)seen(s,false);(void)lists();
            const auto apart=seen(s,false);const auto own=lists();
            const auto one=seen(s,true);assert(lists()==own&&own.size()==n&&one.records.size()==1&&one.hashes==apart.hashes);
            const auto some=unsigned(std::count(own.begin(),own.end(),3u));few+=some;
            assert(some>3&&some<n-3&&some+std::count(own.begin(),own.end(),6u)==n);
        }
    }
    trial={};game::setDrawQueue(nullptr,nullptr);
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
    for(auto& piece:f.piece)assert(game::bindings().forget(&piece.model));
    assert(model->unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS instance batches: %u pieces of a set in one record through the actual native pass, %zu draws in the same order with the same registers and uniform rows as each piece queued on its own "
                "(scene and mirrored views, own spot terms, two parts on a slot, thirteen matrices without normal rows); %zu bytes of records against %zu; two slots, a shadow caster, a refused push and a piece that cannot be posed fall back piece by piece; "
                "verify mode %u compared a set, none different, wrong producers counted, malformed records refused; %u of %u pieces small enough for a list of fewer triangles, the same ones either way, none of a loose shape or a deformed model\n",
                n,draws,batchBytes,pieceBytes,n-1,few,2*n);
}
}
