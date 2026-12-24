#!/usr/bin/env python3
"""A texture object names the image it was set from for as long as it exists.

The native renderer draws the round shadows from a texture object the logo
scene sets once. A table of 64 objects held the images: the map sets seven new
objects in every area, so after nine areas the shadows' entry was overwritten
and no rupee, small enemy or far person had a shadow until the title screen.

The functions are the game's own text, compiled against small stand-ins.
"""
from pathlib import Path
import subprocess,sys,tempfile
ROOT=Path(__file__).resolve().parents[2]
SOURCE=ROOT/'Source'

STUB='''
#include <cassert>
#include <cstdio>
#include <vector>
#include "helpers/gx_helper.h"
#include "JSystem/JUtility/JUTTexture.h"
#undef JUT_ASSERT
#define JUT_ASSERT(line,condition) assert(condition)
#undef OSPanic
#define OSPanic(...) assert(!"panic")
#undef JKR_NEW
#undef JKR_DELETE
#define JKR_NEW new
#define JKR_DELETE(object) delete object
#undef DUSK_DESKTOP_ONLY
#define DUSK_DESKTOP_ONLY(...)
namespace dusk::native{
bool retainArchiveTextureForLifetime(const ResTIMG*){return true;}
const char* textureResourceFailure(){return "";}
}
static ResTIMG always[128];
static void* dComIfG_getObjectRes(const char*,int index){return &always[index];}
AGGREGATE
dMpath_n::dTexObjAggregate_c dMpath_n::m_texObjAgg;
const ResTIMG* s_mapIcons[dMpath_n::dTexObjAggregate_c::TEX_OBJ_NUMBER];
FUNCTIONS
int main(){
    for(auto& image:always){image.minFilter=GX_NEAR;image.magFilter=GX_NEAR;image.mipmapCount=1;}
    static TGXTexObj shadow;
    assert(!mDoLib_nativeTexObjImage(&shadow));
    mDoLib_setResTimgObj(&always[0x4A],&shadow,0,nullptr); // The logo scene, once a session.
    std::vector<std::vector<char>> holes; // New objects land at new addresses.
    for(int area=0;area<100;area++){
        auto& map=dMpath_n::m_texObjAgg;
        map.create();
        auto* actor=new TGXTexObj; // A mirror or a stone's mark.
        mDoLib_setResTimgObj(&always[area%60],actor,0,nullptr);
        for(int i=0;i<7;i++)assert(mDoLib_nativeTexObjImage(map.getTexObjPointer(i))==s_mapIcons[i]);
        assert(mDoLib_nativeTexObjImage(actor)==&always[area%60]);
        assert(mDoLib_nativeTexObjImage(&shadow)==&always[0x4A]);
        delete actor;
        map.remove();
        holes.emplace_back(64+area);
    }
    TGXTexObj reused;
    mDoLib_setResTimgObj(&always[1],&reused,0,nullptr);
    mDoLib_setResTimgObj(&always[2],&reused,0,nullptr);
    assert(mDoLib_nativeTexObjImage(&reused)==&always[2]); // Another image for the same object.
    dtexobj::init(&reused,always,8,8,GX_TF_I4,GX_CLAMP,GX_CLAMP,GX_FALSE);
    assert(!mDoLib_nativeTexObjImage(&reused)); // Set from plain pixels: not the old image.
    mDoLib_setResTimgObj(&always[3],&reused,0,nullptr);
    reused.reset();
    assert(!mDoLib_nativeTexObjImage(&reused)); // Released.
    std::puts("texture objects: round shadows keep their image over 100 areas");
}
'''

def function(text,head,end='\n}\n'):
    start=text.index(head)
    return text[start:text.index(end,start)+len(end)]

def main():
    source=Path(sys.argv[1]).resolve() if len(sys.argv)>1 else SOURCE # Another tree, to see the test fail.
    library=(source/'src/m_Do/m_Do_lib.cpp').read_text()
    path=(source/'src/d/d_map_path.cpp').read_text()
    header=(source/'include/d/d_map_path.h').read_text()
    # From the native lookup to the end of the setter, the table of an older tree included.
    first=library.index('#if defined(DUSK_PICA_GAME_DRAW)\n// The image ')
    setter=library.index('u32 mDoLib_setResTimgObj(',first)
    functions=library[first:library.index('\n}\n',setter)+3]
    functions+=function(path,'void dMpath_n::dTexObjAggregate_c::create() {')
    functions+=function(path,'void dMpath_n::dTexObjAggregate_c::remove() {')
    with tempfile.TemporaryDirectory() as tmp:
        cpp=Path(tmp)/'texobj.cpp'
        cpp.write_text(STUB.replace('AGGREGATE',function(header,'struct dMpath_n {','\n};\n')).replace('FUNCTIONS',functions))
        include=[f'-I{source/x}' for x in ('include','libs/JSystem/include','extern/aurora/include','extern/aurora/include/dolphin','sdk/include','src')]
        subprocess.run(['clang++','-std=gnu++20','-w','-DTARGET_PC=1','-DDUSK_TARGET_3DS=1','-DDUSK_PICA_GAME_DRAW=1','-DVERSION=0','-DAVOID_UB=1',
                        *include,'-include',source/'extern/aurora/include/dolphin/types.h','-include',source/'include/global.h',
                        '-fsanitize=address,undefined','-fno-sanitize-recover=undefined',cpp,'-o',Path(tmp)/'texobj'],check=True)
        subprocess.run([Path(tmp)/'texobj'],check=True)
    print('PASS texture object images')

if __name__=='__main__':main()
