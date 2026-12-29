// Native options reuse optres.arc. The two text layers of each row are
// the shadow and the face; the remaining four panes belong to the old scroll.
#include "gameplay_menu.inc"
namespace {
namespace prefs = dusk::native::prefs;
constexpr int pageRows[] = {4,2,5};
constexpr int pageCount = 3 + gameplayMenu.count();
int rowCount(int page) {
    return page < 3 ? pageRows[page] : int(gameplayMenu.size(page - 3));
}
struct Caption {
    const char* text[5];
    const char* get() const {
        const unsigned lang = dComIfGs_getPalLanguage();
        return text[lang < 5 ? lang : 0];
    }
};
// Game font bytes, in the same order as the PAL disc.
constexpr Caption tabs[] = {
    {"Graphics","Grafik","Graphismes","Gr\341ficos","Grafica"},
    {"Sound","Ton","Son","Sonido","Audio"},
    {"Controls","Steuerung","Commandes","Controles","Comandi"}
};
constexpr Caption gameTitle = {"Game","Spiel","Jeu","Juego","Gioco"};
constexpr Caption cheatTitle = {"Cheats","Cheats","Triche","Trucos","Trucchi"};
constexpr Caption labels[][5] = {
    {{"Aspect Ratio","Bildformat","Format d'image","Formato","Formato"},
     {"Frame Rate","Bildrate","Fr\351quence","Fotogramas","Fotogrammi"},
     {"Shadows","Schatten","Ombres","Sombras","Ombre"},
     {"Show FPS","FPS anzeigen","Afficher FPS","Mostrar FPS","Mostra FPS"}},
    {{"Volume","Lautst\344rke","Volume","Volumen","Volume"},
     {"Output","Ausgabe","Sortie","Salida","Uscita"}},
    {{"Gyro Aim","Gyro-Zielen","Vis\351e gyro","Apuntar con giro","Mira giroscopio"},
     {"Gyro Sensitivity","Gyro-Empfindl.","Sensibilit\351 gyro","Sensib. giroscopio","Sensib. giroscopio"},
     {"C Stick Sensitivity","C-Stick-Tempo","Sensib. stick C","Sensib. C-Stick","Sensib. stick C"},
     {"Invert C Stick","C-Stick umkehren","Inverser stick C","Invertir C-Stick","Inverti stick C"},
     {"Lock-on Type","Fokus","Vis\351e","Fijar blanco","Aggancio"}}
};
constexpr Caption onOff[] = {{"Off","Aus","Non","No","No"},{"On","Ein","Oui","S\355","S\354"}};
constexpr Caption shade[] = {{"Off","Aus","Sans","Apagadas","Disattivate"},
                             {"Simple","Einfach","Simples","Simples","Semplici"},
                             {"Normal","Normal","Normales","Normales","Normali"}};
constexpr Caption stereoMix = {"Stereo","Stereo","St\351r\351o","Est\351reo","Stereo"};
constexpr Caption target[] = {{"Hold","Halten","Maintenir","Mantener","Tieni"},
                              {"Switch","Umschalten","Appuyer","Alternar","Premi"}};
constexpr Caption back = {"Back","Zur\374ck","Retour","Volver","Indietro"};
constexpr Caption failed = {"SD write failed","SD-Fehler","Erreur SD","Error de SD","Errore SD"};
constexpr const char* axes[] = {"","X","Y","X + Y"};
void optionSound(u32 id) {
    Z2GetAudioMgr()->seStart(id,NULL,0,0,1.f,1.f,-1.f,-1.f,0);
}
}

void dMenu_Option_c::nativeRefresh() {
    const auto& s = prefs::current;
    char percent[3][12];
    std::snprintf(percent[0],12,"%u%%",s.volume);
    std::snprintf(percent[1],12,"%u%%",s.gyro);
    std::snprintf(percent[2],12,"%u%%",s.stick);
    const char* values[][5] = {
        {s.classic ? "4:3" : "5:3", s.unlocked ? "60 FPS" : "30 FPS",
         shade[s.shadows].get(), onOff[s.counter].get()},
        {percent[0], s.mono ? "Mono" : stereoMix.get()},
        {onOff[s.aim].get(),percent[1],percent[2],s.invert ? axes[s.invert] : onOff[0].get(),
         target[field_0x3e4 != 0].get()}
    };
    for(int row=0;row<5;++row) {
        if(row>=rowCount(page)) { menuHide(row); continue; }
        menuShow(row);
        const char* name;
        const char* setting;
        if (page < gameplay) {
            name = labels[page][row].get();
            setting = values[page][row];
        } else {
            const auto& option = gameplayMenu.rows[gameplayMenu.start(page - gameplay) + row];
            const unsigned lang = dComIfGs_getPalLanguage();
            name = option.label[lang < 5 ? lang : 0];
            setting = option.choices[0] ? option.choices[unsigned(option)] : onOff[unsigned(option)].get();
        }
        for(int layer=0;layer<2;++layer) {
            auto* label=field_0x21c[row][layer];
            auto* value=static_cast<J2DTextBox*>(mpMenuText[row][layer]->getPanePtr());
            SAFE_STRCPY(label->getStringPtr(),name);
            SAFE_STRCPY(value->getStringPtr(),setting);
        }
    }
    setCursorPos(selection);
}

void dMenu_Option_c::drawTabs() {
    // Draw in the old TV-check footer with an unused label from the layout.
    auto* text=field_0x21c[5][1];
    text->show();
    // Highlight the active tab with the option frame from the unused sixth row.
    auto* frame=field_0x280[5];
    frame->setBlackWhite(JUtility::TColor(12,9,2,255),JUtility::TColor(119,96,42,255));
    const int first = std::clamp(int(page)-1, 0, pageCount-3);
    frame->draw(53.f+126.f*(page-first),396.f,126.f,31.f,false,false,false);
    text->setBlackWhite(JUtility::TColor(0,0,0,0),JUtility::TColor(255,255,255,255));
    text->setFontSize(17,19);
    text->setCharSpace(0);
    const JUtility::TColor gold(255,211,77,255), ivory(218,208,172,255);
    auto caption=[&](float x,float width,const char* word,bool lit) {
        const auto c=lit?gold:ivory;
        text->setFontColor(c,c);
        SAFE_STRCPY(text->getStringPtr(),word);
        text->draw(x,420.f,width,HBIND_CENTER);
    };
    if(writeError) caption(0,608,failed.get(),true);
    else {
        caption(17,36,"L",true);
        for(int i=first;i<first+3;++i) {
            char title[24];
            const char* word;
            if (i < gameplay) word = tabs[i].get();
            else {
                const unsigned p = i - gameplay;
                const bool cheat = gameplayMenu.cheat(p);
                std::snprintf(title,sizeof(title),"%s %u",cheat ? cheatTitle.get() : gameTitle.get(),
                              p + 1 - (cheat ? gameplayMenu.gamePages() : 0));
                word = title;
            }
            caption(53+(i-first)*126,126,word,page==i);
        }
        caption(431,36,"R",true);
        char exit[32];
        std::snprintf(exit,sizeof(exit),"B  %s",back.get());
        caption(472,124,exit,false);
    }
    text->hide();
}

void dMenu_Option_c::nativeAdjust(int direction) {
    auto& s=prefs::current;
    const auto step=[&](unsigned& n,int low) {
        n=unsigned(std::clamp(int(n)+direction*10,low,200));
    };
    switch(page) {
    case graphics:
        if(selection==0) s.classic^=1;
        if(selection==1) s.unlocked^=1;
        if(selection==2) {
            const int count=int(prefs::shadowLimit)+1;
            s.shadows=(int(s.shadows)+direction+count)%count;
        }
        if(selection==3) s.counter^=1;
        break;
    case sound:
        if(selection==0) step(s.volume,0);
        else s.mono^=1;
        prefs::publishAudio();
        break;
    case controls:
        if(selection==0) s.aim^=1;
        if(selection==1) step(s.gyro,10);
        if(selection==2) step(s.stick,30);
        if(selection==3) s.invert=(int(s.invert)+direction+4)%4;
        if(selection==4) field_0x3e4^=1;
        break;
    default:
        gameplayMenu.rows[gameplayMenu.start(page-gameplay)+selection].adjust(direction);
        prefs::publishAudio();
        break;
    }
}

void dMenu_Option_c::nativeMove() {
    mpStick->checkTrigger();
    if(mDoGph_gInf_c::getFader()->getStatus()!=1 || mQuitStatus!=2) return;
    if(mDoCPd_c::getTrigB(PAD_1)) {
        if(!prefs::save() && !writeError) {
            writeError=true;
            optionSound(Z2SE_SY_CURSOR_CANCEL);
            return;
        }
        dComIfGs_setOptAttentionType(field_0x3e4);
        dusk::native_effects::shadows=prefs::current.shadows;
        mpDrawCursor->offPlayAnime(0);
        optionSound(Z2SE_SY_MENU_BACK);
        mQuitStatus=3;
        return;
    }
    const int shoulder=!!mDoCPd_c::getTrigR(PAD_1)-!!mDoCPd_c::getTrigL(PAD_1);
    const int vertical=int(mpStick->checkDownTrigger() || mDoCPd_c::getTrigDown(PAD_1))-
                       int(mpStick->checkUpTrigger() || mDoCPd_c::getTrigUp(PAD_1));
    int horizontal=int(mpStick->checkRightTrigger() || mDoCPd_c::getTrigRight(PAD_1))-
                   int(mpStick->checkLeftTrigger() || mDoCPd_c::getTrigLeft(PAD_1));
    const int held=!!mDoCPd_c::getHoldRight(PAD_1)-!!mDoCPd_c::getHoldLeft(PAD_1);
    const bool continuous=(page==sound && selection==0) ||
                          (page==controls && (selection==1 || selection==2));
    if(!held || !continuous) repeat=0;
    else if(++repeat>=12) { repeat=10; horizontal=held; }
    if(shoulder) {
        lastRow[page]=selection;
        page=(int(page)+shoulder+pageCount)%pageCount;
        selection=lastRow[page];
        repeat=0;
        optionSound(Z2SE_SY_MENU_CHANGE_WINDOW);
    } else if(vertical) {
        repeat=0;
        const int rows=rowCount(page);
        selection=(selection+vertical+rows)%rows;
        optionSound(Z2SE_SY_CURSOR_OPTION);
    } else if(horizontal) {
        nativeAdjust(horizontal);
        optionSound(Z2SE_SY_OPTION_SWITCH);
    } else return;
    writeError=false;
    nativeRefresh();
}
