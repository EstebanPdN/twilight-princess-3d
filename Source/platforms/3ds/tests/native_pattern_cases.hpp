#pragma once
#include "native_game_assets_cases.hpp"
#include "native_game_source_fixture.hpp"
namespace {
// The game's producer (J3DModel.cpp) sends the number of the model entered:
// neither the shared material's, nor that of a model posed in its place. Runs
// under nativeCameraFrame's camera.
void nativePatternNumbers(){
    namespace s=nativeSourceFixture;s::Data data;s::Buffer buffer;
    float positions[3][3][4]{},normals[3][3][3]{};buffer.p[0]=positions;buffer.n[0]=normals;
    s::J3DModel first{&data,&buffer},second{&data,&buffer};
    UniformBinding binding{1,1,3,{1,2,3}};binding.mapped=true;
    const auto sent=[&](const void* instance,s::J3DNativeLooseShape* loose=nullptr){
        DrawUniforms out;assert(s::nativeGameParameters(instance,binding,out,loose));return unsigned(out.material.pattern);
    };
    data.material.texNo[0]=40;binding.pattern=15; // Number 14 at rest, 40 left by a pattern in the shared material.
    first.getMatPacket(0)->mNativePattern=18;second.getMatPacket(0)->mNativePattern=20;
    assert(sent(&first)==18&&sent(&second)==20&&sent(&first)==18);
    posedInstance=&second;assert(sent(&first)==18);posedInstance=nullptr;
    s::j3dNativeValues.share(first.getMatPacket(0),second.getMatPacket(0));assert(sent(&second)==18); // A batch drawn model by model.
    first.getMatPacket(0)->mNativePattern=15;assert(!sent(&first)); // At rest nothing travels.
    first.getMatPacket(0)->mNativePattern=0;assert(!sent(&first));
    first.getMatPacket(0)->mNativePattern=300;assert(sent(&first)==255); // No bank lists it: drawn at rest and counted.
    s::J3DNativeLooseShape loose{};loose.data=&data;for(unsigned i=0;i<3;++i)loose.viewModel[i][i]=1;
    assert(!sent(&data,&loose));loose.pattern=19;assert(sent(&data,&loose)==19);
    binding.pattern=0;first.getMatPacket(0)->mNativePattern=18;assert(!sent(&first)&&!sent(&data,&loose)); // No choices in its bank.
    std::puts("PASS texture pattern numbers: each model's own from the game's producer, two models of one data, a posed member of a batch, a loose shape");
}
// A bank with a pattern map (native/PATTERN_MAP_FORMAT.md, compiled by
// test_native_engine.py): materials 23 (unit 0) and 53 (unit 1) show number 0
// of the table at rest and a pattern can bring 1 and 4; 29 has no texture.
// Shape 5 draws 23 and 53, shape 8 draws 29. An instance is the number + 1 its
// own list would load. "64.old" is the same bank without the map.
struct PatternAsked {std::array<std::uint8_t,3> rest{};};
bool patternProducer(const void* instance,const UniformBinding& binding,DrawUniforms& u,void* user) noexcept {
    static_cast<PatternAsked*>(user)->rest[binding.material==23?0:binding.material==53?1:2]=binding.pattern;
    // In place, as the game's producer: a copied record would bring its padding into the queue.
    for(unsigned i=0;i<4;++i)u.viewProjection[i][i]=1;
    u.palette=Palette::identity();u.palette.count=binding.paletteCount;u.material.suppliedMask=1;u.material.colors[0]=0x12345678;
    // As nativeGameParameters (J3DModel.cpp), but also where the bank has no map.
    const unsigned shown=*static_cast<const unsigned*>(instance);
    if(shown&&shown!=binding.pattern)u.material.pattern=std::uint8_t(shown);
    return true;
}
// Image N of the fixture starts with the byte N-1.
unsigned patternImage(const nativeMock::DrawRecord& draw,unsigned unit){return 1u+*static_cast<const unsigned char*>(draw.images[unit]);}
void nativePatterns(const char* root){
    const std::filesystem::path directory(root);
    auto bytes=readFile((directory/"64.source").c_str());SourceIdentity source;assert(identifySource(std::as_bytes(std::span(bytes)),source));
    const auto path=directory/(sourceKey(source)+".dna");
    const auto patterned=readFile(path.c_str()),old=readFile((directory/"64.old").c_str());
    unsigned refused=0;
    {   // The reader: every rule of the format, each case with a right checksum.
        const auto word=[](const std::vector<char>& b,unsigned at){unsigned v;std::memcpy(&v,b.data()+at,4);return v;};
        const auto put=[](std::vector<char>& b,unsigned at,unsigned v,unsigned size=4){std::memcpy(b.data()+at,&v,size);};
        const auto at=patterned.begin()+word(patterned,108);
        const std::vector<char> map(at,at+word(patterned,112));
        PatternMap read;PatternMap::Choice choice;
        const auto open=[&](const std::vector<char>& b){return PatternMap::open(std::as_bytes(std::span(b)),read);};
        assert(open(map)==PackError::none&&read.units()==2&&read.choices()==2);
        assert(read.unit(0).program==23&&read.unit(0).unit==0&&read.unit(1).program==53&&read.unit(1).unit==1);
        for(unsigned n=0;n<2;++n)assert(read.unit(n).rest==0&&read.unit(n).first==0&&read.unit(n).count==2); // One list for both.
        assert(read.choice(0,choice)&&choice.number==1&&choice.image==2&&choice.sampler.wrapS==Wrap::repeat&&choice.sampler.wrapT==Wrap::mirror);
        assert(read.choice(1,choice)&&choice.number==4&&choice.image==5&&choice.sampler.magnify==Filter::nearest&&choice.sampler.lastLevel==1);
        const auto reject=[&](unsigned at,unsigned value,unsigned size,PackError expected){
            auto b=map;assert(at+size<=b.size());put(b,at,value,size);
            put(b,28,crc32(std::as_bytes(std::span(b)).first(28),std::as_bytes(std::span(b)).subspan(32)));
            assert(open(b)==expected&&!read.units()&&!read.choices());++refused;
        };
        for(unsigned size=0;size<map.size();++size){auto b=map;b.resize(size);assert(open(b)!=PackError::none&&!read.units());++refused;}
        {auto b=map;b.back()^=1;assert(open(b)==PackError::checksum);++refused;}
        reject(0,0,4,PackError::header);reject(8,2,4,PackError::header);
        reject(12,unsigned(map.size())+16,4,PackError::bounds);reject(16,0,4,PackError::bounds);reject(16,256,4,PackError::bounds);
        reject(20,0,4,PackError::bounds);reject(24,1,4,PackError::bounds);
        constexpr unsigned first=32,second=48,list=64;
        reject(first,0,4,PackError::layout);reject(second,23,4,PackError::layout);  // No program, two rows for one.
        reject(first+4,3,1,PackError::layout);reject(first+5,1,1,PackError::layout); // The unit, the GX map.
        reject(first+6,64,1,PackError::layout);reject(first+7,1,1,PackError::layout);reject(first+12,1,4,PackError::layout);
        reject(first+8,1,2,PackError::layout);reject(first+10,0,2,PackError::layout);reject(first+10,3,2,PackError::layout);
        reject(first+10,1,2,PackError::layout);reject(second+8,2,2,PackError::layout); // Lists with a hole, past the end.
        reject(first+6,1,1,PackError::layout);                                       // A list that brings the rest number.
        reject(list,4,1,PackError::layout);reject(list+16,64,1,PackError::layout);   // Numbers out of order, past the table.
        reject(list+1,1,1,PackError::layout);reject(list+2,0,2,PackError::layout);reject(list+2,65,2,PackError::layout);
        reject(list+4,9,1,PackError::layout);                                        // A sampler PICA does not have.
        AssetPack pack;
        assert(AssetPack::open(std::as_bytes(std::span(patterned)),source,pack)==PackError::none&&pack.patterns.units()==2);
        assert(AssetPack::open(std::as_bytes(std::span(old)),source,pack)==PackError::none&&!pack.patterns.units()&&!pack.patterns.choices());
    }
    auto r=std::make_unique<Renderer>();auto d=std::make_unique<GameDraw>();auto store=std::make_unique<GameAssets>();
    assert(r->initialize({})&&d->initialize(*r)&&store->initialize(*r,*d,root));store->retainModels=false;
    PatternAsked asked;const GameSourceProducer producer=patternProducer;
    C3D_RenderTarget surface{{reinterpret_cast<void*>(1),240,400,reinterpret_cast<void*>(2)}};
    const auto frame=[&]{assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&d->beginExternalFrame(&surface));};
    const auto finish=[&]{assert(d->endExternalFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();};
    const auto image=patternImage;
    using Record=std::vector<std::uint32_t>;
    struct Drawn{std::array<nativeMock::DrawRecord,2> parts;Record record;};
    // Shape 5 drawn on the game thread, then from its queued record: alike.
    const auto draw=[&](const unsigned& instance){
        Drawn out;
        nativeMock::traceDraws=true;nativeMock::traceSize=0;
        assert(d->draw(&instance,5).submitted==2&&nativeMock::traceSize==2);
        out.record.resize((sizeof(QueuedDraw)+2*packed::maxBytes)/4);std::size_t size=0;unsigned cursor=0;bool more=true;
        assert(d->prepareQueued(&instance,5,reinterpret_cast<std::byte*>(out.record.data()),out.record.size()*4,size,cursor,more)==GameDraw::Prepared::ready&&!more);
        assert(d->runQueued(out.record.data(),size,&surface).submitted==2&&nativeMock::traceSize==4);
        nativeMock::traceDraws=false;out.record.resize(size/4);
        // Alike but for whose they are: the model's number (`instance`) stands between the two, and
        // whatever a 64-bit host pads there.
        constexpr std::size_t gap=offsetof(QueuedDraw,repeats)+sizeof(QueuedDraw::repeats);
        std::memset(reinterpret_cast<std::byte*>(out.record.data())+gap,0,offsetof(QueuedDraw,revision)-gap);
        // And whose pose it continues (QueuedDraw::poseInstance).
        std::memset(reinterpret_cast<std::byte*>(out.record.data())+offsetof(QueuedDraw,poseInstance),0,sizeof(QueuedDraw::poseInstance));
        for(unsigned n=0;n<2;++n){
            const auto& now=nativeMock::drawTrace[n];const auto& later=nativeMock::drawTrace[2+n];
            assert(now.images==later.images&&now.sampling==later.sampling&&now.vertices==later.vertices);out.parts[n]=now;
        }
        return out;
    };
    const auto wraps=[](const nativeMock::DrawRecord& draw,unsigned unit){return draw.sampling[unit]&(GPU_TEXTURE_WRAP_S(3)|GPU_TEXTURE_WRAP_T(3));};
    const auto counted=[&](unsigned long long shown,unsigned atRest){const auto s=r->takePatternStatistics();return s.draws==shown&&s.atRest==atRest;};
    const unsigned none=0,rest=1,one=2,four=5,unknown=4;
    // Two instances of one model, each with its own number, among others at rest.
    for(const auto* instance:{&none,&rest,&one,&four,&unknown})assert(store->bind(instance,source,producer,&asked,63));
    assert(store->residentAssets()==1);
    frame();
    const auto atRest=draw(none);
    assert((asked.rest==std::array<std::uint8_t,3>{1,1,0})&&image(atRest.parts[0],0)==1&&image(atRest.parts[1],0)==6&&image(atRest.parts[1],1)==1);
    assert(draw(rest).record==atRest.record&&counted(0,0)); // A pattern that shows the number at rest sends nothing.
    const auto first=draw(one),second=draw(four);assert(counted(8,0));
    assert(image(first.parts[0],0)==2&&image(first.parts[1],1)==2&&image(first.parts[1],0)==6);
    assert(image(second.parts[0],0)==5&&image(second.parts[1],1)==5&&image(second.parts[1],0)==6);
    assert(wraps(first.parts[0],0)==(GPU_TEXTURE_WRAP_S(GPU_REPEAT)|GPU_TEXTURE_WRAP_T(GPU_MIRRORED_REPEAT))&&wraps(first.parts[1],1)==wraps(first.parts[0],0));
    assert(wraps(second.parts[0],0)==wraps(atRest.parts[0],0)&&second.parts[0].sampling[0]!=atRest.parts[0].sampling[0]); // Nearest, two levels.
    assert(first.parts[1].sampling[0]==atRest.parts[1].sampling[0]&&second.parts[1].sampling[0]==atRest.parts[1].sampling[0]);
    // The first one again, after the second: nothing of the second stays.
    const auto again=draw(one);assert(again.record==first.record);
    for(unsigned n=0;n<2;++n)assert(again.parts[n].images==first.parts[n].images&&again.parts[n].sampling==first.parts[n].sampling);
    assert(counted(4,0));
    // A number the bank does not list: the image at rest, and it is counted.
    const auto left=draw(unknown);assert(counted(0,4));
    for(unsigned n=0;n<2;++n)assert(left.parts[n].images==atRest.parts[n].images&&left.parts[n].sampling==atRest.parts[n].sampling);
    // An untextured material has nothing to show.
    assert(d->draw(&one,8).submitted==1&&counted(0,0)&&asked.rest[2]==0);
    finish();
    for(const auto* instance:{&none,&rest,&one,&four,&unknown})assert(store->forget(instance));
    assert(store->empty());
    // The bytes a queued shape sends for its slots: a material no pattern
    // reaches sends those of a bank without the map.
    const auto slots=[](const Record& record){return Record(record.begin()+sizeof(QueuedDraw)/4,record.end());};
    saveBytes(path,old);frame();
    for(const auto* instance:{&none,&one})assert(store->bind(instance,source,producer,&asked,63));
    const auto before=draw(none);assert((asked.rest==std::array<std::uint8_t,3>{0,0,0}));
    assert(slots(before.record)==slots(atRest.record)&&before.record.size()==atRest.record.size());
    // An old bank draws what it did, whatever number comes.
    const auto same=draw(one);assert(counted(0,0));
    for(unsigned n=0;n<2;++n){
        assert(image(before.parts[n],n)==1&&same.parts[n].images==before.parts[n].images&&same.parts[n].sampling==before.parts[n].sampling);
        assert(before.parts[n].sampling==atRest.parts[n].sampling);
    }
    finish();for(const auto* instance:{&none,&one})assert(store->forget(instance));
    saveBytes(path,patterned);frame();finish(); // The retired images are given back.
    // Linear memory without room for a pattern's image. It is needed like the
    // others, so that idle models make room first; without any (sparePatterns)
    // a fresh model does without it, then the resident ones give theirs back.
    const auto calls=nativeMock::allocationCalls;assert(store->bind(&one,source,producer,&asked,63));
    const unsigned uploads=nativeMock::allocationCalls-calls;assert(store->forget(&one));frame();finish();
    const auto refusedWithout=[&](unsigned shown){ // 2, brought by a pattern, is the last upload but one; 6, at rest, goes before it.
        nativeMock::failAllocationAt=nativeMock::allocationCalls+uploads-(shown==2?1:2);
        const bool bound=store->bind(&one,source,producer,&asked,63);nativeMock::failAllocationAt=0;
        if(bound)return false;
        assert(store->error()==GameAssetError::backend&&store->admissionError()==Error::allocation&&store->empty());
        store->advance();frame();finish();return true;
    };
    assert(refusedWithout(2)&&refusedWithout(6));
    assert(store->sparePatterns()&&refusedWithout(6)&&!refusedWithout(2)&&store->bind(&four,source,producer,&asked,63));
    frame();
    const auto short1=draw(one);assert(counted(0,4)&&image(short1.parts[0],0)==1&&short1.parts[0].sampling==atRest.parts[0].sampling);
    const auto kept=draw(four);assert(counted(4,0)&&image(kept.parts[0],0)==5&&image(kept.parts[1],1)==5);
    const auto held=r->statistics().textureBytes;
    assert(store->sparePatterns()&&!store->sparePatterns()); // Image 5, already drawn in this picture.
    const auto given=draw(four);assert(counted(0,4)&&image(given.parts[0],0)==1&&image(given.parts[1],1)==1&&given.parts[1].sampling==atRest.parts[1].sampling);
    finish();frame();assert(r->statistics().textureBytes==held-16*16*2-8*8*2);finish();
    for(unsigned n=0;n<=90;++n)store->advance();
    assert(store->evictIdle(0)==2&&store->empty()&&refusedWithout(2)); // Later it is needed again.
    assert(d->empty()&&r->releaseAfterContextDestroyed()&&nativeMock::allocations.empty());
    std::printf("PASS texture patterns: %u malformed maps refused, two instances of one model with their own image and sampler on units 0 and 1, direct and queued, the bytes of a bank without a map at rest, unknown numbers left at rest and counted, images the last to go in a memory shortage\n",refused);
}
// The same through the game's own path (drawSourceShape), with the renderer's
// budget filled: two banks of one content, `on` drawn in every picture.
void nativePatternRoom(C3D_RenderTarget& surface,const char* root){
    const auto directory=std::filesystem::absolute(root),card=directory/"card",native=card/"sdmc:/3ds/zeldatp/native";
    std::filesystem::create_directories(native);
    const auto model=readFile((directory/"64.source").c_str());SourceIdentity on,late;assert(identifySource(std::as_bytes(std::span(model)),on));
    auto bank=readFile((directory/(sourceKey(on)+".dna")).c_str());saveBytes(native/(sourceKey(on)+".dna"),bank);
    late=on;late.sha256[0]^=1;std::memcpy(bank.data()+24,late.sha256.data(),32);
    const unsigned sum=crc32(std::as_bytes(std::span(bank)).first(124),std::as_bytes(std::span(bank)).subspan(128));std::memcpy(bank.data()+124,&sum,4);
    saveBytes(native/(sourceKey(late)+".dna"),bank);
    struct Folder{std::filesystem::path before=std::filesystem::current_path();~Folder(){std::filesystem::current_path(before);}} folder;
    std::filesystem::current_path(card);
    auto& r=game::renderer();PatternAsked asked;const unsigned one=2,four=5;
    // The image each drawn model's first part shows; 0: left out of this picture.
    struct Shown{unsigned on{},late{};bool operator==(const Shown&)const=default;};
    const auto picture=[&](bool withLate,bool withOn=true){
        assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
        const auto draw=[&](const unsigned& instance,const SourceIdentity& source){
            nativeMock::traceDraws=true;nativeMock::traceSize=0;
            assert(game::drawSourceShape(&instance,5,source,patternProducer,&asked,63u&~unsigned(fogInput)));
            nativeMock::traceDraws=false;assert(nativeMock::traceSize==game::submittedParts());
            return nativeMock::traceSize?patternImage(nativeMock::drawTrace[0],0):0;
        };
        Shown shown;if(withLate)shown.late=draw(four,late);
        if(withOn)shown.on=draw(one,on);
        assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();return shown;
    };
    // Leaves `room` bytes of the budget: one-byte images of powers of two.
    std::vector<TextureHandle> filling;
    const auto leave=[&](std::size_t room,bool withOn=true){
        picture(false,withOn); // What was released comes back.
        auto extra=r.limitsInUse().textureBytes-r.statistics().textureBytes;assert(extra>=room);extra-=room;
        for(unsigned bits=20;bits>=6;--bits)for(;extra>=std::size_t(1)<<bits;extra-=std::size_t(1)<<bits){
            const TextureInfo info{std::uint16_t(1u<<(bits-bits/2)),std::uint16_t(1u<<bits/2),TextureFormat::l8};
            filling.push_back(r.createTexture(info,std::vector<std::byte>(std::size_t(1)<<bits)));assert(filling.back());
        }
        assert(!extra);
    };
    // 1 (1,280 bytes) and 6 (320) are at rest, a pattern brings 2 and 5 (640 each).
    game::takePatternStatistics();
    assert((picture(true)==Shown{2,5}));game::forget(&four);
    leave(1600+2*640-64);                 // No room for 5, and `on` is in use:
    assert((picture(true)==Shown{2,0}));  // left out of this picture,
    assert((picture(true)==Shown{2,1}));  // then drawn without it, the other as before.
    game::forget(&four);leave(1600-2*640);// None for the images at rest:
    assert((picture(true)==Shown{1,0}));  // `on` gives its own back,
    assert((picture(true)==Shown{1,1}));  // and the next picture has their memory.
    const auto counted=game::takePatternStatistics();assert(counted.atRest==2*4&&counted.draws==2*6);
    // `on` leaves the screen: released for `late`, which gets all its images.
    assert((picture(false,false)==Shown{0,0}));game::forget(&four);picture(false,false);
    assert((picture(true,false)==Shown{0,0})&&(picture(true,false)==Shown{0,5}));
    // Nothing to release or to give back: refused, as any model without room.
    game::forget(&four);leave(0,false);
    assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());nativeCameraFrame(surface);
    assert(!game::drawSourceShape(&four,5,late,patternProducer,&asked,63u&~unsigned(fogInput)));
    assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();
    for(auto h:filling)assert(r.release(h));
    for(unsigned n=1;n<4;++n)picture(false); // It is asked for again after four pictures.
    assert((picture(true)==Shown{2,5}));
    game::forget(&one);game::forget(&four);picture(false,false);
    std::puts("PASS texture patterns in a full budget, through the game's path: the new model's own images go first, then the resident ones', and none after a release");
}
}
