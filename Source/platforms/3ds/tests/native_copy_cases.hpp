#pragma once
#include "native_first_use_cases.hpp"
#include "native_repeat_cases.hpp"
// The copies of the frame that a picture asks for (game_draw.cpp takeSnapshot),
// through the actual queue records: each is taken while something reads that
// one, and its first reader has the copy asked for last, never an older one.
// Then what a copy holds, in each of its sizes (snapshot_layout.hpp).
namespace {
alignas(4) const std::array<std::uint8_t,32> frameImage{}; // The game's one copy image.
// Request n of a picture, told apart by where its rectangle starts.
void askCopy(unsigned n,bool immediate=false){
    game::SnapshotCopy c;c.left=float(8*n);c.sourceWidth=c.canvasWidth=608;c.sourceHeight=c.canvasHeight=448;
    c.width=c.imageWidth=304;c.height=c.imageHeight=224;(void)game::takeSnapshot(frameImage.data(),c,immediate);
}
void readCopy(MaterialHandle mist){images::View v;if(game::flatImage(frameImage.data(),v))firstUse::drawView(v,mist);}
// On the console the transfer engine fills the scratch image.
void fillScratch(){for(const auto& [at,bytes]:nativeMock::allocations)if(bytes==256*512*4)GSPGPU_FlushDataCache(at,bytes);}
struct CopyReader {
    // Shape 0: two parts. Shape 1: thirty, past a record's 24. The part of
    // `reads` projects the copy, as GameAssets::produce leaves it.
    static constexpr bool reads(unsigned slot){return slot==1||slot==30;}
    static bool produce(const void*,unsigned slot,DrawUniforms& u,void*) noexcept {
        u=uniforms();u.palette.count=3;u.material.suppliedMask=1;
        float x=0,y=0;
        if(reads(slot))(game::sceneSnapshotScale(x,y)?u.sceneSnapshot=true:u.waitingForCopy=true);
        return true;
    }
};
void frameCopies(Renderer& r,C3D_RenderTarget& surface,const MeshPack& geometry,const MaterialPack& fragments,const TexturePack& pixels){
    using namespace firstUse;
    records.clear();drawOn=&surface;game::setDrawQueue(push,run);
    fillScratch();
    std::vector<PartBinding> parts;std::vector<unsigned> shapes;
    for(unsigned n=0;n<32;++n){PartBinding p;p.mesh=3;p.material=23;p.samplerMask=1;p.uniformSlot=n;parts.push_back(p);shapes.push_back(n>1);}
    const int water{};auto model=std::make_unique<Model>();
    assert(model->load(r,geometry,fragments,pixels,parts)&&game::bindings().bind(&water,*model,shapes,CopyReader::produce,nullptr));
    const auto mist=r.createMaterial(Material::textured(0));assert(mist);
    const auto shape=[&](unsigned n){
        assert(game::beginQueuedPass(&surface)&&game::queueShape(&water,n)==game::Queued::queued);game::endQueuedPass();};
    // The picture's records: a copy by its request, w a model's (W: a part of
    // it waits for a copy), m a flat one.
    const auto close=[&]{
        std::string told;
        for(const auto& w:records){
            QueuedHead head;std::memcpy(&head,w.data(),sizeof head);std::uint32_t repeats=0;
            if(head.kind==QueuedKind::snapshot){
                Vertex corner;std::memcpy(static_cast<void*>(&corner),reinterpret_cast<const std::byte*>(w.data())+sizeof head,sizeof corner);
                told+=char('0'+std::lround((1-corner.uv[0][1])*512*608/400/8));
            }else if(head.kind==QueuedKind::flat)told+='m';
            else{const auto slots=queuedSlots(w,repeats);told+=std::any_of(slots.begin(),slots.end(),[](const auto& u){return u.waitingForCopy;})?'W':'w';}
        }
        firstUse::close();return told;
    };
    constexpr unsigned none=9;
    // As m_Do_graphic.cpp: the first request, the refracting water, the second,
    // the mist. `film`: a model of an earlier list (around Hyrule Castle).
    const auto picture=[&](unsigned waterShape,bool misty,bool film=false){
        open();nativeCameraFrame(surface);
        if(film)shape(0);
        askCopy(0);if(waterShape!=none)shape(waterShape);
        askCopy(1);if(misty)readCopy(mist);
        return close();
    };
    unsigned pictures=0;
    const auto always=[&](unsigned count,const char* told,unsigned waterShape,bool misty,bool film=false){
        while(count--){const auto is=picture(waterShape,misty,film);if(is!=told)std::printf("picture %u: %s, not %s\n",pictures,is.c_str(),told);assert(is==told);++pictures;}
    };
    const auto before=game::snapshotStatistics();
    always(3,"",none,false);
    always(50,"0w",0,false);           // One copy a picture, from the first with water in view on.
    always(50,"0w1m",0,true);          // Mist too: two, the right one from its first picture on.
    always(30,"0w1",0,false);always(9,"0w",0,false);
    always(30,"01m",none,true);always(9,"1m",none,true);
    always(9,"0w1m",0,true);           // The water comes into view: no part of it waits.
    always(30,"01",none,false);always(9,"",none,false);
    always(1,"w0w",1,false);always(9,"0ww",1,false); // The part that reads is in the shape's second record.
    always(30,"0",none,false);
    always(1,"W1",none,false,true);always(9,"w1",none,false,true); // It reads the last copy of the picture before.
    always(29,"1",none,false);always(1,"",none,false);
    // A menu's or a fade's copy is taken at once and read by later pictures.
    open();askCopy(0);askCopy(1);askCopy(7,true);assert(close()=="7");
    for(unsigned n=0;n<40;++n){open();readCopy(mist);assert(close()=="m");}
    always(1,"",none,false);
    const auto after=game::snapshotStatistics();
    assert(after.refused==before.refused&&after.taken+after.skipped-before.taken-before.skipped==2*pictures+3);
    game::setDrawQueue(nullptr,nullptr);
    open();assert(game::bindings().forget(&water)&&model->unload()&&r.release(mist));firstUse::close();
    std::printf("PASS frame copies: %u pictures through the actual queue; each of a picture's copies taken while something reads that one, water one a picture, mist and water two; "
                "a reader's first picture has the copy asked for last, put before its record; a menu's copy keeps none of the scene's\n",pictures);
}
// The sizes a picture's first copy can have: half the screen, and in the
// diagnostic build those of the A/B "snapshothalf" and "snapshotsize".
#if defined(DUSK_GAME_DIAGNOSTICS)
constexpr snapshot::Size copySizes[]{snapshot::Size::half,snapshot::Size::disc,snapshot::Size::lcd};
#else
constexpr snapshot::Size copySizes[]{snapshot::Size::half};
#endif
// The image a copy leaves, made here from its quads. A reader looks at it in
// its own place on the screen, up to 16 texels of the disc's copy off, through
// the linear filter: it must find the frame with its last column and row
// repeated on and on, as when the quads covered the whole storage.
void copiedImage(const std::vector<std::uint32_t>& record,const snapshot::Layout& scale,bool linear){
    constexpr int storageW=512,storageH=256;
    packedCase::Random g{407};std::vector<float> frame(240*400);for(auto& x:frame)x=g.in(0,255);
    // As in the scratch image: a row is a column of the screen, from its lowest pixel up.
    const auto pixel=[&](int column,int row){assert(column>=0&&column<240&&row>=0&&row<400);return frame[std::size_t(row*240+column)];};
    const auto filtered=[](const auto& at,float x,float y){
        x-=.5f;y-=.5f;const int c=int(std::floor(x)),r=int(std::floor(y));const float a=x-c,b=y-r;float sum=0;
        for(int k=0;k<4;++k){const float w=(k&1?a:1-a)*(k&2?b:1-b);if(w>1e-3f)sum+=w*at(c+(k&1),r+(k>>1));}
        return sum;
    };
    std::array<Vertex,16> v;std::uint32_t quads;const auto* bytes=reinterpret_cast<const std::byte*>(record.data())+sizeof(QueuedHead);
    std::memcpy(static_cast<void*>(v.data()),bytes,sizeof v);std::memcpy(&quads,bytes+sizeof v+24*2,4);assert(quads&&quads<=4);
    std::vector<float> image(storageW*storageH,std::numeric_limits<float>::quiet_NaN());unsigned written=0;
    for(unsigned q=0;q<quads;++q){
        const auto* c=&v[4*q];
        const float x0=(c[0].position[0]+1)*storageW/2,x1=(c[2].position[0]+1)*storageW/2,y0=(1-c[0].position[1])*storageH/2,y1=(1-c[2].position[1])*storageH/2;
        for(int y=int(std::ceil(y0-.5f));y+.5f<y1;++y)for(int x=int(std::ceil(x0-.5f));x+.5f<x1;++x){
            const float s=(x+.5f-x0)/(x1-x0),t=(y+.5f-y0)/(y1-y0);float uv[2];
            for(unsigned k=0;k<2;++k)uv[k]=(c[0].uv[0][k]*(1-s)+c[1].uv[0][k]*s)*(1-t)+(c[3].uv[0][k]*(1-s)+c[2].uv[0][k]*s)*t;
            const float across=uv[0]*256,down=(1-uv[1])*512;auto& texel=image[std::size_t(y*storageW+x)];
            assert(std::isnan(texel));++written;
            texel=linear?filtered(pixel,across,down):pixel(int(across),int(down));
        }
    }
    const int width=int(std::lround(304*scale.x)),height=int(std::lround(224*scale.y));
    const auto texel=[&](int x,int y){return image[std::size_t(std::clamp(y,0,storageH-1)*storageW+std::clamp(x,0,storageW-1))];};
    const auto endless=[&](int x,int y){return texel(std::clamp(x,0,width-1),std::clamp(y,0,height-1));};
    // A texel is the screen at its centre: a pixel, or at half the size the mean of four.
    for(int y=0;y<height;++y)for(int x=0;x<width;++x){
        const float across=240-(y+.5f)*240/height,down=(x+.5f)*400/width;
        assert(std::abs(texel(x,y)-(linear?filtered(pixel,across,down):pixel(int(across),int(down))))<.05f);
    }
    for(int y=0;y<240;++y)for(int x=0;x<400;++x)for(const float across:{-16.f,0.f,16.f})for(const float down:{-16.f,0.f,16.f}){
        const float s=((x+.5f)/400*304+across)*scale.x,t=((y+.5f)/240*224+down)*scale.y;
        const float found=filtered(texel,s,t),wanted=filtered(endless,s,t);
        assert(std::abs(found-wanted)<.01f); // Nor a texel the copy left as it was.
    }
    std::printf("PASS copy of the frame, %d x %d%s: %u of its storage's %d texels written, all a reader up to 16 texels off can reach\n",
                width,height,linear?" through the linear filter":"",written,storageW*storageH);
}
struct CopyDraw {const void* image;bool linear;};inline std::vector<CopyDraw> copyDraws;
void copyImages(Renderer& r,C3D_RenderTarget& surface){
    using namespace firstUse;
    records.clear();drawOn=&surface;game::setDrawQueue(push,run);fillScratch();
    nativeMock::seen=+[]{const auto* t=nativeMock::textures[0];const u32 both=GPU_TEXTURE_MAG_FILTER(GPU_LINEAR)|GPU_TEXTURE_MIN_FILTER(GPU_LINEAR);
        assert(!t||(t->param&both)==both||!(t->param&both));copyDraws.push_back({t?t->data:nullptr,t&&(t->param&both)==both});};
    // The crest's mesh: its offsets are texels of the copy too (row 54).
    const auto corners=vertices();const std::size_t phase=align16(corners.size()*4);std::vector<std::byte> samples(phase*motionPhases(32));
    for(std::size_t n=0;n<motionPhases(32)*corners.size();++n){auto* row=samples.data()+n/corners.size()*phase+4*(n%corners.size());row[0]=std::byte{255};row[3]=std::byte{128};}
    const auto crest=r.testMotionMesh(corners,indices,32,samples);const auto mist=r.createMaterial(Material::textured(0));assert(crest&&mist);
    const auto full=snapshot::layout(304,224);
    const auto placed=[](const snapshot::Layout& scale){
        images::View v;assert(game::flatImage(frameImage.data(),v)&&v.scaleU==304*scale.x/512&&v.scaleV==224*scale.y/256);
        float x=0,y=0;assert(game::sceneSnapshotScale(x,y)&&x==v.scaleU&&y==v.scaleV);
    };
    // Runs what is queued, the last copy of it with this size, and draws the crest from it.
    const auto drawn=[&](const snapshot::Layout& scale,bool linear){
        copyDraws.clear();game::resumeQueued();run();assert(copyDraws.size()==2&&copyDraws[0].linear==linear&&copyDraws[0].image!=copyDraws[1].image);
        images::View v;assert(game::flatImage(frameImage.data(),v));
        auto u=uniforms();u.sceneSnapshot=true;u.motionWidth=32;u.motionPhase=.25f;u.projective.enabled=true;u.projective.rows[2]={0,0,0,1};
        assert(r.target(&surface)&&r.draw(crest,mist,{v.texture,{},{}},u)&&copyDraws.back().image==copyDraws[1].image);
        assert((nativeMock::uniforms[54]==std::array<float,4>{20.f/1024*scale.x/512,-10.f/1024*scale.y/256,0,0}));
    };
    assert(snapshot::wanted==snapshot::Size::half); // Every build's.
    for(const auto size:copySizes){
#if defined(DUSK_GAME_DIAGNOSTICS)
        snapshot::wanted=size;
#endif
        const bool linear=size!=snapshot::Size::lcd;const auto first=linear?snapshot::smaller(size):full;
        // Left out and taken by its reader, then taken when it is asked for.
        for(unsigned k=0;k<31;++k){open();nativeCameraFrame(surface);askCopy(0);askCopy(1);firstUse::close();}
#if defined(DUSK_GAME_DIAGNOSTICS)
        snapshot::smallerCopies=snapshot::fullCopies=0;
#endif
        for(unsigned picture=0;picture<2;++picture){
            open();nativeCameraFrame(surface);
            askCopy(0);assert(records.size()==picture);placed(first);readCopy(mist);assert(records.size()==2);
            if(picture)copiedImage(records[0],first,linear);
            drawn(first,linear);
            askCopy(0);placed(full);readCopy(mist);assert(records.size()==2); // The second one.
            if(picture&&size==snapshot::Size::half)copiedImage(records[0],full,false);
            drawn(full,false);
            firstUse::close();
        }
        open();askCopy(0);askCopy(7,true);placed(full);firstUse::close(); // A menu's is as large as the screen.
#if defined(DUSK_GAME_DIAGNOSTICS)
        assert(snapshot::smallerCopies==(linear?3:0)&&snapshot::fullCopies==(linear?3:6)); // DLSNAPSHOT
#endif
    }
#if defined(DUSK_GAME_DIAGNOSTICS)
    snapshot::wanted=snapshot::Size::half;
#endif
    nativeMock::seen=nullptr;game::setDrawQueue(nullptr,nullptr);
    open();assert(r.release(crest)&&r.release(mist));firstUse::close();
}
#if defined(DUSK_GAME_DIAGNOSTICS)
// The game's own draws start once in a run: the cases that need nothing else.
void gameDrawsAlone(){
    C3D_RenderTarget surface{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    assert(game::initialize(&surface,1024u<<10));modelValues(surface);copyImages(game::renderer(),surface);assert(game::releaseAfterContextDestroyed());
}
#endif
// What is drawn into another image ends nothing when it is refused: with every
// draw of the picture used, its shadows and its copy of the frame are left out,
// and the pass goes on in its own target. In the next pictures a shadow's tile
// holds numbers too small for the PICA, then what is no number.
void imagesWithoutRoom(Renderer& r,C3D_RenderTarget& surface){
    static std::vector<std::vector<std::uint32_t>> records;records.clear();static C3D_RenderTarget* drawOn{};drawOn=&surface;
    const auto run=+[]{for(auto& w:records){const char* e=game::runQueuedOrLeaveOut(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();};
    game::setDrawQueue(+[](const void* record,std::size_t bytes){
        std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
    },run);
    const auto mesh=r.createMesh(vertices(),indices);const auto mat=r.createMaterial(Material::vertexColor());assert(mesh&&mat);
    std::array<ShadowTile,2> tiles{};tiles[0].used=true;tiles[0].size=64;tiles[0].st[0]={.01f,0,0,.5f};tiles[0].st[1]={0,.01f,0,.5f};
    const auto picture=[&](auto body){
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        r.testCasterSlot(1);assert(r.draw(mesh,mat,{},uniforms()));r.testCasterSlot(0);
        body();game::resumeQueued();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    };
    const auto shadows=[&](unsigned drawn,unsigned lost){
        unsigned long long ticks;unsigned n[7];game::takeShadowStatistics(n[0],n[1],n[2],ticks,n[3],n[4],n[5],n[6]);
        const auto draws=nativeMock::draws,left=game::drawsLeftOut();
        assert(game::drawShadowCasters(tiles)&&records.size()==1&&nativeMock::draws==draws);run();
        game::takeShadowStatistics(n[0],n[1],n[2],ticks,n[3],n[4],n[5],n[6]);
        assert(n[1]==drawn&&n[6]==lost&&nativeMock::draws==draws+drawn);return game::drawsLeftOut()-left;
    };
    const auto copy=[&]{const auto left=game::drawsLeftOut();askCopy(0,true);assert(records.size()==1);run();return game::drawsLeftOut()-left;};
    picture([&]{assert(shadows(1,0)==0);});
    picture([&]{
        while(r.statistics().frameDraws<r.limitsInUse().drawsPerFrame)assert(r.draw(mesh,mat,{},uniforms()));
        const auto draws=nativeMock::draws;assert(shadows(0,0)==1&&copy()==1&&nativeMock::draws==draws);
    });
    for(const float x:{0x1p-62f,-0x1p-100f}){tiles[0].st[0][1]=x;picture([&]{assert(shadows(1,0)==0);});}
    tiles[0].st[1][2]=std::numeric_limits<float>::quiet_NaN();picture([&]{assert(shadows(0,1)==0);});
    tiles[0].st[1][2]=0;picture([&]{assert(shadows(1,0)==0);});
    game::setDrawQueue(nullptr,nullptr);assert(r.release(mesh)&&r.release(mat));
    std::puts("PASS shadows and copies of the frame from the queue: left out where the picture has no draw left, never the end of the game; a tile's numbers under 2^-62 as zero, a tile without a place alone");
}
}
