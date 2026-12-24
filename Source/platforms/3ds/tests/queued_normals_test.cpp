#include "../native/packed_uniforms.hpp"
#include "../native/queued_normals.hpp"
#include <cassert>
#include <cstdio>
#include <limits>
#include <random>
using namespace dusk::pica;
int main(){
    namespace q=queued_normals;
    float m[separateNormals][3][4]{};
    assert(!q::suitable(nullptr,1)&&!q::suitable(m,0)&&!q::suitable(m,separateNormals+1));
    for(float x:{0x1p-63f,-0x1p-67f,0x1p21f,std::numeric_limits<float>::infinity(),
                 std::numeric_limits<float>::quiet_NaN()}){
        m[0][1][1]=x;
        assert(!q::suitable(m,1));
    }
    std::array<std::byte,2*packed::maxBytes> blob{};
    DrawUniforms decoded{};
    packed::Dirty dirty{};
    std::mt19937 random(107);
    for(unsigned i=0;i<8192;++i){
        DrawUniforms src{};
        const unsigned count=1+i%separateNormals;
        for(auto& mat:m)for(auto& row:mat)for(float& x:row)x=float(int(random()&65535)-32768)*0x1p-9f;
        m[0][0][0]=-0.f;
        m[0][1][1]=-0x1p-62f;
        assert(q::suitable(m,count));
        q::publish(m,count,src.palette);
        assert(!std::signbit(src.palette.position[0][0]));
        assert(q::reconstruct(src.palette,false));
        src.pointCount=i%7;
        src.warpCount=i%3;
        src.lit=(i&1)!=0;
        src.depthSnapshot=(i&2)!=0;
        src.viewProjection[1][1]=float(i);
        const auto n=packed::pack(src,blob.data(),blob.size(),nullptr,true);
        const auto full=packed::pack(src,blob.data()+n,blob.size()-n);
        assert(n&&full==n+48*count);
        assert(!packed::pack(src,blob.data(),n-1,nullptr,true));
        assert(!packed::unpack(blob.data(),n+full,decoded,dirty)&&dirty.everything);
        assert(!packed::unpack(blob.data(),n-1,decoded,dirty,true)&&dirty.everything);
        assert(packed::unpack(blob.data(),n+full,decoded,dirty,true)==n);
        assert(q::reconstruct(decoded.palette,false));
        const auto bytes=count*3*sizeof(Row);
        assert(!std::memcmp(decoded.palette.position.data(),src.palette.position.data(),bytes));
        assert(!std::memcmp(decoded.palette.normal.data(),src.palette.normal.data(),bytes));
        assert(decoded.pointCount==src.pointCount&&decoded.warpCount==src.warpCount);
        assert(decoded.lit==src.lit&&decoded.depthSnapshot==src.depthSnapshot&&decoded.viewProjection==src.viewProjection);
        assert(packed::unpack(blob.data()+n,full,decoded,dirty)==full);
        assert(q::reconstruct(decoded.palette,true)&&!q::trial.sink.different);
        if(i==8191){
            decoded.palette.normal[0][3]=1;
            assert(q::reconstruct(decoded.palette,true)&&q::trial.sink.different==1);
        }
    }
    for(unsigned bad:{0u,separateNormals+1}){
        decoded.palette.count=bad;
        assert(!q::reconstruct(decoded.palette,false));
        assert(!packed::pack(decoded,blob.data(),blob.size(),nullptr,true));
        packed::Head head{};
        std::memcpy(&head,blob.data(),sizeof head);
        head.paletteCount=bad;
        std::memcpy(blob.data(),&head,sizeof head);
        assert(!packed::unpack(blob.data(),blob.size(),decoded,dirty,true));
    }
    std::puts("queued normals: 8192 adjacent compact and full records");
}
