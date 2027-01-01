// Kacheln für die Karte holen: von der SD-Karte (/karten), über WLAN oder vom Handy. Gemalt wird in mapdraw.cpp.
// Zwei eigene Tasks, damit Bluetooth, Bedienung und Karte beim Laden nicht stocken.
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <SD_MMC.h>
#include <atomic>
#include <esp_heap_caps.h>
#include <freertos/idf_additions.h>
#include "lvgl_v8_port.h"
#include "map.h"

static const size_t MAX_PNG = 300 * 1024;
static volatile bool loading = false, online = false;
static TaskHandle_t drawTask, loadTask;
static NetworkClientSecure tls;
static HTTPClient http;
static uint32_t retryAt = 0;

bool mapLoading() { return loading; }
bool mapOffline() { return !online; }
void mapHurry() { if (drawTask) xTaskNotifyGive(drawTask); }
static void hangUp() { if (online) { tls.stop(); online = false; } }          // gibt auch rund 45 KB frei
static bool mayLoad()                             // mit gesperrter Anzeige: Dazwischen darf das WLAN nicht ausgehen
{
    lvgl_port_lock(-1);
    const bool ok = netConnected();
    if (ok) online = true;
    lvgl_port_unlock();
    return ok;
}
unsigned mapStackFree() { return loadTask ? min(uxTaskGetStackHighWaterMark(loadTask), uxTaskGetStackHighWaterMark(drawTask)) : 0; }

// ---------- SD-Karte ----------
static String tilePath(const Tile &t) { return "/karten/" + String(t.z) + "/" + String(t.x) + "/" + String(t.y) + ".png"; }
static Tile misses[32];                           // liegt nicht auf der Karte: nicht dauernd nachsehen
static int missAt = 0;
static bool missing(const Tile &t) { for (const Tile &m : misses) if (m == t) return true; return false; }
static void forget(const Tile &t) { for (Tile &m : misses) if (m == t) m = Tile(); }
static void miss(const Tile &t) { misses[missAt] = t; missAt = (missAt + 1) % 32; }
static bool fromCard(const Tile &t)
{
    if (missing(t)) return false;
    File f;
    const String path = tilePath(t);
    if (sdMount() && SD_MMC.exists(path)) f = SD_MMC.open(path);
    const size_t length = f ? f.size() : 0;
    bool ok = false;
    if (length && length <= MAX_PNG) {
        uint8_t *buf = (uint8_t *)ps_malloc(length);
        ok = buf && f.read(buf, length) == length && mapStore(buf, length, t);
        free(buf);
    }
    if (f) f.close();
    if (!ok) miss(t);
    return ok;
}
static void toCard(const uint8_t *data, size_t len, const Tile &t)
{
    forget(t);
    if (!sdMount()) return;
    SD_MMC.mkdir("/karten");
    SD_MMC.mkdir("/karten/" + String(t.z));
    SD_MMC.mkdir("/karten/" + String(t.z) + "/" + String(t.x));
    String path = tilePath(t), temp = path + ".neu";             // erst fertig geschrieben gilt die Kachel
    File f = SD_MMC.open(temp, FILE_WRITE);
    if (!f) return;
    bool ok = f.write(data, len) == len;
    f.close();
    SD_MMC.remove(path);
    if (!ok || !SD_MMC.rename(temp, path)) SD_MMC.remove(temp);
}
// ---------- WLAN ----------
static bool download(const Tile &t)
{
    String url = "https://tile.openstreetmap.org/" + String(t.z) + "/" + String(t.x) + "/" + String(t.y) + ".png";
    http.setReuse(true);
    http.setConnectTimeout(8000);
    http.setTimeout(8000);
    http.setUserAgent("DIY-ESP32-SmartWatch/1.0");
    if (!http.begin(tls, url)) return false;
    int code = http.GET(), len = http.getSize();
    bool ok = false;
    if (code == 200 && len > 0 && len <= (int)MAX_PNG) {
        uint8_t *buf = (uint8_t *)ps_malloc(len);
        int got = 0;
        uint32_t start = millis();
        while (buf && got < len && millis() - start < 10000) {   // TLS liefert die Daten in Stücken
            int n = tls.available() ? tls.read(buf + got, len - got) : 0;
            if (n > 0) got += n;
            else if (!tls.connected()) break;
            else delay(5);
        }
        if (got < len) { Serial.printf("Karte: nur %d von %d Bytes\n", got, len); tls.stop(); }
        else if (mapStore(buf, len, t)) {
            toCard(buf, len, t);
            ok = true;
        }
        free(buf);
    }
    if (!ok) Serial.printf("Karte: HTTP %d, %d Bytes\n", code, len);
    http.end();
    return ok;
}

// ---------- Handy ----------
// Die Uhr bittet um höchstens ASK Kacheln: {"t":"tile","l":"z/x/y z/x/y"}. Sie kommen auf dem Weg der Fotos (photo.cpp).
// Geht es nicht, schickt das Handy {"t":"tile","msg":"Grund"}. Eine neue Bitte ersetzt die alte
static const int ASK = 4;
static const uint32_t PATIENCE = 40000;
static Tile asked[ASK];                           // nur loadStep() benutzt sie
static uint32_t askedAt = 0;
static std::atomic<uint32_t> phoneRetryAt{ 0 };
static std::atomic<bool> phoneFailed{ false };
static String trouble;
static MapSource source = MAP_IDLE;
static struct { uint8_t *data = nullptr; size_t length; Tile tile; } parcel;
static std::atomic<bool> delivered{ false };      // parcel gehört loadStep(), sonst mapArrived()

MapSource mapSource() { return source; }
const String &mapTrouble() { return trouble; }
bool mapArrived(uint8_t *data, size_t length, int z, int x, int y)
{
    if (delivered) return false;
    parcel.data = data;
    parcel.length = length;
    parcel.tile.z = z; parcel.tile.x = x; parcel.tile.y = y;
    delivered = true;
    return true;
}
void mapPhoneSays(const String &text) { trouble = text; phoneFailed = true; }
static bool due(uint32_t at) { return !at || (int32_t)(millis() - at) >= 0; }
bool mapByPhone() { return bleConnected() && state.phoneMap && due(phoneRetryAt); }
static bool waiting()
{
    for (const Tile &a : asked) if (a.z >= 0) return true;
    return false;
}
static void askPhone(const Tile *need, int needs)
{
    String list;
    for (int i = 0; i < ASK; i++) {
        asked[i] = i < needs ? need[i] : Tile();
        if (i < needs) list += String(i ? " " : "") + String(need[i].z) + "/" + String(need[i].x) + "/" + String(need[i].y);
    }
    askedAt = millis();
    bleSend("{\"t\":\"tile\",\"l\":\"" + list + "\"}");
}
static void say(MapSource now)
{
    if (source == now) return;
    lvgl_port_lock(-1);
    source = now;
    uiMapChanged();
    lvgl_port_unlock();
}

int mapLoadStep()                                 // so viele ms warten bis zum nächsten Mal
{
    static uint32_t lastLoad = 0, seenAt = 0;
    if (delivered) {
        if (mapStore(parcel.data, parcel.length, parcel.tile)) toCard(parcel.data, parcel.length, parcel.tile);
        free(parcel.data);
        for (Tile &a : asked) if (a == parcel.tile) a = Tile();
        askedAt = millis();
        phoneRetryAt = 0;
        lvgl_port_lock(-1);
        trouble = "";
        lvgl_port_unlock();
        delivered = false;
        mapHurry();
    }
    lvgl_port_lock(-1);
    const bool visible = uiMapVisible() && state.hasPos, phone = mapByPhone();
    lvgl_port_unlock();
    if (!visible) {
        loading = false;
        source = MAP_IDLE;
        hangUp();
        if (seenAt && millis() - seenAt > 60000) {          // rund 2 MB, die zum Beispiel der Browser brauchen kann
            seenAt = 0;
            mapEmpty();
            for (Tile &m : misses) m = Tile();
        }
        return 200;
    }
    seenAt = millis() | 1;
    if (netLeaving()) hangUp();
    Tile need[MAX_NEED];
    const int needs = mapNeed(need);
    if (!needs) {
        loading = false;
        say(MAP_IDLE);
        if (millis() - lastLoad > 5000) hangUp();
        return 100;
    }
    for (int i = 0; i < needs; i++) if (!missing(need[i])) {
        if (fromCard(need[i])) mapHurry();
        return 1;
    }
    if (phoneFailed) {
        phoneFailed = false;
        for (Tile &a : asked) a = Tile();
        phoneRetryAt = (millis() + 15000) | 1;
        return 1;
    }
    if (waiting()) {
        bool useful = false;
        for (const Tile &a : asked) for (int i = 0; i < needs; i++) useful |= a.z >= 0 && a == need[i];
        if (photoBusy()) askedAt = millis();                 // es kommt gerade etwas
        if (!phone || millis() - askedAt > PATIENCE) {
            for (Tile &a : asked) a = Tile();
            if (phone) phoneRetryAt = (millis() + 15000) | 1;
        } else if (!useful && millis() - askedAt > 700) askPhone(need, needs);         // die Karte wurde weitergeschoben
    }
    const bool wifi = netConnected() && aiPhase() != AI_WAITING && due(retryAt);
    loading = wifi || phone;
    say(wifi ? MAP_WIFI : phone ? MAP_PHONE : MAP_STUCK);
    if (wifi && mayLoad()) {
        static unsigned skip = 0;                            // eine Kachel, die es nicht gibt, hält die andern nicht auf
        if (download(need[skip % needs])) mapHurry();
        else { skip++; retryAt = (millis() + 10000) | 1; }   // inzwischen das Handy fragen
        lastLoad = millis();
        return 1;
    }
    if (phone && !waiting()) askPhone(need, needs);
    return 100;
}

void mapBegin()
{
    if (!mapDrawBegin()) return;
    tls.useBuiltinCACertBundle();
    // Malen schreibt nie in den Flash, darum darf sein Stapel im PSRAM liegen
    xTaskCreateWithCaps([](void *) { for (;;) ulTaskNotifyTake(pdTRUE, max((TickType_t)1, (TickType_t)pdMS_TO_TICKS(mapStep()))); }, "karte", 8 * 1024, nullptr, 1, &drawTask, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    xTaskCreate([](void *) { for (;;) delay(mapLoadStep()); }, "kacheln", 12 * 1024, nullptr, 1, &loadTask);
}
