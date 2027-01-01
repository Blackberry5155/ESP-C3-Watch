// Tiefschlaf: alles aus. Nur BOOT (3 s halten) startet die Uhr wieder, oder ein fälliger Wecker.
// Nachrichten holt sie erst danach; so lange hebt das Handy sie auf.
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <SD_MMC.h>
#include <Preferences.h>
#include "lvgl_v8_port.h"
#include "app.h"

static const gpio_num_t BOOT = GPIO_NUM_0, MOTOR = GPIO_NUM_18;
static const long RETIME = 30 * 60;               // Sekunden

// Dieser Speicher bleibt im Tiefschlaf erhalten
RTC_DATA_ATTR static bool wantVibration = true;
// Übersteht auch einen Neustart oder Absturz; nach dem Einschalten steht Zufälliges darin, darum die Kennzahlen
enum : uint32_t { WANTED = 0x5C81AF01, ASLEEP = 0x5C81AF02, CAUSE = 0x5C81B000 };
RTC_NOINIT_ATTR static uint32_t plan, retries, planVibration, planAlarm, planQuiet, step, since, firstReset;       // planAlarm: Zeit des nächsten Weckers, 0 = keiner

// gpio_wakeup_enable() stellt die Taste auf „meldet, solange gedrückt“. Das übersteht einen Neustart, und pinMode()
// schaltet daraus eine Unterbrechung ein: Wer BOOT hielt, legte damit einen Kern lahm, bis der Wachhund neu startete
void bootPinBegin()
{
    gpio_intr_disable(BOOT);
    gpio_set_intr_type(BOOT, GPIO_INTR_DISABLE);
    pinMode(BOOT, INPUT_PULLUP);
}

// Für die Fehlersuche: „step“ sagt, wie weit das Einschlafen kam, „since“, wann es begann
static const char *woke = nullptr;                // so kam die Uhr aus dem Tiefschlaf
static void powerDown(uint64_t us)                // 0 = ohne Timer
{
    plan = ASLEEP;
    digitalWrite(MOTOR, LOW);
    gpio_hold_en(MOTOR);                          // Motor bleibt sicher aus
    rtc_gpio_pullup_en(BOOT);
    rtc_gpio_pulldown_dis(BOOT);
    esp_sleep_enable_ext0_wakeup(BOOT, 0);
    if (us) esp_sleep_enable_timer_wakeup(us);
    Serial.flush();
    if (step == 6) step = 7;
    esp_deep_sleep_start();
}
// Ohne Wecker weckt nur die Taste. Mit Wecker wacht sie zwischendurch für einen Augenblick auf, ohne Bluetooth: Der
// Taktgeber im Tiefschlaf ist ungenau und wird bei jedem Einschlafen neu vermessen, sonst klingelte sie falsch
static void sleepOn()
{
    if (!planAlarm) powerDown(0);
    powerDown(constrain((long)(planAlarm - time(nullptr)), 1L, RETIME) * 1000000ULL);
}

static bool alarmDue() { return planAlarm && time(nullptr) >= (time_t)planAlarm - 2; }

static bool bootHeld()                            // 3 s am Stück gedrückt?
{
    for (uint32_t start = millis(); millis() - start < BOOT_HOLD_MS; delay(10))
        if (digitalRead(BOOT)) return false;
    return true;
}

// Kein Aufwachen, sondern ein Neustart. Gehört die Uhr in den Tiefschlaf, dann jetzt: So kommt sie auch dann hinein,
// wenn beim Abschalten etwas abstürzt
static bool failed = false;
static void afterRestart(int reason)
{
    uint32_t was = plan;
    plan = 0;
    failed = was == WANTED || was == ASLEEP;      // gilt nur, wenn die Uhr jetzt trotzdem normal startet
    if (reason == ESP_RST_POWERON || reason == ESP_RST_USB || (was != WANTED && was != ASLEEP)) return;
    if (was == WANTED) retries = 0;
    else if (++retries > 3) return;               // klappt nicht: lieber eine Uhr, die läuft
    wantVibration = planVibration != 0;
    pinMode(MOTOR, OUTPUT);
    firstReset = CAUSE + reason;
    bootPinBegin();                               // noch gedrückt? Sonst weckte die Taste sofort wieder
    for (uint32_t start = millis(); !digitalRead(BOOT) && millis() - start < 20000;) delay(10);
    sleepOn();
}
void sleepResume()
{
    int reason = esp_reset_reason();
    if (reason != ESP_RST_DEEPSLEEP) return afterRestart(reason);
    retries = 0;
    rtc_gpio_deinit(BOOT);
    bootPinBegin();
    if (alarmDue()) { alarmSince(planAlarm - 1); plan = 0; woke = "Wecker"; return; }        // normal starten, klingeln tut alarm.cpp
    if (esp_sleep_get_wakeup_cause() != ESP_SLEEP_WAKEUP_TIMER && bootHeld()) {
        settings.vibration = wantVibration;
        settings.quiet = planQuiet >> 31;
        settings.quietFrom = planQuiet >> 16 & 0x7FFF;
        settings.quietTo = planQuiet & 0xFFFF;
        vibrateBegin();
        vibrate(VIB_SHORT);
        plan = 0;
        woke = "Taste";
        return;
    }
    sleepOn();
}

void sleepPlan()
{
    planVibration = settings.vibration;
    planAlarm = alarmNext();
    planQuiet = (uint32_t)settings.quiet << 31 | settings.quietFrom << 16 | settings.quietTo;
    plan = WANTED;
}
// Merkt es sich zusätzlich im Flash: Das übersteht auch einen Stromausfall, dann gilt „plan“ nicht mehr
void sleepAnnounced()
{
    step = 1;
    sleepPlan();
}
void sleepHolding(bool on)
{
    step = firstReset = 0;
    since = time(nullptr);
    Preferences p;
    if (!p.begin("sleep")) return;
    if (on) p.putBool("on", true); else p.remove("on");
    p.end();
}
String sleepNote(bool &odd)
{
    Preferences p;
    bool wanted = p.begin("sleep") && p.getBool("on", false);
    if (wanted) p.remove("on");
    p.end();
    odd = false;
    uint32_t first = firstReset - CAUSE;               // schlief erst nach einem Absturz ein
    firstReset = 0;
    if (!wanted && !failed && !woke) return "";
    long slept = (long)((uint32_t)time(nullptr) - since);
    odd = !woke || first < 20 || (!strcmp(woke, "Wecker") && slept < 60);
    return (first < 20 ? "davor Startgrund " + String((unsigned)first) + ", " : String()) + String(woke ? woke : "statt Tiefschlaf") + ", Schritt " + String((unsigned)step) + ", nach " + String(slept) + " s, Weckgrund " +
           String((int)esp_sleep_get_wakeup_cause());
}
// Vor dem Tiefschlaf und vor einem Neustart: Display aus, Aufnahme und Schritte speichern, Verbindungen und SD-Karte
// schliessen. Bluetooth wird nur getrennt und nicht abgebaut: Der Funk geht danach ohnehin aus
static void shutDown(void (*screenPower)(bool))
{
    if (!displayOff) screenPower(false);
    step = 2;
    stepsSleep();
    recorderEnd();                                // vor der SD-Karte
    playerEnd();
    step = 3;
    wantVibration = settings.vibration;
    for (const uint32_t start = millis(); netEnable(false), netOn() && millis() - start < 1000;) delay(10);
    netEnable(false, true);
    step = 4;
    bleGoodbye();                                 // das Handy soll es sofort merken
    step = 5;
    SD_MMC.end();
    step = 6;
}
// Direkt in den Tiefschlaf, ohne Neustart. Stürzt dabei etwas ab, schläft die Uhr dank sleepPlan() nach dem Neustart ein
void sleepNow(void (*screenPower)(bool))
{
    lvgl_port_lock(-1);                           // wird nicht mehr freigegeben
    sleepPlan();
    shutDown(screenPower);
    retries = 0;
    sleepOn();
}
void restartNow(void (*screenPower)(bool))
{
    lvgl_port_lock(-1);
    plan = 0;                                     // wirklich starten, nicht schlafen
    shutDown(screenPower);
    ESP.restart();
}
