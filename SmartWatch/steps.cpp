// Schrittzähler: der Bewegungssensor QMI8658 zählt selbst, auch wenn Display und Prozessor sparen.
#include <Preferences.h>
#include <driver/i2c_master.h>
#include <time.h>
#include "app.h"

static i2c_master_dev_handle_t imu = nullptr;
static Preferences prefs;
struct Saved { int day, steps, unsent; int64_t lastStep; };
static Saved saved = { 0, 0, 0, 0 };
struct Day { int day, steps; };
static const int KEEP = 14;
static Day days[KEEP] = {};                        // abgeschlossene Tage, neuester zuerst
static uint32_t lastCounter = 0, pending = 0;     // pending: gezählt, bevor die Uhrzeit bekannt war

static bool wr(uint8_t reg, uint8_t v)
{
    uint8_t b[2] = { reg, v };
    return i2c_master_transmit(imu, b, 2, 50) == ESP_OK;
}
static int rd(uint8_t reg)
{
    uint8_t v;
    return i2c_master_transmit_receive(imu, &reg, 1, &v, 1, 50) == ESP_OK ? v : -1;
}
static bool waitDone(bool set)                    // STATUSINT Bit 7: Befehl fertig
{
    for (int i = 0; i < 100; i++) {
        int v = rd(0x2D);
        if (v >= 0 && ((v & 0x80) != 0) == set) return true;
        delay(1);
    }
    return false;
}
static bool command(uint8_t cmd) { return wr(0x0A, cmd) && waitDone(true) && wr(0x0A, 0x00) && waitDone(false); }
static bool configure(const uint8_t (&cal)[8])    // CAL1_L .. CAL4_H, dann "Schrittzähler einrichten"
{
    for (int i = 0; i < 8; i++) if (!wr(0x0B + i, cal[i])) return false;
    return command(0x0D);
}

bool stepsBegin()
{
    prefs.begin("schritte");
    if (prefs.getBytesLength("s") == sizeof(saved)) prefs.getBytes("s", &saved, sizeof(saved));
    if (prefs.getBytesLength("h") == sizeof(days)) prefs.getBytes("h", days, sizeof(days));

    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_master_get_bus_handle(0, &bus) != ESP_OK) return false;
    for (uint8_t address : { 0x6B, 0x6A }) {
        if (i2c_master_probe(bus, address, 50) != ESP_OK) continue;
        i2c_device_config_t cfg = {};
        cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        cfg.device_address = address;
        cfg.scl_speed_hz = 400000;
        if (i2c_master_bus_add_device(bus, &cfg, &imu) != ESP_OK) { imu = nullptr; continue; }
        if (rd(0x00) == 0x05) break;
        i2c_master_bus_rm_device(imu);
        imu = nullptr;
    }
    bool ok = imu != nullptr;
    if (ok) {
        wr(0x60, 0xB0);                           // Neustart des Sensors
        delay(30);
        // Werte bei 62,5 Hz: Fenster 50, Spitze-Spitze 200 mg, Spitze 100 mg | höchstens 200, mindestens
        // 20 Messungen pro Schritt, zählt ab 10 Schritten am Stück, meldet alle 4 Schritte
        ok = wr(0x02, 0x40) && wr(0x08, 0x00) && wr(0x09, 0x80) && wr(0x03, 0x07) &&
             configure({ 50, 0, 200, 0, 100, 0, 0x02, 0x01 }) &&
             configure({ 200, 0, 20, 10, 0, 4, 0x02, 0x02 }) &&
             wr(0x08, 0x01) && wr(0x09, 0x90);
        if (!ok) imu = nullptr;
    }
    state.steps = ok ? saved.steps : -1;
    if (!ok) Serial.println("Schrittzaehler: Sensor antwortet nicht");
    return ok;
}

void stepsReport()                                // Tag und Gesamtzahl, darum darf auch einmal eine Meldung fehlen
{
    if (!imu || !saved.day || !bleConnected()) return;
    bleSend("{\"t\":\"steps\",\"d\":" + String(saved.day) + ",\"n\":" + String(saved.steps) + "}");
    saved.unsent = 0;
}
void stepDaysReport()
{
    String all;
    for (const Day &d : days) if (d.day) all += (all.length() ? "," : "") + String(d.day) + ":" + String(d.steps);
    if (all.length()) bleSend("{\"t\":\"stepDays\",\"v\":\"" + all + "\"}");
}
static void dayDone()
{
    if (!saved.day) return;
    memmove(days + 1, days, sizeof(Day) * (KEEP - 1));
    days[0] = { saved.day, saved.steps };
    prefs.putBytes("h", days, sizeof(days));
}
static void save() { prefs.putBytes("s", &saved, sizeof(saved)); }

void stepsPoll()                                  // alle 3 s aus dem LVGL-Timer, im Schlaf seltener
{
    if (!imu) return;
    int a = rd(0x5A), b = rd(0x5B), c = rd(0x5C);
    if (a >= 0 && b >= 0 && c >= 0) {
        uint32_t counter = a | b << 8 | c << 16;
        uint32_t d = counter >= lastCounter ? counter - lastCounter : counter;
        static uint32_t polledAt = 0;
        if (d < 200 + (millis() - polledAt) / 250) pending += d;     // mehr als 4 pro Sekunde geht nicht: Lesefehler
        polledAt = millis();
        lastCounter = counter;
    }
    time_t now = time(nullptr);
    static uint32_t savedAt = 0, sentAt = 0;
    static bool dirty = false;
    if (now > 1700000000) {
        struct tm tm;
        localtime_r(&now, &tm);
        int day = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday;
        if (day != saved.day) { stepsReport(); dayDone(); saved.day = day; saved.steps = 0; dirty = true; }
        if (pending) {
            bool before = saved.steps < settings.goal;
            saved.steps += pending;
            saved.unsent += pending;
            saved.lastStep = now;
            pending = 0;
            dirty = true;
            if (before && saved.steps >= settings.goal) uiGoalReached();
        }
        if (saved.unsent && bleConnected() && (!sentAt || millis() - sentAt > 600000)) { stepsReport(); sentAt = millis(); dirty = true; }
    }
    state.steps = saved.steps + pending;
    if (dirty && millis() - savedAt > 300000) { save(); savedAt = millis(); dirty = false; }
}

void stepsSleep()
{
    if (!imu) return;
    stepsPoll();
    save();
    wr(0x08, 0x00);                               // Messung aus
    wr(0x02, 0x41);                               // Sensor in Ruhe; stepsBegin() startet ihn neu
}

void stepsDiag()
{
    if (!imu) { Serial.println("Schritte: kein Sensor"); return; }
    int16_t v[3];
    for (int i = 0; i < 3; i++) v[i] = (int16_t)(rd(0x35 + 2 * i) | rd(0x36 + 2 * i) << 8);
    Serial.printf("Schritte: %d heute, Zaehler %u, Beschleunigung %d %d %d mg, CTRL7/8 %02x %02x\n", state.steps,
                  (unsigned)lastCounter, v[0] * 2000 / 32768, v[1] * 2000 / 32768, v[2] * 2000 / 32768, rd(0x08), rd(0x09));
}
