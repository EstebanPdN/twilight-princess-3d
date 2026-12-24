#pragma once
// The top screen's picture read where it stands. The PICA stores a picture and
// a texture alike, 8 by 8 pixels after 8 by 8, but this one has 30 such tiles
// to a row and a texture a power of two. As a texture 32 tiles wide it has all
// of its tiles, and only the rows break at other places. Quads of a tile row
// each, in two where the texture's row ends, put them together again. So a pass
// needs no copy of the frame, some 0.6 ms of the GPU (test 76) and a stop
// between two command lists, nor of its depth.
#include <cmath>
namespace dusk::native {
struct FramePiece {
    unsigned eye;
    float column,row,columns,rows; // cells of the target, row 0 the first in memory
    float x,y,width,height;        // pixels of the texture
};
// Runs of `cells` cells of `pitch` pixels whose samples lie on one side of every
// edge: each(first, count, side, shift). The linear filter reads two pixels; a
// cell with one of them beyond an edge reads the nearer alone, half a pixel
// aside at most.
template<class Side,class Each>
void frameRuns(unsigned cells,float pitch,Side side,Each each){
    unsigned first=0,current=0;
    float moved=0;
    for(unsigned n=0;n<=cells;++n){
        unsigned at=~0u;
        float shift=0;
        if(n<cells){
            const float sample=(n+.5f)*pitch-.5f,pixel=std::floor(sample);
            at=side(unsigned(pixel));
            if(sample>pixel&&side(unsigned(pixel)+1)!=at){
                shift=pixel-sample;
                if(shift<-.5f){shift+=1;at=side(unsigned(pixel)+1);}
            }
        }
        if(n&&(at!=current||shift!=moved)){each(first,n-first,current,moved);first=n;}
        current=at;moved=shift;
    }
}
// A target of `columns` by `rows` cells an eye over the frame's 240 by 400, or
// over both eyes' 800 rows, as pieces of a texture 256 wide.
template<class Each>
void framePieces(unsigned columns,unsigned rows,unsigned eyes,Each each){
    const float across=240.f/columns,along=400.f/rows;
    for(unsigned eye=0;eye<eyes;++eye)
        frameRuns(rows,along,[](unsigned y){return y/8;},[&](unsigned row,unsigned rowCount,unsigned tileRow,float down){
            const unsigned tile=(50*eye+tileRow)*30,left=tile%32,top=tile/32;
            frameRuns(columns,across,[&](unsigned x){return (left+x/8)/32;},[&](unsigned column,unsigned columnCount,unsigned after,float aside){
                each(FramePiece{eye,float(column),float(rows*eye+row),float(columnCount),float(rowCount),
                                column*across+aside+8.f*left-256.f*after,row*along+down+8.f*(top+after)-8.f*tileRow,
                                columnCount*across,rowCount*along});
            });
        });
}
}
