#pragma once
#include "native_game_source_fixture.hpp"
// A slot that repeats the material of the slot before it travels as its
// matrices alone (UniformBinding::repeats, GameDraw::prepareQueued). With the
// actual game producer: everything a draw reads, and every register and
// uniform row at every draw, as when each slot is sent whole.
namespace {
// `meshes` and one rigid quad (id 50) as a pack (pack.cpp MeshPack::open).
std::vector<std::byte> packWithQuad(const std::vector<MeshView>& meshes){
    std::array<Vertex,4> v{};const std::array<std::uint16_t,6> ix{0,1,2,2,1,3};
    for(unsigned n=0;n<4;++n){v[n].position={float(n&1),float(n>>1),0};v[n].normal={0,0,1};v[n].color={255,255,255,255};v[n].weights={255,0,0,0};}
    std::vector<MeshView> all=meshes;all.push_back({50,std::as_bytes(std::span(v)),std::as_bytes(std::span(ix)),{},0});
    std::vector<std::uint32_t> table;std::vector<std::byte> body;const std::size_t start=32+32*all.size();
    const auto pad=[&]{while((start+body.size())%16)body.push_back({});};
    for(const auto& m:all){
        const auto vertices=start+body.size();body.insert(body.end(),m.vertices.begin(),m.vertices.end());pad();
        const auto indices=start+body.size();body.insert(body.end(),m.indices.begin(),m.indices.end());pad();
        for(std::size_t word:{std::size_t(m.id),m.vertices.size()/sizeof(Vertex),m.indices.size()/2,vertices,indices,m.vertices.size(),m.indices.size(),std::size_t(crc32(m.vertices,m.indices))})
            table.push_back(std::uint32_t(word));
    }
    std::array<std::uint32_t,8> head{0,0,1,std::uint32_t(start+body.size()),std::uint32_t(all.size()),32,std::uint32_t(table.size()*4),0};
    std::memcpy(head.data(),"DUSKPN01",8);
    head[7]=crc32(std::as_bytes(std::span(head)).first(28),std::as_bytes(std::span(table)));
    std::vector<std::byte> out(start);std::memcpy(out.data(),head.data(),32);std::memcpy(out.data()+32,table.data(),table.size()*4);
    out.insert(out.end(),body.begin(),body.end());return out;
}
struct RepeatFixture {
    static constexpr unsigned joints=12,slots=30;
    nativeSourceFixture::Data data;nativeSourceFixture::Buffer buffer;
    nativeSourceFixture::TestMatrix view{{1,0,0,0},{0,1,0,0},{0,0,1,0}},positions[joints]{};
    nativeSourceFixture::Packet packet{&view};
    nativeSourceFixture::J3DModel model{&data,&buffer};
    std::array<UniformBinding,slots> table{};
    float drift{}; // Nonzero: an ambient of its own for every slot, which the table denies.
    unsigned whole{},matrices{};
    RepeatFixture(){
        data.flags=0x10;data.count=data.joints=joints; // ConcatView: the view composed at the draw.
        buffer.mpUserAnmMtx=positions;buffer.mpWeightEvlpMtx=positions+1;model.mShapePacket=&packet;
        for(unsigned m=0;m<joints;++m)for(unsigned r=0;r<3;++r){
            for(unsigned c=0;c<3;++c)positions[m][r][c]=((r==c?1.f:0.f)+.01f*float(m)*float(1+r+2*c))*(m%5==4&&!c?-1.f:1.f);
            positions[m][r][3]=.05f*float(m)-.3f+.01f*float(r); // Inside the view: every part is drawn.
        }
    }
    // Slots that leave their normals to the vertex program (contracts.hpp
    // NormalForm), whose parts have one matrix a vertex.
    static constexpr bool posed(unsigned n){return n%8==1||n%8==5||n%8==7;}
    // Slot 4 sets another colour register, slot 6 another texture coordinate:
    // the three runs of one shape's slots that the loader finds.
    void bind(const UniformBinding& base){
        constexpr std::array<std::uint8_t,8> counts{3,3,8,5,3,16,6,13};
        for(unsigned n=0;n<slots;++n){
            auto& b=table[n]=base;b.mapped=true;b.material=1;
            b.paletteCount=counts[n%8];b.independentNormals=b.posedNormals=posed(n);
            for(unsigned i=0;i<b.paletteCount;++i)b.palette[i]=1+(n*5+i)%joints;
            if(n%8==4||n%8==5)b.parameterColors=3;
            if(n%8>=6&&b.coordinates[0])b.coordinates[0]=b.coordinates[0]==1?2:1;
            b.repeats=n&&repeatsMaterial(b,table[n-1]);
        }
    }
    static bool produce(const void* instance,unsigned slot,DrawUniforms& u,void* user) noexcept {
        auto& f=*static_cast<RepeatFixture*>(user);
        ++(matricesOnly?f.matrices:f.whole);
        if(instance!=&f||!nativeSourceFixture::nativeGameParameters(&f.model,f.table[slot],u,nullptr))return false;
        if(f.drift&&!matricesOnly)u.ambient[1]=f.drift*float(slot);
        return true;
    }
};
// The slots of one queued record, as GameDraw::runQueued reads them.
std::vector<DrawUniforms> queuedSlots(const std::vector<std::uint32_t>& words,std::uint32_t& repeats){
    QueuedDraw head;std::memcpy(&head,words.data(),sizeof head);repeats=head.repeats;
    const auto* at=reinterpret_cast<const std::byte*>(words.data())+sizeof head;std::size_t left=words.size()*4-sizeof head;
    std::vector<DrawUniforms> out(head.slots);const std::byte* whole=nullptr;
    for(unsigned k=0;k<head.slots;++k){
        packed::Dirty dirty;std::memcpy(static_cast<void*>(&out[k]),&packed::defaults(),sizeof out[k]);
        const bool alone=repeats>>k&1;
        const auto used=alone?packed::unpackMatrices(whole,at,left,out[k],dirty):packed::unpack(at,left,out[k],dirty);
        assert(used);if(!alone)whole=at;
        at+=used;left-=used;
    }
    assert(!left);return out;
}
void repeatedSlots(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    namespace s=nativeSourceFixture;
    auto fixture=std::make_unique<RepeatFixture>();auto& f=*fixture;auto& mat=f.data.material;
    // Shape 0: eight parts, a slot each. Shape 1: slots 8 to 28, past a
    // record's 24. Shape 2: slots 9 and 11. The first repeats a slot that is
    // not in their record, the second repeats slot 10, shape 1's, and with it
    // the first.
    FogParameters environment;environment.perDraw=true;
    std::vector<PartBinding> parts;std::vector<unsigned> shapes;
    MeshView three,seventeen;assert(geometry.mesh(3,three)==PackError::none&&geometry.mesh(17,seventeen)==PackError::none);
    const auto bytes=packWithQuad({three,seventeen});MeshPack meshes;assert(MeshPack::open(bytes,meshes)==PackError::none);
    const auto part=[&](unsigned slot,unsigned shape,std::uint32_t mesh){
        PartBinding p;p.mesh=RepeatFixture::posed(slot)?50:mesh;p.material=41;p.samplerMask=1;p.uniformSlot=slot;parts.push_back(p);shapes.push_back(shape);
    };
    for(unsigned n=0;n<8;++n)part(n,0,n%3==1?17:3);
    for(unsigned n=0;n<30;++n)part(n,1,3);
    part(9,2,3);part(11,2,17);
    auto model=std::make_unique<Model>();
    assert(model->load(r,meshes,fragments,pixels,parts,&environment));
    assert(game::bindings().bind(&f,*model,shapes,RepeatFixture::produce,&f,f.table.data()));
    // The live materials: what each sets up, whether this fixture's mesh and
    // material can draw it (the others are compared as records).
    struct Case {const char* name;bool drawn;void (*set)(RepeatFixture&,UniformBinding&);};
    static constexpr auto lights=+[](RepeatFixture& f,UniformBinding& b){
        auto& m=f.data.material;b.sceneInputs|=lightingInput;
        m.channels[0].enabled=1;m.ambient={19,17,91,255};
        m.lights[2].mColor={255,40,0,255};m.lights[2].mDistAtten={1,.1f,.2f};m.lights[2].mLightPosition={4,5,60};
        m.lights[3].mColor={0,155,12,99};m.lights[3].mLightPosition={-40,50,6};
    };
    static constexpr auto spots=+[](RepeatFixture& f,UniformBinding& b){
        lights(f,b);auto& m=f.data.material;
        m.lights[3].mCosAtten={.125f,.5f,.25f};m.lights[3].mLightDirection={-.6f,.8f,0};
        m.lights[5]=m.lights[3];m.lights[5].mLightPosition={90,-20,33};m.lights[5].mLightDirection={1,0,0};
    };
    const std::array cases{
        Case{"unlit",true,+[](RepeatFixture&,UniformBinding&){}},
        Case{"two lights",true,lights},
        Case{"spot lights, their term taken at the slot's joints where no rows are free",true,spots},
        Case{"lit alpha",true,+[](RepeatFixture& f,UniformBinding& b){
            spots(f,b);auto& m=f.data.material;m.channels[1].enabled=1;m.channels[1].source=0;m.channels[0].mask=~8u;m.materialColor={9,8,7,200};}},
        Case{"no fog",true,+[](RepeatFixture& f,UniformBinding&){f.data.material.fog.mType=0;}},
        Case{"radial fog",true,+[](RepeatFixture& f,UniformBinding&){
            auto& fog=f.data.material.fog;fog.mType=5;fog.mAdjEnable=1;fog.mCenter=320;for(auto& k:fog.mFogAdjTable.r)k=300;}},
        Case{"a scrolled texture",true,+[](RepeatFixture& f,UniformBinding&){
            auto& m=f.data.material;
            for(unsigned i=0;i<2;++i){m.coord[i].selector=s::GX_TEXMTX0+3*i;m.matrices[i].m[0][0]=2;m.matrices[i].m[1][1]=1;m.matrices[i].m[1][3]=.25f+i;}}},
        Case{"a projected texture",true,+[](RepeatFixture& f,UniformBinding& b){
            lights(f,b);auto& m=f.data.material;
            for(unsigned i=0;i<2;++i){m.coord[i].source=0;m.coord[i].type=0;m.coord[i].selector=s::GX_TEXMTX0+3*i;
                m.matrices[i].mInfo=8;m.matrices[i].m[0][0]=.5f+i;m.matrices[i].m[1][1]=.25f;m.matrices[i].m[2][3]=1;}}},
        Case{"an environment map",true,+[](RepeatFixture& f,UniformBinding& b){
            lights(f,b);auto& m=f.data.material;
            for(unsigned i=0;i<2;++i){m.coord[i].source=s::GX_TG_NRM;m.coord[i].selector=s::GX_TEXMTX0+3*i;
                m.matrices[i].mInfo=1;m.matrices[i].m[0][0]=.5f;m.matrices[i].m[1][1]=-.5f;m.matrices[i].m[1][3]=.5f+i;}}},
        Case{"signed registers",false,+[](RepeatFixture& f,UniformBinding& b){
            b.parameterColors=1;b.parameterSigned=1;f.data.material.colors[0]={-300,1,1023,-1024};}},
        Case{"an indirect warp",false,+[](RepeatFixture& f,UniformBinding&){
            auto& m=f.data.material;auto& images=f.data.textures.images;
            for(unsigned i=0;i<2;++i){auto& h=images[i].header;h.format=1;h.width=8;h.height=i?4:16;h.wrapS=h.wrapT=1;h.magFilter=1;h.mipmapCount=1;h.imageOffset=32;}
            for(unsigned k=0;k<256;++k)images[1].texels[k]=s::u8(k*37);
            m.tev.stages=1;m.tev.orders[0]={0,0};m.tev.indirect[0].mInfo=0x70|1u<<9;
            m.indirect.count=1;m.indirect.orders[0]={0,1};m.indirect.scales[0]={0,1};m.indirect.matrices[0]={{{.5f,0,.25f},{0,-.75f,0}},1};}},
        Case{"a moving shine",false,+[](RepeatFixture& f,UniformBinding& b){
            b.vertexColor=true;b.motionCode=1;b.coordinates={1,2,0};
            for(unsigned i:{0u,2u}){auto& srt=f.data.material.matrices[i].mSRT;srt.mScaleX=srt.mScaleY=1;srt.mTranslationX=srt.mTranslationY=.625f;srt.mRotation=32766;}}},
    };
    const auto set=[&](const Case& c){
        mat={};f.data.textures={};mat.fog={0,2,0,60000,{1,2,3,255}};mat.colors[0]={10,20,30,40};mat.colors[1]={50,60,70,80};
        UniformBinding base;base.anchor=1;base.coordinates={1,0,0};base.parameterColors=1;base.sceneInputs=fogInput;
        c.set(f,base);f.bind(base);
        // A motion code fixes both coordinates: its slots differ in nothing.
        if(base.motionCode)for(unsigned n=0;n<f.slots;++n){f.table[n].coordinates=base.coordinates;f.table[n].repeats=n&&repeatsMaterial(f.table[n],f.table[n-1]);}
    };
    static std::vector<std::vector<std::uint32_t>> records;
    game::setDrawQueue(+[](const void* record,std::size_t bytes){
        std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
    },+[]{});
    auto& trial=shape_material::trial;
    struct Built {std::vector<std::vector<std::uint32_t>> records;std::vector<unsigned long long> hashes;std::size_t bytes{};shape_material::Trial counts;unsigned whole{},matrices{};};
    // Every case's three shapes queued, then drawn in order.
    const auto build=[&](unsigned mode){
        trial={};trial.mode=mode;records.clear();f.whole=f.matrices=0;Built out;
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        assert(game::beginQueuedPass(&surface));
        std::vector<bool> drawn;
        for(const auto& c:cases){
            set(c);
            for(unsigned shape=0;shape<3;++shape){
                const auto before=records.size();
                if(game::queueShape(&f,shape)!=game::Queued::queued){std::printf("%s: line %u\n",c.name,s::g_j3dNativeRefusalLine);assert(false);}
                assert(records.size()-before==(shape==1?2u:1u));
                // The long shape once: the test's frame has 248 draws.
                drawn.resize(records.size(),c.drawn&&(shape!=1||&c==&cases[2]));
            }
        }
        game::endQueuedPass();
        auto& reader=nativeMock::c3d::reader;const auto first=reader.hashes.size();
        for(unsigned n=0;n<records.size();++n)if(drawn[n]){
            const char* e=game::runQueued(records[n].data(),records[n].size()*4,&surface);
            if(e){std::puts(e);assert(false);}
        }
        out.hashes.assign(reader.hashes.begin()+std::ptrdiff_t(first),reader.hashes.end());
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        out.records=records;for(const auto& w:records)out.bytes+=w.size()*4;
        out.counts=trial;out.whole=f.whole;out.matrices=f.matrices;
        return out;
    };
    (void)build(0); // The same register file before the runs compared.
    const auto whole=build(0),alone=build(1),both=build(2);
    // Every slot of every record: what the drawing side reads.
    unsigned slots=0,repeated=0,atJoints=0;std::array<unsigned,3> forms{};
    assert(whole.records.size()==alone.records.size()&&whole.records.size()==both.records.size());
    for(unsigned n=0;n<whole.records.size();++n){
        std::uint32_t none=0,some=0;
        const auto a=queuedSlots(whole.records[n],none),b=queuedSlots(alone.records[n],some);
        assert(!none&&!(some&1)&&a.size()==b.size());
        for(unsigned k=0;k<a.size();++k){
            assert(shape_material::Trial::same(a[k],b[k]));++slots;
            if(some>>k&1){
                ++repeated;++forms[unsigned(a[k].palette.form)];
                const auto& p=a[k].palette;if(!spotRowsFree(p.count,p.form))for(unsigned i=0;i<a[k].pointCount;++i)atJoints+=a[k].points[i].spot();
            }
        }
        // The verify mode sends the whole slots.
        const auto c=queuedSlots(both.records[n],none);assert(!none&&a.size()==c.size());
        for(unsigned k=0;k<a.size();++k)assert(shape_material::Trial::same(a[k],c[k])); // Not the padding of a warp.
    }
    // Shape 0: slots 1-3, 5 and 7 repeat (1-7 with the motion code). Shape 1's
    // second record starts with a whole slot, as shape 2's does.
    // Matrices of every form behind a whole slot of another. The environment
    // map's slots go whole: its coordinate reads the packet's last matrix.
    assert(forms[0]>=40&&forms[1]>40&&forms[2]>40);
    assert(repeated&&atJoints&&repeated==alone.counts.hits&&alone.counts.attempts==alone.counts.hits);
    assert(alone.whole+alone.matrices==slots&&alone.matrices==repeated&&whole.whole==slots&&!whole.matrices);
    assert(alone.counts.repeated==repeated&&alone.counts.whole==slots-repeated&&whole.counts.whole==slots&&!whole.counts.repeated);
    assert(whole.counts.attempts==0&&whole.counts.slots==alone.counts.slots&&alone.counts.groups==cases.size()*4);
    assert(both.counts.verified==repeated&&both.counts.hits==repeated&&both.counts.mismatch==0&&both.whole==slots);
    // The PICA: every register and uniform row at every draw.
    assert(whole.hashes.size()==9*10+30&&whole.hashes==alone.hashes&&whole.hashes==both.hashes);
    {
        std::uint32_t mask=0;(void)queuedSlots(alone.records[0],mask);assert(mask==0b10101110u);
        (void)queuedSlots(alone.records[2],mask);assert(!(mask&1));
        (void)queuedSlots(alone.records[3],mask);assert(mask==0b10u);
    }
    {   // The verify mode counts a producer whose slots do differ.
        f.drift=.01f;const auto wrong=build(2);f.drift=0;
        assert(wrong.counts.verified==repeated&&wrong.counts.mismatch==repeated);
    }
    {   // Records a queue could never hold: a first slot without its
        // material, a bit past the slots, matrices cut short.
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        const auto draws=nativeMock::draws;
        const auto refused=[&](auto change){
            auto words=alone.records[0];QueuedDraw head;std::memcpy(&head,words.data(),sizeof head);
            change(head,words);std::memcpy(words.data(),&head,sizeof head);
            return game::runQueued(words.data(),words.size()*4,&surface)!=nullptr;
        };
        assert(refused([](QueuedDraw& h,auto&){h.repeats|=1;}));
        assert(refused([](QueuedDraw& h,auto&){h.repeats|=1u<<h.slots;}));
        assert(refused([](QueuedDraw&,auto& w){w.pop_back();}));
        assert(refused([](QueuedDraw& h,auto&){h.repeats=0;}));
        assert(nativeMock::draws==draws);
        assert(!refused([](QueuedDraw&,auto&){}));
        // Drawn without the queue, after a queued shape that ends in a
        // repeated slot: the producer gives every slot whole.
        set(cases[2]);trial={};
        assert(game::beginQueuedPass(&surface)&&game::queueShape(&f,0)==game::Queued::queued&&trial.repeated);game::endQueuedPass();
        f.whole=f.matrices=0;
        assert(game::bindings().draw(&f,0).submitted==8&&f.whole==8&&!f.matrices);
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    }
    trial={};game::setDrawQueue(nullptr,nullptr);
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
    assert(game::bindings().forget(&f)&&model->unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS repeated slots as matrices: %u of %u slots over %zu live materials give the drawing side the record of the whole slot (%u spot terms at their own joints), "
                "%zu draws with the same registers and uniform rows; %zu bytes of records against %zu; verify mode %u compared, none different, a wrong producer counted, malformed records refused\n",
                repeated,slots,cases.size(),atJoints,whole.hashes.size(),alone.bytes,whole.bytes,both.counts.verified);
}
}
