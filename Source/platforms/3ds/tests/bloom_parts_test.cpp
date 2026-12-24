// The bloom in two parts (native_bloom.hpp BloomPart): the real
// native_screen_pass_ctru.cpp on a software PICA, with textures in the
// console's 8x8 Morton order and the texture filter, the combiners and the
// blender in eight bits. Tools/3ds/test_bloom_parts.py builds and runs it.
#include <3ds.h>
#include <citro3d.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#undef assert
#define assert(x) ((x)?void():(std::fprintf(stderr,"line %d: %s\n",__LINE__,#x),std::exit(1)))
extern "C" void OSReport(const char* f,...){va_list a;va_start(a,f);std::vfprintf(stderr,f,a);va_end(a);}
#include PASS
namespace mock {
using Pixel=std::array<int,4>;
C3D_Tex* unit[3]{};C3D_TexEnv env[6]{};C3D_AttrInfo attributes;C3D_BufInfo buffers;const void* vertices{};
C3D_FrameBuf* target{};C3D_RenderTarget screen{};void* pair{};
int view[4]{},box[4]{};unsigned blend[6]{},mask{},alphaRef{},bufferMask[2]{};bool scissor{},alphaTest{};
unsigned draws{},drawn{},copies{};
unsigned morton(unsigned x,unsigned y){unsigned r=0;for(unsigned b=0;b<3;++b)r|=((x>>b)&1)<<(2*b)|((y>>b)&1)<<(2*b+1);return r;}
u32& cell(void* base,unsigned width,unsigned x,unsigned y){return static_cast<u32*>(base)[((y>>3)*(width>>3)+(x>>3))*64+morton(x&7,y&7)];}
Pixel split(u32 v){return {int(v>>24),int(v>>16&255),int(v>>8&255),int(v&255)};}
u32 pack(const Pixel& c){return u32(c[0])<<24|u32(c[1])<<16|u32(c[2])<<8|u32(c[3]);}
Pixel sample(const C3D_Tex& t,double s,double v){ // row 0 in memory is t = 1
    const int w=t.width,h=t.height;const auto at=[&](int x,int y){return split(cell(t.data,w,std::clamp(x,0,w-1),std::clamp(y,0,h-1)));};
    const double x=s*w,y=(1-v)*h;
    if(!(t.param&GPU_TEXTURE_MAG_FILTER(GPU_LINEAR)))return at(int(std::floor(x)),int(std::floor(y)));
    const int i=int(std::floor(x-.5)),j=int(std::floor(y-.5));const double fx=x-.5-i,fy=y-.5-j;std::array<double,4> sum{};
    for(int b=0;b<2;++b)for(int a=0;a<2;++a){const auto c=at(i+a,j+b);for(int n=0;n<4;++n)sum[n]+=c[n]*(a?fx:1-fx)*(b?fy:1-fy);}
    Pixel out;for(int n=0;n<4;++n)out[n]=int(std::floor(sum[n]+1e-4));return out;
}
int whole(double v){return std::clamp(int(std::floor(v+.5)),0,255);}
Pixel combine(const Pixel* texture){
    Pixel previous{255,255,255,255},buffer{},next{};
    for(int n=0;n<6;++n){
        const auto& e=env[n];const Pixel constant{int(e.color&255),int(e.color>>8&255),int(e.color>>16&255),int(e.color>>24)};
        const auto source=[&](unsigned id)->Pixel{
            if(id>=GPU_TEXTURE0&&id<=GPU_TEXTURE2)return texture[id-GPU_TEXTURE0];
            if(id==GPU_PRIMARY_COLOR)return {255,255,255,255}; // the vertex program's white
            assert(id==GPU_CONSTANT||id==GPU_PREVIOUS||id==GPU_PREVIOUS_BUFFER);
            return id==GPU_CONSTANT?constant:id==GPU_PREVIOUS?previous:buffer;
        };
        Pixel out{};
        for(int c=0;c<4;++c){
            const bool alpha=c==3;double v[3];
            for(int k=0;k<3;++k){
                const auto s=source((alpha?e.srcAlpha:e.srcRgb)>>(4*k)&15);const unsigned op=alpha?e.opAlpha>>(4*k)&7:e.opRgb>>(4*k)&15;
                // Alpha: A R G B, each also inverted. Colour: the colour, alpha, then R, G and B at 4, 8 and 12.
                const int part=alpha?std::array{3,0,1,2}[op/2]:op<2?c:op<4?3:int(op/4)-1;v[k]=op&1?255-s[part]:s[part];
            }
            double r=0;
            switch(alpha?e.funcAlpha:e.funcRgb){
            case GPU_REPLACE:r=v[0];break;case GPU_MODULATE:r=v[0]*v[1]/255;break;case GPU_ADD:r=v[0]+v[1];break;case GPU_SUBTRACT:r=v[0]-v[1];break;
            case GPU_INTERPOLATE:r=(v[0]*v[2]+v[1]*(255-v[2]))/255;break;case GPU_MULTIPLY_ADD:r=v[0]*v[1]/255+v[2];break;default:assert(false);}
            out[c]=std::min(whole(r)<<(alpha?e.scaleAlpha:e.scaleRgb),255);
        }
        previous=out;buffer=next;
        for(int c=0;c<4;++c)if(n<4&&(bufferMask[c==3]>>n&1))next[c]=out[c];
    }
    return previous;
}
}
extern "C" {
void* linearMemAlign(size_t n,size_t a){void* p{};assert(!posix_memalign(&p,std::max<size_t>(a,16),n));std::memset(p,0xcd,n);return p;}
void linearFree(void* p){std::free(p);}
Result GSPGPU_FlushDataCache(const void*,u32){return 0;}
DVLB_s* DVLB_ParseFile(u32*,u32){static DVLE_s e{};static DVLB_s b{};b.DVLE=&e;return &b;}
void DVLB_Free(DVLB_s*){}
Result shaderProgramInit(shaderProgram_s*){return 0;}Result shaderProgramFree(shaderProgram_s*){return 0;}Result shaderProgramSetVsh(shaderProgram_s*,DVLE_s*){return 0;}
void C3D_BindProgram(shaderProgram_s*){}
C3D_AttrInfo* C3D_GetAttrInfo(void){return &mock::attributes;}void AttrInfo_Init(C3D_AttrInfo*){}int AttrInfo_AddLoader(C3D_AttrInfo*,int,GPU_FORMATS,int){return 0;}
C3D_BufInfo* C3D_GetBufInfo(void){return &mock::buffers;}void BufInfo_Init(C3D_BufInfo*){}int BufInfo_Add(C3D_BufInfo*,const void* p,ptrdiff_t,int,u64){mock::vertices=p;return 0;}
void C3D_StencilTest(bool,GPU_TESTFUNC,int,int,int){}void C3D_StencilOp(GPU_STENCILOP,GPU_STENCILOP,GPU_STENCILOP){}
void C3D_FogGasMode(GPU_FOGMODE,GPU_GASMODE,bool){}void C3D_CullFace(GPU_CULLMODE){}void C3D_DepthMap(bool,float,float){}void C3D_EarlyDepthTest(bool,GPU_EARLYDEPTHFUNC,u32){}
void C3D_AlphaTest(bool on,GPU_TESTFUNC f,int r){mock::alphaTest=on;mock::alphaRef=r;assert(!on||f==GPU_GREATER);}
void C3D_TexEnvBufUpdate(int mode,int mask){for(int n=0;n<2;++n)if(mode&(n?C3D_Alpha:C3D_RGB))mock::bufferMask[n]=mask;}
void C3D_SetScissor(GPU_SCISSORMODE m,u32 l,u32 t,u32 r,u32 b){mock::scissor=m!=GPU_SCISSOR_DISABLE;const int v[]{int(l),int(t),int(r),int(b)};std::copy(v,v+4,mock::box);}
void C3D_DepthTest(bool on,GPU_TESTFUNC,GPU_WRITEMASK m){assert(!on);mock::mask=m;}
void C3D_AlphaBlend(GPU_BLENDEQUATION a,GPU_BLENDEQUATION b,GPU_BLENDFACTOR c,GPU_BLENDFACTOR d,GPU_BLENDFACTOR e,GPU_BLENDFACTOR f){assert(a==GPU_BLEND_ADD&&b==GPU_BLEND_ADD);const unsigned v[]{a,b,c,d,e,f};std::copy(v,v+6,mock::blend);}
void C3D_SetViewport(u32 x,u32 y,u32 w,u32 h){const int v[]{int(x),int(y),int(w),int(h)};std::copy(v,v+4,mock::view);}
C3D_TexEnv* C3D_GetTexEnv(int n){return &mock::env[n];}
void C3D_TexBind(int n,C3D_Tex* t){mock::unit[n]=t;}
bool C3D_TexInitWithParams(C3D_Tex* t,C3D_TexCube*,C3D_TexInitParams p){*t={};t->size=p.width*p.height*4;t->data=linearMemAlign(t->size,16);t->width=p.width;t->height=p.height;t->fmt=p.format;return true;}
void C3D_TexDelete(C3D_Tex* t){std::free(t->data);*t={};}
C3D_RenderTarget* C3D_RenderTargetCreateFromTex(C3D_Tex* t,GPU_TEXFACE,int,C3D_DEPTHTYPE){auto* r=new C3D_RenderTarget{};r->frameBuf.colorBuf=t->data;r->frameBuf.width=t->width;r->frameBuf.height=t->height;r->frameBuf.colorFmt=GPU_RB_RGBA8;return r;}
void C3D_RenderTargetDelete(C3D_RenderTarget* t){delete t;}
bool C3D_FrameDrawOn(C3D_RenderTarget* t){mock::target=&t->frameBuf;C3D_SetViewport(0,0,t->frameBuf.width,t->frameBuf.height);return true;}
void C3D_SyncTextureCopy(u32* in,u32 inDim,u32* out,u32 outDim,u32 size,u32){
    const auto line=[](u32 d){return (d&0xffff)*4;};const auto gap=[](u32 d){return (d>>16)*4;};
    for(u32 n=0;n<size/4;++n)out[n+n/line(outDim)*gap(outDim)]=in[n+n/line(inDim)*gap(inDim)];
    ++mock::copies;
}
void C3D_DrawElements(GPU_Primitive_t,int count,int,const void* indices){
    using namespace mock;const auto* v=static_cast<const dusk::native::ScreenVertex*>(vertices);const auto* ix=static_cast<const u16*>(indices);
    const int width=target->width,height=target->height;std::vector<char> seen(size_t(width)*height);
    ++draws;
    for(int k=0;k<count;k+=3){
        double x[3],y[3];for(int n=0;n<3;++n){const auto& p=v[ix[k+n]].position;x[n]=(p[0]/p[3]+1)/2*view[2]+view[0];y[n]=(p[1]/p[3]+1)/2*view[3]+view[1];}
        const double area=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]);if(std::abs(area)<1e-9)continue;
        const auto low=[](const double* a){return std::max(0,int(std::floor(std::min({a[0],a[1],a[2]}))));};
        const auto high=[](const double* a,int last){return std::min(last,int(std::ceil(std::max({a[0],a[1],a[2]}))));};
        for(int py=low(y);py<=high(y,height-1);++py)for(int px=low(x);px<=high(x,width-1);++px){
            if(scissor&&(px<box[0]||px>=box[2]||py<box[1]||py>=box[3]))continue;
            const double qx=px+.5,qy=py+.5,l1=((qx-x[0])*(y[2]-y[0])-(x[2]-x[0])*(qy-y[0]))/area,l2=((x[1]-x[0])*(qy-y[0])-(qx-x[0])*(y[1]-y[0]))/area,l0=1-l1-l2;
            if(l0<-1e-9||l1<-1e-9||l2<-1e-9)continue;
            auto& once=seen[size_t(py)*width+px];if(once)continue;
            once=1;++drawn;
            Pixel texture[3]{};
            for(unsigned u=0;u<3;++u)if(unit[u]&&unit[u]->data&&unit[u]->data!=target->colorBuf){
                const auto at=[&](int n){return v[ix[k]].texcoord[u][n]*l0+v[ix[k+1]].texcoord[u][n]*l1+v[ix[k+2]].texcoord[u][n]*l2;};texture[u]=sample(*unit[u],at(0),at(1));}
            const auto s=combine(texture);if(alphaTest&&unsigned(s[3])<=alphaRef)continue;
            u32& memory=cell(target->colorBuf,width,px,height-1-py);const auto d=split(memory);auto out=d;
            const auto factor=[&](unsigned f,int n)->double{switch(f){case GPU_ZERO:return 0;case GPU_ONE:return 1;case GPU_SRC_ALPHA:return s[3]/255.;
                case GPU_ONE_MINUS_SRC_ALPHA:return 1-s[3]/255.;case GPU_ONE_MINUS_DST_COLOR:return 1-d[n]/255.;}assert(false);return 0;};
            for(int n=0;n<4;++n)if(mask>>n&1)out[n]=whole(s[n]*factor(blend[n==3?4:2],n)+d[n]*factor(blend[n==3?5:3],n));
            memory=pack(out);
        }
    }
}
}
namespace dusk::pica::game {void resumeQueued(){assert(!mock::scissor&&!mock::alphaTest&&!mock::bufferMask[0]&&!mock::bufferMask[1]);}}
const unsigned char native_screen_pass_shader[4]{};const unsigned native_screen_pass_shader_size=4;
namespace dusk::native {
FramebufferHandle activeFramebuffer(){return &mock::screen;}
FramebufferHandle mainFramebuffer(){return &mock::screen;}
bool platformBindFramebuffer(FramebufferHandle){
    static C3D_FrameBuf both;mock::target=&mock::screen.frameBuf;
    if(stereo::pairMemory){both=mock::screen.frameBuf;both.colorBuf=stereo::pairMemory;both.height*=2;mock::target=&both;}
    C3D_SetViewport(0,0,mock::target->width,mock::target->height);return true;
}
bool platformClearFramebuffer(FramebufferHandle,std::uint32_t,std::uint32_t){return true;}
bool platformPrepareGpuDraw(){return true;}
GpuCompletion platformReserveGpuEntries(unsigned,std::uint64_t){return GpuCompletion::complete;}
GpuCompletion platformCompleteGpu(std::uint64_t){return GpuCompletion::complete;}
unsigned gpuCanaryTransferLevel(){return 0;}
float platformFarthestDepth(FramebufferHandle,unsigned,unsigned,unsigned,unsigned){return 1;}
}
using namespace dusk::native;
constexpr int columns=400,rows=240;
struct Test {
    int eyes;std::vector<u32> memory;
    u32& at(int eye,int x,int y){return mock::cell(memory.data(),rows,rows-1-y,eye*columns+x);}
    // A dark room with a lamp and a window, a little apart in the two eyes.
    explicit Test(int eyes):eyes(eyes),memory(size_t(rows)*columns*eyes){
        for(int e=0;e<eyes;++e)for(int y=0;y<rows;++y)for(int x=0;x<columns;++x){
            const int u=x+5*e,grain=(u*7+y*13)%11;const bool lamp=std::hypot(u-90,y-120)<9,window=u>300&&u<350&&y>40&&y<90;
            const int base=24+u/16+y/12+grain;at(e,x,y)=mock::pack({lamp?255:window?190:base,lamp?230:window?205:base*3/4,lamp?150:window?225:base/2,77});
        }
    }
    void pass(BloomSettings s,BloomPart part){
        auto& f=mock::screen.frameBuf;f.width=rows;f.height=columns;f.colorFmt=GPU_RB_RGBA8;f.colorBuf=f.depthBuf=memory.data()+size_t(eyes-1)*rows*columns;
        stereo::pairMemory=eyes==2?memory.data():nullptr;platformBindFramebuffer(&mock::screen);
        s.part=part;if(part==BloomPart::finish)s.haze=0; // the game gives the haze once
        assert(runBloom(s));
    }
};
// What the game draws between the two parts: a sheet of additive mist.
constexpr int left=170,right=290,top=70,bottom=160;
bool inside(int x,int y){return x>=left&&x<right&&y>=top&&y<bottom;}
void mist(Test& t){
    for(int e=0;e<t.eyes;++e)for(int y=top;y<bottom;++y)for(int x=left;x<right;++x){
        auto c=mock::split(t.at(e,x,y));for(int n=0;n<3;++n)c[n]=std::min(255,c[n]+std::array{190,150,110}[n]);t.at(e,x,y)=mock::pack(c);}
}
template<class Check>void compare(Test& a,Test& b,Check check){
    for(int e=0;e<a.eyes;++e)for(int y=0;y<rows;++y)for(int x=0;x<columns;++x){
        const auto p=mock::split(a.at(e,x,y)),q=mock::split(b.at(e,x,y));for(int n=0;n<3;++n)check(e,x,y,n,p[n],q[n]);}
}
int main(){
    assert(initializeScreenPasses());
    struct Look {const char* name;unsigned mode,point,size,ratio;std::array<std::uint8_t,4> blend,mono;unsigned haze,top,bottom;};
    const Look looks[]{ // d_kankyo_data.cpp l_kydata_BloomInf_tbl
        {"lava",0,0x52,0x64,0x3c,{0xff,0xc2,0x70,0xba},{},0,0,240},
        {"lava with haze",0,0x52,0x64,0x3c,{0xff,0xc2,0x70,0xba},{},90,0,240},
        {"field between bars",1,0x64,0x50,0x50,{0xff,0xd7,0x96,0xff},{},0,35,205},
        {"twilight",0,0x28,0x46,0x87,{0xcf,0xb1,0x38,0xd2},{255,255,255,0x60},0,0,240},
        {"grove of the past",1,0x46,0x5a,0x41,{0x3c,0x50,0x46,0xff},{0xfa,0xff,0x9b,0x78},0,0,240},
    };
    const auto fresh=[]{screenPassesNewPicture();mock::draws=mock::drawn=mock::copies=0;};
    for(int eyes:{1,2})for(const auto& look:looks){
        BloomSettings s;s.glow=true;s.mode=look.mode;s.point=look.point;s.blurSize=look.size;s.blurRatio=look.ratio;s.blend=look.blend;s.mono=look.mono;
        s.haze=look.haze;s.hazeAmplitude=.01f;s.hazePhase=3;s.top=look.top;s.bottom=look.bottom;
        const bool filter=s.mono[3],twoQuads=filter&&s.mode==1;
        const Test start(eyes);
        Test whole=start;fresh();whole.pass(s,BloomPart::whole);
        fresh();whole=start;whole.pass(s,BloomPart::whole); // the first pass made the surfaces
        const unsigned draws=mock::draws,drawn=mock::drawn,copies=mock::copies;
        // Nothing drawn in between: the same picture for the same work.
        Test parts=start;fresh();parts.pass(s,BloomPart::source);
        if(!s.haze)assert(parts.memory==start.memory);
        parts.pass(s,BloomPart::finish);
        int most=0;compare(whole,parts,[&](int,int,int,int,int a,int b){most=std::max(most,std::abs(a-b));});
        assert(most<=(filter?1:0));
        assert(mock::copies==copies&&mock::draws==draws+twoQuads&&mock::drawn==drawn+(twoQuads?96000u*eyes:0));
        // The mist is seen and scaled like the frame, and nothing else changes: it has no glow.
        Test misty=start;fresh();misty.pass(s,BloomPart::source);Test before=misty;mist(misty);Test after=misty;misty.pass(s,BloomPart::finish);
        const double scale=s.blend[3]/255.*(255-s.mono[3])/255.;
        compare(parts,misty,[&](int e,int x,int y,int n,int a,int b){
            if(!inside(x,y)){assert(a==b);return;}
            const int added=mock::split(after.at(e,x,y))[n]-mock::split(before.at(e,x,y))[n];
            if(s.mode==0&&b<255)assert(std::abs(b-a-added*scale)<=1.5);
            if(s.mode==1)assert(b>=a);
        });
        // One pass over the finished picture spreads the mist's light around it.
        Test late=start;mist(late);fresh();late.pass(s,BloomPart::whole);
        unsigned lit=0;compare(whole,late,[&](int,int x,int y,int,int a,int b){lit+=!inside(x,y)&&b>a+2;});
        assert(lit>2000);
        // A finish without its source is that one pass, now and after a source nobody finished.
        Test alone=start;mist(alone);fresh();alone.pass(s,BloomPart::finish);
        if(!s.haze)assert(alone.memory==late.memory);
        Test left=start;fresh();left.pass(s,BloomPart::source);left=start;fresh();left.pass(s,BloomPart::whole);assert(left.memory==whole.memory);
        std::printf("%s, %d eye%s: %u draws, %u pixels, %u copies; parts at most %d apart; %u channels lit by a mist in one pass\n",
            look.name,eyes,eyes==1?"":"s",draws,drawn,copies,most,lit);
    }
    std::puts("The bloom in two parts passed.");
}
