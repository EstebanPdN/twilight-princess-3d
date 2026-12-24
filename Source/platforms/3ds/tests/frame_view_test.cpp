// Pieces of the frame read as a texture where it stands (native_frame_view.hpp):
// every cell once, and every pixel its samples touch the frame's own one.
#include "../runtime/native_frame_view.hpp"
#include <cassert>
#include <cstdio>
#include <vector>
using namespace dusk::native;
namespace {
// The tile that holds a pixel, `width` tiles to a row, and the place in it.
unsigned word(unsigned x,unsigned y,unsigned width){return ((y/8*width+x/8)*8+y%8)*8+x%8;}
struct Lattice {unsigned columns,rows;std::vector<float> taps;bool exact;unsigned most;};
void check(const Lattice& l){
    for(const unsigned eyes:{1u,2u}){
        std::vector<char> seen(l.columns*l.rows*eyes);
        unsigned pieces=0,moved=0;
        framePieces(l.columns,l.rows,eyes,[&](const FramePiece& p){
            ++pieces;
            for(unsigned j=0;j<unsigned(p.rows);++j)for(unsigned i=0;i<unsigned(p.columns);++i){
                const unsigned column=unsigned(p.column)+i,row=unsigned(p.row)+j;
                assert(row/l.rows==p.eye&&!seen[row*l.columns+column]);
                seen[row*l.columns+column]=1;
                for(const float tap:l.taps){
                    // The filter's place in the texture and the one of a copy, from the middle of the first pixel.
                    const float s=p.x+(i+.5f)*p.width/p.columns+tap-.5f,t=p.y+(j+.5f)*p.height/p.rows+tap-.5f;
                    const float x=(column+.5f)*240/l.columns+tap-.5f,y=(row+.5f)*400/l.rows+tap-.5f;
                    const float dx=s-std::floor(s),dy=t-std::floor(t);
                    // As many pixels on; what is left is the piece's own shift.
                    const unsigned base=word(unsigned(s),unsigned(t),32),tile=base/64;
                    const unsigned fx=tile%30*8+unsigned(s)%8,fy=tile/30*8+unsigned(t)%8;
                    const float asideX=fx+dx-x,asideY=fy+dy-y;
                    assert(std::abs(asideX)<=.501f&&std::abs(asideY)<=.501f);
                    if(l.exact)assert(std::abs(asideX)<1e-3f&&std::abs(asideY)<1e-3f);
                    moved+=std::abs(asideX)>1e-3f||std::abs(asideY)>1e-3f;
                    // All the pixels it reads are neighbours in the frame too, and of the same eye.
                    for(unsigned v=0;v<=(dy>1e-3f);++v)for(unsigned u=0;u<=(dx>1e-3f);++u){
                        assert(s<256&&unsigned(s)+u<256&&fx+u<240&&(fy+v)/400==p.eye);
                        assert(word(unsigned(s)+u,unsigned(t)+v,32)==word(fx+u,fy+v,30));
                    }
                }
            }
        });
        for(const char one:seen)assert(one);
        assert(pieces<=l.most*eyes);
        std::printf("%ux%u, %u eyes: %u pieces, %u of %zu cells aside\n",l.columns,l.rows,eyes,pieces,moved,seen.size());
    }
}
}
int main(){
    check({240,400,{0},true,95});           // pixel for pixel
    check({60,100,{-1.25f,0,1.25f},true,95});// four by four, three taps
    check({64,128,{0},false,200});           // the bloom's bright picture
}
