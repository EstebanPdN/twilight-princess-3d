// Vertex program per plan kind (runtime/gx_vertex_variant.hpp): the key and
// the variant the runtime chooses for each plan of a vertex-plans.bin file
// (recorded by gx_pica.cpp, SD file vertex-plans.txt, or written by
// Tools/3ds/test_vertex_variants.py for its sweep). One line per plan:
// "<recorded key> <key> <variant>". The script runs the general program and
// the chosen variant on the plan's rows and vertices and compares the bits.
#include "../runtime/gx_vertex_variant.hpp"
#include <cstdio>
#include <cassert>
#include <cstring>
#include <vector>
using namespace dusk::native::gx;
namespace {
using Record=VertexPlanRecord;
void checkSamples(){
    for(unsigned stride:{32u,36u}){
        std::vector<std::uint8_t> pool(31*stride);
        for(unsigned i=0;i<pool.size();++i)pool[i]=std::uint8_t((i*19)^i>>8);
        for(unsigned length:{3u,6u,9u,12u,15u,18u,30u}){
            std::vector<std::uint16_t> indices(length);
            for(unsigned i=0;i<length;++i)indices[i]=(30+13*i)%31;
            Record r{};r.stride=stride;r.vertices.fill(0xab);
            assert(r.sample(pool.data(),indices));
            assert(r.vertexCount==(length<16?length:16));
            for(unsigned i=0;i<r.vertexCount;++i)
                assert(!std::memcmp(r.vertices.data()+i*stride,pool.data()+indices[i]*stride,stride));
            for(unsigned i=stride*r.vertexCount;i<r.vertices.size();++i)assert(r.vertices[i]==0xab);
            assert(!r.sample(nullptr,indices)&&r.vertexCount==0);
            assert(!r.sample(pool.data(),{})&&r.vertexCount==0);
            r.stride=37;
            assert(!r.sample(pool.data(),indices)&&r.vertexCount==0);
        }
    }
}
}
int main(int argc,char** argv){
    checkSamples();
    if(argc==2&&!std::strcmp(argv[1],"--table")){
        for(unsigned v=1;v<vertexVariantCount;++v)
            std::printf("%u %08lx %08lx %s\n",v,static_cast<unsigned long>(vertexVariants[v].mask),
                        static_cast<unsigned long>(vertexVariants[v].value),vertexVariants[v].name);
        return 0;
    }
    if(argc!=2){std::fprintf(stderr,"usage: vertex_variant_test plans.bin | --table\n");return 2;}
    std::FILE* f=std::fopen(argv[1],"rb");
    if(!f){std::perror(argv[1]);return 2;}
    std::uint32_t head[4]{};
    if(std::fread(head,sizeof(head),1,f)!=1||head[0]!=0x52505644u||head[1]!=1||head[3]!=sizeof(Record)){
        std::fprintf(stderr,"%s: not a vertex-plans.bin of version 1\n",argv[1]);return 2;
    }
    std::vector<Record> records(head[2]);
    if(std::fread(records.data(),sizeof(Record),records.size(),f)!=records.size()){std::fprintf(stderr,"short file\n");return 2;}
    std::fclose(f);
    for(const auto& r:records){
        const std::uint32_t key=vertexPlanKey(r.rows,r.lights,r.key&vertexKey::fogOnly);
        std::printf("%08lx %08lx %u\n",static_cast<unsigned long>(r.key),static_cast<unsigned long>(key),vertexVariantFor(key));
    }
    return 0;
}
