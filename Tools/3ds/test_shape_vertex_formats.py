#!/usr/bin/env python3
"""J3DShape records the vertex formats the CPU deformers read, also when the
native renderer builds no GX command lists (DUSK_PICA_GAME_DRAW).

Without them J3DDeformer::deform took every normal for floats: a cutscene face
with 16-bit normals (Demo21_00, Demo15_00) got 12 bytes written per 6-byte
normal, 42,600 and 33,768 bytes past its buffer, and the game stopped later.

The two functions are the game's own text, compiled against small stand-ins.
"""
from pathlib import Path
import re,subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
SHAPE=ROOT/'Source/libs/JSystem/src/J3DGraphBase/J3DShape.cpp'

STUB='''
#include <cassert>
#include <cstdint>
#include <cstring>
#include <vector>
using u8=std::uint8_t;using u32=std::uint32_t;
enum GXAttr{GX_VA_POS=9,GX_VA_NRM=10,GX_VA_CLR0=11,GX_VA_TEX0=13,GX_VA_NULL=255};
enum GXCompType{GX_U8,GX_S8,GX_U16,GX_S16,GX_F32};
struct GXVtxAttrFmtList{GXAttr attr;int cnt;GXCompType type;u8 frac;};
struct J3DVertexData{
    GXVtxAttrFmtList* list{};u8 posFrac=99,nrmFrac=99;GXCompType posType=GX_F32,nrmType=GX_F32; // The constructor's formats.
    GXVtxAttrFmtList* getVtxAttrFmtList()const{return list;}
    void setVtxPosFrac(u8 v){posFrac=v;}void setVtxPosType(GXCompType v){posType=v;}
    void setVtxNrmFrac(u8 v){nrmFrac=v;}void setVtxNrmType(GXCompType v){nrmType=v;}
};
struct J3DShape{J3DVertexData* mVertexData;void makeVtxArrayCmd();void makeVcdVatCmd();};
FUNCTIONS
int main(){
    struct Case{std::vector<GXVtxAttrFmtList> list;GXCompType pos,nrm;u8 posFrac,nrmFrac;};
    const GXVtxAttrFmtList end{GX_VA_NULL,0,GX_U8,0};
    for(auto c:{Case{{{GX_VA_POS,1,GX_F32,0},{GX_VA_NRM,0,GX_S16,14},{GX_VA_TEX0,1,GX_S16,8},end},GX_F32,GX_S16,0,14},
                Case{{{GX_VA_POS,1,GX_F32,0},{GX_VA_NRM,0,GX_F32,0},end},GX_F32,GX_F32,0,0},
                Case{{{GX_VA_NRM,0,GX_S8,6},{GX_VA_CLR0,1,GX_U8,0},{GX_VA_POS,1,GX_S16,3},end},GX_S16,GX_S8,3,6},
                Case{{{GX_VA_POS,1,GX_S16,5},end},GX_S16,GX_F32,5,99}}){
        J3DVertexData data;data.list=c.list.data();J3DShape shape{&data};
        shape.makeVcdVatCmd();
        assert(data.posType==c.pos&&data.nrmType==c.nrm&&data.posFrac==c.posFrac&&data.nrmFrac==c.nrmFrac);
    }
}
'''

def body(source,name):
    start=source.index(f'void J3DShape::{name}() {{\n')
    return source[start:source.index('\n}\n',start)+3]

def main():
    source=SHAPE.read_text()
    functions=body(source,'makeVtxArrayCmd')+body(source,'makeVcdVatCmd')
    # Every shape passes here once its model is bound to its vertex data.
    table=(ROOT/'Source/libs/JSystem/src/J3DGraphAnimator/J3DShapeTable.cpp').read_text()
    assert re.search(r'setVertexDataPointer\(pVtxData\);\s*shapeNode->makeVcdVatCmd\(\);',table)
    with tempfile.TemporaryDirectory() as tmp:
        cpp=Path(tmp)/'shape.cpp';cpp.write_text(STUB.replace('FUNCTIONS',functions))
        subprocess.run(['clang++','-std=c++20','-Wall','-Wextra','-Werror','-DDUSK_PICA_GAME_DRAW=1','-DTARGET_PC=1','-DDUSK_TARGET_3DS=1',
                        '-fsanitize=address,undefined',cpp,'-o',Path(tmp)/'shape'],check=True)
        subprocess.run([Path(tmp)/'shape'],check=True)
    print('PASS shape vertex formats: S16, F32, S8 and position-only lists')

if __name__=='__main__':main()
