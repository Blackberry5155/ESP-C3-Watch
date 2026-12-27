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
    { "date", &Settings::date },
};
static const struct { const char *name; int Settings::*value; int lo, hi; } NUMBERS[] = {
    { "brightness", &Settings::brightness, 10, 100 }, { "timeout", &Settings::timeout, 10, 300 }, { "goal", &Settings::goal, 1000, 30000 },
    { "face", &Settings::face, 0, FACE_COUNT - 1 }, { "dim", &Settings::dim, 0, 80 },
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

static void setReplies(const String &all)         // getrennt durch Zeilenende (Handy) oder Tabulator (Datei)
{
    settings.replies.clear();
    String one;
    for (unsigned i = 0; i <= all.length(); i++) {
        char c = i < all.length() ? all[i] : '\n';
        if (c != '\n' && c != '\t') { if ((uint8_t)c >= 32) one += c; continue; }
        one.trim();
        if (one.length() > MAX_REPLY) {           // nicht mitten in einem Umlaut abschneiden
            unsigned end = MAX_REPLY;
            while (end && ((uint8_t)one[end] & 0xC0) == 0x80) end--;
            one = one.substring(0, end);
        }
        if (one.length() && settings.replies.size() < MAX_REPLIES) settings.replies.push_back(one);
        one = "";
    }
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
    if (k == "replies") { setReplies(v); return true; }
    if (k == "accent") {                          // Datei von einer Version vor 2.3.0
        settings.hands = settings.rings = PRESETS[constrain((int)v.toInt(), 0, PRESET_COUNT - 1)];
        return true;
    }
    return false;
}
static String colorText(uint32_t c) { char b[8]; snprintf(b, sizeof(b), "%06X", (unsigned)c); return b; }
static String joined(char between)
{
    String all;
    for (const String &r : settings.replies) { if (all.length()) all += between; all += r; }
    return all;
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
    all += "bg=" + settings.bg + "\nreplies=" + joined('\t') + "\n";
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
    return j + ",\"bg\":\"" + settings.bg + "\",\"replies\":" + jsonQuote(joined('\n')) + "}";
}
void settingsReport() { if (state.phoneApp) bleSend(settingsJson()); }
