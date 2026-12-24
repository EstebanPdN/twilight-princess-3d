#pragma once
// A flat draw in parts (game::FlatDraw::parts), as JParticle queues particles whose environment colour
// changes: one record with one copy of its corners, and for each part the GPU draw that a record of its own
// made, with the same registers, uniform rows, corners and triangles. Parts that are not the whole list of
// indices, triangle by triangle, are a fault of the record: nothing of it is drawn.
namespace {
namespace partCase {
inline std::vector<std::vector<std::uint32_t>> records;inline C3D_RenderTarget* drawOn{};inline bool accepts=true;
inline bool push(const void* record,std::size_t bytes){
    if(!accepts)return false;
    std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
}
inline void run(){for(auto& w:records){const char* e=game::runQueuedOrLeaveOut(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();}
// One GPU draw: the state it was made with, the registers it ran with but for the places and numbers of its
// own corners, and the corners its list names.
struct Shown {
    SeenDraw state;std::vector<Vertex> corners;const void* from{};
    std::pair<decltype(nativeMock::c3d::Reader::registers),decltype(nativeMock::c3d::Reader::rows)> held;
    void hold(){
        const auto& reader=nativeMock::c3d::reader;held={reader.registers,reader.rows};
        for(unsigned n=0;n<held.first.size();++n)if(const auto group=reader.group(n);group==0||group==4||group==6||(n>=0x110&&n<=0x115))held.first[n]=0;
    }
    bool operator==(const Shown& o)const{
        return state==o.state&&held==o.held&&corners.size()==o.corners.size()&&!std::memcmp(corners.data(),o.corners.data(),corners.size()*sizeof(Vertex));
    }
};
inline std::vector<Shown> shown;
inline void see(){
    if(!shown.empty())shown.back().hold();
    const auto& t=nativeMock::drawTrace[0];Shown s;
    assert(t.stride==sizeof(Vertex)&&t.primitive==unsigned(GPU_TRIANGLES));
    for(unsigned n=0;n<t.count;++n)s.corners.push_back(static_cast<const Vertex*>(t.vertices)[static_cast<const std::uint16_t*>(t.indices)[n]]);
    s.from=t.vertices;nativeMock::traceSize=0;shown.push_back(std::move(s));
}
inline std::vector<Shown> taken(){if(!shown.empty())shown.back().hold();return std::move(shown);}
}
void flatParts(Renderer& r,C3D_RenderTarget& surface){
    using namespace partCase;
    records.clear();shown.clear();drawOn=&surface;accepts=true;
    std::array<std::byte,256> image{};const auto tex=r.createTexture({8,8,TextureFormat::rgba8},image);assert(tex);
    // JParticle's colour formulas that read the environment colour: by the texel between it and the corner's
    // colour, their product added to it, the same in two stages under the room's fog; and one that reads none.
    std::array<MaterialHandle,4> looks;
    for(unsigned n=0;n<looks.size();++n){
        auto m=Material::textured(0);m.cull=Cull::none;m.depthWrite=false;m.blend=Blend::additive;
        auto& s=m.stages[0];s.alpha={Source::texture0,Source::primary,Source::primary};s.alphaFunction=Combine::modulate;
        if(n<3)s.constantBindings={1,2,3,0};
        if(n==0){s.rgb={Source::primary,Source::constant,Source::texture0};s.rgbFunction=Combine::interpolate;}
        if(n==1){s.rgb={Source::texture0,Source::primary,Source::constant};s.rgbFunction=Combine::multiplyAdd;}
        if(n==2){
            s.rgb={Source::texture0,Source::constant,Source::primary};s.rgbFunction=Combine::modulate;m.stageCount=2;m.perDrawFog=true;
            auto& t=m.stages[1];t.rgb={Source::previous,Source::constant,Source::primary};t.rgbFunction=Combine::add;t.constantBindings={3,2,1,0};
            t.alpha={Source::previous,Source::primary,Source::primary};t.alphaFunction=Combine::replace;
        }
        looks[n]=r.createMaterial(m);assert(looks[n]);
    }
    const auto open=[&]{assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);nativeMock::traceDraws=true;nativeMock::traceSize=0;nativeMock::seen=see;};
    const auto close=[&]{nativeMock::traceDraws=false;nativeMock::seen=nullptr;game::resumeQueued();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();shown.clear();};
    std::mt19937 random(47);const auto below=[&](unsigned n){return unsigned(random()%n);};
    game::FlatDraw d;d.textures={tex,{},{}};d.samplerMask=1;d.scissor={3,5,230,390};d.parameters.suppliedMask=1;
    d.viewProjection={{{1,0,0,.5f},{0,2,0,0},{0,0,.5f,0},{.25f,0,-1,3}}};
    std::vector<Vertex> v;std::vector<std::uint16_t> ix;std::vector<FlatPart> parts;
    const auto choose=[&](unsigned look){d.material=looks[look];d.fog=look==2?LinearFog{.supplied=true,.enabled=true,.start=100,.end=2000,.color=0xff302010u}:LinearFog{};};
    // Quads of the batches of game::drawFlat's callers, `count` parts of 1 to `most` quads.
    const auto make=[&](unsigned count,unsigned most){
        v.clear();ix.clear();parts.clear();
        for(unsigned p=0;p<count;++p){
            const unsigned quads=1+below(most);
            // Two colours alike in succession happen: the parts stay apart, as records did.
            parts.push_back({quads*6,p&&!below(4)?parts.back().color:0xff000000u|(random()&0xffffffu)});
            for(unsigned q=0;q<quads;++q){
                const auto first=std::uint16_t(v.size());
                for(const unsigned c:{0u,1u,2u,0u,2u,3u})ix.push_back(std::uint16_t(first+c));
                const std::uint8_t color[4]={std::uint8_t(random()),std::uint8_t(random()),std::uint8_t(random()),std::uint8_t(random())};
                for(unsigned c=0;c<4;++c){
                    Vertex x{};x.position={float(below(400)),float(below(240)),float(below(90))};x.normal={0,0,1};
                    x.uv[0]={float(c==1||c==2),float(c>1)};std::copy_n(color,4,x.color.begin());v.push_back(x);
                }
            }
        }
    };
    unsigned long long draws=0,pictures=0;
    for(const bool queued:{true,false})for(unsigned look=0;look<looks.size();++look)for(const unsigned count:{1u,2u,3u,7u,31u,maxFlatParts}){
        make(count,count<8?6:3);choose(look);accepts=queued;++pictures;
        const auto after=[&]{auto last=d;last.parts={};last.parameters.colors[0]=0xff010203u;assert(game::drawFlat(last,vertices(),indices));run();return taken();};
        if(queued)game::setDrawQueue(push,run);
        // Each part alone, from a list of its own.
        open();std::size_t from=0;auto bytes=r.statistics().transientBytes;
        for(const auto& p:parts){
            auto one=d;one.parameters.colors[0]=p.color;
            const auto first=ix[from],corners=std::uint16_t(p.indices/6*4);std::vector<std::uint16_t> own(ix.begin()+std::ptrdiff_t(from),ix.begin()+std::ptrdiff_t(from+p.indices));
            for(auto& i:own)i=std::uint16_t(i-first);
            assert(game::drawFlat(one,std::span(v).subspan(first,corners),own));from+=p.indices;
        }
        run();const auto apart=after();const auto each=r.statistics().transientBytes-bytes;close();
        assert(apart.size()==count+1);
        // All in one record; its own first colour is none of the parts'.
        open();bytes=r.statistics().transientBytes;auto all=d;all.parts=parts;all.parameters.colors[0]=0xff777777u;
        const auto before=nativeMock::draws;assert(game::drawFlat(all,v,ix)&&records.size()==queued&&nativeMock::draws==before+(queued?0:count));
        run();const auto together=after();const auto once=r.statistics().transientBytes-bytes;close();
        assert(together==apart&&once<=each);draws+=count;
        for(unsigned n=1;n<count;++n)assert(together[n].from==together[0].from);
        if(queued)game::setDrawQueue(nullptr,nullptr);
    }
    accepts=true;game::setDrawQueue(push,run);
    {   // Parts that are not the list: the record alone is left out, and counted.
        make(4,3);choose(0);const auto left=game::drawsLeftOut();unsigned sent=0;open();
        const auto wrong=[&](auto change){
            auto p=parts;change(p);auto bad=d;bad.parts=p;const auto before=nativeMock::draws;
            assert(game::drawFlat(bad,v,ix));run();assert(nativeMock::draws==before);++sent;
        };
        wrong([](auto& p){p[1].indices+=6;});wrong([](auto& p){p[3].indices-=6;});wrong([](auto& p){p[2].indices=0;});
        wrong([](auto& p){p[0].indices+=1;p[1].indices-=1;});wrong([](auto& p){p[0].indices=0u-6u;p[1].indices+=6;});wrong([](auto& p){p.pop_back();});
        assert(game::drawsLeftOut()==left+sent);
        auto good=d;good.parts=parts;const auto before=nativeMock::draws;assert(game::drawFlat(good,v,ix));run();assert(nativeMock::draws==before+4);
        // More than a record takes: refused where it is made.
        std::vector<FlatPart> many(maxFlatParts+1,FlatPart{6,0});good.parts=many;assert(!game::drawFlat(good,v,ix)&&records.empty());
        // A record cut short or longer than its parts.
        good.parts=parts;assert(game::drawFlat(good,v,ix)&&records.size()==1);auto w=records[0];records.clear();w.resize(w.size()+2*maxFlatParts);
        for(const std::size_t bytes:{w.size()*4,(w.size()-2*maxFlatParts)*4-4})
            assert(std::string(game::runQueued(w.data(),bytes,drawOn))=="Native queued flat record size");
        close();
    }
    game::setDrawQueue(nullptr,nullptr);for(const auto m:looks)assert(r.release(m));assert(r.release(tex));
    std::printf("PASS flat draws in parts: %llu GPU draws of %llu records with the registers, rows, corners and triangles of a record each, queued or drawn at once, and one copy of the corners; the next draw keeps its own colour; parts that are not the list are left out and counted\n",draws,pictures);
}
}
