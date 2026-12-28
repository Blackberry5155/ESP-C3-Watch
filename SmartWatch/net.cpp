// WLAN, Uhrzeit per NTP und Dateiübertragung SD-Karte <-> Handy über eine Webseite.
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <FS.h>
#include <esp_heap_caps.h>
#include <mbedtls/platform.h>
#include <atomic>
#include "app.h"

static Preferences prefs;
static WebServer server(80);
static bool serving = false, hotspot = false, routes = false;
static bool uploadAllowed = false;
static String password, uploadToken;            // für jede Sitzung neu
static File upload;
static bool uploadOk = false;

// Eine verschlüsselte Verbindung braucht rund 45 KB, davon zweimal 17 KB am Stück. Die fertige Bibliothek nimmt sie nur aus
// dem internen Speicher, und dort ist neben Bluetooth, WLAN und Anzeige kein so grosses Stück mehr frei. Darum aus dem PSRAM.
static void *tlsAlloc(size_t count, size_t size)
{
    void *p = nullptr;
    if (count * size <= 256) p = heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);     // Rechenzahlen: schnell
    if (!p) p = heap_caps_calloc(count, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : heap_caps_calloc(count, size, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
}
void netBegin()                                   // eingeschaltet wird erst bei Bedarf, siehe wifiFor() in ui.cpp
{
    mbedtls_platform_set_calloc_free(tlsAlloc, heap_caps_free);
    prefs.begin("wifi");
}

static std::atomic<bool> enabled{ false }, leaving{ false };
bool netOn() { return enabled; }
bool netLeaving() { return leaving; }
// Mit dem WLAN verschwindet auch seine Schnittstelle. Eine offene Verbindung mit ungelesenen Daten zeigt danach ins Leere,
// und die Uhr startet neu, sobald jemand sie schliesst. Darum zuerst alle schliessen. Nur mit gesperrter Anzeige aufrufen
void netEnable(bool on, bool force)
{
    leaving = enabled && !on;
    if (on == enabled) return;
    if (!on) {
        filesStop();
        const bool web = webOffline(), map = mapOffline();
        if (!(web && map) && !force) return;
        WiFi.disconnect(true);
        WiFi.mode(WIFI_OFF);
        enabled = leaving = false;
        return;
    }
    enabled = true;
    WiFi.mode(WIFI_STA);
    String ssid = prefs.getString("ssid"), pass = prefs.getString("pass");
    if (ssid.length()) WiFi.begin(ssid.c_str(), pass.c_str());
    configTzTime("CET-1CEST,M3.5.0,M10.5.0/3", "ch.pool.ntp.org", "pool.ntp.org");
}

void netScan()
{
    if (!enabled) { enabled = true; WiFi.mode(WIFI_STA); }     // ohne zu verbinden, das störte die Suche
    if (WiFi.status() != WL_CONNECTED) WiFi.disconnect();   // laufender Verbindungsversuch blockiert die Suche
    WiFi.scanDelete(); 
    WiFi.scanNetworks(true);
}

int netScanResult(std::vector<String> &names)
{
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return -1;
    names.clear();
    for (int i = 0; i < n && names.size() < 15; i++) {
        String s = WiFi.SSID(i);
        bool known = s.isEmpty();
        for (auto &x : names) known |= (x == s);
        if (!known) names.push_back(s);
    }
    return names.size();
}

void netConnect(const String &ssid, const String &pass)
{
    prefs.putString("ssid", ssid);
    prefs.putString("pass", pass);
    WiFi.disconnect();
    WiFi.begin(ssid.c_str(), pass.c_str());
}

bool netKnown() { return prefs.getString("ssid").length(); }
bool netConnected() { return !leaving && WiFi.status() == WL_CONNECTED; }

String netStatus()
{
    if (WiFi.status() == WL_CONNECTED) return WiFi.SSID() + "  " + WiFi.localIP().toString();
    return "nicht verbunden";
}

static bool authorized()
{
    if (server.authenticate("uhr", password.c_str())) return true;
    server.requestAuthentication(DIGEST_AUTH, "SmartWatch");         // das Passwort geht nicht im Klartext über das Netz
    return false;
}

static String randomText(int length)              // ohne Zeichen, die man verwechselt
{
    static const char CHARS[] = "abcdefghjkmnpqrstuvwxyz23456789";      // 31 Zeichen
    String s;
    while ((int)s.length() < length) { uint32_t i = esp_random() & 31; if (i < 31) s += CHARS[i]; }
    return s;
}

static String safePath(String p)
{
    if (!p.startsWith("/")) p = "/" + p;
    return p.indexOf("..") >= 0 ? String("/") : p;
}

static String escapeHtml(String s)
{
    s.replace("&", "&amp;"); s.replace("<", "&lt;"); s.replace(">", "&gt;"); s.replace("\"", "&quot;"); s.replace("'", "&#39;");
    return s;
}

static String encodeUrl(const String &s)
{
    String out;
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = s[i];
        if (isalnum(c) || strchr("/-_.~", c)) out += (char)c;
        else { char h[4]; snprintf(h, sizeof(h), "%%%02X", c); out += h; }
    }
    return out;
}

static void handleList()
{
    if (!authorized()) return;
    String dir = safePath(server.hasArg("d") ? server.arg("d") : "/");
    String html = "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
                  "<style>body{font:18px sans-serif;margin:16px}li{margin:10px 0}</style><h2>SD-Karte " + escapeHtml(dir) + "</h2>"
                  "<form method=post action='/up?d=" + encodeUrl(dir) + "&t=" + uploadToken + "' enctype=multipart/form-data>"
                  "<input type=file name=f><button>Zur Uhr senden</button></form><ul>";
    if (dir != "/") html += "<li><a href='/?d=/'>Zurück zum Anfang</a>";
    File root = SD_MMC.open(dir);
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
        String path = f.path(), name = escapeHtml(f.name());
        if (f.isDirectory()) html += "<li><a href='/?d=" + encodeUrl(path) + "'>" + name + "/</a>";
        else html += "<li><a href='/get?f=" + encodeUrl(path) + "'>" + name + "</a> (" + String((uint32_t)(f.size() / 1024)) + " KB)";
    }
    server.send(200, "text/html; charset=utf-8", html + "</ul>");
}

static void handleGet()
{
    if (!authorized()) return;
    File f = SD_MMC.open(safePath(server.arg("f")));
    if (!f || f.isDirectory()) { server.send(404, "text/plain", "Nicht gefunden"); return; }
    server.sendHeader("Content-Disposition", "attachment; filename=\"" + String(f.name()) + "\"");
    server.streamFile(f, "application/octet-stream");
}

static void handleUploadData()
{
    HTTPUpload &u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        uploadOk = false;
        uploadAllowed = server.authenticate("uhr", password.c_str()) && server.arg("t") == uploadToken;     // t: keine fremde Webseite
        if (!uploadAllowed) return;
        String dir = safePath(server.arg("d"));
        if (!dir.endsWith("/")) dir += "/";
        upload = SD_MMC.open(safePath(dir + u.filename), FILE_WRITE);
        uploadOk = (bool)upload;
    } else if (u.status == UPLOAD_FILE_WRITE && upload) {
        if (upload.write(u.buf, u.currentSize) != u.currentSize) uploadOk = false;
    } else if ((u.status == UPLOAD_FILE_END || u.status == UPLOAD_FILE_ABORTED) && upload) {
        upload.close();
    }
}

static void handleUploadDone()
{
    bool checked = uploadAllowed;                 // am Anfang geprüft; nach langer Übertragung wäre die Anmeldung abgelaufen
    uploadAllowed = false;
    if (!checked && !authorized()) return;
    if (server.arg("t") != uploadToken) { server.send(403, "text/plain", "Seite neu laden"); return; }
    server.send(200, "text/html; charset=utf-8",
                String("<meta charset=utf-8>") + (uploadOk ? "Gespeichert." : "Fehler beim Speichern.") + " <a href='/'>Zurück</a>");
}

String filesStart(bool useHotspot)
{
    filesStop();
    if (!sdMount()) return "Keine SD-Karte gefunden.";

    password = randomText(10);
    uploadToken = randomText(20);
    String address;
    if (useHotspot) {
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAP("SmartWatch", password.c_str());
        address = "1. Handy mit WLAN \"SmartWatch\" verbinden\n    Passwort: " + password +
                  "\n2. Browser: http://" + WiFi.softAPIP().toString();
    } else {
        if (WiFi.status() != WL_CONNECTED) { return "Zuerst mit einem WLAN verbinden oder den Hotspot nutzen."; }
        address = "Browser im selben WLAN:\nhttp://" + WiFi.localIP().toString();
    }
    if (!routes) {
        server.on("/", HTTP_GET, handleList);
        server.on("/get", HTTP_GET, handleGet);
        server.on("/up", HTTP_POST, handleUploadDone, handleUploadData);
        routes = true;
    }
    server.begin();
    serving = true;
    hotspot = useHotspot;
    return address + "\n\nAnmeldung: uhr / " + password;
}

void filesStop()
{
    if (!serving) return;
    server.stop();
    if (hotspot) { WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); }
    serving = false;
}

bool filesActive() { return serving; }

void netPoll() { if (serving) server.handleClient(); }
