// Karte für die Navigationsseite: OpenStreetMap-Kacheln, von der SD-Karte (/karten) oder über WLAN.
// Läuft in einem eigenen Task, damit Bluetooth und Bedienung beim Laden nicht stocken.
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <SD_MMC.h>
#include <math.h>
#include "lvgl_v8_port.h"
// PNG-Dekoder aus LVGL (C, der dortige Header deklariert ihn für C++ falsch)
extern "C" unsigned lodepng_decode32(unsigned char **out, unsigned *w, unsigned *h, const unsigned char *in, size_t insize);
#include "app.h"

static const int TILE = 256;
static const size_t MAX_PNG = 300 * 1024;
struct Slot { int z = -1, x = 0, y = 0; lv_color_t *px = nullptr; uint32_t used = 0; };
static Slot slots[12];                            // sichtbar sind höchstens 9
static lv_color_t *frame[2];
static lv_img_dsc_t img[2];
static lv_obj_t *target;
static volatile bool shown = false, loading = false, online = false;
static TaskHandle_t task;
static NetworkClientSecure tls;
static HTTPClient http;
static uint32_t useCounter = 0, retryAt = 0;

static volatile bool routeNew = false;
void mapRouteChanged() { routeNew = true; }
bool mapShown() { return shown; }
bool mapLoading() { return loading; }
bool mapOffline() { return !online; }
static void hangUp() { if (online) { tls.stop(); online = false; } }          // gibt auch rund 45 KB frei
static bool mayLoad()                             // mit gesperrter Anzeige: Dazwischen darf das WLAN nicht ausgehen
{
    lvgl_port_lock(-1);
    const bool ok = netConnected();
    if (ok) online = true;
    lvgl_port_unlock();
    return ok;
}
unsigned mapStackFree() { return task ? uxTaskGetStackHighWaterMark(task) : 0; }

static String tilePath(int z, int x, int y) { return "/karten/" + String(z) + "/" + String(x) + "/" + String(y) + ".png"; }

static Slot *findSlot(int z, int x, int y)
{
    for (Slot &s : slots) if (s.z == z && s.x == x && s.y == y) { s.used = ++useCounter; return &s; }
    return nullptr;
}
static Slot *decode(const uint8_t *png, size_t len, int z, int x, int y)
{
    if (len < 24 || memcmp(png, "\x89PNG\r\n\x1a\n", 8)) return nullptr;
    auto be32 = [&](int i) { return (uint32_t)png[i] << 24 | png[i + 1] << 16 | png[i + 2] << 8 | png[i + 3]; };
    if (be32(16) != TILE || be32(20) != TILE) return nullptr;
    unsigned char *rgba = nullptr; unsigned w = 0, h = 0;
    unsigned error = lodepng_decode32(&rgba, &w, &h, png, len);
    if (error || !rgba) { Serial.printf("Karte: PNG-Fehler %u\n", error); if (rgba) lv_mem_free(rgba); return nullptr; }
    Slot *s = &slots[0];
    for (Slot &c : slots) if (c.used < s->used) s = &c;          // am längsten unbenutzt
    if (!s->px) s->px = (lv_color_t *)ps_malloc(TILE * TILE * sizeof(lv_color_t));
    if (s->px) {
        for (int i = 0; i < TILE * TILE; i++) s->px[i] = lv_color_make(rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2]);
        s->z = z; s->x = x; s->y = y; s->used = ++useCounter;
    }
    lv_mem_free(rgba);
    return s->px ? s : nullptr;
}
static Slot *fromCard(int z, int x, int y)
{
    if (!sdMount()) return nullptr;
    String path = tilePath(z, x, y);
    if (!SD_MMC.exists(path)) return nullptr;
    File f = SD_MMC.open(path);
    size_t len = f ? f.size() : 0;
    Slot *s = nullptr;
    if (len && len <= MAX_PNG) {
        uint8_t *buf = (uint8_t *)ps_malloc(len);
        if (buf && f.read(buf, len) == len) s = decode(buf, len, z, x, y);
        free(buf);
    }
    f.close();
    return s;
}
static void toCard(const uint8_t *data, size_t len, int z, int x, int y)
{
    if (!sdMount()) return;
    SD_MMC.mkdir("/karten");
    SD_MMC.mkdir("/karten/" + String(z));
    SD_MMC.mkdir("/karten/" + String(z) + "/" + String(x));
    String path = tilePath(z, x, y), temp = path + ".neu";       // erst fertig geschrieben gilt die Kachel
    File f = SD_MMC.open(temp, FILE_WRITE);
    if (!f) return;
    bool ok = f.write(data, len) == len;
    f.close();
    SD_MMC.remove(path);
    if (!ok || !SD_MMC.rename(temp, path)) SD_MMC.remove(temp);
}
static bool download(int z, int x, int y)
{
    String url = "https://tile.openstreetmap.org/" + String(z) + "/" + String(x) + "/" + String(y) + ".png";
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
        else if (decode(buf, len, z, x, y)) {
            toCard(buf, len, z, x, y);
            ok = true;
        }
        free(buf);
    }
    if (!ok) Serial.printf("Karte: HTTP %d, %d Bytes\n", code, len);
    http.end();
    return ok;
}

static void mapTask(void *)
{
    int lastZ = -1, lastLeft = 0, lastTop = 0, front = 0;
    bool complete = false, redraw = false;
    uint32_t lastLoad = 0;
    for (;;) {
        delay(200);
        lvgl_port_lock(-1);
        bool visible = uiMapVisible() && state.hasPos;
        double lat = state.lat, lon = state.lon;
        int z = state.mapZoom;
        lvgl_port_unlock();
        if (!visible) {
            loading = false;
            hangUp();
            continue;
        }
        if (netLeaving()) hangUp();
        double n = (double)TILE * (1 << z), r = lat * M_PI / 180;
        int left = (int)((lon + 180) / 360 * n) - MAP_W / 2;
        int top = (int)((1 - asinh(tan(r)) / M_PI) / 2 * n) - MAP_H / 2;
        bool moved = z != lastZ || left != lastLeft || top != lastTop;
        bool canLoad = netConnected() && aiPhase() != AI_WAITING && (int32_t)(millis() - retryAt) >= 0;
        if (routeNew) { routeNew = false; redraw = true; }
        if (!moved && !redraw && (complete || !canLoad)) {
            loading = false;
            if (millis() - lastLoad > 5000) hangUp();
            continue;
        }

        int missX = 0, missY = 0, best = INT32_MAX, found = 0, count = 1 << z;
        if (moved || redraw || !complete) {
            lv_color_t *dst = frame[front ^ 1];
            lv_color_t empty = lv_color_hex(0x2A2A2E);
            for (int i = 0; i < MAP_W * MAP_H; i++) dst[i] = empty;
            for (int ty = top / TILE; ty <= (top + MAP_H - 1) / TILE; ty++)
                for (int tx = left / TILE; tx <= (left + MAP_W - 1) / TILE; tx++) {
                    if (tx < 0 || ty < 0 || tx >= count || ty >= count) continue;
                    int ox = tx * TILE - left, oy = ty * TILE - top;
                    Slot *s = findSlot(z, tx, ty);
                    if (!s) s = fromCard(z, tx, ty);
                    if (!s) {                                    // nächste zur Mitte zuerst laden
                        int d = abs(ox + TILE / 2 - MAP_W / 2) + abs(oy + TILE / 2 - MAP_H / 2);
                        if (d < best) { best = d; missX = tx; missY = ty; }
                        continue;
                    }
                    found++;
                    int x0 = max(0, ox), x1 = min(MAP_W, ox + TILE);
                    for (int y = max(0, oy); y < min(MAP_H, oy + TILE); y++)
                        memcpy(dst + y * MAP_W + x0, s->px + (y - oy) * TILE + (x0 - ox), (x1 - x0) * sizeof(lv_color_t));
                }
            const bool route = routeDraw(dst, z, left, top);
            complete = best == INT32_MAX;
            redraw = false;
            lastZ = z; lastLeft = left; lastTop = top;
            lvgl_port_lock(-1);
            shown = found > 0 || route;
            if (shown) { front ^= 1; lv_img_set_src(target, &img[front]); }
            uiMapChanged();
            lvgl_port_unlock();
        }
        loading = !complete && canLoad;
        if (loading && mayLoad()) {
            if (download(z, missX, missY)) redraw = true;
            else retryAt = millis() + 10000;
            lastLoad = millis();
        }
    }
}

void mapBegin(lv_obj_t *image)
{
    target = image;
    for (int i = 0; i < 2; i++) {
        frame[i] = (lv_color_t *)ps_malloc(MAP_W * MAP_H * sizeof(lv_color_t));
        if (!frame[i]) return;
        img[i].header.cf = LV_IMG_CF_TRUE_COLOR;
        img[i].header.w = MAP_W;
        img[i].header.h = MAP_H;
        img[i].data_size = MAP_W * MAP_H * sizeof(lv_color_t);
        img[i].data = (const uint8_t *)frame[i];
    }
    tls.useBuiltinCACertBundle();
    xTaskCreate(mapTask, "karte", 12 * 1024, nullptr, 1, &task);
}
