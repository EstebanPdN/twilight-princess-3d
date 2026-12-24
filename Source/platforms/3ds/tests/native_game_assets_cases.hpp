#pragma once
#include "native_game_source_fixture.hpp"
#include <filesystem>
namespace {
void saveBytes(const std::filesystem::path& p,std::span<const char> bytes){std::ofstream f(p,std::ios::binary|std::ios::trunc);f.write(bytes.data(),bytes.size());f.close();assert(f);}
std::string sourceKey(const SourceIdentity& source){std::string s;for(auto b:source.sha256){s.push_back("0123456789abcdef"[b>>4]);s.push_back("0123456789abcdef"[b&15]);}return s;}
void nativeGameSources(const char* root){
    const std::filesystem::path directory(root);unsigned hashes=0;
    for(unsigned size:{32u,55u,56u,63u,64u,65u,97u,128u,1024u,4096u}){
        auto bytes=readFile((directory/(std::to_string(size)+".source")).c_str());auto expected=readFile((directory/(std::to_string(size)+".sha256")).c_str());SourceIdentity id;
        assert(identifySource(std::as_bytes(std::span(bytes)),id)&&id.bytes==size&&expected.size()==32&&std::memcmp(id.sha256.data(),expected.data(),32)==0);++hashes;
        const auto preserved=id;bytes.back()^=1;SourceIdentity changed;
        if(size>32)assert(identifySource(std::as_bytes(std::span(bytes)),changed)&&changed!=preserved);
        bytes[0]=0;assert(!identifySource(std::as_bytes(std::span(bytes)),id)&&id.bytes==0);
    }
    auto bytes=readFile((directory/"97.source").c_str());SourceIdentity source;assert(identifySource(std::as_bytes(std::span(bytes)),source));
    {auto bad=bytes;bad[8]^=1;SourceIdentity id;assert(!identifySource(std::as_bytes(std::span(bad)),id)&&id.bytes==0);}
    namespace f=nativeSourceFixture;f::Archive archive{unsigned(bytes.size())};f::Resource resource;resource.mArchive=&archive;
    assert(resource.run(0x424d4452,std::as_writable_bytes(std::span(bytes)))==0&&resource.model.source==source&&resource.mRes[0]==&resource.model); // Actual BMDR capture/attach blocks, source mutated between them.
    archive.size=31;assert(resource.run(0x424d4452,std::as_writable_bytes(std::span(bytes)))==-1);
    float positions[3][3][4]{},normals[3][3][3]{};
    for(unsigned m=0;m<3;++m)for(unsigned r=0;r<3;++r){positions[m][r][r]=1;positions[m][r][3]=float(10*m+r);normals[m][r][r]=1;}
    UniformBinding binding{23,1,3,{3,1,2}};Palette palette;
    assert(copyGamePalette(binding,3,positions,normals,palette)&&palette.count==3&&palette.position[0][3]==20&&palette.position[3][3]==0&&palette.position[6][3]==10);
    std::vector<std::byte> unalignedP(sizeof(positions)+1),unalignedN(sizeof(normals)+1);std::memcpy(unalignedP.data()+1,positions,sizeof(positions));std::memcpy(unalignedN.data()+1,normals,sizeof(normals));
    assert(copyGamePalette(binding,3,reinterpret_cast<const float(*)[3][4]>(unalignedP.data()+1),reinterpret_cast<const float(*)[3][3]>(unalignedN.data()+1),palette));
    f::Data data;f::Buffer buffer;buffer.p[0]=positions;buffer.n[0]=normals;f::J3DModel model{&data,&buffer};assert(model.copyNativePalette(binding,palette));
    for(unsigned flags:{0x10u,0x100u,0x110u}){data.flags=flags;buffer.mMtxNum=2;buffer.mCurrentViewNo=1;model.accesses=0;assert(!model.copyNativePalette(binding,palette)&&palette.count==0&&model.accesses==0);}
    data.flags=0;buffer.mMtxNum=1;buffer.mCurrentViewNo=0;
    f::TestMatrix view{{0,-1,0,12},{1,0,0,13},{0,0,1,14}};
    f::Packet packet{&view};model.mShapePacket=&packet;
    data.flags=0x10;binding.material=1;binding.mapped=true;
    buffer.mpUserAnmMtx=positions;buffer.mpWeightEvlpMtx=nullptr;
    assert(!model.copyNativePalette(binding,palette)&&!palette.count);
    buffer.mpWeightEvlpMtx=positions+1;
    assert(model.copyNativePalette(binding,palette)&&palette.count==3);
    assert(palette.position[0][3]==-9&&palette.position[1][3]==33&&palette.position[2][3]==36);
    assert(palette.position[3][3]==11&&palette.position[6][3]==1);
    {
        auto& cache=dusk::pica::jointReuse;
        const auto compare=[&](const auto& b){
            Palette a=Palette::identity(),cached=a;
            cache.enabled=false;
            bool ok=model.copyNativePalette(b,a);
            cache.enabled=true;
            assert(ok==model.copyNativePalette(b,cached));
            assert(a.count==cached.count);
            if(ok){
                assert(!std::memcmp(a.position.data(),cached.position.data(),sizeof a.position));
                assert(!std::memcmp(a.normal.data(),cached.normal.data(),sizeof a.normal));
            }
        };
        cache.begin(true);
        auto trial=binding;
        f::u8 unscaled[3]{};buffer.mpScaleFlagArr=unscaled;
        for(unsigned i=0;i<256;++i){
            unscaled[i%3]=i/3%2;
            trial.sceneInputs=(i%3)?lightingInput:0;
            trial.independentNormals=i%2;
            trial.paletteCount=1+i%3;
            const float old=positions[0][0][3],before=view[1][3];
            compare(trial);compare(trial);
            positions[0][0][3]=float(i)-200;
            compare(trial);
            view[1][3]=-float(i);
            compare(trial);
            positions[0][0][3]=old;view[1][3]=before;
        }
        assert(cache.hits && cache.probes>cache.hits);
        cache.begin(false);buffer.mpScaleFlagArr=f::Buffer::scaled;
    }
    {
        // Exercise the real pose producer in all three modes. A weight
        // envelope and two ordinary draws are reordered by the binding.
        auto& lane=queued_normals::trial;
        auto staged=binding;
        staged.sceneInputs=lightingInput;
        staged.independentNormals=true;
        f::TestMatrix pose{};
        packet.base=&pose;
        unsigned seed=3713;
        const auto component=[&](){
            seed=1664525u*seed+1013904223u;
            return float(int(seed>>16)-32768)*0x1p-12f;
        };
        for(unsigned i=0;i<16384;++i){
            for(auto& row:pose)for(float& v:row)v=component();
            if(!(i%11))for(unsigned k=0;k<3;++k)pose[2][k]=pose[1][k];
            if(!(i%19))for(auto& row:pose)for(unsigned k=0;k<3;++k)row[k]*=0x1p-35f;
            if(!(i%23))for(auto& row:pose)for(unsigned k=0;k<3;++k)row[k]=-0.f;
            staged.paletteCount=1+i%3;
            Palette expected{},actual{};
            assert(model.copyNativePalette(staged,expected));
            for(unsigned mode:{2u,1u}){
                lane.mode=mode;
                queued_normals::Scope scope;
                assert(model.copyNativePalette(staged,actual)&&lane.source.selected);
                assert(queued_normals::reconstruct(actual,mode==2));
                assert(expected.count==actual.count);
                const auto bytes=expected.count*3*sizeof(Row);
                assert(!std::memcmp(expected.position.data(),actual.position.data(),bytes));
                assert(!std::memcmp(expected.normal.data(),actual.normal.data(),bytes));
            }
        }
        assert(lane.sink.verified==16384&&!lane.sink.different);
        assert(!lane.source.active&&!lane.source.selected);
        packet.base=&view;
        staged.paletteCount=2;
        staged.independentNormals=false;
        {queued_normals::Scope scope;assert(model.copyNativePalette(staged,palette)&&!lane.source.selected);}
        staged.independentNormals=true;
        staged.sceneInputs=0;
        {queued_normals::Scope scope;assert(model.copyNativePalette(staged,palette)&&!lane.source.selected&&palette.form!=NormalForm::rows);}
        staged.sceneInputs=lightingInput;
        // Nor a slot that leaves its normals to the vertex program.
        staged.posedNormals=true;
        {queued_normals::Scope scope;assert(model.copyNativePalette(staged,palette)&&!lane.source.selected&&palette.form!=NormalForm::rows);}
        staged.posedNormals=false;
        for(float x:{0x1p-70f,0x1p21f}){
            const float old=view[0][2];view[0][2]=x;
            Palette expected{};
            assert(model.copyNativePalette(staged,expected));
            {queued_normals::Scope scope;assert(model.copyNativePalette(staged,palette)&&!lane.source.selected);}
            assert(!std::memcmp(palette.normal.data(),expected.normal.data(),6*sizeof(Row)));
            view[0][2]=old;
        }
        assert(lane.source.fallback==2);
        lane={};
    }
#if defined(DUSK_TEST_SHAPE_MATERIAL)
    {
        // joint_table.hpp: every slot from the model's rows against the
        // ordinary producer, byte for byte and refusal for refusal: within
        // a painter call, across calls, with singular and tiny joints,
        // normals past the common rescale and a table that fills up.
        auto& table=dusk::pica::jointTable;
        std::vector<dusk::pica::JointTable::Entry> rows(64);
        assert(!table.active()&&!table.attach(nullptr,4)&&table.attach(rows.data(),unsigned(rows.size()))&&!table.attach(rows.data(),1));
        table.requested=true;
        f::TestMatrix pose{},joints[3]{};
        // Draw matrix 2 is the envelope (joints[1]); 1 and 3 are joints 0 and 2.
        buffer.mpUserAnmMtx=joints;buffer.mpWeightEvlpMtx=joints+1;
        f::u8 unscaled[3]{};buffer.mpScaleFlagArr=unscaled;
        packet.base=&pose;
        unsigned seed=90210;
        const auto component=[&](){
            seed=1664525u*seed+1013904223u;
            return float(int(seed>>16)-32768)*0x1p-12f;
        };
        auto staged=binding;
        unsigned refused=0;
        const auto same=[](const Palette& a,const Palette& b){
            const auto bytes=a.count*3*sizeof(Row);
            return a.count==b.count&&a.form==b.form&&!std::memcmp(a.position.data(),b.position.data(),bytes)&&
                   (a.form!=NormalForm::rows||!std::memcmp(a.normal.data(),b.normal.data(),bytes));
        };
        std::array<unsigned,3> forms{};
        const auto compare=[&](){
            Palette expected=Palette::identity(),actual=expected,checked=expected;
            table.mode=0;
            const bool ok=model.copyNativePalette(staged,expected);
            const unsigned line=f::g_j3dNativeRefusalLine;
            table.mode=1;
            assert(model.copyNativePalette(staged,actual)==ok);
            if(ok){assert(same(expected,actual));++forms[unsigned(actual.form)];}
            else{assert(!actual.count&&f::g_j3dNativeRefusalLine==line);++refused;}
            table.mode=2;
            assert(model.copyNativePalette(staged,checked)==ok);
            if(ok)assert(same(expected,checked));
            else assert(!checked.count&&f::g_j3dNativeRefusalLine==line);
        };
        for(unsigned i=0;i<16384;++i){
            for(auto& row:pose)for(float& v:row)v=component();
            for(auto& joint:joints)for(auto& row:joint)for(float& v:row)v=component();
            if(!(i%11))for(unsigned k=0;k<3;++k)joints[i%3][2][k]=joints[i%3][1][k];
            if(!(i%19))for(auto& row:pose)for(unsigned k=0;k<3;++k)row[k]*=0x1p-35f;
            if(!(i%23))for(auto& row:joints[2])for(unsigned k=0;k<3;++k)row[k]=-0.f;
            if(!(i%29))for(auto& row:pose)for(unsigned k=0;k<3;++k)row[k]*=0x1p-14f;
            // Products under 2^-62, cleaned to zero: a blended slot of such a
            // joint is singular and leaves the position rows to the next slot.
            if(!(i%13)){
                for(auto& row:pose)for(unsigned k=0;k<3;++k)row[k]*=0x1p-35f;
                for(auto& joint:joints)for(auto& row:joint)for(unsigned k=0;k<3;++k)row[k]*=0x1p-31f;
            }
            // Not finite: the draw's check refuses the slot, whose rows are
            // the ordinary way's until then (a NaN is never the largest).
            if(!(i%37))joints[i%3][i%2][i%4]=std::bit_cast<float>(i%5?0x7f800000u:0x7fc00000u);
            staged.sceneInputs=(i%4)?lightingInput:0;
            staged.independentNormals=(i/4)%2;
            staged.paletteCount=1+i%3;
            // Seven views of the model in a painter call, each asked twice.
            if(!(i%7)){++f::J3DModel::sNativePaintSerial;for(auto& x:unscaled)x=component()>0;}
            compare();compare();
            // The same joints for the other kinds of normal, from the same rows.
            staged.independentNormals=!staged.independentNormals;compare();
            staged.sceneInputs^=lightingInput;compare();
            // And left to the vertex program, up to sixteen matrices.
            const auto small=staged;
            staged.sceneInputs=lightingInput;staged.posedNormals=true;staged.paletteCount=1+i%16;
            for(unsigned k=0;k<16;++k)staged.palette[k]=std::uint16_t(1+(i/(k+1)+k)%3);
            compare();
            if(staged.paletteCount>8){ // Such a slot has no room for normal rows.
                staged.posedNormals=false;const auto before=refused;compare();assert(refused==before+1);
            }
            staged=small;
        }
        assert(forms[0]>10000&&forms[1]>5000&&forms[2]>5000);
        assert(!table.different&&table.verified&&refused&&table.large&&table.other&&!table.full);
        assert(table.handled&&table.composed&&table.composed<table.refs&&table.peak<=rows.size());
        // An eighth view of one model in a painter call finds no directory
        // row, and a model past the last row no rows: both the ordinary way.
        ++f::J3DModel::sNativePaintSerial;
        staged.sceneInputs=lightingInput;staged.independentNormals=true;staged.paletteCount=3;
        for(unsigned i=0;i<12;++i){pose[0][3]=float(i);compare();}
        assert(table.full&&!table.different);
        ++f::J3DModel::sNativePaintSerial;
        const unsigned full=table.full;
        data.count=65;staged.paletteCount=1;staged.palette[0]=1;
        compare();
        assert(table.full>full&&!table.different);
        data.count=3;
        // A joint rewritten inside a painter call is the one thing the rows
        // cannot see: mode 2 counts it and still returns the ordinary palette.
        ++f::J3DModel::sNativePaintSerial;
        compare();
        joints[0][1][3]+=1;
        Palette fresh=Palette::identity(),checked=fresh;
        table.mode=0;assert(model.copyNativePalette(staged,fresh));
        table.mode=2;assert(model.copyNativePalette(staged,checked)&&same(fresh,checked)&&table.different==1);
        table.mode=0;table.requested=false;table.pool=nullptr;table.capacity=0;
        // J3DShapeMtxConcatView::loadNrmMtx: the normals of a joint without a
        // scale of its own take the matrix as it is, with what its actor put
        // into the base; those of any other, of an envelope and of joints that
        // blend its inverse transpose.
        f::TestMatrix tall{{0,-1.5f,0,12},{1,0,0,13},{0,0,1,14}}; // 1.5 high, a quarter turn about Z.
        f::TestMatrix still[3]{};for(auto& joint:still)for(unsigned r=0;r<3;++r)joint[r][r]=1;
        packet.base=&tall;buffer.mpUserAnmMtx=still;buffer.mpWeightEvlpMtx=still+1;
        unscaled[0]=unscaled[1]=1;unscaled[2]=0;
        staged.paletteCount=3;staged.palette={1,2,3};staged.sceneInputs=lightingInput;staged.independentNormals=true;
        const auto toward=[&](unsigned slot,std::array<float,3> to){
            // Of a surface that looks along (1, 1, 1) before the actor's matrix.
            const Row* n=&fresh.normal[3*slot];float x=0;
            for(unsigned r=0;r<3;++r)x=std::max(x,std::fabs((n[r][0]+n[r][1]+n[r][2])*to[2]-(n[2][0]+n[2][1]+n[2][2])*to[r]));
            return x<1e-6f;
        };
        assert(model.copyNativePalette(staged,fresh)&&toward(0,{-1.5f,1,1})&&toward(1,{-1/1.5f,1,1})&&toward(2,{-1/1.5f,1,1}));
        staged.independentNormals=false;assert(model.copyNativePalette(staged,fresh)&&toward(0,{-1/1.5f,1,1}));
        staged.paletteCount=1;assert(model.copyNativePalette(staged,fresh)&&toward(0,{-1.5f,1,1}));
        buffer.mpScaleFlagArr=f::Buffer::scaled;
        buffer.mpUserAnmMtx=positions;buffer.mpWeightEvlpMtx=positions+1;
        packet.base=&view;
    }
#endif
    {
        auto zero=binding;zero.paletteCount=1;zero.palette[0]=1;zero.sceneInputs=lightingInput;
        f::TestMatrix collapsed{{0,0,0,1},{0,0,0,2},{0,0,0,3}};
        packet.base=&collapsed;
        assert(model.copyNativePalette(zero,palette)&&palette.count==1);
        assert(palette.normal[0]==Row{}&&palette.normal[1]==Row{}&&palette.normal[2]==Row{});
        zero.paletteCount=2;assert(!model.copyNativePalette(zero,palette));
        zero.independentNormals=true;
        assert(model.copyNativePalette(zero,palette)&&palette.count==2&&palette.form==NormalForm::rows);
        zero.posedNormals=true; // Flat: no side, the vertex program's own question.
        assert(model.copyNativePalette(zero,palette)&&palette.count==2&&palette.form==NormalForm::posed);
        zero.independentNormals=zero.posedNormals=false;
        zero.paletteCount=1;collapsed[0][0]=collapsed[1][1]=1;
        assert(model.copyNativePalette(zero,palette)&&palette.normal[2][2]==1);
        collapsed[0][0]=-1;
        assert(model.copyNativePalette(zero,palette)&&palette.normal[2][2]==-1);
        // One turned matrix among sixteen is enough for the mirrored form.
        zero.posedNormals=true;zero.paletteCount=16;for(unsigned k=0;k<16;++k)zero.palette[k]=2;
        {f::TestMatrix turned{{1,0,0,0},{0,1,0,0},{0,0,-1,0}},plain{{1,0,0,0},{0,1,0,0},{0,0,1,0}},*own=buffer.mpWeightEvlpMtx;
         packet.base=&plain;buffer.mpWeightEvlpMtx=&plain;assert(model.copyNativePalette(zero,palette)&&palette.count==16&&palette.form==NormalForm::posed);
         buffer.mpWeightEvlpMtx=&turned;zero.palette[0]=zero.palette[15]=1;assert(model.copyNativePalette(zero,palette)&&palette.form==NormalForm::mirrored);
         for(unsigned k=1;k<15;++k)zero.palette[k]=1;
         assert(model.copyNativePalette(zero,palette)&&palette.form==NormalForm::posed);zero.palette[15]=2;assert(model.copyNativePalette(zero,palette)&&palette.form==NormalForm::mirrored);
         buffer.mpWeightEvlpMtx=own;packet.base=&collapsed;}
        zero.posedNormals=false;zero.paletteCount=1;zero.palette[0]=1;
        collapsed[0][0]=collapsed[1][1]=collapsed[2][2]=1.e-4f;
        assert(model.copyNativePalette(zero,palette)&&palette.normal[0][0]>.99f);
        collapsed[0][0]=std::numeric_limits<float>::infinity();
        // Copied as is; the draw's single check (validateUniforms) refuses it.
        assert(!model.copyNativePalette(zero,palette)||!dusk::pica::validPalette(palette));
        packet.base=&view;
    }
    {
        // A ConcatView billboard shape (J3DShapeMtxBBoardConcatView, the
        // lantern glow and glow spheres): view * joint, then J3DCalcBBoardMtx
        // (column lengths on the diagonal, translation kept) and the normal
        // matrix diag(1/x, 1/y, 1/z) of that diagonal.
        f::TestMatrix scaled[1]{{{2,0,0,1},{0,2,0,2},{0,0,.5f,3}}};
        buffer.mpUserAnmMtx=scaled;data.billboard=true;data.material.shapeMtx.type=0x534d4242u; // 'SMBB'
        auto one=binding;one.paletteCount=1;one.palette[0]=1;one.sceneInputs=lightingInput;
        assert(model.copyNativePalette(one,palette)&&palette.count==1&&dusk::pica::validPalette(palette));
        assert(palette.position[0]==(Row{2,0,0,10})&&palette.position[1]==(Row{0,2,0,14})&&palette.position[2]==(Row{0,0,.5f,17}));
        assert(palette.normal[0]==(Row{.5f,0,0,0})&&palette.normal[1]==(Row{0,.5f,0,0})&&palette.normal[2]==(Row{0,0,2,0}));
        // Its normals are its own: rows whatever the slot says, eight at most.
        one.posedNormals=true;assert(model.copyNativePalette(one,palette)&&palette.form==NormalForm::rows&&palette.normal[2]==(Row{0,0,2,0}));
        {auto nine=one;nine.paletteCount=9;for(auto& id:nine.palette)id=1;assert(!model.copyNativePalette(nine,palette)&&!palette.count);}
        one.posedNormals=false;
        one.sceneInputs=0;
        assert(model.copyNativePalette(one,palette)&&palette.normal[0]==(Row{1,0,0,0})&&palette.normal[2]==(Row{0,0,1,0}));
        // A plain shape of a billboard model keeps the composed rotation.
        data.material.shapeMtx.type=0x534d4356u;
        assert(model.copyNativePalette(one,palette)&&palette.position[0]==(Row{0,-2,0,10})&&palette.position[1]==(Row{2,0,0,14}));
        // Not converted: a Y billboard ('SMYB'), a billboard on a mode 2
        // (mInternalView) packet base, a lit axis scaled to zero.
        data.material.shapeMtx.type=0x534d5942u;assert(!model.copyNativePalette(one,palette)&&!palette.count);
        data.material.shapeMtx.type=0x534d4242u;model.flags=2;assert(!model.copyNativePalette(one,palette));model.flags=0;
        scaled[0][2][2]=0;one.sceneInputs=lightingInput;assert(!model.copyNativePalette(one,palette));
#if defined(DUSK_TEST_SHAPE_MATERIAL)
        auto& trial=billboard_axis::trial;
        trial.requested=trial.enabled=true;
        assert(!model.copyNativePalette(one,palette));
        auto axial=vertices();
        assert(billboard_axis::proven(std::as_bytes(std::span(axial))));
        axial[2].normal[0]=.25f;
        assert(!billboard_axis::proven(std::as_bytes(std::span(axial))));
        axial[2].normal={};
        assert(!billboard_axis::proven(std::as_bytes(std::span(axial))));
        one.axialNormals=true;
        assert(model.copyNativePalette(one,palette)&&validPalette(palette));
        assert(palette.normal[2]==(Row{0,0,1,0})&&palette.position[2]==(Row{0,0,0,17}));
        assert(trial.collapsed==2&&trial.used==1);
        trial={};
#endif
        one.sceneInputs=0;assert(model.copyNativePalette(one,palette)&&palette.position[2]==(Row{0,0,0,17}));
        buffer.mpUserAnmMtx=positions;data.billboard=false;data.material.shapeMtx.type=0x534d4356u;
    }
    data.flags=0x110;assert(!model.copyNativePalette(binding,palette));
    data.flags=0;model.mShapePacket=nullptr;
    // Billboard draw matrices are already turned to the camera; a ConcatView
    // billboard without its shape packet is refused.
    data.billboard=true;assert(model.copyNativePalette(binding,palette));
    data.flags=0x10;assert(!model.copyNativePalette(binding,palette));data.flags=0;data.billboard=false;
    // A blend-shape face passes: its vertices travel with each of its shapes.
    model.mDeformData=&data;assert(model.copyNativePalette(binding,palette));model.mDeformData=nullptr;
    for(auto field:{&model.mSkinDeform,&model.mVtxColorCalc,&model.mUnkCalc1,&model.mUnkCalc2}){*field=&data;assert(!model.copyNativePalette(binding,palette));*field=nullptr;}
    for(unsigned flags:{4u,8u,12u}){model.flags=flags;assert(!model.copyNativePalette(binding,palette));}model.flags=0;
    for(unsigned flags:{1u,3u}){model.flags=flags;model.accesses=0;assert(!model.copyNativePalette(binding,palette)&&model.accesses==0);}
    model.flags=2;assert(model.copyNativePalette(binding,palette));model.flags=0;
    auto invalid=binding;invalid.palette[1]=4;assert(!copyGamePalette(invalid,3,positions,normals,palette)&&palette.count==0);
    invalid=binding;invalid.paletteCount=9;assert(!copyGamePalette(invalid,3,positions,normals,palette));
    // Without normal matrices up to sixteen, and the form says whether one is mirrored.
    for(unsigned count=1;count<=17;++count){
        invalid=binding;invalid.paletteCount=count;for(unsigned k=0;k<16;++k)invalid.palette[k]=std::uint16_t(1+k%3);
        assert(copyGamePalette(invalid,3,positions,nullptr,palette)==(count<17));
        if(count==17){assert(!palette.count);break;}
        assert(palette.count==count&&palette.form==NormalForm::posed);
        for(unsigned k=0;k<count;++k)assert(palette.position[3*k][3]==float(10*(k%3))&&palette.position[3*k+2][3]==float(10*(k%3)+2));
        positions[2][1][1]=-1;assert(copyGamePalette(invalid,3,positions,nullptr,palette)&&palette.form==(count<3?NormalForm::posed:NormalForm::mirrored));positions[2][1][1]=1;
        // The game's own draw arrays: with its normal matrices while they fit.
        assert(model.copyNativePalette(invalid,palette)&&palette.count==count&&palette.form==(count<=8?NormalForm::rows:NormalForm::posed));
    }
    assert(!copyGamePalette(binding,0,positions,normals,palette)&&!copyGamePalette(binding,3,nullptr,normals,palette));
    for(unsigned bits:{0x7f800001u,0x7fc00000u,0x7f800000u}){positions[0][0][0]=std::bit_cast<float>(bits);assert(!model.copyNativePalette(binding,palette)||!dusk::pica::validPalette(palette));}
    // Under the smallest PICA float24 (2^-62): flushed to zero, as the GPU reads it.
    positions[0][0][0]=std::bit_cast<float>(1u);assert(model.copyNativePalette(binding,palette)&&dusk::pica::validPalette(palette));positions[0][0][0]=1;
    // Normal rows past the 256 bound: one shared power-of-two scale (the
    // programs normalize the posed normal), direction kept.
    normals[0][0][0]=257;assert(model.copyNativePalette(binding,palette)&&dusk::pica::validPalette(palette));normals[0][0][0]=1;
    assert(model.copyNativePalette(binding,palette));
    std::printf("PASS %u independent SHA256 source identities; actual game archive capture before mutation and actual J3DModel palette copy with weighted/native IDs, unaligned input, numeric guards (at the draw's single check) and unsupported-mode guards (host)\n",hashes);
}
void nativeGameAssets(const char* root){
    const std::filesystem::path directory(root);auto bytes=readFile((directory/"97.source").c_str());SourceIdentity source;assert(identifySource(std::as_bytes(std::span(bytes)),source));
    auto packed=readFile((directory/(sourceKey(source)+".dna")).c_str());AssetPack pack;assert(AssetPack::open(std::as_bytes(std::span(packed)),source,pack)==PackError::none&&pack.plan.size()==3&&pack.shapes[0]==5&&pack.shapes[1]==5&&pack.shapes[2]==8);
    unsigned rejects=0;
    for(unsigned size=0;size<128;++size){assert(AssetPack::open(std::as_bytes(std::span(packed)).first(size),source,pack)!=PackError::none&&pack.plan.size()==0);++rejects;}
    const auto put=[](std::vector<char>& b,unsigned at,unsigned value){for(unsigned n=0;n<4;++n)b[at+n]=char(value>>(8*n));};
    const auto repair=[&](std::vector<char>& b){put(b,124,crc32(std::as_bytes(std::span(b)).first(124),std::as_bytes(std::span(b)).subspan(128)));};
    const auto reject=[&](std::vector<char> b,bool recalc=true){if(recalc)repair(b);assert(AssetPack::open(std::as_bytes(std::span(b)),source,pack)!=PackError::none&&pack.plan.size()==0);++rejects;};
    for(unsigned at:{0u,8u,12u,16u,20u,24u,55u,56u,60u,64u,68u,72u,76u,80u,84u,88u,92u,100u,123u}){auto b=packed;b[at]^=1;reject(b);}
    {auto b=packed;put(b,96,2);reject(b);}
    {auto b=packed;b.back()^=1;reject(b,false);}
    {auto b=packed;put(b,56,0xfffffff0u);reject(b);}
    {auto b=packed;put(b,60,0xffffffffu);reject(b);}
    const auto get=[](const std::vector<char>& b,unsigned at){unsigned v=0;for(unsigned n=0;n<4;++n)v|=unsigned(static_cast<unsigned char>(b[at+n]))<<(8*n);return v;};
    {auto b=packed;put(b,get(b,88),4096);reject(b);}
    for(unsigned table:{56u,64u,72u,80u}){auto b=packed;const unsigned at=get(b,table);b[at]^=1;reject(b);}
    SourceIdentity wrong=source;wrong.sha256[0]^=1;assert(AssetPack::open(std::as_bytes(std::span(packed)),wrong,pack)!=PackError::none);
    auto r=std::make_unique<Renderer>();auto d=std::make_unique<GameDraw>();auto store=std::make_unique<GameAssets>();assert(r->initialize({})&&d->initialize(*r)&&store->initialize(*r,*d,root));
    store->retainModels=false; // The cases below check the unload-on-last-forget contract; kept models last.
    struct Context{GameAssets* assets{};bool reenter{},fail{};unsigned calls{};};Context context{store.get()};
    GameSourceProducer producer=+[](const void* instance,const UniformBinding& binding,DrawUniforms& u,void* user) noexcept {
        auto& c=*static_cast<Context*>(user);++c.calls;if(c.reenter)assert(!c.assets->forget(instance));
        if(c.fail&&binding.material==29)return false;
        u=uniforms();u.palette.count=binding.paletteCount;u.material.suppliedMask=1;u.material.colors[0]=0x12345678;return true;
    };
    int a{},b{},c{};const auto allocated=nativeMock::allocationCalls;
    assert(!store->bind(&a,source,producer,&context,orderingInput)&&store->error()==GameAssetError::inputs&&nativeMock::allocationCalls==allocated&&store->empty());
    const auto tls=nativeMock::tls;int other{};nativeMock::tls=&other;assert(!store->bind(&a,source,producer,&context,63)&&store->error()==GameAssetError::owner);nativeMock::tls=tls;
    assert(!store->bind(&a,wrong,producer,&context,63)&&store->error()==GameAssetError::missing);
    const auto path=directory/(sourceKey(source)+".dna");
    {auto bad=packed;bad.back()^=1;saveBytes(path,bad);assert(!store->bind(&a,source,producer,&context,63)&&store->error()==GameAssetError::pack&&nativeMock::allocationCalls==allocated);saveBytes(path,packed);}
    {auto external=packed;put(external,96,1);repair(external);saveBytes(path,external);assert(!store->bind(&a,source,producer,&context,63)&&store->error()==GameAssetError::textureContext&&nativeMock::allocationCalls==allocated&&store->empty());saveBytes(path,packed);}
    nativeMock::failAllocationAt=nativeMock::allocationCalls+1;assert(!store->bind(&a,source,producer,&context,63)&&store->error()==GameAssetError::backend&&store->empty());nativeMock::failAllocationAt=0;
    // Memory refused in this picture: later fresh loads of the same picture
    // are refused before the .dna is read; the next picture tries again.
    {const auto before=nativeMock::allocationCalls;assert(!store->bind(&a,source,producer,&context,63)&&store->error()==GameAssetError::budget&&
        store->memoryRefusals==1&&nativeMock::allocationCalls==before&&store->empty());}
    store->advance();
    assert(store->bind(&a,source,producer,&context,63)&&store->residentAssets()==1&&store->metadataBytes()>0&&store->metadataBytes()<=256u<<10);
    const auto resident=nativeMock::allocationCalls;assert(std::filesystem::remove(path));
    assert(store->bind(&b,source,producer,&context,63)&&nativeMock::allocationCalls==resident&&store->residentAssets()==1);saveBytes(path,packed);
    assert(!store->bind(&a,wrong,producer,&context,63));FogParameters fog;assert(!store->bind(&c,source,producer,&context,63,&fog)&&store->error()==GameAssetError::inputs);
    C3D_RenderTarget surface{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));
    context.reenter=true;auto result=d->draw(&a,5);assert(!result&&!result.submitted&&store->residentAssets()==1);context.reenter=false;
    result=d->draw(&a,5);assert(result&&result.submitted==2);result=d->draw(&b,8);assert(result&&result.submitted==1&&nativeMock::allocationCalls==resident);
    assert(store->bind(&c,source,producer,&context,63)&&nativeMock::allocationCalls==resident);assert(store->forget(&c));
    // An unseen model may arrive after a draw. Neither failure nor success
    // may mutate prior resources or leave general allocation enabled.
    {
        auto other=packed;
        std::memcpy(other.data()+24,wrong.sha256.data(),32);repair(other);
        const auto otherPath=directory/(sourceKey(wrong)+".dna");saveBytes(otherPath,other);
        const auto firstBytes=r->statistics().meshBytes;
        nativeMock::failAllocationAt=nativeMock::allocationCalls+1;
        assert(!store->bind(&c,wrong,producer,&context,63)&&store->error()==GameAssetError::backend);
        nativeMock::failAllocationAt=0;
        assert(!r->createMaterial(Material::vertexColor())&&r->error()==Error::protocol);
        store->advance(); // memory refused in a picture comes back at the next one
        assert(store->bind(&c,wrong,producer,&context,63)&&store->residentAssets()==2);
        assert(!r->createMaterial(Material::vertexColor())&&r->error()==Error::protocol);
        assert(d->draw(&c,5).submitted==2&&d->draw(&a,5).submitted==2);
        const auto both=r->statistics().meshBytes;assert(both==2*firstBytes);
        assert(store->forget(&c)&&r->statistics().meshBytes==both);
        assert(d->draw(&b,8).submitted==1&&std::filesystem::remove(otherPath));
    }
    assert(!d->draw(&a,999));assert(store->forget(&a)&&!store->empty()&&store->residentAssets()==1);assert(store->forget(&b)&&store->empty()&&d->empty());
    const auto retired=r->statistics().meshBytes;assert(retired);assert(d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface)&&r->statistics().meshBytes==0);assert(d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    std::array<int,513> instances{};
#if defined(DUSK_TEST_SHAPE_MATERIAL)
    auto& hints=instance_hints::trial;
    hints={};hints.requested=true;hints.mode=2;
#endif
    for(unsigned n=0;n<512;++n)assert(store->bind(&instances[n],source,producer,&context,63));
#if defined(DUSK_TEST_SHAPE_MATERIAL)
    assert(store->forget(nullptr)&&!store->bound(nullptr));
    for(unsigned n=512;n>0;--n)assert(store->bound(&instances[n-1]));
    assert(hints.checked>=512&&hints.hits>500&&hints.hits<=hints.checked&&hints.skipped>hints.checked&&!hints.wrong);
    hints.mode=1;
    for(unsigned n=0;n<512;++n){
        const unsigned i=(n*37)&511;
        assert(store->bound(&instances[i]));
        assert(store->bind(&instances[i],source,producer,&context,63));
        assert(!store->bind(&instances[i],wrong,producer,&context,63)&&store->error()==GameAssetError::identity);
    }
    assert(hints.hits>hints.checked&&!hints.wrong);
    for(unsigned i=1;i<512;i+=3){
        assert(store->forget(&instances[i])&&!store->bound(&instances[i]));
        assert(store->bind(&instances[512],source,producer,&context,63));
        assert(!store->bound(&instances[i])&&store->forget(&instances[512]));
        assert(store->bind(&instances[i],source,producer,&context,63));
    }
    hints={};
#endif
    assert(!store->bind(&instances[512],source,producer,&context,63)&&store->error()==GameAssetError::budget);
    // Shutdown without an intervening room transition. All instances
    // touched this frame share the same model and retire it exactly once.
    assert(!store->evictIdle(1));
    assert(store->evictIdle(0)==512 && store->empty() && d->empty());
    assert(!store->evictIdle(0));
    std::array<SourceIdentity,257> sources{};
    // Up to 256 resident assets; this small renderer's own handle budget
    // (materials, meshes) refuses first, as a budget error, well past 48.
    bool stopped=false;
    for(unsigned n=0;n<257&&!stopped;++n){auto changed=bytes;changed.back()=char(n+1);changed[changed.size()-2]=char((n+1)>>8);assert(identifySource(std::as_bytes(std::span(changed)),sources[n]));auto copy=packed;
        std::memcpy(copy.data()+24,sources[n].sha256.data(),32);repair(copy);saveBytes(directory/(sourceKey(sources[n])+".dna"),copy);
        const bool loaded=store->bind(&instances[n],sources[n],producer,&context,63);
        if(loaded)assert(n<256&&store->residentAssets()==n+1&&store->metadataBytes()<=2u<<20);
        else{assert(n>=48&&(store->error()==GameAssetError::budget||(store->error()==GameAssetError::backend&&store->admissionError()==Error::budget)));stopped=true;}
    }
    assert(stopped);
    for(unsigned n=0;n<257;++n)assert(store->forget(&instances[n]));assert(store->empty()&&d->empty());
    {   // Kept models: the last forget leaves a small model loaded, a new bind
        // takes it back without loading, dropRetained unloads it.
        store->retainModels=true;
        store->advance(); // the budget refusal above holds fresh loads for this picture
        // Retire the 48 forgotten models: their handles come back after a completed frame.
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));assert(d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        assert(store->bind(&instances[0],source,producer,&context,63)&&store->residentAssets()==1);
        assert(store->forget(&instances[0])&&!store->empty()&&store->residentAssets()==1&&store->retainedCount()==1&&d->empty());
        const auto kept=nativeMock::allocationCalls;
        assert(store->bind(&instances[1],source,producer,&context,63)&&nativeMock::allocationCalls==kept&&store->retainedCount()==0&&store->retainedHits==1);
        assert(store->forget(&instances[1])&&store->retainedCount()==1);
        assert(store->dropRetained()==1&&store->empty()&&store->retainedCount()==0);
        // A kept model that a bind cannot take (other inputs) is unloaded first.
        assert(store->bind(&instances[0],source,producer,&context,63)&&store->forget(&instances[0])&&store->retainedCount()==1);
        assert(!store->bind(&instances[2],source,producer,&context,orderingInput)&&store->error()==GameAssetError::inputs);
        assert(store->retainedCount()==0&&store->empty());
        store->retainModels=false;
    }
    {   // Reservations hold no live actor and cannot authorize a later bind
        // with incomplete inputs. Prepare retains the full identity check.
        store->advance();
        assert(!store->prepare(source,0)&&!store->prepare(source,unsigned(packed.size()-1)));
        assert(!store->prepare(source,EntranceModels::budget+1)&&store->empty()&&d->empty());
        nativeMock::tls=&other;assert(!store->prepare(source,unsigned(packed.size()))&&
            store->error()==GameAssetError::owner);nativeMock::tls=tls;
        const auto limit=unsigned(packed.size());
        assert(store->prepare(source,limit)&&store->retainedCount()==1&&store->residentAssets()==1);
        assert(store->instanceCount()==0&&d->empty());
        const auto saved=nativeMock::allocationCalls;
        assert(store->prepare(source,limit)&&nativeMock::allocationCalls==saved);
        assert(store->bind(&a,source,producer,&context,63)&&nativeMock::allocationCalls==saved);
        assert(store->instanceCount()==1&&!store->retainedCount());
        assert(store->forget(&a)&&store->empty()&&d->empty());
        assert(store->prepare(source,limit)&&store->dropRetained()==1&&store->empty());
        assert(store->prepare(source,limit)&&!store->bind(&a,source,producer,&context,orderingInput));
        assert(store->error()==GameAssetError::inputs&&store->empty()&&d->empty());
    }
    {   // Four slots of one model (test_native_engine.py): the second draws
        // the first one's material posed by other matrices, the third reads
        // another texture coordinate. The loader marks the second, and only
        // a queued shape asks the producer for its matrices alone.
        const auto twinBytes=readFile((directory/"128.source").c_str());SourceIdentity twin;assert(identifySource(std::as_bytes(std::span(twinBytes)),twin));
        struct Slots{unsigned calls{};std::array<bool,8> marked{},alone{};} slots;
        const GameSourceProducer noted=+[](const void*,const UniformBinding& binding,DrawUniforms& u,void* user) noexcept {
            auto& s=*static_cast<Slots*>(user);s.marked[s.calls]=binding.repeats;s.alone[s.calls++]=matricesOnly;
            if(matricesOnly)u.palette=Palette::identity();
            else{u=uniforms();u.material.suppliedMask=binding.parameterColors;}
            u.palette.count=binding.paletteCount;return true;
        };
        assert(store->bind(&a,twin,noted,&slots,63));
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));
        const std::array<bool,8> none{},second{false,true};
        assert(d->draw(&a,5).submitted==3&&slots.calls==3&&slots.marked==second&&slots.alone==none);
        slots={};
        std::vector<std::uint32_t> record((sizeof(QueuedDraw)+4*packed::maxBytes)/4);std::size_t size=0;unsigned cursor=0;bool more=true;
        assert(d->prepareQueued(&a,5,reinterpret_cast<std::byte*>(record.data()),record.size()*4,size,cursor,more)==GameDraw::Prepared::ready);
        assert(size&&cursor==3&&!more&&slots.calls==3&&slots.marked==second&&slots.alone==second);
        assert(d->runQueued(record.data(),size,&surface).submitted==3);
        assert(store->forget(&a)&&store->empty()&&d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    }
    {   // A bank of plan version 4 (test_native_engine.py): sixteen matrices in
        // one part, two matrices with few and with many indices, one matrix.
        // The loader marks the slots whose normal rows cost more than the
        // vertex program's cofactors, and those with no room for them. Never
        // one whose vertices blend several matrices (the bank above).
        const auto wideBytes=readFile((directory/"1024.source").c_str());SourceIdentity wide;assert(identifySource(std::as_bytes(std::span(wideBytes)),wide));
        struct Seen{unsigned calls{};std::array<UniformBinding,8> slots{};} seen;
        const GameSourceProducer noted=+[](const void*,const UniformBinding& binding,DrawUniforms& u,void* user) noexcept {
            auto& s=*static_cast<Seen*>(user);s.slots[s.calls++]=binding;
            u=uniforms();u.lit=true;u.palette=Palette::identity();u.palette.count=binding.paletteCount;
            u.palette.form=binding.posedNormals?NormalForm::posed:NormalForm::rows;return true;
        };
        assert(store->bind(&a,wide,noted,&seen,63)&&store->bind(&b,source,noted,&seen,63));
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));
        assert(d->draw(&a,5).submitted==4&&seen.calls==4);
        for(auto [slot,count,posed]:{std::array{0u,16u,1u},std::array{1u,2u,1u},std::array{2u,2u,0u},std::array{3u,1u,0u}}){
            const auto& s=seen.slots[slot];assert(s.paletteCount==count&&s.independentNormals&&s.posedNormals==bool(posed));
            for(unsigned k=0;k<16;++k)assert(s.palette[k]==(k<count?100+k:0));
        }
        std::vector<std::uint32_t> record((sizeof(QueuedDraw)+4*packed::maxBytes)/4);std::size_t size=0;unsigned cursor=0;bool more=true;
        assert(d->prepareQueued(&a,5,reinterpret_cast<std::byte*>(record.data()),record.size()*4,size,cursor,more)==GameDraw::Prepared::ready);
        assert(d->runQueued(record.data(),size,&surface).submitted==4);
        seen={};assert(!d->draw(&b,5)&&seen.calls&&seen.slots[0].paletteCount==3&&!seen.slots[0].independentNormals&&!seen.slots[0].posedNormals); // No colours: refused.
        assert(store->forget(&a)&&store->forget(&b)&&store->empty()&&d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
        std::puts("PASS a model of sixteen matrices a draw: its slots, which of them leave their normals to the vertex program, drawn directly and from the queue");
    }
    {   // Joints without a place: a parent of size zero leaves its children
        // none (contracts.hpp mendPalette). The model is drawn as if the game
        // had made them points itself, directly and from the queue. A part
        // that hangs on such a joint alone is out of sight; a model without
        // any sound joint is left out. A number too small for the PICA is zero
        // (settleUniforms), and its joint keeps its place.
        const auto wideBytes=readFile((directory/"1024.source").c_str());SourceIdentity wide;assert(identifySource(std::as_bytes(std::span(wideBytes)),wide));
        struct Pose{unsigned lost{},small{};bool byHand{};} pose;
        const GameSourceProducer posed=+[](const void*,const UniformBinding& binding,DrawUniforms& u,void* user) noexcept {
            const auto& pose=*static_cast<const Pose*>(user);const unsigned count=binding.paletteCount;
            u=uniforms();u.lit=true;u.palette=Palette::identity();u.palette.count=count;
            u.palette.form=binding.posedNormals?NormalForm::posed:NormalForm::rows;
            for(unsigned n=0;n<count;++n)for(unsigned r=0;r<3;++r)u.palette.position[3*n+r][3]=float(16*n+r+1);
            unsigned near=0;while(near<count&&pose.lost>>near&1)++near;
            const bool none=near==count;
            for(unsigned n=0;n<count;++n){
                if(!(pose.lost>>n&1)){near=n;continue;}
                for(unsigned r=0;r<3;++r){
                    Row& row=u.palette.position[3*n+r];
                    if(!pose.byHand)row[n%4]=n&1?NAN:0x1p21f;
                    else if(none)row={0,0,0,r==2?1024.f:0.f};
                    else{row={0,0,0,float(16*near+r+1)};row[r]=0x1p-12f;}
                }
            }
            if(!pose.byHand){
                for(unsigned n=0;n<count;++n)if((pose.small&~pose.lost)>>n&1)u.palette.position[3*n+n%3][(n+1)%3]=n&1?-0x1p-63f:0x1p-120f;
                if(pose.small)u.viewProjection[1][0]=0x1p-70f;
            }
            return true;
        };
        assert(store->bind(&a,wide,posed,&pose,63));
        const auto drawnWith=[&](unsigned lost,unsigned small,bool byHand,bool queued){
            pose={lost,small,byHand};nativeMock::uniforms.fill({});
            const auto before=nativeMock::draws;
            assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));
            Submission result;
            if(queued){
                std::vector<std::uint32_t> record((sizeof(QueuedDraw)+4*packed::maxBytes)/4);std::size_t size=0;unsigned cursor=0;bool more=true;
                assert(d->prepareQueued(&a,5,reinterpret_cast<std::byte*>(record.data()),record.size()*4,size,cursor,more)==GameDraw::Prepared::ready);
                result=d->runQueued(record.data(),size,&surface);
            }else result=d->draw(&a,5);
            assert(d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
            std::array<std::array<float,4>,3*paletteSize+4> rows;std::copy_n(nativeMock::uniforms.begin(),rows.size(),rows.begin()); // The projection's too.
            return std::tuple{result.submitted,result.error,nativeMock::draws-before,rows};
        };
        for(bool queued:{false,true})for(unsigned lost:{0u,1u<<3|1u<<4|1u<<15,1u<<0,1u<<1|1u<<7,0xfffeu,0xffffu>>1}){
            const auto wanted=drawnWith(lost,0,true,queued);
            for(unsigned small:{0u,1u,1u<<15,0xffffu}){
                static unsigned told;told=0;const auto say=game::logLine;game::logLine=+[](const char*){++told;};
                const auto mended=drawnWith(lost,small,false,queued);game::logLine=say;
                assert(std::get<0>(mended)==4&&std::get<1>(mended)==Error::none&&mended==wanted&&(lost||!told)); // The log names joints without a place alone.
            }
        }
        for(bool queued:{false,true})for(unsigned small:{0u,1u}){
            const auto left=drawnWith(0xffff,small,false,queued);assert(!std::get<0>(left)&&std::get<1>(left)==Error::invalidAsset&&!std::get<2>(left));
        }
        assert(store->forget(&a)&&store->empty());
        std::puts("PASS joints without a place are points at the joint before them and numbers under 2^-62 are zero, directly and from the queue; a model without a sound joint is left out");
    }
    assert(r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::puts("PASS slots that repeat the one before them: found at load, posed alone in a queued shape, whole in a direct draw");
    std::printf("PASS native asset envelope: %u malformed/truncated cases, source match, pre-upload input rejection, main-thread ownership, allocation rollback, shared resident instances, copied metadata, reentry refusal, 512-instance/256-asset budgets and completion-dependent retirement (SDK substitutes)\n",rejects);
}
}
