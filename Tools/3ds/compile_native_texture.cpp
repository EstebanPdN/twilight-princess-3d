// Mac-only asset compiler adapter. This executable is never linked on 3DS.
// The existing bounded source decoder is reused offline; emitted bytes contain
// only native PICA image storage, with no source header/register state.
#include "../../Source/platforms/3ds/runtime/texture_gx.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>
#include <cstdint>
#include <bit>
#include <cstdlib>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
static_assert(std::endian::native==std::endian::little);
namespace {
using dusk::native::NativeTextureFormat;
// One stored texel of a decoded plan as the tool's ABGR8 output (bit
// replication, as the PICA expands 4-, 5- and 6-bit channels).
void expandTexel(NativeTextureFormat format,const std::uint8_t* t,std::uint8_t* out){
    auto five=[](unsigned v){return std::uint8_t((v<<3)|(v>>2));};
    const bool wide=format==NativeTextureFormat::rgb565||format==NativeTextureFormat::rgba5551;
    const unsigned v=wide?unsigned(t[0])|unsigned(t[1])<<8:0u; // LA4 is one byte
    switch(format){
    case NativeTextureFormat::rgba8:for(unsigned k=0;k<4;++k)out[k]=t[k];break;
    case NativeTextureFormat::la8:out[0]=t[0];out[1]=out[2]=out[3]=t[1];break;
    case NativeTextureFormat::la4:out[0]=std::uint8_t((t[0]&15)*17);out[1]=out[2]=out[3]=std::uint8_t((t[0]>>4)*17);break;
    case NativeTextureFormat::rgb565:out[0]=255;out[1]=five(v&31);out[2]=std::uint8_t(((v>>5)&63)<<2|((v>>5)&63)>>4);out[3]=five(v>>11);break;
    case NativeTextureFormat::rgba5551:out[0]=v&1?255:0;out[1]=five((v>>1)&31);out[2]=five((v>>6)&31);out[3]=five(v>>11);break;
    }
}
// worldMips offline (runtime/texture_gx.hpp, gx_texture_pica.cpp
// planWorldMips): the GX build makes the levels of a world image in the
// compact format its cache stores (setGxTextureCompact, on by default), from
// the last level the game reads, with the draw's alpha-test reference.
// `reference` < 0: the alpha test is not one threshold, so images with
// multi-bit alpha get no levels (mipStats.refusedAlpha). `weight`: a blend
// multiplies by the tested alpha (planGeneratedMips). Returns the
// generated levels in the output's own format (ABGR8, or RGB565 when the
// output is packed) and their count; nothing when GX would make none.
bool generatedTail(std::span<const std::uint8_t> source,int reference,unsigned keep,bool weight,bool packed,
                   std::vector<std::uint8_t>& tail,unsigned& levels){
    dusk::native::NativeTexturePlan plan;
    if(!dusk::native::inspectNativeTexture(source,plan,false,false,true))return false;
    const bool multiBitAlpha=plan.format!=NativeTextureFormat::rgb565&&plan.format!=NativeTextureFormat::rgba5551;
    if(multiBitAlpha&&reference<0)return false;
    if(packed&&plan.format!=NativeTextureFormat::rgb565)return false; // RGB565 output stays packed
    if(!dusk::native::planGeneratedMips(plan,std::uint8_t(reference<0?0:reference),keep,weight))return false;
    std::vector<std::uint8_t> decoded(plan.outputBytes);
    if(!dusk::native::decodeNativeTexture(source,plan,decoded))return false;
    const auto bytes=dusk::native::nativeTextureGeneratedBytes(plan);
    const auto bpp=dusk::native::nativeTextureBytesPerPixel(plan.format);
    const auto* at=decoded.data()+decoded.size()-bytes;
    if(packed)tail.assign(at,at+bytes);
    else{
        tail.resize(bytes/bpp*4);
        for(std::size_t n=0;n<bytes/bpp;++n)expandTexel(plan.format,at+n*bpp,&tail[n*4]);
    }
    levels=plan.mipCount;return true;
}
// The same levels, made for what a draw shows of the image when halving alone
// would not keep it (native_level_light.py). `plain`: nothing shows its colour
// through its own alpha, so each channel is halved by itself; the alpha's
// weight made intensity images lighter the smaller they were seen. `spread`:
// a threshold cuts the alpha times something else (a portal's squares, the
// rows of signs in the Palace of Twilight), and no one reference stands for
// it: every level gets the base level's alphas in the order of its own, so
// that any threshold lets the same share through. A ramp: the image shows
// nothing up to one alpha, all from another and a straight line between them,
// so a level's texel gets the alpha that shows the mean of what its texels
// show, and thin lines stay whole and grow faint, as they do up close
// (the circle of signs before the palace). ABGR8, PICA order, every
// level under the last one the game reads. False without a texel to see
// through: the GX generator's own levels are right then. Colours whose alpha
// fits four bits keep it so: finer ones would cost the image ETC1A4, and four
// times the memory the PICA reads (14 images of the disc, 1.8 MB).
struct Ramp{double from=0,to=0;};
bool shownTail(std::span<const std::uint8_t> source,unsigned keep,bool spread,const Ramp* ramp,
               std::vector<std::uint8_t>& output,unsigned& levels){
    dusk::native::NativeTexturePlan plan;
    if(!dusk::native::inspectNativeTexture(source,plan,false,false,true))return false;
    const unsigned authored=plan.mipCount;
    if(!dusk::native::planGeneratedMips(plan,0,keep,false))return false;
    const unsigned first=dusk::native::nativeTextureLevelsFrom(plan)+1,count=plan.mipCount;
    if(first>=count||first>authored)return false;
    const auto place=[](unsigned x,unsigned y,unsigned width){
        unsigned morton=0;for(unsigned b=0;b<3;++b)morton|=((x>>b)&1u)<<(2*b)|((y>>b)&1u)<<(2*b+1);
        return std::size_t((y>>3)*(width>>3)+(x>>3))*64+morton;
    };
    std::size_t start=0;
    for(unsigned n=0;n+1<first;++n)start+=std::size_t(plan.width>>n)*(plan.height>>n)*4;
    unsigned w=plan.width>>(first-1),h=plan.height>>(first-1);
    using Texel=std::array<double,4>; // alpha, blue, green, red
    std::vector<Texel> above(std::size_t(w)*h);
    bool grey=true,coloured=false,fourBits=true;
    for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
        const auto* t=&output[start+place(x,y,w)*4];
        for(unsigned k=0;k<4;++k)above[std::size_t(y)*w+x][k]=t[k];
        grey&=t[0]==t[1]&&t[1]==t[2]&&t[2]==t[3];
        coloured|=t[1]!=t[2]||t[2]!=t[3];fourBits&=t[0]%17==0;
    }
    const auto held=[&](double a){return coloured&&fourBits?std::round(a/17)*17:a;};
    std::vector<double> alphas;
    for(const auto& t:above)alphas.push_back(t[0]);
    std::sort(alphas.begin(),alphas.end());
    if(alphas.front()==255)return false;
    std::vector<double> covers; // what each texel of the level above shows of its colour, 0..1
    if(ramp)for(const auto& t:above)covers.push_back(std::clamp((t[0]-ramp->from)/(ramp->to-ramp->from),0.,1.));
    output.resize(start+std::size_t(w)*h*4);
    for(unsigned n=first;n<count;++n){
        const unsigned pw=w;w/=2;h/=2;
        std::vector<Texel> made(std::size_t(w)*h);
        std::vector<double> cover(ramp?made.size():0);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const std::size_t from[4]={std::size_t(2*y)*pw+2*x,std::size_t(2*y)*pw+2*x+1,
                                       std::size_t(2*y+1)*pw+2*x,std::size_t(2*y+1)*pw+2*x+1};
            // The colours count as much as they show.
            const auto share=[&](std::size_t f){return ramp?covers[f]:spread?above[f][0]:1.;};
            auto& t=made[std::size_t(y)*w+x];double weight=0;
            for(const auto f:from)weight+=share(f);
            if(ramp)cover[std::size_t(y)*w+x]=weight/4;
            for(unsigned k=0;k<4;++k){
                const bool weighted=k&&weight>0;double sum=0;
                for(const auto f:from)sum+=above[f][k]*(weighted?share(f):1);
                t[k]=sum/(weighted?weight:4);
            }
        }
        std::vector<double> alpha(made.size());
        for(std::size_t i=0;i<made.size();++i){
            alpha[i]=made[i][0];
            // Texels that show nothing, or all, stay so where a fade moves the ramp.
            if(ramp)alpha[i]=cover[i]<=0?std::min(alpha[i],ramp->from):cover[i]>=1?std::max(alpha[i],ramp->to):
                             ramp->from+cover[i]*(ramp->to-ramp->from);
        }
        if(spread){
            // Equal alphas go by what is around them, so that lines stay lines.
            std::vector<double> around(made.size());
            for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
                double sum=0;
                for(unsigned dy=0;dy<3;++dy)for(unsigned dx=0;dx<3;++dx)sum+=made[std::size_t((y+h+dy-1)%h)*w+(x+w+dx-1)%w][0];
                around[std::size_t(y)*w+x]=sum;
            }
            std::vector<unsigned> order(made.size());
            for(unsigned i=0;i<order.size();++i)order[i]=i;
            std::stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){
                return made[a][0]!=made[b][0]?made[a][0]<made[b][0]:around[a]<around[b];});
            const std::size_t share=alphas.size()/made.size();
            for(std::size_t i=0;i<order.size();++i){
                double sum=0;for(std::size_t k=0;k<share;++k)sum+=alphas[i*share+k];
                alpha[order[i]]=sum/double(share);
            }
        }
        std::vector<std::uint8_t> level(made.size()*4);
        const auto byte=[](double v){return std::uint8_t(std::min(255.,std::max(0.,v))+.5);};
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const std::size_t i=std::size_t(y)*w+x;const auto& t=made[i];auto* to=&level[place(x,y,w)*4];
            to[0]=byte(held(alpha[i]));
            for(unsigned k=1;k<4;++k)to[k]=byte(grey?alpha[i]:t[k]);
        }
        output.insert(output.end(),level.begin(),level.end());above=std::move(made);covers=std::move(cover);
    }
    levels=count;return true;
}
// Levels an artist drew instead of halving the one above: a light beam that
// is empty up close and fades in with distance (cc_MA_Sunbeam_v), moss that
// only shows near. The Mac renderer's own test, so that both pick the same
// level (Aurora texture_convert.cpp, arb_mip_check): each level against the
// base halved again and again by a 2x2 box, all four channels; a mean of the
// root mean square differences above 15 (percent of 256) says drawn.
bool drawnLevels(const std::vector<std::uint8_t>& tiled,bool packed,unsigned width,unsigned height,unsigned levels){
    const unsigned stride=packed?2u:4u;
    std::vector<std::uint8_t> above;
    std::size_t at=0;double total=0;
    for(unsigned level=0;level<levels;++level){
        const unsigned w=std::max(width>>level,1u),h=std::max(height>>level,1u);
        // Tiles are 8x8 Morton blocks; the decoder keeps the smallest levels
        // padded to one tile, so read them through the same layout.
        const unsigned tw=std::max(w,8u),th=std::max(h,8u);
        std::vector<std::uint8_t> texels(std::size_t(w)*h*4);
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            unsigned morton=0;for(unsigned b=0;b<3;++b)morton|=((x>>b)&1u)<<(2*b)|((y>>b)&1u)<<(2*b+1);
            const std::size_t offset=at+(std::size_t((y>>3)*(tw>>3)+(x>>3))*64+morton)*stride;
            if(offset+stride>tiled.size())std::abort();
            auto* out=&texels[(std::size_t(y)*w+x)*4];
            if(packed)expandTexel(NativeTextureFormat::rgb565,&tiled[offset],out);
            else for(unsigned k=0;k<4;++k)out[k]=tiled[offset+k];
        }
        at+=std::size_t(tw)*th*stride;
        if(!level){above=std::move(texels);continue;}
        const unsigned pw=std::max(width>>(level-1),1u),ph=std::max(height>>(level-1),1u);
        std::vector<std::uint8_t> halved(texels.size());double sum=0;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const unsigned x0=std::min(x*2,pw-1),x1=std::min(x0+1,pw-1),y0=std::min(y*2,ph-1),y1=std::min(y0+1,ph-1);
            for(unsigned k=0;k<4;++k){
                const auto from=[&](unsigned sx,unsigned sy){return unsigned(above[(std::size_t(sy)*pw+sx)*4+k]);};
                const std::size_t n=(std::size_t(y)*w+x)*4+k;
                halved[n]=std::uint8_t((from(x0,y0)+from(x1,y0)+from(x0,y1)+from(x1,y1)+2)/4);
                const double d=double(texels[n])-double(halved[n]);sum+=d*d;
            }
        }
        total+=std::sqrt(sum/double(texels.size()))/2.56;above=std::move(halved);
    }
    return levels>1&&total/(levels-1)>15.0;
}
// One image; 0 or why not.
int compile(const std::vector<std::string>& args){
    const auto count=args.size();
    // Optional: generated world levels with the alpha reference ("-": not one
    // threshold), the number of levels the game reads and how they are made:
    // "weight" when a blend reads the tested alpha too, "plain", "spread" and
    // "ramp:FROM:TO" for shownTail (j3d_native_world_mips.py).
    if(count!=2&&count!=4&&count!=5)return 2;
    const std::string way=count==5?args[4]:"";
    Ramp ramp;char rest=0;
    const bool ramped=way.starts_with("ramp:");
    if(ramped&&(std::sscanf(way.c_str(),"ramp:%lf:%lf%c",&ramp.from,&ramp.to,&rest)!=2||!(ramp.from>=0&&ramp.from<ramp.to&&ramp.to<=255)))return 2;
    if(count==5&&way!="weight"&&way!="plain"&&way!="spread"&&!ramped)return 2;
    const bool weight=way=="weight",shown=way=="plain"||way=="spread"||ramped;
    FILE* input=std::fopen(args[0].c_str(),"rb");if(!input)return 3;
    std::fseek(input,0,SEEK_END);const auto size=std::ftell(input);std::rewind(input);
    if(size<32||size>16*1024*1024){std::fclose(input);return 4;}
    std::vector<std::uint8_t> source(size);
    const bool read=std::fread(source.data(),1,source.size(),input)==source.size();std::fclose(input);if(!read)return 5;
    dusk::native::NativeTexturePlan plan;
    if(!dusk::native::inspectNativeTexture(source,plan))return 6;
    // A non-power-of-two (or smaller than 8) image is decoded padded and then
    // resampled to the nearest power of two (by ratio, at least 8), so
    // normalized coordinates keep addressing the same picture (GX clamps such
    // images; there are no mips). Rounding up only would double the memory
    // of the 608-wide title images; j3d_native_textures.py uses the same rule.
    const auto nearest=[](unsigned x){unsigned up=8;while(up<x)up<<=1;const unsigned down=up/2;
        return down>=8&&std::uint64_t(x)*x<std::uint64_t(up)*down?down:up;};
    const bool resample=plan.width!=plan.paddedWidth||plan.height!=plan.paddedHeight;
    if(resample&&plan.mipCount!=1)return 6;
    std::vector<std::uint8_t> decoded(plan.outputBytes);
    if(!dusk::native::decodeNativeTexture(source,plan,decoded))return 7;
    const auto bpp=dusk::native::nativeTextureBytesPerPixel(plan.format);
    const bool packed=plan.format==dusk::native::NativeTextureFormat::rgb565;
    std::vector<std::uint8_t> output;
    if(packed||bpp==4)output=std::move(decoded);
    else {
        output.resize(decoded.size()/bpp*4);
        for(std::size_t n=0;n<decoded.size()/bpp;++n){
            const auto intensity=bpp==2?decoded[n*2+1]:std::uint8_t((decoded[n]>>4)*17);
            const auto alpha=bpp==2?decoded[n*2]:std::uint8_t((decoded[n]&15)*17);
            output[n*4]=alpha;output[n*4+1]=output[n*4+2]=output[n*4+3]=intensity;
        }
    }
    const bool drawn=drawnLevels(output,packed,plan.width,plan.height,plan.mipCount);
    if(resample){
        const unsigned pw=plan.paddedWidth,w=plan.width,h=plan.height,stride=packed?2u:4u;
        const unsigned tw=nearest(w),th=nearest(h);
        auto tiled=[&](unsigned x,unsigned y,unsigned width){
            unsigned morton=0;for(unsigned b=0;b<3;++b)morton|=((x>>b)&1u)<<(2*b)|((y>>b)&1u)<<(2*b+1);
            return (std::size_t((y>>3)*(width>>3)+(x>>3))*64+morton)*stride;
        };
        auto at=[&](unsigned x,unsigned y){return tiled(x,y,pw);};
        std::vector<std::uint8_t> scaled(std::size_t(tw)*th*stride);
        for(unsigned y=0;y<th;++y)for(unsigned x=0;x<tw;++x){
            const float fx=(x+0.5f)*w/tw-0.5f,fy=(y+0.5f)*h/th-0.5f;
            const int x0=fx<0?0:int(fx),y0=fy<0?0:int(fy);
            const int x1=x0+1<int(w)?x0+1:int(w)-1,y1=y0+1<int(h)?y0+1:int(h)-1;
            const float ax=fx<0?0.f:fx-x0,ay=fy<0?0.f:fy-y0;
            auto* out=&scaled[tiled(x,y,tw)];
            if(packed){
                // RGB565: nearest texel (no unpack/requantization).
                const unsigned nx=ax<0.5f?x0:x1,ny=ay<0.5f?y0:y1;
                const auto* in=&output[at(nx,ny)];out[0]=in[0];out[1]=in[1];
            }else{
                const auto *a=&output[at(x0,y0)],*b=&output[at(x1,y0)],*c=&output[at(x0,y1)],*d=&output[at(x1,y1)];
                for(unsigned k=0;k<4;++k){
                    const float top=a[k]+(b[k]-a[k])*ax,bottom=c[k]+(d[k]-c[k])*ax;
                    out[k]=std::uint8_t(top+(bottom-top)*ay+0.5f);
                }
            }
        }
        output=std::move(scaled);
        plan.width=tw;plan.height=th;
    }
    if(count>=4&&!resample){
        const std::string& ref=args[2];
        int reference=-1;
        if(ref!="-"){reference=std::atoi(ref.c_str());if(reference<0||reference>255||std::to_string(reference)!=ref)return 2;}
        const int keep=std::atoi(args[3].c_str());if(keep<1||keep>8)return 2;
        std::vector<std::uint8_t> tail;unsigned levels=0;
        if(shown&&!packed&&shownTail(source,unsigned(keep),way=="spread",ramped?&ramp:nullptr,output,levels))plan.mipCount=std::uint8_t(levels);
        else if(generatedTail(source,shown?0:reference,unsigned(keep),weight,packed,tail,levels)){
            output.insert(output.end(),tail.begin(),tail.end());plan.mipCount=std::uint8_t(levels);
        }
    }
    // Little-endian host is explicit, including this private intermediate.
    const std::uint32_t header[]={0x31474d49,plan.width,plan.height,(packed?1u:0u)|(drawn?2u:0u),plan.mipCount,std::uint32_t(output.size())};
    FILE* target=std::fopen(args[1].c_str(),"wbx");if(!target)return 8;
    const bool written=std::fwrite(header,1,sizeof(header),target)==sizeof(header)&&std::fwrite(output.data(),1,output.size(),target)==output.size();
    return std::fclose(target)||!written?9:0;
}
}
// SOURCE TARGET [REFERENCE LEVELS [WAY]] for one image, or "list" and a file
// with the same for one image a line, a tab between two of them: to start a
// program for each takes longer than its work. The line that fails is printed.
int main(int argc,char** argv){
    if(argc!=3||std::string(argv[1])!="list")return compile({argv+1,argv+argc});
    std::ifstream list(argv[2]);if(!list)return 3;
    std::string line;
    for(unsigned number=0;std::getline(list,line);++number){
        std::vector<std::string> args;std::istringstream words(line);
        for(std::string word;std::getline(words,word,'\t');)args.push_back(word);
        if(const int refused=compile(args)){std::printf("%u",number);return refused;}
    }
    return 0;
}
