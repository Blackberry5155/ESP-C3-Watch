// Verbindung zur Handy-App: Textzeilen über den Nordic-UART-Dienst, Ton über ein eigenes Merkmal.
// Direkt mit NimBLE statt mit der BLE-Bibliothek von Arduino: Die Uhr schaltet Bluetooth beim Schlafen hunderte Male
// am Tag aus und ein, und die Bibliothek gibt dabei nicht allen Speicher zurück.
// Alles ist verschlüsselt und nur für gekoppelte Geräte offen. Koppeln geht mit einem Code, den die Uhr anzeigt.
#include <Arduino.h>
#include <esp32-hal-bt-mem.h>                     // sonst gibt Arduino den Bluetooth-Speicher beim Start frei
#include <nimble/nimble_port.h>
#include <nimble/nimble_port_freertos.h>
#include <host/ble_hs.h>
#include <host/util/util.h>
#include <host/ble_store.h>
#include <services/gap/ble_svc_gap.h>
#include <services/gatt/ble_svc_gatt.h>
#include <mbedtls/md.h>
#include <Preferences.h>
#undef min
#undef max
#include <freertos/stream_buffer.h>
#include <deque>
#include <string>
#include "lvgl_v8_port.h"
#include "app.h"

extern "C" void ble_store_config_init(void);
extern "C" int ble_store_config_write(int type, const union ble_store_value *value);

#define UUID_NUS(n)  BLE_UUID128_INIT(0x9e, 0xca, 0xdc, 0x24, 0x0e, 0xe5, 0xa9, 0xe0, 0x93, 0xf3, 0xa3, 0xb5, n, 0x00, 0x40, 0x6e)
#define UUID_OWN(n)  BLE_UUID128_INIT(0x10, 0x4a, 0x9e, 0x1d, 0x6b, 0x2f, 0x3f, 0x9c, 0x2a, 0x4c, 0x0e, 0x5b, n, 0x00, 0x1e, 0x7a)
static const ble_uuid128_t UART = UUID_NUS(1), UART_RX = UUID_NUS(2), UART_TX = UUID_NUS(3);
static const ble_uuid128_t OTA = UUID_OWN(1), CTRL = UUID_OWN(2), DATA = UUID_OWN(3), VOICE = UUID_OWN(4), LOCK = UUID_OWN(6);

static const uint16_t NONE = BLE_HS_CONN_HANDLE_NONE;
static uint16_t txHandle, voiceHandle, ctrlHandle;
static volatile uint16_t connection = NONE;
static uint8_t addressType;
static char deviceName[20];
static StreamBufferHandle_t rxStream = nullptr;
static SemaphoreHandle_t txLock;
static std::deque<std::string> txQueue;
static size_t txSent = 0;                         // so viel von der ersten Zeile ist schon draussen
static volatile bool running = false, synced = false, stopping = false, restartAdvertising = false, greet = false;
bool uiTest = false, bleShortVisit = false;
static bool toldAsleep = false;                   // das Handy hält uns für schlafend
static std::string rxLine;
static volatile bool secured = false;             // verschlüsselt und mit Code gekoppelt; vorher geht keine Zeile hin oder her
static volatile bool pairingPage = false;
static volatile int pairCode = -1;                // 6 Ziffern, solange ein Handy koppelt
static volatile uint32_t connectedAt = 0;
static uint8_t secret[16];                        // damit erkennt das Handy die echte Uhr
static uint8_t proof[16];
static volatile bool proofReady = false;

// ---------- Kopplung ----------
static const uint32_t MAX_UNSECURED = 30000, MAX_PAIRING = 60000;      // danach fliegt ein fremdes Gerät raus
int bleBonds()
{
    ble_addr_t peers[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    int n = 0;
    return synced && !ble_store_util_bonded_peers(peers, &n, MYNEWT_VAL(BLE_STORE_MAX_BONDS)) ? n : -1;
}
static bool pairingAllowed() { return !displayOff && !bleShortVisit && (pairingPage || bleBonds() == 0); }
static void applyPairing() { ble_hs_cfg.sm_sec_lvl = pairingAllowed() ? 0 : 1; }     // 1: NimBLE lehnt jede Kopplung ab
void bleSetPairing(bool open)
{
    if (open == pairingPage) return;
    pairingPage = open;
    applyPairing();
}
int blePairCode() { return pairCode; }
void blePairCancel() { uint16_t c = connection; if (c != NONE && !secured) ble_gap_terminate(c, BLE_ERR_REM_USER_CONN_TERM); }

static void loadSecret(bool renew)
{
    Preferences p;
    p.begin("ble");
    if (renew || p.getBytes("geheim", secret, sizeof(secret)) != sizeof(secret)) {
        esp_fill_random(secret, sizeof(secret));
        p.putBytes("geheim", secret, sizeof(secret));
    }
    p.end();
}
void bleForgetAll()
{
    ble_addr_t peers[MYNEWT_VAL(BLE_STORE_MAX_BONDS)];
    int n = 0;
    if (!synced || ble_store_util_bonded_peers(peers, &n, MYNEWT_VAL(BLE_STORE_MAX_BONDS))) return;
    for (int i = 0; i < n; i++) ble_gap_unpair(&peers[i]);     // trennt auch
    loadSecret(true);
    applyPairing();
}
// Abos nicht speichern: Das Handy meldet sie jedes Mal neu an, und erst dann hört es wirklich zu
static int storeWrite(int type, const union ble_store_value *value)
{
    return type == BLE_STORE_OBJ_TYPE_CCCD ? 0 : ble_store_config_write(type, value);
}
static bool isSecured(uint16_t handle)
{
    ble_gap_conn_desc d;
    return !ble_gap_conn_find(handle, &d) && d.sec_state.encrypted && d.sec_state.authenticated && d.sec_state.key_size == 16;
}
// Schreiben: 0 = Geheimnis verlangen (nach dem Koppeln), 1 und 16 Bytes = damit rechnen. Danach die Antwort lesen
static int onLock(uint16_t handle, uint16_t, ble_gatt_access_ctxt *c, void *)
{
    if (!isSecured(handle)) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    if (c->op == BLE_GATT_ACCESS_OP_READ_CHR)
        return !proofReady || os_mbuf_append(c->om, proof, sizeof(proof)) ? BLE_ATT_ERR_UNLIKELY : 0;
    if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    uint8_t in[17], hash[32];
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(c->om, in, sizeof(in), &n)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    proofReady = false;
    if (n == 1 && in[0] == 0) memcpy(proof, secret, sizeof(proof));
    else if (n == 17 && in[0] == 1) {
        if (mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), secret, sizeof(secret), in + 1, 16, hash)) return BLE_ATT_ERR_UNLIKELY;
        memcpy(proof, hash, sizeof(proof));
    } else return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    proofReady = true;
    return 0;
}

static int onWrite(uint16_t handle, uint16_t, ble_gatt_access_ctxt *c, void *what)
{
    if (c->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_UNLIKELY;
    if (!isSecured(handle)) return BLE_ATT_ERR_INSUFFICIENT_AUTHEN;
    static uint8_t data[512];                     // läuft nur im Bluetooth-Task
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(c->om, data, sizeof(data), &n)) return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    if (what == &UART_RX) xStreamBufferSend(rxStream, data, n, pdMS_TO_TICKS(1000));     // Puffer voll: Das Handy muss warten
    else if (what == &CTRL) otaControl(String((const char *)data, n));
    else otaData(data, n);
    return 0;
}
static int noRead(uint16_t, uint16_t, ble_gatt_access_ctxt *, void *) { return BLE_ATT_ERR_READ_NOT_PERMITTED; }

static ble_gatt_chr_def characteristic(const ble_uuid128_t &uuid, ble_gatt_chr_flags flags, uint16_t *handle)
{
    ble_gatt_chr_def c = {};
    if (flags & BLE_GATT_CHR_F_READ) flags |= BLE_GATT_CHR_F_READ_ENC | BLE_GATT_CHR_F_READ_AUTHEN;
    if (flags & (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP)) flags |= BLE_GATT_CHR_F_WRITE_ENC | BLE_GATT_CHR_F_WRITE_AUTHEN;
    if (flags & BLE_GATT_CHR_F_NOTIFY) flags |= BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC | BLE_GATT_CHR_F_NOTIFY_INDICATE_AUTHEN;
    c.uuid = &uuid.u;
    c.access_cb = &uuid == &LOCK ? onLock : flags & (BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP) ? onWrite : noRead;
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
        characteristic(DATA, BLE_GATT_CHR_F_WRITE_NO_RSP, nullptr),
        characteristic(LOCK, BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE, nullptr), {} };
    static ble_gatt_svc_def all[3] = {};
    all[0].type = all[1].type = BLE_GATT_SVC_TYPE_PRIMARY;
    all[0].uuid = &UART.u; all[0].characteristics = uart;
    all[1].uuid = &OTA.u;  all[1].characteristics = ota;
    return all;
}

static int onGap(ble_gap_event *e, void *)
{
    if (e->type == BLE_GAP_EVENT_CONNECT) {
        if (e->connect.status) { restartAdvertising = true; return 0; }
        secured = proofReady = false;
        pairCode = -1;
        connectedAt = millis();
        connection = e->connect.conn_handle;
        applyPairing();
        ble_gap_conn_desc d;
        ble_store_key_sec key = {};
        ble_store_value_sec bond;
        if (ble_gap_conn_find(connection, &d)) return 0;
        key.peer_addr = d.peer_id_addr;
        if (!ble_store_read_peer_sec(&key, &bond)) ble_gap_security_initiate(connection);     // bekannt: gleich verschlüsseln
    } else if (e->type == BLE_GAP_EVENT_PASSKEY_ACTION) {
        ble_sm_io io = {};
        io.action = BLE_SM_IOACT_DISP;
        io.passkey = esp_random() % 1000000;
        if (e->passkey.params.action != BLE_SM_IOACT_DISP || !pairingAllowed() || ble_sm_inject_io(e->passkey.conn_handle, &io))
            ble_gap_terminate(e->passkey.conn_handle, BLE_ERR_AUTH_FAIL);
        else { connectedAt = millis(); pairCode = io.passkey; }
    } else if (e->type == BLE_GAP_EVENT_REPEAT_PAIRING) {             // das Handy hat die Kopplung vergessen
        ble_gap_conn_desc d;
        if (!pairingAllowed() || ble_gap_conn_find(e->repeat_pairing.conn_handle, &d)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        ble_store_util_delete_peer(&d.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    } else if (e->type == BLE_GAP_EVENT_ENC_CHANGE) {
        secured = e->enc_change.status == 0 && isSecured(e->enc_change.conn_handle);
        pairCode = -1;
        ble_gap_conn_desc d;
        if (secured || e->enc_change.status || ble_gap_conn_find(e->enc_change.conn_handle, &d)) return 0;
        ble_store_util_delete_peer(&d.peer_id_addr);                  // ohne Code gekoppelt: gilt nicht
        ble_gap_terminate(e->enc_change.conn_handle, BLE_ERR_AUTH_FAIL);
    } else if (e->type == BLE_GAP_EVENT_DISCONNECT) {
        connection = NONE;
        secured = false;
        pairCode = -1;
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

bool bleConnected() { return (connection != NONE && secured) || uiTest; }

void bleSend(const String &json)
{
    if (uiTest) { Serial.println("TX " + json); return; }
    if (!bleConnected()) return;
    xSemaphoreTake(txLock, portMAX_DELAY);
    if (txQueue.size() < 20) txQueue.push_back(std::string(json.c_str()) + "\r\n");
    xSemaphoreGive(txLock);
}
bool bleIdle()
{
    xSemaphoreTake(txLock, portMAX_DELAY);
    bool empty = txQueue.empty();                 // eine Zeile bleibt darin, bis sie ganz gesendet ist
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
    synced = stopping = restartAdvertising = greet = secured = proofReady = toldAsleep = false;
    xStreamBufferReset(rxStream);                 // eine halbe Zeile von vorher würde die erste neue verderben
    rxLine.clear();
    pairCode = -1;
    connection = NONE;
    if (nimble_port_init() != ESP_OK) return false;
    ble_hs_cfg.sync_cb = onSync;
    loadSecret(false);
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_DISPLAY_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_sc_only = 1;                    // nur das neuere, abhörsichere Verfahren
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.sm_sec_lvl = 1;                    // bis zur Verbindung, siehe applyPairing()
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();                      // gekoppelte Geräte aus dem Flash
    ble_hs_cfg.store_write_cb = storeWrite;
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

void bleGoodbye()
{
    if (!running) return;
    stopping = true;
    ble_gap_adv_stop();
    if (connection != NONE) ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    for (int i = 0; connection != NONE && i < 100; i++) delay(10);   // das Handy soll die Trennung sofort merken
}
bool bleEnd()
{
    if (!running) return true;
    bleGoodbye();
    synced = false;
    if (nimble_port_stop() != 0 || nimble_port_deinit() != ESP_OK) return false;
    running = greet = secured = false;
    connection = NONE;
    xSemaphoreTake(txLock, portMAX_DELAY);
    txQueue.clear();
    txSent = 0;
    xSemaphoreGive(txLock);
    return true;
}

static bool notify(uint16_t handle, const void *data, size_t length)
{
    uint16_t c = connection;
    if (c == NONE || !secured) return true;                   // niemand da: nichts zu wiederholen
    os_mbuf *om = ble_hs_mbuf_from_flat(data, length);
    return om && ble_gatts_notify_custom(c, handle, om) != BLE_HS_ENOMEM;
}
uint32_t bleVoiceChunk()
{
    uint16_t c = connection;
    int mtu = c != NONE ? ble_att_mtu(c) : 23;
    return constrain(mtu - 3 - 4, 16, 240);
}
static bool sendPacket(uint32_t offset, const uint8_t *data, size_t length)              // Paket: Position (4 Bytes), Daten
{
    uint8_t packet[244];
    memcpy(packet, &offset, 4);
    memcpy(packet + 4, data, length);
    return notify(voiceHandle, packet, length + 4);
}
// Was fehlt, verlangt das Handy noch einmal
void bleSendVoice(uint32_t offset, const uint8_t *data, size_t length) { sendPacket(offset, data, length); }
bool bleSendFile(uint32_t offset, const uint8_t *data, size_t length)     // oberstes Bit: Datei statt Aufnahme
{
    return os_msys_num_free() > 10 && sendPacket(offset | 0x80000000u, data, length);      // etwas Platz für alles andere lassen
}
bool bleOtaReport(const String &s) { return notify(ctrlHandle, s.c_str(), s.length()); }

void bleHello() { greet = true; }

// So viel, wie gerade in die Puffer passt; der Rest kommt beim nächsten Mal. Hält nie auf
static void sendLines()
{
    uint16_t c = connection;
    size_t size = constrain((c != NONE ? ble_att_mtu(c) : 23) - 3, 20, 244);
    xSemaphoreTake(txLock, portMAX_DELAY);
    if (c == NONE) { txQueue.clear(); txSent = 0; }
    for (int packets = 0; !txQueue.empty() && packets < 6;) {
        std::string &line = txQueue.front();
        size_t n = std::min(size, line.size() - txSent);
        if (!notify(txHandle, line.data() + txSent, n)) break;       // Puffer voll
        packets++;
        txSent += n;
        if (txSent >= line.size()) { txQueue.pop_front(); txSent = 0; }
    }
    xSemaphoreGive(txLock);
}

void blePoll(void (*handler)(const std::string &))
{
    std::string &line = rxLine;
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
    if (connection != NONE && !secured && millis() - connectedAt > (pairCode >= 0 ? MAX_PAIRING : MAX_UNSECURED)) {
        connectedAt = millis();
        ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    }
    static uint32_t checkedAt = 0;                // sicherheitshalber: nie unsichtbar bleiben
    if (synced && !stopping && millis() - checkedAt > 3000) {
        checkedAt = millis();
        ble_gap_conn_desc d;
        if (connection != NONE && ble_gap_conn_find(connection, &d) == BLE_HS_ENOTCONN) { secured = false; connection = NONE; }
        if (connection == NONE && !ble_gap_adv_active()) restartAdvertising = true;
    }
    if (restartAdvertising) { restartAdvertising = false; delay(200); advertise(); }
    if (toldAsleep && !bleShortVisit && !displayOff && bleConnected()) greet = true;       // Display ging während der Kontrolle an
    if (greet) {
        greet = false;
        toldAsleep = bleShortVisit;
        state.phoneApp = state.phoneNav = state.phoneMap = false;                   // bis sich die App meldet
        std::string hello = std::string("{\"t\":\"ver\",\"fw\":\"2v20\",\"hw\":\"SMARTWATCH\",\"app\":\"") + FW_VERSION + "\"" +
                            (bleShortVisit ? ",\"sleep\":true}" : "}") + "\r\n";
        xSemaphoreTake(txLock, portMAX_DELAY);    // vor allem anderen und auch bei voller Schlange: Sonst hält die App uns für schlafend
        size_t first = txSent ? 1 : 0;            // eine angefangene Zeile geht zu Ende
        for (size_t i = txQueue.size(); i-- > first;)             // eine ältere Begrüssung käme sonst danach und gälte
            if (!txQueue[i].compare(0, 10, "{\"t\":\"ver\"")) txQueue.erase(txQueue.begin() + i);
        txQueue.insert(txQueue.begin() + first, hello);
        xSemaphoreGive(txLock);
        if (!bleShortVisit) reportSend();
        if (state.battery >= 0) bleSend("{\"t\":\"status\",\"bat\":" + String(state.battery) + "}");
    }
    sendLines();
}
