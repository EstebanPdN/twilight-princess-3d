#pragma once
// Images copied into the PICA's own memory (renderer.hpp VideoImages): the copy
// is made as the picture after the first draw starts, holds the same bytes, and
// only what the rules allow reads it. The stand-in's draws check that the bytes
// are there and that unit 1 reads no four-bit image from VRAM (I-MEM-13).
void imagesInVideoMemory(){
    using nativeMock::inVideo;LinearMeshes linearMeshes;const auto level=videoImages.exchange(VideoImages::off);
    static bool queueRoom;queueRoom=true;
    Limits limits;limits.drawsPerFrame=128;limits.commandBytes=1<<20;limits.reserveCapture=+[]{return queueRoom;};
    auto r=std::make_unique<Renderer>();assert(r->initialize(limits));
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    const auto corners=vertices();const auto mesh=r->createMesh(corners,indices);assert(mesh);
    const auto space=nativeMock::videoSpace;const auto copies=[]{return nativeMock::videoCopies;};const auto first=copies();
    struct Image {TextureHandle handle;std::vector<std::byte> texels;};
    const auto image=[&](unsigned n,TextureInfo info,bool immutable=true){
        Image i{{},std::vector<std::byte>(textureBytes(info))};
        for(std::size_t b=0;b<i.texels.size();++b)i.texels[b]=std::byte(n*31+b*7+(b>>8));
        i.handle=r->createTexture(info,i.texels,immutable);assert(i.handle);return i;
    };
    auto state=Material::textured(0);state.textureMask=7;state.stageCount=3;
    for(unsigned n=1;n<3;++n){auto& s=state.stages[n]=state.stages[0];s.rgb={Source(unsigned(Source::texture0)+n),Source::previous,Source::previous};s.alpha=s.rgb;}
    const auto all=r->createMaterial(state),one=r->createMaterial(Material::textured(0));assert(all&&one);
    const auto picture=[&](auto&& body){assert(r->begin(&target));body();assert(r->end());nativeMock::complete();};
    const auto nothing=[]{};
    // Draws with the image and tells whether this unit reads it from VRAM.
    const auto video=[&](const Image& i,unsigned unit=3){
        const bool many=unit<3;const TextureHandle other=many?i.handle:TextureHandle{};
        const bool drawn=r->draw(mesh,many?all:one,{i.handle,other,other},uniforms());assert(drawn);
        const void* p=nativeMock::textures[many?unit:0]->data;
        assert(!std::memcmp(p,i.texels.data(),i.texels.size()));return inVideo(p);
    };
    const auto linear=[&](const Image& i){
        std::size_t n{};const void* p=r->textureStorage(i.handle,n);
        return p&&n==i.texels.size()&&!inVideo(p)&&!std::memcmp(p,i.texels.data(),n);
    };
    const TextureInfo fourBits{16,16,TextureFormat::etc1},wide{16,16,TextureFormat::rgb565};
    const auto a=image(1,fourBits),b=image(2,wide),painted=image(3,wide,false);
    // Off: nothing is copied.
    for(unsigned n=0;n<3;++n)picture([&]{assert(!video(a)&&!video(b));});
    assert(copies()==first&&nativeMock::video.empty());
    // Made: drawn in one picture, copied as the next starts, read by nobody.
    videoImages=VideoImages::made;
    picture([&]{assert(!video(a)&&!video(b)&&!video(painted)&&copies()==first);});
    picture([&]{assert(copies()==first+2&&!video(a)&&!video(b)&&!video(painted));});
    assert(r->statistics().videoImages==2&&r->statistics().videoBytes==a.texels.size()+b.texels.size());
    // Read: by every unit but unit 1 for four bits a texel, never one whose
    // bytes its owner rewrites; the CPU still gets the linear bytes.
    videoImages=VideoImages::read;
    picture([&]{
        assert(video(a)&&video(b)&&!video(painted)&&copies()==first+2&&linear(a)&&linear(b)&&linear(painted));
        assert(video(a,0)&&!video(a,1)&&video(a,2)&&video(b,0)&&video(b,1)&&video(b,2)&&video(a));
    });
    // The other levels go back to the linear bytes, and off makes no copy.
    for(const auto level:{VideoImages::made,VideoImages::off}){videoImages=level;picture([&]{assert(!video(a)&&!video(b,1)&&linear(a));});}
    const auto late=image(4,wide);
    picture([&]{assert(!video(late));});picture([&]{assert(!video(late)&&copies()==first+2);});
    videoImages=VideoImages::read;
    picture([&]{assert(video(a)&&video(b)&&!video(late));});picture([&]{assert(video(late)&&copies()==first+3);});
    // Given back: the picture on its way may read the copy, so it goes with the
    // start of the next.
    auto left=nativeMock::videoSpace;
    assert(r->begin(&target)&&video(b)&&r->release(b.handle)&&r->end()&&nativeMock::videoSpace==left);nativeMock::complete();
    picture([&]{assert(nativeMock::videoSpace==left+b.texels.size()&&video(a)&&video(late));});
    // Released while it waits for its copy: none is made.
    auto made=copies();const auto gone=image(5,wide);
    picture([&]{assert(!video(gone));});assert(r->release(gone.handle));picture([&]{assert(copies()==made);});
    {   // Eight copies a picture. 64 images wait at most; the others ask again
        // at their next draw.
        std::vector<Image> many;for(unsigned n=0;n<70;++n)many.push_back(image(10+n,{8,8,TextureFormat::l8}));
        picture([&]{for(const auto& i:many)assert(!video(i));});
        for(unsigned n=8;n<=64;n+=8)picture([&]{assert(copies()==made+n);});
        picture([&]{unsigned n=0;for(const auto& i:many)n+=video(i);assert(n==64&&copies()==made+64);});
        picture([&]{for(const auto& i:many)assert(video(i));assert(copies()==made+70);});
        for(const auto& i:many)assert(r->release(i.handle));
        picture(nothing);assert(r->statistics().videoImages==2);
    }
    {   // And 256 KB a picture.
        made=copies();std::vector<Image> many;for(unsigned n=0;n<6;++n)many.push_back(image(10+n,{256,256,TextureFormat::rgb565}));
        picture([&]{for(const auto& i:many)assert(!video(i));});
        for(unsigned n=2;n<=6;n+=2)picture([&]{assert(copies()==made+n);});
        picture([&]{for(const auto& i:many)assert(video(i));});
        // No room: refused once and not asked for again until a copy goes.
        left=nativeMock::videoSpace;nativeMock::videoSpace=videoReserve+wide.width;
        made=copies();const auto tight=image(6,wide);const auto refused=r->statistics().videoRefused;
        picture([&]{assert(!video(tight));});
        for(unsigned n=0;n<3;++n)picture([&]{assert(!video(tight)&&copies()==made&&r->statistics().videoRefused==refused+1);});
        nativeMock::videoSpace=left;
        for(const auto& i:many)assert(r->release(i.handle));
        picture([&]{assert(!video(tight));});picture([&]{assert(video(tight)&&copies()==made+1);});
        assert(r->release(tight.handle));picture(nothing);
    }
    {   // No room, and one with a copy that nobody draws any more: after 128
        // pictures its memory goes to who asks for it. The one drawn all the
        // time keeps its own.
        picture([&]{assert(video(a)&&video(late));});
        left=nativeMock::videoSpace;nativeMock::videoSpace=videoReserve+wide.width;
        made=copies();const auto tight=image(6,wide);unsigned waited=0;
        for(bool now=false;!now;){assert(++waited<260);picture([&]{assert(video(a));now=video(tight);});}
        assert(waited>128&&copies()==made+1&&r->statistics().videoImages==2);
        nativeMock::videoSpace=left;
        picture([&]{assert(video(a)&&video(tight)&&!video(late));});picture([&]{assert(video(late)&&copies()==made+2);});
        assert(r->release(tight.handle));picture(nothing);
    }
    {   // Not enough for all: the one read far too fine takes the memory of one
        // that needs it less, which stays out. The other way round nobody goes,
        // nor when they are shared out by arrival.
        static_assert(imageNeed(4,0,false,false)==4&&imageNeed(4,-128,false,false)==16&&imageNeed(4,-488,false,false)==64&&imageNeed(4,-2048,false,false)==64&&
                      imageNeed(4,300,false,false)==4&&imageNeed(1,0,true,false)==16&&imageNeed(8,0,true,true)==8);
        picture([&]{assert(video(a)&&video(late));});
        left=nativeMock::videoSpace;nativeMock::videoSpace=videoReserve;made=copies();
        const auto needy=image(6,{16,16,TextureFormat::rgba8});const auto plain=image(7,fourBits);
        // Two bytes a texel make way for four only once their bytes suffice.
        picture([&]{assert(!video(needy)&&!video(plain));});
        picture([&]{assert(video(a)&&video(late)&&!video(needy)&&!video(plain)&&copies()==made);});
        nativeMock::videoSpace=videoReserve+needy.texels.size()-late.texels.size();
        assert(r->release(needy.handle));picture(nothing);
        const auto again=image(8,{16,16,TextureFormat::rgba8});
        picture([&]{assert(!video(again));});
        for(unsigned n=0;n<4;++n)picture([&]{assert(video(again)&&!video(late));});
        // One out of sight for sixty pictures makes way for a new one.
        for(unsigned n=0;n<60;++n)picture([&]{(void)video(late);});
        const auto fresh=image(9,wide);made=copies();
        picture([&]{assert(!video(fresh));});picture([&]{assert(video(fresh)&&!video(again)&&copies()==made+1);});
        assert(r->release(fresh.handle));picture(nothing);
        imagesByNeed=false;
        picture([&]{assert(!video(late)&&!video(again));});
        picture([&]{assert(video(late)&&!video(again));});
        imagesByNeed=true;
        for(const auto& i:{needy,plain,again})(void)r->release(i.handle);
        nativeMock::videoSpace+=left-videoReserve-needy.texels.size()+late.texels.size();
        for(unsigned n=0;n<4;++n)picture([&]{(void)video(a);(void)video(late);});
        assert(r->statistics().videoImages==2);
    }
    {   // Bytes enough, in pieces too small: the others make way in vain, once.
        // Then all go out and come back, the one that needs it most first.
        const auto big=image(6,{32,32,TextureFormat::rgba8});nativeMock::videoPiece=big.texels.size()-1;
        picture([&]{assert(video(a)&&video(late)&&!video(big));});
        picture([&]{assert(!video(big)&&!video(a));});
        nativeMock::videoPiece=~std::size_t(0);
        picture([&]{assert(!video(big)&&!video(a)&&!video(late));});
        picture([&]{assert(video(big)&&video(a)&&video(late));});
        made=copies();for(unsigned n=0;n<4;++n)picture([&]{assert(video(big)&&video(a));});assert(copies()==made);
        assert(r->release(big.handle));picture(nothing);
    }
    // A copy the queue refuses, or has no place for: the memory goes back and
    // the draws go on with the linear bytes.
    left=nativeMock::videoSpace;const auto broken=image(7,wide),stuck=image(8,wide);
    nativeMock::failCopyAt=copies()+1;picture([&]{assert(!video(broken));});
    picture([&]{assert(!video(broken)&&!video(stuck)&&nativeMock::videoSpace==left);});nativeMock::failCopyAt=0;
    queueRoom=false;picture([&]{assert(!video(stuck)&&nativeMock::videoSpace==left);});queueRoom=true;
    assert(r->statistics().videoImages==2);
    assert(r->begin(&target)&&r->end());nativeMock::complete();videoImages=level;
    assert(r->releaseAfterContextDestroyed()&&nativeMock::video.empty()&&nativeMock::videoSpace==space&&nativeMock::allocations.empty());
    std::puts("PASS images in video memory: copied as the picture after their first draw starts, the same bytes, unit 1 and the CPU on the linear ones where they must, eight copies or 256 KB a picture, refused ones asked for again once a copy goes, one that nobody has drawn for 128 pictures gives way, memory back after the last picture that reads it");
}
// Who makes way for an image: the cheapest run of neighbours in one bank.
static void imagesMakeWay(){
    constexpr std::uintptr_t a=0x1f000000,b=0x1f300000;const auto best=[](std::vector<CopyPlace> v,std::size_t bytes,std::size_t spare,std::uint64_t worth){
        const auto s=cheapestStretch(v.size(),bytes,spare,worth,[&](std::size_t n){return v[n];});return std::pair{s.first,s.count};};
    using P=std::pair<std::size_t,std::size_t>;
    assert(best({},256,0,9)==(P{0,0}));
    // Two cheap ones apart do not make one piece; the two beside each other do.
    const std::vector<CopyPlace> v{{a,128,1,true},{a+128,128,90,false},{a+256,128,4,true},{a+384,128,5,true},{a+512,128,1,true}};
    assert(best(v,128,0,99)==(P{0,1})&&best(v,256,0,99)==(P{3,2})&&best(v,384,0,99)==(P{2,3})&&best(v,512,0,99)==(P{0,0}));
    assert(best(v,256,0,6)==(P{0,0})&&best(v,256,0,7)==(P{3,2})&&best(v,256,128,99)==(P{4,1}));
    // Free bytes beside a run count, but not the reserve, nor over the banks.
    const std::vector<CopyPlace> gap{{a,128,9,false},{a+256,128,3,true},{a+512,128,9,false}};
    assert(best(gap,384,256,99)==(P{1,1})&&best(gap,384,128,99)==(P{0,0})&&best(gap,512,512,99)==(P{0,0}));
    assert(best({{b-128,128,1,true},{b,128,1,true}},256,0,99)==(P{0,0})&&best({{b-128,128,1,true},{b,128,2,true}},256,128,99)==(P{1,1}));
    std::puts("PASS who makes way for an image: neighbours that leave one piece, the cheapest, for less than it brings");
}
// Meshes copied the same way (renderer.hpp videoMeshes), their vertices and
// their lists apart, into a place of their own that the ones drawn most for
// each byte have (mesh_choice.hpp). The processor keeps the linear bytes. The
// whole engine test also runs with every mesh copied (DUSK_MESHES, main), which
// draws every kind of mesh from its copy.
struct MeshScene {
    VideoMeshes level;unsigned place,period;
    static inline bool queueRoom=true;
    std::unique_ptr<Renderer> r=std::make_unique<Renderer>();
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    MaterialHandle one;
    explicit MeshScene(unsigned bytes,VideoMeshes first=VideoMeshes::read):level(videoMeshes.exchange(first)),place(videoMeshPlace.exchange(bytes)),period(std::exchange(meshChoicePeriod,1u)){
        queueRoom=true;Limits limits;limits.drawsPerFrame=512;limits.commandBytes=3<<20;limits.reserveCapture=+[]{return queueRoom;};
        const bool ready=r->initialize(limits);assert(ready);one=r->createMaterial(Material::vertexColor());assert(one);
    }
    ~MeshScene(){
        videoMeshes=level;videoMeshPlace=place;meshChoicePeriod=period;
        const bool gone=r->releaseAfterContextDestroyed();assert(gone&&nativeMock::allocations.empty()&&nativeMock::video.empty());
    }
    struct Made {
        MeshHandle handle;std::vector<Vertex> corners;std::vector<std::uint16_t> list;
        std::size_t vertexBytes()const{return align16(corners.size()*sizeof(Vertex));}
        std::size_t listBytes()const{return align16(list.size()*2);}
        std::size_t bytes()const{return vertexBytes()+listBytes();}
        static std::size_t placed(std::size_t n){return (n+127)&~std::size_t(127);}
    };
    Made make(unsigned n,unsigned squares=1){
        Made m;for(unsigned k=0;k<squares;++k){
            for(auto v:vertices()){v.position[0]+=2.f*k;v.position[2]=float(n);m.corners.push_back(v);}
            for(auto i:indices)m.list.push_back(std::uint16_t(i+4*k));
        }
        m.handle=r->createMesh(m.corners,m.list);assert(m.handle);return m;
    }
    template<class F> void picture(F&& body){
        const bool begun=r->begin(&target);assert(begun);body();const bool ended=r->end();assert(ended);nativeMock::complete();
    }
    // Draws the mesh, checks the bytes the PICA gets and tells what it reads
    // from VRAM: 2 its vertices, 1 its list.
    unsigned video(const Made& m){
        nativeMock::traceDraws=true;nativeMock::traceSize=0;
        const bool drawn=r->draw(m.handle,one,{},uniforms());assert(drawn&&nativeMock::traceSize==1);
        nativeMock::traceDraws=false;const auto& t=nativeMock::drawTrace[0];
        assert(t.count==m.list.size()&&!std::memcmp(t.vertices,m.corners.data(),m.corners.size()*sizeof(Vertex))&&!std::memcmp(t.indices,m.list.data(),m.list.size()*2));
        return 2u*nativeMock::inVideo(t.vertices)+nativeMock::inVideo(t.indices);
    }
};
void meshesInVideoMemory(){
    using nativeMock::inVideo;using Made=MeshScene::Made;LinearImages linear;
    const auto copies=[]{return nativeMock::videoCopies;};const auto nothing=[]{};
    const auto space=nativeMock::videoSpace;constexpr unsigned place=128u<<10;
    {
        MeshScene s(place,VideoMeshes::off);auto& r=*s.r;const auto first=copies();
        const auto a=s.make(1),b=s.make(2,3);
        for(unsigned n=0;n<3;++n)s.picture([&]{assert(!s.video(a)&&!s.video(b));});
        assert(copies()==first&&nativeMock::video.empty());
        // Made: the place is taken once, the parts of what one picture drew are
        // copied as the next starts, and nobody reads them.
        videoMeshes=VideoMeshes::made;
        s.picture([&]{assert(!s.video(a)&&!s.video(a)&&!s.video(b)&&copies()==first&&nativeMock::videoSpace==space-place);});
        s.picture([&]{assert(copies()==first+4&&!s.video(a)&&!s.video(b));});
        assert(r.statistics().videoMeshes==4&&r.statistics().videoMeshBytes==a.bytes()+b.bytes()&&nativeMock::videoSpace==space-place);
        // The vertices alone, all of it, and back: the same draws, from one picture to the next.
        videoMeshes=VideoMeshes::vertices;s.picture([&]{assert(s.video(a)==2&&s.video(b)==2);});
        videoMeshes=VideoMeshes::read;s.picture([&]{assert(s.video(a)==3&&s.video(b)==3&&s.video(a)==3&&copies()==first+4);});
        for(const auto other:{VideoMeshes::made,VideoMeshes::off}){videoMeshes=other;s.picture([&]{assert(!s.video(a)&&!s.video(b));});}
        const auto late=s.make(3);
        for(unsigned n=0;n<2;++n)s.picture([&]{assert(!s.video(late)&&copies()==first+4);});
        videoMeshes=VideoMeshes::read;
        s.picture([&]{assert(s.video(a)==3&&s.video(b)==3&&!s.video(late));});s.picture([&]{assert(s.video(late)==3&&copies()==first+6);});
        // A mesh from outside the renderer's own memory is never sent elsewhere.
        s.picture([&]{
            const auto corners=vertices();assert(s.video(a)==3&&r.drawTransient(corners,indices,s.one,{},uniforms())&&!inVideo(nativeMock::buffer.data)&&s.video(a)==3);
        });
        {   // The samples of a moving surface stay in linear memory: a draw reads one frame of many.
            const auto v=vertices();const std::size_t frame=align16(v.size()*4);std::vector<std::byte> samples(frame*motionPhases(64));
            for(std::size_t f=0;f<motionPhases(64);++f)for(std::size_t n=0;n<v.size();++n){auto* row=samples.data()+f*frame+4*n;row[0]=std::byte{255};row[1]=std::byte(f);row[2]=std::byte(n);row[3]=std::byte{128};}
            const auto moving=r.testMotionMesh(v,indices,64,samples);const auto wet=r.createMaterial(Material::textured(0));
            const std::array<std::byte,64> grey{};const auto image=r.createTexture({8,8,TextureFormat::l8},grey,true);assert(moving&&wet&&image);
            const auto sampled=[&](float phase){
                auto u=uniforms();u.motionWidth=64;u.motionPhase=phase;const bool drawn=r.draw(moving,wet,{image,{},{}},u);assert(drawn);
                const auto* p=static_cast<const std::byte*>(nativeMock::buffer.motion);
                assert(p&&!std::memcmp(p,samples.data()+unsigned(phase*motionPhases(64))*frame,4*v.size())&&!inVideo(p));return inVideo(nativeMock::buffer.data);
            };
            s.picture([&]{assert(!sampled(0));});s.picture([&]{assert(sampled(0)&&sampled(.3f)&&sampled(.99f));});
            assert(r.release(moving)&&r.release(wet)&&r.release(image));s.picture(nothing);
        }
        {   // A long mesh in part out of view: the list's own range from the copy,
            // or a list without the gap in linear memory with the copy's vertices.
            std::vector<Vertex> corners;std::vector<std::uint16_t> list;
            constexpr unsigned third=128;const std::array<float,3> across{-.5f,40.f,.5f}; // The middle third is out of view.
            for(unsigned n=0;n<3*third;++n){
                for(auto i:indices)list.push_back(std::uint16_t(i+corners.size()));
                for(auto v:vertices()){v.position={across[n/third]+.1f*v.position[0],-.9f+.01f*float(n%third)+.005f*v.position[1],-.5f};corners.push_back(v);}
            }
            const auto wall=r.createMesh(corners,list);assert(wall);
            const auto shown=[&](float shift){ // The list the PICA gets, and whether it and the vertices are in VRAM.
                auto u=uniforms();u.viewProjection[0][3]=shift;nativeMock::traceDraws=true;nativeMock::traceSize=0;
                const bool drawn=r.testModelDraw(wall,s.one,{},u);assert(drawn&&nativeMock::traceSize==1);nativeMock::traceDraws=false;
                const auto& t=nativeMock::drawTrace[0];const auto* p=static_cast<const std::uint16_t*>(t.indices);
                assert(!std::memcmp(t.vertices,corners.data(),corners.size()*sizeof(Vertex)));
                struct Shown {std::vector<std::uint16_t> list;bool vertices,indices;};
                return Shown{{p,p+t.count},inVideo(t.vertices),inVideo(t.indices)};
            };
            std::vector<std::uint16_t> ends(list.begin(),list.begin()+6*third);ends.insert(ends.end(),list.end()-6*third,list.end());
            for(const bool copied:{false,true})s.picture([&]{
                const auto gap=shown(0),last=shown(-1.f);
                assert(gap.vertices==copied&&!gap.indices&&gap.list==ends);
                assert(last.vertices==copied&&last.indices==copied&&last.list==std::vector<std::uint16_t>(list.end()-6*third,list.end()));
            });
            assert(r.release(wall));s.picture(nothing);
        }
        {   // The lists of fewer triangles (level_map.hpp) go apart from the
            // mesh's own: far away only they are read, near only the other.
            const LevelRun head{.pictures=1,.bones=1};const Level fewer{.01f,48,3};const BoneBox box{{0,0,0},{1,1,0}};const std::array<std::uint16_t,3> few{2,1,0};
            alignas(16) std::array<std::byte,64> run{};
            std::memcpy(run.data(),&head,sizeof head);std::memcpy(run.data()+8,&fewer,sizeof fewer);std::memcpy(run.data()+20,&box,sizeof box);std::memcpy(run.data()+48,few.data(),sizeof few);
            const auto v=vertices();GeometryInfo info;const bool sound=inspectGeometry(v,indices,info);assert(sound);
            const auto model=r.testLevels(std::as_bytes(std::span(v)),std::as_bytes(std::span(indices)),info,run);assert(model);
            const std::size_t corners=align16(sizeof v),whole=align16(sizeof indices);
            // 2 its vertices are read from VRAM, 1 the list it is drawn with.
            const auto shown=[&](bool far){
                auto u=uniforms();u.viewProjection={Row{1.2f,0,0,0},Row{0,1.7f,0,0},Row{0,0,0,-1},Row{0,0,-1,0}};u.palette=Palette::identity();u.palette.position[2][3]=far?-1000:-1;
                nativeMock::traceDraws=true;nativeMock::traceSize=0;const bool drawn=r.testModelPart(1,model,s.one,{},u);nativeMock::traceDraws=false;
                const auto& t=nativeMock::drawTrace[0];assert(drawn&&nativeMock::traceSize==1&&!std::memcmp(t.vertices,v.data(),sizeof v));
                if(far)assert(t.count==3&&!std::memcmp(t.indices,few.data(),sizeof few));
                else assert(t.count==6&&!std::memcmp(t.indices,indices.data(),sizeof indices));
                return 2u*inVideo(t.vertices)+inVideo(t.indices);
            };
            const auto start=copies();const auto before=r.statistics().videoMeshBytes;
            s.picture([&]{assert(!shown(true));});
            for(unsigned n=0;n<3;++n)s.picture([&]{assert(shown(true)==3&&copies()==start+2);});
            assert(r.statistics().videoMeshBytes==before+corners+run.size());
            // It comes near: a band of pictures later it is whole, and its own list follows.
            unsigned pictures=0,seen=0;const auto near=[&]{ // The whole list drawn, whether or not the PICA has it.
                auto u=uniforms();u.viewProjection={Row{1.2f,0,0,0},Row{0,1.7f,0,0},Row{0,0,0,-1},Row{0,0,-1,0}};u.palette=Palette::identity();u.palette.position[2][3]=-1;
                nativeMock::traceDraws=true;nativeMock::traceSize=0;const bool drawn=r.testModelPart(1,model,s.one,{},u);nativeMock::traceDraws=false;
                const auto& t=nativeMock::drawTrace[0];assert(drawn&&nativeMock::traceSize==1&&inVideo(t.vertices));seen=t.count==6?1u+inVideo(t.indices):0u;
            };
            while(seen!=2){s.picture(near);++pictures;assert(pictures<8);}
            assert(copies()==start+3&&r.statistics().videoMeshBytes==before+corners+whole+run.size());
            // The vertices alone from the copy: both kinds of list stay.
            videoMeshes=VideoMeshes::vertices;s.picture([&]{assert(shown(false)==2);});videoMeshes=VideoMeshes::read;s.picture([&]{assert(shown(false)==3);});
            assert(r.release(model));s.picture(nothing);s.picture([&]{assert(r.statistics().videoMeshBytes==before);});
        }
        // Given back: the picture on its way may read the copy, and what takes
        // its slot starts with nothing drawn.
        const auto held=r.statistics().videoMeshBytes;
        s.picture([&]{assert(s.video(b)==3&&r.release(b.handle)&&r.statistics().videoMeshBytes==held);});
        s.picture([&]{assert(r.statistics().videoMeshBytes==held-b.bytes()&&s.video(a)==3&&s.video(late)==3);});
        auto made=copies();const auto next=s.make(4);
        for(unsigned n=0;n<3;++n)s.picture([&]{assert(copies()==made);});
        s.picture([&]{assert(!s.video(next));});assert(r.release(next.handle));s.picture([&]{assert(copies()==made);});
        // The queue has no place for the copy, or refuses it: the linear bytes,
        // and asked for again in the next picture.
        const auto stuck=s.make(5);
        s.picture([&]{assert(!s.video(stuck));});MeshScene::queueRoom=false;
        for(unsigned n=0;n<2;++n)s.picture([&]{assert(!s.video(stuck)&&copies()==made);});MeshScene::queueRoom=true;
        nativeMock::failCopyAt=made+1;s.picture([&]{assert(!s.video(stuck)&&copies()==made+1);});nativeMock::failCopyAt=0;
        s.picture([&]{assert(s.video(stuck)==3&&copies()==made+3);});
        // A picture with two eyes takes nothing back from here.
        dusk::native::stereo::hostPair=true;s.picture([&]{assert(s.video(a)==3&&s.video(stuck)==3);});dusk::native::stereo::hostPair=false;
        {   // Eight copies a picture.
            made=copies();std::vector<Made> many;for(unsigned n=0;n<20;++n)many.push_back(s.make(10+n));
            s.picture([&]{for(const auto& m:many)assert(!s.video(m));});
            for(unsigned n=8;n<=40;n+=8)s.picture([&]{assert(copies()==made+n);for(const auto& m:many)s.video(m);});
            s.picture([&]{for(const auto& m:many)assert(s.video(m)==3);assert(copies()==made+40);});
        }
    }
    {   // No memory left for the place: everything stays where it is.
        const auto left=std::exchange(nativeMock::videoSpace,videoReserve+place-1);MeshScene s(place);const auto a=s.make(1);
        for(unsigned n=0;n<4;++n)s.picture([&]{assert(!s.video(a)&&nativeMock::video.empty());});
        nativeMock::videoSpace=left;s.picture([&]{assert(!s.video(a));});
    }
    assert(nativeMock::videoSpace==space);
    std::puts("PASS meshes in video memory: vertices, lists and lists of fewer triangles each copied as the picture after their first draw starts, read from there with the same bytes, motion samples and cut lists where they were, eight copies a picture, asked for again after a refusal, one place taken once and given back");
}
// Who has the place, when it does not hold them all.
void meshesShareTheirPlace(){
    using Made=MeshScene::Made;LinearImages linear;const auto placed=[](std::size_t n){return Made::placed(n);};
    const auto copies=[]{return nativeMock::videoCopies;};
    const auto space=nativeMock::videoSpace;
    {   // Room for both lists and the vertices of one: the lists first, the
        // vertices of the one drawn more.
        Made model;model.corners.resize(80);model.list.resize(120); // As make(n,20).
        const unsigned room=unsigned(2*placed(model.listBytes())+placed(model.vertexBytes()));
        MeshScene s(room);const auto a=s.make(1,20),b=s.make(2,20);
        const auto draws=[&](unsigned timesA,unsigned timesB){
            std::array<unsigned,2> at{};s.picture([&]{for(unsigned n=0;n<timesA;++n)at[0]=s.video(a);for(unsigned n=0;n<timesB;++n)at[1]=s.video(b);});return at;
        };
        draws(3,1);
        const auto made=copies();
        assert((draws(3,1)==std::array<unsigned,2>{3,1})&&copies()==made+3);
        for(unsigned n=0;n<20;++n)assert((draws(3,1)==std::array<unsigned,2>{3,1}));
        assert(copies()==made+3);
        // The other way round: they change places once.
        unsigned pictures=0;while(draws(1,3)[1]!=3){++pictures;assert(pictures<8);}
        for(unsigned n=0;n<20;++n)assert((draws(1,3)==std::array<unsigned,2>{1,3}));
        assert(pictures>1&&copies()==made+4);
        // About as much each: they do not take turns.
        for(unsigned n=0;n<10;++n)draws(2,2);
        const auto held=draws(2,2);const auto now=copies();
        for(unsigned n=0;n<20;++n)assert(draws(n&1?1:2,n&1?2:1)==held);
        assert(copies()==now&&held[1]==3);
        // Nobody draws b any more: its vertices stay until a's need the room.
        for(unsigned n=0;n<30;++n)draws(1,0);
        assert((draws(1,0)[0]==3)&&copies()==now+1);
        // Nobody draws anything: long after, both copies of a are still
        // there, and a third mesh finds the room it needs.
        for(unsigned n=0;n<60;++n)draws(0,0);
        const auto c=s.make(3,20);const auto before=copies();
        s.picture([&]{assert(!s.video(c));});s.picture([&]{assert(s.video(c)==3&&copies()==before+2);});
    }
    {   // Sizes that leave gaps: whatever was drawn, soon the best for each
        // byte are all there, never more than fits, and always the same bytes.
        std::mt19937 random(7);constexpr unsigned room=24<<10;
        MeshScene s(room);auto& r=*s.r;std::vector<Made> all;
        for(unsigned n=0;n<24;++n)all.push_back(s.make(n,1+random()%24));
        for(unsigned round=0;round<40;++round){
            std::vector<unsigned> times(all.size());for(auto& t:times)t=random()%3?0:1+random()%5;
            std::vector<unsigned> at(all.size());
            for(unsigned n=0;n<48;++n)s.picture([&]{
                for(std::size_t m=0;m<all.size();++m)for(unsigned k=0;k<times[m];++k)at[m]=s.video(all[m]);
                assert(r.statistics().videoMeshBytes<=room);
            });
            // By hand: the best first, what does not fit leaves its turn.
            struct Part {double worth;std::size_t bytes;unsigned indices;};std::vector<Part> parts;
            double held=0,best=0;
            for(std::size_t m=0;m<all.size();++m)if(times[m]){
                const unsigned drawn=unsigned(times[m]*all[m].list.size());
                for(const auto bytes:{placed(all[m].vertexBytes()),placed(all[m].listBytes())})parts.push_back({double(drawn)/double(bytes),bytes,drawn});
                held+=drawn*double((at[m]>>1)+(at[m]&1));
            }
            std::sort(parts.begin(),parts.end(),[](const Part& x,const Part& y){return x.worth>y.worth;});
            std::size_t left=room;for(const auto& p:parts)if(p.bytes<=left){left-=p.bytes;best+=p.indices;}
            assert(held>=best*8/9&&held<=best*9/8);
        }
        assert(r.statistics().videoMeshRefused); // There were gaps, and the place was filled again.
    }
    {   // The choice alone: every one that is wanted fits, and none left out would have in its turn.
        std::mt19937 random(11);
        for(unsigned round=0;round<500;++round){
            std::vector<MeshPiece> pieces(random()%60);const std::size_t room=random()%40000;
            for(std::size_t n=0;n<pieces.size();++n){
                auto& p=pieces[n];p.mesh=unsigned(n/meshParts);p.part=MeshPart(n%meshParts);p.bytes=128*(1+random()%80);p.indices=random()%3?random()%5000:0;
                p.placed=random()&1;p.worth=worthOf(p.indices,p.bytes,p.placed);
            }
            auto chosen=pieces;choosePieces(chosen,room);assert(chosen.size()==pieces.size());
            std::size_t left=room;
            for(std::size_t n=0;n<chosen.size();++n){
                const auto& p=chosen[n];assert(!n||chosen[n-1].worth>=p.worth);
                assert(p.wanted==(p.indices&&p.bytes<=left));if(p.wanted)left-=p.bytes;
            }
            const auto some=shareOf(chosen,room),whole=shareOf(chosen,~std::size_t(0));
            assert(some.vertices<=whole.vertices&&some.lists<=whole.lists&&(whole.vertices==0||std::abs(whole.vertices-1)<1e-6f));
        }
    }
    assert(nativeMock::videoSpace==space);
    std::puts("PASS meshes share their place: the most drawn for each byte have it, lists before vertices, two alike do not take turns, a copy nobody wants stays until its room is needed, gaps are closed");
}
// Memory lent to the images (VideoLoan) against a search of every gap.
void loanedMemory(){
    alignas(128) static std::array<std::byte,8192> first,second;
    struct Piece {std::byte* at;std::size_t bytes;};
    const std::array<Piece,2> places{{{first.data()+16,8000},{second.data(),5000}}};
    VideoLoan loan;loan.lend(nullptr,512);for(const auto& p:places)loan.lend(p.at,p.bytes);
    std::vector<Piece> taken;std::minstd_rand random(3);std::size_t used=0;unsigned full=0;
    const auto gap=[&](std::size_t bytes)->std::byte*{
        for(const auto& p:places)for(auto* at=p.at;at+bytes<=p.at+p.bytes;at+=16){
            if(reinterpret_cast<std::uintptr_t>(at)%128)continue;
            if(std::none_of(taken.begin(),taken.end(),[&](const Piece& t){return at<t.at+t.bytes&&t.at<at+bytes;}))return at;
        }
        return nullptr;
    };
    assert(!loan.take(0)&&!loan.take(8000)&&loan.take(7872)==first.data()+128);loan.give(first.data()+128);
    for(unsigned n=0;n<20000;++n){
        if(random()%5<3){
            const std::size_t bytes=16*(1+random()%80);auto* const expected=gap(bytes);
            assert(loan.take(bytes)==expected);
            if(expected){taken.push_back({expected,bytes});used+=bytes;}else ++full;
        }else if(!taken.empty()){
            const auto it=taken.begin()+random()%taken.size();
            loan.give(it->at);used-=it->bytes;taken.erase(it);
        }
        assert(loan.usedBytes()==used);
    }
    assert(full>1000&&loan.holds(first.data()+16)&&loan.holds(first.data()+8015)&&!loan.holds(first.data()+15)&&!loan.holds(first.data()+8016)&&loan.holds(second.data()+4999)&&!loan.holds(second.data()+5000));
    std::puts("PASS lent memory: the first gap from a multiple of 128 on, 20,000 pieces taken and given back");
}
// The second eye's memory: the images' while a picture has one eye, and
// nobody's from the start of the first picture with two.
void imagesInLentMemory(){
    LinearMeshes linearMeshes;const auto level=videoImages.exchange(VideoImages::read);
    Limits limits;limits.drawsPerFrame=128;limits.commandBytes=1<<20;
    auto r=std::make_unique<Renderer>();assert(r->initialize(limits));
    C3D_RenderTarget target{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    const auto corners=vertices();const auto mesh=r->createMesh(corners,indices);const auto material=r->createMaterial(Material::textured(0));assert(mesh&&material);
    constexpr TextureInfo info{16,16,TextureFormat::rgb565};constexpr std::size_t bytes=512;
    auto* const lent=static_cast<std::byte*>(vramMemAlign(2*bytes,128));r->lendVideo(lent,2*bytes);
    const auto space=nativeMock::videoSpace;
    struct Image {TextureHandle handle;std::vector<std::byte> texels;};
    const auto image=[&](unsigned n){
        Image i{{},std::vector<std::byte>(bytes)};for(std::size_t b=0;b<bytes;++b)i.texels[b]=std::byte(n*29+b*5);
        i.handle=r->createTexture(info,i.texels,true);assert(i.handle);return i;
    };
    enum Where {linear,own,loaned};
    const auto where=[&](const Image& i){
        assert(r->draw(mesh,material,{i.handle,{},{}},uniforms()));const auto* p=static_cast<const std::byte*>(nativeMock::textures[0]->data);
        assert(!std::memcmp(p,i.texels.data(),bytes));return !nativeMock::inVideo(p)?linear:p>=lent&&p<lent+2*bytes?loaned:own;
    };
    const auto picture=[&](auto&& body){assert(r->begin(&target));body();assert(r->end());nativeMock::complete();};
    const auto a=image(1),b=image(2),c=image(3),d=image(4),e=image(5);
    picture([&]{assert(where(a)==linear&&where(b)==linear&&where(c)==linear);});
    picture([&]{assert(where(a)==loaned&&where(b)==loaned&&where(c)==own&&nativeMock::videoSpace==space-bytes);});
    // Given back by an image that goes, and taken by the next.
    assert(r->release(a.handle));picture([&]{assert(where(d)==linear);});picture([&]{assert(where(b)==loaned&&where(d)==loaned&&nativeMock::videoSpace==space-bytes);});
    // Two eyes: from this very picture on no draw reads the loan, and its
    // images go to memory of their own if there is some.
    dusk::native::stereo::hostPair=true;nativeMock::videoSpace=videoReserve+bytes;
    picture([&]{assert(where(b)==linear&&where(c)==own&&where(d)==linear);});
    picture([&]{assert(where(b)==own&&where(d)==linear&&where(e)==linear&&where(c)==own);});
    picture([&]{assert(where(d)==linear&&where(e)==linear);});
    // One eye again: the two there was no room for take the loan.
    dusk::native::stereo::hostPair=false;
    picture([&]{assert(where(d)==linear&&where(e)==linear);});
    picture([&]{assert(where(b)==own&&where(c)==own&&where(d)==loaned&&where(e)==loaned&&r->statistics().videoImages==4);});
    nativeMock::videoSpace+=space-videoReserve-2*bytes;
    assert(r->begin(&target)&&r->end());nativeMock::complete();videoImages=level;
    assert(r->releaseAfterContextDestroyed()&&nativeMock::videoSpace==space&&nativeMock::allocations.empty());
    vramFree(lent);assert(nativeMock::video.empty());
    std::puts("PASS images in the second eye's memory: taken first with one eye, read by no draw of a picture with two, taken again after");
}
