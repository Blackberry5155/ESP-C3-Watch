// Firmware-Update über Bluetooth (Gegenstück: tools/update.html).
// Hintergrundbilder, Fotos und Dateien nehmen denselben Weg und gehen weiter an background.cpp, photo.cpp und transfer.cpp.
// Eine Firmware nimmt die Uhr nur an, solange an der Uhr die Seite "Update-Modus" offen ist.
#include <Update.h>
#include "app.h"

static volatile bool enabled = false;
static volatile uint32_t total = 0, received = 0, rebootAt = 0;
static uint32_t acked = 0;

static void stopUpdate()
{
    if (total) Update.abort();
    total = received = acked = 0;
}

void otaControl(const String &cmd)
{
    if (!total && (backgroundControl(cmd) || photoControl(cmd) || transferControl(cmd))) return;
    if (!enabled) { bleOtaReport("ERR Update-Modus an der Uhr nicht offen"); return; }
    if (cmd.startsWith("BEGIN ")) {
        stopUpdate();
        uint32_t size = strtoul(cmd.c_str() + 6, nullptr, 10);
        if (!size || !Update.begin(size)) { bleOtaReport(String("ERR ") + Update.errorString()); return; }
        total = size;
        bleOtaReport("OK 0");
    } else if (cmd == "END") {
        if (!total || received != total) { stopUpdate(); bleOtaReport("ERR unvollständig"); return; }
        total = 0;
        if (!Update.end()) { bleOtaReport(String("ERR ") + Update.errorString()); return; }
        bleOtaReport("DONE");
        rebootAt = millis() + 1500;
    }
}
void otaData(const uint8_t *data, size_t length)
{
    if (!total && (backgroundData(data, length) || photoData(data, length) || transferData(data, length))) return;
    if (!enabled || !total || received + length > total) return;
    if (Update.write((uint8_t *)data, length) != length) { stopUpdate(); bleOtaReport("ERR Schreibfehler"); return; }
    received += length;
    if (received - acked >= 4096 || received == total) { acked = received; bleOtaReport("OK " + String(received)); }
}

void otaEnable(bool on) { enabled = on; if (!on) stopUpdate(); }
int otaPercent() { return total ? (int)((uint64_t)received * 100 / total) : -1; }
void otaPoll() { if (rebootAt && millis() > rebootAt) ESP.restart(); }
