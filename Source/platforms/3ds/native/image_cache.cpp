#include "image_cache.hpp"
#include "renderer.hpp"
#include "image_bank.hpp"
#include "image_pack.hpp"
#include "game_draw_api.hpp"
#include "../runtime/data_file.hpp"
#include "../runtime/resource_archive.hpp"
#include "../runtime/ui_trace.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <utility>
namespace dusk::pica::images {
namespace {
using imagebank::Stored;
imagebank::Bank bank;
unsigned long packedImages{},bankImages{},bankMissing{},pendingImages{};
unsigned reportedMisses{},reportedReads{};
constexpr unsigned slots=192;
constexpr std::size_t budget=budgetBytes;
struct Entry {
    const void* header{};
    std::array<std::uint8_t,32> head{};      // the authored header bytes
    std::array<std::uint32_t,8> samples{};   // fingerprint of texels and palette
    const void* palette{};
    // Where the sampled bytes live (the hit path samples them again without
    // parsing the header).
    const std::uint8_t* texels{};std::size_t texelBytes{};
    const std::uint8_t* paletteBytes{};std::size_t paletteSize{};
    View view{};
    std::size_t bytes{};
    std::uint64_t used{};
    // intensity: the one asked for with it. The same image asked for both
    // ways is two entries.
    bool live{},mutablePixels{},intensity{};
    Stored stored{};
};
std::array<Entry,slots> entries{};
// Reaches worked out so far, by texture: a handle does not come back while its
// renderer lives, so an image converted again is looked at again.
struct KnownReach {bool usable{};Reach reach{};};
std::array<std::uint32_t,64> reachOf{};
std::array<KnownReach,reachOf.size()> reaches{};
unsigned nextReach{};
Renderer* owner{};
std::uint64_t clock{};
std::size_t resident{};
Statistics stats{};
const char* lastFailure="";
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
Packing packing{};
// The same image texel by texel, to time and compare (imagepack::tileTrial).
void packAgain(const imagebank::Shape& shape,std::span<const std::uint8_t> source,Stored stored,std::span<const std::uint8_t> direct){
    auto* bytes=static_cast<std::uint8_t*>(std::malloc(direct.size()));
    if(!bytes)return;
    const auto start=svcGetSystemTick();
    const bool ok=imagepack::pack(shape,source,stored,{bytes,direct.size()},false);
    const std::uint64_t ticks=svcGetSystemTick()-start;
    packing.slowTicks+=ticks;packing.slowLongest=std::max(packing.slowLongest,ticks);
    packing.different+=!ok||std::memcmp(bytes,direct.data(),direct.size())!=0;
    std::free(bytes);
}
#endif
bool refuse(const char* why){lastFailure=why;++stats.refused;return false;}
std::uint32_t word(const std::uint8_t* p){std::uint32_t w;std::memcpy(&w,p,4);return w;}
// Eight words spread over the texels (and the palette): what tells a new
// image loaded at a released one's address apart, and a rewritten image.
void fingerprint(std::span<const std::uint8_t> texels,std::span<const std::uint8_t> palette,std::array<std::uint32_t,8>& out){
    out={};
    // The divisors are constants: the ARM11 has no divide instruction.
    if(palette.size()>=4){
        if(texels.size()>=4)for(unsigned i=0;i<6;++i)out[i]=word(texels.data()+(((texels.size()-4)*i/5)&~std::size_t(3)));
        out[6]=word(palette.data());out[7]=word(palette.data()+((palette.size()-4)&~std::size_t(3)));
    }else if(texels.size()>=4)for(unsigned i=0;i<8;++i)out[i]=word(texels.data()+(((texels.size()-4)*i/7)&~std::size_t(3)));
}
bool sameHead(const Entry& e,const std::uint8_t* head){
    std::uint32_t differs=0;
    for(unsigned i=0;i<32;i+=4)differs|=word(e.head.data()+i)^word(head+i);
    return !differs;
}
// Sampled already in this picture: a HUD draws the same few images over and
// over, and the samples lie far apart in memory. An image the game writes
// between two draws of one picture says so (mutablePixels, forget); any other
// change is seen at the first use in the next picture.
bool sampledNow(const Entry& e,bool mutablePixels,std::span<const std::uint8_t> palette){
    if(e.used!=clock||e.mutablePixels||mutablePixels)return false;
#if !defined(__3DS__) || defined(DUSK_GAME_DIAGNOSTICS)
    if(recall.mode==1)return false;
    if(recall.mode==2){
        std::array<std::uint32_t,8> again;
        fingerprint({e.texels,e.texelBytes},palette.empty()?std::span<const std::uint8_t>{e.paletteBytes,e.paletteSize}:palette,again);
        ++recall.images;recall.different+=again!=e.samples;
    }
#else
    (void)palette;
#endif
    return true;
}
TextureFormat nativeFormat(Stored f){
    switch(f){
    case Stored::rgba8:return TextureFormat::rgba8;
    case Stored::la8:return TextureFormat::la8;
    case Stored::la4:return TextureFormat::la4;
    case Stored::rgb565:return TextureFormat::rgb565;
    case Stored::rgba5551:return TextureFormat::rgba5551;
    case Stored::l8:return TextureFormat::l8;
    }
    return TextureFormat::rgba8;
}
void log(const char* text){if(game::logLine)game::logLine(text);}
void retire(Entry& e){
    if(e.live&&owner)owner->release(e.view.texture);
    if(e.live){resident-=e.bytes;}
    e=Entry{};
}
// Last slot of an identity, by its address (checked; a miss searches all).
std::array<std::uint8_t,256> hints{};
unsigned hintOf(const void* p,bool intensity){
    return unsigned((reinterpret_cast<std::uintptr_t>(p)>>5)^(reinterpret_cast<std::uintptr_t>(p)>>13)^(intensity?128u:0u))&255u;
}
Entry* find(const void* header,bool intensity=false){
    auto& hint=hints[hintOf(header,intensity)];
    const auto same=[&](const Entry& e){return e.live&&e.header==header&&e.intensity==intensity;};
    Entry& hinted=entries[hint%slots];
    if(same(hinted))return &hinted;
    for(unsigned i=0;i<slots;++i)if(same(entries[i])){hint=std::uint8_t(i);return &entries[i];}
    return nullptr;
}
// What a queued draw names is about to change: the queue empties first.
void wait(void (*&beforeRenderer)()){if(beforeRenderer){beforeRenderer();beforeRenderer=nullptr;++stats.waited;}}
Entry* vacancy(std::size_t bytes){
    // Free the images used longest ago, never one used in this picture or the
    // last: a queued draw may name it, and a second conversion of the same
    // image in one picture is waste.
    for(;;){
        Entry* empty=nullptr;Entry* oldest=nullptr;
        for(auto& e:entries){
            if(!e.live){if(!empty)empty=&e;continue;}
            if(!oldest||e.used<oldest->used)oldest=&e;
        }
        if(empty&&bytes<=budget-resident)return empty;
        if(!oldest||oldest->used+2>=clock)return nullptr;
        retire(*oldest);++stats.evicted;
    }
}
}
TextureHandle make(Renderer& r,const TextureInfo& info,bool (*fill)(void*,std::span<std::byte>),void* context,void (*beforeRenderer)()){
    struct Texels {bool (*fill)(void*,std::span<std::byte>);void* context;bool failed;} texels{fill,context,false};
    TextureHandle handle;
    if(!newImagesWait){
        handle=r.admitTexture(info,[](void* c,std::span<std::byte> out){auto& t=*static_cast<Texels*>(c);return !(t.failed=!t.fill(t.context,out));},&texels);
        if(!handle&&!texels.failed)++stats.beside;
    }
    if(!handle&&!texels.failed){
        wait(beforeRenderer);
        const std::size_t bytes=textureBytes(info);
        auto* pixels=static_cast<std::byte*>(std::malloc(bytes));
        if(!pixels){lastFailure="image allocation";return {};}
        if(fill(context,{pixels,bytes})){
            const Renderer::AdmitFresh admit(r);
            handle=r.createTexture(info,{pixels,bytes},true);
            if(!handle)lastFailure=r.resourceFailure();
        }
        std::free(pixels);
    }
    if(handle)++stats.made;
    return handle;
}
// A miss: the image's PICA texels into a fresh texture keyed by
// `identity`: packed here for the formats the game also writes at run time
// (image_pack.hpp), else copied from the image bank (the Mac converted them;
// image_bank.hpp). Frees `scratch`.
bool convert(Renderer& r,const void* identity,const std::uint8_t* head,std::span<const std::uint8_t> bti,std::uint8_t* scratch,
             const std::array<std::uint32_t,8>& print,const void* paletteKey,bool mutablePixels,View& out,
             std::span<const std::uint8_t> texels,std::span<const std::uint8_t> ownPalette,void (*beforeRenderer)(),
             bool intensity=false){
    DUSK_UI_BEGIN("convert");
    imagebank::Shape shape;
    if(!imagebank::shapeOf(bti,shape)){std::free(scratch);return refuse("image format unsupported");}
    const auto source=bti.subspan(shape.dataOffset,shape.sourceBytes);
    const bool packed=imagepack::packable(shape.gxFormat);
    // An indexed image the bank does not hold, packed here through its palette.
    bool indexedHere=false;
    Stored stored{};
    imagebank::Record record;
    if(packed){
        if(!imagepack::storageOf(shape,source,stored)){std::free(scratch);return refuse("image format unsupported");}
        if(intensity)stored=Stored::l8;
    }else{
        const auto key=imagebank::keyOf(shape,source,shape.paletteEntries?
            bti.subspan(shape.paletteOffset,std::size_t(shape.paletteEntries)*2):std::span<const std::uint8_t>{});
        const bool inBank=bank.find(key,record);
        if(!inBank&&imagepack::indexedPackable(shape.gxFormat)&&imagepack::indexedStorageOf(shape,bti,stored)){
            indexedHere=true;
        }else if(!inBank){
            ++bankMissing;
            if(reportedMisses<64){
                ++reportedMisses;char line[200];
                std::snprintf(line,sizeof line,"Native image not in the bank (native/images.dni): format %u %ux%u, %u levels, "
                    "%u colours (format %u), hash %016llx/%08x\n",unsigned(key.gxFormat),unsigned(key.width),unsigned(key.height),
                    unsigned(key.mipCount),unsigned(key.paletteEntries),unsigned(key.paletteFormat),
                    static_cast<unsigned long long>(key.imageHash),unsigned(key.paletteHash));
                log(line);
            }
            std::free(scratch);return refuse(bank.ready()?"image not in the bank":"image bank not open");
        }
        if(!indexedHere){
        stored=record.stored;
        // The chunk comes from the reader thread: this image is left out of
        // the pictures the read takes (not a refusal).
        const auto readsBefore=bank.statistics().chunkReads;
        const bool inMemory=bank.prefetch(record);
        const auto& after=bank.statistics();
        if(after.chunkReads!=readsBefore&&reportedReads<256){
            ++reportedReads;char line[200];
            std::snprintf(line,sizeof line,"Native image bank read by the reader: chunk %u (%lu KiB read so far, reader %lu ms, %lu uses waited)\n",
                unsigned(record.chunk),static_cast<unsigned long>(after.bytesRead>>10),
                static_cast<unsigned long>(after.readerMicroseconds/1000),after.deferred);
            log(line);
        }
        if(!inMemory){std::free(scratch);lastFailure="image bank read pending";++pendingImages;return false;}
        }
    }
    DUSK_UI_LAP("inspect",shape.gxFormat,shape.width,shape.height);
    const unsigned paddedWidth=imagebank::paddedExtent(shape.width),paddedHeight=imagebank::paddedExtent(shape.height);
    const bool halved=stored==Stored::l8&&shape.mipCount==1&&paddedWidth>=16&&paddedHeight>=16;
    TextureInfo texture{std::uint16_t(paddedWidth),std::uint16_t(paddedHeight),nativeFormat(stored),
        Wrap::clamp,Wrap::clamp,true,std::uint8_t(shape.mipCount+halved)};
    const std::size_t bytes=textureBytes(texture),own=imagebank::storedBytes(stored,shape.width,shape.height,shape.mipCount);
    if(!bytes||bytes!=(halved?own+own/4:own)||(!packed&&!indexedHere&&bytes!=record.bytes)){
        std::free(scratch);return refuse("image storage size");
    }
    Entry* slot=vacancy(bytes);
    if(!slot){std::free(scratch);return refuse("image cache full");}
    // Written once into the memory the PICA reads.
    auto fill=[&](std::span<std::byte> storage){
        auto* pixels=reinterpret_cast<std::uint8_t*>(storage.data());
        bool ok;
        if(packed){
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
            auto& trial=imagepack::tileTrial;
            const auto start=svcGetSystemTick();
            ok=imagepack::pack(shape,source,stored,{pixels,bytes},trial.enabled);
            const std::uint64_t ticks=svcGetSystemTick()-start;
            ++packing.images;packing.texels+=paddedWidth*paddedHeight;
            packing.ticks+=ticks;packing.longest=std::max(packing.longest,ticks);
            if(ok && trial.both)packAgain(shape,source,stored,{pixels,own});
            if(ok && trial.requested && shape.gxFormat==0 && shape.width==512 && shape.height==512){
                const unsigned us=unsigned(ticks*1000000/268111856);
                ++trial.large;
                trial.totalUs+=us;
                if(us>trial.peakUs)trial.peakUs=us;
            }
#else
            ok=imagepack::pack(shape,source,stored,{pixels,bytes});
#endif
            if(ok&&halved)imagepack::halve(pixels,paddedWidth,paddedHeight,pixels+own);
            if(ok)++packedImages;
        }
        else if(indexedHere){
            ok=imagepack::packIndexed(shape,bti,stored,{pixels,bytes});
            if(ok)++packedImages;
        }
        else{
            const auto before=bank.statistics();
            ok=bank.fetch(record,pixels);
            if(ok)++bankImages;
            const auto& after=bank.statistics();
            if(after.chunkReads+after.directReads!=before.chunkReads+before.directReads&&reportedReads<256){
                ++reportedReads;char line[200];
                std::snprintf(line,sizeof line,"Native image bank read: chunk %u (%lu KiB read so far in %lu reads, %lu ms); %lu images from the bank, "
                    "%lu from memory\n",unsigned(record.chunk),static_cast<unsigned long>(after.bytesRead>>10),
                    after.chunkReads+after.directReads,static_cast<unsigned long>(after.readMicroseconds/1000),after.fetched,after.fromWindow);
                log(line);
            }
        }
        DUSK_UI_LAP(packed||indexedHere?"pack":"read",shape.gxFormat,shape.width,shape.height);
        if(!ok)lastFailure=packed||indexedHere?"image pack":"image bank read";
        return ok;
    };
    const TextureHandle handle=make(r,texture,fill,beforeRenderer);
    DUSK_UI_LAP("upload",shape.gxFormat,shape.width,shape.height);
    std::free(scratch);
    if(!handle)return refuse(lastFailure);
    Entry e;
    e.header=identity;std::memcpy(e.head.data(),head,32);e.samples=print;e.palette=paletteKey;
    e.texels=texels.data();e.texelBytes=texels.size();e.paletteBytes=ownPalette.data();e.paletteSize=ownPalette.size();
    e.view.texture=handle;e.view.width=shape.width;e.view.height=shape.height;
    e.view.scaleU=float(shape.width)/float(paddedWidth);e.view.scaleV=float(shape.height)/float(paddedHeight);
    e.view.padded=shape.width!=paddedWidth||shape.height!=paddedHeight;
    e.view.mipLevels=shape.mipCount;e.view.intensity=intensity;e.view.halved=halved;
    e.bytes=bytes;e.used=clock;e.live=true;e.mutablePixels=mutablePixels;e.intensity=intensity;e.stored=stored;
    *slot=e;resident+=bytes;++stats.converted;
    hints[hintOf(identity,intensity)]=std::uint8_t(slot-entries.data());
    out=e.view;return true;
}
bool openBank(){
    namespace data=dusk::native::data;
    static std::uint32_t entry;
    entry=data::find(imagebank::fileName);
    imagebank::Source source;
    if(entry!=data::none)source={[](void*,std::uint32_t offset,void* out,std::size_t bytes){return data::read(entry,offset,out,bytes);},
                                 nullptr,data::entries()[entry].raw,[](void*){return data::damagedBlock(entry)!=data::none;}};
    const auto status=bank.open(source);
    char line[120];
    std::snprintf(line,sizeof line,"Native image bank: %s, %u images in %u chunks\n",imagebank::Bank::statusText(status),
                  unsigned(bank.recordCount()),unsigned(bank.chunkCount()));
    log(line);
    return status==imagebank::Bank::Status::ready;
}
BankStatistics bankStatistics(){
    const auto& b=bank.statistics();
    return {packedImages,bankImages,bankMissing,b.chunkReads,b.directReads,b.fromWindow,b.bytesRead,b.readMicroseconds};
}
bool acquire(Renderer& r,const void* header,View& out,const Palette* palette,bool mutablePixels,void (*beforeRenderer)(),bool intensity){
    ++stats.lookups;
    if(!header)return refuse("image header missing");
    if(owner&&owner!=&r)return refuse("image cache renderer");
    owner=&r;
    if(r.statistics().frames+2>clock)clock=r.statistics().frames+2;
    const auto* h=static_cast<const std::uint8_t*>(header);
    intensity=intensity&&h[0]==1; // I8, the one format it changes
    if(Entry* e=find(header,intensity)){
        // Known image: the header bytes and a fresh sample of its stored spans.
        const void* paletteKey=palette?palette->entries.data():nullptr;
        if(e->palette==paletteKey&&sameHead(*e,h)){
            if(sampledNow(*e,mutablePixels,palette?palette->entries:std::span<const std::uint8_t>{})){out=e->view;++stats.hits;return true;}
            std::array<std::uint32_t,8> again;
            fingerprint({e->texels,e->texelBytes},palette&&!palette->entries.empty()?palette->entries:
                        std::span<const std::uint8_t>{e->paletteBytes,e->paletteSize},again);
            if(again==e->samples){e->used=clock;out=e->view;++stats.hits;return true;}
        }
    }
    // Bounds of the texels and palette, from the header (a span as large as
    // the address space; only the parts it names are read).
    dusk::native::BtiInfo info;
    const dusk::native::ResourceSpan whole{h,std::size_t(64u<<20)};
    if(dusk::native::inspectBti(whole,1024,info)!=dusk::native::ResourceStatus::ready)return refuse("image header invalid");
    std::span<const std::uint8_t> texels{info.image.data,info.image.size};
    std::span<const std::uint8_t> ownPalette{info.palette.data,info.palette.size};
    if(palette&&!palette->entries.empty())ownPalette=palette->entries;
    std::array<std::uint32_t,8> print;fingerprint(texels,ownPalette,print);
    if(Entry* e=find(header,intensity)){
        if(!std::memcmp(e->head.data(),h,32)&&e->samples==print&&e->palette==(palette?palette->entries.data():nullptr)){
            e->used=clock;out=e->view;return true;
        }
        ++stats.stale;
        wait(beforeRenderer);
        retire(*e);
    }
    // A header-relative copy when the palette lives elsewhere: header,
    // texels, then that palette (the layout the decoder reads).
    std::uint8_t* scratch=nullptr;
    std::span<const std::uint8_t> bti;
    const std::size_t imageEnd=std::size_t(info.image.data-h)+info.image.size;
    if(palette&&!palette->entries.empty()){
        const std::size_t total=32+info.image.size+palette->entries.size();
        scratch=static_cast<std::uint8_t*>(std::malloc(total));
        if(!scratch)return refuse("image palette scratch");
        std::memcpy(scratch,h,32);
        scratch[9]=std::uint8_t(palette->format);scratch[10]=std::uint8_t(palette->count>>8);scratch[11]=std::uint8_t(palette->count);
        const std::uint32_t paletteAt=std::uint32_t(32+info.image.size);
        for(unsigned n=0;n<4;++n){scratch[12+n]=std::uint8_t(paletteAt>>(24-8*n));scratch[28+n]=std::uint8_t(32u>>(24-8*n));}
        std::memcpy(scratch+32,info.image.data,info.image.size);
        std::memcpy(scratch+paletteAt,palette->entries.data(),palette->entries.size());
        bti={scratch,total};
    }else{
        std::size_t end=imageEnd;
        if(info.palette.size){const std::size_t p=std::size_t(info.palette.data-h)+info.palette.size;if(p>end)end=p;}
        bti={h,end};
    }
    return convert(r,header,h,bti,scratch,print,palette?palette->entries.data():nullptr,mutablePixels,out,texels,
                   palette&&!palette->entries.empty()?std::span<const std::uint8_t>{}:ownPalette,beforeRenderer,intensity);
}
// Texel bytes of a GX image (tiled storage, no mips).
std::size_t gxImageBytes(unsigned format,unsigned w,unsigned h){
    unsigned tw=8,th=8,bits=4;
    switch(format){
    case 0:tw=8;th=8;bits=4;break;          // I4
    case 1:case 2:tw=8;th=4;bits=8;break;   // I8, IA4
    case 3:case 4:case 5:tw=4;th=4;bits=16;break; // IA8, RGB565, RGB5A3
    case 6:tw=4;th=4;bits=32;break;         // RGBA8
    case 14:tw=8;th=8;bits=4;break;         // CMPR
    case 8:tw=8;th=8;bits=4;break;          // C4
    case 9:tw=8;th=4;bits=8;break;          // C8
    case 10:tw=4;th=4;bits=16;break;        // C14X2
    default:return 0;
    }
    const std::size_t pw=(w+tw-1)/tw*tw,ph=(h+th-1)/th*th;
    return pw*ph*bits/8;
}
bool acquireRaw(Renderer& r,const void* texels,unsigned format,unsigned width,unsigned height,View& out,bool mutablePixels,
                void (*beforeRenderer)(),const Palette* palette){
    ++stats.lookups;
    if(!texels||!width||!height||width>1024||height>1024)return refuse("raw image invalid");
    if(owner&&owner!=&r)return refuse("image cache renderer");
    owner=&r;
    if(r.statistics().frames+2>clock)clock=r.statistics().frames+2;
    const std::size_t bytes=gxImageBytes(format,width,height);
    if(!bytes)return refuse("raw image format");
    // Indexed texels need their palette; others take none.
    const bool indexed=format==8||format==9||format==10;
    const unsigned maxColors=format==8?16u:format==9?256u:16384u;
    if(indexed!=(palette!=nullptr))return refuse("raw image palette");
    if(palette&&(palette->format>2||!palette->count||palette->count>maxColors||
                 palette->entries.size()<std::size_t(palette->count)*2))return refuse("raw image palette extent");
    const std::span<const std::uint8_t> colors=palette?palette->entries.first(std::size_t(palette->count)*2):
                                                       std::span<const std::uint8_t>{};
    std::uint8_t head[32]{};
    head[0]=std::uint8_t(format);head[1]=1;head[2]=std::uint8_t(width>>8);head[3]=std::uint8_t(width);
    head[4]=std::uint8_t(height>>8);head[5]=std::uint8_t(height);head[20]=1;head[21]=1;head[24]=1;head[31]=32;
    const std::uint32_t paletteAt=std::uint32_t(32+bytes);
    if(palette){
        // The header names the palette after the texels (the layout acquire's
        // external-palette copy makes for the decoder).
        head[8]=1;head[9]=palette->format;head[10]=std::uint8_t(palette->count>>8);head[11]=std::uint8_t(palette->count);
        for(unsigned n=0;n<4;++n)head[12+n]=std::uint8_t(paletteAt>>(24-8*n));
    }
    const std::span<const std::uint8_t> span{static_cast<const std::uint8_t*>(texels),bytes};
    const void* paletteKey=palette?colors.data():nullptr;
    Entry* const known=find(texels);
    const bool same=known&&known->palette==paletteKey&&sameHead(*known,head);
    if(same&&sampledNow(*known,mutablePixels,colors)){out=known->view;return true;}
    std::array<std::uint32_t,8> print;fingerprint(span,colors,print);
    if(known){
        if(same&&known->samples==print){known->used=clock;out=known->view;return true;}
        ++stats.stale;
        wait(beforeRenderer);
        retire(*known);
    }
    const std::size_t total=32+bytes+colors.size();
    auto* scratch=static_cast<std::uint8_t*>(std::malloc(total));
    if(!scratch)return refuse("raw image scratch");
    std::memcpy(scratch,head,32);std::memcpy(scratch+32,texels,bytes);
    if(!colors.empty())std::memcpy(scratch+paletteAt,colors.data(),colors.size());
    return convert(r,texels,head,{scratch,total},scratch,print,paletteKey,mutablePixels,out,span,colors,beforeRenderer);
}
const Reach* reach(Renderer& r,const View& v){
    if(!v.texture)return nullptr;
    for(unsigned n=0;n<reachOf.size();++n)if(reachOf[n]==v.texture.value)return reaches[n].usable?&reaches[n].reach:nullptr;
    KnownReach& made=reaches[nextReach];made.usable=false;
    reachOf[nextReach]=v.texture.value;nextReach=(nextReach+1)%reachOf.size();
    for(const auto& e:entries)if(e.live&&e.view.texture.value==v.texture.value&&v.mipLevels==1){
        const unsigned w=imagebank::paddedExtent(v.width),h=imagebank::paddedExtent(v.height);
        std::size_t bytes{};
        const auto* level=static_cast<const std::uint8_t*>(r.textureStorage(v.texture,bytes));
        made.usable=level&&bytes>=std::size_t(w)*h*imagebank::bytesPerTexel(e.stored)&&imagepack::reach(e.stored,level,w,h,made.reach);
        break;
    }
    return made.usable?&made.reach:nullptr;
}
// The bytes behind an identity changed (a font cache page): the entry leaves
// the lookup now and is released by the LRU later (no renderer call here).
void forget(const void* identity){
    for(auto& e:entries)if(e.live&&e.header==identity)e.header=nullptr;
}
void invalidate(const void* header){
    for(const bool intensity:{false,true})if(Entry* e=find(header,intensity))retire(*e);
}
void invalidateRange(const void* begin,const void* end){
    const auto low=reinterpret_cast<std::uintptr_t>(begin),high=reinterpret_cast<std::uintptr_t>(end);
    for(auto& e:entries){
        const auto at=reinterpret_cast<std::uintptr_t>(e.header);
        if(e.live&&at>=low&&at<high)retire(e);
    }
}
// The next renderer counts its pictures from the start again.
void forgetAll(){for(auto& e:entries)e=Entry{};reachOf={};owner=nullptr;resident=0;clock=0;}
#if defined(__3DS__) && defined(DUSK_GAME_DIAGNOSTICS)
Packing takePacking(){return std::exchange(packing,{});}
#endif
Statistics statistics(){
    Statistics s=stats;s.resident=0;s.bytes=resident;for(const auto& e:entries)s.resident+=e.live;return s;
}
const char* failure(){return lastFailure;}
Sampler sampler(const View& v,unsigned wrapS,unsigned wrapT,unsigned minFilter,unsigned magFilter){
    Sampler s;
    auto wrap=[&](unsigned w,bool padded){
        // A padded image cannot repeat inside its storage: clamp keeps the
        // authored edge (the GX path refused these draws).
        if(padded)return Wrap::clamp;
        return w==1?Wrap::repeat:w==2?Wrap::mirror:Wrap::clamp;
    };
    s.wrapS=wrap(wrapS,v.padded);
    s.wrapT=wrap(wrapT,v.padded);
    s.magnify=magFilter?Filter::linear:Filter::nearest;
    // Authored minify: near, linear, near-mip-near, linear-mip-near, near-mip-linear, linear-mip-linear.
    s.minify=(minFilter==1||minFilter==3||minFilter==5)?Filter::linear:Filter::nearest;
    s.mipmap=(minFilter==4||minFilter==5)?Filter::linear:Filter::nearest;
    s.firstLevel=0;s.lastLevel=std::uint8_t(v.mipLevels?v.mipLevels-1:0);
    if(minFilter<2)s.lastLevel=0;
    return s;
}
}
