"""Host fixture for the actual source packet entry bodies; never a game run."""
import re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]
def generate():
    source=(ROOT/'Source/libs/JSystem/src/J3DGraphBase/J3DPacket.cpp').read_text()
    def body(signature,text=source,after=''):
        at=text.index(signature,text.index(after));start=text.index('{',at);depth=1;end=start+1
        while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
        return text[at:end]+'\n'
    values=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphBase/J3DNativeValues.h').read_text()
    at=values.index('    static void share(');share=values[at:values.index('    }\n',at)+6]
    data=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphAnimator/J3DModelData.h').read_text()
    dissolve=''.join(line for line in data.splitlines(True) if 'etNativeDissolve(' in line);assert dissolve.count('\n')==2
    resource=(ROOT/'Source/src/d/d_resorce.cpp').read_text()
    def switch(signature):
        at=resource.index(signature);return resource[at:resource.index('\n}\n',at)+3]
    # What actors write into the blend and Z mode of a material, and who reads it.
    packet=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphBase/J3DPacket.h').read_text()
    written=''.join(line for line in packet.splitlines(True) if 'etNativePixels(' in line);assert written.count('\n')==2
    blendFlag=re.search(r'J3DDiffFlag_Blend\s*=\s*(\w+)',packet)[1]
    modelHeader=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphAnimator/J3DModel.h').read_text()
    listFlags=''.join('constexpr unsigned '+re.search(r'(J3DMdlFlag_'+name+r'\s*=\s*\w+)',modelHeader)[1]+';\n' for name in ['UseSharedDL','DifferedDLBuffer'])
    model=(ROOT/'Source/libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp').read_text()
    helpers=(ROOT/'Source/src/m_Do/m_Do_ext.cpp').read_text()
    room=(ROOT/'Source/src/d/d_kankyo.cpp').read_text()
    def actor(name,start,loop='for (u16 i = 0; i < modelData->getMaterialNum(); i++) {'):
        return body(loop,(ROOT/'Source/src/d/actor'/name).read_text(),start)
    toad=(ROOT/'Source/src/d/actor/d_a_e_dt.cpp').read_text();last='material1->getTevKColor(3)->a = mSpitFade[0] * 255.0f;\n'
    at=toad.index('if (mSpitFade[0] == 1.0f) {');spit=toad[at:toad.index(last,at)+len(last)]
    readers=['J3DNativePass& loosePass() {','void J3DNativeShapePacketDraw(','void J3DNativeLooseFinish() {','void J3DModel::setNativePixels(','static bool nativeShapeSolid(','bool J3DNativeDepthWithColour(']
    actors='''
inline J3DNativePass* g_loosePass{};
'''+''.join('inline '+body(s,model).removeprefix('static ') for s in readers)+'''
struct mDoExt_invJntPacket {J3DModel* field_0x10{};u16 field_0x14{};u8 field_0x16{1};void draw();};
inline '''+body('void mDoExt_invJntPacket::draw() {',helpers)+'''
// The draw methods' own loops over the materials.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-variable"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
struct daE_VA_c {
    int mAlphaType{},mEyeAlpha{},mGlowLightR{},mGlowLightG{},mGlowLightB{},mGlowLightA{},field_0x1318{},field_0x1380{};
    void draw(J3DModel* model){J3DModelData* modelData=model->getModelData();'''+actor('d_a_e_vt.cpp','int daE_VA_c::draw() {')+'''}
};
struct daE_DK_c {
    int field_0x691{},field_0x692{};
    void draw(J3DModel* model){J3DModelData* modelData=model->getModelData();'''+actor('d_a_e_dk.cpp','int daE_DK_c::draw() {')+'''}
};
struct daE_YMB_c {
    float field_0x6d8{};int field_0x6dc{},field_0x6e0{};
    void draw(J3DModel* model){J3DModelData* modelData=model->getModelData();'''+actor('d_a_e_ymb.cpp','int daE_YMB_c::draw() {')+'''}
};
struct daB_YO_c {
    float mRoomAlpha[2]{};
    void draw(J3DModel* model,int i){J3DModelData* model_data=model->getModelData();'''+actor('d_a_b_yo.cpp','int daB_YO_c::draw() {','for (u16 j = 0; j < model_data->getMaterialNum(); j++) {')+'''}
};
'''+body('static void mDad00_changeXluMaterial(',(ROOT/'Source/src/d/actor/d_a_demo00.cpp').read_text())+'''
struct daDemo00_c {
    int field_0x6a5{};struct {J3DModel* field_0x5d4{};} mModel;
    void draw(){J3DModelData* modelData=mModel.field_0x5d4->getModelData();'''+actor('d_a_demo00.cpp','if (field_0x6a5 != 0) {')+'''}
};
struct daE_DT_c {
    float mSpitFade[1]{};J3DModel* mpSpitModel{};
    void draw(){J3DMaterial* material1=mpSpitModel->getModelData()->getMaterialNodePointer(1);'''+spit+'''}
};
// dKy_bg_MAxx_proc, for the bottom of a water ("MA01").
struct waterBottom {
    bool under{};bool dKy_camera_water_in_status_check()const{return under;}
    '''+''.join('inline static '+re.search(r'static (J3D\w+Info '+name+r' = \{.*?\};)',room,re.S)[1]+'\n' for name in ['l_zmodeUpEnable','l_zmodeUpDisable','l_alphaCompInfoOPA','l_alphaCompInfo'])+'''
    void draw(J3DModel* model_p,J3DMaterial* mat_p){const char mat_name[]="dd_MA01_Mizusoko_v_x";struct {int a;} sp5C;
        '''+body("if (mat_name[6] == '1') {\n                        J3DPEBlock* peblock_p",room)+'''(void)sp5C;(void)model_p;}
};
#pragma clang diagnostic pop
'''
    head='''#pragma once
#include "native/game_draw_api.hpp"
#include "native/face_patterns.hpp"
#include "native/solid_shapes.hpp"
#include <span>
#include <stdexcept>
#include <vector>
#define DUSK_PICA_GAME_DRAW 1
// model_profile.hpp: the paint timers exist only in console diagnostic builds.
#define DUSK_PAINT_SPAN(var, part)
#define DUSK_PAINT_LAPS(var)
#define DUSK_PAINT_LAP(var, part) ((void)0)
namespace nativePacketFixture {inline void* surface{};inline bool copySafe=true;inline unsigned invalidations{};}
namespace dusk::native {
inline bool alphaIntervalCopySafe(){return nativePacketFixture::copySafe;}
inline void* activeFramebuffer(){return nativePacketFixture::surface;}
inline void invalidatePicaCommandState(){++nativePacketFixture::invalidations;}
}
namespace nativePacketFixture {
[[noreturn]] inline void OSPanic(const char*,int,const char* reason,...){throw std::runtime_error(reason);}
inline unsigned g_j3dNativeRefusalLine{}; // J3DModel.cpp's producer refusal line.
inline unsigned g_j3dNativeRefusalValue{};inline unsigned long long g_j3dNativeRefusalSource{};
// The model data whose source hash a refusal report names (J3DModel.cpp).
struct J3DMaterial;
struct J3DModelData {
    dusk::pica::SourceIdentity source;const dusk::pica::SourceIdentity& getNativeSource()const{return source;}
    const void* mNativeDissolve{};
'''+dissolve+'''
    std::span<J3DMaterial> materials;
    unsigned getMaterialNum()const{return unsigned(materials.size());}J3DMaterial* getMaterialNodePointer(unsigned n)const;
    struct J3DJoint* joints{};J3DJoint* getJointNodePointer(unsigned n)const;void* getTexture()const{return nullptr;}
};
inline const J3DModelData* g_j3dNativeRefusalModel{};
// gx_command_draw.cpp's boundary (it syncs the GX worker, then hands over the
// framebuffer; the end call resets the PICA state caches).
inline bool duskNativeGameDrawBegin(void** target){
    if(!copySafe)return false;
    *target=surface;return true;
}
inline void duskNativeGameDrawEnd(){++invalidations;}
// The queued variant (gxJobNativeDraw): off unless a case turns it on.
inline bool queueOn{};inline unsigned queuedEnds{};
inline bool duskNativeQueuedPassBegin(void** target){
    if(!queueOn)return false;
    *target=surface;return true;
}
inline void duskNativeQueuedPassEnd(){++queuedEnds;}
constexpr unsigned J3DShpFlag_Hidden=1;
inline void OSReport(const char*,...){}
using Mtx=float[3][4];
// J3DModel.h's loose material shape (dMdl_c, dBgp_c); not exercised here.
struct J3DNativeLooseShape {J3DModelData* data{};};
inline bool J3DNativeDrawLoose(J3DNativeLooseShape&,unsigned){return false;}
inline dusk::pica::game::Queued J3DNativeQueueLoose(J3DNativeLooseShape&,unsigned){return dusk::pica::game::Queued::failed;}
namespace dNativeLod {inline unsigned drawPhase=1;}
// The parts of a material that d_resorce.cpp's warp stage takes.
struct J3DTevOrder {unsigned char map=255;unsigned char getTexMap()const{return map;}};
struct J3DTevBlock {
    J3DTevOrder orders[4]{};unsigned char stages{};
    unsigned char getTevStageNum()const{return stages;}void setTevStageNum(unsigned char n){stages=n;}
    J3DTevOrder* getTevOrder(unsigned n){return orders+n;}
};
struct J3DTexMtx {Mtx m{};Mtx& getMtx(){return m;}};
struct J3DTexGenBlock {
    J3DTexMtx* matrices[8]{};unsigned count{};
    unsigned getTexGenNum()const{return count;}void setTexGenNum(unsigned n){count=n;}
};
// The parts that actors write as their model fades (GX numbers).
using u8=std::uint8_t;using u16=std::uint16_t;using u32=std::uint32_t;
enum {GX_FALSE,GX_TRUE};enum {GX_BM_NONE,GX_BM_BLEND};enum {GX_BL_ZERO,GX_BL_ONE,GX_BL_SRCALPHA=4,GX_BL_INVSRCALPHA};
constexpr unsigned J3DDiffFlag_Blend='''+blendFlag+''';
'''+listFlags+'''
struct J3DBlendInfo {u8 mType,mSrcFactor,mDstFactor,mOp;};
struct J3DZModeInfo {u8 field_0x0,field_0x1,field_0x2,pad;};
struct J3DAlphaCompInfo {u8 mComp0,mRef0,mOp,mComp1,mRef1,field_0x5,field_0x6,field_0x7;};
struct J3DBlend {
    J3DBlendInfo info{};void setBlendInfo(const J3DBlendInfo& i){info=i;}int getBlendMode()const{return info.mType;}int getDstFactor()const{return info.mDstFactor;}
    void setType(u8 n){info.mType=n;}void setSrcFactor(u8 n){info.mSrcFactor=n;}void setDstFactor(u8 n){info.mDstFactor=n;}
};
struct J3DZMode {
    J3DZModeInfo info{};void setZModeInfo(const J3DZModeInfo& i){info=i;}u8 getUpdateEnable()const{return info.field_0x2;}
    void setCompareEnable(u8 n){info.field_0x0=n;}void setFunc(u8 n){info.field_0x1=n;}void setUpdateEnable(u8 n){info.field_0x2=n;}
};
struct J3DAlphaComp {void setAlphaCompInfo(const J3DAlphaCompInfo&){}}; // Reaches no display list again.
struct J3DPEBlock {J3DBlend blend;J3DZMode z;J3DAlphaComp alpha;J3DBlend* getBlend(){return &blend;}J3DZMode* getZMode(){return &z;}J3DAlphaComp* getAlphaComp(){return &alpha;}};
struct J3DColor {int r,g,b,a;};
struct J3DShape;
struct J3DMaterial {
    unsigned index{},slot{};unsigned getIndex()const{return index;}unsigned getTexNo(unsigned)const{return slot;}
    J3DTevBlock tev{};J3DTevBlock* getTevBlock(){return &tev;}J3DTexGenBlock coordinates{};J3DTexGenBlock* getTexGenBlock(){return &coordinates;}
    J3DPEBlock pe{};J3DPEBlock* getPEBlock(){return &pe;}J3DBlend* getBlend(){return &pe.blend;}J3DZMode* getZMode(){return &pe.z;}
    J3DColor tevColor[3]{},tevKColor[4]{};J3DColor* getTevColor(unsigned n){return tevColor+n;}J3DColor* getTevKColor(unsigned n){return tevKColor+n;}
    J3DShape* shape{};J3DShape* getShape()const{return shape;}J3DMaterial* next{};J3DMaterial* getNext()const{return next;}
    void setMaterialMode(unsigned){}void setZCompLoc(unsigned){}void change(){}
};
inline J3DMaterial* J3DModelData::getMaterialNodePointer(unsigned n)const{return &materials[n];}
struct J3DJoint {J3DMaterial* mesh{};J3DMaterial* getMesh()const{return mesh;}};
inline J3DJoint* J3DModelData::getJointNodePointer(unsigned n)const{return joints+n;}
struct J3DShape {unsigned index;J3DMaterial* material{};J3DMaterial* getMaterial()const{return material;}unsigned getIndex()const{return index;}bool checkFlag(unsigned)const{return false;}};
struct J3DModel {
    const void* identity{};
    inline static unsigned sNativePaintSerial=1;
    unsigned mNativeShadowSlot{};
    J3DModelData* data{};unsigned mNativeFadePhase{},mNativeFade{255};
    const void* mDeformData{};dusk::pica::DeformedArrays arrays{};
    dusk::pica::DeformedArrays nativeDeformedArrays()const{return arrays;}
    J3DModelData* getModelData()const{return data;}
    bool drawNativeShape(unsigned shape){return dusk::pica::game::drawShape(identity,shape);}
    dusk::pica::game::Queued queueNativeShape(unsigned shape,std::span<const void* const> others={}){
        std::vector<const void*> identities;
        for(const void* model:others)identities.push_back(static_cast<const J3DModel*>(model)->identity);
        return dusk::pica::game::queueShape(identity,shape,identities);
    }
    struct J3DShapePacket* packets{};
    J3DShapePacket* getShapePacket(unsigned shape);
    struct J3DMatPacket* materials{};
    J3DMatPacket* getMatPacket(unsigned material)const;
    unsigned mFlags{},mDiffFlag{};bool checkFlag(unsigned flag)const{return mFlags&flag;}void setNativePixels(J3DMaterial* material);
};
// J3DShape.cpp's register of the picture's instance batches: one here.
struct J3DNativeInstances {enum {maxModels=64};J3DModel* const* models;unsigned short count;};
struct J3DNativeInstanceStats {unsigned draws,instances,alone;const char* why;unsigned block[3];};
inline J3DNativeInstanceStats instanceStats{};
inline J3DNativeInstanceStats& J3DNativeInstancesStats(){return instanceStats;}
inline const J3DModel* instanceCarrier{};inline const J3DNativeInstances* instanceBatch{};
inline const J3DNativeInstances* J3DNativeInstancesOf(const J3DModel* model){return model==instanceCarrier?instanceBatch:nullptr;}
struct J3DShapePacket {
    J3DModel* model{};J3DShape* shape{};J3DShapePacket* next{};bool hidden{};Mtx* base{};
    enum {originalRoomDetail,distantBackdrop};unsigned mRoomDetail{},mRoomOpacity{255};
    Mtx* getBaseMtxPtr()const{return base;}
    bool checkFlag(unsigned)const{return hidden;}
    J3DModel* getModel()const{return model;}J3DShape* getShape()const{return shape;}
    J3DShapePacket* getNextPacket()const{return next;}
    Mtx** posedOn{}; // Where the parameter fixture's model reads this packet's base.
    void setBaseMtxPtr(Mtx* m){base=m;if(posedOn)*posedOn=m;}
    void draw();void drawFast();
    u16 mNativeFlags{};
'''+written+'''};
inline J3DShapePacket* J3DModel::getShapePacket(unsigned shape){return packets+shape;}
struct J3DDisplayListObj {void callDL()const;};
struct J3DDrawPacket {void draw();};
struct SourceState {const void* model{};void* texture{};Mtx view{};float (*getViewMtx())[4]{return view;}void setModel(const void* p){model=p;}void setTexture(void* p){texture=p;}};
inline SourceState j3dSys;
struct J3DMatPacket {
    J3DShapePacket* shape{};void* mpTexture{};J3DShapePacket* getShapePacket()const{return shape;}void draw();
    const void* mNativeValues{};unsigned mNativeValuesPicture{}; // What the entry kept (J3DNativeValues.h).
    std::uint16_t mNativePattern{};
};
inline J3DMatPacket* J3DModel::getMatPacket(unsigned material)const{return materials+material;}
struct J3DNativeValueStore {
'''+share+'''};
inline J3DNativeValueStore j3dNativeValues;
// The shared material only: each model's own values are modelValues' cases.
struct J3DNativeMaterial {
    J3DMaterial* shared;J3DNativeMaterial(J3DMaterial* material,const J3DModel*):shared(material){}
    unsigned getTexGenNum()const{return shared->coordinates.getTexGenNum();}
    J3DTexMtx* getTexMtx(unsigned n)const{return shared->coordinates.matrices[n];}
    const J3DNativeMaterial* operator->()const{return this;}
    const J3DColor* getTevColor(unsigned n)const{return shared->getTevColor(n);}const J3DColor* getTevKColor(unsigned n)const{return shared->getTevKColor(n);}
};
constexpr int dRes_ID_ALWAYS_BTI_WARP_TEX_e=0;inline void* warpImage{};
inline void* dComIfG_getObjectRes(const char*,int){return warpImage;}
struct dRes_info_c {static void onWarpMaterial(J3DModelData*),offWarpMaterial(J3DModelData*);};
inline '''+switch('void dRes_info_c::onWarpMaterial(')+'''inline '''+switch('void dRes_info_c::offWarpMaterial(')+'''
'''
    group=(ROOT/'Source/libs/JSystem/src/J3DGraphBase/J3DNativePass.h').read_text()
    return head+group[group.index('class J3DNativePass {'):]+''.join(body(s) for s in ['void J3DMatPacket::draw()','void J3DShapePacket::draw()','void J3DShapePacket::drawFast()','void J3DDrawPacket::draw()','void J3DDisplayListObj::callDL() const'])+actors+'\n}\n'
