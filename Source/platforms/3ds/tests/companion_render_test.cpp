// Host regression for the software lower-screen painter. Link lower_canvas,
// companion_view, companion_collect and companion_map. With an argument it runs
// only the map's hand-over between two threads (for a -fsanitize=thread build).
#include "../runtime/companion_map_list.hpp"
#include "../runtime/companion_pages.hpp"
#include "../runtime/companion_view.hpp"
#include "../runtime/companion_tiles.hpp"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>
#include <vector>

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
// On a Mac the sanitizer passes over all that memcpy and memset touch unless told
// otherwise: a copied struct and a filled span, which is most of a picture here.
extern "C" const char* __tsan_default_options();
extern "C" const char* __tsan_default_options(){return "ignore_interceptors_accesses=0";}
#endif
#endif

using namespace dusk::companion;
using namespace dusk::companion::layout;
static std::vector<std::uint32_t> screen() {
    return {lower::pixels(), lower::pixels() + 320*240};
}
#if defined(DUSK_TEST_MAP_TILES)
// The game thread's part: the paths of a map, and the view to draw them in.
template<class Write>
static std::uint32_t giveMap(const MapView& view,int ground,Write&& write){
    MapList* list=mapListTake();
    assert(list);
    list->clear(std::uint8_t(ground));
    write(*list);
    assert(!list->missed);
    return mapListGive(view);
}
static void addPath(MapList& list,MapPathKind kind,const float* xz,int points,int index,float width=0,bool outlined=false){
    std::memcpy(list.add(kind,points,std::uint8_t(index),width,outlined),xz,sizeof(float)*2*points);
}
static MapView viewAt(float cx,float cz,bool dungeon=false,int floor=0){return {cx,cz,1,1,mapRasterTag(dungeon,floor)};}
static void mapListCells(){
    static MapList list;
    list.clear(4);
    const float xz[2*255]{};
    for(int i=0;i<MapList::CELLS/256;++i)addPath(list,MapPathKind::strip,xz,255,8);
    assert(list.paths==32&&list.points==32*255&&!list.missed&&!list.decorated);
    // Full to the last cell: what does not fit is counted, not written.
    assert(!list.add(MapPathKind::decoration,1,8)&&!list.add(MapPathKind::door,2,8));
    assert(list.missed==2&&list.paths==32&&!list.decorated);
    int paths=0;
    for(const MapPath* p=list.begin();p!=list.end();p=p->next(),++paths)assert(p->points==255&&p->index==8);
    assert(paths==32);
    list.clear(12);
    for(int i=0;i<31;++i)addPath(list,MapPathKind::strip,xz,255,8);
    addPath(list,MapPathKind::strip,xz,253,8);  // two cells left
    assert(!list.add(MapPathKind::line,2,8)&&list.missed==1);
    addPath(list,MapPathKind::line,xz,1,8);
    assert(!list.add(MapPathKind::line,1,8)&&list.missed==2&&list.paths==33);
    list.clear(12);
    assert(list.begin()==list.end()&&list.back==12&&!list.missed&&!list.paths&&!list.points);
    assert(!list.add(MapPathKind::line,256,8)&&!list.add(MapPathKind::line,0,8));
    addPath(list,MapPathKind::line,xz,7,20,1.5f,true);
    assert(list.add(MapPathKind::strip,9,24));
    list.undo();
    addPath(list,MapPathKind::decoration,xz,2,28);
    const MapPath* line=list.begin();
    const MapPath* last=line->next();
    assert(line->points==7&&line->index==20&&line->width==1.5f&&line->outlined&&line->kind==MapPathKind::line);
    assert(last->points==2&&last->index==28&&!last->outlined&&last->next()==list.end());
    assert(list.paths==2&&list.points==9&&list.decorated);
    list.bands=2;list.decoration[0]=list.decoration[1]=3;
    list.clear(16);
    assert(!list.decorated&&!list.bands&&!list.decoration[0]&&!list.decoration[1]);
    std::puts("PASS list of paths: its cells, what does not fit, a path taken back");
}
static void mapPaths(){
    // Every kind of path by its definition, two cm a pixel and three a unit of width.
    constexpr int side=MAP_STORAGE;
    static std::uint8_t patternData[16*16*4];
    const auto level=[](int u,int v){return (u+2*v)%4;};
    for(int i=0;i<16*16;++i)patternData[4*i]=std::uint8_t(17*level(i%16,i/16));
    MapView view=viewAt(100,-50);
    view.cmPerPx=2;view.unitCm=3;
    const auto x=[](float px){return 100+(px-side/2)*2;};
    const auto z=[](float py){return -50+(py-side/2)*2;};
    std::vector<int> want(side*side,4);
    const auto box=[&](int x0,int y0,int x1,int y1,int color){
        for(int j=y0;j<y1;++j)for(int i=x0;i<x1;++i)want[j*side+i]=color;
    };
    const float strip[]{x(10),z(20),x(50),z(20),x(10),z(60),x(50),z(60)};
    const float line[]{x(100),z(40),x(200),z(40)};      // 4 units: 6 pixels
    const float thin[]{x(100),z(80),x(200),z(80)};      // never under 1.42 pixels: two rows
    const float corner[]{x(300),z(300),x(340),z(300),x(340),z(340)};
    const float decoration[]{x(100),z(120),x(200),z(120)};
    const float outline[]{x(10),z(200),x(90),z(200)};   // nothing by itself
    const float doors[2][4]{{x(50),z(400),32,0},{x(120),z(400),32,1.57079633f}};
    box(10,20,50,60,8);box(100,37,200,43,12);box(100,79,200,81,16);
    // A line of 4 pixels with a corner: a disc closes it.
    const auto disc=[&](float cx,float cy,float r,int color){
        for(int j=0;j<side;++j)for(int i=0;i<side;++i){
            const float dx=float(i)+.5f-cx,dy=float(j)+.5f-cy;
            if(dx*dx+dy*dy<r*r)want[j*side+i]=color;
        }
    };
    box(300,298,340,302,20);disc(340,300,2,20);box(338,300,342,340,20);
    for(int pass=0;pass<2;++pass){  // 12 pixels and 6 pixels, with round ends
        const int r=pass?3:6,color=MAP_DECORATION_COLOR+4*pass;
        disc(100,120,float(r),color);box(100,120-r,200,120+r,color);disc(200,120,float(r),color);
    }
    // Two pixels a texel, turned with the door, level 0 clear.
    for(int j=0;j<16;++j)for(int i=0;i<16;++i){
        if(const int l=level(i,j))box(34+2*i,384+2*j,36+2*i,386+2*j,100+4*l);
        if(const int l=level(j,15-i))box(104+2*i,384+2*j,106+2*i,386+2*j,100+4*l);
    }
    const auto write=[&](MapList& list){
        list.decoration[0]=8;list.decoration[1]=4;
        addPath(list,MapPathKind::strip,strip,4,8);
        addPath(list,MapPathKind::line,line,2,12,4);
        addPath(list,MapPathKind::line,thin,2,16,.1f);
        addPath(list,MapPathKind::line,corner,3,20,8/3.f);
        addPath(list,MapPathKind::decoration,decoration,2,MAP_DECORATION_COLOR);
        addPath(list,MapPathKind::outline,outline,2,24,0,true);
        for(const auto& door:doors)addPath(list,MapPathKind::door,door,2,100);
    };
    MapSnapshot m;
    m.raster=giveMap(view,4,write);
    mapRasterUpdate(m);
    assert(mapRasterPixels()[400*side+50]==4);  // no door before its pattern is there
    mapSetPattern(MAP_DOOR_PATTERN,{16,16,patternData});
    m.raster=giveMap(view,4,write);
    mapRasterUpdate(m);
    const std::uint8_t* pixels=mapRasterPixels();
    for(int i=0;i<side*side;++i)if(pixels[i]!=want[i]){
        std::printf("pixel %d,%d is %d, not %d\n",i%side,i/side,pixels[i],want[i]);
        assert(false);
    }
    mapListDrop();
    std::puts("PASS strips, lines, decorations and doors by their definition, every pixel");
}
static void fixedFieldCursors(){
    Snapshot s{};
    s.ui.page=Page::map;s.ui.prevPage=Page::items;s.ui.pageT=1;
    auto& m=s.map;m.mode=MapMode::field;m.link=m.restart=true;
    m.palette[0x78/4]=0xffff00ff;m.palette[0x7c/4]=0x00ffffff;
    m.raster=giveMap(viewAt(0,0),0,[](MapList&){});
    for(int angle:{0,8192,16384,-16384}){
        m.linkAngle=m.restartAngle=std::int16_t(angle);
        std::vector<std::uint32_t> reference;
        for(float zoom:{1.f,0.2f,2.853164f,5.f}){
            m.zoom=zoom;m.cmPerUnit=10.f/zoom;m.texelUnits=zoom*3;
            m.linkX=50*m.cmPerUnit;m.restartX=-m.linkX;
            lower::invalidateTiles();drawDashboard(s);
            auto frame=screen();
            if(reference.empty())reference=frame;
            // Only compare the map interior, excluding the controls.
            for(int y=70;y<158;++y)for(int x=88;x<232;++x)
                assert(frame[y*320+x]==reference[y*320+x]);
            if(!angle){
                for(unsigned color:{0xffff00u,0x00ffffu}){
                    int count=0;
                    for(int y=70;y<158;++y)for(int x=88;x<232;++x)
                        if(frame[y*320+x]==color)++count;
                    assert(count==21); // fully covered pixels of the R0 triangle, excluding its rim
                }
            }
        }
    }
    mapListDrop();
    std::puts("PASS fixed Ordon field cursors at four zooms and headings");
}
static void mapPanBorder(){
    // Bring offscreen landmarks into view without drawing another map.
    Snapshot s{};s.ui.page=Page::map;s.ui.prevPage=Page::items;s.ui.pageT=1;
    auto& m=s.map;m.mode=MapMode::field;m.cmPerUnit=386.f/360.f;
    m.palette[8/4]=0xe05030ff;
    assert(!mapNeedsRecentering(31,0,1)&&mapNeedsRecentering(32,0,1));
    assert(mapNeedsRecentering(0,-32,1)&&!mapNeedsRecentering(-62,0,2));
    for(int axis:{0,1})for(int sign:{-1,1}){
        const float dx=axis?0:sign*30,dz=axis?sign*30:0;
        const float x=axis?0:sign*207,z=axis?sign*207:0;
        const float strip[]{x-8,z-8,x+8,z-8,x-8,z+8,x+8,z+8};
        auto draw=[&]{lower::invalidateTiles();drawDashboard(s);return screen();};
        m.viewX=dx;m.viewZ=dz;
        m.raster=giveMap(viewAt(0,0),4,[&](MapList& list){addPath(list,MapPathKind::strip,strip,4,8);});
        const auto buffered=draw();
        assert(std::count(buffered.begin(),buffered.end(),0xe05030u)>8);
        // The same list again, with this view in its middle.
        assert(mapListTake());
        m.raster=mapListGive(viewAt(dx,dz));
        assert(buffered==draw());
    }
    mapListDrop();
    std::puts("PASS panning into all four offscreen margins, exact visible pixels");
}
static void outlineBands(){
    // Every pixel of the bands by their definition: the 3-4 chamfer distance to the
    // nearest outline cell, against the passes that skip what the bands do not reach.
    constexpr int side=MAP_STORAGE,half=side/2;
    unsigned seed=1;
    auto below=[&](int n){return int((seed=seed*1103515245u+12345u)>>8)%n;};
    long banded=0;
    auto draw=[](auto&& write,float unitCm=1){
        MapSnapshot m;
        MapView view=viewAt(0,0);
        view.unitCm=unitCm;
        m.raster=giveMap(view,4,write);
        mapRasterUpdate(m);
        return mapRasterPixels();
    };
    // A path of the map stays on top of the bands, one of the ground's colour too.
    const float strip[]{-60,-60,60,-60,-60,60};
    const std::uint8_t* alone=draw([&](MapList& list){addPath(list,MapPathKind::strip,strip,3,8);});
    const std::vector<std::uint8_t> path(alone,alone+side*side);
    for(int round=0;round<72;++round){
        float width[MAP_BANDS];
        const int bands=1+round%4;
        // From one cell to past the longest distance a byte holds; round 0 has no band at all.
        for(int b=0;b<bands;++b)width[b]=round?float(1+below(round%3?40:190)):0;
        std::sort(width,width+bands,[](float a,float b){return a>b;});
        int x[24],y[24];
        const int seeds=1+below(24);
        const float unit=round%4==3?.5f:1;  // the list's widths count these
        const int over=round%6==5?4:8;
        const std::uint8_t* pixels=draw([&](MapList& list){
            list.bands=bands;
            for(int b=0;b<bands;++b)list.band[b]=width[b]/unit;
            if(round%2)addPath(list,MapPathKind::strip,strip,3,over);
            for(int k=0;k<seeds;++k){
                const int edge=below(6); // some on the borders and in the corners
                x[k]=edge==0?0:edge==1?half-1:below(half);
                y[k]=edge==2||edge==0?half-1:edge==3?0:below(half);
                const float at[2]{float(2*x[k]+1-half),float(2*y[k]+1-half)};
                const float point[4]{at[0],at[1],at[0],at[1]};
                addPath(list,MapPathKind::outline,point,2,0,0,true);
            }
        },unit);
        for(int j=0;j<side;++j)for(int i=0;i<side;++i){
            int nearest=255;
            for(int k=0;k<seeds;++k){
                const int dx=std::abs(i/2-x[k]),dy=std::abs(j/2-y[k]);
                nearest=std::min(nearest,3*std::max(dx,dy)+std::min(dx,dy));
            }
            int want=4;
            if(nearest<255)for(int b=0;b<bands;++b)
                if(width[b]>0&&float(nearest)<=width[b]/(2.0f/3.0f))want=MAP_BAND_COLOR+4*b;
            if(round%2&&path[j*side+i]==8)want=over;
            assert(pixels[j*side+i]==want);
            banded+=want>=MAP_BAND_COLOR;
        }
    }
    assert(banded>1000000);
    mapListDrop();
    std::printf("PASS outline bands by their definition, 72 outlines, %ld pixels in a band\n",banded);
}
static void mapHandOver(){
    std::uint32_t palette[MAP_PALETTE]{},mask[2]{};
    palette[0]=0x1f1f1fff;palette[5]=0x00200001;palette[6]=0x20ffffff;
    palette[31]=0x000020ff;palette[32]=0x20000001;palette[51]=0xfffffe00;
    mapVisibility(mask,palette);
    assert(mask[0]==((1u<<5)|(1u<<6)|(1u<<31))&&mask[1]==1);

    MapTurn turn;
    assert(turn.takeBack()&&!turn.take(7)&&!turn.take(0));
    turn.give(7);
    assert(!turn.take(6)&&turn.take(7)&&!turn.take(7));
    assert(!turn.takeBack()&&!turn.takeBack());  // the painter draws: refused, and still refused
    turn.done();
    assert(turn.takeBack()&&!turn.take(7));
    turn.give(8);
    assert(turn.takeBack()&&!turn.take(8));      // superseded before the painter came to it

    // One colour a map, so that its picture says which list it was drawn from.
    MapSnapshot m;
    auto give=[](int color,const MapView& view=viewAt(0,0)){return giveMap(view,color,[](MapList&){});};
    auto shown=[&]{mapRasterUpdate(m);return int(*mapRasterPixels());};
    m.raster=give(8);assert(shown()==8);
    const std::uint32_t second=give(12);
    assert(shown()==8);                          // the snapshot still names the first
    const std::uint32_t third=give(16);
    m.raster=second;assert(shown()==8);          // which nobody can draw any more
    m.raster=third;assert(shown()==16&&shown()==16);

    // Drawn again without a change (map-refresh.txt): compared with the one shown.
    const unsigned again=mapTrial.again,different=mapTrial.different;
    MapView view=viewAt(0,0);
    view.same=third;m.raster=give(16,view);assert(shown()==16);
    assert(mapTrial.again==again+1&&mapTrial.different==different);
    view.same=m.raster;m.raster=give(20,view);assert(shown()==20);
    assert(mapTrial.again==again+2&&mapTrial.different==different+1);
    view.same=third;m.raster=give(24,view);assert(shown()==24);
    assert(mapTrial.again==again+2);             // not the one shown: nothing to compare with

    // The other side of the A/B "mapjob": the same picture, drawn by the game thread.
    const unsigned byGame=mapTrial.byGame,byPainter=mapTrial.byPainter;
    mapTrial.onGameThread=true;
    m.raster=give(28);assert(shown()==28);
    assert(mapTrial.byGame==byGame+1&&mapTrial.byPainter==byPainter);
    mapTrial.onGameThread=false;
    m.raster=give(32);assert(shown()==32);
    assert(mapTrial.byGame==byGame+1&&mapTrial.byPainter==byPainter+1);

    // On the screen: neither a map of the stage before nor one of another floor.
    Snapshot s{};s.ui.page=Page::map;s.ui.prevPage=Page::items;s.ui.pageT=1;
    s.map.mode=MapMode::field;s.map.palette[36/4]=0xe05030ff;
    auto colored=[&]{
        lower::invalidateTiles();drawDashboard(s);
        const auto frame=screen();
        return std::count(frame.begin(),frame.end(),0xe05030u);
    };
    s.map.raster=give(36);
    const long whole=colored();
    assert(whole>10000);
    s.map.raster=give(40);assert(mapListTake()&&colored()==whole);  // the next is not there yet: this one stays
    s.map.mode=MapMode::dungeon;s.map.dungeon=true;s.map.floor=1;
    s.map.palette[0]=s.map.palette[1]=0;
    assert(colored()==0);
    s.map.mode=MapMode::field;s.map.dungeon=false;
    assert(colored()==whole);
    mapListDrop();
    s.map.raster=0;assert(colored()==0);
    s.map.raster=give(36);assert(mapListTake()&&colored()==0);
    s.map.raster=give(36);assert(colored()==whole);
    // Drawn while the page slides out too, but not under another page: when it comes back.
    s.ui.page=Page::items;s.ui.prevPage=Page::map;s.ui.pageT=.5f;
    s.map.raster=give(44);drawDashboard(s);assert(*mapRasterPixels()==44);
    s.ui.pageT=1;
    s.map.raster=give(48);drawDashboard(s);assert(*mapRasterPixels()==44);
    s.ui.page=Page::map;s.ui.prevPage=Page::items;
    drawDashboard(s);assert(*mapRasterPixels()==48);
    mapListDrop();
    std::puts("PASS map hand-over: named lists only, refusals, supersession, stages and floors");
}
// The word alone, both threads as fast as they go: a count it guards loses steps as
// soon as both hold it at once. Nothing else orders the two (no lock, as the
// snapshot's below), so the thread sanitizer sees what the word itself is worth.
static void mapTurns(){
    MapTurn turn;
    long guarded=0,written=0;
    std::atomic<long> painted{0};
    std::atomic<std::uint32_t> named{0};
    std::atomic<bool> over{false};
    std::thread painter([&]{
        while(!over.load(std::memory_order_relaxed))if(turn.take(named.load(std::memory_order_relaxed))){
            ++guarded;
            painted.fetch_add(1,std::memory_order_relaxed);
            turn.done();
        }
    });
    for(std::uint32_t serial=1;painted.load(std::memory_order_relaxed)<200000;++serial){
        for(volatile unsigned wait=serial%64;wait;wait=wait-1);  // to meet it before, in and after its turn
        if(!turn.takeBack())continue;
        ++guarded;++written;
        turn.give(serial);
        named.store(serial,std::memory_order_relaxed);
    }
    over=true;
    painter.join();
    assert(guarded==painted+written);
    std::printf("PASS turns of the map's word: %ld written, %ld painted, never both at once\n",written,painted.load());
}
// The two threads at once. The painter shows whole pictures of one list each, the
// newest its snapshot named, and the last one in the end; the game thread is refused
// while a picture is drawn and goes on without waiting.
static void mapThreads(){
    constexpr int side=MAP_STORAGE;
    // Four colours a list, by its serial: a whole picture has those of one list.
    const auto color=[](std::uint32_t serial,int part){return std::uint8_t(4*(((serial&0xffff)*5+part*17)%60));};
    // The count in a serial's low half goes round.
    const auto after=[](std::uint32_t serial){return (serial&0xffff0000u)|std::uint16_t(serial+1);};
    std::mutex lock;
    MapSnapshot named;
    bool over=false;
    // Relaxed, like all that is not the word or the snapshot's lock: a counter that
    // orders the two threads hides from the sanitizer what the word leaves open.
    constexpr auto relaxed=std::memory_order_relaxed;
    std::atomic<int> drawn{0},skipped{0};
    static std::uint8_t patternData[16*16*4];
    std::memset(patternData,17,sizeof patternData);
    std::thread painter([&]{
        std::uint32_t last=0;
        for(bool end=false;!end;){
            MapSnapshot m;
            {std::lock_guard hold(lock);m=named;end=over;}
            const std::uint8_t* before=mapRasterPixels();
            mapRasterUpdate(m);
            if(mapRasterPixels()!=before){  // the two pictures take turns
                skipped.fetch_add(last&&m.raster!=after(last),relaxed);
                last=m.raster;
                drawn.fetch_add(1,relaxed);
            }
            if(!last)continue;
            const std::uint8_t* pixels=mapRasterPixels();
            // The door in the corner shows once its pattern is there.
            for(int y=48;y<side;++y)for(int x=0;x<side;x+=7)
                assert(pixels[y*side+x]==color(last,(x>=side/2)+(y>=side/2?2:0)));
        }
        assert(last==named.raster);
    });
    int refused=0,lists=0;
    const float h=side/2;
    std::uint32_t next=after(giveMap(viewAt(0,0),0,[](MapList&){}));
    while(drawn.load(relaxed)<400||refused<50||skipped.load(relaxed)<50){
        // Now at once, now after the painter had time to begin or to end.
        const auto until=std::chrono::steady_clock::now()+std::chrono::microseconds((lists+refused)*37%200);
        while(std::chrono::steady_clock::now()<until);
        MapList* list=mapListTake();
        if(!list){++refused;continue;}
        const auto quad=[&](float x,float y,int part){
            const float strip[]{x,y,x+h,y,x,y+h,x+h,y+h};
            addPath(*list,MapPathKind::strip,strip,4,color(next,part));
        };
        list->clear(0);
        quad(-h,-h,0);quad(0,-h,1);quad(-h,0,2);quad(0,0,3);
        const float door[]{20-h,20-h,12,0};
        addPath(*list,MapPathKind::door,door,2,100);
        if(++lists==40)mapSetPattern(MAP_DOOR_PATTERN,{16,16,patternData});
        mapTrial.onGameThread=lists%3==0;  // the A/B "mapjob"
        const std::uint32_t serial=mapListGive(viewAt(0,0));
        assert(serial==next&&serial);
        next=after(serial);
        std::lock_guard hold(lock);
        named.raster=serial;
    }
    {std::lock_guard hold(lock);over=true;}
    painter.join();
    mapTrial.onGameThread=false;
    mapListDrop();
    std::printf("PASS map hand-over between two threads: %d lists, %d drawn, %d after others were skipped, refused %d times\n",
                lists,drawn.load(),skipped.load(),refused);
}
static void movingMap(bool dungeon){
    std::vector<std::vector<std::uint32_t>> expected;
    static std::uint8_t patternData[16*16*4];
    for(unsigned i=0;i<sizeof patternData;++i)patternData[i]=std::uint8_t((i/4*17)%256);
    mapSetPattern(0,{16,16,patternData});
    std::uint64_t area[3]{};
    tileTrial.requested=true;
    for(unsigned pass=0;pass<3;++pass){
        tileTrial.mode=pass==2?1:0;
        Snapshot s{};
        s.ui.page=Page::map;s.ui.prevPage=Page::items;s.ui.pageT=1;
        auto& m=s.map;
        m.dungeon=dungeon;m.link=true;m.linkHere=true;m.floor=0;
        m.mode=dungeon?MapMode::dungeon:MapMode::field;
        m.icons[0]={13,4,0,dungeon?std::uint8_t(MAP_CHEST):std::uint8_t(MAP_PATTERN),24,35,{}};
        m.icons[1]={-43,61,0,std::uint8_t(MAP_RESTART),8,21,{}};
        m.iconCount=2;m.iconsBeforeLink=1;
        for(unsigned i=0;i<MAP_PALETTE;++i)m.palette[i]=(0x9e3779b9u*i)|0x9fu;
        auto publish=[&](unsigned back,float z=120){
            m.raster=giveMap(viewAt(0,0,m.dungeon,m.floor),int(back),[z](MapList& list){
                const float path[]{-150,-70,12,z,140,-120},door[]{-60,90,40,.4f};
                list.decoration[0]=5;list.decoration[1]=2;
                list.bands=1;list.band[0]=24;
                addPath(list,MapPathKind::strip,path,3,8);
                addPath(list,MapPathKind::line,path,3,12,9,true);
                addPath(list,MapPathKind::decoration,path,3,MAP_DECORATION_COLOR);
                addPath(list,MapPathKind::door,door,2,52);
            });
        };
        publish(4);
        lower::invalidateTiles();
        for(unsigned f=0;f<160;++f){
            m.linkX=float(int(f*5%291)-145);m.linkZ=float(int(f*3%243)-122);
            m.linkAngle=std::int16_t(f*1887);
            m.icons[1].rot=std::int16_t(f*91);
            m.palette[40]^=0x00550000; // not in the raster
            // The strip, the ground, the line, the decoration's two, the band, the door, none.
            constexpr int colors[]{2,1,3,45,46,47,15,8};
            if(f>=23&&f<31)m.palette[colors[f-23]]^=0xdd442000;
            if(f==37)m.viewX=41;
            if(f==44)m.viewZ=71;
            if(f==53)m.cmPerUnit=1.4f;
            if(f==60){++m.floor;m.linkHere=false;}
            if(f==64)publish(24);
            if(f==68)publish(24,40);  // a room found: the same floor, view and colours
            if(f==72)m.iconCount=0;
            if(f==74)m.link=false;
            if(f==82){mapListDrop();m.raster=0;}
            if(f==86){m.link=true;publish(12);}
            if(f==95){m.iconCount=2;m.linkHere=true;}
            if(f>=105&&f<116)s.ui.pageT=float(f-105)/10;
            if(f>=119&&f<142)m.fade=float(142-f)/23;
            if(f==144)m.mode=MapMode::loading;
            if(f==149)m.mode=dungeon?MapMode::dungeon:MapMode::field;
            if(f==150)s.ui.page=Page::items;
            if(f==156)s.ui.page=Page::map;
            if(!pass)lower::invalidateTiles();
            drawDashboard(s);
            if(!pass)expected.push_back(screen());
            else assert(expected.at(f)==screen());
            if(pass&&f==46){
                const auto before=screen();
                assert(drawDashboard(s)==0&&screen()==before);
            }
        }
        area[pass]=tileTrial.pixels.exchange(0);
    }
    assert(area[2]<area[1]*3/4&&area[1]<=area[0]);
    tileTrial.mode=2;
    const unsigned checked=tileTrial.checked.load();
    Snapshot s;s.ui.page=Page::map;
    for(unsigned i=0;i<32;++i)drawDashboard(s);
    assert(tileTrial.checked==checked+2&&tileTrial.wrong==0&&tileTrial.noBuffer==0);
    tileTrial.pixels=0;
    std::printf("PASS %s map, 160 exact lower screens, %llu vs %llu pixels repainted (full %llu)\n",dungeon?"dungeon":"field",
                (unsigned long long)area[2],(unsigned long long)area[1],(unsigned long long)area[0]);
}
#endif
int main(int argc,char**) {
#if defined(DUSK_TEST_MAP_TILES)
    if(argc>1){mapTurns();mapThreads();return 0;}
#endif
    assert(lower::canvasReady());
    static std::uint8_t texture[48*48*4];
    for (unsigned i=0; i<sizeof texture; ++i) texture[i] = std::uint8_t(i*47 + i/113);
    static const lower::Image image{48,48,texture};
    auto& a=assets();
    a.cell=a.heartBase=image;
    a.icon=[](int) { return &image; };
    Snapshot s;
    s.ui.page=Page::items;
    s.clusterVisible=true;
    for (bool bound : {false,true}) {
        for (auto& b:s.button) b.bound=bound;
        drawDashboard(s);
        const auto frame=screen();
        // Compare the filled discs, including the rim. No glyphs in this fixture.
        for (int y=-20;y<=20;y++) for(int x=-20;x<=20;x++) {
            if (x*x+y*y>400) continue;
            const int at=(98+y)*320+294+x;
            assert(frame[at]==frame[at+58*320]);
        }
        const auto center=frame[98*320+294];
        assert((center>>16)<90 && (center&255)<80);
        assert((frame[98*320+274]>>16)>(bound?140u:75u));
    }
    const auto before=screen();
    int passes=0;
    bool more;
    do {
        lower::beginImageWarm();
        lower::setClip(WX0,WY0,WX1,WY1);
        drawCollectionPage(s);
        lower::clearClip();
        more=lower::endImageWarm();
        assert(screen()==before);
        assert(++passes<48);
    } while(more);
    assert(passes>1 && drawDashboard(s)==0);
    s.ui.page=Page::collection;
    drawDashboard(s);
    const auto warmed=screen();
    assert(warmed!=before);
    // Force a cold repaint after a published image is retired.
    lower::Image old{1,1,static_cast<std::uint8_t*>(std::malloc(4))};
    lower::freeImage(old);
    drawDashboard(s);
    assert(screen()==warmed);
    // Awards and the temporary banner must both restore the overview when
    // dismissed, including on a partial tile repaint.
    s.collect.awardPage=0;
    drawDashboard(s);
    assert(screen()!=warmed);
    s.collect.awardPage=-1;
    s.collect.awardToast=dusk::achievements::all_poes;
    drawDashboard(s);
    assert(screen()!=warmed);
    s.collect.awardToast=-1;
    drawDashboard(s);
    assert(screen()==warmed);
    // Both touch layouts: moving the C pad and latching L must repaint the
    // control on its actual hit target, not the old position or the other side.
    s.ui.page = Page::camera;
    for (unsigned side : {1u, 2u}) {
        s.ui.touchLayout = side;
        s.ui.targetHeld = false;
        s.ui.padX = 0;
        drawDashboard(s);
        const auto idle = screen();
        const int row = int(PAD_Y / PIXEL) * 320;
        const int l = row + int(targetCenter(s.ui) / PIXEL);
        const int c = row + int(padCenter(s.ui) / PIXEL);
        s.ui.targetHeld = true;
        drawDashboard(s);
        assert(lower::pixels()[l] != idle[l] && lower::pixels()[c] == idle[c]);
        s.ui.padX = 70;
        drawDashboard(s);
        const int moved = c + int(s.ui.padX / PIXEL);
        assert(lower::pixels()[c] != idle[c] && lower::pixels()[moved] == idle[c]);
    }
#if defined(DUSK_TEST_MAP_TILES)
    mapListCells();
    mapPaths();
    mapPanBorder();
    outlineBands();
    fixedFieldCursors();
    mapHandOver();
    mapTurns();
    mapThreads();
    movingMap(false);
    movingMap(true);
#endif
    // An image cached under a narrow logical clip must expand correctly.
    lower::setScale(1);
    lower::clearClip();
    lower::clear(lower::rgba(0,0,0));
    lower::setClip(60,30,70,70);
    lower::drawImage(image,30,30,100,70);
    const auto narrow=screen();
    lower::clearClip();
    lower::drawImage(image,30,30,100,70);
    const auto full=screen();
    assert(full[40*320+39]!=narrow[40*320+39]);
    std::printf("Panel: matching rims, %d warm passes, cold and warm pixels equal.\n",passes);
}
