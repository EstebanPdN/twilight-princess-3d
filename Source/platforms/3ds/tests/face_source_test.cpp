#include "../native/face_source.hpp"
#include "../native/face_patterns.hpp"
#include <cassert>
#include <cstring>
#include <vector>
using namespace dusk::pica;
using namespace dusk::pica::portrait;
int main(){
    static_assert(face::pattern(0,6)==0 && face::pattern(2,6)==1 && face::pattern(7,6)==6);
    static_assert(face::pattern(6)==7 && face::pattern(7)==0);
    assert(facial("Moi_Face") && facial("AL_eye.3") && !facial("surface") && !facial("eyepatch"));
    // Two rows of two tiles, different red for each 4x4 sub-block. The
    // native T coordinate is inverted, including within each Morton tile.
    std::vector<U8> data(32+96+128);
    auto* p=data.data()+32;
    data[15]=1; std::memcpy(p,"TEX1",4);p[7]=224;p[9]=1;p[15]=24;p[19]=56;
    p[24]=14;p[27]=16;p[29]=16;p[55]=72;
    p[57]=1;p[63]=8;std::memcpy(p+64,"al_face",8);
    for(unsigned i=0;i<16;++i){
        auto* block=p+96+i*8;
        block[0]=U8((i+1)<<3);
        block[4]=0x55; // source top row uses black instead
    }
    SourceIdentity key{};key.bytes=data.size();
    for(unsigned n=0;n<data.size();++n){
        Record r{};assert(!inspect(Bytes(data.data(),n),r));
    }
    Cache c;c.capture(key,data);
    assert(c.maskFor(key)==1 && !c.rgba(key,0,16,16) && !c.rgba(key,1,8,16));
    std::uint64_t skin{};
    assert(c.maskFor(key,&skin)==1 && skin==1);
    std::memcpy(p+64,"al_face2_32",12);
    Record hi{};
    assert(inspect(data,hi)&&hi.skin==1&&hi.mask==0);
    std::memcpy(p+64,"al_eye.1",9);
    Record lid{};
    assert(inspect(data,lid)&&lid.skin==0&&lid.mask==1);
    std::fill(data.begin(),data.end(),0);
    auto* pixels=c.rgba(key,1,16,16);assert(pixels);
    for(unsigned y=0;y<16;++y)for(unsigned x=0;x<16;++x){
        const unsigned sy=15-y;
        const unsigned v=1+8*(sy/8)+4*(x/8)+2*((sy/4)%2)+(x/4)%2;
        unsigned i=64*(y/8*2+x/8);
        for(unsigned b=0;b<3;++b)i|=((x>>b)&1u)<<(2*b)|((y>>b)&1u)<<(2*b+1);
        auto* rgba=pixels+4*i;
        assert(rgba[0]==255 && !rgba[1] && !rgba[2] && rgba[3]==(sy%4?(v<<3 | v>>2):0));
    }
    std::free(pixels);
    std::array<U8,32> blocks{};
    std::array<U8,256> texels{};
    blocks[2]=255;blocks[3]=255;blocks[7]=0xff;
    expand(blocks.data(),texels.data(),8,8);
    assert(texels[128]==0 && texels[129]==127 && texels[130]==127 && texels[131]==127);
}
