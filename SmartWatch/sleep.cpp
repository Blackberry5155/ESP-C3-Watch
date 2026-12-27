// Tiefschlaf: alles aus. Nur BOOT (3 s halten) startet die Uhr wieder; alle 30 Minuten fragt sie kurz das Handy ab.
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <SD_MMC.h>
#include "lvgl_v8_port.h"
#include "app.h"

static const gpio_num_t BOOT = GPIO_NUM_0, MOTOR = GPIO_NUM_18;
static const int CHECK_EVERY = 30 * 60;           // Sekunden
static const uint32_t FIND_PHONE = 60000, MAX_CHECK = 90000, QUIET = 10000;     // Millisekunden

// Dieser Speicher bleibt im Tiefschlaf erhalten
RTC_DATA_ATTR static bool startNow = false, wantVibration = true;
RTC_DATA_ATTR static time_t nextCheck = 0;
RTC_DATA_ATTR static uint16_t used = 0;
RTC_DATA_ATTR static char stash[6000];            // Mitteilungen: Uhrzeit, Länge, Zeile vom Handy
struct Head { uint32_t at; uint16_t length; } __attribute__((packed));

static void keep(const std::string &line)
{
    size_t need = sizeof(Head) + line.size();
    if (need > sizeof(stash)) return;
    while (used + need > sizeof(stash)) {         // älteste verwerfen
        Head h;
        memcpy(&h, stash, sizeof(h));
        size_t drop = sizeof(h) + h.length;
        used -= drop;
        memmove(stash, stash + drop, used);
    }
    Head h = { (uint32_t)time(nullptr), (uint16_t)line.size() };
    memcpy(stash + used, &h, sizeof(h));
    memcpy(stash + used + sizeof(h), line.data(), line.size());
    used += need;
}

void sleepShowMissed()
{
    Settings before = settings;
    settings.vibration = settings.popup = false;  // hat schon vibriert
    for (size_t pos = 0; pos < used;) {
        Head h;
        memcpy(&h, stash + pos, sizeof(h));
        chatTime = h.at;
        gbHandleLine(std::string(stash + pos + sizeof(h), h.length));
        pos += sizeof(h) + h.length;
    }
    chatTime = 0;
    used = 0;
    settings = before;
}

static void powerDown(uint64_t us)
{
    digitalWrite(MOTOR, LOW);
    gpio_hold_en(MOTOR);                          // Motor bleibt sicher aus
    rtc_gpio_pullup_en(BOOT);
    rtc_gpio_pulldown_dis(BOOT);
    esp_sleep_enable_ext0_wakeup(BOOT, 0);
    esp_sleep_enable_timer_wakeup(us);
    Serial.flush();
    esp_deep_sleep_start();
}
static void sleepUntilCheck()
{
    int left = constrain((long)(nextCheck - time(nullptr)), 1L, (long)CHECK_EVERY);
    powerDown(left * 1000000ULL);
}

static bool bootHeld()                            // 3 s am Stück gedrückt?
{
    for (uint32_t start = millis(); millis() - start < BOOT_HOLD_MS; delay(10))
        if (digitalRead(BOOT)) return false;
    return true;
}

static uint32_t lastLine = 0;
static bool found = false;
static void onLine(const std::string &line)
{
    lastLine = millis();
    gbSetTime(line);
    if (!gbIsMessage(line)) return;
    keep(line);
    if (!found) vibrate(VIB_MESSAGE);
    found = true;
}

static void checkPhone()
{
    setCpuFrequencyMhz(80);
    batteryBeginAlone();
    bleShortVisit = true;
    bleBegin();
    uint32_t start = millis(), low = 0;
    bool was = false;
    while (millis() - start < MAX_CHECK) {
        blePoll(onLine);
        bool now = bleConnected();
        if (now && !was) lastLine = millis();
        was = now;
        if (now ? millis() - lastLine > QUIET : millis() - start > FIND_PHONE) break;
        if (digitalRead(BOOT)) low = 0;
        else if (!low) low = millis();
        else if (millis() - low > BOOT_HOLD_MS) { startNow = true; break; }
        delay(10);
    }
    delay(1500);                                  // Vibration fertig werden lassen
    bleEnd();
}

void sleepResume()
{
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP) return;
    rtc_gpio_deinit(BOOT);
    pinMode(BOOT, INPUT_PULLUP);
    if (startNow) { startNow = false; return; }   // während der Kontrolle geweckt: jetzt normal starten
    settings.vibration = wantVibration;
    vibrateBegin();
    if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER) {
        checkPhone();
        nextCheck = time(nullptr) + CHECK_EVERY;
        if (startNow) { vibrate(VIB_SHORT); delay(200); powerDown(1000); }
    } else if (bootHeld()) {
        vibrate(VIB_SHORT);
        return;
    }
    sleepUntilCheck();
}

void sleepNow(void (*screenPower)(bool))
{
    lvgl_port_lock(-1);                           // wird nicht mehr freigegeben
    screenPower(false);
    stepsSleep();
    wantVibration = settings.vibration;
    netEnable(false);
    bleEnd();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    SD_MMC.end();
    startNow = false;
    nextCheck = time(nullptr) + CHECK_EVERY;
    sleepUntilCheck();
}
