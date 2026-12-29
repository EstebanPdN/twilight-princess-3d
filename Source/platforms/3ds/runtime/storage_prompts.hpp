#pragma once
#include <cstdint>
#include <cstring>
#include <span>

namespace dusk::native::storage {
// Live file-select and save-menu prompts in zel_00. The card provider's
// "format" sets aside this game's save, never formats the player's SD card.
// Columns follow dSv_player_config_c::LANGUAGE_* (US uses column zero).
struct Prompt {
    unsigned file, save;
    const char* text[5];
};
inline constexpr Prompt prompts[] = {
    {1, 0, {"Checking SD card...", "Prüfe SD-Karte...", "Vérification de la carte SD...",
            "Comprobando tarjeta SD...", "Verifica scheda SD..."}},
    {2, 939, {"SD card not found.", "Keine SD-Karte gefunden.", "Carte SD introuvable.",
              "No se encuentra la tarjeta SD.", "Scheda SD non trovata."}},
    {3, 940, {"Cannot read the SD card.", "SD-Karte nicht lesbar.", "Lecture de la carte SD\nimpossible.",
              "No se puede leer la tarjeta SD.", "Impossibile leggere\nla scheda SD."}},
    {4, 941, {"Check the SD card.", "Prüfe die SD-Karte.", "Vérifiez la carte SD.",
              "Comprueba la tarjeta SD.", "Controlla la scheda SD."}},
    {5, 942, {"Cannot use this SD card.", "SD-Karte nicht verwendbar.", "Carte SD inutilisable.",
              "No se puede usar la tarjeta SD.", "Scheda SD non utilizzabile."}},
    {6, 944, {"The save file is damaged.\nReset this game's save data?", "Die Speicherdatei ist defekt.\nSpielstände zurücksetzen?",
              "Sauvegarde endommagée.\nRéinitialiser les données\nde sauvegarde du jeu ?", "El archivo está dañado.\n¿Restablecer los datos\nde guardado del juego?",
              "Salvataggio danneggiato.\nAzzerare i salvataggi\ndi questo gioco?"}},
    {9, 948, {"Not enough space\non the SD card.", "Zu wenig Platz\nauf der SD-Karte.", "Espace insuffisant\nsur la carte SD.",
              "No hay espacio suficiente\nen la tarjeta SD.", "Spazio insufficiente\nsulla scheda SD."}},
    {10, 949, {"Close the game and free up\nspace on the SD card.", "Beende das Spiel und schaffe\nPlatz auf der SD-Karte.",
               "Quittez le jeu et libérez\nde l'espace sur la carte SD.", "Cierra el juego y libera\nespacio en la tarjeta SD.",
               "Chiudi il gioco e libera\nspazio sulla scheda SD."}},
    {11, 921, {"Reset may have failed.", "Zurücksetzen eventuell\nfehlgeschlagen.", "Échec possible de\nla réinitialisation.",
               "Puede que no se hayan\nrestablecido los datos.", "Possibile errore durante\nl'azzeramento."}},
    {12, 922, {"Cleared.", "Daten zurückgesetzt.", "Données réinitialisées.", "Datos borrados.", "Dati azzerati."}},
    {13, 952, {"Resetting save data...\n", "Setze Spielstände zurück...\n", "Réinitialisation...\n",
               "Restableciendo datos...\n", "Azzeramento dati...\n"}},
    {14, 953, {"All save slots for this game\nwill be cleared. Continue?", "Alle Spielstände dieses Spiels\nwerden geleert. Fortfahren?",
               "Toutes les parties de ce jeu\nseront effacées. Continuer ?", "Se borrarán las partidas\nde este juego. ¿Continuar?",
               "Tutti i salvataggi del gioco\nsaranno cancellati. Continuare?"}},
    {17, 956, {"Unable to save to the SD card.", "Speichern auf SD-Karte\nnicht möglich.", "Sauvegarde impossible\nsur la carte SD.",
               "No se puede guardar\nen la tarjeta SD.", "Impossibile salvare\nsulla scheda SD."}},
    {18, 960, {"Close the game to free up\nspace on the SD card?", "Spiel beenden, um auf der\nSD-Karte Platz zu schaffen?",
               "Quitter le jeu pour libérer\nde l'espace sur la carte SD ?", "¿Cerrar el juego para liberar\nespacio en la tarjeta SD?",
               "Chiudere il gioco per liberare\nspazio sulla scheda SD?"}},
    {22, 961, {"Create a save file\non the SD card?", "Speicherdatei auf der\nSD-Karte erstellen?", "Créer une sauvegarde\nsur la carte SD ?",
               "¿Crear un archivo de guardado\nen la tarjeta SD?", "Creare un salvataggio\nsulla scheda SD?"}},
    {25, 964, {"No save file for this game\non the SD card.", "Keine Speicherdatei für dieses\nSpiel auf der SD-Karte.",
               "Aucune sauvegarde pour ce jeu\nsur la carte SD.", "No hay datos de este juego\nen la tarjeta SD.",
               "Nessun salvataggio per questo\ngioco sulla scheda SD."}},
    {27, 965, {"Creating save file...\n", "Erstelle Speicherdatei...\n", "Création du fichier...\n",
               "Creando archivo...\n", "Creazione file...\n"}},
    {83, 0, {"", "", "", "", ""}}, // warning alone, after the colour tag
};
inline constexpr const char* warning[] = {
    "Do not remove the SD card\nor turn off the system.", "SD-Karte nicht entfernen!\nNicht ausschalten!",
    "Ne retirez pas la carte SD.\nN'éteignez pas la 3DS.", "No saques la tarjeta SD\nni apagues la consola.",
    "Non estrarre la scheda SD\nné spegnere la console."
};

using Bytes = std::span<std::uint8_t>;
// Retain the original wait and colour commands (including embedded NULs).
// Never edit a slot with an unknown tag, encoding or insufficient space.
inline bool replace(Bytes slot, const char* text, const char* caution) {
    std::uint8_t out[128];
    unsigned used = 0;
    const auto append = [&](const char* s) {
        // The source is UTF-8; the supported Western BMGs use single-byte Latin-1.
        while (*s) {
            unsigned char c = *s++;
            if (c >= 128) {
                if ((c != 0xc2 && c != 0xc3) || (*s & 0xc0) != 0x80) return false;
                c = (c & 3) * 64 + (*s++ & 63);
            }
            if (used == sizeof out) return false;
            out[used++] = c;
        }
        return true;
    };
    if (!append(text)) return false;
    for (unsigned i = 0; i < slot.size();) {
        if (!slot[i]) {
            if (used > i || !used) return false;
            std::memcpy(slot.data(), out, used);
            slot[used] = 0;
            return true;
        }
        if (slot[i] != 0x1a) { ++i; continue; }
        if (slot.size()-i < 2) return false;
        const unsigned n = slot[i+1];
        if (n > slot.size()-i || n > sizeof out-used) return false;
        const auto* p = slot.data()+i;
        const bool colour = n == 6 && p[2] == 0xff && !p[3] && !p[4] && p[5] <= 1;
        const bool wait = n == 7 && !p[2] && !p[3] && p[4] == 0x36;
        if (!colour && !wait) return false;
        std::memcpy(out+used, p, n);
        used += n;
        if (colour && p[5] && !append(caution)) return false;
        i += n;
    }
    return false;
}

// The two supported discs use the same fixed-width, ID-ordered INF1 table.
// Only rewrite the mounted RAM copy; keep every offset and the archive size.
inline unsigned adapt(Bytes bmg, unsigned language) {
    if (language >= 5 || bmg.size() < 48 || std::memcmp(bmg.data(), "MESGbmg1", 8) ||
        bmg[16] != 1 || std::memcmp(bmg.data()+32, "INF1", 4)) return 0;
    const auto half = [&](unsigned at) { return unsigned(bmg[at])*256 + bmg[at+1]; };
    const auto word = [&](unsigned at) { return half(at)*65536 + half(at+2); };
    const unsigned info = word(36), count = half(40);
    if (half(42) != 20 || half(44) || info < 16+count*20 || info > bmg.size()-40) return 0;
    const unsigned data = 32+info, size = word(data+4);
    if (std::memcmp(bmg.data()+data, "DAT1", 4) || size < 8 || size > bmg.size()-data) return 0;
    unsigned changed = 0;
    for (const auto& prompt : prompts) {
        for (unsigned id : {prompt.file, prompt.save}) {
            if (!id || id >= count) continue;
            const unsigned row = 48+(id-1)*20;
            if (half(row+4) != id) continue;
            const unsigned start = word(row), end = word(row+20);
            if (start < end && end <= size-8)
                changed += replace(bmg.subspan(data+8+start, end-start), prompt.text[language], warning[language]);
        }
    }
    return changed;
}
} // namespace dusk::native::storage
