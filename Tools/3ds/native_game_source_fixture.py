"""Extract actual game source identity/pose bodies for host SDK substitutes."""
from pathlib import Path
ROOT=Path(__file__).resolve().parents[2]

def body(text,signature):
    at=text.index(signature);start=text.index('{',at);depth=1;end=start+1
    while depth:depth+=(text[end]=='{')-(text[end]=='}');end+=1
    return text[at:end]+'\n'

def generate():
    model=(ROOT/'Source/libs/JSystem/src/J3DGraphAnimator/J3DModel.cpp').read_text()
    resource=(ROOT/'Source/src/d/d_resorce.cpp').read_text()
    begin=resource.index('#if defined(DUSK_PICA_GAME_DRAW)',resource.index('void* res = mArchive->getIdxResource(fileIndex);'))
    end=resource.index('#if TARGET_PC && !defined(DUSK_TARGET_3DS)',begin)
    capture=resource[begin:end]
    last=resource.index('                mRes[fileIndex] = res;')
    begin=resource.rindex('#if defined(DUSK_PICA_GAME_DRAW)',0,last)
    attach=resource[begin:last]+'mRes[fileIndex] = res;'
    values=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphBase/J3DNativeValues.h').read_text()
    values=values[values.index('struct J3DNativeValues {'):values.rindex('#endif',0,values.rindex('#endif'))]
    joint=(ROOT/'Source/libs/JSystem/src/J3DGraphAnimator/J3DJoint.cpp').read_text()
    modelData=(ROOT/'Source/libs/JSystem/include/JSystem/J3DGraphAnimator/J3DModelData.h').read_text()
    record=(ROOT/'Source/include/d/d_kankyo_tev_str.h').read_text()
    lights=(ROOT/'Source/src/d/d_kankyo.cpp').read_text()
    # A data counts its models where they are made, and an actor that takes a
    # colour back after its entry has asked for the values before it.
    assert 'pModelData->countNativeModel();' in body(model,'s32 J3DModel::entryModelData(')
    for actor,function,entry in [('nbomb','int daNbomb_c::draw()','mDoExt_modelEntryDL(mpModel)'),
                                 ('arrow','int daArrow_c::draw()','mDoExt_modelUpdateDL(mpModel)'),
                                 ('e_bi','static int daE_BI_Draw(e_bi_class* i_this) {','anm_p->entryDL()')]:
        draw=body((ROOT/f'Source/src/d/actor/d_a_{actor}.cpp').read_text(),function)
        assert draw.index('keepNativeValues()')<draw.index(entry),actor
    def native(text,function):
        """The native block at the start of a light function of d_kankyo.cpp."""
        begin=text.index('#if defined(DUSK_PICA_GAME_DRAW)',text.index(function))
        return text[begin:text.index('#endif',begin)]+'#endif\n'
    return '''#pragma once
#include "native/game_source.hpp"
#include "native/joint_reuse.hpp"
#include "native/shape_material.hpp"
#include "native/billboard_axis.hpp"
#include "native/queued_normals.hpp"
#include "native/joint_table.hpp"
#include "native/normal_coordinates.hpp"
#define DUSK_TEST_JOINT_REUSE 1
#include "native/game_draw_api.hpp"
#include <span>
#include <algorithm>
#include <cmath>
#include <cstring>
#define DEBUG 0
// J3DModel.cpp's switch, as a play build has it (test_repeated_work.py values compares both ways).
#define DUSK_DRAW_VALUES true
// model_profile.hpp: the paint timers exist only in console diagnostic builds.
#define DUSK_PAINT_SPAN(var, part)
#define DUSK_PAINT_LAPS(var)
#define DUSK_PAINT_LAP(var, part) ((void)0)
namespace nativeSourceFixture {
using u8=std::uint8_t;using u16=std::uint16_t;using u32=std::uint32_t;using s16=std::int16_t;using s32=std::int32_t;using f32=float;
// JUTTexture.h's image header (host byte order) and the texels after it.
struct ResTIMG {
    u8 format{},alphaEnabled{};u16 width{},height{};u8 wrapS{},wrapT{},indexTexture{},colorFormat{};u16 numColors{};
    s32 paletteOffset{};u8 mipmapEnabled{},doEdgeLOD{},biasClamp{},maxAnisotropy{},minFilter{},magFilter{};
    std::int8_t minLOD{},maxLOD{};u8 mipmapCount{},unknown{};s16 LODBias{};s32 imageOffset{};
};
static_assert(sizeof(ResTIMG)==32);
struct TextureImage {ResTIMG header;u8 texels[256]{};};
struct Textures {
    TextureImage images[2]{};unsigned count=2;
    unsigned getNum()const{return count;}
    ResTIMG* getResTIMG(u16 i){return i<count?&images[i].header:nullptr;}
};
constexpr unsigned GX_TG_MTX3x4=0,GX_TG_MTX2x4=1,GX_TG_POS=0,GX_TG_SRTG=10,GX_TG_NRM=1,GX_TG_TEX0=4,GX_TG_TEX2=6,GX_TG_COLOR0=19,GX_IDENTITY=60,GX_TEXMTX0=30;
constexpr unsigned GX_CC_C0=2,GX_CC_A0=3,GX_CA_A0=1;
using TestMatrix=float[3][4];
struct Packet {
    TestMatrix* base{};
    auto getBaseMtxPtr(){return base;}
};
inline void MTXConcat(const TestMatrix& a,const TestMatrix& b,TestMatrix& c){
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)
        c[i][j]=a[i][0]*b[0][j]+a[i][1]*b[1][j]+a[i][2]*b[2][j]+(j==3?a[i][3]:0);
}
// J3DTransform.cpp's J3DCalcBBoardMtx (host build): column lengths on the
// diagonal, the rest of the 3x3 zero, the translation kept.
inline void J3DCalcBBoardMtx(TestMatrix& m){
    float length[3];
    for(unsigned c=0;c<3;++c){const float x=m[0][c]*m[0][c]+m[1][c]*m[1][c]+m[2][c]*m[2][c];length[c]=x>0.f?std::sqrt(x):x;}
    for(unsigned r=0;r<3;++r)for(unsigned c=0;c<3;++c)m[r][c]=r==c?length[c]:0.f;
}
struct MaterialInput {
    auto* getShape(){return this;}
    unsigned index{};
    unsigned getIndex()const{return index;}
    // What J3DJoint::entryIn asks of a material and its shape. `calc` makes
    // the first texture matrix from the model's joint matrix, as the maps
    // that follow a model do.
    MaterialInput* next{};MaterialInput* getNext()const{return next;}
    bool unseen{};bool checkFlag(unsigned)const{return unseen;}
    struct Animation {int red{};void calc(MaterialInput* m){m->materialColor.r=red;}}* animation{};
    Animation* getMaterialAnm()const{return animation;}
    void calc(const float (*joint)[4]){matrices[0].m[0][3]=joint[0][3];}
    void setCurrentMtx(){}
    unsigned isDrawModeOpaTexEdge()const{return 1;}
    unsigned listsMade{};void makeDisplayList(){++listsMade;}
    // The shape's first matrix group (J3DShape::getShapeMtx): its class
    // type, 'SMCV' (ConcatView) unless a test sets a billboard's, or a
    // skinned shape's ('SMMC') with the matrices each packet loads.
    struct ShapeMtx {
        u32 type=0x534d4356u;unsigned used=1;u16 table[10]{};
        u32 getType()const{return type;}
        unsigned getUseMtxNum()const{return used;}
        u16 getUseMtxIndex(unsigned i)const{return table[i];}
    } shapeMtx{},laterMtx[2]{};
    unsigned groups=1;
    unsigned getMtxGroupNum()const{return groups;}
    ShapeMtx* getShapeMtx(unsigned i){return i?&laterMtx[i-1]:&shapeMtx;}
    struct Channel {
        unsigned enabled{},source=1,mask=255,attenuation=1;
        unsigned getEnable() const{return enabled;}
        unsigned getMatSrc() const{return source;}
        u8 getLightMask() const{return u8(mask);} // eight lights, as J3DColorChan's
        unsigned ambientSource{};
        unsigned getAmbSrc() const{return ambientSource;}
        unsigned getAttnFn() const{return attenuation;}
        unsigned getDiffuseFn() const{return 2;}
    } channels[2]{};
    unsigned getCullMode() const {return 2;}
    auto* getColorBlock(){return this;}
    unsigned getColorChanNum(){return 1;}
    auto* getColorChan(unsigned n){return &channels[n];}
    struct Color {int r{},g{},b{},a{};} colors[7]{};
    struct Vector {float x{},y{},z{};};
    struct LightInfo {
        Color mColor{};
        Vector mLightPosition{},mLightDirection{0,0,1},mCosAtten{1,0,0},mDistAtten{1,0,0};
        auto* getLightInfo(){return this;}
    } lights[8]{};
    // As J3DColorBlockLightOn, a slot points to a light object: the
    // material's own unless a case sets another (a tevStr's).
    LightInfo* lightObjects[8]{};
    LightInfo* getLight(unsigned i){return lightObjects[i]?lightObjects[i]:&lights[i];}
    Color ambient{},materialColor{};
    auto* getMatColor(unsigned){return &materialColor;}
    auto* getAmbColor(unsigned){return &ambient;}
    struct Fog {
        unsigned mAdjEnable{},mType{};
        float mStartZ{},mEndZ{};
        Color mColor{};
        unsigned mCenter{};
        struct {unsigned r[10]{};} mFogAdjTable{};
    } fog;
    auto* getFog(){return &fog;}
    struct Coord {
        unsigned source=4,type=1,selector=60,active=255;
        unsigned getTexGenSrc()const{return source;}
        unsigned getTexGenType()const{return type;}
        unsigned getTexGenMtx()const{return selector;}
        unsigned getTexMtxReg()const{return active==255?selector:active;}
    } coord[3]{};
    struct MatrixInput {
        struct {float mScaleX=.1f,mScaleY=3.f,mTranslationX{},mTranslationY{};int mRotation{};} mSRT;
        unsigned mInfo{};auto& getTexMtxInfo(){return *this;} float m[3][4]{};auto& getMtx(){return m;}
        // The environment-map branch recomputes a matrix from its values.
        void calcTexMtx(const TestMatrix&){} } matrices[3]{};
    auto* getTevColor(unsigned n){return &colors[n];}
    auto* getTevKColor(unsigned n){return &colors[3+n];}
    auto* getTexCoord(unsigned n){return &coord[n];}
    unsigned getTexGenNum()const{return 3;}
    auto* getTexMtx(unsigned n){return &matrices[n];}
    // The TEV and indirect blocks the warp producer reads (no stage by default).
    struct TevOrder {unsigned mTexCoord=255,map=255;unsigned getTexMap()const{return map;}};
    struct IndirectStage {u32 mInfo{};};
    // J3DTevStage's packed inputs (a<<4|b, c<<4|d; alpha a, b and c's high
    // bits, c's low bit in the swap byte's bit 7): ZERO everywhere by default.
    struct TevStage {u8 mTevColorAB=0xff,mTevColorCD=0xff,mTevAlphaAB=0xff,mTevSwapModeInfo=0x80;};
    struct Tev {
        unsigned stages{};TevOrder orders[4]{};IndirectStage indirect[4]{};TevStage inputs[4]{};
        unsigned getTevStageNum()const{return stages;}
        TevOrder* getTevOrder(unsigned i){return i<4?&orders[i]:nullptr;}
        IndirectStage* getIndTevStage(unsigned i){return i<4?&indirect[i]:nullptr;}
        TevStage* getTevStage(unsigned i){return i<4?&inputs[i]:nullptr;}
    } tev;
    auto* getTevBlock(){return &tev;}
    struct IndirectOrder {unsigned mCoord{},mMap{};};
    struct IndirectScale {unsigned s{},t{};unsigned getScaleS(){return s;}unsigned getScaleT(){return t;}};
    struct IndirectMatrix {f32 field_0x0[2][3]{};std::int8_t field_0x18{};};
    struct Indirect {
        unsigned count{};IndirectOrder orders[3]{};IndirectScale scales[3]{};IndirectMatrix matrices[3]{};
        unsigned getIndTexStageNum()const{return count;}
        IndirectOrder* getIndTexOrder(unsigned i){return i<3?&orders[i]:nullptr;}
        IndirectScale* getIndTexCoordScale(unsigned i){return i<3?&scales[i]:nullptr;}
        IndirectMatrix* getIndTexMtx(unsigned i){return i<3?&matrices[i]:nullptr;}
    } indirect;
    auto* getIndBlock(){return &indirect;}
    u16 texNo[8]{0,1,2,3,4,5,6,7};
    u16 getTexNo(unsigned map){return map<8?texNo[map]:u16(0xffff);}
};
struct Data {
    u32 mNativeModels{};
'''+body(modelData,'bool keepsNativeValues() const')+body(modelData,'void countNativeModel()')+body(modelData,'void keepNativeValues()')+'''
    MaterialInput material{};
    unsigned getShapeNum(){return materials;}
    unsigned getDrawMtxFlag(unsigned i){return i==1;}
    unsigned getDrawMtxIndex(unsigned i){return i==1?0:i;}
    unsigned getWEvlpMtxNum(){return 1;}
    unsigned joints=3;
    unsigned getJointNum(){return joints;}
    MaterialInput second{};unsigned materials=1;
    unsigned getMaterialNum() const{return materials;}
    MaterialInput* getMaterialNodePointer(unsigned n){return n>=materials?nullptr:n?&second:&material;}
    unsigned flags{},count=3;bool billboard{};dusk::pica::SourceIdentity source;
    Textures textures{};
    Textures* getTexture(){return &textures;}
    bool checkFlag(unsigned f)const{return flags&f;}bool checkBBoardFlag()const{return billboard;}
    unsigned getDrawMtxNum()const{return count;}
    void setNativeSource(const dusk::pica::SourceIdentity& s){source=s;}
    const dusk::pica::SourceIdentity& getNativeSource()const{return source;}
};
using J3DModelData=Data;
struct Buffer {
    TestMatrix* mpWeightEvlpMtx{};
    TestMatrix* mpUserAnmMtx{};
    inline static u8 scaled[256]{};
    u8* mpScaleFlagArr=scaled; // Zero: each joint has a scale of its own.
    u8* getScaleFlagArray()const{return mpScaleFlagArr;}
    TestMatrix& getUserAnmMtx(unsigned i){return mpUserAnmMtx[i];}
    unsigned mCurrentViewNo{},mMtxNum=1;
    float (*p[1])[3][4]{};float (*n[1])[3][3]{};
    float (**mpDrawMtxArr[2])[3][4]{nullptr,p};float (**mpNrmMtxArr[2])[3][3]{nullptr,n};
};
constexpr unsigned J3DMdlFlag_SkinPosCpu=4,J3DMdlFlag_SkinNrmCpu=8,J3DMdlFlag_UseDefaultJ3D=2;
constexpr unsigned J3DMdlFlag_UseSharedDL=0x20000,J3DMdlFlag_DifferedDLBuffer=0x80000;
struct J3DNativeValues;struct J3DDrawBuffer;
struct J3DMatPacket {
    MaterialInput* material{};MaterialInput* getMaterial()const{return material;}
    u16 mNativePattern{};const J3DNativeValues* mNativeValues{};u32 mNativeValuesPicture{};
    bool isLocked()const{return false;}void setMaterialAnmID(const void*){}void setShapePacket(const void*){}
    u8 entry(J3DDrawBuffer*){return 1;}
};
struct J3DModel {
    Data* mModelData{};Buffer* mMtxBuffer{};
    Packet* mShapePacket{};
    auto* getShapePacket(unsigned i){return mShapePacket+i;}
    Data* getModelData(){return mModelData;}
    Buffer* getMtxBuffer(){return mMtxBuffer;}
    TestMatrix& getWeightAnmMtx(unsigned i){return mMtxBuffer->mpWeightEvlpMtx[i];}
    void* mDeformData{};void* mSkinDeform{};void* mVtxColorCalc{};void* mUnkCalc1{};void* mUnkCalc2{};
    unsigned flags{};unsigned accesses{};
    bool checkFlag(unsigned f)const{return flags&f;}
    unsigned getMtxCalcMode()const{return flags&3;}
    float (*getDrawMtxPtr())[3][4]{++accesses;return mMtxBuffer->mpDrawMtxArr[1][mMtxBuffer->mCurrentViewNo];}
    float (*getNrmMtxPtr())[3][3]{++accesses;return mMtxBuffer->mpNrmMtxArr[1][mMtxBuffer->mCurrentViewNo];}
    bool copyNativePalette(const dusk::pica::UniformBinding&,dusk::pica::Palette&);
    TestMatrix base{{1,0,0,0},{0,1,0,0},{0,0,1,0}};
    TestMatrix& getBaseTRMtx(){return base;}
    // The painter call (f_pc_manager.cpp advances it before each painter).
    static inline u32 sNativePaintSerial=1;
    float (*getAnmMtx(unsigned i))[4]{return mMtxBuffer->mpUserAnmMtx[i];}
    u32 mDiffFlag{};
    mutable J3DMatPacket matPackets[2]{};
    J3DMatPacket* getMatPacket(unsigned i)const{return &matPackets[i];}
};
inline const TestMatrix j3dDefaultMtx{{1,0,0,0},{0,1,0,0},{0,0,1,0}};
// J3DModel.cpp's refusal diagnostics (defined outside the extracted bodies).
inline unsigned g_j3dNativeRefusalLine{};
inline unsigned g_j3dNativeRefusalValue{};inline unsigned long long g_j3dNativeRefusalSource{};
inline const J3DModelData* g_j3dNativeRefusalModel{};
inline unsigned g_j3dNativeAlphaLights{};
inline bool nativeRefuse(unsigned line){g_j3dNativeRefusalLine=line;return false;}
inline void OSReport(const char*,...){}
// J3DModel.h's loose material shape (dMdl_c, dBgp_c) and the ambient override.
using J3DMaterial=MaterialInput;
using J3DShape=MaterialInput; // MaterialInput::getShape
// The rest of the material's parts, for the text of J3DNativeValues.h.
using J3DColorBlock=MaterialInput;using J3DColorChan=MaterialInput::Channel;using J3DTexCoord=MaterialInput::Coord;
using J3DTexMtx=MaterialInput::MatrixInput;using J3DTevBlock=MaterialInput::Tev;using J3DIndBlock=MaterialInput::Indirect;
using J3DLightObj=MaterialInput::LightInfo;using J3DLightInfo=MaterialInput::LightInfo;using J3DFogInfo=MaterialInput::Fog;
using J3DGXColor=MaterialInput::Color;using J3DGXColorS10=MaterialInput::Color;using GXColor=MaterialInput::Color;
inline u32 getDiffFlag_TexGenNum(u32 flags){return (flags&0xf00)>>8;}
'''+values+'''
struct J3DDrawBuffer {const float (*z)[4]{};void setZMtx(const float (*m)[4]){z=m;}static inline u32 entryNum{};};
struct J3DSys {
    J3DModel* model{};J3DDrawBuffer buffers[2]{};J3DModel* getModel()const{return model;}
    J3DDrawBuffer* getDrawBuffer(int n){return buffers+n;}void setMatPacket(const void*){}
};
inline J3DSys j3dSys;
constexpr unsigned J3DShpFlag_Visible=1;
using MtxP=float (*)[4];using J3DShapePacket=Packet;
#define J3D_ENTRY_PROFILE(var,name)
#ifndef FALSE
#define FALSE 0
#endif
struct J3DJoint {unsigned mJntNo{};J3DMaterial* mMesh{};void entryIn();};
'''+body(joint,'void J3DJoint::entryIn()')+'''
// A tevStr: the light its models point to, and the bytes that notice a record
// set twice in one picture (d_kankyo_tev_str.h), with the native blocks of the
// two functions that set it and give it to a model (d_kankyo.cpp).
struct dKy_tevstr_c {
    J3DLightObj light{};
'''+native(record,'class dKy_tevstr_c')+'''
};
inline void settingTevStruct(int red,dKy_tevstr_c* tevstr_p){
'''+native(lights,'void dScnKy_env_light_c::settingTevStruct(')+'''
    tevstr_p->light.mColor={red,1,2,255};
}
inline void setLightTevColorType_MAJI(Data* modelData_p,dKy_tevstr_c* tevstr_p){
'''+native(lights,'void dScnKy_env_light_c::setLightTevColorType_MAJI(J3DModelData* modelData_p')+'''
    for(unsigned i=0;i<modelData_p->getMaterialNum();++i)modelData_p->getMaterialNodePointer(i)->lightObjects[0]=&tevstr_p->light;
}
struct J3DNativeLight {float position[3],direction[3],color[3],angle[3],distance[3];unsigned mask;};
// d_kankyo.cpp's scene lights (the slots a material leaves without a light object).
inline int dKy_nativeGlobalLights(J3DNativeLight*,int,unsigned){return 0;}
struct J3DNativeLooseShape {
    J3DModelData* data;J3DMaterial* material;u32 pattern;TestMatrix viewModel;float ambient[3];
    const J3DNativeLight* lights;int lightCount;dusk::pica::LinearFog fog;
};
inline bool g_ambientOverrideOn;
inline float g_ambientOverride[3];
'''+body(model,'bool J3DModel::copyNativePalette(')+body(model,'bool copyLoosePalette(')+body(model,'static bool nativeFalloffUsable(')+body(model,'static unsigned nativeRegisterProductReads(')+body(model,'static bool nativeMotionAngle(')+body(model,'static unsigned nativeTexCoordinate(')+body(model,'static bool nativeWarpImage(')+body(model,'static bool nativeWarpCoordinate(')+body(model,'static const dusk::pica::warp::Mean& nativeWarpMean(')+body(model,'static unsigned nativeUnitWarp(')+body(model,'static bool nativeIndirect(')+body(model,'static bool nativeNormalRows(')+body(model,'static void nativeNormalModelView(')+body(model,'static bool nativeReadsPosedNormal(')+body(model,'bool nativeGameParameters(')+body(model,'static bool nativePoseOpen(')+body(model,'static const float (*nativePoseMatrix(')+'''
struct Archive {unsigned size{};unsigned getExpandedResSize(const void*)const{return size;}};
struct Resource {
    Archive* mArchive{};const char* mArchiveName="host";void* mRes[1]{};Data model;
    void OSReport_Error(const char*,...){}
    int run(unsigned nodeType,std::span<std::byte> original){
        unsigned fileIndex=0;void* res=original.data();
'''+capture+'''
        if(nativeSource.bytes){for(auto& b:original)b=std::byte{0xcd};res=&model;}
'''+attach+'''
        return 0;
    }
};
}
#undef DEBUG
'''
