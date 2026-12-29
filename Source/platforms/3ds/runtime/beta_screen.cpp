#include "beta_screen.hpp"
#include "control_lcd.hpp"
#include "card_batch.hpp"
#include "title_screen.hpp"
#include "title_prompt.hpp"
#include "companion_game.hpp"
#include "dev_console.hpp"
#include "disc.hpp"
#include "resource_archive.hpp"
#include <3ds.h>
#include <zstd.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// Lower screen of the release build: the crest picture (Tools/3ds/make_lower_screen_art.py).
// Boot logos and health warning: black. Title: the picture 15 % darker with a breathing
// "Press any button" in the game's own font. File select and play: 45 % darker.
// The picture fades with the upper screen (title_screen.hpp, lowerScreenFade).
extern const unsigned char lower_screen[];
extern const unsigned int lower_screen_size;
extern const unsigned char dump_screen[];
extern const unsigned int dump_screen_size;
extern "C" void OSReport(const char*,...);
namespace dusk::native {
namespace {
constexpr int W=320,H=240;
constexpr int titleBrightness=217,playBrightness=140; // of 255: 15 % and 45 % darker
u16* background=nullptr;  // libc heap, kept for the whole run (150 KiB)
#if defined(DUSK_GAME_DIAGNOSTICS)
bool enabled=false;
#else
bool enabled=true;
#endif
enum class Mode{black,title,play};
Mode shown=Mode::black;
int shownLevel=-1;
u64 lastPrompt=0,titleStart=0;
// The prompt mask and its soft shadow, centred on the screen.
u8* promptText=nullptr;
u8* promptShadow=nullptr;
int promptX=0,promptY=0,promptW=0,promptH=0;
unsigned promptVersion=0;

u16 pack(int r,int g,int b){return ((r>>3)<<11)|((g>>2)<<5)|(b>>3);}
u16 mix(u16 a,u16 b,int opacity){
    const int t=255-opacity;
    return ((((a>>11)*t+(b>>11)*opacity)/255)<<11)|
           (((((a>>5)&63)*t+((b>>5)&63)*opacity)/255)<<5)|
           (((a&31)*t+(b&31)*opacity)/255);
}
u16 scale(u16 p,int level){
    return ((((p>>11)*level)>>8)<<11)|(((((p>>5)&63)*level)>>8)<<5)|(((p&31)*level)>>8);
}
u16* framebuffer(){return reinterpret_cast<u16*>(gfxGetFramebuffer(GFX_BOTTOM,GFX_LEFT,nullptr,nullptr));}
// The lower framebuffer is 240x320, rotated: column x holds screen rows bottom to top.
u16& at(u16* fb,int x,int y){return fb[x*H+(H-1-y)];}

// Compress contrast around the crest's own mean, before applying the normal
// fade. The small top-to-bottom light gradient has zero mean. Keep this
// separate from the text and the in-game dashboard.
struct TitleTone {
    int red, green, blue;
    void measure(const u16* image) {
        unsigned r=0,g=0,b=0;
        for(int i=0;i<W*H;++i){
            r+=image[i]>>11;
            g+=(image[i]>>5)&63;
            b+=image[i]&31;
        }
        red=int(r*96/(W*H));
        green=int(g*96/(W*H));
        blue=int(b*96/(W*H));
    }
    u16 apply(u16 p,int y) const {
        // 5/8 contrast. One 5-bit step of lift at the top, reversed at the base.
        const int ramp=(H-1-2*y)*256/(H-1);
        const int r=((p>>11)*160+red+ramp+128)>>8;
        const int g=(((p>>5)&63)*160+green+2*ramp+128)>>8;
        const int b=((p&31)*160+blue+ramp+128)>>8;
        return u16((std::clamp(r,0,31)<<11)|(std::clamp(g,0,63)<<5)|std::clamp(b,0,31));
    }
} titleTone;

// Takes a new prompt from the title actor: centres it and grows a soft shadow under it.
void takePrompt(){
    const TitlePrompt p=titlePrompt();
    if(!p.mask||p.version==promptVersion)return;
    if(p.width<=0||p.height<=0||p.width>1024||p.height>H-2*title_prompt::pad)return;
    const int w=title_prompt::widthFor(p.width)+2*title_prompt::pad;
    const int h=title_prompt::heightFor(p.width,p.height)+2*title_prompt::pad;
    auto* ink=static_cast<u8*>(std::calloc(w*h,1));
    auto* shadow=static_cast<u8*>(std::calloc(w*h,1));
    if(!ink||!shadow){std::free(ink);std::free(shadow);return;}
    title_prompt::render(p.mask,p.width,p.height,ink,shadow);
    std::free(promptText);std::free(promptShadow);
    promptText=ink;promptShadow=shadow;promptVersion=p.version;
    shownLevel=-1;  // clear the old band even if the replacement is narrower
    promptW=w;promptH=h;promptX=(W-w)/2;promptY=(H-h)/2;
}
// The menu retains the title artwork, but never the prompt.
int promptOpacity(){
    if(!titleStart)return 0;
    return title_prompt::opacity(double(svcGetSystemTick()-titleStart)/SYSCLOCK_ARM11);
}
void paintRows(u16* fb,int y0,int y1,int level,int prompt){
    const u16 ink=pack(255,252,241);
    for(int x=0;x<W;++x)for(int y=y0;y<y1;++y){
        const u16 raw=background[y*W+x];
        u16 p=scale(titleTone.apply(raw,y),level);
        const int px=x-promptX,py=y-promptY;
        if(prompt>0&&promptText&&px>=0&&py>=0&&px<promptW&&py<promptH){
            if(const int a=promptShadow[py*promptW+px])p=mix(p,0,a*prompt/255);
            if(const int a=promptText[py*promptW+px])p=mix(p,ink,a*prompt/255);
        }
        at(fb,x,y)=p;
    }
}


// ------------------------------------------------------------ dump screen
// Shown while L+R+SELECT writes the full dump (the game is stopped): the
// Public Beta 01/02 lower screen (Tools/3ds/make_dump_screen_art.py) with the
// gold save-menu trim borrowed from the player's own disc at boot, the dump
// message in the stats area and the progress in the bar. What the game waits for
// when it cannot read (showDiscError: the SD card, or a good copy of a damaged
// data.twilight), the first start's copy of data.twilight (showPreparing) and the
// notice that the save before the last one was loaded (takeOlderSaveLoaded) are
// other texts on the same page.
namespace dump {
constexpr int bx=19,by=185,bw=282,bh=42;           // the bar box of Beta 02
constexpr int areaTop=110,areaBottom=177;          // between the two rules
constexpr char alphabet[]="0123456789.-% msDUMPO NEFAICL";
constexpr int glyphCount=sizeof(alphabet)-1;
constexpr int lineW=280,lineH=20;
enum Line{saving,saved,cancelled,failed,keepOn,pressB,savedIn,gameGoesOn,
          cardUnreadable,goesOnAlone,copyAgain,pressHome,dataDamaged,copyData,damagedBlock,
          preparing,onlyOnce,pressBSkip,olderSave,lastUnread,oneBefore,touchToClose,lineCount};
struct Text {
    u8 glyphs[2][glyphCount][26][16];
    u8 lines[lineCount][lineH][lineW];
    u8 digits[10][lineH][12];
};
constexpr u16 background565=((24>>3)<<11)|((24>>2)<<5)|(24>>3);
Text* text=nullptr;   // libc heap, only while the page is shown (146 KiB)
u16* barSaved=nullptr;  // the composed bar box, to restore under the progress
bool held=false;
bool discError=false;
std::uint32_t damage=data::none; // the block that the page names
unsigned sequence{};
int lastPercent=-1;
u64 noticeEnd{}; // while the notice of an older save is on the page: when it goes by itself

// Save-menu pieces are GX I4 tiles; their texels stay resident (a few KiB).
struct Tile {
    u16 width=0,height=0;
    const u8* texels=nullptr;
    int at(int x,int y) const {
        const auto idx=((y/8)*((width+7)/8)+x/8)*32+(y%8)*4+(x%8)/2;
        return ((texels[idx]>>(x%2?0:4))&15)*17;
    }
    explicit operator bool() const {return texels!=nullptr;}
};
enum TileName{corner,top,side,cap,center,ornament,tileCount};
Tile tiles[tileCount];
u8* tileStore=nullptr;

bool loadTrim(){
    static const char* const names[tileCount]={"tt_horiwaku_lu.bti","tt_horiwaku_top_rr.bti",
        "tt_horiwaku_side_l_rr.bti","tt_button_base0_side.bti","tt_button_base0_center_tate.bti","tt_kazari_kani_00.bti"};
    Disc disc;DiscFile file;
    if(disc.open()!=DiscStatus::ready||disc.findFile("/res/Layout/saveres.arc",file)!=DiscFileStatus::ready||
       !file.size()||file.size()>2*1024*1024)return false;
    u8* bytes=static_cast<u8*>(std::malloc(file.size()));
    bool ok=false;
    do{
        if(!bytes||!disc.readFile(file,0,bytes,file.size()))break;
        RarcArchive arc;
        if(arc.open(bytes,file.size(),{2*1024*1024,256,8192,256*1024})!=ResourceStatus::ready)break;
        BtiInfo info[tileCount];
        std::size_t total=0,sizes[tileCount];
        bool found=true;
        for(int i=0;i<tileCount&&found;++i){
            RarcEntry e;
            found=arc.findFile(names[i],e)==ResourceStatus::ready&&
                  inspectBti(e.contents,256,info[i])==ResourceStatus::ready&&info[i].format==0;
            if(!found)break;
            sizes[i]=std::size_t((info[i].width+7)/8)*((info[i].height+7)/8)*32;
            found=info[i].image.size>=sizes[i];
            total+=sizes[i];
        }
        if(!found||total>64*1024||!(tileStore=static_cast<u8*>(std::malloc(total))))break;
        u8* out=tileStore;
        for(int i=0;i<tileCount;++i){
            std::memcpy(out,info[i].image.data,sizes[i]);
            tiles[i]={info[i].width,info[i].height,out};
            out+=sizes[i];
        }
        ok=true;
    }while(false);
    std::free(bytes);
    return ok;
}
void stamp(u16* fb,const Tile& t,int x,int y,int w,int h,bool flipX,bool flipY,bool button){
    for(int j=0;j<h;++j)for(int i=0;i<w;++i){
        const int a=t.at((flipX?w-1-i:i)*t.width/w,(flipY?h-1-j:j)*t.height/h);
        const u16 tint=button?pack(66+175*a/255,50+154*a/255,30+105*a/255):
                                pack(48+165*a/255,42+147*a/255,32+108*a/255);
        u16& p=at(fb,x+i,y+j);p=mix(p,tint,a);
    }
}
// The Beta 02 trim, placed exactly as it was.
void trim(u16* fb){
    if(!tileStore)return;
    for(bool flip:{false,true}){
        for(bool other:{false,true})stamp(fb,tiles[corner],flip?W-19:0,other?H-19:0,19,19,flip,other,false);
        for(int x=19;x<W-19;x+=24)stamp(fb,tiles[top],x,flip?H-10:0,std::min(24,W-19-x),10,false,flip,false);
        for(int y=19;y<H-19;y+=12)stamp(fb,tiles[side],flip?W-19:0,y,19,std::min(12,H-19-y),flip,false,false);
        stamp(fb,tiles[cap],flip?bx+bw-17:bx,by,17,bh,flip,false,true);
    }
    for(int x=bx+17;x<bx+bw-17;x+=17)stamp(fb,tiles[center],x,by,std::min(17,bx+bw-17-x),bh,false,false,true);
    const Tile& orn=tiles[ornament];
    if(orn.width>=92&&orn.height>=18)
        for(int left:{61,228})for(int y=0;y<8;++y)for(int x=0;x<31;++x){
            u16& p=at(fb,left+x,14+y);
            p=mix(p,pack(196,174,132),std::clamp((221-orn.at(36+x*56/31,5+y*13/8))*3,0,255));
        }
}
void line(u16* fb,Line n,int y,u16 color,const char* number=""){
    const int shift=*number?(7+int(std::strlen(number))*11)/2:0;
    const int x0=(W-lineW)/2-shift;
    // The two fixed English masks have a baked-in B at x=147..153 or
    // 153..160. Open the gap equally on both sides for a 13 px button.
    const int button=n==pressB?150:n==pressBSkip?156:0;
    int end=0;
    for(int j=0;j<lineH;++j)for(int i=0;i<lineW;++i)
        if(const int a=text->lines[n][j][i]){
            int x=x0+i;
            if(button){
                if(x>=button-3 && x<=button+4)continue;
                x+=x<button?-3:3;
            }
            if(x>=0 && x<W){u16& p=at(fb,x,y+j);p=mix(p,color,a);}
            end=std::max(end,i);
        }
    if(button)control::drawLcd(fb,control::Key::B,button-6,y+4,13,13);
    for(int k=0;number[k];++k){
        const auto& mask=text->digits[number[k]-'0'];
        for(int j=0;j<lineH;++j)for(int i=0;i<12;++i){
            const int x=x0+end+6+k*11+i;
            if(x>=0 && x<W && mask[j][i]){u16& p=at(fb,x,y+j);p=mix(p,color,mask[j][i]);}
        }
    }
}
// The small Beta 02 glyphs, centred on `center`.
void label(u16* fb,int center,int y,const char* s){
    int x=center-int(std::strlen(s))*9/2;
    for(;*s;++s,x+=9){
        const char* found=std::strchr(alphabet,*s);
        if(!found)continue;
        const auto& mask=text->glyphs[1][found-alphabet];
        for(int j=0;j<26;++j)for(int i=0;i<16;++i)if(mask[j][i]&&x+i>=0&&x+i<W){
            u16& p=at(fb,x+i,y+j);p=mix(p,0xffde,mask[j][i]);
        }
    }
}
// Builds the picture straight in the held framebuffer: background, trim, saved bar box.
bool open(){
    u16* fb=framebuffer();
    if(!fb)return false;
    const std::size_t first=ZSTD_findFrameCompressedSize(dump_screen,dump_screen_size);
    if(ZSTD_isError(first)||ZSTD_decompress(fb,W*H*2,dump_screen,first)!=W*H*2){
        std::memset(fb,0,W*H*2);
        return false;
    }
    trim(fb);
    text=static_cast<Text*>(std::malloc(sizeof(Text)));
    if(text&&ZSTD_decompress(text,sizeof(Text),dump_screen+first,dump_screen_size-first)!=sizeof(Text)){
        std::free(text);text=nullptr;
    }
    if((barSaved=static_cast<u16*>(std::malloc(bw*bh*2))))
        for(int x=0;x<bw;++x)std::memcpy(barSaved+x*bh,&at(fb,bx+x,by+bh-1),bh*2);
    OSReport("Dump screen: trim %s, text %s\n",tileStore?"ready":"unavailable",text?"ready":"unavailable");
    return true;
}
void close(){
    std::free(text);text=nullptr;
    std::free(barSaved);barSaved=nullptr;
}
void clearTexts(u16* fb){
    for(int x=bx;x<bx+bw;++x)for(int y=areaTop;y<areaBottom;++y)at(fb,x,y)=background565;
    if(barSaved)for(int x=0;x<bw;++x)std::memcpy(&at(fb,bx+x,by+bh-1),barSaved+x*bh,bh*2);
}
void fillBar(u16* fb,int percent){
    for(int x=bx+4;x<bx+4+(bw-8)*percent/100;++x)for(int y=by+4;y<by+bh-4;++y)at(fb,x,y)=pack(39,105,66);
}
// outcome: -1 running, 0 saved, 1 cancelled, 2 failed.
void paint(int percent,int outcome){
    u16* fb=framebuffer();
    if(!fb)return;
    clearTexts(fb);
    const int filled=outcome==0?100:outcome>0?0:std::clamp(percent,0,100);
    fillBar(fb,filled);
    if(text){
        const Line title=outcome<0?saving:outcome==0?saved:outcome==1?cancelled:failed;
        char number[12]{};
        if(sequence&&outcome<=0)std::snprintf(number,sizeof number,"%03u",sequence);
        line(fb,title,118,pack(240,236,224),number);
        line(fb,outcome<0?keepOn:outcome==0?savedIn:gameGoesOn,140,pack(200,196,184));
        if(outcome<0)line(fb,pressB,155,pack(150,146,134));
        char s[12];
        if(outcome<0)std::snprintf(s,sizeof(s),"%d%%",filled);
        else std::strcpy(s,outcome==0?"DONE":outcome==1?"CANCELLED":"FAILED");
        label(fb,160,200,s);
    }
    GSPGPU_FlushDataCache(fb,W*H*2);
}
void paintPreparing(int percent){
    u16* fb=framebuffer();
    if(!fb)return;
    clearTexts(fb);
    fillBar(fb,percent);
    if(text){
        line(fb,preparing,118,pack(240,236,224));
        line(fb,onlyOnce,140,pack(200,196,184));
        line(fb,pressBSkip,155,pack(150,146,134));
        char s[12];
        std::snprintf(s,sizeof s,"%d%%",percent);
        label(fb,160,200,s);
    }
    GSPGPU_FlushDataCache(fb,W*H*2);
}
void paintOlderSave(){
    u16* fb=framebuffer();
    if(!fb)return;
    clearTexts(fb);
    if(text){
        line(fb,olderSave,118,pack(240,236,224));
        line(fb,lastUnread,140,pack(200,196,184));
        line(fb,oneBefore,155,pack(200,196,184));
        line(fb,touchToClose,196,pack(240,236,224));
    }
    GSPGPU_FlushDataCache(fb,W*H*2);
}
void paintDiscError(){
    u16* fb=framebuffer();
    if(!fb)return;
    clearTexts(fb);
    if(text&&damage!=data::none){
        char number[12];
        std::snprintf(number,sizeof number,"%lu",static_cast<unsigned long>(damage));
        line(fb,dataDamaged,114,pack(240,236,224));
        line(fb,copyData,136,pack(200,196,184));
        line(fb,damagedBlock,153,pack(150,146,134),number);
    }else if(text){
        line(fb,cardUnreadable,118,pack(240,236,224));
        line(fb,goesOnAlone,140,pack(200,196,184));
        line(fb,copyAgain,155,pack(150,146,134));
    }
    if(text)line(fb,pressHome,196,pack(240,236,224));
    GSPGPU_FlushDataCache(fb,W*H*2);
}
}
int levelFor(Mode mode){
    if(mode==Mode::black)return 0;
    const int base=mode==Mode::title?titleBrightness:playBrightness;
    return base*(255-lowerScreenFade())/255;
}
void paint(Mode mode,int level){
    u16* fb=framebuffer();
    if(!fb)return;
    if(!background||level==0)std::memset(fb,0,W*H*2);
    else paintRows(fb,0,H,level,mode==Mode::title?promptOpacity()*level/titleBrightness:0);
    GSPGPU_FlushDataCache(fb,W*H*2);
}
}

bool betaScreenEnabled(){return enabled;}
void startBetaScreen([[maybe_unused]] bool titleTrial){
#if defined(DUSK_GAME_DIAGNOSTICS)
    if(!titleTrial)return;
    enabled=true;
#endif
    if(auto* flag=std::fopen("sdmc:/3ds/zeldatp/dev-console.txt","rb")){std::fclose(flag);enabled=false;return;}
    paint(Mode::black,0);
    const bool trim=dump::loadTrim();
    OSReport("Dump screen: menu trim %s\n",trim?"ready":"unavailable");
    auto* unpacked=static_cast<u16*>(std::malloc(W*H*2));
    if(!unpacked||ZSTD_decompress(unpacked,W*H*2,lower_screen,lower_screen_size)!=W*H*2){
        std::free(unpacked);
        OSReport("Lower screen: art unavailable, screen stays black\n");
        return;
    }
    background=unpacked;
    titleTone.measure(background);
    OSReport("Lower screen: crest ready (title %d%%, play %d%%)\n",titleBrightness*100/255,playBrightness*100/255);
}
static void showPage();
static void dropPage();
void updateBetaScreen(float,int){
    if(dump::noticeEnd&&svcGetSystemTick()>=dump::noticeEnd)dropPage();
    if(!background||dump::held)return;
    // The save is read at the start: the notice waits for the title, and stays 15 seconds or until a touch.
    if(shown!=Mode::black&&takeOlderSaveLoaded()){
        showPage();
        dump::noticeEnd=svcGetSystemTick()+15ull*SYSCLOCK_ARM11;
        dump::paintOlderSave();
        return;
    }
    // While the companion owns the lower screen it paints it; the crest comes
    // back (repainted in full) as soon as it lets go.
    if(dusk::companion::companionOwnsLowerScreen()){shownLevel=-1;return;}
    takePrompt();
    // Black until the title starts; afterwards the crest stays, darker after the title.
    const Mode wanted=titleScreenActive()?Mode::title:shown==Mode::black?Mode::black:Mode::play;
    const int level=levelFor(wanted);
    const u64 now=svcGetSystemTick();
    if(wanted!=Mode::title)titleStart=0;
    else if(!titleStart&&level>0)titleStart=now;
    if(wanted!=shown||level!=shownLevel){
        shown=wanted;shownLevel=level;paint(shown,level);lastPrompt=now;
        return;
    }
    // On a steady title only the prompt band changes.
    if(shown==Mode::title&&level>0&&promptText&&now-lastPrompt>=SYSCLOCK_ARM11/20){
        const int opacity=promptOpacity();
        if(!opacity)return;
        if(u16* fb=framebuffer()){
            paintRows(fb,promptY,promptY+promptH,level,opacity*level/titleBrightness);
            GSPGPU_FlushDataCache(fb,W*H*2);
        }
        lastPrompt=now;
    }
}
void touchBetaScreen(unsigned,unsigned,bool){
    if(dump::noticeEnd){dropPage();return;}
    if(shown==Mode::title)titleScreenTapped();
}
// The page takes the lower screen, and gives it back to whoever had it.
static void showPage(){
    if(!dump::held){dusk::companion::holdLowerScreen();dump::held=true;dump::open();}
}
static void dropPage(){
    dump::close();
    dump::held=dump::discError=false;
    dump::damage=data::none;
    dump::noticeEnd=0;
    dusk::companion::releaseLowerScreen();
    if(!enabled)devConsoleRedraw();
    else if(!dusk::companion::companionOwnsLowerScreen())paint(shown,std::max(shownLevel,0));
}
void betaDumpNumber(unsigned n){dump::sequence=n;dump::lastPercent=-1;}
void betaDumpProgress(std::uint64_t done,std::uint64_t total){
    showPage();
    dump::noticeEnd=0;
    const int percent=total?int(std::min<std::uint64_t>(99,done*100/total)):0;
    if(percent>dump::lastPercent){dump::lastPercent=percent;dump::paint(percent,-1);}
}
void betaDumpFinished(int outcome){
    showPage();
    dump::paint(0,std::clamp(outcome,0,2));
    svcSleepThread(outcome==0?550000000LL:1500000000LL);
    dropPage(); // a disc error under the dump asks for its page again
    dump::sequence=0;dump::lastPercent=-1;
}
void showPreparing(unsigned percent){
    showPage();
    if(int(percent)>dump::lastPercent){dump::lastPercent=int(percent);dump::paintPreparing(dump::lastPercent);}
}
void endPreparing(){dropPage();dump::lastPercent=-1;}
bool discErrorShown(){return dump::discError;}
void showDiscError(bool on){
    const auto damage=on?discDamage():data::none;
    if(on==dump::discError&&damage==dump::damage)return;
    if(!on){dropPage();return;}
    showPage();
    dump::noticeEnd=0; // the notice has been seen, or gives way
    dump::discError=true;
    dump::damage=damage;
    dump::paintDiscError();
}
}
