#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <cstring>

namespace dusk::native::appdump {
// One producer, one outstanding write. Offsets include bytes submitted to
// the card. The two buffers live inside the original dump scratch region.
// Only the producer changes offsets, sizes or the published error state.
template<class Device>
struct PackedWriter {
    using Byte=std::uint8_t;
    typename Device::File file{};
    bool open{},failed{};
    Byte* out{};
    std::size_t capacity{},used{},unit{};
    std::uint64_t offset{},ticks{},waitTicks{};
    unsigned writes{},overlapped{};
    Byte* spare{};
    bool pending{};
    struct Transfer {
        typename Device::File file{};
        const Byte* data{};
        std::uint64_t offset{};
        std::size_t bytes{};
        bool final{},ok{};
        std::uint64_t ticks{};
    } transfer;
    void enableOverlap(std::size_t largest){
        const auto half=(capacity/2)&~std::size_t(63);
        if(!out||used||!largest||half<largest||!Device::available())return;
        spare=out+half;
        capacity=half;
    }
    std::uint64_t position()const{return offset+used;}
    static void issue(void* arg){
        auto& t=*static_cast<Transfer*>(arg);
        const auto start=Device::now();
        t.ok=Device::write(t.file,t.offset,t.data,t.bytes,t.final);
        t.ticks=Device::now()-start;
    }
    void collect(){
        if(pending){
            Device::wait(&waitTicks);
            pending=false;
            failed|=!transfer.ok;
            ticks+=transfer.ticks;
        }
    }
    bool drain(bool final,std::size_t required=0){
        collect();
        if(!open||failed)return false;
        if(!used)return true;
        // Keep sequential transfers sector and cluster aligned. Copy at
        // most one short tail, and only when the next block still fits.
        const auto remainder=used%(32u*1024);
        const auto tail=!final && used>remainder && required<=capacity-remainder?remainder:0;
        const auto sent=used-tail;
        transfer={file,out,offset,sent,final,false,0};
        if(!final && spare && Device::post(issue,&transfer)){
            pending=true;
            ++overlapped;
            std::swap(out,spare);
        }else{
            issue(&transfer);
            ticks+=transfer.ticks;
            if(!transfer.ok){failed=true;return false;}
        }
        ++writes;
        offset+=sent;
        if(tail)std::memmove(out,transfer.data+sent,tail);
        used=tail;
        return true;
    }
    Byte* reserve(std::size_t bytes){
        if(!open||failed||bytes>capacity||used>capacity)return nullptr;
        if(capacity-used<bytes && !drain(false,bytes))return nullptr;
        return out+used;
    }
};
}
