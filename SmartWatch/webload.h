// Ein Auftrag des Browsers (browser.cpp) an webload.cpp
#pragma once
#include <atomic>
#include "web.h"

struct WebLoad {
    std::string url, body;                        // body: Eingaben eines Formulars; url ist danach die letzte Adresse
    bool image = false;                           // ein Bild, keine Seite
    bool script = false;                          // JavaScript der Seite ausführen
    int act = -1, actKind = 0;                    // in der offenen Seite etwas tun, Nummer aus WebField::js; 0 = antippen, 1 = eintippen, 2 = auswählen
    unsigned live = 0;                            // zu welcher Seite act gehört
    std::string typed;
    unsigned ticket = 0;
    std::atomic<bool> cancel{ false };
    std::atomic<size_t> got{ 0 };
    std::atomic<const char *> step{ nullptr };    // was gerade läuft, für die Anzeige
    uint32_t since = 0;
    // Ergebnis
    const char *error = nullptr;                  // leer = abgebrochen
    std::string detail;                           // Fehlernummer und Speicher, zum Weitersagen
    bool unreachable = false;
    int status = 0;
    bool early = false;                           // die Seite ohne JavaScript, die richtige kommt noch
    bool gone = false;                            // das Dokument für act gibt es nicht mehr
    bool replaces = false;                        // löst eine schon gezeigte Seite ab; ohne page bleibt diese
    WebPage *page = nullptr;
    uint8_t *data = nullptr;
    size_t size = 0;
    ~WebLoad() { delete page; free(data); }
};
bool webStart(WebLoad *job);                      // false = der letzte läuft noch
void webHangUp();                                 // offene Verbindungen und das laufende Dokument schliessen
void webArrived(WebLoad *job);                    // in browser.cpp, unter lvgl_port_lock(); gehört danach dem Browser
