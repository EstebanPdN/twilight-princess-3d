#include "source_material.hpp"
#include "renderer.hpp"
#include <cstring>
namespace dusk::pica {
namespace {
// Canonical bytes of one native program: the active stages field by field
// (no padding), the buffer, the pixel operations.
constexpr std::size_t stageBytes=24,maxKeyBytes=4+6*stageBytes+6+sizeof(SourcePixel);
// Bytes not cleared up front (only `size` of them are written and read).
struct Key {std::array<std::uint8_t,maxKeyBytes+4> bytes;std::uint16_t size{};std::uint32_t hash{};};
void put(Key& k,const void* data,std::size_t n){std::memcpy(k.bytes.data()+k.size,data,n);k.size=std::uint16_t(k.size+n);}
void put(Key& k,std::uint8_t v){k.bytes[k.size++]=v;}
void finish(Key& k){
    while(k.size&3)k.bytes[k.size++]=0;
    std::uint32_t h=2166136261u;
    for(unsigned i=0;i<k.size;i+=4){std::uint32_t w;std::memcpy(&w,k.bytes.data()+i,4);h=(h^w)*0x9E3779B1u;h^=h>>15;}
    k.hash=h;
}
Key keyOf(const NativeProgram& n,const SourcePixel& p){
    Key k;
    put(k,std::uint8_t(0xfe));put(k,n.stageCount);put(k,n.textureMask);put(k,std::uint8_t(n.perDrawFog));
    const unsigned stages=n.stageCount<=6?n.stageCount:6;
    for(unsigned i=0;i<stages;++i){
        const auto& s=n.stages[i];
        put(k,s.rgb.data(),3);put(k,s.alpha.data(),3);put(k,s.rgbOperand.data(),3);put(k,s.alphaOperand.data(),3);
        put(k,&s.rgbFunction,1);put(k,&s.alphaFunction,1);put(k,&s.constant,4);put(k,s.constantBindings.data(),4);
        put(k,s.rgbScale);put(k,s.alphaScale);
    }
    put(k,n.bufferRgbMask);put(k,n.bufferAlphaMask);put(k,&n.bufferColor,4);
    SourcePixel pixel=p;std::memset(pixel.reserved,0,sizeof(pixel.reserved));put(k,&pixel,sizeof(pixel));
    finish(k);return k;
}
// fill: a number of its own for every material an entry has held.
struct Entry {Key key;CompiledSource value;std::uint64_t used{};std::uint32_t fill{};bool live{};};
constexpr unsigned cacheSize=96;
std::array<Entry,cacheSize> cache{};
std::uint32_t fills{};
Entry* answered{}; // the last answer of cached() or recallLook
std::array<std::uint8_t,128> hints{};
std::uint64_t clock{},drawnUpTo{}; // drawnUpTo: the clock at the last looksDrawn
SourceStatistics stats{};
Renderer* cacheOwner{};

// Authored compare (never, less, equal, lequal, greater, nequal, gequal, always).
bool passes(unsigned compare,unsigned value,unsigned reference){
    switch(compare){
    case 0:return false;case 1:return value<reference;case 2:return value==reference;case 3:return value<=reference;
    case 4:return value>reference;case 5:return value!=reference;case 6:return value>=reference;default:return true;
    }
}
// The authored two-sided alpha test as one native comparison, when one
// exists that passes exactly the same 256 values (as the Mac converter does).
bool alphaTest(const SourcePixel& p,Compare& compare,std::uint8_t& reference,bool& never){
    std::array<bool,256> truth{};
    for(unsigned v=0;v<256;++v){
        const bool x=passes(p.alphaCompare0,v,p.alphaReference0),y=passes(p.alphaCompare1,v,p.alphaReference1);
        switch(p.alphaOp&3){case 0:truth[v]=x&&y;break;case 1:truth[v]=x||y;break;case 2:truth[v]=x!=y;break;default:truth[v]=x==y;}
    }
    bool any=false,all=true;for(bool t:truth){any|=t;all&=t;}
    never=!any;
    if(all||!any){compare=Compare::always;reference=0;return true;}
    // One side that cannot change the result: the other side's own compare.
    static constexpr Compare direct[8]={Compare::never,Compare::less,Compare::equal,Compare::lessEqual,
        Compare::greater,Compare::notEqual,Compare::greaterEqual,Compare::always};
    const bool and_=(p.alphaOp&3)==0,or_=(p.alphaOp&3)==1;
    if((and_&&p.alphaCompare1==7)||(or_&&p.alphaCompare1==0)){compare=direct[p.alphaCompare0&7];reference=p.alphaReference0;return true;}
    if((and_&&p.alphaCompare0==7)||(or_&&p.alphaCompare0==0)){compare=direct[p.alphaCompare1&7];reference=p.alphaReference1;return true;}
    // Native compare codes, tried for every reference.
    constexpr Compare order[]={Compare::greaterEqual,Compare::greater,Compare::lessEqual,Compare::less,Compare::equal,Compare::notEqual};
    for(Compare c:order)for(unsigned r=0;r<256;++r){
        bool same=true;
        for(unsigned v=0;v<256&&same;++v){
            bool t=false;
            switch(c){
            case Compare::greaterEqual:t=v>=r;break;case Compare::greater:t=v>r;break;case Compare::lessEqual:t=v<=r;break;
            case Compare::less:t=v<r;break;case Compare::equal:t=v==r;break;case Compare::notEqual:t=v!=r;break;default:break;
            }
            same=t==truth[v];
        }
        if(same){compare=c;reference=std::uint8_t(r);return true;}
    }
    return false;
}
bool pixelOps(const SourcePixel& p,Material& m,bool& nothing){
    // Blend. GX's colour factor codes 2/3 mean the destination colour as a
    // source factor and the source colour as a destination factor.
    static constexpr BlendFactor factors[8]={BlendFactor::zero,BlendFactor::one,BlendFactor::sourceColor,BlendFactor::oneMinusSourceColor,
        BlendFactor::sourceAlpha,BlendFactor::oneMinusSourceAlpha,BlendFactor::destinationAlpha,BlendFactor::oneMinusDestinationAlpha};
    if(p.blendSource>7||p.blendDestination>7)return false;
    m.blend=Blend::custom;
    auto& b=m.customBlend;
    switch(p.blendType){
    case 0:b={BlendEquation::add,BlendEquation::add,BlendFactor::one,BlendFactor::zero,BlendFactor::one,BlendFactor::zero};break;
    case 1:{
        BlendFactor s=factors[p.blendSource],d=factors[p.blendDestination];
        if(p.blendSource==2)s=BlendFactor::destinationColor;
        if(p.blendSource==3)s=BlendFactor::oneMinusDestinationColor;
        const BlendFactor sa=s==BlendFactor::destinationColor?BlendFactor::destinationAlpha:s==BlendFactor::oneMinusDestinationColor?BlendFactor::oneMinusDestinationAlpha:s;
        const BlendFactor da=d==BlendFactor::sourceColor?BlendFactor::sourceAlpha:d==BlendFactor::oneMinusSourceColor?BlendFactor::oneMinusSourceAlpha:d;
        b={BlendEquation::add,BlendEquation::add,s,d,sa,da};break;
    }
    case 3:b={BlendEquation::reverseSubtract,BlendEquation::reverseSubtract,BlendFactor::one,BlendFactor::one,BlendFactor::one,BlendFactor::one};break;
    default:
        // Logic operations: copy is the plain write; the others are refused.
        if(p.logicOp!=3)return false;
        b={BlendEquation::add,BlendEquation::add,BlendFactor::one,BlendFactor::zero,BlendFactor::one,BlendFactor::zero};
    }
    bool never=false;
    if(!alphaTest(p,m.alpha,m.alphaReference,never))return false;
    // Depth: the native clip depth is reversed (Tools/3ds/j3d_native_materials.py).
    static constexpr Compare depth[8]={Compare::never,Compare::greater,Compare::equal,Compare::greaterEqual,
        Compare::less,Compare::notEqual,Compare::lessEqual,Compare::always};
    if(p.depthCompare>7||p.cull>3)return false;
    m.depth=depth[p.depthCompare];m.depthTest=p.depthTest;m.depthWrite=p.depthWrite&&p.depthTest;
    // The packed geometry keeps the authored winding (j3d_native_materials.py).
    static constexpr Cull culls[3]={Cull::none,Cull::back,Cull::front};
    m.cull=p.cull<3?culls[p.cull]:Cull::none;
    m.colorWrite=p.colorWrite;m.alphaWrite=p.alphaWrite;
    nothing=never||p.cull==3;
    return true;
}
}
namespace {
// The cache of native programs; `lower` fills the native material of a
// miss (and the unit map), false when it refuses.
template<class Lower> bool cached(Renderer& r,const Key& key,CompiledSource& out,SourceError& e,void (*beforeRenderer)(),Lower lower){
    if(cacheOwner&&cacheOwner!=&r){e=SourceError::backend;return false;}
    cacheOwner=&r;
    ++stats.lookups;
    Entry* victim=nullptr;
    auto same=[&](const Entry& entry){
        return entry.live&&entry.key.hash==key.hash&&entry.key.size==key.size&&!std::memcmp(entry.key.bytes.data(),key.bytes.data(),key.size);
    };
    {Entry& hinted=cache[hints[key.hash&127u]%cacheSize];
     if(same(hinted)){hinted.used=++clock;out=hinted.value;answered=&hinted;return true;}}
    for(auto& entry:cache){
        if(same(entry)){
            hints[key.hash&127u]=std::uint8_t(&entry-cache.data());
            entry.used=++clock;out=entry.value;answered=&entry;return true;
        }
        if(!victim||(!entry.live&&victim->live)||(entry.live==victim->live&&entry.used<victim->used))victim=&entry;
    }
    Material m;CompiledSource value;
    if(!lower(m,value)){++stats.refused;return false;}
    const auto wait=[&]{if(beforeRenderer){beforeRenderer();beforeRenderer=nullptr;looksDrawn();++stats.waited;}};
    if(newLooksWait)wait();
    // A free slot of the renderer needs no wait: no queued draw names it.
    if(!victim->live)value.material=r.admitMaterial(m);
    if(!value.material){
        // This cache is full, or the models hold every slot: the look not
        // asked for the longest gives its own, there and then (a released
        // slot is free only at the next picture, and the draw was lost). The
        // queued draws may still name it if this picture asked for it.
        for(auto& entry:cache)if(entry.live&&(!victim->live||entry.used<victim->used))victim=&entry;
        if(victim->live){
            if(victim->used>drawnUpTo)wait();
            value.material=r.admitMaterial(m,victim->value.material);
            stats.evicted+=bool(value.material);
        }
    }
    if(!value.material){e=validateMaterial(m)?SourceError::full:SourceError::backend;++stats.refused;++stats.reasons[17];return false;}
    victim->key=key;victim->value=value;victim->used=++clock;victim->live=true;victim->fill=++fills;
    hints[key.hash&127u]=std::uint8_t(victim-cache.data());
    ++stats.compiles;out=value;answered=victim;return true;
}
bool lowerNative(const NativeProgram& n,const SourcePixel& p,Material& m,CompiledSource& out,SourceError& error){
    const unsigned mask=n.textureMask;
    // The fog the draw supplies takes the last combiner stage.
    const bool fog=n.perDrawFog||p.perDrawFog;
    if(!n.stageCount||n.stageCount>(fog?5u:6u)||(mask!=0&&mask!=1&&mask!=3&&mask!=7)){
        error=SourceError::combiner;++stats.reasons[15];return false;
    }
    m=Material{};
    m.stageCount=n.stageCount;
    for(unsigned i=0;i<n.stageCount;++i)m.stages[i]=n.stages[i];
    m.textureMask=mask;m.perDrawFog=fog;
    m.bufferRgbMask=n.bufferRgbMask;m.bufferAlphaMask=n.bufferAlphaMask;m.bufferColor=n.bufferColor;
    out.units=std::uint8_t(mask==7?3:mask==3?2:mask);
    for(unsigned i=0;i<out.units;++i){out.maps[i]=std::uint8_t(i);out.coordinates[i]=std::uint8_t(i);}
    out.rasterRead=0;
    for(unsigned i=0;i<n.stageCount;++i)for(unsigned k=0;k<3;++k){
        if(n.stages[i].rgb[k]==Source::primary)out.rasterRead|=1;
        if(n.stages[i].alpha[k]==Source::primary)out.rasterRead|=2;
    }
    // JPA 01b2 masks two textures, then compares A >= high XNOR
    // A <= low. For disjoint tails this selects low < A < high.
    // Save stage 1's alpha. Amplify max(A-(high-1),0) by 4*8*8 so
    // even a one-byte excess becomes 255. Subtracting this gate from
    // the saved alpha leaves all in-band blend weights untouched.
    auto pixel=p;
    if(n.stageCount==2 && mask==3 && !n.bufferAlphaMask && p.alphaOp==3 &&
       p.alphaCompare0==6 && p.alphaCompare1==3 && p.alphaReference0>p.alphaReference1+1){
        m.stageCount=6;
        m.bufferAlphaMask=1u<<1;
        auto& excess=m.stages[2];
        excess.alphaFunction=Combine::subtract;
        excess.alpha={Source::previous,Source::constant,Source::primary};
        excess.alphaScale=2;
        excess.constant=std::uint32_t(p.alphaReference0-1)<<24;
        for(unsigned k:{3u,4u}){
            m.stages[k].alphaFunction=Combine::add;
            m.stages[k].alpha={Source::previous,Source::previous,Source::primary};
            m.stages[k].alphaScale=2;
        }
        m.stages[5].alphaFunction=Combine::subtract;
        m.stages[5].alpha={Source::buffer,Source::previous,Source::primary};
        pixel.alphaCompare0=4;
        pixel.alphaReference0=p.alphaReference1;
        pixel.alphaCompare1=7;
        pixel.alphaOp=0;
    }
    if(!pixelOps(pixel,m,out.nothing)){error=SourceError::pixel;++stats.reasons[16];return false;}
    return true;
}
}
bool compileNative(Renderer& r,const NativeProgram& n,const SourcePixel& p,CompiledSource& out,SourceError* error,void (*beforeRenderer)()){
    SourceError none=SourceError::none;SourceError& e=error?*error:none;e=SourceError::none;
    return cached(r,keyOf(n,p),out,e,beforeRenderer,[&](Material& m,CompiledSource& value){return lowerNative(n,p,m,value,e);});
}
bool lookProgram(const SourceCombiner& c,const SourcePixel& p,NativeProgram& n,MaterialParameters& parameters,
                 std::array<std::uint8_t,3>& maps,std::array<std::uint8_t,3>& coordinates,LookKey* missKey){
    LookEntry e;
    if(!looks::find(c,e,missKey))return false;
    n=NativeProgram{};
    n.stageCount=e.stageCount;n.textureMask=e.textureMask;n.perDrawFog=p.perDrawFog;
    for(unsigned i=0;i<e.stageCount;++i)n.stages[i]=e.stages[i];
    n.bufferRgbMask=e.bufferRgbMask;n.bufferAlphaMask=e.bufferAlphaMask;n.bufferColor=e.bufferColor;
    lookParameters(c,parameters);
    maps=e.maps;coordinates=e.coordinates;
    return true;
}
namespace {
// What lookKey, the banks and keyOf read of an authored program, as it is:
// the stages in use, then the swap tables, the pixel operations, and in one
// word the stage count, which values are set and which registers leave 0..255
// (all of them; lookKey asks for the ones read before a stage writes them).
constexpr unsigned seenStages=4,seenLooks=32,stageWords=sizeof(LookStage)/4,fixedWords=4+sizeof(SourcePixel)/4+1;
static_assert(sizeof(LookStage)==32&&sizeof(SourcePixel)%4==0);
struct SeenLook {
    std::array<std::uint32_t,seenStages*stageWords+fixedWords> words;
    std::uint32_t fill;
    std::uint8_t entry;
    std::array<std::uint8_t,3> maps,coordinates;
};
std::array<SeenLook,seenLooks> seenLook{};
struct LookWords {const std::uint8_t* stages;unsigned count;std::array<std::uint32_t,fixedWords> fixed;std::uint32_t hash;};
bool lookWords(const SourceCombiner& c,const SourcePixel& p,LookWords& w){
    if(c.stageCount<1||c.stageCount>seenStages)return false;
    w.stages=reinterpret_cast<const std::uint8_t*>(c.stages.data());w.count=c.stageCount*stageWords;
    std::memcpy(w.fixed.data(),c.swaps.data(),16);
    std::memcpy(w.fixed.data()+4,&p,sizeof p);
    std::uint32_t outside=0;
    for(unsigned r=1;r<4;++r){
        std::uint32_t v[2];std::memcpy(v,c.colors[r].data(),8);
        outside|=std::uint32_t(((v[0]|v[1])&0xff00ff00u)!=0)<<r;
    }
    w.fixed[fixedWords-1]=c.stageCount|std::uint32_t(c.colorValid)<<8|std::uint32_t(c.konstValid)<<16|std::uint32_t(c.swapValid&15u)<<24|outside<<28;
    std::uint32_t h=2166136261u;
    for(unsigned i=0;i<w.count;++i){std::uint32_t v;std::memcpy(&v,w.stages+4*i,4);h=(h^v)*0x9E3779B1u;h^=h>>15;}
    for(const std::uint32_t v:w.fixed){h=(h^v)*0x9E3779B1u;h^=h>>15;}
    w.hash=h;
    return true;
}
bool sameLook(const SeenLook& seen,const LookWords& w){
    std::uint32_t differs=0;
    for(unsigned i=0;i<fixedWords;++i)differs|=seen.words[i]^w.fixed[i];
    if(differs)return false;
    for(unsigned i=0;i<w.count;++i){std::uint32_t v;std::memcpy(&v,w.stages+4*i,4);differs|=seen.words[fixedWords+i]^v;}
    return !differs;
}
}
bool recallLook(Renderer& r,const SourceCombiner& c,const SourcePixel& p,CompiledSource& out){
    LookWords w;
    if(cacheOwner!=&r||!lookWords(c,p,w))return false;
    const SeenLook& seen=seenLook[w.hash%seenLooks];
    Entry& entry=cache[seen.entry];
    if(!entry.live||entry.fill!=seen.fill||!sameLook(seen,w))return false;
    ++stats.lookups;
    entry.used=++clock;answered=&entry;
    out=entry.value;out.maps=seen.maps;out.coordinates=seen.coordinates;
    return true;
}
void rememberLook(const SourceCombiner& c,const SourcePixel& p,const CompiledSource& compiled){
    LookWords w;
    if(!answered||!lookWords(c,p,w))return;
    SeenLook& seen=seenLook[w.hash%seenLooks];
    std::memcpy(seen.words.data(),w.fixed.data(),sizeof w.fixed);
    std::memcpy(seen.words.data()+fixedWords,w.stages,4*w.count);
    seen.entry=std::uint8_t(answered-cache.data());seen.fill=answered->fill;
    seen.maps=compiled.maps;seen.coordinates=compiled.coordinates;
}
LookPlace lastLook(){return answered?LookPlace{answered->fill,std::uint8_t(answered-cache.data())}:LookPlace{};}
bool askLook(LookPlace look){
    Entry& entry=cache[look.entry%cacheSize];
    if(!entry.live||entry.fill!=look.fill)return false;
    ++stats.lookups;
    entry.used=++clock; // in use in this picture: a new look that wants the slot waits
    return true;
}
void looksDrawn(){drawnUpTo=clock;}
void forgetCompiledSources(){for(auto& entry:cache)entry.live=false;cacheOwner=nullptr;}
SourceStatistics sourceStatistics(){
    SourceStatistics s=stats;s.resident=0;for(const auto& entry:cache)s.resident+=entry.live;return s;
}
SourceCombiner passColor(){
    SourceCombiner c{};c.stageCount=1;c.channelCount=1;
    auto& s=c.stages[0];
    s.color={15,15,15,10};s.alpha={7,7,7,5}; // RASC, RASA
    s.colorOp={0,0,0,1,0};s.alphaOp={0,0,0,1,0};
    s.raster=0;s.textureEnabled=false;
    c.swaps={{{0,1,2,3},{0,1,2,3},{0,1,2,3},{0,1,2,3}}};c.swapValid=15;
    return c;
}
SourceCombiner modulateTexture(){
    SourceCombiner c=passColor();c.texgenCount=1;
    auto& s=c.stages[0];
    s.color={15,8,10,15};s.alpha={7,4,5,7}; // TEXC*RASC, TEXA*RASA
    s.textureEnabled=true;s.texture=0;s.coordinate=0;
    return c;
}
SourceCombiner replaceTexture(){
    SourceCombiner c=modulateTexture();
    auto& s=c.stages[0];
    s.color={15,15,15,8};s.alpha={7,7,7,4};
    return c;
}
SourcePixel blendedPixel(){
    SourcePixel p;p.blendType=1;p.blendSource=4;p.blendDestination=5;p.logicOp=3;
    p.depthTest=false;p.depthWrite=false;p.cull=0;p.colorWrite=true;p.alphaWrite=false;
    return p;
}
}
