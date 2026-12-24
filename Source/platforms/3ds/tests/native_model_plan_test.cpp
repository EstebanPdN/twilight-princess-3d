#include "native/model_plan.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>
using namespace dusk::pica;
namespace {
unsigned word(const std::vector<std::byte>& d,unsigned at){unsigned v=0;for(unsigned n=0;n<4;++n)v|=std::to_integer<unsigned>(d[at+n])<<(8*n);return v;}
void put(std::vector<std::byte>& d,unsigned at,unsigned v){for(unsigned n=0;n<4;++n)d[at+n]=std::byte(v>>(8*n));}
void repair(std::vector<std::byte>& d){put(d,44,crc32(std::span(d).first(44),std::span(d).subspan(48)));}
}
int main(int argc,char** argv){
    assert(argc==3);std::ifstream file(argv[1],std::ios::binary);assert(file.good());std::vector<char> raw((std::istreambuf_iterator<char>(file)),{});std::vector<std::byte> bytes(raw.size());std::memcpy(bytes.data(),raw.data(),raw.size());auto plan=std::make_unique<ModelPlan>();
    assert(ModelPlan::open(bytes,*plan)==PackError::none&&plan->size()==2&&plan->uniformCount()==2);
    assert(plan->bindings(0).empty()&&plan->bindings(64).empty()&&plan->bindings(63).size()==2);
    for(unsigned bit:{1u,2u,4u,16u,32u})assert(plan->bindings(63^bit).empty());
    PartBinding part;unsigned pass;assert(plan->entry(0,part,pass)&&part.mesh==1&&part.material==1&&part.samplerMask==3&&part.samplers[1].lodBias==-152&&pass==0);
    assert(plan->uniform(0)->paletteCount==2&&plan->uniform(0)->palette[1]==2&&plan->uniform(1)->palette[1]==3&&plan->uniform(1)->anchor==1);
    assert(!plan->entry(2,part,pass)&&part.mesh==0&&!plan->uniform(2));
    // Every decoded binding is owned, including after unaligned file input and
    // mutation/release of the source metadata bytes.
    auto unaligned=std::vector<std::byte>(bytes.size()+1);std::memcpy(unaligned.data()+1,bytes.data(),bytes.size());assert(ModelPlan::open(std::span(unaligned).subspan(1),*plan)==PackError::none);
    std::fill(unaligned.begin(),unaligned.end(),std::byte{});assert(plan->entry(0,part,pass)&&part.material==1);
    unsigned rejected=0;
    for(unsigned size=0;size<bytes.size();++size){assert(ModelPlan::open(std::span(bytes).first(size),*plan)!=PackError::none&&plan->size()==0&&plan->bindings(63).empty());++rejected;}
    for(unsigned at=0;at<bytes.size();++at){auto bad=bytes;bad[at]^=std::byte{1};assert(ModelPlan::open(bad,*plan)!=PackError::none&&plan->size()==0);++rejected;}
    const auto slots=word(bytes,32);
    assert(ModelPlan::open(bytes,*plan)==PackError::none);
    const std::array<std::uint8_t,3> expectedUv{2,1,0};
    assert(plan->uniform(0)->mapped && plan->uniform(0)->coordinates==expectedUv && plan->uniform(0)->parameterColors==89);
    for(unsigned mask:{0x1280u,0x1900u,0x10001200u,0x1100ffu,0x201200u,0x11100u}){
        auto bad=bytes;put(bad,slots+44,mask);repair(bad);
        assert(ModelPlan::open(bad,*plan)!=PackError::none);++rejected;
    }
    auto vertex=bytes;put(vertex,slots+44,word(vertex,slots+44)|(1u<<20));repair(vertex);
    // A slot cannot declare both live lighting and an unlit vertex channel.
    assert(ModelPlan::open(vertex,*plan)!=PackError::none);++rejected;
    put(vertex,slots+44,word(vertex,slots+44)&~(1u<<22));repair(vertex);
    assert(ModelPlan::open(vertex,*plan)==PackError::none&&plan->uniform(0)->vertexColor);
    assert(!plan->uniform(0)->sceneInputs);
    // Bit 31: unit 0 reads the game's frame copy (the runtime's frame
    // snapshot) through its coordinate; never with a motion track.
    {auto snap=bytes;put(snap,slots+44,word(snap,slots+44)|(1u<<31));repair(snap);
        assert(ModelPlan::open(snap,*plan)==PackError::none&&plan->uniform(0)->sceneSnapshot&&!plan->uniform(1)->sceneSnapshot);
        assert(plan->uniform(0)->coordinates==expectedUv&&plan->uniform(0)->parameterColors==89);
        put(snap,slots+44,word(snap,slots+44)|(4u<<24));repair(snap);assert(ModelPlan::open(snap,*plan)!=PackError::none);++rejected;}
    assert(ModelPlan::open(bytes,*plan)==PackError::none&&!plan->uniform(0)->sceneSnapshot);
    auto old=bytes;put(old,8,1);repair(old);
    assert(ModelPlan::open(old,*plan)!=PackError::none);
    put(old,slots+44,0);put(old,slots+48+44,0);repair(old);
    assert(ModelPlan::open(old,*plan)==PackError::none && !plan->uniform(0)->mapped);
    assert(plan->uniform(0)->coordinates[0]==0 && plan->uniform(0)->parameterColors==0);
    // Version 3: uniform material IDs carry a multipass pass index in bits
    // 16-18; the producer reads the source material, the parts of that slot
    // use the native ID material|pass<<16. Older versions refuse version 3.
    {assert(word(bytes,48+64+8)==1&&word(bytes,48+64+4)==1&&word(bytes,slots+48)==1);
        auto multi=bytes;put(multi,8,3);put(multi,48+64+4,0x10001);put(multi,slots+48,0x10001);repair(multi);
        assert(ModelPlan::open(multi,*plan)==PackError::none&&plan->uniform(1)->material==1&&plan->uniform(1)->pass==1&&plan->uniform(0)->pass==0);
        assert(plan->entry(1,part,pass)&&part.material==0x10001&&plan->uniform(1)->mapped);
        for(auto [partId,slotId]:std::vector<std::pair<unsigned,unsigned>>{{1,0x10001},{0x10001,1},{0x80001,0x80001},{0x10000,0x10000}}){
            auto bad=multi;put(bad,48+64+4,partId);put(bad,slots+48,slotId);repair(bad);assert(ModelPlan::open(bad,*plan)!=PackError::none&&plan->size()==0);++rejected;}
        auto future=multi;put(future,8,5);repair(future);assert(ModelPlan::open(future,*plan)==PackError::header);++rejected;
        // Version 4: the same slots with up to sixteen 16-bit matrix IDs.
        auto wide=multi;put(wide,8,4);repair(wide);assert(ModelPlan::open(wide,*plan)==PackError::layout);++rejected; // Eight 32-bit ones: 1, 0, 2...
        const auto id=[](std::vector<std::byte>& d,unsigned at,unsigned v){d[at]=std::byte(v);d[at+1]=std::byte(v>>8);};
        const auto palette=[&](std::vector<std::byte>& d,unsigned slot,unsigned count,unsigned first){
            const unsigned at=slots+slot*48;put(d,at+8,count);for(unsigned n=0;n<16;++n)id(d,at+12+2*n,n<count?first+n:0);};
        for(unsigned count=1;count<=16;++count){
            auto good=wide;palette(good,0,count,1);palette(good,1,17-count,65535-16);repair(good);
            assert(ModelPlan::open(good,*plan)==PackError::none&&plan->uniform(0)->paletteCount==count&&plan->uniform(1)->paletteCount==17-count);
            for(unsigned n=0;n<16;++n)assert(plan->uniform(0)->palette[n]==(n<count?1+n:0)&&plan->uniform(1)->palette[n]==(n<17-count?65519+n:0));
            assert(plan->uniform(1)->material==1&&plan->uniform(1)->pass==1&&plan->uniform(0)->coordinates==expectedUv&&plan->uniform(0)->parameterColors==89);
            // A hole, an ID past the count, a count past the IDs.
            auto bad=good;id(bad,slots+12+2*(count-1),0);repair(bad);assert(ModelPlan::open(bad,*plan)==PackError::layout&&plan->size()==0);++rejected;
            if(count<16){bad=good;id(bad,slots+12+2*count,7);repair(bad);assert(ModelPlan::open(bad,*plan)==PackError::layout);++rejected;}
            for(unsigned wrong:{0u,count+1,17u}){bad=good;put(bad,slots+8,wrong);repair(bad);assert(ModelPlan::open(bad,*plan)==PackError::layout);++rejected;}
        }}
    assert(ModelPlan::open(bytes,*plan)==PackError::none);
    for(auto [at,value]:std::vector<std::pair<unsigned,unsigned>>{{24,64},{48,0},{52,0},{56,2},{60,8},{64,2},{68,1},{108,1},{slots,99},{slots+4,0},{slots+8,0},{slots+12,0},{slots+20,1},{slots+44,1}}){auto bad=bytes;put(bad,at,value);repair(bad);assert(ModelPlan::open(bad,*plan)!=PackError::none&&plan->size()==0);++rejected;}
    for(unsigned at:{72u,73u,74u,75u,76u,77u,78u,79u,82u,83u}){auto bad=bytes;bad[at]=std::byte{255};repair(bad);assert(ModelPlan::open(bad,*plan)!=PackError::none&&plan->size()==0);++rejected;}
    std::ifstream biases(argv[2]);assert(biases.good());unsigned cases=0;
    for(int rawBias=-32768;rawBias<32768;++rawBias){int expected;assert(biases>>expected);volatile float hundredths=1.0f/100.0f;float bias=float(rawBias)*hundredths;bias=bias<-4?-4:bias>=4?3.99f:bias;const int quantized=int(std::trunc(bias*32.0f));assert(quantized*8==expected);++cases;}
    std::printf("PASS owned native model plan, explicit producer gates, hierarchy bindings, %u malformed/truncated refusals and %u independent source-bias values\n",rejected,cases);
}
