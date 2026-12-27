// Diagnose über die serielle Schnittstelle: "d" senden.
#include <WiFi.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include "app.h"
#include "lvgl_v8_port.h"

// Nur zum Testen am PC: Bildschirmfoto ("s") und Antippen ("t x y") über USB
#define UI_TEST 0
#if UI_TEST
static void screenshot()
{
    lvgl_port_lock(-1);
    lv_obj_t *top = lv_layer_top();
    uint32_t n = lv_obj_get_child_cnt(top);
    lv_img_dsc_t *img = lv_snapshot_take(n ? lv_obj_get_child(top, n - 1) : lv_scr_act(), LV_IMG_CF_TRUE_COLOR);
    lvgl_port_unlock();
    if (!img) { Serial.println("FOTO 0 0"); return; }
    Serial.printf("FOTO %d %d\n", img->header.w, img->header.h);
    uint32_t start = millis();
    for (size_t pos = 0; pos < img->data_size && millis() - start < 15000;)
        pos += Serial.write(img->data + pos, min((size_t)512, (size_t)(img->data_size - pos)));
    lv_snapshot_free(img);
}
static void tap(int x, int y)
{
    lvgl_port_lock(-1);
    if (displayOff) uiBootButton();
    lv_point_t p = { (lv_coord_t)x, (lv_coord_t)y };
    lv_obj_t *o = lv_indev_search_obj(lv_layer_top(), &p);
    if (!o || o == lv_layer_top()) o = lv_indev_search_obj(lv_scr_act(), &p);
    if (o) lv_event_send(o, LV_EVENT_CLICKED, nullptr);
    lvgl_port_unlock();
}
#endif

void diagPoll()
{
    if (!Serial.available()) return;
    int cmd = Serial.read();
#if UI_TEST
    if (cmd == 's') screenshot();
    if (cmd == 't') { int x = Serial.parseInt(), y = Serial.parseInt(); tap(x, y); }
    if (cmd == 'g') {                             // Testnachricht; ab hier bis zum Neustart ohne Handy
        uiTest = true;
        std::string l = Serial.readStringUntil('\n').c_str();
        lvgl_port_lock(-1); gbHandleLine(l); lvgl_port_unlock();
    }
    if (cmd == 'p') {                             // Datei auf die SD-Karte: "p<Pfad> <Länge>\n<Daten>"
        String head = Serial.readStringUntil('\n');
        int sp = head.lastIndexOf(' '), left = head.substring(sp + 1).toInt();
        String path = head.substring(0, sp);
        sdMount();
        for (int i = path.indexOf('/', 1); i > 0; i = path.indexOf('/', i + 1)) SD_MMC.mkdir(path.substring(0, i));
        File f = SD_MMC.open(path, FILE_WRITE);
        uint8_t buf[256];
        while (left > 0) {
            size_t n = Serial.readBytes(buf, min(left, (int)sizeof(buf)));
            if (!n) break;
            f.write(buf, n);
            left -= n;
            Serial.write('.');                    // Quittung
        }
        f.close();
        Serial.printf("\nDATEI Rest %d\n", left);
    }
    if (cmd == 'k') { int n = Serial.parseInt(); lvgl_port_lock(-1); state.steps = n; uiShowClock(); lvgl_port_unlock(); }
    if (cmd == 'z') { lvgl_port_lock(-1); uiGoalReached(); lvgl_port_unlock(); }
    if (cmd == 'n') { lvgl_port_lock(-1); state.navText = ""; uiShowNav(); lvgl_port_unlock(); }
    if (cmd == 'm') { lvgl_port_lock(-1); uiShowMessages(); lvgl_port_unlock(); }
#endif
    if (cmd == 'b') { lvgl_port_lock(-1); uiBootButton(); lvgl_port_unlock(); }     // wie BOOT-Taste
    if (cmd == 'v') vibrate(VIB_ALARM);
    if (cmd == 'a') {                             // Mikrofon 2 s prüfen
        if (aiPhase() != AI_IDLE || !micStart()) { Serial.println("Mikrofon: nicht verfuegbar"); return; }
        int16_t b[256];
        int count = 0, peak = 0;
        for (uint32_t t = millis(); millis() - t < 2000;) {
            int n = micRead(b, 256);
            for (int i = 0; i < n; i++) peak = max(peak, abs((int)b[i]));
            count += n;
        }
        micStop();
        Serial.printf("Mikrofon: %d Werte in 2 s (soll 32000), Spitze %d\n", count, peak);
    }
    if (cmd != 'd') return;
    Serial.printf("RAM intern frei %u, groesster Block %u, DMA groesster %u\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    stepsDiag();
    Serial.printf("Schlaf: %u Mal\n", napCount());
    Serial.printf("Einstellungen: wifi=%d saver=%d, Display aus=%d\n", settings.wifi, settings.saver, displayOff);
    bool sd = sdMount();
    Serial.printf("SD eingebunden=%d Typ=%d Groesse=%llu MB\n", sd, sd ? (int)SD_MMC.cardType() : -1,
                  sd ? SD_MMC.cardSize() / 1048576ULL : 0ULL);
    Serial.printf("WLAN Modus=%d Status=%d\n", (int)WiFi.getMode(), (int)WiFi.status());
    int n = WiFi.scanNetworks();
    Serial.printf("WLAN Suche: %d Netze, Status danach %d\n", n, (int)WiFi.status());
    WiFi.scanDelete();
    Serial.printf("Karte: Stapel frei %u\n", mapStackFree());
}
