#pragma once
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <new>
#include <span>
#include <type_traits>
#include "vertex_warp.hpp"

// Native asset/draw ABI. No command stream, console register bank or source
// platform enums cross this boundary. Matrices and UVs use PICA conventions.
namespace dusk::pica {
// maxModelParts: parts (and parameter slots) one model may have; part and
// slot indices are 16-bit. maxShapeParts: parts one draw call selects (one
// source shape). maxModelMaterials: entries of one material bank. Per-model
// tables are heap storage sized when a pack opens (OwnedArray), so these
// ceilings cost nothing on the stack or in resident objects.
// paletteSize: position matrices one draw may use (u0-u47). The normal
// matrices of a draw of at most separateNormals take the second half of those
// rows (u24-u47); a draw of more has none (NormalForm).
constexpr unsigned paletteSize=16, separateNormals=8, maxModelParts=1024, maxShapeParts=128, maxModelMaterials=256;
static_assert(maxShapeParts<=maxModelParts && maxModelParts<=65535 && maxModelMaterials<=65535);
static_assert(2*separateNormals==paletteSize);
// Heap table sized once (calloc: no exceptions on the console), move-only.
template<class T> class OwnedArray {
public:
    static_assert(std::is_trivially_copyable_v<T> && std::is_trivially_destructible_v<T>);
    OwnedArray()=default;
    ~OwnedArray(){std::free(items);}
    OwnedArray(const OwnedArray&)=delete;OwnedArray& operator=(const OwnedArray&)=delete;
    OwnedArray(OwnedArray&& o) noexcept:items(o.items),length(o.length){o.items=nullptr;o.length=0;}
    OwnedArray& operator=(OwnedArray&& o) noexcept{
        if(this!=&o){std::free(items);items=o.items;length=o.length;o.items=nullptr;o.length=0;}
        return *this;
    }
    // Value-initialised entries; false (and empty) when the heap refuses.
    bool reset(std::size_t count){
        std::free(items);items=nullptr;length=0;
        if(!count)return true;
        items=static_cast<T*>(std::calloc(count,sizeof(T)));if(!items)return false;
        for(std::size_t n=0;n<count;++n)::new(static_cast<void*>(items+n)) T{};
        length=count;return true;
    }
    T& operator[](std::size_t n){return items[n];}
    const T& operator[](std::size_t n)const{return items[n];}
    T* data(){return items;}const T* data()const{return items;}
    std::size_t size()const{return length;}
    T* begin(){return items;}T* end(){return items+length;}
    const T* begin()const{return items;}const T* end()const{return items+length;}
private:
    T* items{};std::size_t length{};
};
using Row=std::array<float,4>;
using Matrix=std::array<Row,4>;
struct Vertex {
    std::array<float,3> position{},normal{};
    std::array<std::array<float,2>,3> uv{};
    std::array<std::uint8_t,4> color{255,255,255,255};
    // Byte row offsets 0,3,...45, prepared by the asset converter.
    std::array<std::uint8_t,4> boneRows{};
    std::array<std::uint8_t,4> weights{255,0,0,0};
};
static_assert(sizeof(Vertex)==60 && offsetof(Vertex,color)==48 && offsetof(Vertex,boneRows)==52);
static_assert(sizeof(float)==4 && offsetof(Vertex,uv)==24 && offsetof(Vertex,weights)==56);
static_assert(std::is_trivially_copyable_v<Vertex> && std::is_standard_layout_v<Vertex>);
// The attribute loaders of Vertex in buffer order (renderer.cpp builds its
// layout from this table): shader input register, PICA component format
// (0 byte, 1 unsigned byte, 2 short, 3 float: the GPU_FORMATS values) and
// component count. The console PICA needs the buffer stride to equal the sum
// of the loaders' sizes (3dbrew GPU pitfalls): this assert is that build gate
// (Tools/3ds/test_vertex_layouts.py also checks each loader's offset).
struct VertexLoader {std::uint8_t input,format,components;};
inline constexpr std::array<VertexLoader,8> vertexLoaders{{{0,3,3},{1,3,3},{2,3,2},{3,3,2},{4,3,2},{5,1,4},{6,1,4},{7,1,4}}};
constexpr unsigned vertexLoaderBytes(const VertexLoader& l){return l.components*(l.format==3?4u:l.format==2?2u:1u);}
constexpr unsigned vertexLoaderBytes(){unsigned n=0;for(const auto& l:vertexLoaders)n+=vertexLoaderBytes(l);return n;}
static_assert(vertexLoaderBytes()==sizeof(Vertex));
// Where the vertex program finds a draw's normal matrices.
// rows: in `normal`, one per position matrix.
// posed: in the position rows. Their cofactors are the inverse transpose but
// for the determinant, a factor that cancels where the program normalizes the
// posed normal. `normal` is neither set nor read. A draw that needs no normals
// is posed too.
// mirrored: posed, and some matrix has a negative determinant (turned): there
// the cofactors point the other way, so the program looks at each vertex's.
enum class NormalForm:std::uint8_t { rows,posed,mirrored };
template<class M> inline bool turned(const M& m){
    return m[0][0]*(m[1][1]*m[2][2]-m[1][2]*m[2][1])+m[0][1]*(m[1][2]*m[2][0]-m[1][0]*m[2][2])+
           m[0][2]*(m[1][0]*m[2][1]-m[1][1]*m[2][0])<0.f;
}
struct Palette {
    // The rows as the vertex unit holds them (u0-u47): the normal rows of the
    // form `rows` are the second half of the positions'.
    union {
        std::array<Row,paletteSize*3> position;
        struct {std::array<Row,separateNormals*3> firstPositions,normal;};
    };
    unsigned count=1;
    NormalForm form=NormalForm::rows;
    constexpr Palette():position{}{}
    // constexpr: a default DrawUniforms is then a constant (packed_uniforms.hpp).
    static constexpr Palette identity(){
        Palette p; // The normal rows too: row 24+i is row i again.
        for(unsigned i=0;i<3*paletteSize;++i)p.position[i][i%3]=1;
        return p;
    }
};
static_assert(sizeof(Palette)==3*paletteSize*sizeof(Row)+8);
struct Light { std::array<float,3> toward{},color{}; };
struct UvTransform {
    // Native affine (S,T,1) -> (S',T'). UV channel selection is native data,
    // not a source-platform texgen enum or runtime material conversion.
    std::array<std::array<float,3>,2> rows{{{1,0,0},{0,1,0}}};
    unsigned source=0; // 0..2 UV channel; normalSource, ownNormalSource: the normal (env map); colorSource: lit color
    // Normal sources only: (S,T) = rows*(n.x,n.y,n.z) + offset. GX never
    // normalizes n here, and a squashed joint makes it long (I-PICA-43): the
    // palette's normal rows are then the game's own matrices.
    std::array<float,2> offset{};
    static constexpr unsigned normalSource=3; // n = the palette's normal matrix * the vertex normal
    // (S,T) = rows*(R,G,1) of the vertex's lit color (the color the combiners
    // receive as primary color, before fog): a lighting ramp lookup.
    static constexpr unsigned colorSource=4;
    // n = the vertex normal itself: the model's matrix is part of the rows.
    static constexpr unsigned ownNormalSource=5;
    static constexpr bool fromNormal(unsigned source){return source==normalSource||source==ownNormalSource;}
    static constexpr UvTransform identity(unsigned channel){UvTransform t;t.source=channel;return t;}
    bool passthrough(unsigned channel)const{return source==channel&&rows==identity(channel).rows;}
};
// normal, ownNormal: the normal as UvTransform's sources of the same names
// read it, with w = 1, for a projected coordinate generated from the normal (a
// sphere map with its own Q).
enum class PositionSource:std::uint8_t { object,posed,normal,ownNormal };
struct ProjectiveTransform {
    // Complete native (X,Y,Z,1)->(S,T,Q) matrix for texture unit0. PICA performs
    // projection; the CPU does not transform vertices or divide coordinates.
    // Caller owns the Q-domain/content contract. Signed/near-zero Q behavior
    // and physical sampler precision remain unverified until GPU validation.
    std::array<Row,3> rows{{{1,0,0,0},{0,1,0,0},{0,0,0,1}}};
    PositionSource source=PositionSource::posed;
    bool enabled=false;
    // The vertex's own unit0 coordinate is added after the divide, as a warp's
    // offset is (and not with a warp: both take the same input).
    bool ownUv=false;
};
// A part of a flat draw (game::FlatDraw::parts): its indices follow those of
// the part before; color: the material's first parameter colour there.
struct FlatPart {std::uint32_t indices{},color{};};
inline constexpr unsigned maxFlatParts=32;
struct MaterialParameters {
    // Native RGBA8 parameter vectors, low byte red. Scene/animation producers
    // supply values directly; there are no source-platform register semantics.
    std::array<std::uint32_t,8> colors{};
    // Signed vectors 0-2 (RGBA, -1024..1023). Bindings past vector 7 read
    // them as the low byte (vectors 8-10), the positive part (11-13) or the
    // negative part (14-16); their supplied bit is the register's (0-2).
    std::array<std::int16_t,12> registers{};
    std::uint8_t suppliedMask=0;
    // Bit v (0-2): the live register of vector v has a channel below zero that
    // the material only adds. `colors` holds 0 there and `registers` the value
    // with its sign, for the stages that add it (signed_sum.hpp).
    std::uint8_t belowZero=0;
    // The texture number + 1 a pattern (BTP) shows in GX map 0 instead of the
    // one at rest; 0: the part's own image (pattern_map.hpp).
    std::uint8_t pattern=0;
};
// Constant binding = 1+vector*4+channel, 1..68.
constexpr unsigned maxParameterBinding=68;
constexpr unsigned parameterBit(unsigned binding){const unsigned v=(binding-1)/4;return v<8?v:(v-8)%3;}
constexpr unsigned parameterByte(const MaterialParameters& m,unsigned binding){
    const unsigned source=binding-1,vector=source/4,channel=source%4;
    if(vector<8)return (m.colors[vector]>>(8*channel))&255u;
    const int raw=m.registers[((vector-8)%3)*4+channel],form=int(vector-8)/3;
    const int value=form==0?raw&255:form==1?raw:-raw;
    return unsigned(value<0?0:value>255?255:value);
}
enum class Wrap:std::uint8_t { clamp,repeat,mirror };
// blended is a Sampler::mipmap alone: linear, also on the main pass, where the
// renderer reads one level of the images that ask for linear (renderer.cpp).
enum class Filter:std::uint8_t { nearest,linear,blended };
struct Sampler {
    Wrap wrapS=Wrap::clamp,wrapT=Wrap::clamp;
    Filter magnify=Filter::linear,minify=Filter::linear,mipmap=Filter::nearest;
    std::uint8_t firstLevel=0,lastLevel=0;
    // Native signed8.8, exact integer transport; PICA accepts -4096..4095.
    std::int16_t lodBias=0;
    bool operator==(const Sampler&)const=default;
};
struct PointLight {
    std::array<float,3> position{},color{},falloff{1,0,0};
    // Spot (angular) attenuation per vertex, as GX: max(0, a0 + a1 c + a2 c^2)
    // with c = max(0, dot(normalize(position - vertex), direction)).
    // angle {1,0,0} is no spot. The renderer sends four lights at once with
    // their cones (light_rows.hpp) or, light by light, a cone in rows the
    // draw leaves free (spotRowsFree below; renderer.cpp spotRow). A draw
    // that leaves none takes the term once (foldedCone).
    std::array<float,3> direction{},angle{1,0,0};
    // The light's alpha (GX light colour alpha): read only when the draw
    // lights its alpha channel too (DrawUniforms::alphaLit). Its diffuse and
    // attenuation terms are the colour's (same functions; J3DModel.cpp).
    float alpha=0;
    bool spot() const {return angle[0]!=1.f||angle[1]!=0.f||angle[2]!=0.f;}
};
// The lights a record carries (GX has eight) and those the vertex programs
// have rows for one by one.
constexpr unsigned maxLights=8, ordinaryLights=6;
// Palette rows the spot rows borrow (two per point light) and the most
// palette matrices a draw may have to use them: between the position and the
// normal rows, or past the position rows of a draw with no normal rows.
constexpr unsigned spotRow=12, spotPaletteLimit=4, posedSpotRow=36, posedSpotLimit=12;
static_assert(spotRow+2*ordinaryLights<=3*separateNormals && posedSpotRow+2*ordinaryLights<=3*paletteSize);
constexpr bool spotRowsFree(unsigned count,NormalForm form){return count<=(form==NormalForm::rows?spotPaletteLimit:posedSpotLimit);}
enum class FogCurve : std::uint8_t {linear, exponential, squared, reverseExponential, reverseSquared};
struct LinearFog {
    bool supplied{},enabled{};
    float start{},end{};
    std::uint32_t color{};
    bool radial{};
    FogCurve curve{};
    float center{},canvasWidth{},viewportWidth{};
    std::array<float,10> radius{};
};
// A texture unit moved by an indirect warp, as the GX build's per-vertex
// route moved it (runtime/gx_indirect.hpp evaluateVertexIndirect): at each
// vertex the warp image is sampled at `coordinate` and the unit's own
// coordinate moves by the matrix times that sample, interpolated between the
// vertices. The renderer computes it on the drawing core (renderer.cpp,
// warpStream). `image` points at the game's resident GX texels, which stay
// unchanged until the frame's queue has drained.
// Why a warp was left out (the unit then samples its own coordinate). The
// producer reports the first six and the last in DrawUniforms::warpRefusals;
// the renderer the others (renderer.cpp, warpStream).
enum class WarpRefusal:std::uint8_t {
    shared,      // two stages read the unit's image under different warps
    form,        // an indirect form the GX vertex route refused too
    coordinate,  // the warp image's coordinate is neither a UV channel nor the posed position
    source,      // the unit's coordinate is neither a UV channel nor unit 0's projection
    image,       // the warp image cannot be read on the CPU
    excess,      // more warped units than a record carries (DrawUniforms::warps)
    motion,      // the draw already streams a motion input
    channels,    // no free UV input left for the stream
    budget,      // the frame's transient arena is full
    sample,      // a vertex gave a value that is not finite, or a coordinate behind its projection
    flush,       // the stream could not be published to the GPU
    whole,       // not left out: a coordinate from the normal, moved as a whole by the image's mean (I-PICA-64)
    count
};
// A texture unit moved by an indirect warp, as the GX build's per-vertex
// route moved it (runtime/gx_indirect.hpp evaluateVertexIndirect): at each
// vertex the warp image is sampled at its own coordinate and the unit's
// coordinate moves by the matrix times that sample, interpolated between the
// vertices. The renderer computes it on the drawing core (renderer.cpp,
// warpStream). The texels are the game's resident GX image: unchanged until
// the frame's queue has drained (heap changes sync the queue first).
struct UnitWarp {
    // The warp image (warp::Image without its span: a pointer member would
    // raise the record's alignment past the 4 bytes the draw queue packs
    // records to on a 64-bit host).
    std::array<std::byte,sizeof(const void*)> texels{};
    std::uint32_t bytes{};
    std::uint16_t imageWidth{},imageHeight{};
    std::uint8_t format{},mipCount{1},wrapS{},wrapT{},minFilter{},magFilter{};
    std::uint8_t unit{}; // The texture unit it moves (0..2).
    // The warp image's coordinate: `rows` on (S,T,1,0) of UV channel
    // `source` (0..2), or on the posed (view-space) position (x,y,z,1)
    // (posedSource); `projective`: divided by the third row (MTX3x4).
    std::uint8_t source{},projective{};
    std::uint16_t width{},height{}; // The warped unit's image.
    float minLod{},maxLod{},lodBias{};
    warp::Effect effect;
    std::array<Row,3> rows{{{1,0,0,0},{0,1,0,0},{0,0,1,0}}};
    static constexpr std::uint8_t posedSource=3;
    void setImage(const warp::Image& i){
        const std::uint8_t* data=i.texels.data();std::memcpy(texels.data(),&data,sizeof data);bytes=std::uint32_t(i.texels.size());
        imageWidth=i.width;imageHeight=i.height;format=i.format;mipCount=i.mipCount;wrapS=i.wrapS;wrapT=i.wrapT;
        minFilter=i.minFilter;magFilter=i.magFilter;minLod=i.minLod;maxLod=i.maxLod;lodBias=i.lodBias;
    }
    warp::Image image()const{
        const std::uint8_t* data;std::memcpy(&data,texels.data(),sizeof data);
        warp::Image i;i.texels={data,bytes};i.width=imageWidth;i.height=imageHeight;i.format=format;i.mipCount=mipCount;
        i.wrapS=wrapS;i.wrapT=wrapT;i.minFilter=minFilter;i.magFilter=magFilter;i.minLod=minLod;i.maxLod=maxLod;i.lodBias=lodBias;
        return i;
    }
};
// The posed (view-space) position of a vertex, as the vertex programs blend
// it: up to four palette bones, each weight /255. False: a bone row outside
// the palette.
inline bool posedPosition(const Palette& p,const Vertex& v,std::array<float,3>& out){
    out={};
    const std::array<float,4> x{v.position[0],v.position[1],v.position[2],1};
    for(unsigned i=0;i<4;++i){
        if(!v.weights[i])continue;
        const unsigned row=v.boneRows[i];
        if(row+2>=p.count*3)return false;
        const float weight=float(v.weights[i])*(1.f/255);
        for(unsigned a=0;a<3;++a){
            const auto& r=p.position[row+a];
            out[a]+=(r[0]*x[0]+r[1]*x[1]+r[2]*x[2]+r[3]*x[3])*weight;
        }
    }
    return true;
}
// The warp image's coordinate at a vertex (`posed`: its posed position, read
// for posedSource only). False: not finite, or behind the projection (q <= 0,
// which the GX route refuses too).
inline bool warpSource(const UnitWarp& w,const Vertex& v,const std::array<float,3>& posed,float& s,float& t){
    std::array<float,4> in;
    if(w.source<3)in={v.uv[w.source][0],v.uv[w.source][1],1,0};
    else if(w.source==UnitWarp::posedSource)in={posed[0],posed[1],posed[2],1};
    else return false;
    auto dot=[&](const Row& r){return r[0]*in[0]+r[1]*in[1]+r[2]*in[2]+r[3]*in[3];};
    s=dot(w.rows[0]);t=dot(w.rows[1]);
    if(w.projective){const float q=dot(w.rows[2]);if(!std::isfinite(q)||!(q>0))return false;s=s/q;t=t/q;}
    return true;
}
// One vertex's warped coordinate: `base` is the unit's own transform (a UV
// channel source); `image` is w.image(), taken once per draw. The arithmetic
// is warp::evaluate's (gx::evaluateVertexIndirect's).
inline bool warpCoordinate(const UnitWarp& w,const warp::Image& image,const UvTransform& base,const Vertex& v,
                           const std::array<float,3>& posed,float& s,float& t){
    float ws,wt;
    if(base.source>2||!warpSource(w,v,posed,ws,wt))return false;
    const auto& b=v.uv[base.source];
    return warp::evaluate(w.effect,image,ws,wt,base.rows[0][0]*b[0]+base.rows[0][1]*b[1]+base.rows[0][2],
                          base.rows[1][0]*b[0]+base.rows[1][1]*b[1]+base.rows[1][2],w.width,w.height,s,t);
}
// A projected unit's warp: the offset o alone (base 0); the vertex program
// adds o.Q to (S, T) before the projection divides by Q.
inline bool warpOffset(const UnitWarp& w,const warp::Image& image,const Vertex& v,const std::array<float,3>& posed,float& s,float& t){
    float ws,wt;
    return warpSource(w,v,posed,ws,wt)&&warp::evaluate(w.effect,image,ws,wt,0,0,w.width,w.height,s,t);
}
struct DrawUniforms {
    Palette palette=Palette::identity();
    Matrix viewProjection{}; // Row-major; native clip depth [-W,0].
    std::array<float,3> ambient{1,1,1};
    std::array<Light,2> lights{}; // Normalized directions, same space as normals.
    bool lit=false;
    // GX ALPHA0 lit as well (needs `lit`): alpha = source alpha * clamp(
    // alphaAmbient/255 + sum of point alpha * the colour's diffuse and
    // attenuation terms). Both fit in the padding before channelColor.
    bool alphaLit=false;
    std::uint8_t alphaAmbient=0;
    // Unit 0 samples the renderer's frame snapshot (Renderer::setSceneSnapshot)
    // in place of the part's own image; `projective` (when enabled) or
    // uvTransforms[0] (a UV channel) already maps to it. The last padding
    // byte before channelColor.
    bool sceneSnapshot:1 = false;
    bool depthSnapshot:1 = false;
    bool waitingForCopy:1 = false;
    bool mirrored:1 = false; // Winding follows this draw's camera, including queued draws.
    std::uint32_t channelColor{};
    unsigned channelMask{}; // bit 0 replaces vertex RGB, bit 1 replaces alpha
    unsigned pointCount{};
    // A cyclic per-vertex displacement stream, already sampled offline.
    unsigned motionWidth{};
    float motionPhase{};
    std::array<PointLight,maxLights> points{};
    LinearFog linearFog{};
    std::array<UvTransform,3> uvTransforms{UvTransform::identity(0),UvTransform::identity(1),UvTransform::identity(2)};
    ProjectiveTransform projective{};
    MaterialParameters material{};
    std::array<Sampler,3> samplers{};
    std::uint8_t samplerMask=0; // Explicit overrides for consumed texture units.
    // Warped units (warps[0..warpCount-1], distinct units) and the reasons
    // (1 << WarpRefusal) the producer left others out, counted per draw.
    std::uint8_t warpCount=0;
    std::uint16_t warpRefusals=0;
    std::array<UnitWarp,2> warps{};
};
// Beside a caster's slot: the model is drawn for its shadow alone.
constexpr std::uint8_t shadowOnly=0x80;
// One shadow caster's square of the shadow image: `st` takes a view-space
// position to the tile's (s,t) in [0,1] (t down the image); x, y, size in
// image pixels from its top left.
struct ShadowTile {
    std::array<Row,2> st{};
    std::uint16_t x{},y{},size{};
    bool used{};
};
enum class Source:std::uint8_t { primary,texture0,texture1,texture2,constant,previous,buffer };
enum class Combine:std::uint8_t { replace,modulate,add,addSigned,interpolate,subtract,dot3,multiplyAdd,addMultiply };
enum class ColorOperand:std::uint8_t { color,oneMinusColor,alpha,oneMinusAlpha,red,oneMinusRed,green,oneMinusGreen,blue,oneMinusBlue };
enum class AlphaOperand:std::uint8_t { alpha,oneMinusAlpha,red,oneMinusRed,green,oneMinusGreen,blue,oneMinusBlue };
struct Stage {
    std::array<Source,3> rgb{Source::previous,Source::primary,Source::primary},alpha=rgb;
    std::array<ColorOperand,3> rgbOperand{};
    std::array<AlphaOperand,3> alphaOperand{};
    Combine rgbFunction=Combine::replace,alphaFunction=Combine::replace;
    std::uint32_t constant=0xffffffff; // Native packed RGBA8, low byte red.
    // Per RGBA destination component: 0 retains the authored literal byte;
    // 1..32 selects component (selector-1)%4 of parameter (selector-1)/4.
    // Fixed offline wiring, not a runtime material expression interpreter.
    std::array<std::uint8_t,4> constantBindings{};
    std::uint8_t rgbScale=0,alphaScale=0; // Native 1x,2x,4x.
};
enum class Compare:std::uint8_t { never,always,equal,notEqual,less,lessEqual,greater,greaterEqual };
constexpr bool passes(Compare test,unsigned value,unsigned reference){
    switch(test){
    case Compare::never:return false;
    case Compare::always:return true;
    case Compare::equal:return value==reference;
    case Compare::notEqual:return value!=reference;
    case Compare::less:return value<reference;
    case Compare::lessEqual:return value<=reference;
    case Compare::greater:return value>reference;
    case Compare::greaterEqual:return value>=reference;
    }
    return false;
}
enum class Blend:std::uint8_t { opaque,alpha,additive,custom };
enum class BlendEquation:std::uint8_t { add,subtract,reverseSubtract,minimum,maximum };
enum class BlendFactor:std::uint8_t { zero,one,sourceColor,oneMinusSourceColor,destinationColor,oneMinusDestinationColor,sourceAlpha,oneMinusSourceAlpha,destinationAlpha,oneMinusDestinationAlpha };
struct BlendState {
    BlendEquation color=BlendEquation::add,alpha=BlendEquation::add;
    BlendFactor colorSource=BlendFactor::one,colorDestination=BlendFactor::zero;
    BlendFactor alphaSource=BlendFactor::one,alphaDestination=BlendFactor::zero;
};
enum class Cull:std::uint8_t { none,front,back };
// Where a draw goes (material pack version 4). An intermediate chain draws a
// material over the one-pass limits whose passes cannot blend in the target
// itself (translucent, or no depth write): its passes go to the renderer's
// intermediate RGBA8 colour buffer, which shares the main depth buffer
// read-only, and the composite draws the same mesh into the main target with
// the authored blend, alpha test, depth state and fog, its unit0 sampling the
// intermediate colour at its own screen position (Renderer::drawBound).
enum class Route:std::uint8_t { main,intermediateFirst,intermediate,composite };
struct Material {
    std::array<Stage,6> stages{};
    unsigned stageCount=1;
    unsigned textureMask=0;
    Blend blend=Blend::opaque;
    BlendState customBlend{};
    Cull cull=Cull::back;
    Compare depth=Compare::greaterEqual,alpha=Compare::always;
    bool depthTest=true,depthWrite=true,colorWrite=true,alphaWrite=true;
    std::uint8_t alphaReference=0,bufferRgbMask=0,bufferAlphaMask=0;
    std::uint32_t bufferColor=0;
    // Already authored native depth LUT. No runtime source-fog conversion.
    bool perDrawFog=false;
    // The last pass of a multipass material (converter: j3d_native_materials
    // multipass): its per-draw fog is applied to the composed passes by the
    // equal-depth overlay after this draw, never inside its own combiners.
    bool fogAfter=false;
    // Passes of one material that blend straight into the picture (material
    // pack version 5; converter: j3d_native_materials direct_multipass).
    // fogBlack: per-draw fog mixes this pass towards black (the first pass
    // already has the fog colour). laterPass: adds to what an earlier pass
    // drew: nothing to draw in a depth-only pass, no silhouette of its own.
    // alphaTestDepthOnly: the alpha test belongs to depth-only passes; the
    // colour draw writes the failing alpha (0) for the later passes to read.
    bool fogBlack=false,laterPass=false,alphaTestDepthOnly=false;
    Route route=Route::main;
    bool fog=false,fogDepthFlip=false;
    std::uint32_t fogColor=0;
    std::array<float,256> fogValues{};
    static Material vertexColor();
    static Material textured(unsigned unit=0);
};
enum class TextureFormat:std::uint8_t { rgba8,rgb565,etc1,etc1a4,la8,l8,rgba5551,la4 };
struct TextureInfo {
    std::uint16_t width{},height{};
    TextureFormat format{};
    Wrap wrapS=Wrap::clamp,wrapT=Wrap::clamp;
    bool linear=true;
    unsigned mipLevels=1; // Includes level0; every level >=8x8.
};
enum class Error { none,wrongThread,busy,protocol,invalidAsset,invalidHandle,budget,allocation,publication,backend };
struct GeometryInfo {
    unsigned highestBone{},vertices{},indices{};
    std::size_t bytes{};
    bool rigidFirst{},zeroUV{};
    // The game rewrites these vertices while it runs (DeformedArrays): the
    // uploaded ones bound nothing, so the mesh has no visibility boxes.
    bool deformed{};
    unsigned motionWidth{};
    // Billboard records (Renderer::drawBillboards), not Vertex: the vertex
    // unit builds the corners (native/billboard.v.pica).
    bool billboard{};
    // Of `bytes`, the lists of fewer triangles after the mesh's own (level_map.hpp).
    std::size_t levelBytes{};
    // The palette matrices these triangles use, bit n for matrix n (a range of
    // a mesh, Renderer::emitRanges); 0: all of them.
    std::uint16_t matrices{};
    bool operator==(const GeometryInfo&)const=default;
};
// The vertex arrays of a model the game deforms (a blend-shape face,
// J3DDeformData) as its last calc left them, three floats an element.
// normals: null where the game leaves them alone (16-bit normals).
struct DeformedArrays {
    const float* positions{};const float* normals{};
    std::uint32_t positionCount{},normalCount{};
};
bool inspectGeometry(std::span<const Vertex>,std::span<const std::uint16_t>,GeometryInfo&);
bool inspectPackedGeometry(std::span<const std::byte> vertices,std::span<const std::byte> indices,GeometryInfo&);
// The palette part of validateUniforms (count and every used row).
bool validPalette(const Palette&);
// Gives each matrix validPalette refuses the place of the sound one before it
// (the first sound one if none is) and next to no size: what hangs on it is
// drawn as a point; behind the eye where the palette has no sound one. Returns
// how many were sound. A joint whose parent has no size has no place itself:
// the game undoes the parent's scale by dividing by it (J3DJoint.cpp). It hides
// Zant's tongue so in demo33_01, and the GameCube draws the rest of that mesh,
// his helmet.
unsigned mendPalette(Palette&);
// What the PICA makes of a number: its floats have 24 bits, and one under 2^-62
// is zero there. The renderer refuses it as a word, so it is written as zero.
inline float settled(float x){return (std::bit_cast<std::uint32_t>(x)&0x7fffffffu)<0x20800000u?0.f:x;}
// The same for all of a draw's; true: there was one. A camera that comes to rest
// along an axis halves its way there each tick, and for two seconds what is
// multiplied by it is such a number (Blizzeta's room: a shadow's tile).
bool settleUniforms(DrawUniforms&);
// A row of a projection: every number one the PICA takes.
bool validRow(const Row&);
// The rows of a projection (ProjectiveTransform, Dissolve): bounded, a Q row.
bool validProjection(const std::array<Row,3>&);
bool validateUniforms(const DrawUniforms&,unsigned requiredBone);
// The source line (contracts.cpp) of the check validateUniforms fails; 0 when it passes.
unsigned uniformsRefusal(const DrawUniforms&,unsigned requiredBone);
bool validateSampler(const Sampler&,unsigned residentMipLevels);
bool validateMaterial(const Material&);
// The alpha every fragment of the material has: 0 unknown (a texture, the
// vertex colour or arithmetic decides it), opaqueAlpha the literal 1, else the
// constantBindings selector (1..32) of the parameter component it copies.
constexpr std::uint8_t opaqueAlpha=255;
std::uint8_t constantAlpha(const Material&);
// What a shape's draws do instead of their material's pixel operations
// (game::setShapePixel).
enum PixelOverride:std::uint8_t {
    ownPixels,          // The material's own.
    depthTested,        // Depth only; the material's alpha test and cull.
    depthAlways,        // Depth only; no alpha test, GX_CULL_BACK.
    solidPixels,        // A see-through material at alpha 1: replaces the
                        // colour and writes depth (first pass only).
};
// solidPixels and the five values after it: the blend and the depth write of
// a colour pass whose material an actor rewrote (J3DModel.cpp
// setNativePixels). over and add: by the source's alpha.
enum class PixelBlend:std::uint8_t {replace,over,add};
constexpr std::uint8_t writtenPixels(PixelBlend blend,bool depth){return std::uint8_t(solidPixels+2*unsigned(blend)+!depth);}
constexpr PixelBlend writtenBlend(unsigned value){return PixelBlend((value-solidPixels)/2);}
constexpr bool writtenDepth(unsigned value){return ((value-solidPixels)&1)==0;}
constexpr bool depthOnlyPixels(unsigned value){return value==depthTested||value==depthAlways;}
constexpr std::uint8_t pixelOverrideOf(unsigned value){return value<=writtenPixels(PixelBlend::add,false)?std::uint8_t(value):std::uint8_t(ownPixels);}
std::size_t textureBytes(const TextureInfo&);
constexpr std::size_t align16(std::size_t n){return (n+15)&~std::size_t(15);}
template<class Tag> struct Handle {std::uint32_t value{};explicit operator bool()const{return value!=0;} };
using MeshHandle=Handle<struct MeshTag>;
using TextureHandle=Handle<struct TextureTag>;
using MaterialHandle=Handle<struct MaterialTag>;
using BlockHandle=Handle<struct BlockTag>; // The GPU part of a ready model (cooked_model.hpp).
// An image that cuts a shape away as it moves over it: Link's models on their
// way through a portal (d_resorce.cpp addWarpMaterial). It multiplies the
// material's colour and alpha, and only alpha above 128 is drawn. rows: the
// posed (view-space) position to (S, T, Q); S repeats, T is clamped.
struct Dissolve {
    TextureHandle image{}; // None: the shape is whole.
    std::array<Row,3> rows{};
};
}
