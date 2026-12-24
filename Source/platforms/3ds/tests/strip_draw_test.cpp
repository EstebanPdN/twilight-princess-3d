#include "../native/strip_draw.hpp"
#include <cassert>
#include <cstdio>
#include <random>
#include <vector>
using namespace dusk::pica::strips;

int main(){
    std::mt19937 gen(17356);
    std::vector<Index> list,output;
    unsigned accepted=0;
    for(unsigned i=0;i<4096;++i){
        list.clear();
        const unsigned count=8+gen()%128;
        Index a=gen(),b=gen();
        for(unsigned n=0;n<count;++n){
            const Index c=gen();
            if(n&&(gen()%12==0)){a=gen();b=gen();}
            list.insert(list.end(),{(n&1)?b:a,(n&1)?a:b,c});a=b;b=c;
        }
        output.resize(list.size());
        unsigned length=0;
        const auto result=select(list,output,length);
        assert(result!=Result::invalid);
        if(result!=Result::shorter)continue;
        ++accepted;
        output.resize(length);
        assert(verify(list,output));
        auto& t=trial;t={};t.requested=true;t.mode=1;
        View active{},saved{list.data(),output.data(),unsigned(list.size()),length};
        {
            Scope scope(active,saved);
            assert(t.use(active,list.data(),list.size()));
            assert(!t.use(active,list.data()+3,list.size()-3));
            assert(!t.use(active,list.data(),list.size()-3));
            assert(!t.use(active,output.data(),list.size()));
            {Scope other(active,{});assert(!t.use(active,list.data(),list.size()));}
            assert(t.use(active,list.data(),list.size()));
        }
        assert(!t.use(active,list.data(),list.size()));
        assert(t.draw.eligible==2&&t.draw.converted==2);
        if(list[0]!=list[1]&&list[1]!=list[2]&&list[2]!=list[0]){
            std::swap(list[0],list[1]);
            assert(!verify(list,output));
        }
    }
    assert(accepted>3000);
    std::array<Index,5> malformed{};
    unsigned length=99;
    assert(select(malformed,output,length)==Result::invalid&&length==0);
    assert(!verify(malformed,output));
    trial={};trial.requested=true;trial.upload.current=Trial::budget;
    Staging scratch;
    assert(scratch.build(std::as_bytes(std::span(list)),16384)==0&&trial.upload.limited==1&&!scratch.data);
    std::printf("ordered strips: %u selected from 4096, winding and partial selection verified\n",accepted);
}
