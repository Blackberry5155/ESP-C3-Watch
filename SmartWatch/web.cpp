// Webseiten für den Browser zerlegen: HTML in Absätze, Verweise, Bilder und Formulare. Ohne JavaScript und Gestaltung.
// Fremde Daten: Jede Schleife kommt vorwärts, und alles hat eine Grenze.
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <algorithm>
#include "Arduino.h"
#include "web.h"

using std::string;
static const size_t MAX_TEXT = 300000, MAX_BLOCKS = 8000, MAX_LINKS = 5000, MAX_POOL = 600000, MAX_FIELDS = 200, MAX_URL = 2000;

// ---------- Adressen ----------
static bool starts(const string &s, const char *with) { return !strncasecmp(s.c_str(), with, strlen(with)); }
static string lower(string s) { for (char &c : s) if (c >= 'A' && c <= 'Z') c += 32; return s; }
static int hexValue(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
string webEncode(const string &s)
{
    string out;
    for (const uint8_t c : s) {
        if (c < 128 && (isalnum(c) || strchr("-_.~", c))) out += (char)c;
        else if (c == ' ') out += '+';
        else { char h[4]; snprintf(h, sizeof(h), "%%%02X", c); out += h; }
    }
    return out;
}
static string decodeUrl(const string &s)
{
    string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && hexValue(s[i + 1]) >= 0 && hexValue(s[i + 2]) >= 0) {
            out += (char)(hexValue(s[i + 1]) << 4 | hexValue(s[i + 2]));
            i += 2;
        } else out += s[i] == '+' ? ' ' : s[i];
    }
    return out;
}
bool webSplit(const string &url, WebUrl &out)
{
    if (url.size() > MAX_URL) return false;
    for (const uint8_t c : url) if (c <= 32 || c > 126) return false;      // auch keine Zeilenumbrüche in der Anfrage
    if (starts(url, "https://")) out.tls = true;
    else if (starts(url, "http://")) out.tls = false;
    else return false;
    const size_t from = out.tls ? 8 : 7;
    size_t to = url.find_first_of("/?#", from);
    if (to == string::npos) to = url.size();
    out.host = lower(url.substr(from, to - from));
    out.path = url.substr(to, url.find('#', to) - to);
    if (out.path.empty() || out.path[0] != '/') out.path = "/" + out.path;
    out.port = out.tls ? 443 : 80;
    const size_t colon = out.host.find(':');
    if (colon != string::npos) {
        const int port = atoi(out.host.c_str() + colon + 1);
        if (port < 1 || port > 65535) return false;
        out.port = port;
        out.host.resize(colon);
    }
    if (out.host.empty() || out.host.size() > 253) return false;
    for (const uint8_t c : out.host) if (!isalnum(c) && c != '.' && c != '-' && c != '_') return false;     // auch kein name:passwort@
    return true;
}
string webResolve(const string &base, string ref)
{
    string clean;
    for (const uint8_t c : ref) {                 // Zeilenumbrüche fallen weg, wie in jedem Browser
        if (c == '\t' || c == '\n' || c == '\r') continue;
        if (c <= 32 || c > 126 || c == '"' || c == '<' || c == '>') { char h[4]; snprintf(h, sizeof(h), "%%%02X", c); clean += h; }
        else clean += (char)c;
    }
    while (!clean.compare(0, 3, "%20")) clean.erase(0, 3);
    while (clean.size() >= 3 && !clean.compare(clean.size() - 3, 3, "%20")) clean.resize(clean.size() - 3);
    ref = clean;
    if (ref.empty() || ref[0] == '#') return "";
    WebUrl b;
    string out;
    const size_t colon = ref.find(':');
    if (starts(ref, "http://") || starts(ref, "https://")) out = lower(ref.substr(0, colon)) + ref.substr(colon);
    else if (colon != string::npos && colon < ref.find_first_of("/?#")) return "";       // javascript:, mailto:, tel:, data:
    else if (!webSplit(base, b)) return "";
    else {
        const string root = string(b.tls ? "https://" : "http://") + b.host + (b.port == (b.tls ? 443 : 80) ? "" : ":" + std::to_string(b.port));
        const string path = b.path.substr(0, b.path.find('?'));
        if (!ref.compare(0, 2, "//")) out = (b.tls ? "https:" : "http:") + ref;
        else if (ref[0] == '/') out = root + ref;
        else if (ref[0] == '?') out = root + path + ref;
        else out = root + path.substr(0, path.rfind('/') + 1) + ref;
    }
    out.resize(std::min(out.size(), out.find('#')));
    if (out.find_first_of("/?", out.find("//") + 2) == string::npos) out += '/';
    // Punkte im Pfad auflösen
    const size_t host = out.find('/', out.find("//") + 2), query = std::min(out.size(), out.find('?'));
    if (host < query && out.find("/.", host) < query) {
        string path;
        for (size_t i = host; i < query;) {
            size_t next = std::min(query, out.find('/', i + 1));
            const string part = out.substr(i, next - i);
            if (part == "/..") path.resize(path.empty() ? 0 : path.rfind('/'));
            else if (part != "/.") path += part;
            if (next == query && (part == "/.." || part == "/.")) path += '/';
            i = next;
        }
        out = out.substr(0, host) + path + out.substr(query);
    }
    // Suchergebnisse von DuckDuckGo führen über eine Zwischenseite, die Adresse steht schon darin
    WebUrl u;
    if (!webSplit(out, u)) return "";
    const size_t target = u.path.find("uddg=");
    if (target != string::npos && !u.path.compare(0, 3, "/l/") && (u.host == "duckduckgo.com" || (u.host.size() > 15 && !u.host.compare(u.host.size() - 15, 15, ".duckduckgo.com")))) {
        const string direct = decodeUrl(u.path.substr(target + 5, u.path.find('&', target) - target - 5));
        if (webSplit(direct, u)) return direct;
    }
    return out;
}
string webAddress(string typed)
{
    while (!typed.empty() && typed.back() == ' ') typed.pop_back();
    typed.erase(0, std::min(typed.size(), typed.find_first_not_of(' ')));
    if (typed.empty() || typed.find(' ') != string::npos) return "";
    WebUrl u;
    if (starts(typed, "http://") || starts(typed, "https://")) typed = webResolve("", typed);
    else {
        const string host = typed.substr(0, typed.find_first_of("/?#:"));
        const size_t dot = host.rfind('.');
        if (dot == string::npos || !dot || host.size() - dot < 3) {        // letzter Teil mindestens zwei Zeichen, oder 192.168.1.1
            int dots = 0;
            for (const char c : host) if (c == '.') dots++; else if (!isdigit((uint8_t)c)) return "";
            if (dots != 3) return "";
        } else if (isdigit((uint8_t)host[dot + 1])) for (const char c : host) if (c != '.' && !isdigit((uint8_t)c)) return "";
        if (host.find_first_not_of("0123456789.,") == string::npos && std::count(host.begin(), host.end(), '.') != 3) return "";      // 3.14
        typed = webResolve("", "https://" + typed);
    }
    return webSplit(typed, u) ? typed : "";
}
string webSubmit(const WebPage &page, int form, int submit, string &body)
{
    body.clear();
    if (form < 0 || (size_t)form >= page.forms.size()) return "";
    const WebForm &f = page.forms[form];
    string data;
    auto add = [&](const WebField &x) { if (x.form == form && !x.name.empty()) data += (data.empty() ? "" : "&") + webEncode(x.name) + "=" + webEncode(x.value); };
    for (const WebField &x : page.fields) add(x);
    if (submit >= 0 && (size_t)submit < page.submits.size()) add(page.submits[submit]);
    string to = webResolve(page.base, f.action.empty() ? "?" : f.action);
    WebUrl u;
    if (!webSplit(to, u)) return "";
    if (f.post && u.host.find("duckduckgo.com") == string::npos) { body = data.empty() ? "=" : data; return to; }     // DuckDuckGo nimmt beides, so geht Zurück
    return to.substr(0, to.find('?')) + "?" + data;
}

// ---------- Antwort ----------
WebReader::~WebReader() { free(body); }
static string trimmed(const string &s)
{
    const size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t\r");
    return a == string::npos || b == string::npos || b < a ? "" : s.substr(a, b - a + 1);
}
void WebReader::parseHead()
{
    status = 0;
    length = -1;
    type.clear(); location.clear(); encoding.clear(); lines.clear();
    bool chunked = false;
    if (head.size() > 12 && starts(head, "HTTP/1.")) status = atoi(head.c_str() + 9);
    if (status < 100 || status > 599) { bad = true; return; }
    keep = head[7] == '1';
    for (size_t at = head.find('\n'); at != string::npos && at + 1 < head.size();) {
        const size_t next = head.find('\n', at + 1);
        const string line = head.substr(at + 1, next == string::npos ? next : next - at - 1);
        at = next;
        const size_t colon = line.find(':');
        if (colon == string::npos) continue;
        const string name = lower(line.substr(0, colon)), value = trimmed(line.substr(colon + 1));
        if (wanted && lines.size() < 16000) lines += name + ": " + value + "\n";
        if (name == "content-type") type = lower(value);
        else if (name == "location") location = value;
        else if (name == "content-encoding") encoding = lower(value);
        else if (name == "connection") { if (lower(value).find("close") != string::npos) keep = false; }
        else if (name == "transfer-encoding") chunked = lower(value).find("chunked") != string::npos;
        else if (name == "content-length" && !value.empty() && isdigit((uint8_t)value[0])) length = strtol(value.c_str(), nullptr, 10);
    }
    head.clear();
    if (status < 200) return;                     // Zwischenbescheid, die richtige Antwort kommt noch
    if (chunked) { state = CHUNK_SIZE; length = -1; }
    else state = PLAIN;
    if (status == 204 || status == 304 || (state == PLAIN && !length)) done = true;
}
void WebReader::add(const uint8_t *data, size_t n)
{
    if (size + n > limit) { n = limit - size; cut = done = true; }
    if (size + n + 1 > room) {
        size_t want = std::max(size + n + 1, std::max((size_t)65536, room * 2));
        if (length > 0 && (size_t)length + 1 >= size + n + 1 && (size_t)length <= limit) want = length + 1;
        want = std::min(want, limit + 1);
        uint8_t *more = (uint8_t *)ps_realloc(body, want);
        if (!more) { cut = done = true; return; }
        body = more;
        room = want;
    }
    memcpy(body + size, data, n);
    size += n;
    body[size] = 0;
}
void WebReader::feed(const uint8_t *data, size_t n)
{
    size_t i = 0;
    while (i < n && !done && !bad) {
        if (state == HEAD) {
            const char c = data[i++];
            if (c == '\n' && head.empty()) continue;         // Rest der Antwort davor
            if (c != '\r') head += c;
            if (head.size() > 32768) bad = true;
            else if (head.size() >= 2 && c == '\n' && head[head.size() - 2] == '\n') parseHead();
        } else if (state == PLAIN) {
            size_t take = n - i;
            if (length >= 0) take = std::min(take, (size_t)length - size);
            add(data + i, take);
            i += take;
            if (length >= 0 && size >= (size_t)length) done = true;
        } else if (state == CHUNK_SIZE) {
            const char c = data[i++];
            if (c != '\n') { head += c; if (head.size() > 1000) bad = true; continue; }
            int digits = 0;
            left = 0;
            while (digits < 8 && (size_t)digits < head.size() && hexValue(head[digits]) >= 0) left = left << 4 | hexValue(head[digits++]);
            head.clear();
            if (!digits) bad = true;
            else if (!left) done = true;
            else state = CHUNK_DATA;
        } else if (state == CHUNK_DATA) {
            const size_t take = std::min(n - i, left);
            add(data + i, take);
            i += take;
            left -= take;
            if (!left) state = CHUNK_END;
        } else if (data[i++] == '\n') state = CHUNK_SIZE;
    }
}

// ---------- Zeichen ----------
static void put(string &out, uint32_t c)
{
    if (c < 0x80) out += (char)c;
    else if (c < 0x800) { out += (char)(0xC0 | c >> 6); out += (char)(0x80 | (c & 63)); }
    else if (c < 0x10000) { out += (char)(0xE0 | c >> 12); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
    else { out += (char)(0xF0 | c >> 18); out += (char)(0x80 | (c >> 12 & 63)); out += (char)(0x80 | (c >> 6 & 63)); out += (char)(0x80 | (c & 63)); }
}
static uint32_t next(const char *d, size_t n, size_t &i, bool old)         // old: Windows-1252 statt UTF-8
{
    static const uint16_t WINDOWS[32] = { 0x20AC, 0, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0, 0x17D, 0,
                                          0, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0, 0x17E, 0x178 };
    const uint8_t c = d[i++];
    if (c < 0x80) return c;
    const int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC2 ? 1 : 0;
    if (!old && more && c < 0xF5 && i + more <= n) {
        uint32_t v = c & (0x3F >> more);
        int k = 0;
        for (; k < more && ((uint8_t)d[i + k] & 0xC0) == 0x80; k++) v = v << 6 | (d[i + k] & 63);
        if (k == more) { i += more; return v; }
    }
    return c < 0xA0 ? WINDOWS[c - 0x80] : c;      // ein falsches Byte gilt als altes Zeichen
}
// Was die Schrift kennt (tools/make_fonts.py), sonst ein ähnliches Zeichen. nullptr = weglassen, "?" = kennt sie nicht
static const char *similar(uint32_t c)
{
    static const char LATIN[] = "AaAaAaCcCcCcCcDdDdEeEeEeEeEeGgGgGgGgHhHhIiIiIiIiIiIiJjKkkLlLlLlLlLlNnNnNnnNnOoOoOoOoRrRrRrSsSsSsSsTtTtTtUuUuUuUuUuUuWwYyYZzZzZzs";
    static char one[2] = {};
    if (c >= 0x100 && c < 0x180) { one[0] = LATIN[c - 0x100]; return one; }
    switch (c) {
    case 0x2010: case 0x2011: case 0x2012: case 0x2212: case 0x2015: return "-";
    case 0x2039: return "<";
    case 0x203A: return ">";
    case 0x2032: return "'";
    case 0x2033: return "\"";
    case 0x2190: return "<-";
    case 0x2192: case 0x279C: case 0x27A1: return "->";
    case 0x2194: return "<->";
    case 0x21D2: return "=>";
    case 0x2122: return "(TM)";
    case 0x2260: return "!=";
    case 0x2264: return "<=";
    case 0x2265: return ">=";
    case 0x2248: return "~";
    case 0x2044: case 0x2215: return "/";
    case 0x2219: case 0x22C5: case 0x25CF: case 0x25AA: case 0x25A0: case 0x25B6: case 0x25BA: return "\xC2\xB7";
    case 0x3001: return ",";
    case 0x3002: return ".";
    }
    if (c < 32 || (c >= 0x7F && c < 0xA0) || c == 0xAD || (c >= 0x200B && c <= 0x200F) || (c >= 0x2028 && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F)) return nullptr;
    if ((c >= 0x300 && c < 0x370) || (c >= 0x2300 && c < 0x2800) || (c >= 0xE000 && c < 0xF900) || (c >= 0xFE00 && c <= 0xFE0F) || c == 0xFEFF || c >= 0x1F000) return nullptr;     // Emojis und Symbolschriften
    return "?";
}
static bool inFont(uint32_t c)
{
    if (c < 256) return c >= 32 && c != 127 && !(c >= 128 && c < 160) && c != 0xAD;
    for (const uint16_t x : { 0x2013, 0x2014, 0x2018, 0x2019, 0x201A, 0x201C, 0x201D, 0x201E, 0x2022, 0x2026, 0x20AC }) if (x == c) return true;
    return false;
}

// ---------- HTML ----------
// Namen der Zeichen 160 bis 255, der Reihe nach
static const char ENTITIES[] = "nbsp iexcl cent pound curren yen brvbar sect uml copy ordf laquo not shy reg macr deg plusmn sup2 sup3 acute micro para middot cedil sup1 "
    "ordm raquo frac14 frac12 frac34 iquest Agrave Aacute Acirc Atilde Auml Aring AElig Ccedil Egrave Eacute Ecirc Euml Igrave Iacute Icirc Iuml ETH Ntilde Ograve "
    "Oacute Ocirc Otilde Ouml times Oslash Ugrave Uacute Ucirc Uuml Yacute THORN szlig agrave aacute acirc atilde auml aring aelig ccedil egrave eacute ecirc euml "
    "igrave iacute icirc iuml eth ntilde ograve oacute ocirc otilde ouml divide oslash ugrave uacute ucirc uuml yacute thorn yuml ";
static const struct { const char *name; uint16_t c; } MORE[] = {
    { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' }, { "ndash", 0x2013 }, { "mdash", 0x2014 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 },
    { "sbquo", 0x201A }, { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "bdquo", 0x201E }, { "bull", 0x2022 }, { "hellip", 0x2026 }, { "euro", 0x20AC }, { "rarr", 0x2192 },
    { "larr", 0x2190 }, { "minus", 0x2212 }, { "trade", 0x2122 }, { "ensp", ' ' }, { "emsp", ' ' }, { "thinsp", ' ' }, { "lsaquo", 0x2039 }, { "rsaquo", 0x203A },
    { "zwnj", 0x200C }, { "zwj", 0x200D }, { "ne", 0x2260 }, { "le", 0x2264 }, { "ge", 0x2265 }, { "prime", 0x2032 }, { "hyphen", '-' } };
static uint32_t entity(const char *d, size_t n, size_t &i)       // d[i] ist '&'
{
    size_t at = i + 1;
    if (at < n && d[at] == '#') {
        const bool hex = at + 1 < n && (d[at + 1] | 32) == 'x';
        at += hex ? 2 : 1;
        uint32_t v = 0;
        const size_t from = at;
        for (; at < n && at - from < 8; at++) {
            const int x = hexValue(d[at]);
            if (x < 0 || (!hex && x > 9)) break;
            v = v * (hex ? 16 : 10) + x;
        }
        if (at == from) return d[i++];
        i = at < n && d[at] == ';' ? at + 1 : at;
        if (v >= 0x80 && v < 0xA0) { const char byte = v; size_t zero = 0; return ::next(&byte, 1, zero, true); }
        return v < 0x110000 ? v : '?';
    }
    char name[12];
    size_t len = 0;
    while (at < n && len < sizeof(name) - 2 && isalnum((uint8_t)d[at])) name[len++] = d[at++];
    if (!len || at >= n || d[at] != ';') return d[i++];           // „AT&T“ bleibt, wie es ist
    name[len] = 0;
    for (const auto &m : MORE) if (!strcmp(name, m.name)) { i = at + 1; return m.c; }
    name[len++] = ' ';
    name[len] = 0;
    uint32_t c = 160;
    for (const char *p = ENTITIES; *p; c++) {
        if (!strncmp(p, name, len)) { i = at + 1; return c; }
        p = strchr(p, ' ') + 1;
    }
    return d[i++];
}

int webLinkNumber(const char *p) { return (p[0] - '0') << 12 | (p[1] - '0') << 6 | (p[2] - '0'); }

struct Attributes {
    std::vector<std::pair<string, string>> all;
    const string *find(const char *name) const { for (const auto &a : all) if (a.first == name) return &a.second; return nullptr; }
    string get(const char *name) const { const string *s = find(name); return s ? *s : ""; }
};
class Parser {
public:
    Parser(WebPage &out, const char *d, size_t n, bool old) : out(out), d(d), n(n), old(old) {}
    void html();
    void plain() { kind = W_CODE; for (size_t i = 0; i < n && !full(); ) letter(::next(d, n, i, old)); flush(); }
private:
    WebPage &out;
    const char *d;
    const size_t n;
    const bool old;
    uint32_t start = 0;                           // Anfang des Absatzes in out.text
    bool ink = false, space = false, linkInk = false;
    int link = -1, opened = -1;                   // Verweis, in dem wir sind, und der im Absatz offene
    WebKind kind = W_TEXT;
    int lists = 0, quotes = 0, form = -1, mainFrom = -1, mainTo = -1;
    bool pre = false, item = false;
    string spare;                                 // Beschreibung eines Bildes, das die Uhr nicht zeigt
    bool inButton = false;
    WebField pressed;                             // die Taste, deren Beschriftung gerade kommt
    bool inSelect = false;
    bool skipText = false, fresh = false;         // in einer Auswahl; deren erste Zeile kommt noch
    size_t budget = 0;                            // so viele Bytes darf vergebliches Suchen noch lesen
    string mainTag;
    int mainDepth = 0;

    bool mainBig()                                // steht im Hauptteil genug?
    {
        size_t sum = 0;
        for (size_t i = mainFrom; i < out.blocks.size() && (mainTo < 0 || i < (size_t)mainTo); i++) sum += out.blocks[i].end - out.blocks[i].start;
        return sum > 200;
    }
    bool full()
    {
        if (out.text.size() < MAX_TEXT && out.blocks.size() < MAX_BLOCKS) return false;
        return out.cut = true;
    }
    void raw(const char *s) { out.text += s; }
    void closeLink() { if (opened >= 0) out.text += LINK_OFF; opened = -1; }
    void visible(const char *s)
    {
        if (space && ink) { if (opened >= 0 && opened != link) closeLink(); out.text += ' '; }
        space = false;
        if (opened != link) {
            closeLink();
            if (link >= 0) { const char on[5] = { LINK_ON, (char)('0' + (link >> 12)), (char)('0' + (link >> 6 & 63)), (char)('0' + (link & 63)), 0 }; raw(on); opened = link; }
        }
        ink = true;
        if (link >= 0) linkInk = true;
        raw(s);
    }
    void letter(uint32_t c)
    {
        if (pre || kind == W_CODE) {
            if (c == '\n') { closeLink(); out.text += '\n'; return; }
            if (c == '\t') { visible("    "); return; }
            if (c == ' ') { closeLink(); out.text += ' '; return; }
        } else if (c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == 12) { space = true; return; }
        if (c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F || c == 0x3000) { space = true; if (pre) out.text += ' '; return; }
        if (c > 32) out.letters++;
        if (inFont(c)) { string s; put(s, c); visible(s.c_str()); return; }
        const char *s = similar(c);
        if (!s) return;
        if (*s == '?') out.missing++;
        visible(s);
    }
    void words(const string &s) { for (size_t i = 0; i < s.size(); ) letter(::next(s.data(), s.size(), i, false)); }
    void block(WebKind k, uint16_t ref, int to = -1)              // aus dem Text seit start
    {
        closeLink();
        while (out.text.size() > start && (out.text.back() == ' ' || out.text.back() == '\n')) out.text.pop_back();
        out.blocks.push_back({ start, (uint32_t)out.text.size(), to, ref, k, (uint8_t)std::min(4, std::max(0, lists - 1)) });
        out.text += '\n';                         // trennt für Leser, die nur auf den Text schauen
        begin();
    }
    void begin() { start = out.text.size(); ink = space = false; opened = -1; }
    void flush()
    {
        if (inButton && out.text.size() - start < 300) { space = true; return; }        // die Beschriftung kommt am Stück
        inButton = false;
        if (!ink) { out.text.resize(start); begin(); return; }
        const WebKind k = kind != W_TEXT ? kind : pre ? W_CODE : item ? W_ITEM : quotes ? W_QUOTE : W_TEXT;
        block(k, 0);
        item = false;
    }
    int address(std::vector<uint32_t> &list, const string &to)
    {
        if (list.size() >= MAX_LINKS || out.pool.size() + to.size() > MAX_POOL || to.size() > MAX_URL) return -1;
        list.push_back(out.pool.size());
        out.pool += to;
        out.pool += '\0';
        return list.size() - 1;
    }
    string text(const char *s, size_t len)        // Zeichen und Umschreibungen auflösen
    {
        string r;
        for (size_t i = 0; i < len; ) { const uint32_t c = s[i] == '&' ? entity(s, len, i) : ::next(s, len, i, old); if (c && c < 0x10000) put(r, c); else if (c) r += '?'; }
        return r;
    }
    string label(const string &s)                 // für Tasten und Felder: nur Zeichen, die man sehen kann
    {
        string r;
        for (size_t i = 0; i < s.size() && r.size() < 80; ) {
            const uint32_t c = ::next(s.data(), s.size(), i, false);
            if (c <= 32 || c == 0xA0) { if (!r.empty() && r.back() != ' ') r += ' '; }
            else if (inFont(c)) put(r, c);
            else if (const char *x = similar(c)) r += x;
        }
        return trimmed(r);
    }
    size_t findEnd(size_t from, const string &tag)               // Anfang von </tag>, n = fehlt
    {
        for (size_t i = from; i < n; i++) {
            const char *p = (const char *)memchr(d + i, '<', n - i);
            if (!p) break;
            i = p - d;
            if (i + 2 + tag.size() <= n && d[i + 1] == '/' && !strncasecmp(d + i + 2, tag.c_str(), tag.size()) &&
                (i + 2 + tag.size() == n || !isalnum((uint8_t)d[i + 2 + tag.size()]))) return i;
        }
        return n;
    }
    size_t findMatch(size_t from, const string &tag)             // wie findEnd, zählt gleiche Tags darin mit
    {
        int depth = 1;
        for (size_t i = from; i < n; i++) {
            const char *p = (const char *)memchr(d + i, '<', n - i);
            if (!p) break;
            i = p - d;
            const bool close = i + 1 < n && d[i + 1] == '/';
            const size_t at = i + (close ? 2 : 1);
            if (at + tag.size() < n && !strncasecmp(d + at, tag.c_str(), tag.size()) && !isalnum((uint8_t)d[at + tag.size()]) && d[at + tag.size()] != '-' &&
                !(depth += close ? -1 : 1)) return i;
        }
        return n;
    }
    bool skip(size_t &i, const string &tag)       // den Inhalt überspringen; false = kein Ende gefunden
    {
        if (budget < n) return false;
        const size_t to = findMatch(i, tag);
        if (to >= n) { budget -= n; return false; }
        i = to;
        return true;
    }
    int number(const Attributes &a) const { const string *s = out.live ? a.find("uhr") : nullptr; return s && !s->empty() ? atoi(s->c_str()) : -1; }
    size_t tag(size_t i, string &name, bool &close, Attributes &a);
    void open(const string &name, const Attributes &a, size_t &i);
    void shut(const string &name);
    void image(const Attributes &a);
    void input(const Attributes &a);
    int openForm() { if (form < 0 && out.forms.size() < 100) { out.forms.push_back({ "", false, false }); form = out.forms.size() - 1; } return form; }
    void endButton()
    {
        if (!inButton) return;
        inButton = false;
        closeLink();
        string s = label(out.text.substr(start));
        out.text.resize(start);
        begin();
        if (pressed.form == 0xFFFF && pressed.js < 0) return;     // ohne Formular braucht die Taste JavaScript
        submit(pressed, s);
    }
    void submit(const WebField &f, const string &s)
    {
        if (out.submits.size() >= MAX_FIELDS) return;
        flush();
        raw(s.empty() ? "Absenden" : s.c_str());
        out.submits.push_back(f);
        block(W_SUBMIT, out.submits.size() - 1);
    }
};
size_t Parser::tag(size_t i, string &name, bool &close, Attributes &a)     // d[i] ist '<'; liefert die Stelle nach '>'
{
    i++;
    close = i < n && d[i] == '/';
    if (close) i++;
    while (i < n && (isalnum((uint8_t)d[i]) || d[i] == '-' || d[i] == ':')) { if (name.size() < 20) name += d[i]; i++; }
    name = lower(name);
    while (i < n && d[i] != '>') {
        if (isspace((uint8_t)d[i]) || d[i] == '/') { i++; continue; }
        const size_t from = i;
        while (i < n && !isspace((uint8_t)d[i]) && d[i] != '=' && d[i] != '>' && d[i] != '/') i++;
        if (i == from) { i++; continue; }
        const string key = lower(string(d + from, std::min(i - from, (size_t)30)));
        while (i < n && isspace((uint8_t)d[i])) i++;
        string value;
        if (i < n && d[i] == '=') {
            i++;
            while (i < n && isspace((uint8_t)d[i])) i++;
            size_t v = i, end;
            if (i < n && (d[i] == '"' || d[i] == '\'')) {
                const char *q = (const char *)memchr(d + i + 1, d[i], n - i - 1);
                v = i + 1;
                end = q ? q - d : n;
                i = q ? end + 1 : n;
            } else {
                while (i < n && !isspace((uint8_t)d[i]) && d[i] != '>') i++;
                end = i;
            }
            if (!close && a.all.size() < 40) value = text(d + v, std::min(end - v, (size_t)4000));
        }
        if (!close && a.all.size() < 40) a.all.push_back({ key, value });
    }
    return i < n ? i + 1 : n;
}
void Parser::image(const Attributes &a)
{
    string src = a.get("src");
    if (src.empty() || starts(src, "data:")) for (const char *k : { "data-src", "data-lazy-src", "data-original" }) if (const string *s = a.find(k)) { src = *s; break; }
    const string alt = label(a.get("alt"));
    const string path = lower(src.substr(0, src.find_first_of("?#")));
    const size_t dot = path.rfind('.');
    const string end = dot == string::npos ? "" : path.substr(dot);
    bool can = !src.empty() && !starts(src, "data:");
    for (const char *e : { ".svg", ".webp", ".gif", ".avif", ".ico" }) if (end == e) can = false;
    for (const char *k : { "width", "height" }) if (const string *s = a.find(k)) if (!s->empty() && isdigit((uint8_t)(*s)[0]) && atoi(s->c_str()) < 48) can = false;
    const int ref = can ? address(out.images, src) : -1;
    if (ref < 0) { if (link >= 0 && spare.empty()) spare = alt; return; }
    const int to = link;
    const bool list = item;
    flush();
    raw(alt.empty() ? "Bild" : alt.c_str());
    link = -1;
    block(W_IMAGE, ref, to);
    link = to;
    item = list && item;
    if (link >= 0) linkInk = true;
}
void Parser::input(const Attributes &a)
{
    const string type = lower(a.get("type"));
    WebField f = { 0, false, a.get("name"), a.get("value").substr(0, 2000), "" };
    f.js = number(a);
    if (f.js >= 0) {                              // aus dem laufenden Dokument: gehört zu keinem Formular der Uhr
        if (out.fields.size() >= MAX_FIELDS) return;
        f.form = 0xFFFF;
        f.shown = true;
        f.hint = label(a.get("placeholder"));
        flush();
        out.fields.push_back(f);
        block(W_FIELD, out.fields.size() - 1);
        return;
    }
    if (type == "button" || type == "reset" || type == "file") return;
    if ((type == "checkbox" || type == "radio") && !a.find("checked")) return;
    if (type == "checkbox" && f.value.empty()) f.value = "on";
    if (openForm() < 0) return;
    f.form = form;
    if (type == "password") { out.forms[form].login = true; return; }
    if (type == "submit" || type == "image") { submit(f, label(!f.value.empty() ? f.value : a.get("alt"))); return; }
    if (out.fields.size() >= MAX_FIELDS) return;
    f.shown = type != "hidden" && type != "checkbox" && type != "radio" && type != "range" && type != "color";
    for (const char *k : { "placeholder", "aria-label", "title", "name" }) if (f.hint.empty()) f.hint = label(a.get(k));
    if (f.shown) flush();
    out.fields.push_back(f);
    if (f.shown) block(W_FIELD, out.fields.size() - 1);
}
static bool among(const string &s, const char *list)              // list: " eins zwei "
{
    return !s.empty() && strstr(list, (" " + s + " ").c_str());
}
static const char *BLOCKS = " p div section article header footer main nav aside table tr dl dt dd figure figcaption fieldset legend address details summary center caption noscript body ";
void Parser::open(const string &t, const Attributes &a, size_t &i)
{
    if (t == "script" || t == "style") { i = findEnd(i, t); return; }
    if (t == "title") { const size_t to = findEnd(i, t); if (out.title.empty()) out.title = label(text(d + i, std::min(to - i, (size_t)400))); i = to; return; }
    if (among(t, " svg template object iframe canvas audio video dialog math ")) { skip(i, t); return; }
    const string style = lower(a.get("style"));
    if ((a.find("hidden") || a.get("aria-hidden") == "true" || style.find("display:none") != string::npos || style.find("display: none") != string::npos) &&
        among(t, " div span section ul ol nav form aside header footer table a button ") && skip(i, t)) return;
    if (t == "main" || t == "article" || lower(a.get("role")) == "main") {
        flush();
        if (mainFrom < 0 || (t != "article" && mainTo < 0 && !mainBig())) { mainFrom = out.blocks.size(); mainTag = t; mainDepth = 0; mainTo = -1; }
    }
    if (mainFrom >= 0 && mainTo < 0 && t == mainTag) mainDepth++;
    if (t == "a") {
        shut("a");
        const string to = a.get("href");
        if ((out.live && starts(to, "uhr:")) || (!to.empty() && !webResolve(out.base, to).empty())) link = address(out.links, to);
        linkInk = false;
        spare.clear();
    } else if (t == "br") {
        if (ink) { closeLink(); out.text += '\n'; space = false; }
    } else if (t == "img") image(a);
    else if (t == "input") input(a);
    else if (t == "base") { const string to = webResolve(out.base, a.get("href")); if (!to.empty()) out.base = to; }
    else if (t == "meta") {
        if (lower(a.get("http-equiv")) != "refresh") return;
        const string c = a.get("content"), l = lower(c);
        const size_t at = l.find("url=");
        if (at == string::npos || atoi(c.c_str()) > 5) return;
        string to = trimmed(c.substr(at + 4));
        if (to.size() > 1 && (to[0] == '\'' || to[0] == '"')) to = to.substr(1, to.find(to[0], 1) - 1);
        out.refresh = webResolve(out.base, to);
    } else if (t == "form") {
        flush();
        form = -1;
        if (out.forms.size() < 100) { out.forms.push_back({ a.get("action"), lower(a.get("method")) == "post", false }); form = out.forms.size() - 1; }
    } else if (t == "button") {
        endButton();
        flush();
        const string type = lower(a.get("type"));
        pressed = { (uint16_t)(form >= 0 && type != "button" && type != "reset" ? form : 0xFFFF), false, a.get("name"), a.get("value"), "" };
        pressed.js = number(a);
        pressed.choice = pressed.js >= 0 ? a.get("wahl") : "";
        inButton = true;
    } else if (t == "textarea") {
        const size_t to = findEnd(i, t);
        Attributes f = a;
        f.all.push_back({ "value", text(d + i, std::min(to - i, (size_t)1000)) });
        input(f);
        i = to;
    } else if (t == "select") {
        inSelect = true;
        if (openForm() >= 0 && out.fields.size() < MAX_FIELDS) out.fields.push_back({ (uint16_t)form, false, a.get("name"), "", "" });
        else inSelect = false;
        fresh = true;
        skipText = true;
    } else if (t == "option") {
        if (inSelect && (fresh || a.find("selected"))) out.fields.back().value = a.get("value");
        fresh = false;
    } else if (t == "td" || t == "th") { if (ink) { space = false; closeLink(); raw("  "); } }
    else if (t == "hr") { flush(); if (!out.blocks.empty() && out.blocks.back().kind != W_RULE) { ink = true; block(W_RULE, 0); } }
    else if (t.size() == 2 && t[0] == 'h' && t[1] >= '1' && t[1] <= '6') { flush(); kind = t[1] <= '2' ? W_TITLE : W_HEAD; }
    else if (t == "ul" || t == "ol") { flush(); lists++; }
    else if (t == "li") { flush(); item = true; }
    else if (t == "blockquote") { flush(); quotes++; }
    else if (t == "pre") { flush(); pre = true; }
    else if (among(t, BLOCKS)) flush();
}
void Parser::shut(const string &t)
{
    if (t == "a") {
        if (link >= 0 && !linkInk && !spare.empty()) words(spare);
        spare.clear();
        link = -1;
    } else if (t == "button") endButton();
    else if (t == "select") inSelect = skipText = false;
    else if (t == "form") { endButton(); flush(); form = -1; inSelect = skipText = false; }
    else if (t.size() == 2 && t[0] == 'h' && t[1] >= '1' && t[1] <= '6') { flush(); kind = W_TEXT; }
    else if (t == "ul" || t == "ol") { flush(); lists = std::max(0, lists - 1); item = false; }
    else if (t == "li") { flush(); item = false; }
    else if (t == "blockquote") { flush(); quotes = std::max(0, quotes - 1); }
    else if (t == "pre") { flush(); pre = false; }
    else if (among(t, BLOCKS)) flush();
    if (mainFrom >= 0 && mainTo < 0 && t == mainTag && --mainDepth <= 0) { flush(); mainTo = out.blocks.size(); }
}
void Parser::html()
{
    budget = n * 8;
    uint32_t steps = 0;
    for (size_t i = 0; i < n && !full(); ) {
        if (!(++steps & 8191)) delay(1);          // andere Tasks und die Überwachung kommen auch bei langen Seiten dran
        if (d[i] != '<') {
            const uint32_t c = d[i] == '&' ? entity(d, n, i) : ::next(d, n, i, old);
            if (!skipText) letter(c);
            continue;
        }
        const char c = i + 1 < n ? d[i + 1] : 0;
        if (n - i >= 4 && !memcmp(d + i, "<!--", 4)) {
            size_t at = i + 4;
            while (at < n && !(d[at] == '>' && d[at - 1] == '-' && d[at - 2] == '-')) at++;
            i = at < n ? at + 1 : n;
        } else if (c == '!' || c == '?') {
            const char *p = (const char *)memchr(d + i, '>', n - i);
            i = p ? p - d + 1 : n;
        } else if (isalpha((uint8_t)c) || (c == '/' && i + 2 < n && isalpha((uint8_t)d[i + 2]))) {
            string name;
            bool close = false;
            Attributes a;
            i = tag(i, name, close, a);
            if (close) shut(name); else open(name, a, i);
        } else { i++; if (!skipText) letter('<'); }
    }
    shut("a");
    endButton();
    flush();
    // Zuerst der eigentliche Inhalt, danach Menüs und Fusszeile
    if (mainFrom > 0 && (size_t)mainFrom < out.blocks.size()) {
        if (mainTo < 0) mainTo = out.blocks.size();
        if (!mainBig()) return;
        std::rotate(out.blocks.begin(), out.blocks.begin() + mainFrom, out.blocks.begin() + mainTo);
        const size_t at = mainTo - mainFrom;
        out.blocks.insert(out.blocks.begin() + at, { 0, 0, -1, 0, W_RULE, 0 });
    }
}
string webUtf8(const char *d, size_t n)
{
    string out;
    out.reserve(n + n / 8 + 16);
    for (size_t i = 0; i < n; ) { const uint32_t c = ::next(d, n, i, true); if (c) put(out, c); }
    return out;
}
void webTokens(const char *d, size_t n, const std::function<bool(WebToken, const string &, const WebPairs &)> &out)
{
    static const char *RAW = " script style noscript iframe textarea title xmp noembed ";
    static const WebPairs NONE;
    auto add = [&](string &s, size_t &i, size_t end) {
        const uint32_t c = d[i] == '&' ? entity(d, end, i) : ::next(d, end, i, false);
        if (c) put(s, c);
    };
    string words, name;
    WebPairs a;
    auto flush = [&]() { const bool ok = words.empty() || out(T_TEXT, words, NONE); words.clear(); return ok; };
    for (size_t i = 0; i < n; ) {
        const char c = d[i] == '<' && i + 1 < n ? d[i + 1] : 0;
        const bool close = c == '/' && i + 2 < n && isalpha((uint8_t)d[i + 2]);
        if (!isalpha((uint8_t)c) && !close && c != '!' && c != '?') { add(words, i, n); continue; }
        if (!flush()) return;
        if (c == '!' || c == '?') {
            const bool real = n - i >= 4 && !memcmp(d + i, "<!--", 4);
            size_t from = i + (real ? 4 : c == '?' ? 1 : 2), at = from;
            if (real && at < n && d[at] == '>') { i = at + 1; continue; }
            while (at < n && !(d[at] == '>' && (!real || (at >= from + 2 && d[at - 1] == '-' && d[at - 2] == '-')))) at++;
            const bool type = !real && c == '!' && n - i > 9 && !strncasecmp(d + i, "<!doctype", 9);
            if (!type && !out(T_COMMENT, string(d + from, (real && at < n ? at - 2 : at) - from), NONE)) return;
            i = std::min(n, at + 1);
            continue;
        }
        i += close ? 2 : 1;
        name.clear();
        a.clear();
        while (i < n && !isspace((uint8_t)d[i]) && d[i] != '>' && d[i] != '/') { if (name.size() < 60) name += d[i]; i++; }
        name = lower(name);
        bool single = false;
        while (i < n && d[i] != '>') {
            if (isspace((uint8_t)d[i]) || d[i] == '/') { single = d[i] == '/'; i++; continue; }
            single = false;
            const size_t from = i++;
            while (i < n && !isspace((uint8_t)d[i]) && d[i] != '=' && d[i] != '>' && d[i] != '/') i++;
            const string key = lower(string(d + from, std::min(i - from, (size_t)200)));
            while (i < n && isspace((uint8_t)d[i])) i++;
            string value;
            if (i < n && d[i] == '=') {
                i++;
                while (i < n && isspace((uint8_t)d[i])) i++;
                size_t v = i, end;
                if (i < n && (d[i] == '"' || d[i] == '\'')) {
                    const char *q = (const char *)memchr(d + i + 1, d[i], n - i - 1);
                    v = i + 1;
                    end = q ? q - d : n;
                    i = q ? end + 1 : n;
                } else {
                    while (i < n && !isspace((uint8_t)d[i]) && d[i] != '>') i++;
                    end = i;
                }
                while (v < end) add(value, v, end);
            }
            if (close || a.size() >= 100) continue;
            bool twice = false;
            for (const auto &x : a) twice |= x.first == key;
            if (!twice) a.push_back({ key, value });
        }
        i = std::min(n, i + 1);
        if (!out(close ? T_CLOSE : single ? T_SINGLE : T_OPEN, name, a)) return;
        if (close || !strstr(RAW, (" " + name + " ").c_str())) continue;
        size_t to = i;                            // bis </name> ist alles Text
        for (;; to++) {
            const char *p = to < n ? (const char *)memchr(d + to, '<', n - to) : nullptr;
            if (!p) { to = n; break; }
            to = p - d;
            if (to + 2 + name.size() <= n && d[to + 1] == '/' && !strncasecmp(d + to + 2, name.c_str(), name.size()) &&
                (to + 2 + name.size() == n || !isalnum((uint8_t)d[to + 2 + name.size()]))) break;
        }
        if (name == "textarea" || name == "title") { while (i < to) add(words, i, to); }
        else if (to > i && !out(T_TEXT, string(d + i, to - i), NONE)) return;
        i = to;
    }
    flush();
}
bool webOld(const char *data, size_t size, const string &type)             // vom Server, sonst aus den ersten Zeilen
{
    string charset = type;
    if (charset.find("charset=") == string::npos) charset = lower(string(data, std::min(size, (size_t)2048)));
    const size_t at = charset.find("charset=");
    charset = at == string::npos ? "" : charset.substr(at + 8, 14);
    while (!charset.empty() && (charset[0] == '"' || charset[0] == '\'')) charset.erase(0, 1);
    return !charset.compare(0, 9, "iso-8859-") || !charset.compare(0, 11, "windows-125") || !charset.compare(0, 8, "us-ascii");
}
void webParse(WebPage &page, const char *data, size_t size, const string &url, const string &type)
{
    page.base = url;
    page.text.reserve(65536);                     // von Anfang an im grossen Speicher
    page.pool.reserve(32768);
    if (size >= 3 && !memcmp(data, "\xEF\xBB\xBF", 3)) { data += 3; size -= 3; }
    const bool old = webOld(data, size, type);
    const bool plain = type.find("html") == string::npos && type.find("xml") == string::npos && !type.empty();
    Parser p(page, data, size, old);
    if (plain) p.plain(); else p.html();
}
