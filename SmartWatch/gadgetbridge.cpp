// Liest die Zeilen von Gadgetbridge: "setTime(...)" und "GB({...})".
#include <sys/time.h>
#include <mbedtls/base64.h>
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
    String quoted() {                             // Gadgetbridge sendet Latin-1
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
        if (c >= 0xE0) { c = (c & 0x0F) << 12; c |= (*p++ & 0x3F) << 6; c |= (*p++ & 0x3F); }
        else if (c >= 0xC0) { c = (c & 0x1F) << 6; c |= (*p++ & 0x3F); }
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
time_t chatTime = 0;
void chatAppend(Chat &c, const String &text, bool mine)
{
    c.lines.push_back({ text, mine, chatTime ? chatTime : time(nullptr) });
    if (c.lines.size() > 30) c.lines.erase(c.lines.begin());
}
// Gadgetbridge merkt sich die Antwortwege der letzten 16 Mitteilungen und dabei höchstens 32 Aktionen (alle Apps
// zusammen); ältere gehen verloren, ohne dass die Uhr es erfährt. Deshalb hier mitzählen, eher zu vorsichtig.
static uint32_t actionsSeen = 0;
static void countActions(bool reply) { actionsSeen += reply ? 3 : 2; }
int chatWays(Chat &c)
{
    while (!c.ways.empty() && actionsSeen - c.ways.front().at > 32) c.ways.erase(c.ways.begin());
    return c.ways.size();
}
uint32_t chatTakeWay(Chat &c)
{
    if (!chatWays(c)) return 0;
    uint32_t id = c.ways.back().id;
    c.ways.pop_back();
    return id;
}
static uint32_t nextUid = 1;
void chatAdd(int app, const String &name)
{
    for (const Chat &c : state.chats) if (c.app == app && c.name == name) return;
    if (state.chats.size() < MAX_CONTACTS) state.chats.push_back({ nextUid++, app, name, 0, {}, true, 0, {} });
}
// Liefert false, wenn das Handy nur dieselbe Mitteilung noch einmal geschickt hat
static bool chatReceive(int app, uint32_t id, String name, String text, bool canReply)
{
    int p = name.indexOf(" (");                               // "Gruppe (3 Nachrichten): Anna"
    if (p > 0 && isdigit((uint8_t)name[p + 2])) {
        int end = name.indexOf(')', p);
        if (end > 0) name.remove(p, end - p + 1);
    }
    p = name.lastIndexOf(": ");                               // Gruppe: Absender
    if (p > 0) { text = name.substring(p + 2) + ": " + text; name = name.substring(0, p); }

    name.replace('\n', ' ');
    name.trim();

    Chat c = { 0, app, name, id, {}, false, 0, {} };
    for (size_t i = 0; i < state.chats.size(); i++)
        if (state.chats[i].app == app && state.chats[i].name == name) {
            c = state.chats[i];
            state.chats.erase(state.chats.begin() + i);
            break;
        }
    if (!c.uid) c.uid = nextUid++;
    bool repeated = !c.lines.empty() && c.lines.back().text == text && (c.id == id || c.lines.back().mine);
    c.id = id;
    if (canReply) {
        for (size_t i = 0; i < c.ways.size(); i++) if (c.ways[i].id == id) { c.ways.erase(c.ways.begin() + i); break; }
        c.ways.push_back({ id, actionsSeen });
        if (!c.saved) c.saved = contactSave(app, name);        // nur echte Chats, keine Hinweise wie "Backup läuft"
    }
    if (!repeated) { chatAppend(c, text, false); c.unread++; }
    state.chats.insert(state.chats.begin(), c);
    if (state.chats.size() > 20) state.chats[20].lines.clear();     // Verlauf nur für die letzten 20
    if (state.chats.size() > MAX_CONTACTS) state.chats.pop_back();
    return !repeated;
}

void gbSetTime(const std::string &line)
{
    size_t t = line.find("setTime(");
    if (t != std::string::npos) {
        struct timeval tv = { (time_t)strtoul(line.c_str() + t + 8, nullptr, 10), 0 };
        if (tv.tv_sec > 1700000000) settimeofday(&tv, nullptr);
    }
}
static bool isMaps(Fields &f) { return f["src"] == "Maps" || f["src"] == "Google Maps"; }
bool gbIsMessage(const std::string &line)
{
    size_t g = line.find("GB(");
    if (g == std::string::npos) return false;
    Fields f = parseObject(line, g + 3);
    return f["t"] == "notify" && !isMaps(f);
}

void gbHandleLine(const std::string &line)
{
    gbSetTime(line);
    size_t g = line.find("GB(");
    if (g == std::string::npos) return;
    Fields f = parseObject(line, g + 3);
    String type = f["t"];
    uint32_t id = strtoul(f["id"].c_str(), nullptr, 10);
    state.lastType = type;
    state.lastAt = millis();
    Serial.printf("GB: %s\n", type.c_str());

    if (type == "notify") {
        countActions(f["reply"] == "true");
        if (isMaps(f)) {
            state.navText = f["title"]; state.navDistance = f["body"];
            state.navEta = ""; state.navAction = "";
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
        if (chat)
            fresh = chatReceive(app, id, title, f["body"].length() ? f["body"] : String("(Emoji, Bild oder Sprachnachricht)"),
                                f["reply"] == "true");
        uiMessagesChanged();
        if (fresh) uiNewMessage();
    } else if (type == "notify-") {
        removeMessage(id);
        for (Chat &c : state.chats) if (c.id == id) c.unread = 0;      // am Handy gelesen
        uiMessagesChanged();
    } else if (type == "call") {
        uiCall(f["cmd"], f["name"].length() ? f["name"] : f["number"]);
    } else if (type == "nav") {
        Serial.println(line.c_str());
        state.navText = f["instr"]; state.navDistance = f["distance"];
        state.navEta = f["eta"]; state.navAction = f["action"];
        uiNavChanged();
    } else if (type == "musicinfo") {
        state.artist = f["artist"]; state.track = f["track"];
        uiMusicChanged();
    } else if (type == "musicstate") {
        state.playing = f["state"] == "play";
        uiMusicChanged();
    } else if (type == "weather") {
        state.weather = String((int)lround(f["temp"].toFloat() - 273.15f)) + "°C " + f["txt"];
        if (f["loc"].length()) state.weather += ", " + f["loc"];
        uiWeatherChanged();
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
    } else if (type == "find") {
        if (f["n"] == "true") { uiAlert("Hier bin ich!", "Das Handy sucht die Uhr."); vibrate(VIB_ALARM); }
        else vibrate(VIB_STOP);
    }
}
