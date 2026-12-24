#pragma once
// The game's lines as records of their points (lines.hpp, game_draw.cpp drawLines): the drawing side makes
// their vertices, in one draw for a material of any size. That draw has the vertices, the triangles, the
// registers and the uniform rows of a flat draw that brings the same vertices with it. A record keeps
// nothing of the caller's memory; one the queue does not take is drawn at once; one with a point that is no
// place is left out and counted, and costs no other.
namespace {
namespace lineCase {
inline std::vector<std::vector<std::uint32_t>> records;inline C3D_RenderTarget* drawOn{};inline bool accepts=true;
inline bool push(const void* record,std::size_t bytes){
    if(!accepts)return false;
    std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
}
inline void run(){for(auto& w:records){const char* e=game::runQueuedOrLeaveOut(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();}
// `lines` lines of `points` points, a step of 9 apart, and what lights them.
struct Lines {
    LineFrame frame;
    std::vector<float> points;
    Lines(unsigned lines,unsigned count,bool sized,bool textured){
        frame.view={{{.8f,0,.6f,3},{0,1,0,-20},{-.6f,0,.8f,-400}}};frame.eye={12,90,300};frame.ambient={.1f,.2f,.3f};
        frame.width=sized?0.f:2.5f;frame.taper=sized?0:2;frame.step=sized?0.f:1.25f;frame.scale=.75f;
        frame.run={.1f,1.f};frame.uvScale={.5f,.75f};frame.sized=sized;frame.textured=textured;
        frame.lines=std::uint16_t(lines);frame.points=std::uint16_t(count);frame.lightCount=2;
        frame.lights[0]={{40,60,-300},{0,-1,0},{.5f,.5f,.4f},{1,0,0},{1,0,0}};
        frame.lights[1]={{-90,10,-420},{0,0,1},{.2f,.6f,.9f},{0,1,0},{1,.01f,1e-5f}};
        for(unsigned l=0;l<lines;++l){
            for(unsigned p=0;p<count;++p)for(const float x:{float(l)*7-50,80-9.f*float(p),float(p%3)*2.f-float(l)})points.push_back(x);
            if(sized)for(unsigned p=0;p<count;++p)points.push_back(1+float((l+p)%4));
        }
        assert(points.size()*4==linestrips::pointBytes(frame));
    }
    static void fill(void* c,std::byte* out){const auto& p=static_cast<const Lines*>(c)->points;std::memcpy(out,p.data(),p.size()*4);}
    bool send(const game::FlatDraw& d){return game::drawLines(d,frame,fill,this);}
    void make(std::vector<Vertex>& v,std::vector<std::uint16_t>& ix)const{
        v.resize(linestrips::vertexCount(frame));ix.resize(linestrips::indexCount(frame));
        linestrips::expand(frame,reinterpret_cast<const std::byte*>(points.data()),v.data(),ix.data());
    }
};
}
void lineRecords(Renderer& r,C3D_RenderTarget& surface){
    using namespace lineCase;
    records.clear();drawOn=&surface;accepts=true;
    game::setDrawQueue(push,run);
    std::array<std::byte,256> image{};const auto tex=r.createTexture({8,8,TextureFormat::rgba8},image);
    const auto plain=r.createMaterial(Material::vertexColor()),textured=r.createMaterial(Material::textured(0));assert(tex&&plain&&textured);
    const auto open=[&]{assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);nativeMock::traceDraws=true;nativeMock::traceSize=0;};
    const auto close=[&]{nativeMock::traceDraws=false;game::resumeQueued();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();};
    const auto& trace=nativeMock::drawTrace;
    // What the GPU holds but for the places and numbers of a draw's own vertices.
    const auto registers=[]{
        const auto& reader=nativeMock::c3d::reader;auto held=std::pair(reader.registers,reader.rows);
        for(unsigned n=0;n<held.first.size();++n)if(const auto group=reader.group(n);group==0||group==4||group==6||(n>=0x110&&n<=0x115))held.first[n]=0;
        return held;
    };
    // As the shop's weeds, a mane, a rope and the shortest line; 60 lines of 17 points are the most a plain record takes.
    struct {unsigned lines,points;bool sized,textured;} const cases[]={{60,15,false,false},{22,16,true,true},{1,20,false,true},{1,2,false,false},{60,17,false,false},{48,16,true,false}};
    for(const auto& c:cases){
        Lines drawn(c.lines,c.points,c.sized,c.textured);
        std::vector<Vertex> v;std::vector<std::uint16_t> ix;drawn.make(v,ix);
        game::FlatDraw d;d.material=c.textured?textured:plain;d.scissor={0,0,240,400};
        if(c.textured){d.textures={tex,{},{}};d.samplerMask=1;}
        for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
        open();
        // As many whole lines as the game's strips had in one flat draw, sent twice: the second time and the
        // record find the same registers.
        const std::size_t whole=std::min<std::size_t>(c.lines,252/(2*c.points)),flatVertices=2*c.points*whole,flatIndices=6*(c.points-1)*whole;
        const auto flat=[&]{assert(game::drawFlat(d,std::span(v).first(flatVertices),std::span(ix).first(flatIndices)));run();return registers();};
        flat();const auto set=flat();const auto before=nativeMock::draws;
        assert(drawn.send(d)&&records.size()==1&&nativeMock::draws==before);
        const auto& w=records[0];const auto sent=drawn.points.size();
        assert(w.size()>sizeof(QueuedLines)/4+sent&&!std::memcmp(w.data()+w.size()-sent,drawn.points.data(),sent*4));
        std::fill(drawn.points.begin(),drawn.points.end(),std::numeric_limits<float>::quiet_NaN());
        run();assert(nativeMock::draws==before+1&&nativeMock::traceSize==3);
        assert(trace[2].count==ix.size()&&trace[2].stride==sizeof(Vertex)&&trace[2].shader==trace[1].shader);
        assert(!std::memcmp(trace[2].vertices,v.data(),v.size()*sizeof(Vertex))&&!std::memcmp(trace[2].indices,ix.data(),ix.size()*2));
        assert(!std::memcmp(trace[1].vertices,trace[2].vertices,flatVertices*sizeof(Vertex))&&!std::memcmp(trace[1].indices,trace[2].indices,flatIndices*2));
        assert(registers()==set);
        close();
    }
    game::FlatDraw d;d.material=plain;d.scissor={0,0,240,400};for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
    {   // Not taken by the queue: drawn at once, after what is queued.
        Lines first(2,5,false,false),here(3,4,false,false);
        open();const auto before=nativeMock::draws;
        assert(first.send(d)&&nativeMock::draws==before);accepts=false;
        assert(here.send(d)&&nativeMock::draws==before+2&&records.empty()&&trace[0].count==48&&trace[1].count==54);accepts=true;
        close();
    }
    {   // What is no lines at all is refused before it is queued; an empty scissor draws nothing.
        open();const auto before=nativeMock::draws;
        const auto refused=[&](auto change){Lines l(2,5,false,false);change(l.frame);return !game::drawLines(d,l.frame,+[](void*,std::byte*){assert(false);},nullptr)&&records.empty();};
        assert(refused([](LineFrame& f){f.points=1;})&&refused([](LineFrame& f){f.lines=0;})&&refused([](LineFrame& f){f.lightCount=7;})&&
               refused([](LineFrame& f){f.lines=60;f.points=18;})&&refused([](LineFrame& f){f.sized=true;f.lines=49;f.points=16;}));
        auto none=d;none.scissor={9,0,9,400};Lines l(2,5,false,false);assert(l.send(none)&&records.empty()&&nativeMock::draws==before);
        close();
    }
    {   // A point that is no place: that material alone is left out, counted and named.
        const auto left=game::drawsLeftOut();
        open();const auto before=nativeMock::draws;
        Lines one(2,5,false,false),lost(3,5,true,false),far(1,4,false,false),two(2,6,false,false);
        lost.points[20+3*2+1]=std::numeric_limits<float>::quiet_NaN();  // the second line's third point
        far.points[0]=0x1p21f;
        assert(one.send(d)&&lost.send(d)&&far.send(d)&&two.send(d));run();
        assert(nativeMock::draws==before+2&&trace[0].count==48&&trace[1].count==60&&game::drawsLeftOut()==left+2);
        // What the log says of it.
        const auto why=[&](Lines& l){assert(l.send(d)&&records.size()==1);const char* e=game::runQueued(records[0].data(),records[0].size()*4,drawOn);records.clear();return std::string(e?e:"");};
        const auto first=why(lost),second=why(far);
        assert(first.starts_with("Native queued lines refused:")&&first.find("lines 3 of 5 points")!=first.npos&&first.find("bad point 7 at")!=first.npos);
        assert(second.find("bad point 0 at 2.09715e+06")!=second.npos);
        close();
    }
    {   // A record that is not whole is a fault of the queue.
        Lines l(2,5,false,false);open();assert(l.send(d)&&records.size()==1);
        auto w=records[0];records.clear();
        const auto why=[&](std::size_t bytes){const char* e=game::runQueued(w.data(),bytes,drawOn);return std::string(e?e:"");};
        assert(why(w.size()*4-4)=="Native queued line record size"&&why(sizeof(QueuedHead)+8)=="Native queued line record truncated");
        close();
    }
    game::setDrawQueue(nullptr,nullptr);assert(r.release(plain)&&r.release(textured)&&r.release(tex));
    std::puts("PASS lines as records of their points: one draw with the vertices, registers and rows of the flat draw that brings them; drawn at once when the queue is full; bad points left out and counted");
}
}
