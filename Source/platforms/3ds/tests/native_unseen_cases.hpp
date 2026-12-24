#pragma once
#include <random>
#include "native_camera_fixture.hpp"
#include "native_repeat_cases.hpp"
#include "runtime/stereo.hpp"
// What no pixel of the picture can show is not recorded (shape_bounds.hpp,
// GameDraw::outOfView). With the actual producer and the actual functions that
// tell the test where a model has its matrices (J3DModel.cpp nativePoseOpen,
// nativePoseMatrix), through a real perspective: the records keep the parts
// that may show in their order, every value of theirs as when nothing is left
// out, and each part left out has all its vertices beyond one side of the view
// where its own record would have put them; in a 3D picture, of each eye's.
// And every such record as ShapePose::plain's slots make it (preparePlain).
namespace {
struct UnseenFixture {
    static constexpr unsigned joints=12,models=6,slots=39;
    struct Body {
        nativeSourceFixture::TestMatrix joint[joints]{},envelope[1]{},drawn[joints]{};
        float normals[joints][3][3]{};
        nativeSourceFixture::Buffer buffer{};nativeSourceFixture::Packet packet{};nativeSourceFixture::J3DModel model{};
    };
    nativeSourceFixture::Data data{};
    nativeSourceFixture::TestMatrix view{};
    std::array<Body,models> body{};
    std::array<UniformBinding,slots> table{};
    std::mt19937 random{20261221};
    float between(float a,float b){return a+(b-a)*float(random()%100001)/100000.f;}
    unsigned below(unsigned n){return random()%n;}
    UnseenFixture(){
        data.count=data.joints=joints;
        for(auto& b:body){
            b.buffer.mpUserAnmMtx=b.joint;b.buffer.mpWeightEvlpMtx=b.envelope;b.buffer.p[0]=b.drawn;b.buffer.n[0]=b.normals;
            b.packet.base=&view;b.model.mModelData=&data;b.model.mMtxBuffer=&b.buffer;b.model.mShapePacket=&b.packet;
        }
        auto& m=data.material;m.fog={0,2,0,60000,{1,2,3,255}};m.colors[0]={10,20,30,40};m.colors[1]={50,60,70,80};
    }
    // A turn, mirrored or not, and one scale.
    void turn(float (&m)[3][4],float scale,bool mirrored){
        const float a=between(-3.1f,3.1f),b=between(-1.5f,1.5f),c=std::cos(a),s=std::sin(a),d=std::cos(b),e=std::sin(b);
        const float r[3][3]{{c,-s*d,s*e},{s,c*d,-c*e},{0,e,d}};
        for(unsigned i=0;i<3;++i)for(unsigned j=0;j<3;++j)m[i][j]=r[i][j]*scale*(mirrored&&!j?-1.f:1.f);
    }
    // A model's joints about `middle`, a point of view space. ConcatView models
    // have joints in the world, the others matrices in view space.
    void place(Body& b,const float (&middle)[3],float spread){
        for(unsigned j=0;j<=joints;++j){
            auto& m=j<joints?b.joint[j]:b.envelope[0];
            float in[3],at[3]{};
            for(unsigned r=0;r<3;++r)in[r]=middle[r]+between(-spread,spread);
            turn(m,between(.4f,2.5f),!below(5));
            // In the world: the view undone (its three rows are a turn).
            for(unsigned r=0;r<3;++r)for(unsigned k=0;k<3;++k)at[r]+=view[k][r]*(in[k]-view[k][3]);
            for(unsigned r=0;r<3;++r)m[r][3]=at[r];
            if(j<joints){nativeSourceFixture::MTXConcat(view,m,b.drawn[j]);for(unsigned r=0;r<3;++r)b.normals[j][r][r]=1;}
        }
    }
    // A camera anywhere in the world and models before, around and behind it.
    void scatter(bool concat,bool mirroredView){
        data.flags=concat?0x10:0;
        turn(view,1,mirroredView);
        const float eye[3]{between(-30000,30000),between(-3000,3000),between(-30000,30000)};
        for(unsigned r=0;r<3;++r)view[r][3]=-(view[r][0]*eye[0]+view[r][1]*eye[1]+view[r][2]*eye[2]);
        for(auto& b:body){
            const float away=between(-600,3000),middle[3]{between(-1.6f,1.6f)*away,between(-1.2f,1.2f)*away,-away};
            place(b,middle,between(20,900));
        }
    }
    static bool produce(const void* instance,unsigned slot,DrawUniforms& u,void* user) noexcept {
        return nativeSourceFixture::nativeGameParameters(instance,static_cast<UnseenFixture*>(user)->table[slot],u,nullptr);
    }
};
// A part as the drawing side draws it, once for each model of a batch.
struct DrawnPart {unsigned part;DrawUniforms values;};
void drawnParts(const std::vector<std::uint32_t>& words,const std::vector<PartBinding>& parts,std::vector<DrawnPart>& out){
    QueuedDraw head;std::memcpy(&head,words.data(),sizeof head);
    const auto* at=reinterpret_cast<const std::byte*>(words.data())+sizeof head;std::size_t left=words.size()*4-sizeof head;
    std::vector<DrawUniforms> slots(head.slots);const std::byte* whole=nullptr;
    const auto read=[&](DrawUniforms& u,bool alone){
        packed::Dirty dirty;std::memcpy(static_cast<void*>(&u),&packed::defaults(),sizeof u);
        const auto used=alone?packed::unpackMatrices(whole,at,left,u,dirty):packed::unpack(at,left,u,dirty);
        assert(used);if(!alone)whole=at;
        at+=used;left-=used;
    };
    for(unsigned k=0;k<head.slots;++k)read(slots[k],head.repeats>>k&1);
    for(unsigned c=0;c<=head.copies;++c){
        if(c){at+=4;left-=4;read(slots[0],true);} // After the model's number.
        for(unsigned n=0;n<head.parts;++n){
            unsigned k=0;while(head.slotIds[k]!=parts[head.selection[n]].uniformSlot)++k;
            assert(k<head.slots);out.push_back({head.selection[n],slots[k]});
        }
    }
    assert(!left);
}
void unseenShapes(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    namespace s=nativeSourceFixture;namespace stereo=dusk::native::stereo;using Parts=std::vector<DrawnPart>;
    auto fixture=std::make_unique<UnseenFixture>();auto& f=*fixture;auto& counts=unseen::trial;
    // Vertices of 1, 5 and 16 matrices, and enough of one for the renderer's
    // own boxes; the quad; and one whose first vertex follows two matrices.
    struct Geometry {std::vector<Vertex> v;std::vector<std::uint16_t> ix;};
    const auto body=[&](unsigned matrices,unsigned each){
        Geometry g;
        for(unsigned m=0;m<matrices;++m){
            const float middle[3]{f.between(-40,40),f.between(-40,40),f.between(-40,40)},size=f.between(1,50);
            for(unsigned n=0;n<each;++n){
                Vertex v;for(unsigned i=0;i<3;++i)v.position[i]=middle[i]+f.between(-size,size);
                v.normal={0,0,1};v.boneRows={std::uint8_t(3*m),0,0,0};g.v.push_back(v);
            }
        }
        for(unsigned n=0;n<g.v.size()*2;++n)for(unsigned k=0;k<3;++k)g.ix.push_back(std::uint16_t((n+k*(1+n%5))%g.v.size()));
        return g;
    };
    const std::array<Geometry,4> made{body(1,20),body(5,6),body(16,4),body(1,80)};
    MeshView blended;assert(geometry.mesh(3,blended)==PackError::none);
    std::vector<MeshView> views{blended};
    for(unsigned n=0;n<made.size();++n)views.push_back({40+n,std::as_bytes(std::span(made[n].v)),std::as_bytes(std::span(made[n].ix)),{},0});
    const auto bytes=packWithQuad(views);MeshPack meshes;assert(MeshPack::open(bytes,meshes)==PackError::none);
    // Shape 0: slots 0 to 29, past a record's 24, some with a mesh the test
    // knows no boxes for; those past 24 follow the last two joints, the others
    // the rest. Shape 1: two passes of two pieces. Shapes 2 and 3: a piece of
    // one matrix, one of sixteen. Shape 4: two parts on a slot. Shape 5: two
    // parts, the one of the later slot first. Shape 6: shape 0 with its first
    // 24 slots twice, a record's 48 parts, and the others after.
    std::vector<PartBinding> parts;std::vector<unsigned> shapes;
    const auto part=[&](unsigned shape,unsigned slot,unsigned mesh){
        PartBinding p;p.mesh=mesh;p.material=41;p.samplerMask=1;p.uniformSlot=slot;parts.push_back(p);shapes.push_back(shape);
    };
    const auto matrices=[&](unsigned mesh){return mesh==41?5u:mesh==42?16u:mesh==3?3u:1u;};
    const auto slot=[&](unsigned n,unsigned mesh){
        auto& b=f.table[n];b.mapped=true;b.material=1;b.anchor=1;b.coordinates={1,0,0};b.sceneInputs=fogInput;
        b.parameterColors=n%7<2?3:1; // Runs of slots that repeat one another.
        b.paletteCount=matrices(mesh);b.independentNormals=b.posedNormals=mesh!=3;
        for(unsigned i=0;i<b.paletteCount;++i)b.palette[i]=std::uint16_t(n<24?1+f.below(f.joints-2):n<30?f.joints-f.below(2):1+f.below(f.joints));
        b.repeats=n&&repeatsMaterial(b,f.table[n-1]);
    };
    constexpr std::array<unsigned,9> cycle{41,42,40,41,43,42,41,40,3};
    for(unsigned n=0;n<30;++n){const unsigned mesh=n<24?cycle[n%9]:41+n%2;slot(n,mesh);part(0,n,mesh);}
    for(unsigned n=0;n<2;++n){
        slot(30+2*n,41+n);slot(31+2*n,41+n);f.table[31+2*n].palette=f.table[30+2*n].palette;
        for(unsigned pass=0;pass<2;++pass)part(1,30+2*n+pass,41+n);
    }
    slot(34,50);part(2,34,50);slot(35,42);part(3,35,42);slot(36,41);part(4,36,41);part(4,36,42);
    f.table[36].paletteCount=16;for(unsigned i=5;i<16;++i)f.table[36].palette[i]=std::uint16_t(1+i%f.joints);
    slot(37,41);slot(38,42);part(5,38,42);part(5,37,41);
    for(unsigned n=0;n<54;++n)part(6,n<48?n%24:n-24,n<48?cycle[n%24%9]:41+n%2);
    FogParameters environment;environment.perDraw=true;
    auto model=std::make_unique<Model>();assert(model->load(r,meshes,fragments,pixels,parts,&environment));
    for(auto& b:f.body)assert(game::bindings().bind(&b.model,*model,shapes,UnseenFixture::produce,&f,f.table.data()));
    model->boundPieces(f.table.data());
    static std::vector<std::vector<std::uint32_t>> records;
    game::setDrawQueue(+[](const void* record,std::size_t size){
        std::vector<std::uint32_t> words(size/4);std::memcpy(words.data(),record,size);records.push_back(std::move(words));return true;
    },+[]{});
    static constexpr game::ShapePose pose{s::nativePoseOpen,s::nativePoseMatrix};
    CameraProjection sides;
    const auto camera=[&]{
        nativeCameraOracle::Mtx44 lens{};nativeCameraOracle::C_MTXPerspective(lens,f.between(10,80),608.f/448,10,100000);
        Matrix projection;for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)projection[i][j]=lens[i][j];
        const CameraRegion region{608,448,0,0,608,448,0,1};
        assert(game::publishCamera(&surface,projection,region)&&game::target(&surface)&&prepareCamera(projection,region,240,400,sides));
    };
    const auto frame=[&](auto issue){
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());camera();assert(game::beginQueuedPass(&surface));
        issue();
        game::endQueuedPass();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    };
    // What a shape draws, of its first model alone or of all as a batch.
    const auto drawn=[&](unsigned shape,bool batch,const game::ShapePose* p){
        std::array<const void*,UnseenFixture::models-1> others;for(unsigned n=0;n<others.size();++n)others[n]=&f.body[n+1].model;
        records.clear();
        assert(game::queueShape(&f.body[0].model,shape,batch?std::span<const void* const>(others):std::span<const void* const>{},p)==game::Queued::queued);
        Parts out;for(const auto& w:records)drawnParts(w,parts,out);
        return out;
    };
    // The shape with its slots written in place (ShapePose::plain, here by the
    // test's producer) under random overrides: byte for byte the record the
    // general way makes, the models' numbers with it. Slot `refused` is the
    // producer's: the shape goes the general way after all.
    static unsigned asked,refused;
    static constexpr game::ShapePose plain{s::nativePoseOpen,s::nativePoseMatrix,
        +[](const void* m,const UniformBinding& b,const game::PassView& view,std::byte* at,bool alone) noexcept ->std::byte* {
            if(asked++==refused)return nullptr;
            DrawUniforms u;std::memcpy(static_cast<void*>(&u),&packed::defaults(),sizeof u); // With its padding.
            matricesOnly=alone;
            const bool made=s::nativeGameParameters(m,b,u,nullptr);matricesOnly=false;
            assert(made&&view.pass&&(alone||(!std::memcmp(&u.viewProjection,view.rows,sizeof u.viewProjection)&&
                                             u.linearFog.canvasWidth==view.canvasWidth&&u.linearFog.viewportWidth==view.viewportWidth)));
            const auto bytes=alone?packed::packMatrices(u,at,packed::maxMatrixBytes):packed::pack(u,at,packed::maxBytes);
            return bytes?at+bytes:nullptr;
        }};
    std::mt19937 dice{39};unsigned inPlace=0,leftToGeneral=0;
    const auto sameInPlace=[&](unsigned shape,bool batch){
        const auto kept=counts;
        const auto made=[&](const game::ShapePose* p){
            (void)drawn(shape,batch,p);
            return records;
        };
        game::setShapeCull(dice()%4);game::setShapePixel(dice()%4);game::setShadowCaster(dice()%3);game::setShapeAppearance(dice()%256,dice()%8);
        const auto general=made(&pose);auto& c=game::plainRecords;
        for(const unsigned no:{~0u,unsigned(dice()%8)}){
            asked=0;refused=no;c={};
            assert(made(&plain)==general&&c.records>=general.size()&&c.plain==unsigned(general.size()==1&&asked<=refused));
            inPlace+=c.plain;leftToGeneral+=!general.empty()&&!c.plain;
        }
        assert(!c.verified);c={};counts=kept;
        game::setShapeCull(0);game::setShapePixel(ownPixels);game::setShadowCaster(0);game::setShapeAppearance(255,0);
    };
    // Exactly, from the matrices of its record: all of a part's vertices
    // beyond the same side of the view, of each eye's in a 3D picture: the left
    // one's y row is the one the console sends its copy of the draw with.
    const auto beyond=[&](const DrawnPart& d){
        MeshView m;assert(meshes.mesh(parts[d.part].mesh,m)==PackError::none);
        const auto& rows=d.values.viewProjection;assert(!std::memcmp(&rows[0],&sides.rows[0],sizeof(Row)*2));
        const auto& y=rows[1];const auto& w=rows[3];const auto eye=stereo::eye();
        const auto moved=stereo::leftRow({y[0],y[1],y[2],y[3]},{w[0],w[1],w[2],w[3]},eye.separation,eye.convergence);
        unsigned planes=15,left=15;
        for(unsigned n=0;n<m.vertices.size()/sizeof(Vertex);++n){
            Vertex v;std::memcpy(static_cast<void*>(&v),m.vertices.data()+n*sizeof v,sizeof v);
            const Row* bone=d.values.palette.position.data()+v.boneRows[0];double at[3],clip[4];
            for(unsigned i=0;i<3;++i)at[i]=double(bone[i][0])*v.position[0]+double(bone[i][1])*v.position[1]+double(bone[i][2])*v.position[2]+bone[i][3];
            for(unsigned i:{0u,1u,3u})clip[i]=rows[i][0]*at[0]+rows[i][1]*at[1]+rows[i][2]*at[2]+rows[i][3];
            const auto outside=[&](double up){return unsigned(clip[0]>clip[3])|unsigned(clip[0]<-clip[3])<<1|unsigned(up>clip[3])<<2|unsigned(up<-clip[3])<<3;};
            planes&=outside(clip[1]);left&=outside(moved.x*at[0]+moved.y*at[1]+moved.z*at[2]+moved.w);
        }
        return planes&&(left||!stereo::frameActive());
    };
    // `some` is `all` without parts in between: how many of those show, and how
    // many of the others could have gone as well.
    struct Left {unsigned out{},shown{},kept{};};
    const auto compare=[&](const Parts& all,const Parts& some){
        Left left;std::size_t next=0;
        for(const auto& d:all){
            const bool same=next<some.size()&&some[next].part==d.part&&shape_material::Trial::same(some[next].values,d.values);
            const bool possible=parts[d.part].mesh!=3&&beyond(d);
            if(same){++next;left.kept+=possible;continue;}
            ++left.out;left.shown+=!possible;
        }
        assert(next==some.size());return left;
    };
    Left total,batches;unsigned drawnAll=0,wholly=0,nearly=0,pairs=0;
    for(unsigned round=0;round<240;++round)frame([&]{
        stereo::hostPair=round%5>2;stereo::hostEye={f.between(0,.2f),f.between(20,1200)};
        f.scatter(round%3!=2,round%4==1);
        for(unsigned shape=0;shape<7;++shape){
            const auto all=drawn(shape,false,nullptr);
            assert(all.size()==std::size_t(std::count(shapes.begin(),shapes.end(),shape)));
            counts={};
            const auto some=drawn(shape,false,&pose);const auto left=compare(all,some);
            assert(!left.shown&&counts.recent.shapes==1&&counts.recent.pieces==left.out&&!counts.recent.casters&&!counts.recent.vertices);
            assert(counts.recent.rigid+counts.recent.skinned==some.empty()&&records.empty()==some.empty());
            // A last record is never empty, nor asks for one that would be.
            assert(records.size()<=(all.size()>24?2u:1u));
            total.out+=left.out;total.kept+=left.kept;drawnAll+=unsigned(all.size());wholly+=some.empty();nearly+=!some.empty()&&left.out;
            if(stereo::frameActive())pairs+=left.out;
            // The same with every vertex of theirs posed and looked at.
            counts={};counts.mode=2;
            assert(drawn(shape,false,&pose).size()==some.size()&&!counts.recent.wrong&&(counts.recent.vertices!=0)==(left.out!=0));
            // The control of the A/B, and a shape remembered for its shadow:
            // the whole of it. A pass of depth alone remembers nothing.
            counts={};counts.mode=0;assert(!compare(all,drawn(shape,false,&pose)).out&&!counts.recent.shapes);
            counts={};game::setShadowCaster(3);
            const auto cast=drawn(shape,false,&pose);assert(!compare(all,cast).out&&counts.recent.casters==some.empty()&&!counts.recent.pieces);
            for(const auto& w:records){QueuedDraw head;std::memcpy(&head,w.data(),sizeof head);assert(head.casterSlot==3);}
            game::setShapePixel(depthTested);assert(drawn(shape,false,&pose).size()==some.size());
            game::setShapePixel(ownPixels);game::setShadowCaster(0);counts={};
            sameInPlace(shape,false);
        }
        for(unsigned shape:{2u,3u,4u}){
            const auto all=drawn(shape,true,nullptr);const unsigned each=shape==4?2:1;assert(all.size()==f.models*each);
            counts.mode=2;const auto some=drawn(shape,true,&pose);assert(!counts.recent.wrong);counts={};
            const auto left=compare(all,some);
            assert(!left.shown&&records.size()==unsigned(!some.empty()));
            batches.out+=left.out;batches.kept+=left.kept;
            sameInPlace(shape,true);
        }
    });
    stereo::hostPair=false;
    // Three in four of the parts that show nothing, over half of the shapes'
    // records whole, and shapes in part.
    assert(total.out>4000&&pairs>1000&&total.out>3*total.kept&&wholly>300&&nearly>100&&batches.out>800);
    assert(inPlace>1500&&leftToGeneral>500);
    frame([&]{
        // The parts past a full record are all left out: there is no other
        // one, be it full of slots (shape 0) or of parts (shape 6).
        f.scatter(true,false);auto& joints=f.body[0].joint;s::TestMatrix aside[2];
        f.place(f.body[0],{90000,0,-5000},5);std::memcpy(aside,joints+10,sizeof aside);
        f.place(f.body[0],{0,0,-5000},5);std::memcpy(joints+10,aside,sizeof aside);
        for(const auto& [shape,first]:{std::pair{0u,24u},std::pair{6u,48u}})
            assert(drawn(shape,false,nullptr).size()==first+6&&records.size()==2&&drawn(shape,false,&pose).size()==first&&records.size()==1);
    });
    unsigned wrongParts=0,wrongVertices=0;
    for(unsigned round=0;round<30;++round)frame([&]{
        f.scatter(round&1,false);
        // Matrices of another model than the record's: the check above and
        // the diagnostic builds' own both see what they leave out by mistake.
        static const void* other;other=&f.body[1].model;
        static constexpr game::ShapePose wrong{+[](const void*,const UniformBinding& b,const float (*&base)[4]) noexcept {return s::nativePoseOpen(other,b,base);},
            +[](const void*,unsigned id) noexcept ->const float (*)[4] {return s::nativePoseMatrix(other,id);}};
        const auto all=drawn(0,false,nullptr);counts.mode=2;
        wrongParts+=compare(all,drawn(0,false,&wrong)).shown;wrongVertices+=counts.recent.wrong;counts={};
        // Parts whose matrices are not known, a face the game deforms and a
        // shape that turns to the camera: all of it.
        static constexpr game::ShapePose none{s::nativePoseOpen,+[](const void*,unsigned) noexcept ->const float (*)[4] {return nullptr;}};
        assert(!compare(all,drawn(0,false,&none)).out);
        const float positions[3]{};unseen::Pieces hidden;
        game::bindings().setDeformed({positions,nullptr,1,0});
        assert(!game::bindings().outOfView(&f.body[0].model,0,&f.body[0].model,pose,unseen::Sides(sides.rows),hidden)&&!hidden.count);
        game::bindings().setDeformed({});
        if(!(round&1))return;
        f.data.billboard=true;f.data.material.shapeMtx.type=0x534d4242u;
        assert(!compare(drawn(2,false,nullptr),drawn(2,false,&pose)).out);
        f.data.billboard=false;f.data.material.shapeMtx.type=0x534d4356u;
    });
    assert(wrongParts>50&&wrongVertices>wrongParts);
    {   // Parts whose picture is more than their own pixels keep no boxes: with
        // a track in motion, a copy of the frame. Nor does another part with a
        // mesh of theirs (shape 3); the rest of the model does (shape 2).
        auto kept=f.table;for(unsigned n=0;n<30;++n){kept[n].motionCode=n%3==0;kept[n].sceneSnapshot=n%3==1;kept[n].depthSnapshot=n%3==2;}
        model->boundPieces(kept.data());
        unsigned out=0;
        for(unsigned round=0;round<20;++round)frame([&]{
            f.scatter(true,false);
            assert(!compare(drawn(0,false,nullptr),drawn(0,false,&pose)).out&&!compare(drawn(3,false,nullptr),drawn(3,false,&pose)).out);
            out+=compare(drawn(2,false,nullptr),drawn(2,false,&pose)).out;
        });
        assert(out>4);model->boundPieces(f.table.data());
    }
    {   // A model in view is looked at in one picture of four; when it leaves,
        // it is left out three pictures later at most, and then in every one.
        static unsigned looked;static constexpr game::ShapePose counted{
            +[](const void* m,const UniformBinding& b,const float (*&base)[4]) noexcept {++looked;return s::nativePoseOpen(m,b,base);},s::nativePoseMatrix};
        f.scatter(true,false);
        const auto once=[&](float aside){
            bool empty=false;
            frame([&]{f.place(f.body[0],{aside,0,-50000},5);empty=drawn(3,false,&counted).empty();});
            return empty;
        };
        for(unsigned n=0;n<5;++n)assert(!once(0));
        for(unsigned cycle=0;cycle<3;++cycle){looked=0;for(unsigned n=0;n<4;++n)assert(!once(0));assert(looked==1);}
        unsigned late=0;while(!once(90000))++late;
        assert(late<4);looked=0;for(unsigned n=0;n<9;++n)assert(once(90000));
        assert(looked==9&&!once(0)&&looked==10);
    }
    {   // The PICA takes what is left, every record in order, and all of it from
        // the records: the joints may move on once a shape is recorded.
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());camera();assert(game::beginQueuedPass(&surface));
        f.scatter(true,false);std::size_t expected=0;std::vector<std::vector<std::uint32_t>> queue;
        for(unsigned shape=0;shape<6;++shape){expected+=drawn(shape,false,&pose).size();queue.insert(queue.end(),records.begin(),records.end());}
        static std::vector<std::pair<const void*,std::array<std::array<float,4>,96>>> taken; // Vertices and uniforms of each draw.
        nativeMock::seen=+[]{taken.push_back({nativeMock::buffer.data,nativeMock::uniforms});};
        const auto run=[&]{
            taken.clear();
            for(const auto& w:queue)if(const char* e=game::runQueued(w.data(),w.size()*4,&surface)){std::puts(e);assert(false);}
            return taken;
        };
        run();const auto before=run();f.scatter(true,false);
        assert(!before.empty()&&before.size()<=expected&&run()==before); // The renderer's own boxes may leave out more.
        nativeMock::seen=nullptr;
        game::endQueuedPass();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    }
    counts={};game::setDrawQueue(nullptr,nullptr);
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());
    for(auto& b:f.body)assert(game::bindings().forget(&b.model));
    assert(model->unload()&&game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::printf("PASS what is not in view: %u of %u parts not recorded (%u in 3D pictures), each with all its vertices beyond one side of the view as its own record poses it, of each eye's in 3D, %u more could have gone; "
                "%u shapes whole, %u in part, %u models of batches; the rest in order with every value the same, whatever the joints do later; no record after a full one that nothing follows; "
                "casters, deformed faces, billboards, copies of the frame and unknown matrices whole; "
                "a model in view looked at in one picture of four, one that leaves it left out within four; a wrong pose leaves out %u parts that show, the checking mode counts %u vertices; "
                "%u records with their slots written in place are the general way's byte for byte, %u shapes with a slot that is not go that way\n",
                total.out,drawnAll,pairs,total.kept,wholly,nearly,batches.out,wrongParts,wrongVertices,inPlace,leftToGeneral);
}
}
