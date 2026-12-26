#pragma once
// A 2D or particle look used for the first time while draws of the picture are
// queued (source_material.cpp cached(), Renderer::admitMaterial): it waits for
// them only when it takes the slot of a look they may still name, and every
// draw has the registers of its own look, as when each look was known before.
namespace {
namespace firstUse {
inline std::vector<std::vector<std::uint32_t>> records;inline C3D_RenderTarget* drawOn{};inline unsigned drains{};
// The alpha test in force at each draw: the mark of its look.
inline std::vector<std::uint32_t> seen;
inline bool push(const void* record,std::size_t bytes){
    std::vector<std::uint32_t> words(bytes/4);std::memcpy(words.data(),record,bytes);records.push_back(std::move(words));return true;
}
inline void run(){
    ++drains;for(auto& w:records){const char* e=game::runQueued(w.data(),w.size()*4,drawOn);if(e)std::puts(e);assert(!e);}records.clear();
}
// Look n of 508, told apart by its alpha test.
inline SourcePixel pixel(unsigned n){SourcePixel p=blendedPixel();p.alphaCompare0=n<254?4:6;p.alphaReference0=std::uint8_t(1+n%254);return p;}
inline std::uint32_t mark(unsigned n){return 1u|(unsigned(n<254?GPU_GREATER:GPU_GEQUAL)<<4)|((1+n%254)<<8);}
inline bool look(unsigned n,CompiledSource& out,SourceError* e=nullptr){return game::compileFlatNative(flat::fill(),pixel(n),out,e);}
inline void send(MaterialHandle m){
    game::FlatDraw d;d.material=m;d.scissor={0,0,240,400};for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
    assert(game::drawFlat(d,vertices(),indices));
}
// Asks for look n and queues a draw with it.
inline MaterialHandle draw(unsigned n){
    CompiledSource c;SourceError e{};const bool known=look(n,c,&e);assert(known&&c.material&&!c.nothing);send(c.material);return c.material;
}
inline void open(){assert(C3D_FrameBegin(C3D_FRAME_NONBLOCK)&&game::beginFrame());}
inline void close(){game::resumeQueued();run();assert(game::endFrame());C3D_FrameEnd(GX_CMDLIST_FLUSH);nativeMock::complete();}
struct Counts {unsigned long looks,evicted,waited;unsigned drains;};
inline Counts counts(){const auto s=sourceStatistics();return {s.compiles,s.evicted,s.waited,drains};}
inline bool since(const Counts& c,unsigned looks,unsigned evicted,unsigned waited){
    const auto s=counts();return s.looks-c.looks==looks&&s.evicted-c.evicted==evicted&&s.waited-c.waited==waited&&s.drains-c.drains==waited;
}
}
void firstLooks(Renderer& r,C3D_RenderTarget& surface){
    using namespace firstUse;
    records.clear();drawOn=&surface;game::setDrawQueue(push,run);nativeMock::seen=+[]{seen.push_back(c3dState().effect.alphaTest);};
    constexpr unsigned cacheSize=96;const auto plain=Material::vertexColor();
    std::vector<MaterialHandle> made;
    // The looks go with their materials: nothing is known.
    const auto forget=[&]{for(auto m:made)(void)r.release(m);made.clear();forgetCompiledSources();open();close();};
    const auto drawn=[&](unsigned first,unsigned count){
        assert(seen.size()==count);for(unsigned i=0;i<count;++i)assert(seen[i]==mark(first+i));seen.clear();};
    auto& hashes=nativeMock::c3d::reader.hashes;
    {   // The registers and uniform rows of every draw, with the looks new and
        // no wait, new with a wait each (flat-wait.txt), and known before.
        const auto picture=[&](bool wait,bool known){
            if(!known)forget();
            newLooksWait=wait;open();const auto from=hashes.size();const auto before=counts();const auto error=r.error();
            for(unsigned n=0;n<40;++n){const auto m=draw(n);if(!known)made.push_back(m);}
            assert(r.error()==error&&since(before,known?0:40,0,wait&&!known?40:0));
            close();drawn(0,40);newLooksWait=false;
            return std::vector<unsigned long long>(hashes.begin()+std::ptrdiff_t(from),hashes.end());
        };
        (void)picture(false,false); // The same register file before each.
        const auto quick=picture(false,false),waited=picture(true,false),known=picture(false,true);
        assert(quick.size()==40&&quick==waited&&quick==known);
    }
    forget();
    {   // More looks in a picture than the cache holds: one wait for every
        // cache full, at the first look whose slot a queued draw may name.
        open();auto before=counts();
        for(unsigned n=0;n<240;++n){draw(n);if(n==cacheSize-1)assert(since(before,cacheSize,0,0));if(n==2*cacheSize-1)assert(since(before,2*cacheSize,cacheSize,1));}
        assert(since(before,240,240-cacheSize,2));close();drawn(0,240);
        // The next picture: the looks of the last one are drawn, so a new one
        // takes the oldest's slot without a wait until it reaches its own.
        open();before=counts();
        for(unsigned n=240;n<240+cacheSize;++n)draw(n);
        assert(since(before,cacheSize,cacheSize,0));
        draw(400);assert(since(before,cacheSize+1,cacheSize+1,1));
        // One this picture asked for again is not the oldest.
        before=counts();draw(241);assert(since(before,0,0,0));draw(401);draw(241);assert(since(before,1,1,0));
        close();assert(seen.size()==cacheSize+4&&seen.back()==mark(241));seen.clear();
    }
    CompiledSource c;SourceError e{};
    {   // The cache as the last picture left it: 240 and 242 gave their slots.
        const auto before=counts();
        for(unsigned n=241;n<402;++n)if(n==241||(n>242&&n<240+cacheSize)||n>399){const bool known=look(n,c);assert(known);made.push_back(c.material);}
        assert(made.size()==cacheSize&&since(before,0,0,0));
    }
    forget();
    {   // A draw sent again asks for its look by its place in the cache: it is
        // one of this picture's from then on, so a new look takes the slot of
        // another, or waits when every slot is this picture's. The place says
        // that another look came in, and that the cache was emptied.
        std::vector<LookPlace> place;assert(!askLook({}));
        open();for(unsigned n=0;n<cacheSize;++n){made.push_back(draw(n));place.push_back(lastLook());}close();drawn(0,cacheSize);
        const auto again=[&](unsigned n){const bool there=askLook(place[n]);assert(there);send(made[n]);};
        open();const auto before=counts();
        again(0);const auto second=draw(100);assert(since(before,1,1,0)&&!askLook(place[1]));
        for(unsigned n=2;n<cacheSize;++n)again(n);
        assert(since(before,1,1,0));const auto first=draw(101);assert(since(before,2,2,1)&&!askLook(place[0])&&askLook(place[2]));
        close();assert(seen.size()==cacheSize+1&&seen[0]==mark(0)&&seen[1]==mark(100)&&seen.back()==mark(101));
        for(unsigned n=2;n<cacheSize;++n)assert(seen[n]==mark(n));
        seen.clear();made[0]=first;made[1]=second;forget();assert(!askLook(place[2]));
    }
    {   // Every material slot of the renderer taken, as by many models, and the
        // cache nearly empty: the oldest look gives its own at once, and only
        // one that this picture draws with makes the new one wait.
        open();for(unsigned n=0;n<10;++n)draw(n);close();drawn(0,10);
        std::vector<MaterialHandle> models;while(const auto m=r.createMaterial(plain))models.push_back(m);
        assert(models.size()>100&&r.error()==Error::budget);
        open();const auto before=counts();const auto error=r.error();
        draw(0);for(unsigned n=10;n<19;++n)draw(n);assert(since(before,9,9,0)&&r.error()==error);
        draw(19);assert(since(before,10,10,1));
        close();assert(seen.size()==11&&seen[0]==mark(0));for(unsigned n=10;n<20;++n)assert(seen[n-9]==mark(n));seen.clear();
        // No look to take a slot from: refused, and the draws go on.
        forgetCompiledSources();const auto refused=sourceStatistics().refused;
        open();assert(!look(20,c,&e)&&e==SourceError::full&&sourceStatistics().refused==refused+1);close();
        for(auto m:models)assert(r.release(m));open();close();
    }
    {   // The slot is all it touches: the last error and the open picture are
        // the drawing side's. Refused: another thread, a table of fog (known
        // to the drawing side by its address), a dead handle.
        auto fogged=plain;fogged.fog=true;assert(validateMaterial(fogged));const auto fog=r.createMaterial(fogged);assert(fog);
        open();draw(0);run();assert(!r.createMaterial(plain)&&r.error()==Error::protocol);
        const auto m=r.admitMaterial(plain);assert(m&&!r.admitMaterial(fogged)&&!r.admitMaterial(plain,fog));
        auto bad=plain;bad.stageCount=0;assert(!validateMaterial(bad)&&!r.admitMaterial(bad)&&!r.admitMaterial(bad,m));
        {int another;nativeMock::tls=&another;assert(!r.admitMaterial(plain)&&!r.admitMaterial(plain,m));nativeMock::tls=&nativeMock::tlsValue;}
        const auto next=r.admitMaterial(plain,m);assert(next&&next.value!=m.value&&!r.admitMaterial(plain,m)&&r.error()==Error::protocol);
        close();seen.clear();assert(r.release(next)&&r.release(fog)&&!r.release(m));
    }
    std::puts("PASS first use of a look beside the queue: no wait in a free slot or in that of a look already drawn, one wait a full cache, the oldest look's slot when models hold every other, the registers of every draw as with every look known, a look asked for by its place in use like any other");
    nativeMock::seen=nullptr;game::setDrawQueue(nullptr,nullptr);
}
// A new image while draws of the picture are queued (image_cache.cpp make(),
// Renderer::admitTexture).
namespace firstUse {
using Texels=std::vector<std::uint8_t>;
// What the PICA reads: the bytes as they last left the data cache.
inline std::map<const void*,Texels> memory;
// The image each draw read: its texel (all 64 are equal), its address, and how
// often the texture cache had been emptied when the draw before was sent.
struct Sample {unsigned texel;const void* at;unsigned long long clears;};
inline std::vector<Sample> samples;
inline Renderer* owner{};inline TextureHandle newest{};
inline bool inMemory(const void* at,std::size_t bytes){
    const auto m=memory.find(at);return m!=memory.end()&&m->second.size()==bytes&&!std::memcmp(m->second.data(),at,bytes);
}
// The bytes of the newest image have left the cache when its record goes out.
inline bool pushImage(const void* record,std::size_t bytes){
    std::size_t n{};const void* at=owner->textureStorage(newest,n);assert(at&&nativeMock::visible(at)&&inMemory(at,n));return push(record,bytes);
}
inline void sample(){
    if(!nativeMock::textures[0])return; // A draw that reads no image.
    const auto& t=*nativeMock::textures[0];const auto& m=memory[t.data];assert(t.width==8&&t.height==8&&inMemory(t.data,t.size));
    const auto unit=t.size/64;for(std::size_t n=unit;n<t.size;++n)assert(m[n]==m[n%unit]);
    samples.push_back({unsigned(m[1])<<8|m[0],t.data,nativeMock::c3d::reader.textureClears});
}
// An IA8 image of 8 by 8 with the same texel everywhere.
inline Texels image(unsigned texel){Texels t(128);for(unsigned n=0;n<128;n+=2){t[n]=std::uint8_t(texel);t[n+1]=std::uint8_t(texel>>8);}return t;}
// The same with its header before it (BTI).
struct Headed {
    alignas(4) std::array<std::uint8_t,32+128> bytes{};
    explicit Headed(unsigned texel){bytes[0]=3;bytes[3]=bytes[5]=8;bytes[24]=1;bytes[31]=32;write(texel);}
    void write(unsigned texel){const auto t=image(texel);std::copy(t.begin(),t.end(),bytes.begin()+32);}
};
inline images::View ask(const Texels& t){
    images::View v;const bool known=game::flatRawImage(t.data(),3,8,8,v);if(!known)std::puts(images::failure());assert(known);newest=v.texture;return v;
}
inline void drawView(const images::View& v,MaterialHandle material,unsigned units=1){
    game::FlatDraw d;d.material=material;d.samplerMask=std::uint8_t((1u<<units)-1);d.scissor={0,0,240,400};
    for(unsigned n=0;n<units;++n){d.textures[n]=v.texture;d.samplers[n]=images::sampler(v,0,0,0,0);}
    for(unsigned i=0;i<4;++i)d.viewProjection[i][i]=1;
    assert(game::drawFlat(d,vertices(),indices));
}
struct ImageCounts {unsigned long made,waited,beside,refused,evicted,stale;unsigned drains;};
inline ImageCounts imageCounts(){const auto s=images::statistics();return {s.made,s.waited,s.beside,s.refused,s.evicted,s.stale,drains};}
}
void firstImages(Renderer& r,C3D_RenderTarget& surface){
    using namespace firstUse;const LinearImages addresses;
    records.clear();drawOn=&surface;owner=&r;game::setDrawQueue(pushImage,run);
    nativeMock::seen=sample;nativeMock::flushed=+[](const void* p,std::size_t n){const auto* b=static_cast<const std::uint8_t*>(p);memory[p]=Texels(b,b+n);};
    nativeMock::reuses=true;images::forgetAll();
    const auto material=r.createMaterial(Material::textured(0));assert(material);
    auto& reader=nativeMock::c3d::reader;
    std::vector<Texels> source;for(unsigned n=0;n<400;++n)source.push_back(image(0x100+n));
    const auto draw=[&](unsigned n){const auto v=ask(source[n]);drawView(v,material);return v;};
    // The images leave the cache and, with the next picture, the renderer.
    const auto forget=[&]{for(const auto& t:source)images::invalidate(t.data());open();close();samples.clear();};
    // Every draw read its own image, and never through lines of the texture
    // cache that held another at the same address.
    const auto drawn=[&](const std::vector<unsigned>& texels){
        assert(samples.size()==texels.size());std::map<const void*,unsigned> cached;
        for(std::size_t n=0;n<samples.size();++n){
            const auto after=n+1<samples.size()?samples[n+1].clears:reader.textureClears;
            if(after!=samples[n].clears)cached.clear();
            const auto line=cached.emplace(samples[n].at,samples[n].texel).first;
            assert(samples[n].texel==texels[n]&&line->second==texels[n]);
        }
        samples.clear();
    };
    std::vector<unsigned> forty;for(unsigned n=0;n<40;++n)forty.push_back(0x100+n);
    {   // As firstLooks: new without a wait, new with one each, known before.
        std::vector<const void*> firstBlocks;
        const auto picture=[&](bool wait,bool known){
            if(!known)forget();
            images::newImagesWait=wait;open();const auto from=reader.hashes.size();const auto before=imageCounts();
            assert(!r.createMaterial(Material{}));const auto error=r.error();
            for(unsigned n=0;n<40;++n)draw(n);
            const auto now=imageCounts();const unsigned waits=wait&&!known?40:0;
            assert(r.error()==(waits?Error::none:error)&&now.made-before.made==(known?0:40)&&now.waited-before.waited==waits&&now.drains-before.drains==waits&&
                   now.beside==before.beside&&now.refused==before.refused);
            close();
            // Equal-sized images must get their original blocks back in
            // allocation order, even if the host gave them out of order.
            std::vector<const void*> blocks;
            for(const auto& s:samples)blocks.push_back(s.at);
            if(firstBlocks.empty())firstBlocks=blocks;
            else assert(blocks==firstBlocks);
            drawn(forty);images::newImagesWait=false;
            return std::vector<unsigned long long>(reader.hashes.begin()+std::ptrdiff_t(from),reader.hashes.end());
        };
        (void)picture(false,false);
        const auto quick=picture(false,false),waited=picture(true,false),known=picture(false,true);
        assert(quick.size()==40&&quick==waited&&quick==known);
    }
    forget();
    {   // One address, two images, a picture apart. The slot, the address and
        // every word are the same: the first draw of the second image binds it
        // and empties the texture cache because a picture's start forgets what
        // is bound. All three units read: a draw that leaves one free turns it
        // off, which empties the cache by itself.
        auto three=Material::textured(0);three.textureMask=7;three.stageCount=3;
        for(unsigned n=1;n<3;++n){auto& s=three.stages[n]=three.stages[0];s.rgb={Source(unsigned(Source::texture0)+n),Source::previous,Source::previous};s.alpha=s.rgb;}
        const auto all=r.createMaterial(three);assert(all);
        const auto draw3=[&](unsigned n){const auto v=ask(source[n]);drawView(v,all,3);return v;};
        open();const auto first=draw3(0);drawView(first,all,3);close();const void* at=samples[0].at;assert(samples[1].clears==reader.textureClears);
        images::invalidate(source[0].data());
        open();draw3(1);close();assert(samples.size()==3&&samples[2].at==at);drawn({0x100,0x100,0x101});assert(r.release(all));
        // The same with draws that read no image at the end of one picture and
        // at the start of the other: the units are off already, so Citro3D's
        // own words at the start leave that cache as it was.
        const auto plain=r.createMaterial(Material::vertexColor());assert(plain);
        images::invalidate(source[1].data());forget();
        open();const auto old=draw(2);drawView(old,plain,0);close();const void* where=samples[0].at;
        images::invalidate(source[2].data());
        open();const auto next=ask(source[3]);drawView(next,plain,0);drawView(next,material);close();
        assert(samples.size()==2&&samples[1].at==where);drawn({0x102,0x103});assert(r.release(plain));
    }
    for(const bool raw:{true,false}){
        // In one picture memory given back stays taken: an image rewritten
        // between two draws waits for the first and gets another address.
        Headed cape(0x200);const auto use=[&]{
            images::View v;const bool known=raw?game::flatRawImage(cape.bytes.data()+32,3,8,8,v,true):game::flatImage(cape.bytes.data(),v,nullptr,true);
            assert(known);newest=v.texture;drawView(v,material);};
        open();const auto before=imageCounts();use();cape.write(0x201);use();
        const auto after=imageCounts();assert(after.stale-before.stale==1&&after.waited-before.waited==1&&after.drains-before.drains==1&&after.made-before.made==2);
        close();assert(samples.size()==2&&samples[0].at!=samples[1].at);drawn({0x200,0x201});images::invalidate(cape.bytes.data()+(raw?32:0));
    }
    forget();
    {   // The cache full of images this picture or the last drew: a new one is
        // refused and none of them goes. The third picture after, the one asked
        // for longest ago gives its place without a wait, its memory a picture later.
        std::vector<unsigned> all;images::View v;
        open();for(unsigned n=0;n<192;++n){draw(n);all.push_back(0x100+n);}
        auto before=imageCounts();const auto full=[&]{return !game::flatRawImage(source[200].data(),3,8,8,v)&&!std::strcmp(images::failure(),"image cache full");};
        assert(full());close();const void* oldest=samples[0].at;const auto addresses=samples;drawn(all);
        open();assert(full());close();open();assert(full());close();
        assert(imageCounts().evicted==before.evicted&&imageCounts().waited==before.waited);
        open();draw(191);draw(200);draw(191);close();for(const auto& a:addresses)assert(samples[1].at!=a.at);drawn({0x1bf,0x1c8,0x1bf});
        open();draw(201);draw(0);close();assert(samples[0].at==oldest);drawn({0x1c9,0x100});
        const auto after=imageCounts();assert(after.evicted-before.evicted==3&&after.waited==before.waited&&after.refused-before.refused==3);
    }
    forget();
    {   // No slot left, then no bytes: refused beside the queue and, once it is
        // empty, again and with the reason. The draws go on.
        std::vector<std::byte> texels(1u<<20);
        std::vector<TextureHandle> others;
        const auto refuses=[&](const char* why,unsigned given=0){
            open();const auto v=draw(0);const auto before=imageCounts();images::View none;
            for(;given;--given){assert(r.release(others.back()));others.pop_back();}
            assert(!game::flatRawImage(source[1].data(),3,8,8,none)&&!std::strcmp(images::failure(),why));
            const auto after=imageCounts();
            assert(after.beside-before.beside==1&&after.waited-before.waited==1&&after.drains-before.drains==1&&after.refused-before.refused==1&&after.made==before.made);
            drawView(v,material);close();drawn({0x100,0x100});
        };
        open();draw(0);close();samples.clear();
        const auto fill=[&](unsigned size){const TextureInfo info{std::uint16_t(size),std::uint16_t(size),TextureFormat::l8};
            while(const auto t=r.createTexture(info,std::span(texels).first(textureBytes(info))))others.push_back(t);};
        fill(8);refuses("Texture handles");
        // A slot given back is free with the next picture, not before.
        refuses("Texture handles",1);
        auto before=imageCounts();open();draw(1);close();drawn({0x101});assert(imageCounts().waited==before.waited&&imageCounts().made-before.made==1);
        images::invalidate(source[1].data());for(const auto t:others)assert(r.release(t));others.clear();open();close();
        for(unsigned size=1024;size>=8;size/=2)fill(size);
        assert(!std::strcmp(r.resourceFailure(),"Texture bytes"));refuses("Texture bytes");
        for(const auto t:others)assert(r.release(t));open();close();
    }
    {   // The slot and the byte count are all it touches: the last error and the
        // open picture are the drawing side's. Refused, with nothing left
        // behind: another thread, a size no image has, texels that do not come,
        // a cache flush that fails.
        const TextureInfo info{8,8,TextureFormat::la8};std::array<std::byte,128> texels{};
        const auto zeros=+[](void*,std::span<std::byte> t){std::memset(t.data(),0,t.size());return true;};
        open();draw(0);run();assert(!r.createTexture(info,texels)&&r.error()==Error::protocol);
        const auto bytes=r.statistics().textureBytes;const auto t=r.admitTexture(info,zeros,nullptr);
        assert(t&&r.error()==Error::protocol&&r.statistics().textureBytes==bytes+128);
        const auto held=nativeMock::allocations.size();unsigned calls=0;
        {int another;nativeMock::tls=&another;assert(!r.admitTexture(info,zeros,nullptr));nativeMock::tls=&nativeMock::tlsValue;}
        assert(!r.admitTexture({9,8,TextureFormat::la8},zeros,nullptr)&&!r.admitTexture(info,+[](void* c,std::span<std::byte>){++*static_cast<unsigned*>(c);return false;},&calls)&&calls==1);
        nativeMock::failPublicationAt=nativeMock::publicationCalls+1;assert(!r.admitTexture(info,zeros,nullptr));nativeMock::failPublicationAt=0;
        assert(nativeMock::allocations.size()==held&&r.statistics().textureBytes==bytes+128&&r.error()==Error::protocol);
        // Texels that do not come are asked for once, and nobody waits.
        const auto before=imageCounts();auto never=[&](std::span<std::byte>){++calls;return false;};
        assert(!images::make(r,info,never,run)&&calls==2&&imageCounts().drains==before.drains&&imageCounts().beside==before.beside);
        close();drawn({0x100});assert(r.release(t));
    }
    {   // An image the CPU paints (the map): its first painting waits for
        // nobody either, and a draw of the buffer before it keeps its texels.
        Headed map(0x111);
        std::array<std::uint8_t,64> indices{};std::array<std::uint32_t,256> lut{};lut[0]=0x12340222;
        const auto paint=[&]{images::View v;const bool known=game::flatImage(map.bytes.data(),v);assert(known);newest=v.texture;drawView(v,material);};
        open();const auto before=imageCounts();paint();
        assert(game::writeFlatIndexedImage(map.bytes.data(),8,8,indices.data(),8,lut.data())&&game::isFlatPainted(map.bytes.data()));paint();
        const auto after=imageCounts();assert(after.made-before.made==2&&after.drains==before.drains&&after.waited==before.waited);
        close();drawn({0x111,0x222});game::forgetFlatImage(map.bytes.data());
    }
    forget();
    std::puts("PASS first use of an image beside the queue: its bytes out of the data cache before its record goes out, the registers of every draw as with every image known, one wait for changed bytes and for a refused one, no address and no texture cache line of another image, images of the last pictures kept, a painted image");
    nativeMock::seen=nullptr;nativeMock::flushed=nullptr;nativeMock::reuses=false;game::setDrawQueue(nullptr,nullptr);
    for(const auto& [key,block]:nativeMock::kept)std::free(block);nativeMock::kept.clear();
    memory.clear();images::forgetAll();assert(r.release(material));
}
}
