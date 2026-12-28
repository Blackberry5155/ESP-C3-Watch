// Lesen von Webseiten für den Browser (web.cpp): reiner Text ohne Netz und Anzeige. Alles, was hier hineinkommt, ist fremd.
#pragma once
#include <string>
#include <vector>
#include <stdint.h>
#include <stddef.h>

// Block einer Seite: ein Stück von WebPage::text. Verweise darin stehen zwischen LINK_ON (dann 3 Zeichen Nummer) und LINK_OFF
enum WebKind : uint8_t { W_TEXT, W_TITLE, W_HEAD, W_ITEM, W_CODE, W_QUOTE, W_RULE, W_IMAGE, W_FIELD, W_SUBMIT };
static const char LINK_ON = 1, LINK_OFF = 2;
struct WebBlock { uint32_t start, end; int link; uint16_t ref; WebKind kind; uint8_t indent; };      // ref: Bild, Feld oder Taste
struct WebField { uint16_t form; bool shown; std::string name, value, hint; };        // shown: zum Ausfüllen
struct WebForm { std::string action; bool post, login; };
struct WebPage {
    std::string title, base, text, pool;          // pool: alle Adressen am Stück, das schont den Speicher
    std::vector<uint32_t> links, images;          // Anfang in pool, endet mit 0
    std::vector<WebBlock> blocks;
    std::vector<WebForm> forms;
    std::vector<WebField> fields, submits;
    std::string refresh;                          // die Seite will gleich dorthin
    bool cut = false;                             // zu lang, der Rest fehlt
    uint32_t letters = 0, missing = 0;            // so viele Zeichen kennt die Schrift nicht
    const char *linkAt(int i) const { return i >= 0 && (size_t)i < links.size() ? pool.c_str() + links[i] : ""; }
    const char *imageAt(int i) const { return i >= 0 && (size_t)i < images.size() ? pool.c_str() + images[i] : ""; }
};
int webLinkNumber(const char *p);                 // die 3 Zeichen nach LINK_ON
void webParse(WebPage &page, const char *data, size_t size, const std::string &url, const std::string &type);

// Adressen
struct WebUrl { bool tls; std::string host, path; uint16_t port; };
bool webSplit(const std::string &url, WebUrl &out);                 // false = keine Adresse, die die Uhr öffnen kann
std::string webResolve(const std::string &base, std::string ref);   // leer = kein Ziel (JavaScript, Telefonnummer ...)
std::string webEncode(const std::string &s);                        // für Formulare
std::string webAddress(std::string typed);                          // leer = keine Adresse, also ein Suchwort
std::string webSubmit(const WebPage &page, int form, int submit, std::string &body);      // body bleibt leer bei GET

// Antwort eines Servers, Stück für Stück
class WebReader {
public:
    WebReader(size_t limit) : limit(limit) {}
    ~WebReader();
    void feed(const uint8_t *data, size_t size);
    bool done = false, bad = false, cut = false;  // cut: länger als erlaubt
    bool keep = false;                            // die Verbindung bleibt nach dieser Antwort offen
    void restart() { head.clear(); state = HEAD; size = 0; bad = done = cut = keep = false; }
    int status = 0;
    std::string type, location, encoding;
    uint8_t *body = nullptr;
    size_t size = 0;
    long length = -1;                             // -1 = unbekannt
    bool headed() const { return state != HEAD; }
private:
    enum { HEAD, PLAIN, CHUNK_SIZE, CHUNK_DATA, CHUNK_END } state = HEAD;
    std::string head;
    size_t limit, room = 0, left = 0;
    void parseHead();
    void add(const uint8_t *data, size_t n);
};
