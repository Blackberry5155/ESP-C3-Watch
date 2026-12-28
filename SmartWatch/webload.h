// Ein Auftrag des Browsers (browser.cpp) an webload.cpp
#pragma once
#include <atomic>
#include "web.h"

struct WebLoad {
    std::string url, body;                        // body: Eingaben eines Formulars; url ist danach die letzte Adresse
    bool image = false;                           // ein Bild, keine Seite
    unsigned ticket = 0;
    std::atomic<bool> cancel{ false };
    std::atomic<size_t> got{ 0 };
    uint32_t since = 0;
    // Ergebnis
    const char *error = nullptr;                  // leer = abgebrochen
    bool unreachable = false;
    int status = 0;
    WebPage *page = nullptr;
    uint8_t *data = nullptr;
    size_t size = 0;
    ~WebLoad() { delete page; free(data); }
};
bool webStart(WebLoad *job);                      // false = der letzte läuft noch
void webArrived(WebLoad *job);                    // in browser.cpp, unter lvgl_port_lock(); gehört danach dem Browser
