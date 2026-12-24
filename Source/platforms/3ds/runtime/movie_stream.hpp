#pragma once
// One title movie in the supported disc. Keep the container, codec input,
// stereo mixer and LCD layout independent of the DVD and GPU services.
#include <dolphin/thp.h>
#include "movie_gpu.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <span>
#include <utility>

namespace dusk::native::movie {
constexpr unsigned width=608,height=448,rate=32000;
constexpr unsigned maxFrame=42176,maxSamples=1078;
constexpr unsigned videoBytes=width*height*3/2,headerBytes=96;
constexpr unsigned tileWords=displayWidth*displayHeight;
using Bytes=std::span<const std::uint8_t>;
inline std::uint32_t word(const std::uint8_t* p){
    return std::uint32_t(p[0])<<24|std::uint32_t(p[1])<<16|std::uint32_t(p[2])<<8|p[3];
}

struct Stream {
    unsigned frames{},samples{},bytes{},last{},limit{},audioLimit{};
    unsigned offset{},size{},previous{},index{},played{};
    bool open(Bytes h,unsigned fileBytes){
        *this={};
        if(h.size()<headerBytes||fileBytes<=headerBytes)return false;
        auto u=[&](unsigned i){return word(h.data()+i);};
        if(u(0)!=0x54485000||u(4)!=0x11000||u(8)>maxFrame||u(8)<16||!u(12)||u(12)>maxSamples||
           u(16)!=0x41efc28f||!u(20)||u(20)>10000||u(24)<16||u(24)>u(8)||u(28)!=fileBytes-headerBytes||
           u(32)!=48||u(36)!=0||u(40)!=headerBytes||u(44)<headerBytes||u(44)>fileBytes-16||
           u(48)!=2||h[52]!=0||h[53]!=1||u(68)!=width||u(72)!=height||u(76)!=0||
           u(80)!=2||u(84)!=rate||!u(88)||u(88)>u(20)*u(12)||u(92)!=1||
           u(24)>u(28)||fileBytes-u(44)>u(8))return false;
        frames=u(20);samples=u(88);bytes=fileBytes;last=u(44);limit=u(8);audioLimit=u(12);
        offset=headerBytes;size=u(24);previous=fileBytes-last;
        return true;
    }
    struct Frame {Bytes video,audio;unsigned count{};};
    bool next(Bytes data,Frame& f){
        f={};
        if(index>=frames||data.size()!=size||size<16||offset>bytes||size>bytes-offset)return false;
        const unsigned following=word(data.data()),prev=word(data.data()+4);
        const unsigned v=word(data.data()+8),a=word(data.data()+12);
        if(following<16||following>limit||prev!=previous||v<4||v>size-16||a<80||a>size-16-v||size-16-v-a>=32)return false;
        const auto audio=data.subspan(16+v,a);
        const unsigned span=word(audio.data()),n=word(audio.data()+4);
        if(!n||n>audioLimit||n>samples-played||span!=8*((n+13)/14)||a!=80+2*span)return false;
        if(index+1==frames){
            if(offset!=last||size!=bytes-offset||n!=samples-played)return false;
        }else if(offset>=last||size>last-offset||following>bytes-offset-size||n==samples-played)return false;
        f={data.subspan(16,v),audio,n};
        previous=size;size=following;offset+=data.size();++index;played+=n;
        return true;
    }
};

// GX integer TEV. K is a byte, extended by its top bit. Stage 0 adds
// blue and subtracts the U contribution to green. Stage 1 doubles RGB
// after adding red. Stage 2 adds Y and clamps. Stage 3 selects R,G,B.
struct Chroma {int red,blue,gu,gv;};
inline constexpr auto chroma=[]{
    std::array<Chroma,256> t{};
    for(int x=0;x<256;++x)t[x]={((x*180*2+128)>>8)-180,2*(((x*227+128)>>8)-114),
                                135-((x*88+127)>>8),-((x*183+127)>>8)};
    return t;
}();
inline std::uint32_t pixel(unsigned y,unsigned u,unsigned v){
    auto sat=[](int c){return std::uint32_t(std::clamp(c,0,255));};
    return sat(int(y)+chroma[v].red)<<24|sat(int(y)+chroma[u].gu+chroma[v].gv)<<16|
           sat(int(y)+chroma[u].blue)<<8|255;
}
// Sample the original GX I8 planes at the centres of the output pixels
// with the authored nearest filters. Precompute the horizontal and vertical
// parts of the tiled addresses. No division in the pixel loop.
struct Lookup {unsigned y,c;};
inline constexpr auto columns=[]{
    std::array<Lookup,displayWidth> out{};
    for(unsigned i=0;i<displayWidth;++i){
        const unsigned x=(2*i+1)*width/(2*displayWidth);
        out[i]={x/8*32+x%8,x/16*32+(x/2)%8};
    }
    return out;
}();
inline constexpr auto rows=[]{
    std::array<Lookup,displayHeight> out{};
    for(unsigned i=0;i<displayHeight;++i){
        const unsigned y=(2*i+1)*height/(2*displayHeight);
        out[i]={y/4*width*4+y%4*8,y/8*width*2+(y/2)%4*8};
    }
    return out;
}();
inline bool convert(Bytes yuv,std::span<std::uint32_t> out){
    if(yuv.size()!=videoBytes||out.size()!=tileWords)return false;
    const auto* y=yuv.data();const auto* u=y+width*height;const auto* v=u+width*height/4;
    auto* dst=out.data();
    for(unsigned top=0;top<displayHeight;top+=8)for(unsigned left=0;left<displayWidth;left+=8){
        for(unsigned i=0;i<64;++i){
            const unsigned x=(i&1)|((i>>1)&2)|((i>>2)&4);
            const unsigned row=((i>>1)&1)|((i>>2)&2)|((i>>3)&4);
            const auto a=columns[left+x],b=rows[top+row];
            const unsigned uv=a.c+b.c;
            *dst++=pixel(y[a.y+b.y],u[uv],v[uv]);
        }
    }
    return true;
}

struct Sound {
    std::array<std::int16_t,maxSamples*2> pcm;
    unsigned samples;
};
struct Picture {
    alignas(32) std::array<std::uint32_t,tileWords> image;
    std::atomic<unsigned> ready{}; // absolute picture number plus one
};

// One sequential reader publishes PCM and compressed video together.
// Independent video jobs can finish out of order. Publication of a picture
// does not gate the audio queue. Absolute sequence numbers keep stale
// completions from a previous circuit of the ring out of both readers.
struct Queue {
    // One displayed surface, three decoders and two spare completed jobs.
    // Compressed packets and PCM are kept longer to absorb large SD reads.
    static constexpr unsigned capacity=6,readAhead=24;
    static_assert(capacity<readAhead);
    std::array<Sound,readAhead> sounds;
    std::array<Picture,capacity> pictures;
    std::atomic<unsigned> produced{},claimed{},decoded{},audioFrame{},videoFrame{},stalls{},samplesMixed{};
    std::atomic<bool> started{},playing{},cancel{},failed{};
    unsigned frames{},cursor{}; // immutable frame count, mixer-only cursor
#if defined(DUSK_GAME_DIAGNOSTICS)
    // The mixer writes these alone. Read only after callback removal.
    unsigned blockedByVideo{},missingPcm{},firstGap=~0u,lastGap{};
    // Written and read only by the game thread.
    unsigned late{},maxBehind{},repeated{};
#endif
    // Game thread publishes the target. Only the mixer advances the ramp.
    const unsigned short* volumeTable{};
    std::atomic<unsigned> volume{127};
    unsigned target=127,ramp{};
    float level=127.f,step{};
    bool finished()const{
        return failed.load()||(frames&&audioFrame.load()>=frames&&videoFrame.load()+1>=frames);
    }
    Sound* writable(){
        const unsigned at=produced.load(std::memory_order_relaxed);
        // The decoder is done with this packet once its picture has been
        // displayed. The audio callback must also have consumed its PCM.
        if(at>=frames||at>=audioFrame.load(std::memory_order_acquire)+readAhead||
           at>=videoFrame.load(std::memory_order_acquire)+readAhead)return nullptr;
        return &sounds[at%readAhead];
    }
    void publish(){produced.fetch_add(1,std::memory_order_release);}
    Picture* claim(unsigned& index){
        unsigned at=claimed.load(std::memory_order_relaxed);
        if(at>=produced.load(std::memory_order_acquire)||
           at>=videoFrame.load(std::memory_order_acquire)+capacity)return nullptr;
        if(!claimed.compare_exchange_strong(at,at+1,std::memory_order_relaxed))return nullptr;
        index=at;
        return &pictures[at%capacity];
    }
    void complete(unsigned index){
        decoded.fetch_add(1,std::memory_order_relaxed);
        pictures[index%capacity].ready.store(index+1,std::memory_order_release);
    }
    bool available(unsigned index)const{
        return pictures[index%capacity].ready.load(std::memory_order_acquire)==index+1;
    }
    const Picture* current(unsigned& id){
        if(!playing.load()||cancel.load()||failed.load()||!frames)return nullptr;
        id=videoFrame.load(std::memory_order_relaxed);
        if(!started.load()){
            if(produced.load(std::memory_order_acquire)<std::min(frames,readAhead))return nullptr;
            for(unsigned i=0;i<std::min(frames,capacity-1);++i)if(!available(i))return nullptr;
        }
        const unsigned target=std::min(audioFrame.load(std::memory_order_acquire),frames-1);
        if(id<target&&available(id+1)){
            ++id;videoFrame.store(id,std::memory_order_release);
        }
#if defined(DUSK_GAME_DIAGNOSTICS)
        else if(started.load(std::memory_order_relaxed)){
            ++repeated;
            if(id<target)++late;
        }
        if(id<target)maxBehind=std::max(maxBehind,target-id);
#endif
        return available(id)?&pictures[id%capacity]:nullptr;
    }
    bool mix(std::span<std::int16_t> output,bool mono){
        if(output.empty()||output.size()%2||!playing.load()||!started.load()||cancel.load()||failed.load())return false;
        const unsigned changed=volume.load(std::memory_order_relaxed);
        if(changed!=target){
            target=changed;ramp=rate;step=(float(target)-level)/float(rate);
        }
        unsigned at=audioFrame.load(std::memory_order_relaxed);
        std::size_t done=0;
        while(done<output.size()&&at<frames){
            if(at>=produced.load(std::memory_order_acquire)){
                ++stalls;
#if defined(DUSK_GAME_DIAGNOSTICS)
                blockedByVideo+=at>=videoFrame.load(std::memory_order_acquire)+readAhead;
                missingPcm+=unsigned((output.size()-done)/2);
                firstGap=std::min(firstGap,at);lastGap=at;
#endif
                break;
            }
            const auto& s=sounds[at%readAhead];
            if(!s.samples||s.samples>maxSamples||cursor>=s.samples){failed=true;break;}
            const unsigned take=std::min<unsigned>(s.samples-cursor,(output.size()-done)/2);
            for(unsigned i=0;i<take;++i){
                // The Dolphin codec writes R,L. NDSP interleaves L,R.
                const auto* src=s.pcm.data()+2*(cursor+i);
                if(ramp){--ramp;level+=step;}
                else level=float(target);
                const int gain=volumeTable?volumeTable[std::clamp(int(level),0,127)]:32768;
                int l=int(((gain*src[1])>>15)*.7f),r=int(((gain*src[0])>>15)*.7f);
                if(mono)l=r=(l>>1)+(r>>1);
                output[done++]=std::int16_t(l);output[done++]=std::int16_t(r);
            }
            cursor+=take;
            if(cursor==s.samples){cursor=0;audioFrame.store(++at,std::memory_order_release);}
        }
        std::fill(output.begin()+done,output.end(),0);
        samplesMixed.fetch_add(unsigned(done/2),std::memory_order_relaxed);
        return done!=0;
    }
};
} // namespace dusk::native::movie
