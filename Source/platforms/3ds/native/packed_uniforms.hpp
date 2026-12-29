#pragma once
#include "contracts.hpp"
#include <algorithm>
#include <cstring>
#include <type_traits>
// A DrawUniforms record as it travels through the draw queue: the scalar
// fields, then only the sections that differ from a default-initialized
// record, and of the palette, point lights and warps only the entries their
// counts make readable. A full record is ~1.7 KB on the console; a typical
// model slot packs to a few hundred bytes.
//
// What is read where (renderer.cpp emit, contracts.cpp uniformsRefusal,
// model.cpp preflight, warpStream, rememberCaster): palette rows below
// 3*count (count 1..16, 1..8 with normal rows, else the record is refused
// before any row is read; normal rows only when the palette's form is rows);
// points below pointCount (more than eight is refused); warps below
// min(warpCount,2); every other field whole. A packed record therefore
// rebuilds every field that is read exactly (bytes copied, so -0.0 and NaN
// payloads too); the rows past those counts are left as they were.
//
// Producer contract (copyGamePalette, foliage, the tests): a producer that
// sets palette.count writes every palette row below 3*count it relies on
// and writes no row it does not count; the same for points and warps. The
// reusable records below are reset to the default value of everything a
// producer may have changed, so a producer that relies on a default field
// still finds it.
namespace dusk::pica::packed {
static_assert(std::is_trivially_copyable_v<DrawUniforms>&&std::is_trivially_copyable_v<UnitWarp>);
// A new DrawUniforms field must get a place in Head or in a section below.
// PointLight, UnitWarp, LinearFog and the other section types travel whole
// (sizeof), so a field added inside one of them needs no change here; this
// size check only catches a new member of DrawUniforms itself.
static_assert(sizeof(DrawUniforms)-maxLights*sizeof(PointLight)==(sizeof(void*)==4?1716-216:1724-216),"DrawUniforms changed: update packed_uniforms.hpp");
enum Section:std::uint32_t {
    viewProjection=1u<<0,lights=1u<<1,fog=1u<<2,projective=1u<<3,material=1u<<4,
    uv0=1u<<5,      // uv1 1<<6, uv2 1<<7
    sampler0=1u<<8, // sampler1 1<<9, sampler2 1<<10
    wholeSections=(1u<<11)-1,
};
// Reset bookkeeping (not in a record): the sections and the entries of the
// counted arrays a record may hold away from their default value.
struct Dirty {
    std::uint32_t sections{};
    std::uint8_t paletteBones{},points{},warps{};
    bool everything{}; // A failed producer: unknown, reset the whole record.
    std::uint8_t paletteNormals{};
};
// Leads every packed record (word aligned, its size a multiple of 4).
struct Head {
    std::uint32_t bytes{};    // This record, Head included.
    std::uint32_t sections{}; // Section bits present after the palette.
    std::uint32_t paletteCount{},channelColor{},channelMask{},pointCount{},motionWidth{};
    float motionPhase{};
    std::array<float,3> ambient{};
    std::uint16_t warpRefusals{};
    std::uint8_t lit{},samplerMask{},warpCount{},alphaLit{},alphaAmbient{},flags{};
};
static_assert(sizeof(Head)%4==0&&alignof(Head)==4);
constexpr std::uint8_t mirrored = 1u << 3;
// Bits 4-5 of the flags (at most 2: unpack refuses flags past 47).
constexpr NormalForm formOf(const Head& h){return NormalForm(h.flags>>4);}
// A constant (read-only data): no initialization at run time, nothing the
// threads that pack and unpack records share but this read-only value.
inline constexpr DrawUniforms defaultRecord{};
inline const DrawUniforms& defaults(){return defaultRecord;}
// The matrices of a palette that travel, of positions and of normals: what its
// form can hold at most (validPalette refuses a larger count after the queue).
constexpr unsigned bonesOf(unsigned count,NormalForm form){
    const unsigned most=form==NormalForm::rows?separateNormals:paletteSize;return count<most?count:most;
}
constexpr unsigned normalsOf(unsigned count,NormalForm form){return form==NormalForm::rows?bonesOf(count,form):0;}
constexpr std::size_t paletteBytes(unsigned count,NormalForm form,bool deriveNormals=false){
    return 3*sizeof(Row)*(bonesOf(count,form)+(deriveNormals?0:normalsOf(count,form)));
}
constexpr std::size_t maxPaletteBytes=3*sizeof(Row)*paletteSize;
static_assert(maxPaletteBytes>=paletteBytes(separateNormals,NormalForm::rows));
constexpr unsigned pointsOf(unsigned count){return count<maxLights?count:maxLights;}
constexpr unsigned warpsOf(unsigned count){return count<2?count:2;}
constexpr std::size_t samplerBlock(unsigned present){
    const unsigned n=((present>>0)&1)+((present>>1)&1)+((present>>2)&1);return (n*sizeof(Sampler)+3)/4*4;
}
// The largest packed record (every section present, counts at their bounds).
constexpr std::size_t maxBytes=sizeof(Head)+maxPaletteBytes+sizeof(Matrix)+sizeof(std::array<Light,2>)+
    maxLights*sizeof(PointLight)+sizeof(LinearFog)+3*sizeof(UvTransform)+sizeof(ProjectiveTransform)+sizeof(MaterialParameters)+
    samplerBlock(7)+2*sizeof(UnitWarp);
static_assert(maxBytes%4==0);
namespace detail {
template<class T> bool differs(const T& value,const T& standard){return std::memcmp(&value,&standard,sizeof(T))!=0;}
template<class T> std::byte* put(std::byte* at,const T& value){std::memcpy(at,&value,sizeof(T));return at+sizeof(T);}
template<class T> const std::byte* take(const std::byte* at,T& value){std::memcpy(&value,at,sizeof(T));return at+sizeof(T);}
template<class T> void restore(T& value,const T& standard){std::memcpy(&value,&standard,sizeof(T));}
}
// The rows of a palette that travel: the positions, then the normals.
inline std::byte* putPalette(std::byte* at,const Palette& p,bool deriveNormals=false){
    const std::size_t positions=3*sizeof(Row)*bonesOf(p.count,p.form),normals=deriveNormals?0:3*sizeof(Row)*normalsOf(p.count,p.form);
    std::memcpy(at,p.position.data(),positions);std::memcpy(at+positions,p.normal.data(),normals);
    return at+positions+normals;
}
inline void takePalette(const std::byte* at,Palette& p,unsigned count,NormalForm form,bool deriveNormals=false){
    const std::size_t positions=3*sizeof(Row)*bonesOf(count,form),normals=deriveNormals?0:3*sizeof(Row)*normalsOf(count,form);
    std::memcpy(p.position.data(),at,positions);std::memcpy(p.normal.data(),at+positions,normals);
    p.count=count;p.form=form;
}
// The sections of `u` that differ from the default record.
inline std::uint32_t sectionsOf(const DrawUniforms& u){
    using detail::differs;const auto& d=defaults();
    std::uint32_t s=0;
    if(differs(u.viewProjection,d.viewProjection))s|=viewProjection;
    if(differs(u.lights,d.lights))s|=lights;
    if(differs(u.linearFog,d.linearFog))s|=fog;
    if(differs(u.projective,d.projective))s|=projective;
    if(differs(u.material,d.material))s|=material;
    for(unsigned n=0;n<3;++n){
        if(differs(u.uvTransforms[n],d.uvTransforms[n]))s|=uv0<<n;
        if(differs(u.samplers[n],d.samplers[n]))s|=sampler0<<n;
    }
    return s;
}
// What a producer may have left away from the default in `u`: every whole
// section, and the counted entries below its counts.
inline Dirty touched(const DrawUniforms& u){
    const auto& p=u.palette;
    return {wholeSections,std::uint8_t(bonesOf(p.count,p.form)),std::uint8_t(pointsOf(u.pointCount)),std::uint8_t(warpsOf(u.warpCount)),false,
            std::uint8_t(normalsOf(p.count,p.form))};
}
// Back to the default record in everything `dirty` names (scalars always).
inline void reset(DrawUniforms& u,const Dirty& dirty){
    using detail::restore;const auto& d=defaults();
    if(dirty.everything){std::memcpy(static_cast<void*>(&u),&d,sizeof u);return;}
    for(unsigned n=0;n<3u*dirty.paletteBones;++n)u.palette.position[n]=d.palette.position[n];
    for(unsigned n=0;n<3u*dirty.paletteNormals;++n)u.palette.normal[n]=d.palette.normal[n];
    u.palette.count=d.palette.count;u.palette.form=d.palette.form;
    for(unsigned n=0;n<dirty.points;++n)restore(u.points[n],d.points[n]);
    for(unsigned n=0;n<dirty.warps;++n)restore(u.warps[n],d.warps[n]);
    const auto s=dirty.sections;
    if(s&viewProjection)restore(u.viewProjection,d.viewProjection);
    if(s&lights)restore(u.lights,d.lights);
    if(s&fog)restore(u.linearFog,d.linearFog);
    if(s&projective)restore(u.projective,d.projective);
    if(s&material)restore(u.material,d.material);
    for(unsigned n=0;n<3;++n){
        if(s&(uv0<<n))restore(u.uvTransforms[n],d.uvTransforms[n]);
        if(s&(sampler0<<n))restore(u.samplers[n],d.samplers[n]);
    }
    u.ambient=d.ambient;u.lit=d.lit;u.alphaLit=d.alphaLit;u.alphaAmbient=d.alphaAmbient;u.sceneSnapshot=d.sceneSnapshot;u.depthSnapshot=u.waitingForCopy=false;u.channelColor=d.channelColor;u.channelMask=d.channelMask;
    u.mirrored=false;
    u.pointCount=d.pointCount;u.motionWidth=d.motionWidth;u.motionPhase=d.motionPhase;
    u.samplerMask=d.samplerMask;u.warpCount=d.warpCount;u.warpRefusals=d.warpRefusals;
}
// The packed size of `u` (what pack writes).
inline std::size_t bytesOf(const DrawUniforms& u,std::uint32_t sections){
    std::size_t n=sizeof(Head)+paletteBytes(u.palette.count,u.palette.form)+pointsOf(u.pointCount)*sizeof(PointLight)+warpsOf(u.warpCount)*sizeof(UnitWarp);
    if(sections&viewProjection)n+=sizeof(Matrix);
    if(sections&lights)n+=sizeof(u.lights);
    if(sections&fog)n+=sizeof(LinearFog);
    if(sections&projective)n+=sizeof(ProjectiveTransform);
    if(sections&material)n+=sizeof(MaterialParameters);
    for(unsigned k=0;k<3;++k)if(sections&(uv0<<k))n+=sizeof(UvTransform);
    return n+samplerBlock((sections/sampler0)&7);
}
// Writes `u` packed at `out` (word aligned): its size, 0 when it does not
// fit in `capacity` (nothing written then). `present`: the sections written
// (the others equal the default record).
inline std::size_t pack(const DrawUniforms& u,std::byte* out,std::size_t capacity,std::uint32_t* present=nullptr,
                        bool deriveNormals=false){
    using detail::put;
    const std::uint32_t sections=sectionsOf(u);
    if(present)*present=sections;
    const auto form=u.palette.form;
    if(deriveNormals&&(!u.palette.count||u.palette.count>separateNormals||form!=NormalForm::rows))return 0;
    const std::size_t bytes=bytesOf(u,sections)-(deriveNormals?3*sizeof(Row)*u.palette.count:0);
    if(bytes>capacity)return 0;
    Head h;h.bytes=std::uint32_t(bytes);h.sections=sections;h.paletteCount=u.palette.count;h.channelColor=u.channelColor;
    h.channelMask=u.channelMask;h.pointCount=u.pointCount;h.motionWidth=u.motionWidth;h.motionPhase=u.motionPhase;h.ambient=u.ambient;
    h.warpRefusals=u.warpRefusals;h.lit=u.lit?1:0;h.alphaLit=u.alphaLit?1:0;h.alphaAmbient=u.alphaAmbient;
    h.flags=u.sceneSnapshot|(u.depthSnapshot<<1)|(u.waitingForCopy<<2)|(u.mirrored?mirrored:0)|(unsigned(form)<<4);
    h.samplerMask=u.samplerMask;h.warpCount=u.warpCount;
    std::byte* at=put(out,h);
    at=putPalette(at,u.palette,deriveNormals);
    if(sections&viewProjection)at=put(at,u.viewProjection);
    if(sections&lights)at=put(at,u.lights);
    const unsigned points=pointsOf(u.pointCount);
    std::memcpy(at,u.points.data(),points*sizeof(PointLight));at+=points*sizeof(PointLight);
    if(sections&fog)at=put(at,u.linearFog);
    for(unsigned n=0;n<3;++n)if(sections&(uv0<<n))at=put(at,u.uvTransforms[n]);
    if(sections&projective)at=put(at,u.projective);
    if(sections&material)at=put(at,u.material);
    std::byte* samplers=at;
    for(unsigned n=0;n<3;++n)if(sections&(sampler0<<n))at=put(at,u.samplers[n]);
    const std::size_t block=samplerBlock((sections/sampler0)&7);
    std::memset(at,0,block-std::size_t(at-samplers));at=samplers+block;
    const unsigned warps=warpsOf(u.warpCount);
    std::memcpy(at,u.warps.data(),warps*sizeof(UnitWarp));at+=warps*sizeof(UnitWarp);
    return std::size_t(at-out)==bytes?bytes:0;
}
namespace detail {
// The rows and sections of a record whose head was checked, into `u` (unpack,
// unpackMatrices): `at` follows the record's own palette, `rows` are the
// `count` matrices to draw with, their normals in `form`.
inline void apply(const Head& h,const std::byte* at,unsigned count,NormalForm form,const std::byte* rows,bool deriveNormals,
                  DrawUniforms& u,Dirty& dirty){
    // The sections the previous record changed and this one does not bring
    // (rows past this record's counts are never read: left as they are).
    Dirty stale=dirty;stale.sections&=~h.sections;
    stale.paletteBones=stale.paletteNormals=0;stale.points=0;stale.warps=0;
    reset(u,stale);
    takePalette(rows,u.palette,count,form,deriveNormals);
    if(h.sections&viewProjection)at=take(at,u.viewProjection);
    if(h.sections&lights)at=take(at,u.lights);
    const unsigned points=pointsOf(h.pointCount);
    std::memcpy(static_cast<void*>(u.points.data()),at,points*sizeof(PointLight));at+=points*sizeof(PointLight);
    if(h.sections&fog)at=take(at,u.linearFog);
    for(unsigned n=0;n<3;++n)if(h.sections&(uv0<<n))at=take(at,u.uvTransforms[n]);
    if(h.sections&projective)at=take(at,u.projective);
    if(h.sections&material)at=take(at,u.material);
    const std::byte* samplers=at;
    for(unsigned n=0;n<3;++n)if(h.sections&(sampler0<<n))at=take(at,u.samplers[n]);
    at=samplers+samplerBlock((h.sections/sampler0)&7);
    const unsigned warps=warpsOf(h.warpCount);
    std::memcpy(static_cast<void*>(u.warps.data()),at,warps*sizeof(UnitWarp));
    u.ambient=h.ambient;u.lit=h.lit!=0;u.alphaLit=h.alphaLit!=0;u.alphaAmbient=h.alphaAmbient;u.sceneSnapshot=(h.flags&1)!=0;u.depthSnapshot=(h.flags&2)!=0;u.waitingForCopy=(h.flags&4)!=0;u.channelColor=h.channelColor;u.channelMask=h.channelMask;u.pointCount=h.pointCount;
    u.mirrored=(h.flags&mirrored)!=0;
    u.motionWidth=h.motionWidth;u.motionPhase=h.motionPhase;u.samplerMask=h.samplerMask;u.warpCount=h.warpCount;u.warpRefusals=h.warpRefusals;
    // Rows past this record's counts keep what earlier records left (never
    // read): remember the most any record wrote, so a reset restores them.
    const auto most=[](std::uint8_t a,unsigned b){return std::uint8_t(a>b?a:b);};
    dirty={h.sections,most(dirty.everything?0:dirty.paletteBones,bonesOf(count,form)),most(dirty.everything?0:dirty.points,points),
           most(dirty.everything?0:dirty.warps,warps),false,most(dirty.everything?0:dirty.paletteNormals,normalsOf(count,form))};
}
}
// Reads one packed record at `in` (at most `available` bytes) into `u`, a
// record that is default in everything `dirty` does not name; `dirty` then
// names what this record changed. Its size, 0 when it is malformed (`u` is
// then marked for a whole reset).
// The model queue may omit independent normal rows. Only its consumer
// opts in and it must reconstruct the rows before validation or drawing.
inline std::size_t unpack(const std::byte* in,std::size_t available,DrawUniforms& u,Dirty& dirty,
                          bool deriveNormals=false){
    Head h;
    if(available<sizeof h){dirty.everything=true;return 0;}
    detail::take(in,h);
    const auto form=formOf(h);
    if(h.flags>47||h.bytes<sizeof h||h.bytes>available||h.bytes%4||(h.sections&~std::uint32_t(wholeSections))){dirty.everything=true;return 0;}
    const std::size_t rows=paletteBytes(h.paletteCount,form,deriveNormals);
    // Expected size from the head alone (the counts bound every array).
    {
        if(deriveNormals&&(!h.paletteCount||h.paletteCount>separateNormals||form!=NormalForm::rows)){dirty.everything=true;return 0;}
        std::size_t n=sizeof h+rows+pointsOf(h.pointCount)*sizeof(PointLight)+warpsOf(h.warpCount)*sizeof(UnitWarp);
        if(h.sections&viewProjection)n+=sizeof(Matrix);
        if(h.sections&lights)n+=sizeof(std::array<Light,2>);
        if(h.sections&fog)n+=sizeof(LinearFog);
        if(h.sections&projective)n+=sizeof(ProjectiveTransform);
        if(h.sections&material)n+=sizeof(MaterialParameters);
        for(unsigned k=0;k<3;++k)if(h.sections&(uv0<<k))n+=sizeof(UvTransform);
        n+=samplerBlock((h.sections/sampler0)&7);
        if(n!=h.bytes){dirty.everything=true;return 0;}
    }
    detail::apply(h,in+sizeof h+rows,h.paletteCount,form,in+sizeof h,deriveNormals,u,dirty);
    return h.bytes;
}
// The same into a `u` that holds all of the record but its matrices and its
// material's parameters already (QueuedDraw::rest: no section after those,
// so they end the record; nativePlainRecord). 0: malformed, nothing written.
inline std::size_t unpackSame(const std::byte* in,std::size_t available,DrawUniforms& u,Dirty& dirty){
    std::array<std::uint32_t,3> head; // Head's bytes, sections and paletteCount.
    std::uint8_t flags;
    if(available<sizeof(Head)||dirty.everything)return 0;
    std::memcpy(head.data(),in,sizeof head);std::memcpy(&flags,in+offsetof(Head,flags),1);
    const auto [bytes,sections,count]=head;
    const auto form=NormalForm(flags>>4);
    // The coordinates are those of the record before, where it had any.
    constexpr std::uint32_t same=viewProjection|fog|uv0*7u|projective;
    if(flags>47||bytes>available||bytes%4||(sections&~std::uint32_t(same|material))||((sections^dirty.sections)&(uv0*7u|projective))||!count||count!=bonesOf(count,form)||
       bytes<sizeof(Head)+paletteBytes(count,form)+(sections&material?sizeof(MaterialParameters):0))return 0;
    takePalette(in+sizeof(Head),u.palette,count,form);
    if(sections&material)std::memcpy(static_cast<void*>(&u.material),in+bytes-sizeof(MaterialParameters),sizeof(MaterialParameters));
    else if(dirty.sections&material)detail::restore(u.material,defaults().material);
    dirty.sections=sections;
    dirty.paletteBones=std::max(dirty.paletteBones,std::uint8_t(count));
    dirty.paletteNormals=std::max(dirty.paletteNormals,std::uint8_t(normalsOf(count,form)));
    return bytes;
}
// A slot that repeats the material of the whole slot before it
// (game_source.hpp repeatsMaterial): its matrix count (and its normals' form,
// bits 8-9), position rows and normal rows.
constexpr std::size_t maxMatrixBytes=sizeof(std::uint32_t)+maxPaletteBytes;
constexpr bool matrixCount(unsigned count,NormalForm form){return count&&count==bonesOf(count,form);}
// `u` still holds the whole slot's parameters under its own palette. The size
// written, 0 when it does not fit or the palette is not one.
inline std::size_t packMatrices(const DrawUniforms& u,std::byte* out,std::size_t capacity){
    using detail::put;
    const auto& p=u.palette;
    if(!matrixCount(p.count,p.form)||capacity<maxMatrixBytes)return 0;
    std::byte* at=putPalette(put(out,std::uint32_t(p.count|(unsigned(p.form)<<8))),p);
    return std::size_t(at-out);
}
// The matrices packMatrices wrote at `in` over `u`, which holds the rest of
// that slot already. Their size, 0 when they are malformed.
inline std::size_t unpackPose(const std::byte* in,std::size_t available,DrawUniforms& u,Dirty& dirty){
    using detail::take;
    std::uint32_t head=0;
    if(available>=sizeof head)take(in,head);
    const unsigned count=head&255;const auto form=NormalForm((head>>8)&3);
    const std::size_t rows=paletteBytes(count,form);
    if(head>>8>unsigned(NormalForm::mirrored)||!matrixCount(count,form)||available<sizeof head+rows){dirty.everything=true;return 0;}
    takePalette(in+sizeof head,u.palette,count,form);
    dirty.paletteBones=std::max(dirty.paletteBones,std::uint8_t(count));
    dirty.paletteNormals=std::max(dirty.paletteNormals,std::uint8_t(normalsOf(count,form)));
    return sizeof head+rows;
}
// The same into a `u` that holds some other slot: the rest from the packed
// record `whole`, which unpack has read and found right.
inline std::size_t unpackMatrices(const std::byte* whole,const std::byte* in,std::size_t available,DrawUniforms& u,Dirty& dirty){
    Head h;detail::take(whole,h);
    detail::apply(h,whole+sizeof h+paletteBytes(h.paletteCount,formOf(h)),0,NormalForm::rows,whole,false,u,dirty);
    return unpackPose(in,available,u,dirty);
}
// A reusable record for producers (one per thread that uses it): reset to the
// default record before each producer, cheaper than building a new one.
struct Workspace {
    DrawUniforms value;
    Dirty dirty{};
    // Byte for byte the default record, padding included (sectionsOf
    // compares bytes: stray padding would only send a section for nothing).
    Workspace(){std::memcpy(static_cast<void*>(&value),&defaultRecord,sizeof value);}
    // The default record, then handed to a producer.
    DrawUniforms& fresh(){reset(value,dirty);dirty=Dirty{};return value;}
    // After the producer: what it may have changed (all of it when it failed).
    void produced(bool ok){dirty=ok?touched(value):Dirty{0,0,0,0,true,0};}
    // After a successful producer and pack: only the sections pack found
    // away from the default need a reset (exact, cheaper than produced).
    void packed(std::uint32_t sections){dirty=touched(value);dirty.sections=sections;}
    // After a slot written over the one before (matricesOnly): the rows of
    // both. The rest is still what packed() noted.
    void posed(){
        const auto& p=value.palette;
        dirty.paletteBones=std::max(dirty.paletteBones,std::uint8_t(bonesOf(p.count,p.form)));
        dirty.paletteNormals=std::max(dirty.paletteNormals,std::uint8_t(normalsOf(p.count,p.form)));
    }
};
}
