// Einstellungen als Textdatei /smartwatch.cfg auf der SD-Karte. Die Handy-App benutzt dieselben Namen und Werte.
#include <SD_MMC.h>
#include "app.h"

Settings settings;
static const char *FILE_NAME = "/smartwatch.cfg", *TEMP_NAME = "/smartwatch.neu";
static const size_t MAX_REPLIES = 8, MAX_REPLY = 160;              // Bytes

static const struct { const char *name; bool Settings::*value; } FLAGS[] = {
    { "hour24", &Settings::hour24 }, { "mph", &Settings::mph }, { "saver", &Settings::saver }, { "wifi", &Settings::wifi },
    { "popup", &Settings::popup }, { "vibration", &Settings::vibration }, { "seconds", &Settings::seconds }, { "digital", &Settings::digital },
    { "steps", &Settings::steps }, { "weather", &Settings::weather }, { "battery", &Settings::battery }, { "messages", &Settings::messages },
    { "date", &Settings::date }, { "quiet", &Settings::quiet }, { "lockWake", &Settings::lockWake }, { "mapTurn", &Settings::mapTurn },
};
static const struct { const char *name; int Settings::*value; int lo, hi; } NUMBERS[] = {
    { "brightness", &Settings::brightness, 10, 100 }, { "timeout", &Settings::timeout, 10, 300 }, { "goal", &Settings::goal, 1000, 30000 },
    { "face", &Settings::face, 0, FACE_COUNT - 1 }, { "dim", &Settings::dim, 0, 80 },
    { "quietFrom", &Settings::quietFrom, 0, 1439 }, { "quietTo", &Settings::quietTo, 0, 1439 }, { "custom", &Settings::custom, 0, (int)MAX_FACES - 1 },
    { "volume", &Settings::volume, 0, 100 }, { "mapLook", &Settings::mapLook, 0, 2 },
};
static const struct { const char *name; uint32_t Settings::*value; } COLORS[] = {
    { "hands", &Settings::hands }, { "rings", &Settings::rings }, { "text", &Settings::text },
};

bool sdMount()
{
    static bool mounted = false;
    if (mounted) return true;
    pinMode(17, OUTPUT);
    digitalWrite(17, HIGH);                       // Karte im SD-Modus halten
    SD_MMC.setPins(2 /*CLK*/, 1 /*CMD*/, 3 /*D0*/);
    mounted = SD_MMC.begin("/sdcard", true);
    return mounted;
}

// Listen: getrennt durch Zeilenende (Handy) oder Tabulator (Datei)
static std::vector<String> split(const String &all, size_t most, size_t longest = MAX_REPLY)
{
    std::vector<String> parts;
    String one;
    for (unsigned i = 0; i <= all.length(); i++) {
        char c = i < all.length() ? all[i] : '\n';
        if (c != '\n' && c != '\t') { if ((uint8_t)c >= 32) one += c; continue; }
        one.trim();
        if (one.length() > longest) {             // nicht mitten in einem Umlaut abschneiden
            unsigned end = longest;
            while (end && ((uint8_t)one[end] & 0xC0) == 0x80) end--;
            one = one.substring(0, end);
        }
        if (one.length() && parts.size() < most) parts.push_back(one);
        one = "";
    }
    return parts;
}
static void setApps(const String &all)
{
    settings.apps.clear();
    auto add = [](const String &id) {
        for (const String &a : settings.apps) if (a == id) return;
        for (const char *known : APP_IDS) if (id == known) { settings.apps.push_back(id); return; }
    };
    for (const String &id : split(all, 100)) add(id);
    add("more");
    add("settings");
}
static void setAlarms(const String &all)          // "Minuten seit Mitternacht:Tage:ein"
{
    settings.alarms.clear();
    for (const String &one : split(all, MAX_ALARMS)) {
        int minutes, days, on;
        if (sscanf(one.c_str(), "%d:%d:%d", &minutes, &days, &on) == 3 && minutes >= 0 && minutes < 24 * 60 && days >= 0 && days < 128)
            settings.alarms.push_back({ minutes, days, on != 0 });
    }
}
static void setNotes(const String &all)           // "0Text" oder "1Text", 1 = erledigt
{
    settings.notes.clear();
    for (const String &one : split(all, MAX_NOTES))
        if (one.length() > 1 && (one[0] == '0' || one[0] == '1')) settings.notes.push_back({ one[0] == '1', one.substring(1) });
}
static void setTimers(const String &all)         // "Sekunden:Name"
{
    settings.timers.clear();
    for (const String &one : split(all, MAX_TIMERS)) {
        int colon = one.indexOf(':'), seconds = one.toInt();
        if (colon > 0 && seconds > 0 && seconds < 24 * 3600) settings.timers.push_back({ seconds, one.substring(colon + 1) });
    }
}
static void setRunning(const String &all)         // "Ende:Rest:Name", nur in der Datei
{
    settings.running.clear();
    for (const String &one : split(all, MAX_TIMERS)) {
        long end; int left, used = 0;
        if (sscanf(one.c_str(), "%ld:%d:%n", &end, &left, &used) == 2 && used) settings.running.push_back({ (time_t)end, left, one.substring(used) });
    }
}
bool quietTime()
{
    time_t now = time(nullptr);
    if (!settings.quiet || now < 1700000000) return false;
    struct tm c;
    localtime_r(&now, &c);
    int minute = c.tm_hour * 60 + c.tm_min, from = settings.quietFrom, to = settings.quietTo;
    return from <= to ? minute >= from && minute < to : minute >= from || minute < to;
}
bool settingsSet(const String &k, const String &v)
{
    for (auto &f : FLAGS) if (k == f.name) { settings.*f.value = v == "true" || v.toInt(); return true; }
    for (auto &n : NUMBERS) if (k == n.name) { settings.*n.value = constrain((int)v.toInt(), n.lo, n.hi); return true; }
    for (auto &c : COLORS) if (k == c.name) {
        char *end;
        uint32_t color = strtoul(v.c_str(), &end, 16);
        if (v.length() != 6 || *end) return false;
        settings.*c.value = color;
        return true;
    }
    if (k == "bg") {
        if (v.length() && !backgroundId(v)) return false;
        settings.bg = v;
        return true;
    }
    if (k == "replies") { settings.replies = split(v, MAX_REPLIES); return true; }
    if (k == "apps") { setApps(v); return true; }
    if (k == "alarms") { setAlarms(v); return true; }
    if (k == "notes") { setNotes(v); return true; }
    if (k == "timers") { setTimers(v); return true; }
    if (k == "running") { setRunning(v); return true; }
    if (k == "faces") { settings.faces = split(v, MAX_FACES, MAX_FACE); return true; }
    if (k == "accent") {                          // Datei von einer Version vor 2.3.0
        settings.hands = settings.rings = PRESETS[constrain((int)v.toInt(), 0, PRESET_COUNT - 1)];
        return true;
    }
    return false;
}
static String colorText(uint32_t c) { char b[8]; snprintf(b, sizeof(b), "%06X", (unsigned)c); return b; }
static String joined(const std::vector<String> &parts, char between)
{
    String all;
    for (const String &p : parts) { if (all.length()) all += between; all += p; }
    return all;
}
static std::vector<String> alarmLines()
{
    std::vector<String> l;
    for (const Alarm &a : settings.alarms) l.push_back(String(a.minutes) + ":" + String(a.days) + ":" + (a.on ? "1" : "0"));
    return l;
}
static std::vector<String> noteLines()
{
    std::vector<String> l;
    for (const Note &n : settings.notes) l.push_back((n.done ? "1" : "0") + n.text);
    return l;
}
static std::vector<String> timerLines()
{
    std::vector<String> l;
    for (const Timer &t : settings.timers) l.push_back(String(t.seconds) + ":" + t.name);
    return l;
}
static std::vector<String> runningLines()
{
    std::vector<String> l;
    for (const Running &r : settings.running) l.push_back(String((long)r.end) + ":" + String(r.left) + ":" + r.name);
    return l;
}

void settingsLoad()
{
    if (!sdMount()) return;
    if (!SD_MMC.exists(FILE_NAME)) SD_MMC.rename(TEMP_NAME, FILE_NAME);        // beim Speichern ging der Strom aus
    File f = SD_MMC.open(FILE_NAME);
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n');
        int eq = l.indexOf('=');
        if (eq > 0) settingsSet(l.substring(0, eq), l.substring(eq + 1));
    }
    f.close();
}

bool settingsSave()
{
    if (!sdMount()) return false;
    String all;
    for (auto &f : FLAGS) all += String(f.name) + "=" + (settings.*f.value ? "1\n" : "0\n");
    for (auto &n : NUMBERS) all += String(n.name) + "=" + String(settings.*n.value) + "\n";
    for (auto &c : COLORS) all += String(c.name) + "=" + colorText(settings.*c.value) + "\n";
    all += "bg=" + settings.bg + "\nreplies=" + joined(settings.replies, '\t') + "\napps=" + joined(settings.apps, '\t') +
           "\nalarms=" + joined(alarmLines(), '\t') + "\nnotes=" + joined(noteLines(), '\t') +
           "\ntimers=" + joined(timerLines(), '\t') + "\nrunning=" + joined(runningLines(), '\t') + "\nfaces=" + joined(settings.faces, '\t') + "\n";
    File f = SD_MMC.open(TEMP_NAME, FILE_WRITE);
    if (!f) return false;
    bool ok = f.write((const uint8_t *)all.c_str(), all.length()) == all.length();
    f.close();
    if (!ok) return false;
    SD_MMC.remove(FILE_NAME);
    return SD_MMC.rename(TEMP_NAME, FILE_NAME);
}

String settingsJson()
{
    String j = "{\"t\":\"config\"";
    for (auto &f : FLAGS) j += String(",\"") + f.name + "\":" + (settings.*f.value ? "true" : "false");
    for (auto &n : NUMBERS) j += String(",\"") + n.name + "\":" + String(settings.*n.value);
    for (auto &c : COLORS) j += String(",\"") + c.name + "\":\"" + colorText(settings.*c.value) + "\"";
    return j + ",\"bg\":\"" + settings.bg + "\",\"replies\":" + jsonQuote(joined(settings.replies, '\n')) + ",\"apps\":" + jsonQuote(joined(settings.apps, '\n')) +
           ",\"alarms\":" + jsonQuote(joined(alarmLines(), '\n')) + ",\"notes\":" + jsonQuote(joined(noteLines(), '\n')) +
           ",\"timers\":" + jsonQuote(joined(timerLines(), '\n')) + ",\"faces\":" + jsonQuote(joined(settings.faces, '\n')) + "}";
}
void settingsReport() { if (state.phoneApp) bleSend(settingsJson()); }
