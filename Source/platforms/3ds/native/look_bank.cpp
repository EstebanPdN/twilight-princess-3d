#include "look_bank.hpp"
#include "bank_bytes.hpp"
#include "pack.hpp"
#include <cstring>
#include <span>
namespace dusk::pica {
namespace {
constexpr std::uint8_t magic[8]={'D','U','S','K','L','K','0','1'};
constexpr std::uint32_t version=1;
constexpr std::size_t headerBytes=32,recordBytes=168,stageRecordBytes=24,maxBankBytes=1u<<20;
// The look bank the game code's own programs need (native_look_shapes.py).
alignas(4) constexpr std::uint8_t builtinBytes[]={
#include "look_bank_builtin.inc"
};
std::uint32_t u32(const std::uint8_t* p){std::uint32_t v;std::memcpy(&v,p,4);return v;}
std::uint16_t u16(const std::uint8_t* p){std::uint16_t v;std::memcpy(&v,p,2);return v;}
bool samplesTexture(const LookStage& s){
    if(!s.textureEnabled)return false;
    for(auto c:s.color)if(c==8||c==9)return true;
    for(auto a:s.alpha)if(a==4)return true;
    return false;
}
bool readsRaster(const LookStage& s){
    for(auto c:s.color)if(c==10||c==11)return true;
    for(auto a:s.alpha)if(a==5)return true;
    return false;
}
bool readsKonstColor(const LookStage& s){for(auto c:s.color)if(c==14)return true;return false;}
bool readsKonstAlpha(const LookStage& s){for(auto a:s.alpha)if(a==6)return true;return false;}
// The konst colour a selector reads (12..31), or 4 for the fixed fractions.
unsigned konstOf(unsigned selector){return selector<12||selector>31?4u:selector<16?(selector-12)%4:(selector-16)%4;}
bool fail(LookKeyError* out,LookKeyError e){if(out)*out=e;return false;}
}
std::uint32_t lookHash(const std::uint8_t* p,std::size_t n){
    std::uint32_t h=2166136261u;
    for(std::size_t i=0;i<n;++i)h=(h^p[i])*16777619u;
    return h;
}
bool lookKey(const LookSource& c,LookKey& k,LookKeyError* error){
    if(error)*error=LookKeyError::none;
    const unsigned n=c.stageCount;
    if(n<1||n>16)return fail(error,LookKeyError::stageCount);
    // Registers 1..3 read before a stage writes them (their sign picks the variant).
    unsigned writtenRgb=0,writtenAlpha=0,initial=0;
    for(unsigned i=0;i<n;++i){
        const LookStage& s=c.stages[i];
        if(s.indirect)return fail(error,LookKeyError::indirect);
        for(auto code:s.color)if(code<8){
            const unsigned r=code/2u;
            if(!((code&1?writtenAlpha:writtenRgb)>>r&1u))initial|=1u<<r;
        }
        for(auto code:s.alpha)if(code<4&&!(writtenAlpha>>code&1u))initial|=1u<<code;
        if(samplesTexture(s)&&!(c.swapValid>>s.textureSwap&1u))return fail(error,LookKeyError::swapTable);
        if(readsRaster(s)&&!(c.swapValid>>s.rasterSwap&1u))return fail(error,LookKeyError::swapTable);
        const unsigned kc=konstOf(s.konstColor),ka=konstOf(s.konstAlpha);
        if(readsKonstColor(s)&&kc<4&&!(c.konstValid>>kc&1u))return fail(error,LookKeyError::konst);
        if(readsKonstAlpha(s)&&ka<4&&!(c.konstValid>>ka&1u))return fail(error,LookKeyError::konst);
        writtenRgb|=1u<<(s.colorOp.output&3);writtenAlpha|=1u<<(s.alphaOp.output&3);
    }
    if(initial&1u)return fail(error,LookKeyError::initialPrevious);
    std::uint8_t signedMask=0;
    for(unsigned r=1;r<4;++r)if(initial>>r&1u){
        if(!(c.colorValid>>r&1u))return fail(error,LookKeyError::registerUnset);
        for(auto v:c.colors[r])if(v<0||v>255){signedMask=std::uint8_t(signedMask|(1u<<(r-1)));break;}
    }
    std::uint8_t* out=k.bytes.data();
    *out++=std::uint8_t(n);*out++=signedMask;
    for(unsigned i=0;i<n;++i){
        const LookStage& s=c.stages[i];
        std::memcpy(out,s.color.data(),4);std::memcpy(out+4,s.alpha.data(),4);out+=8;
        for(const LookOperation* o:{&s.colorOp,&s.alphaOp}){
            *out++=o->operation;*out++=o->bias;*out++=o->scale;*out++=o->clamp;*out++=o->output;
        }
        if(samplesTexture(s)){*out++=s.texture;*out++=s.coordinate;std::memcpy(out,c.swaps[s.textureSwap&3].data(),4);}
        else{*out++=255;*out++=255;std::memset(out,0,4);}
        out+=4;
        if(readsRaster(s)){*out++=s.raster;std::memcpy(out,c.swaps[s.rasterSwap&3].data(),4);}
        else{*out++=255;std::memset(out,0,4);}
        out+=4;
        *out++=readsKonstColor(s)?s.konstColor:255;
        *out++=readsKonstAlpha(s)?s.konstAlpha:255;
    }
    k.size=std::uint16_t(out-k.bytes.data());
    k.hash=lookHash(k.bytes.data(),k.size);
    return true;
}
void lookParameters(const LookSource& c,MaterialParameters& p){
    p=MaterialParameters{};
    for(unsigned r=0;r<3;++r){
        std::uint32_t packed=0;
        for(unsigned ch=0;ch<4;++ch){
            const int v=c.colors[r+1][ch];
            p.registers[r*4+ch]=std::int16_t(v);
            packed|=std::uint32_t(v<0?0:v>255?255:v)<<(8*ch);
        }
        p.colors[r]=packed;
    }
    for(unsigned k=0;k<4;++k){
        p.colors[3+k]=std::uint32_t(c.konst[k][0])|std::uint32_t(c.konst[k][1])<<8|std::uint32_t(c.konst[k][2])<<16|std::uint32_t(c.konst[k][3])<<24;
    }
    p.suppliedMask=std::uint8_t(((c.colorValid>>1)&7u)|((c.konstValid&15u)<<3));
}
namespace {
bool stageValid(const std::uint8_t* s){
    for(unsigned i=0;i<6;++i)if(s[i]>6)return false;                 // Source
    for(unsigned i=6;i<9;++i)if(s[i]>9)return false;                 // ColorOperand
    for(unsigned i=9;i<12;++i)if(s[i]>7)return false;                // AlphaOperand
    if(s[12]>8||s[13]>8||s[14]>2||s[15]>2)return false;               // Combine, scales
    for(unsigned i=20;i<24;++i)if(s[i]>maxParameterBinding)return false;
    return true;
}
void readStage(const std::uint8_t* s,Stage& out){
    for(unsigned i=0;i<3;++i){
        out.rgb[i]=Source(s[i]);out.alpha[i]=Source(s[3+i]);
        out.rgbOperand[i]=ColorOperand(s[6+i]);out.alphaOperand[i]=AlphaOperand(s[9+i]);
    }
    out.rgbFunction=Combine(s[12]);out.alphaFunction=Combine(s[13]);
    out.rgbScale=s[14];out.alphaScale=s[15];
    out.constant=u32(s+16);
    for(unsigned i=0;i<4;++i)out.constantBindings[i]=s[20+i];
}
bool bankFail(LookBankError* out,LookBankError e){if(out)*out=e;return false;}
}
bool LookBank::open(const std::uint8_t* data,std::size_t bytes,LookBankError* error){
    if(error)*error=LookBankError::none;
    data_=nullptr;count_=0;
    if(!data||bytes<headerBytes||bytes>maxBankBytes)return bankFail(error,LookBankError::size);
    if(std::memcmp(data,magic,8))return bankFail(error,LookBankError::magic);
    if(u32(data+8)!=version)return bankFail(error,LookBankError::version);
    const std::uint32_t total=u32(data+12),count=u32(data+16),blobAt=u32(data+20),blobBytes=u32(data+24),crc=u32(data+28);
    if(total!=bytes||count<1||count>65535||blobAt!=headerBytes+recordBytes*count||std::size_t(blobAt)+blobBytes!=total)
        return bankFail(error,LookBankError::layout);
    const auto* b=reinterpret_cast<const std::byte*>(data);
    if(crc32(std::span<const std::byte>(b,28),std::span<const std::byte>(b+headerBytes,bytes-headerBytes))!=crc)
        return bankFail(error,LookBankError::crc);
    const std::uint8_t* blob=data+blobAt;
    const std::uint8_t* previousKey=nullptr;std::uint16_t previousSize=0;std::uint32_t previousHash=0;
    for(std::uint32_t i=0;i<count;++i){
        const std::uint8_t* r=data+headerBytes+recordBytes*i;
        const std::uint32_t hash=u32(r),offset=u32(r+4);const std::uint16_t size=u16(r+8);
        const unsigned stages=r[10],mask=r[11];
        if(size<2+lookKeyStageBytes||size>maxLookKeyBytes||std::size_t(offset)+size>blobBytes)return bankFail(error,LookBankError::record);
        const std::uint8_t* key=blob+offset;
        if(lookHash(key,size)!=hash||key[0]<1||key[0]>16||size!=2+lookKeyStageBytes*key[0])return bankFail(error,LookBankError::record);
        if(stages<1||stages>6||(mask!=0&&mask!=1&&mask!=3&&mask!=7))return bankFail(error,LookBankError::record);
        for(unsigned u=0;u<3;++u)if(r[14+u]>7||r[17+u]>7)return bankFail(error,LookBankError::record);
        for(unsigned s=0;s<6;++s)if(!stageValid(r+24+stageRecordBytes*s))return bankFail(error,LookBankError::record);
        if(previousKey){
            // Sorted by hash, then by key bytes; no key twice.
            int order=hash<previousHash?-1:hash>previousHash?1:0;
            if(!order){
                order=std::memcmp(previousKey,key,previousSize<size?previousSize:size);
                order=order?-order:(size>previousSize?1:size<previousSize?-1:0);
            }
            if(order<=0)return bankFail(error,LookBankError::order);
        }
        previousKey=key;previousSize=size;previousHash=hash;
    }
    data_=data;count_=count;
    return true;
}
bool LookBank::entry(unsigned index,LookEntry& out,const std::uint8_t** key,std::uint16_t* keySize)const{
    if(!data_||index>=count_)return false;
    const std::uint8_t* r=data_+headerBytes+recordBytes*index;
    out=LookEntry{};
    out.stageCount=r[10];out.textureMask=r[11];
    out.units=std::uint8_t(out.textureMask==7?3:out.textureMask==3?2:out.textureMask);
    out.bufferRgbMask=r[12];out.bufferAlphaMask=r[13];
    for(unsigned u=0;u<3;++u){out.maps[u]=r[14+u];out.coordinates[u]=r[17+u];}
    out.bufferColor=u32(r+20);
    for(unsigned s=0;s<out.stageCount;++s)readStage(r+24+stageRecordBytes*s,out.stages[s]);
    if(key)*key=data_+u32(data_+20)+u32(r+4);
    if(keySize)*keySize=u16(r+8);
    return true;
}
bool LookBank::find(const LookKey& k,LookEntry& out)const{
    if(!data_)return false;
    // First record with hash >= k.hash.
    unsigned lo=0,hi=count_;
    while(lo<hi){
        const unsigned mid=(lo+hi)/2;
        if(u32(data_+headerBytes+recordBytes*mid)<k.hash)lo=mid+1;else hi=mid;
    }
    const std::uint8_t* blob=data_+u32(data_+20);
    for(unsigned i=lo;i<count_;++i){
        const std::uint8_t* r=data_+headerBytes+recordBytes*i;
        if(u32(r)!=k.hash)break;
        if(u16(r+8)==k.size&&!std::memcmp(blob+u32(r+4),k.bytes.data(),k.size))return entry(i,out);
    }
    return false;
}
namespace looks {
namespace {
LookBank builtin,card;
BankBytes cardImage;
Statistics stats{};
}
bool initializeFrom(const std::uint8_t* cardData,std::size_t cardBytes){
    reset();
    if(!builtin.open(builtinBytes,sizeof(builtinBytes)))return false;
    if(cardData&&!card.open(cardData,cardBytes)){builtin=LookBank{};return false;}
    stats.builtin=builtin.count();stats.card=card.count();
    return true;
}
bool initialize(){
    if(builtin.ready())return true;
    if(!cardImage.open("looks.dnl"))return false;
    return initializeFrom(reinterpret_cast<const std::uint8_t*>(cardImage.data),cardImage.size);
}
void reset(){builtin=LookBank{};card=LookBank{};stats=Statistics{};}
bool ready(){return builtin.ready();}
bool find(const LookSource& source,LookEntry& out,LookKey* missKey){
    LookKey local;LookKey& k=missKey?*missKey:local;
    if(!lookKey(source,k)){k.size=0;++stats.noKey;return false;}
    if(builtin.find(k,out)||card.find(k,out)){++stats.found;return true;}
    ++stats.missing;
    return false;
}
Statistics statistics(){return stats;}
const LookBank& builtinBank(){return builtin;}
}
}
