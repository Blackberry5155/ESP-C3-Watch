// Verbindung zur Handy-App: Textzeilen über den Nordic-UART-Dienst, Ton über ein eigenes Merkmal.
// Direkt mit NimBLE statt mit der BLE-Bibliothek von Arduino: Die Uhr schaltet Bluetooth beim Schlafen hunderte Male
// am Tag aus und ein, und die Bibliothek gibt dabei nicht allen Speicher zurück.
#include <Arduino.h>
#include <esp32-hal-bt-mem.h>                     // sonst gibt Arduino den Bluetooth-Speicher beim Start frei
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <host/ble_hs.h>
#include <host/util/util.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#undef min
#undef max
#include <freertos/stream_buffer.h>
#include <deque>
#include <string>
#include "lvgl_v8_port.h"
#include "app.h"

#define UUID_NUS(n)  BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, n, 0x00, 0x40, 0x6e)
#define UUID_OWN(n)  BLE_UUID128_INIT(0x10, 0x4a, 0x9e, 0x1d, 0x6b, 0x2f, 0x3f, 0x9c, 0x2a, 0x4c, 0x0e, 0x5b, n, 0x00, 0x1e, 0x7a)
static const ble_uuid128_t UART = UUID_NUS(1), UART_RX = UUID_NUS(2), UART_TX = UUID_NUS(3);
static const ble_uuid128_t OTA = UUID_OWN(1), CTRL = UUID_OWN(2), DATA = UUID_OWN(3), VOICE = UUID_OWN(4);

static const uint16_t NONE = BLE_HS_CONN_HANDLE_NONE;
static uint16_t txHandle, voiceHandle, ctrlHandle;
static volatile uint16_t connection = NONE;
static uint8_t addressType;
static char deviceName[20];
static StreamBufferHandle_t rxStream = nullptr;
static SemaphoreHandle_t txLock;
static std::deque<std::string> txQueue;
static volatile bool running = false, synced = false, stopping = false, restartAdvertising = false, greet = false;

static int onWrite(uint16_t, uint16_t, ble_gatt_access_ctxt *c, void *what)
{
    if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    static uint8_t data[512];                     // läuft nur im Bluetooth-Task
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(c->om, data, sizeof(data), &n)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (what == &UART_RX) xStreamBufferSend(rxStream, data, n, pdMS_TO_TICKS(100));
    else if (what == &CTRL) otaControl(String((const char *)data, n));
    else otaData(data, n);
    return 0;
}
static int noRead(uint16_t, uint16_t, ble_gatt_access_ctxt *, void *) { return BLE_ATT_ERR_READ_NOT_PERMITTED; }

static ble_gatt_chr_def characteristic(const ble_uuid128_t &uuid, uint16_t flags, uint16_t *handle)
{
    ble_gatt_chr_def c = {};
    c.uuid = &uuid.u;
    c.access_cb = flags & (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP) ? onWrite : noRead;
    c.arg = (void *)&uuid;
    c.flags = flags;
    c.val_handle = handle;
    return c;
}
static const ble_gatt_svc_def *services()
{
    static const ble_gatt_chr_def uart[] = {
        characteristic(UART_TX, BLE_GATT_CHR_F_NOTIFY, &txHandle),
        characteristic(UART_RX, BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP, nullptr),
        characteristic(VOICE, BLE_GATT_CHR_F_NOTIFY, &voiceHandle), {} };
    static const ble_gatt_chr_def ota[] = {
        characteristic(CTRL, BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_NOTIFY, &ctrlHandle),
        characteristic(DATA, BLE_GATT_CHR_F_WRITE_NO_RSP, nullptr), {} };
    static ble_gatt_svc_def all[3] = {};
    all[0].type = all[1].type = BLE_GATT_SVC_TYPE_PRIMARY;
    all[0].uuid = &UART.u; all[0].characteristics = uart;
    all[1].uuid = &OTA.u;  all[1].characteristics = ota;
    return all;
}

static int onGap(ble_gap_event *e, void *)
{
    if (e->type == BLE_GAP_EVENT_CONNECT) {
        if (e->connect.status == 0) connection = e->connect.conn_handle;
        else restartAdvertising = true;
    } else if (e->type == BLE_GAP_EVENT_DISCONNECT) {
        connection = NONE;
        restartAdvertising = true;
    } else if (e->type == BLE_GAP_EVENT_SUBSCRIBE) {
        // Erst begrüssen, wenn das Handy wirklich zuhört
        if (e->subscribe.attr_handle == txHandle && e->subscribe.cur_notify) greet = true;
    }
    return 0;
}
static void advertise()
{
    if (stopping || connection != NONE) return;
    ble_hs_adv_fields data = {}, answer = {};
    data.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    data.uuids128 = &UART;
    data.num_uuids128 = 1;
    data.uuids128_is_complete = 1;
    answer.name = (const uint8_t *)deviceName;
    answer.name_len = strlen(deviceName);
    answer.name_is_complete = 1;
    ble_gap_adv_params p = {};
    p.conn_mode = BLE_GAP_CONN_MODE_UND;
    p.disc_mode = BLE_GAP_DISC_MODE_GEN;
    p.itvl_min = 0x20;                            // 20 bis 30 ms: das Handy soll die Uhr rasch finden
    p.itvl_max = 0x30;
    int rc = ble_gap_adv_set_fields(&data);
    if (!rc) rc = ble_gap_adv_rsp_set_fields(&answer);
    if (!rc) rc = ble_gap_adv_start(addressType, nullptr, BLE_HS_FOREVER, &p, onGap, nullptr);
    if (rc && rc != BLE_HS_EALREADY) { Serial.printf("Bluetooth: Senden %d\n", rc); restartAdvertising = true; }
}
static void onSync()
{
    ble_hs_util_ensure_addr(0);
    ble_hs_id_infer_auto(0, &addressType);
    synced = true;
    advertise();
}
static void hostTask(void *)
{
    nimble_port_run();                            // bis nimble_port_stop()
    nimble_port_freertos_deinit();
}

bool uiTest = false, bleShortVisit = false;
bool bleConnected() { return connection != NONE || uiTest; }

void bleSend(const String &json)
{
    if (uiTest) { Serial.println("TX " + json); return; }
    if (connection == NONE) return;
    xSemaphoreTake(txLock, portMAX_DELAY);
    if (txQueue.size() < 20) txQueue.push_back(std::string(json.c_str()) + "\r\n");
    xSemaphoreGive(txLock);
}
bool bleIdle()
{
    xSemaphoreTake(txLock, portMAX_DELAY);
    bool empty = txQueue.empty();
    xSemaphoreGive(txLock);
    return empty && !greet;
}

bool bleBegin()
{
    if (running) return true;
    if (!rxStream) {
        rxStream = xStreamBufferCreate(8192, 1);
        txLock = xSemaphoreCreateMutex();
        snprintf(deviceName, sizeof(deviceName), "Bangle.js %04x", (unsigned)(ESP.getEfuseMac() >> 32) & 0xFFFF);
    }
    synced = stopping = restartAdvertising = greet = false;
    connection = NONE;
    if (nimble_port_init() != ESP_OK) return false;
    ble_hs_cfg.sync_cb = onSync;
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    const ble_gatt_svc_def *all = services();
    bool ok = !ble_gatts_count_cfg(all) && !ble_gatts_add_svcs(all) && !ble_svc_gap_device_name_set(deviceName) &&
              !ble_att_set_preferred_mtu(247);
    nimble_port_freertos_init(hostTask);
    for (int i = 0; ok && !synced && i < 300; i++) delay(10);
    running = true;
    return ok && synced;
}

bool bleEnd()
{
    if (!running) return true;
    stopping = true;
    ble_gap_adv_stop();
    if (connection != NONE) ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    for (int i = 0; connection != NONE && i < 100; i++) delay(10);   // das Handy soll die Trennung sofort merken
    if (nimble_port_stop() != 0 || nimble_port_deinit() != ESP_OK) return false;
    running = greet = false;
    connection = NONE;
    xSemaphoreTake(txLock, portMAX_DELAY);
    txQueue.clear();
    xSemaphoreGive(txLock);
    return true;
}

static bool notify(uint16_t handle, const void *data, size_t length)
{
    uint16_t c = connection;
    if (c == NONE) return true;                   // niemand da: nichts zu wiederholen
    os_mbuf *om = ble_hs_mbuf_from_flat(data, length);
    return om && ble_gatts_notify_custom(c, handle, om) != BLE_HS_ENOMEM;
}
uint32_t bleVoiceChunk()
{
    uint16_t c = connection;
    int mtu = c != NONE ? ble_att_mtu(c) : 23;
    return constrain(mtu - 3 - 4, 16, 240);
}
void bleSendVoice(uint32_t offset, const uint8_t *data, size_t length)    // Paket: Position (4 Bytes), Daten
{
    uint8_t packet[244];
    memcpy(packet, &offset, 4);
    memcpy(packet + 4, data, length);
    notify(voiceHandle, packet, length + 4);      // was fehlt, verlangt das Handy noch einmal
}
void bleOtaReport(const String &s) { notify(ctrlHandle, s.c_str(), s.length()); }

void bleHello() { greet = true; }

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
    if (restartAdvertising) { restartAdvertising = false; delay(200); advertise(); }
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
    for (size_t pos = 0; connection != NONE && pos < out.size(); pos += 20) {
        std::string part = out.substr(pos, 20);
        for (int i = 0; i < 100 && !notify(txHandle, part.data(), part.size()); i++) delay(10);   // Puffer voll: warten
        delay(10);
    }
}
