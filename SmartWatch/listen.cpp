// Klingelt es? Solange ein Anruf läuft und die Uhr nicht verbunden ist, sendet die Handy-App eine Kennung aus.
// Die schlafende Uhr hört alle paar Sekunden kurz hin, direkt über den Funkbaustein: Das geht am schnellsten.
#include <Arduino.h>
#include <esp_bt.h>
#include <esp_mac.h>
#include "app.h"

static const uint32_t LISTEN = 150;               // ms; das Handy sendet etwa alle 100 ms
static uint8_t beacon[16];                        // 7a1e0005-5b0e-4c2a-9c3f-<Adresse der Uhr>, letztes Byte zuerst
static volatile uint16_t doneCommand = 0;
static volatile bool heard = false, begun = false;

static void onReady() {}
static int onPacket(uint8_t *p, uint16_t n)       // läuft im Bluetooth-Task
{
    if (n >= 7 && p[0] == 4 && p[1] == 0x0E) doneCommand = p[4] | p[5] << 8;
    if (n > 20 && p[0] == 4 && p[1] == 0x3E && p[3] == 0x02 && memmem(p + 4, n - 4, beacon, sizeof(beacon))) heard = true;
    return 0;
}
static bool command(uint16_t code, std::initializer_list<uint8_t> data = {})
{
    uint8_t packet[16] = { 1, (uint8_t)code, (uint8_t)(code >> 8), (uint8_t)data.size() };
    std::copy(data.begin(), data.end(), packet + 4);
    for (int i = 0; !esp_vhci_host_check_send_available(); i++) { if (i > 100) return false; delay(1); }
    doneCommand = 0;
    esp_vhci_host_send_packet(packet, 4 + data.size());
    for (int i = 0; doneCommand != code; i++) { if (i > 200) return false; delay(1); }
    return true;
}

bool listenBegin()
{
    uint8_t mac[6];
    if (esp_read_mac(mac, ESP_MAC_BT) != ESP_OK) return false;
    static const uint8_t REST[10] = { 0x3f, 0x9c, 0x2a, 0x4c, 0x0e, 0x5b, 0x05, 0x00, 0x1e, 0x7a };
    for (int i = 0; i < 6; i++) beacon[i] = mac[5 - i];
    memcpy(beacon + 6, REST, sizeof(REST));
    esp_bt_controller_config_t cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    return begun = esp_bt_controller_init(&cfg) == ESP_OK;
}
bool listenForCall()
{
    if (!begun || esp_bt_controller_enable(ESP_BT_MODE_BLE) != ESP_OK) return false;
    static const esp_vhci_host_callback_t callbacks = { onReady, onPacket };
    esp_vhci_host_register_callback(&callbacks);
    heard = false;
    bool ok = command(0x0C03) &&                                                              // zurücksetzen
              command(0x0C01, { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x1F, 0x00, 0x20 }) &&          // Bluetooth LE melden
              command(0x200B, { 0, 0xA0, 0, 0xA0, 0, 0, 0 }) &&                               // nur hören, ohne Pause
              command(0x200C, { 1, 0 });
    for (uint32_t start = millis(); ok && !heard && millis() - start < LISTEN;) delay(5);
    if (ok) command(0x200C, { 0, 0 });
    esp_bt_controller_disable();
    return heard;
}
void listenEnd()
{
    if (begun) esp_bt_controller_deinit();
    begun = false;
}
