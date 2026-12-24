// Validate the native THP bounds and queue against a locally supplied disc.
// No movie data is part of this test or written to a file.
#include "../runtime/movie_stream.hpp"
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>
using namespace dusk::native::movie;
namespace {
void queueTest(){
    auto box=std::make_unique<Queue>();auto& q=*box;
    q.frames=2009;q.playing=true;
    std::atomic<bool> reading{true};
    auto prepare=[&](unsigned i,Sound& s){
        s.samples=13+i%103;
        for(unsigned k=0;k<s.samples;++k){
            s.pcm[2*k]=std::int16_t(-int(3*i+k));s.pcm[2*k+1]=std::int16_t(5*i+k);
        }
    };
    std::array<std::int16_t,64> buffer{};
    unsigned id=0;
    assert(!q.current(id)&&!q.mix(buffer,false));
    for(unsigned i=0;i<Queue::readAhead;++i){auto* s=q.writable();assert(s);prepare(i,*s);q.publish();}
    assert(!q.writable()&&!q.current(id));
    // Deliberately finish the later jobs before the first one.
    for(unsigned i=0;i<Queue::capacity-1;++i){
        unsigned at{};auto* pic=q.claim(at);
        assert(pic&&at==i);pic->image[0]=at;pic->image.back()=~at;
        if(i)q.complete(at);
    }
    assert(!q.current(id));q.complete(0);
    assert(q.current(id)&&id==0);
    auto decode=[&]{
        while(q.claimed.load()<q.frames){
            unsigned at;
            if(auto* pic=q.claim(at)){
                pic->image[0]=at;std::this_thread::yield();pic->image.back()=~at;
                q.complete(at);
            }else std::this_thread::yield();
        }
    };
    std::thread decoder0(decode),decoder1(decode),decoder2(decode);
    q.started=true;q.playing=false;assert(!q.current(id)&&!q.mix(buffer,false));q.playing=true;
    std::thread producer([&]{
        for(unsigned i=Queue::readAhead;i<q.frames;){
            if(auto* s=q.writable()){prepare(i++,*s);q.publish();}
            else std::this_thread::yield();
        }
    });
    std::thread audio([&]{
        unsigned f=0,pos=0;
        while(f<q.frames){
            const auto before=q.samplesMixed.load();
            const bool mono=f%7==5;
            const auto ok=q.mix(buffer,mono);
            const auto count=q.samplesMixed.load()-before;
            assert(ok==(count!=0));
            for(unsigned k=0;k<count;++k){
                int l=int(.7f*(5*f+pos)),r=int(.7f*-int(3*f+pos));
                if(mono)l=r=(l>>1)+(r>>1);
                assert(buffer[2*k]==l&&buffer[2*k+1]==r);
                if(++pos==13+f%103){++f;pos=0;}
            }
            for(unsigned k=count*2;k<buffer.size();++k)assert(!buffer[k]);
            if(!count)std::this_thread::yield();
        }
        reading=false;
    });
    unsigned prev=0;
    do {
        const auto* s=q.current(id);
        assert(s&&id>=prev&&id<=prev+1&&s->image[0]==id&&s->image.back()==~id);
        prev=id;
        std::this_thread::yield();
        assert(s->image[0]==id&&s->image.back()==~id);
    }while(reading||id+1<q.frames);
    producer.join();decoder0.join();decoder1.join();decoder2.join();audio.join();
    assert(q.decoded.load()==q.frames&&q.claimed.load()==q.frames);
    assert(q.finished()&&!q.writable()&&!q.failed);
    q.cancel=true;assert(!q.current(id)&&!q.mix(buffer,false));
}
void colorTest(){
    // Independent evaluation of the four GX stages for every 8-bit input.
    const auto tev=[](int b,int k,int d,bool sub=false,int scale=1){
        const auto product=b*(k+(k>>7))*scale;
        return d*scale+(sub?-((product+127)>>8):((product+128)>>8));
    };
    for(unsigned u=0;u<256;++u)for(unsigned v=0;v<256;++v){
        const int r=tev(v,179,-90,false,2);
        const int b=tev(0,0,tev(u,226,-114),false,2);
        const int g=tev(v,182,tev(u,88,135,true),true);
        for(unsigned y=0;y<256;++y){
            auto add=[&](int a){return unsigned(std::clamp(tev(y,255,a),0,255));};
            const auto rgb=(add(r)<<24)|(add(g)<<16)|(add(b)<<8)|255;
            assert(pixel(y,u,v)==rgb);
        }
    }
    std::vector<std::uint8_t> planes(videoBytes);
    std::vector<std::uint32_t> output(tileWords);
    for(unsigned i=0;i<planes.size();++i)planes[i]=std::uint8_t(17*i+(i>>5)*83+(i>>12));
    assert(!convert(std::span(planes).first(videoBytes-1),output));
    assert(!convert(planes,std::span(output).first(tileWords-1)));
    assert(convert(planes,output));
    for(unsigned y=0;y<displayHeight;++y)for(unsigned x=0;x<displayWidth;++x){
        auto from=[&](unsigned w,unsigned h,unsigned offset){
            unsigned xx=unsigned((x+.5)*w/displayWidth),yy=unsigned((y+.5)*h/displayHeight);
            return planes[offset+32*(yy/4*(w/8)+xx/8)+(yy%4)*8+xx%8];
        };
        unsigned to=64*(y/8*(displayWidth/8)+x/8);
        for(unsigned k=0;k<3;++k)to|=((x>>k&1)|((y>>k&1)<<1))<<(2*k);
        assert(output[to]==pixel(from(width,height,0),from(width/2,height/2,width*height),
                                 from(width/2,height/2,width*height*5/4)));
    }
}
void corruptionTest(Bytes data,const Stream& before,const Stream::Frame& valid){
    for(unsigned k=0;k<data.size();++k){
        Stream copy=before;Stream::Frame f;
        assert(!copy.next(data.first(k),f));
        assert(f.video.empty()&&f.audio.empty()&&copy.index==before.index);
    }
    for(unsigned k:{0u,4u,8u,12u,16u+unsigned(valid.video.size()),20u+unsigned(valid.video.size())}){
        std::vector<std::uint8_t> damaged(data.begin(),data.end());
        std::memset(damaged.data()+k,255,4);
        Stream copy=before;Stream::Frame f;
        assert(!copy.next(damaged,f));
    }
    const auto count=unsigned(valid.video.size());
    auto dst=std::make_unique<std::uint8_t[]>(videoBytes);
    assert(THPVideoDecodeSized(valid.video.data(),count,dst.get(),videoBytes-1,width,height));
    assert(THPVideoDecodeSized(valid.video.data(),count,dst.get(),videoBytes,width-16,height));
    assert(THPVideoDecodeSized(valid.video.data(),count,dst.get(),videoBytes,width,height+16));
    assert(THPVideoDecodeSized(nullptr,0,dst.get(),videoBytes,width,height));
    assert(THPVideoDecodeSized(valid.video.data(),count,nullptr,videoBytes,width,height));
    for(unsigned k=0;k<count-5;k+=13){
        std::vector<std::uint8_t> partial(valid.video.begin(),valid.video.begin()+k);
        partial.push_back(255);partial.push_back(217);
        assert(THPVideoDecodeSized(partial.data(),unsigned(partial.size()),dst.get(),videoBytes,width,height));
    }
    for(unsigned i=0;i<350;i+=3){
        std::vector<std::uint8_t> damaged(valid.video.begin(),valid.video.end());
        damaged[i]^=0xff;
        (void)THPVideoDecodeSized(damaged.data(),count,dst.get(),videoBytes,width,height);
    }
}
}
int main(int argc,char** argv){
    queueTest();colorTest();
    if(argc==1)return 0;
    assert(argc==5);
    auto* in=std::fopen(argv[1],"rb");assert(in);
    assert(!std::fseek(in,std::atol(argv[2]),SEEK_SET));
    const auto fileBytes=unsigned(std::atol(argv[3]));
    const bool full=std::atoi(argv[4])!=0;
    std::array<std::uint8_t,headerBytes> h{};
    assert(std::fread(h.data(),1,h.size(),in)==h.size());
    Stream stream;
    for(unsigned i=0;i<h.size();++i)assert(!stream.open(Bytes(h).first(i),fileBytes));
    for(unsigned i:{0u,4u,8u,12u,16u,20u,24u,28u,32u,36u,40u,44u,48u,52u,68u,72u,76u,80u,84u,88u,92u}){
        auto invalid=h;invalid[i]^=0x80;assert(!stream.open(invalid,fileBytes));
    }
    assert(stream.open(h,fileBytes));assert(stream.frames==3778&&stream.samples==4037490);
    auto slot=std::make_unique<Sound>();
    auto decodedImage=std::make_unique<Picture>();
    std::vector<std::uint8_t> data(maxFrame),planes(videoBytes);
    unsigned decoded=0;
    for(unsigned i=0;i<stream.frames;++i){
        const auto n=stream.size;
        assert(n<=data.size()&&std::fread(data.data(),1,n,in)==n);
        const auto before=stream;
        Stream::Frame frame;
        assert(stream.next(Bytes(data).first(n),frame));
        if(i==0)corruptionTest(Bytes(data).first(n),before,frame);
        assert(THPAudioDecode(slot->pcm.data(),frame.audio.data(),0)==frame.count);
        if(full||i%97==0||i+1==stream.frames){
            assert(!THPVideoDecodeSized(frame.video.data(),unsigned(frame.video.size()),planes.data(),videoBytes,width,height));
            assert(convert(planes,decodedImage->image));
            ++decoded;
            if(full){
                assert(std::fwrite(planes.data(),1,planes.size(),stdout)==planes.size());
                assert(std::fwrite(slot->pcm.data(),4,frame.count,stdout)==frame.count);
            }
        }
    }
    assert(stream.offset==stream.bytes&&stream.played==stream.samples);
    Stream::Frame extra;assert(!stream.next({},extra));
    assert(std::fclose(in)==0);
    std::fprintf(stderr,"Movie packets %u, decoded %u, samples per channel %u, queue bytes %zu\n",
                 stream.index,decoded,stream.played,sizeof(Queue));
}
