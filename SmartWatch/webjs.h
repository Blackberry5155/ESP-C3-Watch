// Das laufende Dokument einer Webseite mit JavaScript (webjs.cpp). Alles hier gehört dem Browser-Task aus webload.cpp
#pragma once
#include "webload.h"

struct WebAsk {                                   // eine Anfrage, die ein Skript auslöst
    std::string url, method = "GET", heads;       // heads: fertige Zeilen „name: wert\r\n“
    const uint8_t *body = nullptr;
    size_t size = 0;
};
struct WebAnswer { int status = 0; std::string url, heads; uint8_t *data = nullptr; size_t size = 0; ~WebAnswer() { free(data); } };
bool webAsk(WebLoad &job, const WebAsk &ask, WebAnswer &out);     // folgt Weiterleitungen; false = keine Antwort oder nicht erlaubt
bool webUnpack(uint8_t *&data, size_t &size, bool &cut);
extern const char WEB_AGENT[];

enum JsResult { JS_SAME, JS_PAGE, JS_GO };       // nichts Besseres als vorher; job.page ist neu; job.url und job.body sind das neue Ziel
bool jsWanted(const char *html, size_t size);     // hat die Seite Skripte?
JsResult jsOpen(WebLoad &job, const char *html, size_t size);     // HTML in UTF-8
JsResult jsAct(WebLoad &job);                     // job.act im offenen Dokument
bool jsAlive(unsigned live);
void jsClose();
