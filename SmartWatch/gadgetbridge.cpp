// Liest die Zeilen vom Handy (Format wie Gadgetbridge für Bangle.js, erweitert): "setTime(...)" und "GB({...})".
#include <sys/time.h>
#include <mbedtls/base64.h>
#include <algorithm>
#include <string>
#include "app.h"

typedef std::map<std::string, String> Fields;

static bool glyphExists(uint32_t c)
{
    return c == '\n' || (c >= 32 && c < 127) || (c >= 160 && c < 256) || (c >= 0x2013 && c <= 0x2026) || c == 0x20AC;
}

static void addChar(String &out, uint32_t c)      // Unicode -> UTF-8, Unbekanntes (Emojis) weglassen
{
    if (!glyphExists(c)) return;
    if (c < 0x80) out += (char)c;
    else if (c < 0x800) { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
    else { out += (char)(0xE0 | (c >> 12)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
}

struct Reader {
    const std::string &s; size_t i;
    char peek() const { return i < s.size() ? s[i] : 0; }
    void skipSpace() { while (peek() == ' ' || peek() == '\t') i++; }
    uint32_t hex(int digits) {
        uint32_t v = 0;
        while (digits-- && i < s.size()) { char c = s[i++]; v = v * 16 + (isdigit((uint8_t)c) ? c - '0' : (tolower(c) - 'a' + 10)); }
        return v;
    }
    String quoted() {                             // Zeichen über 126 kommen als \\uXXXX
        String out; i++;
        while (i < s.size() && s[i] != '"') {
            uint8_t c = s[i++];
            if (c != '\\') { addChar(out, c); continue; }
            char e = i < s.size() ? s[i++] : 0;
            if (e == 'n') out += '\n';
            else if (e == 'x') addChar(out, hex(2));
            else if (e == 'u') addChar(out, hex(4));
            else if (e == '"' || e == '\\' || e == '/') out += e;
        }
        i++;
        return out;
    }
    String base64() {                             // atob("...")
        i += 5;
        size_t end = s.find('"', i + 1);
        if (peek() != '"' || end == std::string::npos) { i = s.size(); return ""; }
        std::string in = s.substr(i + 1, end - i - 1);
        std::vector<uint8_t> raw(in.size() + 4);
        size_t len = 0;
        String out;
        if (mbedtls_base64_decode(raw.data(), raw.size(), &len, (const uint8_t *)in.data(), in.size()) == 0)
            for (size_t k = 0; k < len; k++) addChar(out, raw[k]);
        i = end + 2;
        return out;
    }
    String value() {
        skipSpace();
        if (peek() == '"') return quoted();
        if (s.compare(i, 5, "atob(") == 0) return base64();
        String out; int depth = 0;                // Zahl, true/false oder verschachteltes Objekt
        while (i < s.size()) {
            char c = s[i];
            if (depth == 0 && (c == ',' || c == '}')) break;
            if (c == '{' || c == '[') depth++;
            if (c == '}' || c == ']') depth--;
            if (c == '"') { quoted(); continue; }
            out += c; i++;
        }
        return out;
    }
};

static Fields parseObject(const std::string &line, size_t start)
{
    Fields f; Reader r{line, start};
    if (r.peek() != '{') return f;
    r.i++;
    while (r.i < line.size() && r.peek() != '}') {
        r.skipSpace();
        std::string key;
        if (r.peek() == '"') key = r.quoted().c_str();
        else while (isalnum((uint8_t)r.peek()) || r.peek() == '_') key += line[r.i++];
        r.skipSpace();
        if (r.peek() != ':') break;
        r.i++;
        f[key] = r.value();
        r.skipSpace();
        if (r.peek() == ',') r.i++;
    }
    return f;
}

String jsonQuote(const String &s)                 // nur ASCII senden, Umlaute als \uXXXX
{
    String out = "\"";
    const uint8_t *p = (const uint8_t *)s.c_str();
    while (*p) {
        uint32_t c = *p++;
        if (c >= 0x80) {                          // UTF-8; abgeschnittene Zeichen nicht über das Ende hinaus lesen
            int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
            c = more ? c & (0x3F >> more) : '?';
            for (; more && (*p & 0xC0) == 0x80; more--) c = c << 6 | (*p++ & 0x3F);
            if (more || c > 0xFFFF) c = '?';
        }
        if (c == '"' || c == '\\') { out += '\\'; out += (char)c; }
        else if (c >= 32 && c < 127) out += (char)c;
        else { char u[8]; snprintf(u, sizeof(u), "\\u%04x", (unsigned)c); out += u; }
    }
    return out + "\"";
}

static void removeMessage(uint32_t id)
{
    for (size_t i = 0; i < state.messages.size(); i++)
        if (state.messages[i].id == id) { state.messages.erase(state.messages.begin() + i); return; }
}

static int chatApp(const String &src)
{
    if (src.startsWith("WhatsApp")) return APP_WHATSAPP;
    if (src == "Signal") return APP_SIGNAL;
    return APP_NONE;
}
static void chatAppend(Chat &c, const String &text, bool mine, uint32_t id = 0, const String &note = "", time_t at = 0)
{
    c.lines.push_back({ text, mine, at ? at : time(nullptr), id, note });
    if (c.lines.size() > 30) c.lines.erase(c.lines.begin());
}
static uint32_t nextUid = 1;
uint32_t newId()
{
    static uint32_t next = esp_random() & 0x3FFFFFFF;    // nach einem Neustart nicht wieder dieselben
    return ++next;
}
void chatAdd(int app, const String &name, bool book)
{
    for (Chat &c : state.chats) if (c.app == app && c.name == name) { c.book = c.book || book; return; }
    if (state.chats.size() < MAX_CONTACTS) state.chats.push_back({ nextUid++, app, name, 0, !book, book, 0, {} });
}
static String sortKey(const String &name)         // Ä wie A, ohne Gross und Klein
{
    static const char *const FROM[] = { "Ä", "ä", "À", "à", "Á", "á", "Â", "â", "Ö", "ö", "Ó", "ó", "Ü", "ü", "É", "é", "È", "è", "Ê", "ê", "Ç", "ç", "Š", "š", "Ž", "ž" };
    static const char TO[] = "aaaaaaaaoooouueeeeeeccsszz";
    String k = name;
    for (int i = 0; i < (int)(sizeof(FROM) / sizeof(*FROM)); i++) { char t[2] = { TO[i], 0 }; k.replace(FROM[i], t); }
    k.toLowerCase();
    return k;
}
char nameLetter(const String &name)
{
    char c = toupper((uint8_t)sortKey(name)[0]);
    return c >= 'A' && c <= 'Z' ? c : '#';
}
void chatSort()
{
    std::vector<std::pair<String, Chat>> rest;
    size_t keep = 0;
    for (size_t i = 0; i < state.chats.size(); i++) {
        Chat &c = state.chats[i];
        if (c.lines.empty()) rest.push_back({ sortKey(c.name), c });
        else if (i != keep++) state.chats[keep - 1] = c;
    }
    std::stable_sort(rest.begin(), rest.end(), [](const std::pair<String, Chat> &a, const std::pair<String, Chat> &b) {
        return strcmp(a.first.c_str(), b.first.c_str()) < 0; });
    state.chats.resize(keep);
    for (auto &r : rest) state.chats.push_back(r.second);
}
void chatSend(uint32_t uid, const String &text)
{
    static const char *const APPS[APP_COUNT] = { "whatsapp", "signal" };
    for (size_t i = 0; i < state.chats.size(); i++) {
        if (state.chats[i].uid != uid) continue;
        Chat c = state.chats[i];
        uint32_t id = newId();
        chatAppend(c, text, true, id, "wird gesendet...");
        bleSend("{\"t\":\"send\",\"id\":" + String(id) + ",\"app\":\"" + APPS[c.app] + "\",\"name\":" + jsonQuote(c.name) + ",\"msg\":" + jsonQuote(text) + "}");
        state.chats.erase(state.chats.begin() + i);
        state.chats.insert(state.chats.begin(), c);
        return;
    }
}
static void chatNote(uint32_t id, const String &note)
{
    for (Chat &c : state.chats) for (ChatLine &l : c.lines) if (l.id == id && l.mine) { l.note = note; uiChatChanged(c.uid); return; }
}
static void addPhoto(uint32_t id, uint32_t line, uint32_t photo)
{
    bool added = false;
    auto add = [&](std::vector<uint32_t> &all) {
        if (!photo || all.size() >= 5 || std::find(all.begin(), all.end(), photo) != all.end()) return;
        all.push_back(photo);
        added = true;
    };
    for (Message &m : state.messages) if (m.id == id && !m.chat) add(m.photos);
    if (line) for (Chat &c : state.chats) for (ChatLine &l : c.lines) if (!l.mine && l.id == line) add(l.photos);
    if (added) uiPhotoAdded(id);
}
// Liefert false, wenn das Handy nur dieselbe Mitteilung noch einmal geschickt hat
static bool chatReceive(int app, uint32_t id, String name, String text, bool canReply, uint32_t line, time_t at)
{
    name.replace('\n', ' ');
    name.trim();

    Chat c = { 0, app, name, id, false, false, 0, {} };
    for (size_t i = 0; i < state.chats.size(); i++)
        if (state.chats[i].app == app && state.chats[i].name == name) {
            c = state.chats[i];
            state.chats.erase(state.chats.begin() + i);
            break;
        }
    if (!c.uid) c.uid = nextUid++;
    bool repeated = !c.lines.empty() && c.lines.back().text == text && (c.id == id || c.lines.back().mine);
    if (line && !c.lines.empty() && !c.lines.back().mine) repeated = false;                         // zwei Fotos haben denselben Text
    for (const ChatLine &l : c.lines) if (line && !l.mine && l.id == line) repeated = true;         // auch nach einer eigenen Antwort nicht wieder ungelesen
    c.id = id;
    if (canReply && !c.saved) c.saved = contactSave(app, name);        // nur echte Chats, keine Hinweise wie "Backup läuft"
    if (!repeated) { chatAppend(c, text, false, line, "", at); c.unread++; }
    state.chats.insert(state.chats.begin(), c);
    if (state.chats.size() > 20) state.chats[20].lines.clear();     // Verlauf nur für die letzten 20
    if (state.chats.size() > MAX_CONTACTS) state.chats.pop_back();
    return !repeated;
}

void gbSetTime(const std::string &line)
{
    size_t t = line.find("setTime(");
    if (t != std::string::npos) {
        state.timeAt = millis();
        struct timeval tv = { (time_t)strtoul(line.c_str() + t + 8, nullptr, 10), 0 };
        time_t before = time(nullptr);
        if (tv.tv_sec > 1700000000) settimeofday(&tv, nullptr);
        if (tv.tv_sec > 1700000000 && before < 1700000000) timersShift(tv.tv_sec - before);
    }
}
static bool isMaps(Fields &f) { return f["src"] == "Maps" || f["src"] == "Google Maps"; }

void gbHandleLine(const std::string &line)
{
    gbSetTime(line);
    size_t g = line.find("GB(");
    if (g == std::string::npos) return;
    Fields f = parseObject(line, g + 3);
    String type = f["t"];
    uint32_t id = strtoul(f["id"].c_str(), nullptr, 10);
    if (type == "vack") { aiAck(id, strtoul(f["o"].c_str(), nullptr, 10)); return; }
    if (type == "contact") { contactsReceive(f["a"].toInt(), f["n"]); return; }
    state.lastAt = millis();
    Serial.printf("GB: %s\n", type.c_str());

    if (type == "notify") {
        if (isMaps(f)) {
            state.navText = f["title"]; state.navDistance = f["body"];
            state.navEta = ""; state.navAction = "";
            state.navOwn = false;
            uiNavChanged();
            return;
        }
        removeMessage(id);
        String title = f["title"].length() ? f["title"] : (f["sender"].length() ? f["sender"] : f["tel"]);
        if (f["subject"].length()) title += " - " + f["subject"];
        int app = chatApp(f["src"]);
        bool fresh = true, chat = app != APP_NONE && title.length() && !title.startsWith("WhatsApp") && title != "Signal";
        state.messages.insert(state.messages.begin(), { id, f["src"], title, f["body"], chat, !chat });
        if (state.messages.size() > 20) state.messages.pop_back();
        time_t at = strtoul(f["when"].c_str(), nullptr, 10);       // von der Uhr verschlafen: die Zeit von damals
        if (at < 1700000000 || at > time(nullptr)) at = 0;
        if (chat)
            fresh = chatReceive(app, id, title, f["body"].length() ? f["body"] : String("(Emoji, Bild oder Sprachnachricht)"),
                                f["reply"] == "true", strtoul(f["at"].c_str(), nullptr, 10), at);
        uiMessagesChanged();
        if (fresh) uiNewMessage();
    } else if (type == "notify-") {
        removeMessage(id);
        for (Chat &c : state.chats) if (c.id == id) c.unread = 0;      // am Handy gelesen
        uiMessagesChanged();
    } else if (type == "call") {
        uiCall(f["cmd"], f["name"].length() ? f["name"] : f["number"]);
    } else if (type == "nav") {
        state.navText = f["instr"]; state.navDistance = f["distance"];
        state.navEta = f["eta"]; state.navAction = f["action"];
        if (f.count("icon")) {
            size_t len = 0;
            const String &i = f["icon"];
            state.hasNavIcon = i.length() && mbedtls_base64_decode(state.navIcon, sizeof(state.navIcon), &len, (const uint8_t *)i.c_str(), i.length()) == 0 &&
                               len == sizeof(state.navIcon);
        }
        state.navOwn = f.count("buzz");
        state.navBuzz = f["buzz"] == "true";
        if (!state.navOwn) routeSet("");              // die App hat neu gestartet oder Google Maps führt
        uiNavChanged();
    } else if (type == "route") {
        routeSet(f["p"]);
    } else if (type == "tile") {
        mapPhoneSays(f["msg"]);
    } else if (type == "dest") {
        navigateReceive(f["s"], f["list"], f["r"].toInt(), f["msg"]);
    } else if (type == "musicinfo") {
        state.artist = f["artist"]; state.track = f["track"];
        uiMusicChanged();
    } else if (type == "musicstate") {
        state.playing = f["state"] == "play";
        uiMusicChanged();
    } else if (type == "file") {
        filePhoneSays(f["msg"]);
    } else if (type == "photo") {
        const uint32_t photo = strtoul(f["p"].c_str(), nullptr, 10);
        if (f.count("msg")) photoPhoneSays(photo, f["msg"]);
        else addPhoto(id, strtoul(f["at"].c_str(), nullptr, 10), photo);
    } else if (type == "weather") {
        state.weather = String((int)lround(f["temp"].toFloat() - 273.15f)) + "°C " + f["txt"];
        if (f["loc"].length()) state.weather += ", " + f["loc"];
        uiWeatherChanged();
    } else if (type == "forecast") {
        state.forecast = f["days"];
        uiToolChanged();
    } else if (type == "events") {
        state.eventsAllowed = f["ok"] != "false";
        state.events = f["list"];
        uiToolChanged();
    } else if (type == "camera") {
        uiCameraDone(f["msg"]);
    } else if (type == "gps") {
        double lat = f["lat"].toDouble(), lon = f["lon"].toDouble();
        if (f["lat"].length() && f["lon"].length() && fabs(lat) <= 85 && fabs(lon) <= 180) {
            state.lat = lat; state.lon = lon;
            state.course = f["course"].length() ? f["course"].toFloat() : -1;
            state.hasPos = true;
            state.posAt = millis();
            uiMapChanged();
        }
        float v = f["speed"].toFloat();           // km/h; ohne Fix fehlt das Feld oder ist NaN
        if (f["speed"].length() && isfinite(v)) {
            state.speed = v;
            state.altitude = f["alt"].toFloat();
            state.gpsAt = millis();
        }
    } else if (type == "is_gps_active") {
        bleSend(String("{\"t\":\"gps_power\",\"status\":") + (state.gpsWanted ? "true" : "false") + "}");
    } else if (type == "hello") {
        state.phoneApp = true;
        state.phoneNav = f.count("nav");
        state.phoneMap = f.count("map");
        stepsReport();
        if (f.count("apps")) appsReport(f["apps"]);              // vor den Einstellungen: darin stehen die Kennungen
        settingsReport();
        lockReport();
        stepDaysReport();
        batteryReport();
        contactsCheck(f["contacts"]);
    } else if (type == "contactsEnd") {
        contactsFinish(f["r"], f["n"].toInt());
    } else if (type == "config") {
        for (auto &field : f) if (field.first != "t") settingsSet(field.first.c_str(), field.second);
        uiSettingsChanged();
    } else if (type == "lock") {
        lockCommand(f["salt"], f["hash"], f.count("hash"), f["lost"]);
    } else if (type == "batteryAck") {
        batteryDrop(strtoul(f["at"].c_str(), nullptr, 10));
    } else if (type == "images") {
        backgroundKeep(f["keep"]);
    } else if (type == "sent") {
        chatNote(id, f["msg"]);
    } else if (type == "ai") {
        aiResult(id, f["s"], f["q"], f["a"]);
    } else if (type == "update") {
        uiUpdateOffer(f["v"]);
    } else if (type == "find") {
        if (f["n"] == "true") { uiAlert("Hier bin ich!", "Das Handy sucht die Uhr."); vibrate(VIB_ALARM); }
        else vibrate(VIB_STOP);
    }
}
