// Verbindung zur Handy-App: Textzeilen über den Nordic-UART-Dienst, Ton über ein eigenes Merkmal.
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLE2902.h>
#include <freertos/stream_buffer.h>
#include <deque>
#include <string>
#include "lvgl_v8_port.h"
#include "app.h"

static const char *UUID_SERVICE = "6e400001-b5a3-f393-e0a9-e50e24dcca9e";
static const char *UUID_RX      = "6e400002-b5a3-f393-e0a9-e50e24dcca9e";
static const char *UUID_TX      = "6e400003-b5a3-f393-e0a9-e50e24dcca9e";

static const char *UUID_VOICE   = "7a1e0004-5b0e-4c2a-9c3f-2f6b1d9e4a10";

static BLEServer *server = nullptr;
static BLECharacteristic *tx = nullptr, *voice = nullptr;
static StreamBufferHandle_t rxStream;
static SemaphoreHandle_t txLock;
static std::deque<std::string> txQueue;
static volatile bool connected = false, restartAdvertising = false, greet = false;

class ServerEvents : public BLEServerCallbacks {
    void onConnect(BLEServer *) override { connected = true; }
    void onDisconnect(BLEServer *) override { connected = false; restartAdvertising = true; }
};
class TxEvents : public BLECharacteristicCallbacks {
    // Erst begrüssen, wenn das Handy wirklich zuhört
    void onSubscribe(BLECharacteristic *, ble_gap_conn_desc *, uint16_t value) override { if (value) greet = true; }
};
class RxEvents : public BLECharacteristicCallbacks {
    void onWrite(BLECharacteristic *c) override {
        String v = c->getValue();
        xStreamBufferSend(rxStream, v.c_str(), v.length(), pdMS_TO_TICKS(100));
    }
};

bool uiTest = false, bleShortVisit = false;
bool bleConnected() { return connected || uiTest; }

void bleSend(const String &json)
{
    if (uiTest) { Serial.println("TX " + json); return; }
    if (!connected) return;
    xSemaphoreTake(txLock, portMAX_DELAY);
    if (txQueue.size() < 20) txQueue.push_back(std::string(json.c_str()) + "\r\n");
    xSemaphoreGive(txLock);
}

void bleBegin()
{
    rxStream = xStreamBufferCreate(8192, 1);
    txLock = xSemaphoreCreateMutex();
    char name[20];
    snprintf(name, sizeof(name), "Bangle.js %04x", (unsigned)(ESP.getEfuseMac() >> 32) & 0xFFFF);
    BLEDevice::init(name);
    BLEDevice::setMTU(247);
    server = BLEDevice::createServer();
    server->setCallbacks(new ServerEvents());
    BLEService *service = server->createService(UUID_SERVICE);
    tx = service->createCharacteristic(UUID_TX, BLECharacteristic::PROPERTY_NOTIFY);
#if defined(CONFIG_BLUEDROID_ENABLED)
    tx->addDescriptor(new BLE2902());
#endif
    tx->setCallbacks(new TxEvents());
    BLECharacteristic *rx = service->createCharacteristic(
        UUID_RX, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
    rx->setCallbacks(new RxEvents());
    voice = service->createCharacteristic(UUID_VOICE, BLECharacteristic::PROPERTY_NOTIFY);
#if defined(CONFIG_BLUEDROID_ENABLED)
    voice->addDescriptor(new BLE2902());
#endif
    service->start();
    otaBegin(server);
    BLEAdvertising *adv = BLEDevice::getAdvertising();
    adv->addServiceUUID(UUID_SERVICE);
    adv->setScanResponse(true);
    BLEDevice::startAdvertising();
}

uint32_t bleVoiceChunk()
{
    int mtu = connected ? server->getPeerMTU(server->getConnId()) : 23;
    return constrain(mtu - 3 - 4, 16, 240);
}
void bleSendVoice(uint32_t offset, const uint8_t *data, size_t length)    // Paket: Position (4 Bytes), Daten
{
    uint8_t packet[244];
    memcpy(packet, &offset, 4);
    memcpy(packet + 4, data, length);
    if (!connected) return;
    voice->setValue(packet, length + 4);
    voice->notify();
}

void bleStop()
{
    BLEDevice::stopAdvertising();
    if (connected) server->disconnect(server->getConnId());
    for (int i = 0; connected && i < 100; i++) delay(10);     // das Handy soll die Trennung sofort merken
}

void blePoll(void (*handler)(const std::string &))
{
    static std::string line;
    char buf[128];
    size_t n;
    while ((n = xStreamBufferReceive(rxStream, buf, sizeof(buf), 0)) > 0) {
        for (size_t i = 0; i < n; i++) {
            if (buf[i] == '\n') {
                if (handler) handler(line);
                else if (!uiTest && lvgl_port_lock(-1)) { gbHandleLine(line); lvgl_port_unlock(); }
                line.clear();
            } else if (line.size() < 6000) {
                line += buf[i];
            }
        }
    }
    if (restartAdvertising) { restartAdvertising = false; delay(200); BLEDevice::startAdvertising(); }
    if (greet) {
        greet = false;
        delay(200);
        state.phoneApp = false;                   // bis sich die App meldet
        bleSend(String("{\"t\":\"ver\",\"fw\":\"2v20\",\"hw\":\"SMARTWATCH\",\"app\":\"") + FW_VERSION + "\"" +
                (bleShortVisit ? ",\"sleep\":true}" : "}"));
        if (state.battery >= 0) bleSend("{\"t\":\"status\",\"bat\":" + String(state.battery) + "}");
    }
    std::string out;
    xSemaphoreTake(txLock, portMAX_DELAY);
    if (!txQueue.empty()) { out = txQueue.front(); txQueue.pop_front(); }
    xSemaphoreGive(txLock);
    for (size_t pos = 0; connected && pos < out.size(); pos += 20) {
        std::string part = out.substr(pos, 20);
        tx->setValue((uint8_t *)part.data(), part.size());
        tx->notify();
        delay(10);
    }
}
