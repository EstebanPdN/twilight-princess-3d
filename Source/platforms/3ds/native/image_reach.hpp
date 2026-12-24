#pragma once
// Which part of an image can show. A soft dot or a splash leaves much of its
// square empty, and the GPU works out every pixel of a quad before the alpha
// test refuses the empty ones: a quad that ends where its image does draws the
// same picture with fewer pixels (JPANative.cpp cutQuads). A Reach is made by
// image_pack.cpp and kept by image_cache.cpp; host test:
// tests/image_bank_test.cpp.
#include <array>
#include <bit>
#include <cstdint>

namespace dusk::pica {
// The step an alpha of 1 to 255 is in. There are four from each power of two
// to the next, as far as whole alphas go: 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 14,
// 16, 20 ... 224.
inline constexpr unsigned reachSteps=32;
constexpr unsigned reachStep(unsigned alpha){
    const unsigned top=unsigned(std::bit_width(alpha))-1;
    return 4*top+((alpha<<2>>top)&3);
}
// For each step the first and last column and row that hold as much alpha.
struct Reach {
    struct Box {
        std::uint8_t left=255,top=255,right=0,bottom=0;
        constexpr bool none() const{return left>right;}
    };
    std::array<Box,reachSteps> boxes{};
};
// The least alpha a texel needs for a pixel to show; over 255: none has it.
// faint: the greatest alpha of a pixel that draws nothing; alpha: what the
// texel's is multiplied by, rounded to the nearest 255th.
constexpr unsigned leastTexel(unsigned faint,unsigned alpha){
    const unsigned need=255*faint+128;
    return need>255*alpha?256:(need+alpha-1)/alpha;
}
// How a quad holds an image: which of its corners is where (bit 0: right, bit
// 1: below), and which sides take the image twice, the second time mirrored.
struct Held {
    std::uint8_t at[4]{};
    bool twice[2]{};
    bool operator==(const Held&) const=default;
};
// corners: the image coordinates of the quad's corners, which go round it.
// False: it holds something else than whole images.
constexpr bool held(const float (&corners)[4][2],const bool (&mirrors)[2],Held& out){
    for(unsigned side=0;side<2;++side){
        float far=0.0f;
        for(const auto& c:corners)far=c[side]>far?c[side]:far;
        for(const auto& c:corners)if(c[side]!=0.0f&&c[side]!=far)return false;
        out.twice[side]=far==2.0f&&mirrors[side];
        if(far!=1.0f&&!out.twice[side])return false;
    }
    unsigned seen=0;
    for(unsigned k=0;k<4;++k){
        const unsigned corner=(corners[k][0]!=0.0f?1u:0u)|(corners[k][1]!=0.0f?2u:0u);
        out.at[corner]=std::uint8_t(k);seen|=1u<<corner;
    }
    return seen==15&&(out.at[0]^out.at[3])==2;
}
// The part of a quad whose pixels can show, in shares of its sides from the
// corner at[0].
struct QuadPart {
    float from[2]{0.0f,0.0f},to[2]{1.0f,1.0f};
    constexpr bool none() const{return !(from[0]<to[0]&&from[1]<to[1]);}
    constexpr float area() const{return (to[0]-from[0])*(to[1]-from[1]);}
};
// Takes from the part what reads no texel of the box: the filter takes a texel
// in up to one texel off its middle. size: the image's; half: pixels may read
// the half-size level, whose texels are pairs of these; repeats: what reaches
// past one end of the image comes back at the other.
constexpr void keepReach(QuadPart& part,const Held& held,const Reach::Box& box,const unsigned (&size)[2],bool half,const bool (&repeats)[2]){
    if(box.none()){part={{0.0f,0.0f},{0.0f,0.0f}};return;}
    const unsigned first[2]{box.left,box.top},last[2]{box.right,box.bottom};
    for(unsigned side=0;side<2;++side){
        float low=half?float(first[side]&~1u)-1.0f:float(first[side])-0.5f;
        float high=half?float(last[side]|1u)+2.0f:float(last[side])+1.5f;
        const float whole=float(size[side]);
        if(repeats[side]&&(low<0.0f||high>whole))continue;
        low/=whole;high/=whole;
        // The mirrored image ends as far from the edge as the first starts.
        if(held.twice[side]){low*=0.5f;high=1.0f-low;}
        part.from[side]=low>part.from[side]?low:part.from[side];
        part.to[side]=high<part.to[side]?high:part.to[side];
    }
}
}
