#pragma once
#include <thread>
#include "../../../include/helpers/mirror_mode.h"
#include "native_camera_fixture.hpp"

namespace {
void nativeCameraContracts(){
    unsigned samples=0;
    // Project points through the authored matrix, then map through a continuous
    // logical viewport independently of the matrix-composition implementation.
    for(unsigned kind=0;kind<3;++kind){
        nativeCameraOracle::Mtx44 source{};
        if(kind==0)nativeCameraOracle::C_MTXPerspective(source,65,608.0f/448,1,1000);
        if(kind==1)nativeCameraOracle::C_MTXOrtho(source,5,-3,-4,7,1,1000);
        if(kind==2)nativeCameraOracle::C_MTXFrustum(source,2,-1,-2,3,1,1000);
        Matrix projection;for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)projection[r][c]=source[r][c];
        for(const CameraRegion region:{CameraRegion{608,448,0,0,608,448,0,1},
                CameraRegion{608,448,152,112,304,224,.25f,.75f},
                CameraRegion{608,448,-20,-30,400,300,1,0}}){
            CameraProjection camera;assert(prepareCamera(projection,region,240,400,camera));
            for(float x:{-2.0f,0.0f,3.0f})for(float y:{-1.0f,0.0f,2.0f})for(float z:{-1.0f,-20.0f,-999.0f}){
                const double v[]{x,y,z,1};double clip[4]{},native[4]{};
                for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c){clip[r]+=projection[r][c]*v[c];native[r]+=camera.rows[r][c]*v[c];}
                const double logicalX=region.x+(clip[0]/clip[3]+1)*region.width/2;
                const double logicalY=region.y+(1-clip[1]/clip[3])*region.height/2;
                const double expected[]{1-2*logicalY/region.canvasHeight,1-2*logicalX/region.canvasWidth,
                    (region.farDepth-region.nearDepth)*clip[2]/clip[3]+region.farDepth-1,1};
                for(unsigned r=0;r<4;++r)assert(std::abs(native[r]/native[3]-expected[r])<2e-5*(1+std::abs(expected[r])));
                ++samples;
            }
        }
    }
    Matrix projection{};for(unsigned i=0;i<4;++i)projection[i][i]=1;
    CameraRegion region{608,448,152,112,304,224,0,1};CameraProjection camera;
    assert(prepareCamera(projection,region,240,400,camera));
    assert(camera.left==60&&camera.right==180&&camera.top==100&&camera.bottom==300);
    const auto reject=[&](const Matrix& p,const CameraRegion& r,unsigned w=240,unsigned h=400){
        camera.left=999;assert(!prepareCamera(p,r,w,h,camera)&&camera.left==0&&camera.rows==Matrix{});
    };
    reject(projection,region,0);reject(projection,region,1025);reject(Matrix{},region);
    for(unsigned field=0;field<8;++field)for(unsigned bits:{1u,0x7f800000u,0x7fc00000u}){
        auto bad=region;float* fields[]{&bad.canvasWidth,&bad.canvasHeight,&bad.x,&bad.y,&bad.width,&bad.height,&bad.nearDepth,&bad.farDepth};
        *fields[field]=std::bit_cast<float>(bits);reject(projection,bad);
    }
    for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c){auto bad=projection;bad[r][c]=std::numeric_limits<float>::infinity();reject(bad,region);}
    for(unsigned field=0;field<4;++field){auto bad=region;if(field==0)bad.width=0;if(field==1)bad.height=-1;if(field==2)bad.nearDepth=-1;if(field==3)bad.farDepth=2;reject(projection,bad);}
    auto outside=region;outside.x=609;reject(projection,outside);assert(outsideCanvas(outside)&&!outsideCanvas(region));
    std::printf("PASS native camera: %u independent point/viewport/depth samples, exact partial scissor and invalid-input reset controls (host arithmetic only)\n",samples);
}

// The normal of a generated coordinate as the game's matrices give it, its
// length included (INVARIANTS I-PICA-43): J3DModel.cpp nativeNormalRows,
// nativeNormalModelView.
void nativeNormalCoordinates(nativeSourceFixture::J3DModel& model,nativeSourceFixture::Data& data,nativeSourceFixture::Buffer& buffer,
                             UniformBinding binding,DrawUniforms& out){
    namespace s=nativeSourceFixture;
    const auto savedModel=model;const auto savedBuffer=buffer;const auto savedCoord=data.material.coord[1];
    const auto savedMatrix=data.material.matrices[1];
    // View: a quarter turn about Z. Joints: 0 plain, 1 squashed to a tenth
    // along X (Midna's hair in demo22), 2 flattened; one envelope.
    s::TestMatrix view{{0,-1,0,12},{1,0,0,13},{0,0,1,14}};s::Packet packet{&view};model.mShapePacket=&packet;
    s::TestMatrix joints[3]{{{1,0,0,1},{0,1,0,2},{0,0,1,3}},{{.1f,0,0,4},{0,1,0,5},{0,0,1,6}},{{1,0,0,7},{0,0,0,8},{0,0,1,9}}};
    s::TestMatrix envelope[1]{{{0,0,2,1},{0,1,0,2},{-1,0,0,3}}};
    buffer.mpUserAnmMtx=joints;buffer.mpWeightEvlpMtx=envelope;s::u8 flags[3]{1,0,0};buffer.mpScaleFlagArr=flags;
    auto& c=data.material.coord[1];auto& t=data.material.matrices[1];
    c.source=s::GX_TG_NRM;c.selector=33;
    const auto produce=[&]{out=DrawUniforms{};slotSpecific=false;return s::nativeGameParameters(&model,binding,out,nullptr);};
    const auto rows=[&](unsigned bone,const float (&n)[3][3]){
        for(unsigned r=0;r<3;++r)for(unsigned k=0;k<3;++k)assert(std::fabs(out.palette.normal[3*bone+r][k]-n[r][k])<=1e-6f*(1+std::fabs(n[r][k])));
        return true;
    };
    // Post-matrix model: TEXMTX0 holds the view-model's 3x3 of a joint the
    // game marked unscaled and the inverse transpose of any other, whole.
    data.flags=0x30;t.mInfo=6;c.active=s::GX_TEXMTX0;
    binding.paletteCount=2;binding.palette={1,3};
    for(auto inputs:{0u,unsigned(lightingInput)}){
        // The lighting's free factor and the unlit identity never reach it.
        binding.sceneInputs=std::uint8_t(inputs);binding.independentNormals=true;
        joints[2][1][1]=.1f;assert(produce()&&!slotSpecific&&validateUniforms(out,1));
        assert(rows(0,{{0,-1,0},{1,0,0},{0,0,1}})&&rows(1,{{0,-10,0},{1,0,0},{0,0,1}}));
        joints[2][1][1]=1e-3f;assert(produce()&&validateUniforms(out,1)); // Past the bound: the direction stays.
        assert(rows(1,{{0,-256,0},{.256f,0,0},{0,0,.256f}}));
        joints[2][1][1]=-.5f;assert(produce()&&rows(1,{{0,2,0},{1,0,0},{0,0,1}})); // Reflected.
        joints[2][1][1]=0;binding.palette={3,1}; // Singular: what the palette copy left.
        assert(produce()==true&&validateUniforms(out,1)&&rows(1,{{0,-1,0},{1,0,0},{0,0,1}}));
        binding.palette={1,3};
    }
    joints[2][1][1]=2;flags[2]=1;assert(produce()&&rows(1,{{0,-2,0},{1,0,0},{0,0,1}})); // Marked unscaled: as it is.
    flags[2]=0;assert(produce()&&rows(1,{{0,-.5f,0},{1,0,0},{0,0,1}}));
    // An envelope asks for the flag of the joint with its index, as the game.
    binding.paletteCount=1;binding.palette={2};
    assert(produce()&&rows(0,{{0,-1,0},{0,0,2},{-1,0,0}}));
    flags[0]=0;assert(produce()&&rows(0,{{0,-1,0},{0,0,.5f},{-1,0,0}}));flags[0]=1;
    // A slot that repeats the one before takes its own rows.
    binding.palette={1};assert(produce());binding.palette={3};
    matricesOnly=true;const bool again=s::nativeGameParameters(&model,binding,out,nullptr);matricesOnly=false;
    assert(again&&rows(0,{{0,-.5f,0},{1,0,0},{0,0,1}}));
    // A billboard's shape matrix loads none: the lighting's rows stay.
    data.billboard=true;data.material.shapeMtx.type=0x534d4242u;
    assert(produce()&&rows(0,{{1,0,0},{0,.5f,0},{0,0,1}}));
    data.billboard=false;data.material.shapeMtx.type=0x534d4356u;
    // The others: texture matrix x model-view on the vertex's own normal. The
    // palette's rows stay the lighting's.
    data.flags=0x10;c.active=255;t.mInfo=6;for(auto& row:t.m)for(float& x:row)x=0;
    t.m[0][0]=.15f;t.m[0][3]=.5f;t.m[1][1]=-.15f;t.m[1][2]=.25f;t.m[1][3]=.75f;t.m[2][2]=1;
    const auto& uv=out.uvTransforms[0];
    const auto near=[](const std::array<float,3>& a,float x,float y,float z){return std::fabs(a[0]-x)<1e-6f&&std::fabs(a[1]-y)<1e-6f&&std::fabs(a[2]-z)<1e-6f;};
    binding.palette={3};assert(produce()&&slotSpecific&&uv.source==UvTransform::ownNormalSource&&validateUniforms(out,0));
    assert(near(uv.rows[0],0,-.3f,0)&&near(uv.rows[1],-.15f,0,.25f)&&uv.offset==(std::array<float,2>{.5f,.75f}));
    // Projected (MTX3x4): all three rows of the product.
    c.type=0;assert(produce()&&slotSpecific&&out.projective.enabled&&out.projective.source==PositionSource::ownNormal&&validateUniforms(out,0));
    assert((out.projective.rows[2]==Row{0,0,1,0})&&out.projective.rows[0][3]==.5f&&std::fabs(out.projective.rows[0][1]+.3f)<1e-6f);
    c.type=1;
    // A skinned shape: every matrix of a packet writes the same texture
    // matrix and the last one stays. Packet 0 loads draw matrices 1, 3 (the
    // second in slot 4); packet 1 only 2, the envelope, and keeps 1's slot.
    auto& m=data.material;m.groups=2;m.shapeMtx.type=m.laterMtx[0].type=0x534d4d43u;
    m.shapeMtx.used=5;for(auto& id:m.shapeMtx.table)id=0xffff;m.shapeMtx.table[0]=0;m.shapeMtx.table[4]=2;
    m.laterMtx[0].used=2;m.laterMtx[0].table[0]=0xffff;m.laterMtx[0].table[1]=1;
    binding.paletteCount=2;binding.palette={3,1};assert(produce()&&near(uv.rows[0],0,-.3f,0)); // Joint 2, slot 0.
    binding.palette={1,3};assert(produce()&&near(uv.rows[0],0,-.3f,0));                          // Joint 2, slot 1.
    binding.palette={1,2};assert(produce()&&near(uv.rows[0],0,-.15f,0)&&near(uv.rows[1],-.25f,0,-.3f)); // The envelope.
    // One matrix of the packet alone: the last is not in the slot.
    binding.paletteCount=1;binding.palette={1};assert(produce()&&near(uv.rows[0],0,-.3f,0));
    // No packet holds them all: the slot's first matrix.
    m.laterMtx[0].table[0]=1;binding.paletteCount=2;binding.palette={1,2};m.shapeMtx.table[0]=2;
    assert(produce()&&near(uv.rows[0],0,-.15f,0));
    m.groups=1;m.shapeMtx={};m.laterMtx[0]={};
    // A model without ConcatView matrices has its own draw matrices.
    data.flags=0;binding.paletteCount=1;binding.palette={1};
    assert(produce()&&near(uv.rows[0],.15f,0,0)&&near(uv.rows[1],0,-.15f,.25f));
    model=savedModel;buffer=savedBuffer;data.material.coord[1]=savedCoord;data.material.matrices[1]=savedMatrix;slotSpecific=false;
}

void nativeCameraFrame(C3D_RenderTarget& surface){
    Matrix projection{};for(unsigned i=0;i<4;++i)projection[i][i]=1;
    const CameraRegion region{608,448,152,112,304,224,0,1};DrawUniforms out;
    assert(!game::applyCamera(out));
    assert(game::publishCamera(&surface,projection,region)&&game::target(&surface)&&game::applyCamera(out));
    assert(nativeMock::scissor[1]==60&&nativeMock::scissor[2]==100&&nativeMock::scissor[3]==180&&nativeMock::scissor[4]==300);
    assert(out.viewProjection[0][1]==.5f&&out.viewProjection[1][0]==-.5f);
    // A run of shapes in a part of the camera's region (mirror, portal): its
    // physical bounds until null; no pixel left hides the run instead.
    const auto bounds=[](unsigned l,unsigned t,unsigned r,unsigned b){
        return nativeMock::scissor[1]==l&&nativeMock::scissor[2]==t&&nativeMock::scissor[3]==r&&nativeMock::scissor[4]==b;};
    CameraRegion part{608,448,304,224,76,56,0,1};
    assert(game::setShapeScissor(&part)&&!game::shapesClippedAway&&game::target(&surface)&&bounds(90,150,120,200));
    assert(game::publishCamera(&surface,projection,region,true)&&game::applyCamera(out));
    assert(out.mirrored&&out.viewProjection[1][0]==.5f&&out.viewProjection[0][1]==.5f);
    assert(game::setShapeScissor(&part)&&game::target(&surface)&&bounds(90,200,120,250));
    game::FlatDraw flat;
    assert(game::prepareFlatCamera(flat)&&flat.mirrored&&flat.viewProjection==out.viewProjection);
    assert(game::prepareFlat(projection,region,region,flat)&&!flat.mirrored&&flat.viewProjection[1][0]==-.5f);
    assert(game::publishCamera(&surface,projection,region)&&game::applyCamera(out)&&!out.mirrored);
    part.x=0;part.width=608; // Wider than the camera's region: within it.
    assert(game::setShapeScissor(&part)&&game::target(&surface)&&bounds(90,100,120,300));
    for(const CameraRegion none:{CameraRegion{608,448,609,449,0,0,0,1},CameraRegion{608,448,0,0,100,448,0,1},
            CameraRegion{608,448,700,0,50,448,0,1}})
        assert(game::setShapeScissor(&none)&&game::shapesClippedAway);
    assert(game::setShapeScissor(nullptr)&&!game::shapesClippedAway&&game::target(&surface)&&bounds(60,100,180,300));
    std::thread other([]{game::notifyCameraChange();});
    other.join();
    assert(!game::applyCamera(out));
    assert(game::publishCamera(&surface,projection,region)&&game::applyCamera(out));
    assert(!game::publishCamera(nullptr,projection,region)&&!game::applyCamera(out));
    C3D_RenderTarget offscreen{{reinterpret_cast<void*>(3),64,64,reinterpret_cast<void*>(4)}};
    assert(game::publishCamera(&surface,projection,region)&&game::target(&offscreen)&&!game::applyCamera(out));
    assert(!game::publishCamera(&offscreen,projection,region));
    // A fresh main publication following an offscreen pass survives main bind.
    assert(game::publishCamera(&surface,projection,region)&&game::target(&surface)&&game::applyCamera(out));
    namespace f=nativeCameraGameFixture;f::active=&surface;f::Mtx44 authored{};
    for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)authored[r][c]=projection[r][c];
    f::view_port_class viewport{0,0,608,448,0,1};
    f::publishNativeSceneCamera(authored,&viewport);assert(game::target(&surface)&&game::applyCamera(out));
    assert(out.viewProjection[0][1]==1&&out.viewProjection[1][0]==-1);
    f::publishNativeSceneCamera(authored,nullptr);assert(!game::applyCamera(out));
    f::publishNativeSceneCamera(authored,&viewport);assert(game::target(&surface));
    // Exercise the extracted actual game producer, not the packet test's proxy.
    namespace s=nativeSourceFixture;s::Data data;s::Buffer buffer;
    float positions[3][3][4]{},normals[3][3][3]{};
    for(unsigned m=0;m<3;++m)for(unsigned r=0;r<3;++r){positions[m][r][r]=1;normals[m][r][r]=1;}
    buffer.p[0]=positions;buffer.n[0]=normals;s::J3DModel model{&data,&buffer};UniformBinding binding{23,1,3,{1,2,3}};
    // GameDraw hands every producer a default-initialized record (game_draw.cpp);
    // the producer fills it in place.
    auto produce=[&]{out=DrawUniforms{};return s::nativeGameParameters(&model,binding,out,nullptr);};
    assert(!produce());
    binding.mapped=true;binding.material=1;
    assert(produce()&&out.palette.count==3);
    binding.coordinates={2,0,1};binding.parameterColors=65;
    binding.vertexColor=true;
    data.material.channels[0].enabled=1;
    assert(!produce());
    data.material.channels[0].enabled=0;data.material.channels[1].source=0;
    assert(!produce());
    data.material.channels[1].source=1;
    // Same input shape as the bridge: animated ambient, two point sources,
    // projected coordinates, and a separate linear fog contribution.
    binding.sceneInputs=lightingInput|fogInput;binding.vertexColor=false;binding.coordinates={2,1,0};
    auto& mat=data.material;
    mat.channels[0].enabled=1;mat.ambient={19,17,19,255};
    mat.lights[2].mColor={255,0,0,255};mat.lights[3].mColor={0,255,12,255};
    mat.lights[2].mDistAtten={1,.1f,.2f};mat.lights[2].mLightPosition={4,5,6};
    mat.fog={0,2,0,60000,{1,2,3,255}};
    mat.coord[1].source=0;mat.coord[1].type=0;mat.coord[1].selector=33;
    mat.matrices[1].mInfo=8;mat.matrices[1].m[2][3]=1;
    assert(produce());
    assert(out.pointCount==2&&out.lit&&out.points[0].position[2]==6&&out.points[1].color[1]==1);
    assert(out.linearFog.enabled&&out.linearFog.end==60000&&out.linearFog.color==0xff030201);
    assert(out.projective.enabled&&out.projective.source==PositionSource::object&&validateUniforms(out,0));
    mat.channels[1].source=0;mat.materialColor.a=175;
    assert(produce()&&out.channelMask==2);
    mat.channels[0].ambientSource=1;
    assert(produce()&&out.channelMask==10&&validateUniforms(out,0));
    mat.channels[1].source=1;
    assert(produce()&&out.channelMask==8&&validateUniforms(out,0));
    out.channelMask=9;assert(!validateUniforms(out,0));
    out.channelMask=8;out.lit=false;out.pointCount=0;assert(!validateUniforms(out,0));
    mat.channels[1].source=0;mat.channels[0].source=0;
    assert(!produce());
    mat.channels[0].ambientSource=0;
    mat.channels[0].source=0;mat.materialColor.r=73;
    assert(produce()&&out.channelMask==3&&out.channelColor==0xaf000049);
    mat.channels[0].source=1;
    binding.parameterColors|=128;
    assert(produce()&&out.material.colors[7]==0xaf000000);
    binding.parameterColors&=127;mat.channels[1].source=1;
    {   // A register outside 0..255 (Link's wet-cloth darkening writes -1..-13
        // to register 1): a channel some stage reads as a, b or c keeps its
        // low eight bits (the TEV's own), one read only as d (signed in GX)
        // the nearest byte, and below zero its value with the sign
        // (signed_sum.hpp).
        using Registers=std::array<std::int16_t,12>;
        const auto kept=[&](int r,int g,int b,int a){Registers x{};x[0]=std::int16_t(r);x[1]=std::int16_t(g);x[2]=std::int16_t(b);x[3]=std::int16_t(a);
            return out.material.belowZero==1&&out.material.registers==x;};
        assert(produce()&&!out.material.belowZero&&out.material.registers==Registers{});
        mat.colors[0]={-1,300,7,-2};
        assert(produce()&&out.material.colors[0]==0x0007ff00u&&kept(-1,255,7,-2)); // No stage reads it as a, b or c.
        mat.tev.stages=1;mat.tev.inputs[0].mTevColorAB=std::uint8_t(s::GX_CC_C0<<4|15);
        assert(produce()&&out.material.colors[0]==0x00072cffu&&kept(255,44,7,-2)); // RGB as a: low bits; alpha keeps its sign.
        mat.tev.inputs[0].mTevAlphaAB=std::uint8_t(s::GX_CA_A0<<5|7<<2|3);
        assert(produce()&&out.material.colors[0]==0xfe072cffu&&!out.material.belowZero&&out.material.registers==Registers{});
        mat.tev.inputs[0].mTevColorAB=0xff;mat.tev.inputs[0].mTevColorCD=std::uint8_t(15<<4|s::GX_CC_A0);mat.tev.inputs[0].mTevAlphaAB=0xff;
        assert(produce()&&out.material.colors[0]==0x0007ff00u&&kept(-1,255,7,-2)); // A0 as the colour's d: its sign too.
        mat.colors[0]={256,1023,0,255};
        assert(produce()&&out.material.colors[0]==0xff00ffffu&&!out.material.belowZero); // Above 255 the byte is exact.
        mat.tev.inputs[0].mTevColorCD=0xff;mat.tev.stages=0;mat.colors[0]={};
    }
    for(unsigned i=4;i<8;++i){
        mat.lights[i].mColor.r=1;
        assert(produce()&&out.pointCount==i-1);
    }
    // All of GX's eight, in the order of their slots (light_rows.hpp past six).
    mat.lights[0].mColor.r=1;mat.lights[1].mColor.b=1;
    assert(produce()&&out.pointCount==8&&out.points[0].color==(std::array<float,3>{1/255.f,0,0})&&
           out.points[1].color==(std::array<float,3>{0,0,1/255.f})&&out.points[2].color[0]>0);
    mat.lights[0].mColor.r=0;mat.lights[1].mColor.b=0;
    for(unsigned i=4;i<8;++i)mat.lights[i].mColor.r=0;
    // Spot attenuation: the coefficients and direction travel with the light,
    // whatever the matrices (taken per vertex). All-zero coefficients: no light.
    mat.lights[3].mCosAtten.y=.5f;
    assert(produce()&&out.pointCount==2);
    mat.lights[3].mCosAtten.x=0;mat.lights[3].mCosAtten.y=0;mat.lights[3].mCosAtten.z=0;
    assert(produce()&&out.pointCount==2&&out.points[1].color[1]>0.f&&
           out.points[1].spot()&&out.points[1].angle==(std::array<float,3>{0,0,0}));
    {
        const auto saved=mat.lights[3];
        mat.lights[3].mCosAtten={-1,2,0};mat.lights[3].mLightDirection={0,.6f,-.8f};mat.lights[3].mLightPosition={7,8,9};
        assert(produce()&&out.pointCount==2&&out.points[1].angle==(std::array<float,3>{-1,2,0})&&
               out.points[1].direction==(std::array<float,3>{0,.6f,-.8f})&&out.points[1].position==(std::array<float,3>{7,8,9}));
        mat.lights[3]=saved;
    }
    mat.lights[3].mCosAtten.x=1;
    {
        // GX ALPHA0 lit (J3DModel.cpp): each light's alpha under the alpha's
        // mask, the ambient alpha in alphaAmbient; the colour keeps its lights.
        mat.channels[1].enabled=1;mat.channels[1].source=0;mat.ambient.a=51;mat.materialColor.a=200;
        mat.lights[2].mColor.a=128;
        assert(produce()&&out.lit&&out.alphaLit&&out.alphaAmbient==51&&out.pointCount==2&&out.channelMask==2&&validateUniforms(out,0));
        assert(out.points[0].alpha==128*(1.f/255)&&out.points[1].alpha==1.f&&out.points[0].color[0]==1.f&&out.channelColor>>24==200);
        // Other masks: a light only under the alpha's mask adds alpha only.
        mat.channels[0].mask=8;
        assert(produce()&&out.pointCount==2&&out.points[0].color==(std::array<float,3>{})&&out.points[0].alpha==128*(1.f/255)&&out.points[1].color[1]==1.f);
        // A light without colour counts when its alpha is under the alpha's mask...
        mat.channels[0].mask=255;mat.lights[5].mColor={0,0,0,77};
        assert(produce()&&out.pointCount==3&&out.points[2].alpha==77*(1.f/255)&&out.points[2].color==(std::array<float,3>{}));
        // ...and not when only the colour's mask names it.
        mat.channels[1].mask=255&~32u;
        assert(produce()&&out.pointCount==2);
        mat.channels[1].mask=255;mat.lights[5].mColor={};
        // Colour unlit, alpha lit: ambient 1 keeps the source colour exactly.
        mat.channels[0].enabled=0;
        assert(produce()&&out.lit&&out.alphaLit&&out.ambient==(std::array<float,3>{1,1,1})&&out.pointCount==2&&
               out.points[1].color==(std::array<float,3>{})&&out.points[1].alpha==1.f&&validateUniforms(out,0));
        mat.channels[0].enabled=1;
        // Another attenuation function: left out.
        mat.channels[1].attenuation=2;assert(!produce());mat.channels[1].attenuation=1;
        // Unlit alpha: no alpha lighting travels.
        mat.channels[1].enabled=0;
        assert(produce()&&!out.alphaLit&&out.alphaAmbient==0&&out.points[0].alpha==0.f&&out.points[1].alpha==0.f);
        mat.channels[1].source=1;mat.ambient.a=255;mat.materialColor.a=175;mat.lights[2].mColor.a=255;
    }
    mat.fog.mAdjEnable=1;assert(!produce());
    for(auto& k:mat.fog.mFogAdjTable.r)k=256;
    mat.fog.mCenter=320;
    assert(produce()&&validateUniforms(out,0));
    assert(out.linearFog.radial&&out.linearFog.center==320&&out.linearFog.radius[9]==4);
    mat.fog.mAdjEnable=0;mat.channels[0].enabled=0;mat.coord[1]={};mat.matrices[1]={};
    binding.sceneInputs=0;
    binding.vertexColor=true;binding.motionCode=1;binding.coordinates={1,2,0};
    for(unsigned i:{0u,2u}){
        auto& srt=mat.matrices[i].mSRT;
        srt.mScaleX=srt.mScaleY=1;srt.mTranslationX=srt.mTranslationY=.625f;srt.mRotation=32766;
    }
    assert(produce()&&out.motionWidth==128&&out.motionPhase==.625f);
    mat.matrices[2].mSRT.mTranslationX=.125f;
    assert(!produce());
    binding.motionCode=0;mat.matrices[0]={};mat.matrices[2]={};
    binding.phaseAtlas=true;binding.vertexColor=false;binding.coordinates={2,0,0};
    auto& motion=data.material.matrices[1].mSRT;
    for(unsigned frame=0;frame<=240;++frame){
        motion.mTranslationY=float(frame)/240;
        assert(produce());
        const unsigned cell=((frame*64+120)/240)%64;
        assert(out.uvTransforms[0].rows[0][2]==(float(cell%8)+.25f)/8);
        assert(out.uvTransforms[0].rows[1][2]==(float(cell/8)+.25f)/8);
    }
    motion.mTranslationY=std::numeric_limits<float>::quiet_NaN();
    assert(!produce());
    motion.mTranslationY=0;motion.mScaleY=1;
    assert(!produce());
    binding.phaseAtlas=false;binding.vertexColor=true;binding.coordinates={2,0,1};
    data.material.coord[1].source=6;data.material.coord[1].selector=33;
    data.material.matrices[1].m[0][0]=2;data.material.matrices[1].m[1][2]=.125f;data.material.matrices[1].m[1][3]=.25f;
    data.material.colors[0]={1,2,3,4};data.material.colors[6]={11,22,33,44};
    assert(produce());
    assert(out.material.suppliedMask==65&&out.material.colors[0]==0x04030201&&out.material.colors[6]==0x2c21160b);
    assert(out.uvTransforms[0].source==2&&out.uvTransforms[0].rows[0][0]==2&&out.uvTransforms[0].rows[1][2]==.375f);
    data.material.coord[1].active=60;
    assert(!produce());
    data.flags=0x20;
    assert(produce()&&out.uvTransforms[0].rows[1][2]==.375f);
    data.material.matrices[1].mInfo=2;
    assert(!produce());
    data.material.matrices[1].mInfo=0;data.material.coord[1].active=255;data.flags=0;
    {
        // A post-matrix environment map (BMDE h_window: the normal through
        // TEXMTX1, mode 10, first stage TEXMTX0): P00 and P01 weigh the view
        // normal's x and y; the third column takes the first stage's 1 and
        // joins the offset with the fourth.
        auto& c=data.material.coord[1];auto& t=data.material.matrices[1];
        c.source=s::GX_TG_NRM;c.active=s::GX_TEXMTX0;t.mInfo=10;data.flags=0x20;
        t.m[0][2]=.5f;t.m[0][3]=.25f;t.m[1][0]=-.75f;
        auto& uv=out.uvTransforms[0];
        assert(produce()&&uv.source==UvTransform::normalSource&&validateUniforms(out,0));
        assert(uv.rows[0]==(std::array<float,3>{2,0,0})&&uv.rows[1]==(std::array<float,3>{-.75f,0,0}));
        assert(uv.offset[0]==.75f&&uv.offset[1]==.375f);
        for(unsigned mode:{1u,5u,6u,7u,11u}){t.mInfo=mode;assert(produce()&&uv.offset[0]==.75f&&uv.rows[0][2]==0);}
        for(unsigned mode:{0u,2u,3u,8u,9u}){t.mInfo=mode;assert(!produce());}
        // Another first stage (the object normal, a position projection).
        t.mInfo=10;c.active=60;assert(!produce());c.active=0;assert(!produce());
        // An identity selector: identity post matrix (61), the view normal's x and y.
        c.active=s::GX_TEXMTX0;c.selector=s::GX_IDENTITY;
        assert(produce()&&uv.source==UvTransform::normalSource&&uv.rows[0]==(std::array<float,3>{1,0,0})&&
               uv.rows[1]==(std::array<float,3>{0,1,0})&&uv.offset==(std::array<float,2>{0,0}));
        c.active=60;assert(!produce());
        c.source=6;c.selector=33;c.active=255;t.mInfo=0;t.m[0][2]=0;t.m[0][3]=0;t.m[1][0]=0;data.flags=0;
        assert(produce());
    }
    nativeNormalCoordinates(model,data,buffer,binding,out);
    assert(produce());
    data.material.colors[0].r=-1;
    // A live register outside 0..255 that a stage reads as a, b or c reaches
    // the program as its low eight bits, as the TEV reads those inputs (the
    // shape is no longer dropped).
    data.material.tev.stages=1;data.material.tev.inputs[0].mTevColorAB=std::uint8_t(s::GX_CC_C0<<4|15);
    assert(produce()&&out.material.colors[0]==0x040302ffu);
    data.material.colors[0].r=300;
    assert(produce()&&out.material.colors[0]==0x0403022cu);
    data.material.tev.stages=0;data.material.tev.inputs[0].mTevColorAB=0xff;
    data.material.colors[0].r=123;data.material.coord[1].type=0;
    assert(!produce());
    data.material.coord[1].type=1;
    assert(produce()&&out.material.colors[0]==0x0403027b);
    assert(!out.warpCount&&!out.warpRefusals); // No TEV stage reads an indirect warp.
    {
        // Indirect warp (DrawUniforms::warps): unit 0 samples coordinate 1 on
        // map 0 in TEV stage 0, warped by indirect stage 0 (coordinate 0 on
        // map 1, matrix 1, T scaled by 2^-1, bias on S, T and U).
        auto& m=data.material;auto& images=data.textures.images;
        for(unsigned i=0;i<2;++i){
            auto& h=images[i].header;h.format=1;h.width=8;h.height=i?4:16;h.wrapS=h.wrapT=1;h.magFilter=1;h.mipmapCount=1;h.imageOffset=32;
        }
        for(unsigned k=0;k<256;++k)images[1].texels[k]=s::u8(k*37);
        m.tev.stages=1;m.tev.orders[0]={1,0};m.tev.indirect[0].mInfo=0x70|1u<<9;
        m.indirect.count=1;m.indirect.orders[0]={0,1};m.indirect.scales[0]={0,1};
        m.indirect.matrices[0]={{{.5f,0,.25f},{0,-.75f,0}},1};
        assert(produce()&&out.warpCount==1&&!out.warpRefusals);
        const auto& w=out.warps[0];
        assert(w.unit==0&&w.width==8&&w.height==16&&w.source==0&&!w.projective);
        assert((w.rows==std::array<Row,3>{{{1,0,0,0},{0,1,0,0},{0,0,1,0}}}));
        const auto image=w.image();
        assert(image.texels.data()==images[1].texels&&image.texels.size()==32&&image.width==8&&image.height==4&&image.format==1);
        const float rows[2][3]{{.5f,0,.25f},{0,-.75f,0}};std::array<std::array<float,3>,2> expected{};
        assert(warp::hardwareMatrix(rows,1,expected)&&w.effect.matrix==expected);
        assert((w.effect.sourceScale==std::array<float,2>{1,.5f})&&w.effect.bias==7);
        // Forms the GX vertex route refused leave the unit unwarped, with the reason.
        auto refused=[&](WarpRefusal why){return produce()&&!out.warpCount&&out.warpRefusals==(1u<<unsigned(why));};
        m.tev.indirect[0].mInfo|=4;assert(refused(WarpRefusal::form)); // Not eight-bit samples.
        m.tev.indirect[0].mInfo&=~4u;m.tev.indirect[0].mInfo+=3u<<9;assert(refused(WarpRefusal::form)); // A dynamic matrix.
        m.tev.indirect[0].mInfo-=3u<<9;m.indirect.scales[0].s=9;assert(refused(WarpRefusal::form));
        m.indirect.scales[0].s=0;m.tev.stages=2;m.tev.orders[1]={1,0};assert(refused(WarpRefusal::shared));
        m.tev.stages=1;m.indirect.orders[0].mCoord=2;m.coord[2].type=0;assert(refused(WarpRefusal::coordinate));
        // A mode 9 (ViewProjmap) projection from the position: the matrix on
        // the posed position, divided by its third row for an MTX3x4.
        m.coord[2].source=s::GX_TG_POS;m.coord[2].selector=s::GX_TEXMTX0+6;m.matrices[2].mInfo=9;
        for(unsigned a=0;a<3;++a)for(unsigned c=0;c<4;++c)m.matrices[2].m[a][c]=float(a*4+c)*.25f;
        assert(produce()&&out.warpCount==1&&out.warps[0].source==UnitWarp::posedSource&&out.warps[0].projective==1);
        for(unsigned a=0;a<3;++a)for(unsigned c=0;c<4;++c)assert(out.warps[0].rows[a][c]==float(a*4+c)*.25f);
        m.coord[2].type=1;assert(produce()&&out.warpCount==1&&out.warps[0].projective==0);
        m.coord[2].type=0;m.matrices[2].mInfo=8;assert(refused(WarpRefusal::coordinate)); // Projmap: not served.
        // Post matrices (the unit's own coordinate then loads an identity first).
        m.matrices[2].mInfo=9;data.flags=0x20;m.coord[1].active=60;assert(refused(WarpRefusal::coordinate));
        data.flags=0;m.coord[1].active=255;m.coord[2].active=s::GX_TEXMTX0;assert(refused(WarpRefusal::coordinate));
        // A picture on a fourth coordinate set stays out: the converter wrote
        // its offsets into the mesh (native_refraction_mesh.py BENT).
        m.coord[2]={1,s::GX_TG_TEX0+3,60,60};m.matrices[2]={};assert(refused(WarpRefusal::coordinate));
        m.coord[2]={};
        m.coord[2].type=1;m.indirect.orders[0].mCoord=0;m.texNo[1]=0xffff;assert(refused(WarpRefusal::image));
        m.texNo[1]=1;images[1].header.format=8;assert(refused(WarpRefusal::image)); // A palette image.
        images[1].header.format=1;assert(produce()&&out.warpCount==1);
        // The same warp on unit 2, whose coordinate comes from the normal (a
        // shine that a noise image shifts): no input carries an offset for each
        // vertex, so it moves as a whole, by the image's mean (I-PICA-64).
        const auto owner=data.source;
        data.flags=0x20;m.coord[1].active=60;
        m.coord[0].source=s::GX_TG_NRM;m.coord[0].selector=m.coord[0].active=s::GX_TEXMTX0;
        m.matrices[0].mInfo=10;m.matrices[0].m[0][3]=.25f;
        m.tev.orders[0]={0,2};m.texNo[2]=0;
        const auto noise=[&](auto value){for(unsigned k=0;k<32;++k)images[1].texels[k]=s::u8(value(k));};
        const auto moved=[&](float x,float y){return out.uvTransforms[2].source==UvTransform::normalSource&&
            out.uvTransforms[2].offset==(std::array<float,2>{x,y});};
        noise([](unsigned k){return 140+(k&3);});
        // 13.5 on average past the bias of 128: 1.5 times that over 8 texels, -1.5 times over 16.
        data.source.sha256[0]^=1;
        assert(refused(WarpRefusal::whole)&&moved(.25f+2.53125f,-1.265625f)&&validateUniforms(out,0));
        // Worked out once for an image of a model, not in each draw...
        noise([](unsigned){return 128;});
        assert(refused(WarpRefusal::whole)&&moved(.25f+2.53125f,-1.265625f));
        // ...and again for another model at the same address.
        data.source.sha256[0]^=2;
        assert(refused(WarpRefusal::whole)&&moved(.25f,0));
        // A noise that throws its places far apart has no mean place.
        noise([](unsigned k){return k*37;});data.source.sha256[0]^=4;
        assert(refused(WarpRefusal::source)&&moved(.25f,0));
        // Unit 0 has an input for it and is still moved at each vertex.
        const auto units=binding.coordinates;binding.coordinates={1,0,0};m.indirect.orders[0].mCoord=1;
        assert(produce()&&out.warpCount==1&&!out.warpRefusals&&out.warps[0].unit==0&&
               out.uvTransforms[0].source==UvTransform::normalSource&&out.uvTransforms[0].offset==(std::array<float,2>{.25f,0}));
        binding.coordinates=units;data.source=owner;data.flags=0;
        m.coord[0]={};m.coord[1].active=255;m.matrices[0]={};m.texNo[2]=2;
        m.tev={};m.indirect={};
        assert(produce()&&!out.warpCount&&!out.warpRefusals);
    }
    game::invalidateCamera();assert(!produce());
    f::publishNativeSceneCamera(authored,&viewport);assert(game::target(&surface));
}
}
