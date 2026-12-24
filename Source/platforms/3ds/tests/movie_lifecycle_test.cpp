// Real session, decoder, Disc and thread lifecycle. Replace only the texture
// sink and the JAS device callback. Run from an isolated, temporary SD root.
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cassert>
#include <mutex>
#include <thread>
#include <filesystem>
#include "helpers/native_movie.h"
#include "../runtime/disc.hpp"
#include "../runtime/movie_gpu.hpp"
#include "../runtime/movie_stream.hpp"
#include <JSystem/JAudio2/JASAiCtrl.h>
#include <JSystem/JAudio2/JASDriverIF.h>

namespace fs=std::filesystem;
namespace movie=dusk::native::movie;
namespace {
constexpr char path[]="/Movie/demo_movie98_00.thp";
std::mutex mixer;
JASDriver::MixCallback callback{};
bool throwUpload{},hasTexture{};
unsigned uploads{},releases{},played{};
std::array<unsigned short,128> volume{};
std::array<unsigned,5> report{};
bool mixOnce(int samples){
    std::lock_guard guard(mixer);
    return callback&&callback(samples);
}
int present(){
    movie::beginFrame();
    const auto frame=movie::draw();
    const auto issued=uploads;
    if(frame>=0){assert(movie::draw()==frame);assert(issued==uploads);}
    return frame;
}
void closeAll(){
    movie::finish();
    assert(movie::shutdown());
    movie::beginFrame();
    assert(!hasTexture&&!mixOnce(80)&&!movie::remaining()&&!movie::total());
}
void start(){
    movie::configure(true);
    assert(movie::enabled()&&movie::open(path,volume.data()));
    assert(!movie::enabled()&&!movie::open(path,volume.data()));
    assert(movie::total()==3778&&movie::play());
    assert(!mixOnce(-1)&&!mixOnce(561));
}
int prime(){
    for(;;){
        int n=present();
        if(n!=-1)return n;
        std::this_thread::sleep_for(std::chrono::microseconds(250));
    }
}
}
namespace JASDriver {
void registerMixCallback(MixCallback cb,JASMixMode mode){
    std::lock_guard guard(mixer);
    assert(bool(cb)==(mode==MIX_MODE_INTERLEAVE));
    callback=cb;
}
u32 getOutputMode(){return 1;}
}
namespace dusk::native {
unsigned testLiveThreadHandles();
bool drawMovieTexture(std::span<const std::uint32_t> pixels,bool fresh){
    if(throwUpload)return false;
    if(fresh){assert(pixels.size()==movie::tileWords);++uploads;hasTexture=true;}
    else assert(hasTexture&&pixels.empty());
    return true;
}
void freeMovieTexture(){if(hasTexture){++releases;hasTexture=false;}}
}
extern "C" void OSReport(const char* msg,...){
    char line[256];va_list args;va_start(args,msg);std::vsnprintf(line,sizeof(line),msg,args);va_end(args);
    if(std::sscanf(line,"Native title movie decoded=%u shown=%u mixed=%u stalls=%u error=%u",
                   &report[0],&report[1],&report[2],&report[3],&report[4])==5)++played;
}
int main(int argc,char** argv){
    assert(argc==3);
    const bool full=std::atoi(argv[2])!=0;
    const fs::path image=dusk::native::data::path;
    assert(!fs::exists(image)&&fs::path(argv[1]).is_absolute());
    fs::create_directories(image.parent_path());
    for(unsigned i=0;i<128;++i)volume[i]=std::uint16_t((i*32768)/127);
    movie::configure(false);
    assert(!movie::open(path,volume.data()));
    movie::configure(true);
    assert(!movie::open("",volume.data())&&!movie::open(path,nullptr));
    // Read error after thread creation. No readiness wait on the game thread.
    start();assert(prime()==-2);closeAll();assert(report[4]==1&&!movie::enabled());
    fs::create_symlink(argv[1],image);
    for(unsigned i=0;i<8;++i){start();closeAll();}
    start();throwUpload=true;assert(prime()==-2);throwUpload=false;closeAll();assert(report[4]==9);
    start();assert(prime()==0);assert(mixOnce(80));
    assert(movie::pause()&&!mixOnce(80)&&present()==0);
    assert(movie::play()&&mixOnce(160));
    movie::setVolume(.5f);
    movie::setVolume(0);
    std::atomic<bool> stop{};
    std::thread audio([&]{
        while(!stop.load()){
            mixOnce(80);std::this_thread::yield();
        }
    });
    while(present()<33)std::this_thread::sleep_for(std::chrono::microseconds(250));
    closeAll();stop=true;audio.join();
    assert(report[1]>=34&&report[1]<3778&&!report[4]);
    assert(dusk::native::testLiveThreadHandles()==0);
    if(full){
        const auto before=uploads;
        start();assert(prime()==0);
        unsigned previous=0;
        while(movie::remaining()){
            if(!mixOnce(80))std::this_thread::sleep_for(std::chrono::microseconds(200));
            int f=present();
            assert(f>=0&&unsigned(f)>=previous&&unsigned(f)<=previous+1);
            previous=unsigned(f);
        }
        assert(previous==3777&&uploads-before==3778);
        closeAll();
        assert(report[0]==3778&&report[1]==3778&&report[2]==4037490&&report[4]==0);
        assert(dusk::native::testLiveThreadHandles()==0);
    }
    assert(fs::is_symlink(image));fs::remove(image);
    std::printf("PASS movie session, closes %u, textures released %u, natural completion %d\n",played,releases,full);
}
