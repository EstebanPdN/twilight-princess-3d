// Native options reuse optres.arc. The two text layers of each row are
// the shadow and the face; the remaining four panes belong to the old scroll.
#include "gameplay_menu.inc"
#if defined(DUSK_RANDO_INTEGRATED)
#include <3ds.h>
#include "helpers/rando_host.h"
#endif
namespace {
namespace prefs = dusk::native::prefs;
using PlayerSettings = prefs::Settings;
struct Caption {
    const char* text[5];
    const char* get() const {
        const unsigned lang = dComIfGs_getPalLanguage();
        return text[lang < 5 ? lang : 0];
    }
};
// Game font bytes, in the same order as the PAL disc.
constexpr Caption gameTitle = {"Game","Spiel","Jeu","Juego","Gioco"};
constexpr Caption cheatTitle = {"Cheats","Cheats","Triche","Trucos","Trucchi"};
constexpr Caption onOff[] = {{"Off","Aus","Non","No","No"},{"On","Ein","Oui","S\355","S\354"}};
constexpr Caption shade[] = {{"Off","Aus","Sans","Apagadas","Disattivate"},
                             {"Simple","Einfach","Simples","Simples","Semplici"},
                             {"Normal","Normal","Normales","Normales","Normali"}};
constexpr Caption outputs[] = {{"Stereo","Stereo","St\351r\351o","Est\351reo","Stereo"},
                               {"Mono","Mono","Mono","Mono","Mono"},
                               {"Headphones","Kopfh\366rer","Casque","Auriculares","Cuffie"}};
constexpr Caption target[] = {{"Hold","Halten","Maintenir","Mantener","Tieni"},
                              {"Switch","Umschalten","Appuyer","Alternar","Premi"}};
constexpr Caption back = {"Back","Zur\374ck","Retour","Volver","Indietro"};
constexpr Caption failed = {"SD write failed","SD-Fehler","Erreur SD","Error de SD","Errore SD"};
constexpr Caption axes[] = {onOff[0], {"X","X","X","X","X"}, {"Y","Y","Y","Y","Y"},
                            {"X + Y","X + Y","X + Y","X + Y","X + Y"}};
constexpr Caption ratios[] = {{"5:3","5:3","5:3","5:3","5:3"},{"4:3","4:3","4:3","4:3","4:3"}};
constexpr Caption rates[] = {{"30 FPS","30 FPS","30 FPS","30 FPS","30 FPS"},
                             {"60 FPS","60 FPS","60 FPS","60 FPS","60 FPS"}};
constexpr Caption corners[] = {
    {"Top left","Oben links","Haut gauche","Arriba izq.","Alto sx"},
    {"Top right","Oben rechts","Haut droite","Arriba der.","Alto dx"},
    {"Bottom left","Unten links","Bas gauche","Abajo izq.","Basso sx"},
    {"Bottom right","Unten rechts","Bas droite","Abajo der.","Basso dx"}
};
constexpr Caption bloomModes[] = {onOff[0], {"3DS","3DS","3DS","3DS","3DS"},
    {"Classic","Klassisch","Classique","Cl\341sico","Classico"}};
constexpr Caption bars[] = {onOff[0],onOff[1],gameTitle,
    {"Cutscenes","Filmszenen","Cin\351matiques","Escenas","Filmati"}};
constexpr Caption layouts[] = {{"Native","Standard","Natif","Original","Originale"},
    {"Pad right","Pad rechts","Pad droite","Pad der.","Pad dx"},
    {"Pad left","Pad links","Pad gauche","Pad izq.","Pad sx"}};
constexpr Caption targeting[] = {{"Hybrid","Hybrid","Hybride","H\355brido","Ibrido"},target[0],target[1]};
constexpr Caption keys[] = {
    {"Original","Standard","Origine","Original","Originale"},
    {"ZL","ZL","ZL","ZL","ZL"}, {"ZR","ZR","ZR","ZR","ZR"},
    {"D-left","Links","Gauche","Izquierda","Sinistra"},
    {"D-right","Rechts","Droite","Derecha","Destra"},
    {"D-up","Oben","Haut","Arriba","Su"}, {"D-down","Unten","Bas","Abajo","Gi\371"}
};

struct MenuRow {
    Caption label;
    unsigned PlayerSettings::*member;
    const Caption* choices = onOff; // null for a percentage
    bool locked() const {
        return prefs::speedrunActive &&
               (member == &PlayerSettings::autoSave || member == &PlayerSettings::noActorDistanceCull);
    }
    constexpr prefs::Field range() const {
        for (auto field : prefs::extra)
            if (field.member == member) return field;
        if (member == &PlayerSettings::volume) return {member,200,0,10};
        if (member == &PlayerSettings::gyro) return {member,400,10,5};
        if (member == &PlayerSettings::stick) return {member,200,30,5};
        if (member == &PlayerSettings::invert) return {member,3};
        if (member == &PlayerSettings::shadows || member == &PlayerSettings::mono) return {member,2};
        return {member};
    }
};
struct NativePage {
    Caption title;
    MenuRow rows[5];
    constexpr int count() const {
        int n = 0;
        while (n < 5 && rows[n].label.text[0]) ++n;
        return n;
    }
};
constexpr NativePage pages[] = {
    {{"Graphics","Grafik","Graphismes","Gr\341ficos","Grafica"}, {
        {{"Aspect Ratio","Bildformat","Format d'image","Formato","Formato"}, &PlayerSettings::classic, ratios},
        {{"Frame Rate","Bildrate","Fr\351quence","Fotogramas","Fotogrammi"}, &PlayerSettings::unlocked, rates},
        {{"Shadows","Schatten","Ombres","Sombras","Ombre"}, &PlayerSettings::shadows, shade},
        {{"Show FPS","FPS anzeigen","Afficher FPS","Mostrar FPS","Mostra FPS"}, &PlayerSettings::counter},
        {{"FPS position","FPS-Position","Position FPS","Posici\363n FPS","Posizione FPS"}, &PlayerSettings::fpsCorner,corners}
    }},
    {{"Effects","Effekte","Effets","Efectos","Effetti"}, {
        {{"Bloom","Leuchten","Halo lumineux","Resplandor","Bagliore"}, &PlayerSettings::bloom,bloomModes},
        {{"Bloom strength","Leuchtst\344rke","Intensit\351 du halo","Intensidad","Intensit\340 luce"}, &PlayerSettings::bloomStrength,nullptr},
        {{"Depth of field","Tiefensch\344rfe","Profondeur champ","Desenfoque","Profondit\340 campo"}, &PlayerSettings::depthOfField},
        {{"Water refraction","Lichtbrechung","R\351fraction eau","Refracci\363n agua","Rifrazione acqua"}, &PlayerSettings::waterRefraction},
        {{"Long draw range","Mehr Sichtweite","Vue lointaine","Vista lejana","Vista lontana"}, &PlayerSettings::noActorDistanceCull}
    }},
    {{"Display","Anzeige","Affichage","Pantalla","Schermo"}, {
        {{"HUD scale","HUD-Gr\366\337e","Taille HUD","Tama\361o HUD","Dimensione HUD"}, &PlayerSettings::hudScale,nullptr},
        {{"Map shadow","Kartenschatten","Ombre carte","Sombra mapa","Ombra mappa"}, &PlayerSettings::mapBackground},
        {{"Remove bars","Balken aus","Sans bandes","Quitar bandas","Togli bande"}, &PlayerSettings::removeBars,bars},
        {{"4:3 menus","4:3-Men\374s","Menus 4:3","Men\372s 4:3","Menu 4:3"}, &PlayerSettings::classicMenus},
        {{"TV check","TV-Test","Test TV","Prueba TV","Test TV"}, &PlayerSettings::tvCheck}
    }},
    {{"Sound","Ton","Son","Sonido","Audio"}, {
        {{"Volume","Lautst\344rke","Volume","Volumen","Volume"}, &PlayerSettings::volume,nullptr},
        {{"Output","Ausgabe","Sortie","Salida","Uscita"}, &PlayerSettings::mono,outputs},
        {{"Reverb","Hall","R\351verb\351ration","Reverberaci\363n","Riverbero"}, &PlayerSettings::reverb},
        {{"Menu sounds","Men\374t\366ne","Sons des menus","Sonidos men\372","Suoni menu"}, &PlayerSettings::menuSounds}
    }},
    {{"Mixer","Mixer","Mixage","Mezcla","Mixer"}, {
        {{"Main music","Hauptmusik","Musique princ.","M\372sica princ.","Musica princ."}, &PlayerSettings::mainMusic,nullptr},
        {{"Sub music","Nebenmusik","Musique sec.","M\372sica sec.","Musica sec."}, &PlayerSettings::subMusic,nullptr},
        {{"Fanfare","Fanfare","Fanfare","Fanfarria","Fanfara"}, &PlayerSettings::fanfare,nullptr},
        {{"Sound effects","Toneffekte","Effets sonores","Efectos sonido","Effetti sonori"}, &PlayerSettings::effects,nullptr}
    }},
    {{"Controls","Steuerung","Commandes","Controles","Comandi"}, {
        {{"C Stick X","C-Stick X","Stick C X","Stick C X","Stick C X"}, &PlayerSettings::stick,nullptr},
        {{"C Stick Y","C-Stick Y","Stick C Y","Stick C Y","Stick C Y"}, &PlayerSettings::stickY,nullptr},
        {{"Invert C Stick","C-Stick umkehren","Inverser stick C","Invertir C-Stick","Inverti stick C"}, &PlayerSettings::invert,axes},
        {{"Lock-on Type","Fokus","Vis\351e","Fijar blanco","Aggancio"}, nullptr,target},
        {{"Rotate Link","Link drehen","Tourner Link","Girar a Link","Ruota Link"}, &PlayerSettings::dollRotation}
    }},
    {{"Gyro","Gyro","Gyro","Giro","Giroscopio"}, {
        {{"Gyro Aim","Gyro-Zielen","Vis\351e gyro","Apuntar con giro","Mira giroscopio"}, &PlayerSettings::aim},
        {{"Gyro yaw","Gyro horizontal","Gyro horizontal","Giro horizontal","Giro orizz."}, &PlayerSettings::gyro,nullptr},
        {{"Gyro pitch","Gyro vertikal","Gyro vertical","Giro vertical","Giro verticale"}, &PlayerSettings::gyroY,nullptr},
        {{"Invert gyro","Gyro umkehren","Inverser gyro","Invertir giro","Inverti giro"}, &PlayerSettings::gyroInvert,axes},
        {{"Gyro viewer","Gyro-Anzeige","Afficher gyro","Mostrar giro","Mostra giro"}, &PlayerSettings::showInputViewerGyro}
    }},
    {{"Motion","Bewegung","Mouvement","Movimiento","Movimento"}, {
#if defined(DUSK_LOCK_GYRO)
        {{"Lock-on Gyro","Gyro bei Fokus","Gyro en ciblage","Giro al fijar","Giro aggancio"}, &PlayerSettings::lockGyro},
#endif
        {{"Gyro dead zone","Gyro-Totzone","Zone morte gyro","Zona muerta","Zona morta"}, &PlayerSettings::gyroDeadband,nullptr},
        {{"Gyro smoothing","Gyro-Gl\344ttung","Lissage gyro","Suavizar giro","Filtro giro"}, &PlayerSettings::gyroSmoothing,nullptr}
    }},
    {{"Touch","Touch","Tactile","T\341ctil","Touch"}, {
        {{"Touch controls","Touch-Eingabe","Tactile","Control t\341ctil","Comandi touch"}, &PlayerSettings::touchControls},
        {{"Touch layout","Touch-Layout","Disposition","Distribuci\363n","Schema touch"}, &PlayerSettings::touchLayout,layouts},
        {{"Touch L","Touch L","L tactile","L t\341ctil","L touch"}, &PlayerSettings::touchTargeting,targeting},
        {{"Touch camera X","Touch-Kamera X","Cam. tactile X","C\341mara t\341ctil X","Visuale touch X"}, &PlayerSettings::touchCameraX,nullptr},
        {{"Touch camera Y","Touch-Kamera Y","Cam. tactile Y","C\341mara t\341ctil Y","Visuale touch Y"}, &PlayerSettings::touchCameraY,nullptr}
    }},
    {{"Buttons","Tasten","Touches","Botones","Pulsanti"}, {
        {{"First person","Ego-Sicht","Vue subjective","Primera persona","Prima persona"}, &PlayerSettings::firstPersonButton,keys},
        {{"Call Midna","Midna rufen","Appeler Midona","Llamar a Midna","Chiama Midna"}, &PlayerSettings::midnaButton,keys},
        {{"Open map","Karte \366ffnen","Ouvrir la carte","Abrir mapa","Apri mappa"}, &PlayerSettings::mapButton,keys},
        {{"Mini-map","Minikarte","Mini-carte","Minimapa","Minimappa"}, &PlayerSettings::minimapButton,keys},
        {{"Extra pause","Extra-Pause","Pause en plus","Pausa extra","Pausa extra"}, &PlayerSettings::pauseButton,keys}
    }},
    {{"Extras","Extras","Options","Extras","Extra"}, {
        {{"Autosave","Autom. speichern","Sauvegarde auto","Autoguardado","Autosalvataggio"}, &PlayerSettings::autoSave},
        {{"Poes on map","Geister auf Karte","Spectres carte","Espectros mapa","Spettri mappa"}, &PlayerSettings::enhancedMapMenus},
        {{"HQ map icons","HQ-Kartensymbole","Ic\364nes carte HD","Iconos mapa HD","Icone mappa HD"}, &PlayerSettings::hqMarkers}
    }}
};
constexpr int nativePages = std::size(pages);
#if defined(DUSK_RANDO_INTEGRATED)
namespace host = dusk::rando::host;
constexpr Caption randomizerTabs[] = {
    {"Randomizer","Randomizer","Al\351atoire","Aleatorio","Random"},
    {"Race","Rennen","Course","Carrera","Gara"}
};
constexpr Caption randomizerLabels[] = {
    {"Seed Name","Seed-Name","Nom de graine","Nombre semilla","Nome seed"},
    {"Logic Rules","Logikregeln","R\350gles logiques","Reglas l\363gicas","Regole logica"},
    {"Shop Items","Shop-Waren","Objets de boutique","Objetos tienda","Oggetti negozio"},
    {"Dungeon Entrances","Dungeon-Eing\344nge","Entr\351es donjon","Entradas mazmorra","Ingressi dungeon"},
    {"Skip Prologue","Prolog auslassen","Passer prologue","Saltar pr\363logo","Salta prologo"},
    {"Spoiler Log","Spoiler-Log","Journal spoiler","Registro spoiler","Log spoiler"},
    {"Race Mode","Rennen-Modus","Mode course","Modo carrera","Modo gara"}
};
constexpr const char* rules[] = {"Logic Rules","Shop Items","Randomize Dungeon Entrances","Skip Prologue"};
constexpr Caption allRules = {"All","Alle","Toutes","Todas","Tutte"};
constexpr Caption beatable = {"Beatable","Schaffbar","Faisable","Posible","Fattibile"};
constexpr Caption noLogic = {"No logic","Ohne Logik","Sans logique","Sin l\363gica","Senza logica"};
const char* randomizerValue(int row) {
    static char buffer[32];
    if (!host::ready() || row == 0) {
        std::snprintf(buffer,sizeof(buffer),"%.14s",host::ready() ? host::seedName() : host::error());
        return buffer;
    }
    if (row == 5) return onOff[host::spoilerLog()].get();
    if (row == 6) return onOff[host::race()].get();
    const char* value = host::ruleValue(rules[row-1]);
    if (row == 1) {
        if (!std::strcmp(value,"Beatable Only")) return beatable.get();
        if (!std::strcmp(value,"No Logic")) return noLogic.get();
        return allRules.get();
    }
    return onOff[!std::strcmp(value,"On")].get();
}
constexpr int gameplay = nativePages + std::size(randomizerTabs);
#else
constexpr int gameplay = nativePages;
#endif
constexpr int pageCount = gameplay + gameplayMenu.count();
static_assert(pageCount <= sizeof(dMenu_Option_c::lastRow));
int rowCount(int page) {
    if (page < nativePages) return pages[page].count();
#if defined(DUSK_RANDO_INTEGRATED)
    if (page < gameplay) return page == nativePages ? 5 : 2;
#endif
    return int(gameplayMenu.size(page - gameplay));
}
void optionSound(u32 id) {
    if (prefs::current.menuSounds) Z2GetAudioMgr()->seStart(id,NULL,0,0,1.f,1.f,-1.f,-1.f,0);
}
}

void dMenu_Option_c::nativeRefresh() {
    const auto& s = prefs::current;
    for(int row=0;row<5;++row) {
        if(row>=rowCount(page)) { menuHide(row); continue; }
        menuShow(row);
        const char* name;
        const char* setting;
        char percent[12];
        if (page < nativePages) {
            const auto& item = pages[page].rows[row];
            name = item.label.get();
            const unsigned value = item.member ? s.*item.member : field_0x3e4 != 0;
            if (item.locked()) setting = "Speedrun";
            else if (item.choices) setting = item.choices[value].get();
            else {
                std::snprintf(percent,sizeof(percent),"%u%%",value);
                setting = percent;
            }
#if defined(DUSK_RANDO_INTEGRATED)
        } else if (page < gameplay) {
            const int index = (page - nativePages) * 5 + row;
            name = randomizerLabels[index].get();
            setting = randomizerValue(index);
#endif
        } else {
            const auto& option = gameplayMenu.rows[gameplayMenu.start(page - gameplay) + row];
            const unsigned lang = dComIfGs_getPalLanguage();
            name = option.label[lang < 5 ? lang : 0];
            setting = option.locked() ? "Speedrun" :
                      option.choices[0] ? option.choices[unsigned(option)] : onOff[unsigned(option)].get();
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
            if (i < nativePages) word = pages[i].title.get();
#if defined(DUSK_RANDO_INTEGRATED)
            else if (i < gameplay) word = randomizerTabs[i-nativePages].get();
#endif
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
    if (page >= gameplay) {
        gameplayMenu.rows[gameplayMenu.start(page-gameplay)+selection].adjust(direction);
        return;
    }
#if defined(DUSK_RANDO_INTEGRATED)
    if (page >= nativePages) {
        const int index = (page - nativePages) * 5 + selection;
        if (!host::ready()) return;
        if (index == 5) host::setSpoilerLog(!host::spoilerLog());
        else if (index == 6) host::setRace(!host::race());
        else if (index) host::cycleRule(rules[index-1],direction);
        return;
    }
#endif
    const auto& item = pages[page].rows[selection];
    if (item.locked()) return;
    if (!item.member) {
        field_0x3e4 ^= 1;
        return;
    }
    unsigned& value = s.*item.member;
    const auto range = item.range();
    if (item.choices == keys) s.cycleBinding(value,direction);
    else if (item.choices) {
        const int count = int(item.member == &PlayerSettings::shadows ? prefs::shadowLimit : range.max) + 1;
        value = (int(value) + direction + count) % count;
    } else {
        value = std::clamp(int(value) + direction * int(range.step),int(range.min),int(range.max));
    }
    if (item.member == &PlayerSettings::volume || item.member == &PlayerSettings::mono ||
        item.member == &PlayerSettings::reverb) prefs::publishAudio();
}

void dMenu_Option_c::nativeMove() {
    mpStick->checkTrigger();
    if(mDoGph_gInf_c::getFader()->getStatus()!=1 || mQuitStatus!=2) return;
#if defined(DUSK_RANDO_INTEGRATED)
    if (page == nativePages && selection == 0 && host::ready() &&
        (mDoCPd_c::getTrigA(PAD_1) || mDoCPd_c::getTrigX(PAD_1))) {
        if (mDoCPd_c::getTrigA(PAD_1)) {
            SwkbdState keyboard;
            swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, 40);
            swkbdSetValidation(&keyboard, SWKBD_NOTEMPTY_NOTBLANK, 0, 0);
            swkbdSetHintText(&keyboard, randomizerLabels[0].get());
            swkbdSetInitialText(&keyboard, host::seedName());
            char value[161]{};
            if (swkbdInputText(&keyboard, value, sizeof(value)) == SWKBD_BUTTON_CONFIRM)
                host::setSeed(value);
        } else host::randomSeed();
        writeError = false;
        optionSound(Z2SE_SY_OPTION_SWITCH);
        nativeRefresh();
        return;
    }
#endif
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
    const bool continuous = page < nativePages && !pages[page].rows[selection].choices;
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
