#pragma once
// The port's own words on the lower screen in the languages of the European
// disc. The game's texts come from the disc; these follow the same choice
// (dSv_player_config_c::getPalLanguage: the language of the console), so with
// the disc of the USA, which has only English texts, they stay English.
// Bytes are those of the game's message font (Windows-1252). Made for the width
// of the English word: see them with Tools/3ds/companion_preview.
#include <cstring>

namespace dusk::native::words {
enum Language : unsigned char { english, german, french, spanish, italian, languageCount };

struct Word {
    const char* in[languageCount];
};
inline constexpr Word table[] = {
    // COLLECTION | SAMMLUNG | COLLECTION | COLECCIÓN | COLLEZIONE
    {{"COLLECTION", "SAMMLUNG", "COLLECTION", "COLECCI\xd3N", "COLLEZIONE"}},
    // MAP | KARTE | CARTE | MAPA | MAPPA
    {{"MAP", "KARTE", "CARTE", "MAPA", "MAPPA"}},
    // ITEMS | ITEMS | OBJETS | OBJETOS | OGGETTI
    {{"ITEMS", "ITEMS", "OBJETS", "OBJETOS", "OGGETTI"}},
    // Info | Info | Infos | Info | Info
    {{"Info", "Info", "Infos", "Info", "Info"}},
    // Back | Zurück | Retour | Volver | Indietro
    {{"Back", "Zur\xfc" "ck", "Retour", "Volver", "Indietro"}},
    // < Overview | < Übersicht | < Retour | < Volver | < Indietro
    {{"< Overview", "< \xdc" "bersicht", "< Retour", "< Volver", "< Indietro"}},
    // < Back | < Zurück | < Retour | < Volver | < Indietro
    {{"< Back", "< Zur\xfc" "ck", "< Retour", "< Volver", "< Indietro"}},
    // Warp | Reisen | Voyage | Viajar | Viaggia
    {{"Warp", "Reisen", "Voyage", "Viajar", "Viaggia"}},
    // Floors | Etagen | Étages | Pisos | Piani
    {{"Floors", "Etagen", "\xc9tages", "Pisos", "Piani"}},
    // Reset | Mitte | Centrer | Centrar | Centra
    {{"Reset", "Mitte", "Centrer", "Centrar", "Centra"}},
    // Scent | Duft | Odeur | Olor | Odore
    {{"Scent", "Duft", "Odeur", "Olor", "Odore"}},
    // Poe | Poe | Spectre | Poe | Poe
    {{"Poe", "Poe", "Spectre", "Poe", "Poe"}},
    // Tears | Tränen | Larmes | Lágrimas | Lacrime
    {{"Tears", "Tr\xe4nen", "Larmes", "L\xe1grimas", "Lacrime"}},
    // Species | Art | Espèce | Especie | Specie
    {{"Species", "Art", "Esp\xe8" "ce", "Especie", "Specie"}},
    // Caught | Gefangen | Prises | Capturas | Catture
    {{"Caught", "Gefangen", "Prises", "Capturas", "Catture"}},
    // Record | Rekord | Record | Récord | Record
    {{"Record", "Rekord", "Record", "R\xe9" "cord", "Record"}},
    // No letters yet. | Noch keine Briefe. | Aucune lettre. | Aún no hay cartas. | Nessuna lettera.
    {{"No letters yet.", "Noch keine Briefe.", "Aucune lettre.", "A\xfan no hay cartas.", "Nessuna lettera."}},
    // Mirror Shards | Spiegelscherben | Miroir brisé | Espejo roto | Specchio rotto
    {{"Mirror Shards", "Spiegelscherben", "Miroir bris\xe9", "Espejo roto", "Specchio rotto"}},
    // Fused Shadows | Schattenkristalle | Cristaux | Sombras | Ombre fuse
    {{"Fused Shadows", "Schattenkristalle", "Cristaux", "Sombras", "Ombre fuse"}},
    // Loading map... | Karte wird geladen... | Chargement... | Cargando el mapa... | Caricamento...
    {{"Loading map...", "Karte wird geladen...", "Chargement...", "Cargando el mapa...", "Caricamento..."}},
    // Loading floor map... | Karte wird geladen... | Chargement... | Cargando el mapa... | Caricamento...
    {{"Loading floor map...", "Karte wird geladen...", "Chargement...", "Cargando el mapa...", "Caricamento..."}},
    // No map for this area | Keine Karte für dieses Gebiet | Pas de carte pour cette zone | No hay mapa de esta zona | Nessuna mappa di questa zona
    {{"No map for this area", "Keine Karte f\xfcr dieses Gebiet", "Pas de carte pour cette zone", "No hay mapa de esta zona", "Nessuna mappa di questa zona"}},
    // View Map on Main Screen | Karte auf dem oberen Schirm | Carte sur l'écran du haut | Mapa en la pantalla de arriba | Mappa sullo schermo superiore
    {{"View Map on Main Screen", "Karte auf dem oberen Schirm", "Carte sur l'\xe9" "cran du haut", "Mapa en la pantalla de arriba", "Mappa sullo schermo superiore"}},
    // Close the menu to equip | Erst das Menü schließen | Fermez d'abord le menu | Cierra el menú para equipar | Prima chiudi il menu
    {{"Close the menu to equip", "Erst das Men\xfc schlie\xdf" "en", "Fermez d'abord le menu", "Cierra el men\xfa para equipar", "Prima chiudi il menu"}},
    // Wolf Link can't use items | Als Wolf geht das nicht | Impossible en loup | El lobo no puede usar objetos | Il lupo non può usare oggetti
    {{"Wolf Link can't use items", "Als Wolf geht das nicht", "Impossible en loup", "El lobo no puede usar objetos", "Il lupo non pu\xf2 usare oggetti"}},
    // This item only goes on X or Y | Nur für X oder Y | Seulement sur X ou Y | Este objeto solo va en X o Y | Questo va solo su X o Y
    // Same picture pairs as getStringFull: X = 02 06, Y = 02 07.
    {{"This item only goes on \x02\x06 or \x02\x07", "Nur f\xfcr \x02\x06 oder \x02\x07", "Seulement sur \x02\x06 ou \x02\x07", "Este objeto solo va en \x02\x06 o \x02\x07", "Questo va solo su \x02\x06 o \x02\x07"}},
    // Slot I cleared | Feld I ist frei | Case I libérée | Hueco I libre | Casella I libera
    {{"Slot I cleared", "Feld I ist frei", "Case I lib\xe9r\xe9" "e", "Hueco I libre", "Casella I libera"}},
    // Slot II cleared | Feld II ist frei | Case II libérée | Hueco II libre | Casella II libera
    {{"Slot II cleared", "Feld II ist frei", "Case II lib\xe9r\xe9" "e", "Hueco II libre", "Casella II libera"}},
    // Bound to slot I | Auf Feld I gelegt | Placé sur la case I | Puesto en el hueco I | Messo nella casella I
    {{"Bound to slot I", "Auf Feld I gelegt", "Plac\xe9 sur la case I", "Puesto en el hueco I", "Messo nella casella I"}},
    // Bound to slot II | Auf Feld II gelegt | Placé sur la case II | Puesto en el hueco II | Messo nella casella II
    {{"Bound to slot II", "Auf Feld II gelegt", "Plac\xe9 sur la case II", "Puesto en el hueco II", "Messo nella casella II"}},
    // Equipped %s | Angelegt: %s | Équipé : %s | Equipado: %s | Equipaggiato: %s
    {{"Equipped %s", "Angelegt: %s", "\xc9quip\xe9 : %s", "Equipado: %s", "Equipaggiato: %s"}},
    // < COLLECTION | < SAMMLUNG | < COLLECTION | < COLECCIÓN | < COLLEZIONE
    {{"< COLLECTION", "< SAMMLUNG", "< COLLECTION", "< COLECCI\xd3N", "< COLLEZIONE"}},
    // Can't change gear as a wolf | Als Wolf geht das nicht | Impossible en loup | El lobo no puede cambiarse | Il lupo non può cambiarsi
    {{"Can't change gear as a wolf", "Als Wolf geht das nicht", "Impossible en loup", "El lobo no puede cambiarse", "Il lupo non pu\xf2 cambiarsi"}},
    // Can't change gear while a menu is open | Erst das Menü schließen | Fermez d'abord le menu | Cierra el menú para cambiarte | Prima chiudi il menu
    {{"Can't change gear while a menu is open", "Erst das Men\xfc schlie\xdf" "en", "Fermez d'abord le menu", "Cierra el men\xfa para cambiarte", "Prima chiudi il menu"}},
    // Can't warp from here | Von hier geht es nicht | Impossible depuis ici | Desde aquí no se puede | Da qui non si può
    {{"Can't warp from here", "Von hier geht es nicht", "Impossible depuis ici", "Desde aqu\xed no se puede", "Da qui non si pu\xf2"}},
    // gear | Ausrüstung | équipement | equipo | equipaggiamento
    {{"gear", "Ausr\xfcstung", "\xe9quipement", "equipo", "equipaggiamento"}},
    // Drag an item onto X, Y, I or II | Item auf X, Y, I oder II ziehen | Glissez un objet sur X, Y, I ou II | Arrastra un objeto a X, Y, I o II | Trascina un oggetto su X, Y, I o II
    {{"Drag an item onto \x02\x06, \x02\x07, I or II", "Item auf \x02\x06, \x02\x07, I oder II ziehen", "Glissez un objet sur \x02\x06, \x02\x07, I ou II", "Arrastra un objeto a \x02\x06, \x02\x07, I o II", "Trascina un oggetto su \x02\x06, \x02\x07, I o II"}},
    // Press any button | Taste drücken | Pressez un bouton | Pulsa un botón | Premi un pulsante
    {{"Press any button", "Taste dr\xfc" "cken", "Pressez un bouton", "Pulsa un bot\xf3n", "Premi un pulsante"}},
};

// Set once, before the first text is drawn; read by the painter.
inline Language language = english;

// The word in the player's language; any other text (names from the disc,
// numbers) comes back as it is.
inline const char* say(const char* text) {
    if (language == english || !text) return text;
    for (const Word& word : table)
        if (!std::strcmp(word.in[english], text)) return word.in[language];
    return text;
}
}  // namespace dusk::native::words
