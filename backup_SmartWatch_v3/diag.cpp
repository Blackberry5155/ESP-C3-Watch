// Diagnose über die serielle Schnittstelle: "d" senden.
#include <WiFi.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include "app.h"

void diagPoll()
{
    if (!Serial.available() || Serial.read() != 'd') return;
    Serial.printf("RAM intern frei %u, groesster Block %u, DMA groesster %u\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
    Serial.printf("Einstellungen: wifi=%d saver=%d, Display aus=%d\n", settings.wifi, settings.saver, displayOff);
    bool sd = sdMount();
    Serial.printf("SD eingebunden=%d Typ=%d Groesse=%llu MB\n", sd, sd ? (int)SD_MMC.cardType() : -1,
                  sd ? SD_MMC.cardSize() / 1048576ULL : 0ULL);
    Serial.printf("WLAN Modus=%d Status=%d\n", (int)WiFi.getMode(), (int)WiFi.status());
    int n = WiFi.scanNetworks();
    Serial.printf("WLAN Suche: %d Netze, Status danach %d\n", n, (int)WiFi.status());
    WiFi.scanDelete();
}
