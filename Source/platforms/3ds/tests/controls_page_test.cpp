// Exercise the actual native options page, including the five physical rows
// and the spare footer. HID and J2D are stand-ins in this host fixture.
#include "../runtime/player_options.hpp"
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
    enum Page{graphics,sound,controls} page=graphics;
    int field_0x3e4=0,selection=0,repeat=0,lastRow[3]{},mQuitStatus=2,cursor=0;
    bool writeError=false;
    Mock *mpStick=&mock,*mpDrawCursor=&mock;
    Pane names[6][2],values[5][2],frame;
    Pane *mTabL=&frame,*mTabR=&frame,*mBackB=&frame;
    Pane *field_0x21c[6][2],*mpMenuText[5][2],*field_0x280[6]{};
    dMenu_Option_c(){
        for(int i=0;i<6;i++)for(int k=0;k<2;k++){
            field_0x21c[i][k]=&names[i][k];
            if(i<5)mpMenuText[i][k]=&values[i][k];
        }
        field_0x280[5]=&frame;
    }
    int getSelectType(){return std::min(selection,4);}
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
        menu.key('l');
        assert(menu.page==menu.controls);
        for(int i=0;i<6;++i){
            if(i)menu.key('d');
            assert(menu.selection==i && menu.cursor==std::min(i,4));
            for(int k=0;k<2;++k)
                assert(std::string(menu.names[menu.cursor][k].text)==labels[2][i].get());
            if(i==1){
                assert(std::string(menu.values[1][1].text)==yesNo[0].get());
                menu.key('>');
                assert(std::string(menu.values[1][1].text)==yesNo[1].get());
                assert(prefs::current.lockGyro && prefs::current.aim && !menu.field_0x3e4);
            }else if(i>1)menu.key('>');
        }
        assert(prefs::current.gyro==110 && prefs::current.stick==110 && prefs::current.invert==1);
        menu.key('r');menu.key('l');
        assert(menu.selection==5 && menu.cursor==4);
        menu.key('d');assert(menu.selection==0 && menu.cursor==0);
        menu.key('u');assert(menu.selection==5 && menu.cursor==4);
        menu.key('b');
        assert(menu.mQuitStatus==3 && attention && !menu.writeError);
        assert(!prefs::load(2,true,false) && prefs::current.lockGyro);
    }
}
