// Exercise the actual native options page, including the five physical rows
// and the spare footer. HID and J2D are stand-ins in this host fixture.
#include "../runtime/player_options.hpp"
#include "../runtime/map_markers.hpp"
#include <cassert>
#include <filesystem>
#include <string>
using u32=unsigned;
unsigned lang;
unsigned dComIfGs_getPalLanguage(){return lang;}
int attention;
void dComIfGs_setOptAttentionType(int n){attention=n;}
namespace dusk::native_effects {unsigned shadows;}
enum {PAD_1, HBIND_CENTER, Z2SE_SY_CURSOR_CANCEL, Z2SE_SY_MENU_BACK,
      Z2SE_SY_MENU_CHANGE_WINDOW,Z2SE_SY_CURSOR_OPTION,Z2SE_SY_OPTION_SWITCH};
namespace JUtility {struct TColor { TColor(int,int,int,int) {} };}
struct Pane {
    char text[64]{};
    char* getStringPtr(){return text;}
    Pane* getPanePtr(){return this;}
    void show(){}
    void hide(){}
    void setCharSpace(int){}
    void setFontSize(int,int){}
    void setBlackWhite(JUtility::TColor,JUtility::TColor){}
    void setFontColor(JUtility::TColor,JUtility::TColor){}
    template<typename... T> void draw(T...){}
};
using J2DTextBox=Pane;
#define SAFE_STRCPY(dst,src) do {assert(std::strlen(src)<64);std::strcpy(dst,src);} while(false)
struct Mock {
    void checkTrigger(){}
    bool checkUpTrigger(){return false;}
    bool checkDownTrigger(){return false;}
    bool checkRightTrigger(){return false;}
    bool checkLeftTrigger(){return false;}
    void offPlayAnime(int){}
    int getStatus(){return 1;}
    void seStart(int,void*,int,int,float,float,float,int,int){}
} mock;
Mock* Z2GetAudioMgr(){return &mock;}
namespace mDoGph_gInf_c {Mock* getFader(){return &mock;}}
namespace mDoCPd_c {
char key;
#define KEY(name,k) bool get##name(int){return key==k;}
KEY(TrigLeft,'<') KEY(TrigRight,'>') KEY(TrigDown,'d') KEY(TrigUp,'u')
KEY(TrigB,'b') KEY(TrigL,'l') KEY(TrigR,'r') KEY(HoldLeft,'<') KEY(HoldRight,'>')
#undef KEY
}
struct dMenu_Option_c {
    unsigned char page=0;
    unsigned char field_0x3e4=0,selection=0,repeat=0,lastRow[32]{},mQuitStatus=2,cursor=0;
    bool writeError=false;
    Mock *mpStick=&mock,*mpDrawCursor=&mock;
    Pane names[6][2],values[5][2],frame;
    Pane *field_0x21c[6][2],*mpMenuText[5][2],*field_0x280[6]{};
    dMenu_Option_c(){
        for(int i=0;i<6;i++)for(int k=0;k<2;k++){
            field_0x21c[i][k]=&names[i][k];
            if(i<5)mpMenuText[i][k]=&values[i][k];
        }
        field_0x280[5]=&frame;
    }
    void menuHide(int){}
    void menuShow(int){}
    void setCursorPos(int i){assert(i>=0 && i<5);cursor=i;}
    void nativeRefresh();void nativeMove();void nativeAdjust(int);void drawTabs();
    void key(char k){mDoCPd_c::key=k;nativeMove();drawTabs();}
};
#include "../../../src/d/d_menu_option_3ds.inc"
int main(int argc,char** argv){
    assert(argc==2);
    std::filesystem::current_path(argv[1]);
    std::filesystem::create_directories(std::filesystem::path(prefs::path).parent_path());
    for(lang=0;lang<5;++lang){
        prefs::current=prefs::saved={};
        dMenu_Option_c menu;
        menu.nativeRefresh();
        for(int p=0;p<nativePages;++p){
            const int count=rowCount(p);
            assert(count>=1 && count<=5);
            for(int row=0;row<count;++row){
                assert(menu.cursor==row);
                const auto& item=pages[p].rows[row];
                const auto initial=prefs::current;
                const std::string before=menu.values[row][1].text;
                assert(menu.names[row][0].text[0] && !before.empty());
                menu.key('>');
                // A slider already at its upper stop can only move left.
                if(before==menu.values[row][1].text){
                    assert(!item.choices && initial.*item.member==item.range().max);
                    menu.key('<');
                    assert(before!=menu.values[row][1].text);
                    menu.key('>');
                }else menu.key('<');
                assert(initial==prefs::current && !menu.field_0x3e4);
                if(row+1<count)menu.key('d');
            }
            menu.key('r');menu.key('l');
            assert(menu.cursor==count-1 && menu.selection==count-1);
            menu.key('d');assert(menu.cursor==0);
            menu.key('r');
        }
        // Exercise every physical row on optional pages, including a short last one.
        for(int p=nativePages;p<pageCount;++p){
            const int count=rowCount(p);
            for(int row=0;row<count;++row){
                assert(menu.cursor==row && menu.names[row][1].text[0]);
                menu.key('>');
                menu.key('<');
                menu.key('d');
            }
            assert(menu.cursor==0);
            menu.key('r');
        }
        assert(menu.page==0 && !menu.selection);
        menu.key('u');menu.key('<');
        assert(prefs::current.fpsCorner==3);
        menu.key('b');
        assert(menu.mQuitStatus==3 && !menu.writeError);
        assert(!prefs::load(2,true,false) && prefs::current.fpsCorner==3);
        prefs::speedrunActive=true;
        for(int p=0;p<nativePages;++p){
            for(int i=0;i<rowCount(p);++i){
                const auto member=pages[p].rows[i].member;
                if(member!=&PlayerSettings::autoSave && member!=&PlayerSettings::noActorDistanceCull)continue;
                menu.page=p;
                menu.selection=i;
                menu.nativeAdjust(1);
                assert(!(prefs::current.*member));
            }
        }
        prefs::speedrunActive=false;
    }
    using dusk::native::mapMarkerLevel;
    // A minimap marker's transparent corners, outline and fill use different palette levels.
    static_assert(mapMarkerLevel(2,0,0)==0 && mapMarkerLevel(2,32,1)==2 && mapMarkerLevel(2,32,32)==3);
    static_assert(mapMarkerLevel(3,32,32)==1 && mapMarkerLevel(3,32,39)==2 && mapMarkerLevel(3,32,48)==1);
    static_assert(mapMarkerLevel(4,32,32)==2 && mapMarkerLevel(4,32,62)==1);
    static_assert(mapMarkerLevel(5,32,20)==2 && mapMarkerLevel(5,32,48)==3);
    static_assert(mapMarkerLevel(6,32,0)==1 && mapMarkerLevel(6,0,0)==0);
}
