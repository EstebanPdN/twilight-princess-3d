#!/usr/bin/env python3
"""Every model of one data shows the texture its own pattern (BTP) chose.

A pattern writes its number into the material all models of the data share. GX
drew the number each model's own lists had taken by then; a native draw has no
lists, it reads what the model's material packet kept (J3DPacket.h
mNativePattern). The same random game runs through the game's own text twice:
as the original build, whose stand-in lists say what each draw showed, and as
the native build, whose producer gives the number. Every draw must agree:
several models of one data with patterns of their own, taken off again, entered
in each of the game's ways, with and without lists of their own, with hidden
shapes, and the loose models of the particles in between.
"""
from pathlib import Path
import subprocess,tempfile
ROOT=Path(__file__).resolve().parents[2]
J3D='Source/libs/JSystem/'

STUB='''
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <type_traits>
#include <vector>
using u8=std::uint8_t;using u16=std::uint16_t;using u32=std::uint32_t;using f32=float;using BOOL=int;
using Mtx=f32[3][4];using MtxP=f32(*)[4];
#define FALSE 0
#define ARRAY_SIZE(a) (sizeof(a)/sizeof((a)[0]))
#define J3D_ASSERT_NULLPTR(line,condition) assert(condition)
#define J3D_ENTRY_PROFILE(var,name)
#define J3D_TICK_PROFILE(var,name)
constexpr u32 J3DShpFlag_Visible=1,J3DMdlFlag_SkinPosCpu=4,J3DMdlFlag_SkinNrmCpu=8;
enum {GX_TEXMAP0};
namespace dusk::interp{inline bool is_presentation_active(){return false;}inline bool lookup_replacement(MtxP,Mtx){return false;}}
namespace dusk::game_clock{inline bool is_sim_frame(){return true;}}
@DIFF_FLAG@
// A display list: the texture number + 1 it loads in GX map 0; 0: none yet.
struct J3DDisplayListObj {unsigned number{};};
J3DDisplayListObj* writing{};unsigned gxMap0{}; // Between beginDiff and endDiff; what GX has bound.
struct GXColor {u8 r,g,b,a;};struct GXColorS10 {short r,g,b,a;};struct J3DTextureSRTInfo {};
struct Track {bool on{};u16 number{};bool getAnmFlag()const{return on;}
    template<class T> void calc(T* out)const{if constexpr(std::is_same_v<T,u16>)*out=number;}};
struct J3DTexMtx {struct Info {J3DTextureSRTInfo mSRT;} info;Info& getTexMtxInfo(){return info;}};
struct J3DColorBlock {GXColor* getMatColor(u32){return nullptr;}};struct J3DTexGenBlock {J3DTexMtx* getTexMtx(u32){return nullptr;}};
struct J3DTevBlock {u16 mTexNo[8]{};GXColorS10* getTevColor(u32){return nullptr;}GXColor* getTevKColor(u32){return nullptr;}
    u16 getTexNo(u32 map){return mTexNo[map];}void setTexNo(u32 map,u16 number){mTexNo[map]=number;}};
struct J3DMaterial;struct J3DModel;
struct J3DMaterialAnm {Track mMatColorAnm[2],mTexNoAnm[8],mTevColorAnm[4],mTevKColorAnm[4],mTexMtxAnm[8];void calc(J3DMaterial*)const;};
struct J3DTexture {void loadGX(u16 number,int){gxMap0=number+1u;}};
struct J3DDrawBuffer {void setZMtx(MtxP){}static inline unsigned entryNum=0;};
struct J3DShapePacket {J3DDisplayListObj* list{};enum{originalRoomDetail};int mRoomDetail{};unsigned mRoomOpacity{255};};
struct J3DMatPacket {
    u16 mNativePattern{};bool locked{};J3DShapePacket* mpInitShapePacket{};J3DDisplayListObj* list{};bool entered{};
    bool isLocked()const{return locked;}void lock(){locked=true;}void unlock(){locked=false;}
    bool isEnabled_Diff()const{return mpInitShapePacket->list!=nullptr;}
    void beginDiff(){writing=mpInitShapePacket->list;}void endDiff(){writing=nullptr;}
    J3DDisplayListObj* getDisplayListObj(){return list;}
    void setMaterialID(u32){}void setMaterialAnmID(J3DMaterialAnm*){}void setShapePacket(J3DShapePacket*){}
    u8 entry(J3DDrawBuffer*){entered=true;return 1;}
};
struct J3DSys {
    J3DMatPacket* packet{};J3DModel* model{};J3DDrawBuffer buffers[2];Mtx view{};
    J3DMatPacket* getMatPacket(){return packet;}void setMatPacket(J3DMatPacket* p){packet=p;}
    J3DModel* getModel(){return model;}void setModel(J3DModel* m){model=m;}
    J3DDrawBuffer* getDrawBuffer(int n){return buffers+n;}MtxP getViewMtx(){return view;}
    void onFlag(u32){}void offFlag(u32){}void setTexture(J3DTexture*){}
} j3dSys;
struct J3DShape {bool hidden{};u16 index{},rest{};bool checkFlag(u32)const{return hidden;}u16 getIndex()const{return index;}
    void loadPreDrawSetting(){}void simpleDrawCache();};
struct J3DJoint {
    J3DMaterial* mMesh{};int mJntNo{};int getJntNo()const{return mJntNo;}J3DMaterial* getMesh(){return mMesh;}void entryIn();
};
struct J3DMaterial {
    J3DColorBlock color;J3DTexGenBlock texGen;J3DTevBlock tev;J3DShape shape;J3DDisplayListObj shared;std::unique_ptr<J3DMaterialAnm> anm;
    J3DColorBlock* mColorBlock=&color;J3DTexGenBlock* mTexGenBlock=&texGen;J3DTevBlock* mTevBlock=&tev;
    J3DMaterial* next{};J3DJoint* joint{};u32 mMaterialID{};bool mNativePatterned{};bool hasShared{};u16 index{};
    u16 getTexNo(u32 map){return mTevBlock->getTexNo(map);}
    J3DTevBlock* getTevBlock(){return mTevBlock;}J3DShape* getShape(){return &shape;}J3DMaterial* getNext(){return next;}
    J3DJoint* getJoint(){return joint;}J3DMaterialAnm* getMaterialAnm(){return anm.get();}u16 getIndex(){return index;}
    J3DDisplayListObj* getSharedDisplayListObj(){return hasShared?&shared:nullptr;}
    BOOL isDrawModeOpaTexEdge(){return 1;}void calc(MtxP){}void setCurrentMtx(){}
    void makeDisplayList_private(J3DDisplayListObj* out){out->number=getTexNo(0)+1u;}
    void loadSharedDL(){gxMap0=shared.number;}
    void makeDisplayList();void diff(u32);
@TAKE@
};
struct J3DModelData {
    std::vector<std::unique_ptr<J3DMaterial>> materials;J3DJoint joint;J3DTexture texture;
    u16 getMaterialNum()const{return u16(materials.size());}J3DMaterial* getMaterialNodePointer(u16 n){return materials[n].get();}
    J3DJoint* getJointNodePointer(u16){return &joint;}J3DTexture* getTexture(){return &texture;}
    bool isLocked()const{return false;}void syncJ3DSysFlags(){}bool keepsNativeValues()const{return true;}
};
[[maybe_unused]] struct {void keep(J3DModel*,J3DMatPacket*){}} j3dNativeValues; // Colours, lights and fog: tests/native_values_cases.hpp.
struct J3DModel {
    J3DModelData* mModelData{};u32 mDiffFlag{},mNativeJointState{};std::vector<J3DMatPacket> packets;J3DMatPacket* mMatPacket{};
    std::vector<J3DShapePacket> shapes;std::vector<J3DDisplayListObj> own,differed;Mtx matrix{};
    J3DModelData* getModelData(){return mModelData;}bool checkFlag(u32)const{return false;}MtxP getAnmMtx(int){return matrix;}
    J3DMatPacket* getMatPacket(u16 n)const{return mMatPacket+n;}J3DShapePacket* getShapePacket(u16 n){return shapes.data()+n;}
    void calc(){}void viewCalc(){}void entry(){j3dSys.setModel(this);mModelData->joint.entryIn();}
    void diff();void makeDL();void lock();void unlock();void calcMaterial();
};
inline void dNativeJoints_BeforeDraw(J3DModel*){}
void modelMtxErrorCheck(J3DModel*){}
bool mDoExt_entry(J3DModel* model){model->entry();return true;}
// J3DTevBlock::diff and diffTexNo, the part of the lists a pattern reaches.
[[maybe_unused]] void writeDiffList(J3DMaterial* material,u32 flags){if(getDiffFlag_TexNoNum(flags))writing->number=material->getTexNo(0)+1u;}
// d_particle.cpp and J3DModel.h: a particle's model, drawn outside a J3DModel.
struct dKy_tevstr_c {};struct dKy_nativeLight {};struct Fog {};
struct J3DNativeLooseShape {J3DModelData* data{};J3DMaterial* material{};u32 pattern{};Mtx viewModel{};f32 ambient[3]{};const dKy_nativeLight* lights{};int lightCount{};Fog fog;} loose;
J3DNativeLooseShape& J3DNativeLoose(){return loose;}
void J3DNativeLooseDraw(unsigned);void J3DNativeLooseFinish(){}
void dKy_setLight_again(){}GXColor dKy_Global_amb_color(dKy_tevstr_c*){return {};}int dKy_nativeGlobalLights(dKy_nativeLight*,int,u32){return 0;}
void dKy_nativeTevstrFog(dKy_tevstr_c*,Fog&){}void MTXConcat(MtxP,MtxP,MtxP){}
void dKy_Global_amb_set(dKy_tevstr_c*){}void dKy_GxFog_tevstr_set(dKy_tevstr_c*){}void GXLoadPosMtxImm(MtxP,int){}void GXLoadNrmMtxImm(MtxP,int){}
struct dPa_modelEcallBack {struct model_c {J3DModelData* mModelData{};dKy_tevstr_c field_0x8;void draw(f32 (*)[4]);};};
@GAME@
// What the producer hands the renderer for a slot whose bank has choices.
struct Binding {unsigned material;std::uint8_t pattern;};
unsigned produced(const J3DModel* entered,const J3DNativeLooseShape* loose,const Binding& binding){
    struct {struct {std::uint8_t pattern{};} material;} next;
    @PRODUCER@
    return next.material.pattern?next.material.pattern:binding.pattern;
}
Binding bound(const J3DMaterial& m){return {m.index+1u,std::uint8_t(m.shape.rest+1)};}
#if defined(DUSK_PICA_GAME_DRAW)
constexpr bool native=true;
#else
constexpr bool native=false;
#endif
unsigned draws{},changed{},apart{};
void show(char kind,unsigned number,const J3DShape& shape){std::printf("%c%u ",kind,number);++draws;changed+=number!=shape.rest+1u;}
void J3DShape::simpleDrawCache(){show('p',gxMap0,*this);}
void J3DNativeLooseDraw(unsigned){show('p',produced(nullptr,&loose,bound(*loose.material)),loose.material->shape);}
unsigned shown(const J3DModel& model,J3DMaterial& m){
    if(native)return produced(&model,nullptr,bound(m));
    const auto& packet=model.mMatPacket[m.index];const auto* own=packet.mpInitShapePacket->list;
    return own&&own->number?own->number:packet.list->number;
}
unsigned seed=0x42545031;unsigned pick(unsigned n){seed=1664525u*seed+1013904223u;return (seed>>16)%n;}
struct Set {J3DModelData data;std::vector<std::unique_ptr<J3DModel>> models;};
// dRes_info_c and mDoExt_J3DModel__create: a shared list a material and, in
// each model, a differed list where its flags ask for one; or lists of its own.
void create(Set& s){
    const bool shared=pick(4)!=0;const unsigned count=1+pick(3);
    for(unsigned n=0;n<count;++n){
        auto m=std::make_unique<J3DMaterial>();m->index=m->shape.index=u16(n);m->shape.rest=m->tev.mTexNo[0]=u16(pick(8));m->joint=&s.data.joint;m->hasShared=shared;
        if(pick(8))m->anm=std::make_unique<J3DMaterialAnm>();
        m->makeDisplayList_private(&m->shared);m->next=n?s.data.materials.back().get():nullptr;s.data.materials.push_back(std::move(m));
    }
    s.data.joint.mMesh=s.data.materials.back().get();
    for(unsigned k=1+pick(3);k;--k){
        auto m=std::make_unique<J3DModel>();m->mModelData=&s.data;m->packets.resize(count);m->mMatPacket=m->packets.data();m->shapes.resize(count);m->own.resize(count);m->differed.resize(count);
        m->mDiffFlag=!shared?0:pick(3)?0x11020084:pick(2)?0x11000084:0;
        for(unsigned n=0;n<count;++n){
            m->packets[n].mpInitShapePacket=&m->shapes[n];m->packets[n].list=shared?&s.data.materials[n]->shared:&m->own[n];
            if(m->mDiffFlag)m->shapes[n].list=&m->differed[n];
        }
        m->lock();s.models.push_back(std::move(m));
    }
}
int main(){
    for(unsigned game=0;game<3000;++game){
        std::vector<std::unique_ptr<Set>> sets;for(unsigned n=0;n<2;++n){sets.push_back(std::make_unique<Set>());create(*sets.back());}
        for(unsigned picture=0;picture<10;++picture){
            for(auto& set:sets){
                auto& data=set->data;
                const auto play=[&]{for(auto& m:data.materials)if(m->anm&&pick(4))m->anm->mTexNoAnm[0]={true,u16(pick(8))};};
                const auto stop=[&]{for(auto& m:data.materials)if(m->anm)m->anm->mTexNoAnm[0]={};};
                for(auto& model:set->models)for(auto& packet:model->packets)packet.entered=false;
                for(unsigned n=0,first=pick(3);n<set->models.size();++n){
                    auto& model=*set->models[(n+first)%set->models.size()];
                    if(!pick(6))continue;                                   // Culled in this picture.
                    for(auto& m:data.materials)m->shape.hidden=!pick(10);
                    if(pick(3))play();
                    const bool lists=std::all_of(model.packets.begin(),model.packets.end(),[](const auto& p){return p.list->number;});
                    switch(pick(5)){
                    case 0:case 1:mDoExt_modelUpdateDL(&model);break;
                    case 2:enterModelDisplayList(&model);break;
                    case 3:if(lists)mDoExt_modelUpdate(&model);break;       // Its own lists stay as they are.
                    case 4:model.calcMaterial();model.diff();mDoExt_modelUpdateDL(&model);break; // daAlink_c::modelDraw, then the mirror.
                    }
                    if(pick(2))stop();
                    if(!pick(5)){                                           // A particle of the same data, then a plain loose model.
                        play();dPa_modelEcallBack::model_c particle{&data,{}};Mtx at{};particle.draw(at);stop();
                        auto& m=*data.materials[0];
                        if(native){loose.material=&m;J3DNativeLooseDraw(0);}else{m.loadSharedDL();m.shape.simpleDrawCache();}
                    }
                }
            }
            for(auto& set:sets)for(auto& m:set->data.materials){            // The painter, after every entry.
                unsigned first=0;
                for(auto& model:set->models)if(model->mMatPacket[m->index].entered){
                    const unsigned number=shown(*model,*m);show('m',number,m->shape);apart+=first&&first!=number;first=number;
                }
            }
            std::printf("\\n");
        }
    }
    std::fprintf(stderr,"%u %u %u\\n",draws,changed,apart);
}
'''

def body(source,signature):
    at=source.index(signature);start=source.index('{',at);depth=1;end=start+1
    while depth:depth+=(source[end]=='{')-(source[end]=='}');end+=1
    return source[at:end]+'\n'

def program():
    read=lambda path:(ROOT/path).read_text()
    material,model,ext=read(J3D+'src/J3DGraphBase/J3DMaterial.cpp'),read(J3D+'src/J3DGraphAnimator/J3DModel.cpp'),read('Source/src/m_Do/m_Do_ext.cpp')
    game=[body(read(J3D+'src/J3DGraphAnimator/J3DMaterialAnm.cpp'),'void J3DMaterialAnm::calc(J3DMaterial* pMaterial) const'),
          body(material,'void J3DMaterial::makeDisplayList()'),body(material,'void J3DMaterial::diff(u32 diffFlags)'),
          *(body(model,f'void J3DModel::{name}()') for name in ('lock','unlock','makeDL','calcMaterial','diff')),
          body(read(J3D+'src/J3DGraphAnimator/J3DJoint.cpp'),'void J3DJoint::entryIn()'),
          *(body(ext,signature) for signature in ('static bool mDoExt_modelDiff(','void mDoExt_modelUpdate(','void mDoExt_modelUpdateDL(','static bool enterModelDisplayList(')),
          body(read('Source/src/d/d_particle.cpp'),'void dPa_modelEcallBack::model_c::draw(')]
    text=STUB
    for name,value in (('DIFF_FLAG',body(read(J3D+'include/JSystem/J3DGraphBase/J3DPacket.h'),'inline u32 getDiffFlag_TexNoNum(')),
                       ('TAKE',body(read(J3D+'include/JSystem/J3DGraphBase/J3DMaterial.h'),'void takeNativePattern(')),
                       ('GAME',''.join(game)),('PRODUCER',body(model,'if (binding.pattern) {'))):
        assert text.count(f'@{name}@')==1;text=text.replace(f'@{name}@',value)
    return text

def main():
    results=[]
    with tempfile.TemporaryDirectory() as tmp:
        source=Path(tmp)/'models.cpp';source.write_text(program())
        for label,defines in (('original',['-DTARGET_PC=0']),('native',['-DTARGET_PC=1','-DDUSK_TARGET_3DS=1','-DDUSK_PICA_GAME_DRAW=1'])):
            built=Path(tmp)/label
            subprocess.run(['clang++','-std=c++20','-O1','-Wall','-Wextra','-Werror','-Wno-unused-function',*defines,'-fsanitize=address,undefined',source,'-o',built],check=True)
            results.append(subprocess.run([built],check=True,text=True,capture_output=True))
    original,native=(r.stdout.splitlines() for r in results)
    for n,(a,b) in enumerate(zip(original,native,strict=True)):
        assert a==b,f'picture {n%10} of game {n//10}: the original drew {a}, the native build {b}'
    draws,changed,apart=map(int,results[1].stderr.split())
    assert results[0].stderr==results[1].stderr and changed>draws//10 and apart>1000,(draws,changed,apart)
    print(f'PASS pattern of each model: {draws} draws as the original lists, {changed} not at rest, {apart} beside a model of the same data with another texture')

if __name__=='__main__':main()
