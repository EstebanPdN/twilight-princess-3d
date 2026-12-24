// First uses of 2D looks and images with both threads: the game thread fills a
// material or texture slot of the native renderer (Renderer::admitMaterial,
// admitTexture) and queues the draw while the other thread makes the draws
// before it. Tools/3ds/test_first_use_threads.py builds it with
// ThreadSanitizer: what one thread wrote may reach the other only through the
// queue, and every draw must have its own look and its own image.
#include "native/flat_programs.hpp"
#include "native/game_draw_api.hpp"
#include "native/game_setup.hpp"
#include "native/image_cache.hpp"
#include "native/renderer.hpp"
#include "native/source_material.hpp"
#include "runtime/native_queue.hpp"
#include "shader_blobs.hpp"
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>
using namespace dusk::pica;
namespace queue=dusk::native::drawqueue;
#define CHECK(condition) do{if(!(condition)){std::printf("FAIL line %d: %s (%s)\n",__LINE__,#condition,images::failure());std::fflush(stdout);std::_Exit(1);}}while(0)
namespace {
struct Event {
    std::mutex m;std::condition_variable c;bool set{};
    void signal(){{std::lock_guard l(m);set=true;}c.notify_one();}
    void wait(unsigned us){std::unique_lock l(m);c.wait_for(l,std::chrono::microseconds(us),[&]{return set;});set=false;}
};
Event wake,progress;
C3D_RenderTarget surface{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
// A draw's look (its alpha test) and its image (IA8, 8 by 8, one texel).
struct Drawn {std::uint32_t look;unsigned texel;bool operator==(const Drawn&)const=default;};
std::vector<Drawn> asked,seen;
void see(){
    const auto& t=*nativeMock::textures[0];const auto* b=static_cast<const std::uint8_t*>(t.data);
    for(unsigned n=2;n<128;++n)CHECK(b[n]==b[n&1]);
    seen.push_back({c3dState().effect.alphaTest,unsigned(b[1])<<8|b[0]});
}
using Texels=std::array<std::uint8_t,128>;
void write(Texels& t,unsigned texel){for(unsigned n=0;n<128;n+=2){t[n]=std::uint8_t(texel);t[n+1]=std::uint8_t(texel>>8);}}
void draw(unsigned look,const Texels& texels,unsigned texel,bool changes){
    SourcePixel p=blendedPixel();p.alphaCompare0=look<254?4:6;p.alphaReference0=std::uint8_t(1+look%254);
    CompiledSource c;CHECK(game::compileFlatNative(flat::font(false),p,c)&&!c.nothing);
    images::View v;CHECK(game::flatRawImage(texels.data(),3,8,8,v,changes));
    game::FlatDraw d;d.material=c.material;d.textures={v.texture,{},{}};d.samplers[0]=images::sampler(v,0,0,0,0);d.samplerMask=1;d.scissor={0,0,240,400};
    for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
    std::array<Vertex,4> corners{};for(auto& x:corners)x.weights={255,0,0,0};
    static constexpr std::uint16_t order[]{0,1,2,0,2,3};
    CHECK(game::drawFlat(d,corners,order));
    asked.push_back({1u|unsigned(look<254?GPU_GREATER:GPU_GEQUAL)<<4|(1+look%254)<<8,texel});
}
}
int main(int argc,char** argv){
    std::mt19937 random(argc>1?unsigned(std::atoi(argv[1])):1);const unsigned pictures=argc>2?unsigned(std::atoi(argv[2])):400;
    const auto pick=[&](unsigned n){return unsigned(random()%n);};
    nativeMock::reuses=true; // Memory given back is soon another image's.
    CHECK(game::initialize(&surface,2u<<20)); // Commands for 504 draws a picture.
    alignas(8) static std::byte storage[256<<10];
    queue::Runner runner;runner.draw=game::runQueued;runner.target=+[]()->void*{return &surface;};
    runner.fail=+[](const char* why){std::printf("FAIL record: %s\n",why);std::fflush(stdout);std::_Exit(1);};
    queue::Platform platform;platform.gpuToWorker=platform.gpuToGame=+[]{};
    platform.wakeWorker=+[]{wake.signal();};platform.waitForWorker=+[](unsigned us){progress.wait(us);};
    platform.workerProgress=+[]{progress.signal();};platform.workerIdle=+[](unsigned us){wake.wait(us);};
    platform.now=+[]{return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());};
    auto& q=queue::queue();CHECK(q.start(queue::Mode::threaded,storage,sizeof storage,runner,platform));
    std::thread worker([&]{q.run();});
    game::setDrawQueue(+[](const void* record,std::size_t bytes){return queue::queue().push(record,bytes);},+[]{queue::queue().sync(queue::SyncCause::draw);});
    nativeMock::seen=see;
    static std::array<Texels,400> images;for(unsigned n=0;n<images.size();++n)write(images[n],0x100+n);
    static std::array<Texels,4> changing;unsigned versions=0x8000;for(auto& t:changing)write(t,versions++);
    std::array<unsigned,4> version{0x8000,0x8001,0x8002,0x8003};
    unsigned long total=0;
    for(unsigned picture=0;picture<pictures;++picture){
        CHECK(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());q.accept(true);
        // One picture in eight asks for more looks than their cache holds.
        const bool many=!pick(8);
        for(unsigned n=many?300:20+pick(100);n--;){
            // The game does other work between its draws: the other thread
            // catches up now and then.
            if(!pick(12))std::this_thread::sleep_for(std::chrono::microseconds(pick(200)));
            // Some of a picture's draws repeat a few looks and images, some are new.
            const unsigned look=!many&&pick(10)<7?pick(30):pick(508);
            if(!pick(60)){const unsigned k=pick(4);if(pick(2))write(changing[k],version[k]=versions++);draw(look,changing[k],version[k],true);continue;}
            const unsigned image=many||pick(10)<7?pick(40):pick(400);draw(look,images[image],0x100+image,false);
        }
        // The rest of a picture: the other thread's, or taken over by this one.
        if(pick(2))q.sync(queue::SyncCause::frameEnd,50000);
        q.accept(false);game::resumeQueued();CHECK(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        CHECK(seen==asked);total+=seen.size();seen.clear();asked.clear();
    }
    q.stop();worker.join();
    const auto looks=sourceStatistics();const auto i=images::statistics();const auto& c=q.counters();
    std::printf("%lu draws (%llu by the drawing thread), looks %lu (in an older one's place %lu, waited %lu), images %lu (in an older one's place %lu, waited %lu)\n",
                total,static_cast<unsigned long long>(c.drawnByWorker),looks.compiles,looks.evicted,looks.waited,i.made,i.evicted,i.waited);
    CHECK(c.drawnByWorker>total/4&&looks.waited&&looks.evicted>10*looks.waited&&i.evicted>100&&i.stale&&i.waited==i.stale&&i.made>10*i.waited&&!i.beside);
    nativeMock::seen=nullptr;game::setDrawQueue(nullptr,nullptr);CHECK(game::releaseAfterContextDestroyed());
}
