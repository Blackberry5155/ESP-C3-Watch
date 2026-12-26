// Firmware-Update über Bluetooth (Gegenstück: tools/update.html).
// Nimmt nur etwas an, solange an der Uhr die Seite "Update-Modus" offen ist.
#include <BLEDevice.h>
#include <BLE2902.h>
#include <Update.h>
#include "app.h"

static const char *UUID_OTA  = "7a1e0001-5b0e-4c2a-9c3f-2f6b1d9e4a10";
static const char *UUID_CTRL = "7a1e0002-5b0e-4c2a-9c3f-2f6b1d9e4a10";
static const char *UUID_DATA = "7a1e0003-5b0e-4c2a-9c3f-2f6b1d9e4a10";

static BLECharacteristic *ctrl;
static volatile bool enabled = false;
static volatile uint32_t total = 0, received = 0, rebootAt = 0;
static uint32_t acked = 0;

static void report(const String &s)
{
    ctrl->setValue(s.c_str());
    ctrl->notify();
}
static void stopUpdate()
{
    if (total) Update.abort();
    total = received = acked = 0;
}

class CtrlEvents : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *c) override {
        String cmd = c->getValue();
        if (!enabled) { report("ERR Update-Modus an der Uhr nicht offen"); return; }
        if (cmd.startsWith("BEGIN ")) {
            stopUpdate();
            uint32_t size = strtoul(cmd.c_str() + 6, nullptr, 10);
            if (!size || !Update.begin(size)) { report(String("ERR ") + Update.errorString()); return; }
            total = size;
            report("OK 0");
        } else if (cmd == "END") {
            if (!total || received != total) { stopUpdate(); report("ERR unvollständig"); return; }
            total = 0;
            if (!Update.end()) { report(String("ERR ") + Update.errorString()); return; }
            report("DONE");
            rebootAt = millis() + 1500;
        }
    }
};
class DataEvents : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *c) override {
        String v = c->getValue();
        if (!enabled || !total || received + v.length() > total) return;
        if (Update.write((uint8_t *)v.c_str(), v.length()) != v.length()) { stopUpdate(); report("ERR Schreibfehler"); return; }
        received += v.length();
        if (received - acked >= 4096 || received == total) { acked = received; report("OK " + String(received)); }
    }
};

void otaBegin(BLEServer *server)
{
    BLEService *service = server->createService(UUID_OTA);
    ctrl = service->createCharacteristic(UUID_CTRL, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_NOTIFY);
#if defined(CONFIG_BLUEDROID_ENABLED)
    ctrl->addDescriptor(new BLE2902());
#endif
    ctrl->setCallbacks(new CtrlEvents());
    BLECharacteristic *data = service->createCharacteristic(UUID_DATA, BLECharacteristic::PROPERTY_WRITE_NR);
    data->setCallbacks(new DataEvents());
    service->start();
}
void otaEnable(bool on) { enabled = on; if (!on) stopUpdate(); }
int otaPercent() { return total ? (int)((uint64_t)received * 100 / total) : -1; }
void otaPoll() { if (rebootAt && millis() > rebootAt) ESP.restart(); }
