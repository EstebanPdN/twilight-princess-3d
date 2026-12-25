#include "fog_mode.hpp"
#include "contracts.hpp"
#include "packed_uniforms.hpp"
#include <algorithm>
#include <cmath>
#include <bit>
#include <cstring>
namespace dusk::pica {
namespace {
bool bounded(float x,float bound){
    // Bit classification is independent of ARM's FZ/DN floating-point mode,
    // including signaling NaNs and subnormal input words.
    const auto magnitude=std::bit_cast<std::uint32_t>(x)&0x7fffffffu;
    return magnitude<=std::bit_cast<std::uint32_t>(bound)&&(!magnitude||magnitude>=std::bit_cast<std::uint32_t>(0x1p-62f));
}
template<class E> bool atMost(E x,E max){return unsigned(x)<=unsigned(max);}
bool vertexValid(const Vertex& v,unsigned& highest){
    for(float x:v.position)if(!bounded(x,0x1p20f))return false;
    for(float x:v.normal)if(!bounded(x,2))return false;
    for(const auto& uv:v.uv)for(float x:uv)if(!bounded(x,32768))return false;
    unsigned sum=0;
    for(unsigned i=0;i<4;++i){
        if(v.boneRows[i]%3||v.boneRows[i]>=paletteSize*3)return false;
        sum+=v.weights[i];if(v.weights[i])highest=std::max(highest,unsigned(v.boneRows[i]/3));
    }
    return sum==255;
}
}
Material Material::vertexColor(){Material m;m.stages[0].rgb[0]=m.stages[0].alpha[0]=Source::primary;return m;}
Material Material::textured(unsigned unit){
    auto m=vertexColor();if(unit>2){m.stageCount=0;return m;}
    m.textureMask=1u<<unit;m.stages[0].rgbFunction=m.stages[0].alphaFunction=Combine::modulate;
    m.stages[0].rgb[1]=m.stages[0].alpha[1]=Source(unsigned(Source::texture0)+unit);return m;
}
bool inspectGeometry(std::span<const Vertex> vertices,std::span<const std::uint16_t> indices,GeometryInfo& out){
    out={};
    if(vertices.empty()||vertices.size()>65536||indices.empty()||indices.size()%3||indices.size()>65535)return false;
    unsigned highest=0;bool rigid=true;
    for(const auto& v:vertices){if(!vertexValid(v,highest))return false;rigid&=v.weights==std::array<std::uint8_t,4>{255,0,0,0};}
    for(auto i:indices)if(i>=vertices.size())return false;
    out={highest,unsigned(vertices.size()),unsigned(indices.size()),align16(vertices.size_bytes())+align16(indices.size_bytes()),rigid};return true;
}
bool inspectPackedGeometry(std::span<const std::byte> vertices,std::span<const std::byte> indices,GeometryInfo& out){
    static_assert(std::endian::native==std::endian::little);
    out={};
    if(vertices.empty()||vertices.size()%sizeof(Vertex)||vertices.size()/sizeof(Vertex)>65536||indices.empty()||indices.size()%6||indices.size()/2>65535)return false;
    unsigned highest=0;bool rigid=true;const unsigned count=unsigned(vertices.size()/sizeof(Vertex));
    // Decode one fixed native record at a time into a real C++ object. File
    // bytes need not be aligned or contain pre-existing Vertex objects.
    for(unsigned i=0;i<count;++i){Vertex v;std::memcpy(&v,vertices.data()+i*sizeof(Vertex),sizeof(v));if(!vertexValid(v,highest))return false;rigid&=v.weights==std::array<std::uint8_t,4>{255,0,0,0};}
    for(std::size_t i=0;i<indices.size();i+=2){std::uint16_t index;std::memcpy(&index,indices.data()+i,2);if(index>=count)return false;}
    out={highest,count,unsigned(indices.size()/2),align16(vertices.size())+align16(indices.size()),rigid};return true;
}
bool validateSampler(const Sampler& s,unsigned levels){
    return levels&&levels<=8&&atMost(s.wrapS,Wrap::mirror)&&atMost(s.wrapT,Wrap::mirror)&&
        atMost(s.magnify,Filter::linear)&&atMost(s.minify,Filter::linear)&&atMost(s.mipmap,Filter::blended)&&
        s.firstLevel<=s.lastLevel&&s.lastLevel<levels&&s.lodBias>=-4096&&s.lodBias<=4095;
}
bool validPalette(const Palette& palette){
    const bool normals=palette.form==NormalForm::rows;
    if(!atMost(palette.form,NormalForm::mirrored)||!palette.count||palette.count>(normals?separateNormals:paletteSize))return false;
    for(unsigned i=0;i<3*palette.count;++i){
        for(unsigned c=0;c<4;++c)if(!bounded(palette.position[i][c],c==3?0x1p20f:32768.f))return false;
        if(normals)for(float x:palette.normal[i])if(!bounded(x,256))return false;
    }
    return true;
}
unsigned mendPalette(Palette& palette){
    const bool normals=palette.form==NormalForm::rows;const unsigned count=palette.count;
    if(!atMost(palette.form,NormalForm::mirrored)||!count||count>(normals?separateNormals:paletteSize))return count;
    std::array<bool,paletteSize> held{};unsigned sound=0,near=count;
    for(unsigned n=0;n<count;++n){
        bool good=true;
        for(unsigned i=3*n;i<3*n+3;++i){
            for(unsigned c=0;c<4;++c)good&=bounded(palette.position[i][c],c==3?0x1p20f:32768.f);
            if(normals)for(float x:palette.normal[i])good&=bounded(x,256);
        }
        held[n]=good;sound+=good;if(good&&near==count)near=n;
    }
    if(sound==count)return count;
    for(unsigned n=0;n<count;++n){
        if(held[n]){near=n;continue;}
        for(unsigned r=0;r<3;++r){
            Row& to=palette.position[3*n+r];
            if(sound){
                const Row from=palette.position[3*near+r];
                for(unsigned c=0;c<3;++c){const float x=from[c]*0x1p-12f;to[c]=bounded(x,8)?x:0.f;}
                to[3]=from[3];
            }else to={0,0,0,r==2?1024.f:0.f};
            if(!normals)continue;
            if(sound)palette.normal[3*n+r]=palette.normal[3*near+r];
            else{palette.normal[3*n+r]={};palette.normal[3*n+r][r]=1;}
        }
    }
    return sound;
}
bool settleUniforms(DrawUniforms& u){
    bool any=false;
    const auto one=[&](float& x){const auto word=std::bit_cast<std::uint32_t>(x)&0x7fffffffu;if(word&&word<0x20800000u){x=0;any=true;}};
    const auto each=[&](auto& numbers){for(float& x:numbers)one(x);};
    if(u.palette.count<=paletteSize){
        for(unsigned i=0;i<3*u.palette.count;++i)each(u.palette.position[i]);
        if(u.palette.form==NormalForm::rows&&u.palette.count<=separateNormals)for(unsigned i=0;i<3*u.palette.count;++i)each(u.palette.normal[i]);
    }
    for(auto& row:u.viewProjection)each(row);
    for(auto& uv:u.uvTransforms){for(auto& row:uv.rows)each(row);each(uv.offset);}
    for(auto& row:u.projective.rows)each(row);
    for(auto& light:u.points){each(light.position);each(light.color);each(light.falloff);each(light.direction);each(light.angle);one(light.alpha);}
    for(auto& light:u.lights){each(light.toward);each(light.color);}
    each(u.ambient);one(u.motionPhase);
    one(u.linearFog.start);one(u.linearFog.end);one(u.linearFog.center);
    return any;
}
bool validRow(const Row& row){
    for(unsigned c=0;c<4;++c)if(!bounded(row[c],c==3?0x1p20f:32768.f))return false;
    return true;
}
bool validProjection(const std::array<Row,3>& rows){
    for(const auto& row:rows)if(!validRow(row))return false;
    return rows[2]!=Row{};
}
// The model queue restores omitted sections to these exact constant bytes.
// A difference (including padding or negative zero) always takes the normal
// validation path. No storage is shared across records or between cores.
template<class T> static inline bool needsFieldCheck(const T& value,T DrawUniforms::*field){
    return std::memcmp(&value,&(packed::defaultRecord.*field),sizeof(T))!=0;
}
unsigned uniformsRefusal(const DrawUniforms& u,unsigned requiredBone){
    if(u.samplerMask>7)return __LINE__;
    if(needsFieldCheck(u.samplers,&DrawUniforms::samplers))
        for(const auto& sampler:u.samplers)if(!validateSampler(sampler,8))return __LINE__;
    if(requiredBone>=u.palette.count||!validPalette(u.palette))return __LINE__;
    for(const auto& row:u.viewProjection)if(!validRow(row))return __LINE__;
    if(u.viewProjection[3]==Row{})return __LINE__; // Every vertex would have W=0.
    // The program reads one normal per draw (u63.w), posed or the vertex's own.
    bool posedNormal=u.projective.enabled&&u.projective.source==PositionSource::normal;
    bool ownNormal=u.projective.enabled&&u.projective.source==PositionSource::ownNormal;
    if(needsFieldCheck(u.uvTransforms,&DrawUniforms::uvTransforms))for(const auto& transform:u.uvTransforms){
        if(transform.source>UvTransform::ownNormalSource)return __LINE__;
        posedNormal|=transform.source==UvTransform::normalSource;
        ownNormal|=transform.source==UvTransform::ownNormalSource;
        for(const auto& row:transform.rows)for(float x:row)if(!bounded(x,32768))return __LINE__;
        for(float x:transform.offset)if(!bounded(x,32768))return __LINE__;
    }
    if(posedNormal&&ownNormal)return __LINE__;
    // The posed one is a matrix of the game's, which only the rows hold.
    if(posedNormal&&u.palette.form!=NormalForm::rows)return __LINE__;
    if(!atMost(u.projective.source,PositionSource::ownNormal))return __LINE__;
    if(std::memcmp(&u.projective.rows,&packed::defaultRecord.projective.rows,sizeof(u.projective.rows)))
        for(const auto& row:u.projective.rows)for(unsigned c=0;c<4;++c)if(!bounded(row[c],c==3?0x1p20f:32768.f))return __LINE__;
    if(u.projective.enabled&&u.projective.rows[2]==Row{})return __LINE__;
    if(u.projective.ownUv&&(!u.projective.enabled||u.warpCount))return __LINE__;
    // The frame snapshot is read through unit 0's projection or its UV
    // channel transform (no motion track, no generated normal or colour).
    if(u.depthSnapshot&&(!u.sceneSnapshot||u.projective.enabled||u.uvTransforms[1].source>2))return __LINE__;
    if(u.sceneSnapshot&&((u.motionWidth&&u.motionWidth!=32)||(!u.projective.enabled&&u.uvTransforms[0].source>2)))return __LINE__;
    for(float x:u.ambient)if(!bounded(x,1)||x<0)return __LINE__;
    // 8 selects vertex RGB for both material and ambient. 2 may still
    // select register alpha. A register RGB or instanced ambient conflicts.
    if(u.channelMask>4 && (!(u.channelMask==8||u.channelMask==10)||!u.lit))return __LINE__;
    if(u.channelMask==4){
        if(!u.lit||u.motionWidth||u.palette.count!=separateNormals||u.palette.form!=NormalForm::rows)return __LINE__;
        for(const auto& row:u.palette.normal)if(row[3]<0||row[3]>1)return __LINE__;
    }
    if(u.motionWidth){
        if((u.motionWidth!=32&&u.motionWidth!=64&&u.motionWidth!=128&&u.motionWidth!=256)||u.lit||u.projective.enabled!=(u.motionWidth==32)||
           !bounded(u.motionPhase,1)||u.motionPhase<0)return __LINE__;
    }
    if(u.pointCount>u.points.size()||(u.pointCount&&!u.lit))return __LINE__;
    // A lit alpha channel rides on the colour's lighting; unlit: no ambient.
    if((u.alphaLit&&!u.lit)||(!u.alphaLit&&u.alphaAmbient))return __LINE__;
    for(unsigned i=0;i<u.pointCount;++i){
        const auto& light=u.points[i];
        for(float x:light.position)if(!bounded(x,0x1p20))return __LINE__;
        for(float x:light.color)if(!bounded(x,1)||x<0)return __LINE__;
        if(!bounded(light.alpha,1)||light.alpha<0)return __LINE__;
        // GX distance coefficients as the game set them (GXInitLightAttnK
        // takes any value; lamps in R_SP01 and R_SP128 fell outside 0..32768):
        // finite, within 2^20 and not all zero (J3DModel.cpp nativeFalloffUsable
        // leaves the others out and logs the first).
        for(float x:light.falloff)if(!bounded(x,0x1p20))return __LINE__;
        if(light.falloff[0]==0&&light.falloff[1]==0&&light.falloff[2]==0)return __LINE__;
        for(float x:light.direction)if(!bounded(x,2))return __LINE__;
        for(float x:light.angle)if(!bounded(x,32768))return __LINE__;
    }
    const auto& fog=u.linearFog;
    if(!atMost(fog.curve,FogCurve::reverseSquared))return __LINE__;
    if(fog.enabled&&(!fog.supplied||!bounded(fog.start,0x1p20)||!bounded(fog.end,0x1p20)||
        fog.end-fog.start<.01f))return __LINE__;
    if(fog.enabled&&fog.radial){
        if(!bounded(fog.center,32768)||!bounded(fog.canvasWidth,32768)||fog.canvasWidth<1||
           !bounded(fog.viewportWidth,32768)||fog.viewportWidth<1)return __LINE__;
        for(float k:fog.radius)if(!bounded(k,64)||k<1.f/64)return __LINE__;
    }
    if(needsFieldCheck(u.lights,&DrawUniforms::lights))for(const auto& light:u.lights){
        float n=0;for(float x:light.toward){if(!bounded(x,1))return __LINE__;n+=x*x;}
        if(n!=0&&std::abs(n-1)>0.001f)return __LINE__;
        for(float x:light.color)if(!bounded(x,1)||x<0)return __LINE__;
    }
    return 0;
}
bool validateUniforms(const DrawUniforms& u,unsigned requiredBone){return uniformsRefusal(u,requiredBone)==0;}
bool validateMaterial(const Material& m){
    if(!m.stageCount||m.stageCount>6||m.textureMask>7||!atMost(m.blend,Blend::custom)||!atMost(m.cull,Cull::back)||
       !atMost(m.depth,Compare::greaterEqual)||!atMost(m.alpha,Compare::greaterEqual)||m.bufferRgbMask>15||m.bufferAlphaMask>15)return false;
    if(m.perDrawFog&&m.fog)return false;
    if(m.fogAfter&&m.fog)return false; // Only per-draw fog can follow the passes.
    if(!atMost(m.route,Route::composite))return false;
    // Intermediate passes never write depth, test alpha or fog; the
    // composite reads the intermediate colour on unit0 (units 1-2 may
    // sample the material's own images when it finishes the expression).
    if((m.route==Route::intermediateFirst||m.route==Route::intermediate)&&
       (m.depthWrite||m.alpha!=Compare::always||m.fog||m.perDrawFog||m.fogAfter))return false;
    if(m.route==Route::composite&&(!(m.textureMask&1)||m.fogAfter))return false;
    // Direct passes belong to the main target; their fog is per draw.
    if((m.fogBlack||m.laterPass||m.alphaTestDepthOnly)&&(m.route!=Route::main||m.fogAfter||m.fog))return false;
    if(m.laterPass&&(m.depthWrite||m.alphaTestDepthOnly))return false;
    if(m.alphaTestDepthOnly&&(m.depthWrite||m.alpha==Compare::always))return false;
    const auto& blend=m.customBlend;
    if(!atMost(blend.color,BlendEquation::maximum)||!atMost(blend.alpha,BlendEquation::maximum))return false;
    for(auto factor:{blend.colorSource,blend.colorDestination,blend.alphaSource,blend.alphaDestination})if(!atMost(factor,BlendFactor::oneMinusDestinationAlpha))return false;
    for(unsigned i=0;i<m.stageCount;++i){const auto& s=m.stages[i];
        for(auto binding:s.constantBindings)if(binding>maxParameterBinding)return false;
        if(!atMost(s.rgbFunction,Combine::addMultiply)||!atMost(s.alphaFunction,Combine::addMultiply)||s.alphaFunction==Combine::dot3||s.rgbScale>2||s.alphaScale>2)return false;
        for(unsigned c=0;c<3;++c){
            if(!atMost(s.rgb[c],Source::buffer)||!atMost(s.alpha[c],Source::buffer)||!atMost(s.rgbOperand[c],ColorOperand::oneMinusBlue)||!atMost(s.alphaOperand[c],AlphaOperand::oneMinusBlue))return false;
        }
        const auto arity=[](Combine f){return f==Combine::replace?1u:(f==Combine::interpolate||f==Combine::multiplyAdd||f==Combine::addMultiply?3u:2u);};
        for(unsigned a=0;a<2;++a)for(unsigned c=0;c<arity(a?s.alphaFunction:s.rgbFunction);++c){
            auto source=a?s.alpha[c]:s.rgb[c];
            if(i==0&&source==Source::previous)return false;
            if(source>=Source::texture0&&source<=Source::texture2&&!(m.textureMask&(1u<<(unsigned(source)-unsigned(Source::texture0)))))return false;
        }
    }
    if(m.fog)for(float x:m.fogValues)if(!bounded(x,1)||x<0)return false;
    return true;
}
std::uint8_t constantAlpha(const Material& m){
    std::uint8_t previous=0,buffer=(m.bufferColor>>24)==255?opaqueAlpha:0;
    // The buffer a stage reads was filled by the stage two before it.
    std::uint8_t pending=buffer;
    for(unsigned i=0;i<m.stageCount;++i){
        const auto& s=m.stages[i];
        const std::uint8_t constant=s.constantBindings[3]?s.constantBindings[3]:(s.constant>>24)==255?opaqueAlpha:0;
        auto input=[&](unsigned n)->std::uint8_t{
            if(s.alphaOperand[n]!=AlphaOperand::alpha)return 0;
            switch(s.alpha[n]){
            case Source::constant:return constant;
            case Source::previous:return previous;
            case Source::buffer:return buffer;
            default:return 0;
            }
        };
        std::uint8_t out=0;
        if(!s.alphaScale){
            if(s.alphaFunction==Combine::replace)out=input(0);
            else if(s.alphaFunction==Combine::modulate){
                const auto a=input(0),b=input(1);
                out=a==opaqueAlpha?b:b==opaqueAlpha?a:0;
            }
        }
        buffer=pending;
        if(m.bufferAlphaMask&(1u<<i))pending=out;
        previous=out;
    }
    return previous;
}
std::size_t textureBytes(const TextureInfo& info){
    auto pow2=[](unsigned n){return n>=8&&n<=1024&&!(n&(n-1));};
    if(!pow2(info.width)||!pow2(info.height)||!info.mipLevels||info.mipLevels>8||!atMost(info.format,TextureFormat::la4)||!atMost(info.wrapS,Wrap::mirror)||!atMost(info.wrapT,Wrap::mirror))return 0;
    unsigned w=info.width,h=info.height;std::size_t total=0;
    for(unsigned i=0;i<info.mipLevels;++i){
        if(w<8||h<8)return 0;
        const std::size_t pixels=w*h;
        total+=info.format==TextureFormat::rgba8?pixels*4:(info.format==TextureFormat::rgb565||info.format==TextureFormat::la8||info.format==TextureFormat::rgba5551)?pixels*2:info.format==TextureFormat::etc1?pixels/2:pixels;
        w>>=1;h>>=1;
    }
    return total;
}
}
