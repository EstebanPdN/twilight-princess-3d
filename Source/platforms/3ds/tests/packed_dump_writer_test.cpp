#include "../runtime/packed_dump_writer.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace dusk::native::appdump;
// Delay reads of the submitted buffer until the producer needs it again.
// The spare must survive arbitrary writes and a failed handoff.
struct Device {
    using File=unsigned;
    static inline bool enabled,block,fail;
    static inline unsigned flushes;
    static inline std::vector<std::uint8_t> disk;
    static inline void (*task)(void*);
    static inline void* arg;
    static bool available(){return enabled;}
    static std::uint64_t now(){return 1;}
    static bool write(File f,std::uint64_t off,const std::uint8_t* data,std::size_t n,bool final){
        assert(f==7 && off==disk.size() && !task);
        if(fail)return false;
        disk.insert(disk.end(),data,data+n);flushes+=final;
        return true;
    }
    static bool post(void (*callback)(void*),void* p){
        assert(!task);
        if(block)return false;
        task=callback;arg=p;return true;
    }
    static void wait(std::uint64_t*){
        auto copy=task; assert(copy);task=nullptr;copy(arg);
    }
};
using Writer=PackedWriter<Device>;
int main(){
    for(auto parallel:{false,true})for(auto refused:{false,true})for(unsigned size:{257u,512u,640u,1027u}){
        Writer w;w.file=7;w.open=true;
        Device::disk.clear();Device::flushes=0;Device::enabled=parallel;Device::block=refused;
        std::vector<std::uint8_t> memory(size),reference;
        w.out=memory.data();w.capacity=size;w.enableOverlap(256);
        assert(!w.reserve(size+1));
        for(unsigned i=0;i<5000;++i){
            const unsigned n=1+(i*129u)%256;
            auto* bytes=w.reserve(n);assert(bytes);
            for(unsigned j=0;j<n;++j){bytes[j]=std::uint8_t(i+j);reference.push_back(bytes[j]);}
            w.used+=n;assert(w.position()==reference.size());
        }
        assert(w.drain(true)&&!Device::task&&Device::disk==reference&&Device::flushes==1);
        assert(bool(w.overlapped)==(parallel&&!refused&&size>=512));
    }
    for(bool parallel:{false,true}){
        Device::disk.clear();Device::flushes=0;Device::enabled=parallel;Device::block=false;
        std::vector<std::uint8_t> space(2*131072),reference;
        Writer w;w.file=7;w.open=true;w.out=space.data();w.capacity=space.size();w.enableOverlap(65536);
        for(unsigned i=0;i<120;++i){
            unsigned n=50000+(i*377)%11003;
            auto* out=w.reserve(n);assert(out && w.offset%32768==0);
            std::memset(out,i,n);w.used+=n;reference.insert(reference.end(),n,i);
            assert(w.position()==reference.size());
        }
        assert(w.drain(true)&&Device::disk==reference&&Device::flushes==1);
    }
    for(bool cancel:{false,true}){
        Device::disk.clear();Device::enabled=true;Device::block=false;
        std::uint8_t memory[512]{};
        Writer w;w.file=7;w.open=true;w.out=memory;w.capacity=512;w.enableOverlap(256);
        w.used=256;assert(w.reserve(8)&&w.pending);
        Device::fail=!cancel;w.used=8;
        if(cancel)w.collect();
        else assert(!w.drain(true)&&w.failed);
        assert(!Device::task&&!w.pending);
    }
    std::puts("PASS exact dump byte stream, 80000 blocks, single flush, serial fallback, cancellation and I/O failure");
}
