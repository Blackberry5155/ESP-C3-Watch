// Schlaf bei dunklem Display. Der Speicher bleibt erhalten, Bluetooth ist aus. Geweckt wird durch die BOOT-Taste,
// einen Anruf (listen.cpp) oder den Timer; alle 5 Minuten holt die Uhr neue Nachrichten vom Handy, in der Ruhezeit alle 30.
#include <esp_sleep.h>
#include <driver/gpio.h>
#include "lvgl_v8_port.h"
#include "app.h"

static const gpio_num_t BOOT = GPIO_NUM_0;
static const uint32_t CHECK_EVERY = 5 * 60 * 1000, CHECK_QUIET = 30 * 60 * 1000, LISTEN_EVERY = 10000;      // Millisekunden
static const uint32_t FIND_PHONE = 25000, FIND_AGAIN = 10000, GREETING = 20000, QUIET = 3000, MAX_VISIT = 45000;
static unsigned naps = 0;
unsigned napCount() { return naps; }
static uint32_t checkEvery() { return quietTime() ? CHECK_QUIET : CHECK_EVERY; }

static uint32_t quietFor()                        // 0 = nicht schlafen
{
    if (vibrating() || netOn() || filesActive() || mapLoading() || backgroundBusy() || transferBusy() || photoBusy() || filesDecoding() || drawSaving() || webBusy() || playerPlaying() || recorderActive() || !bleIdle()) return 0;
    lvgl_port_lock(-1);
    uint32_t ms = uiQuietFor();
    lvgl_port_unlock();
    return ms;
}

static bool doze(uint32_t ms)                     // false = doch nicht geschlafen
{
    lvgl_port_lock(-1);                           // nichts zeichnen, nichts über I2C lesen
    if (!displayOff || !uiQuietFor()) {           // seit der letzten Prüfung ging das Display an
        lvgl_port_unlock();
        return false;
    }
    gpio_sleep_sel_dis(BOOT);
    gpio_wakeup_enable(BOOT, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
    esp_sleep_enable_timer_wakeup(ms * 1000ULL);
    esp_light_sleep_start();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
    gpio_wakeup_disable(BOOT);
    gpio_set_intr_type(BOOT, GPIO_INTR_DISABLE);  // bliebe sonst stehen, siehe bootPinBegin()
    lvgl_port_unlock();
    naps++;
    delay(2);
    return true;
}

static void phoneOff(uint32_t every)              // abmelden, dann merkt sich das Handy Neues bis zum nächsten Mal
{
    bleSend("{\"t\":\"nap\",\"m\":" + String((unsigned long)(every / 60000)) + "}");      // so viele Minuten höchstens
    for (uint32_t start = millis(); bleConnected() && millis() - start < 500; delay(5)) blePoll();
    if (!bleEnd()) reportRestart(WHY_BLE_OFF);                 // sollte nie vorkommen; sonst bliebe die Uhr ohne Verbindung
}

// Kurz verbinden: Neues holen, oder bei einem Anruf abwarten, was das Handy meldet. Danach ist Bluetooth noch an
static void visit()
{
    static unsigned missed = 0;                   // Handy ausser Reichweite: nur jedes dritte Mal lange suchen
    const uint32_t find = missed % 3 ? FIND_AGAIN : FIND_PHONE;
    bool found = false;
    bleShortVisit = true;
    if (!bleBegin()) reportRestart(WHY_BLE_ON);
    uint32_t start = millis(), connectedAt = 0;
    while (displayOff && millis() - start < MAX_VISIT) {
        blePoll();
        delay(5);
        if (!quietFor()) { if (vibrating()) continue; delay(20); continue; }
        uint32_t now = millis();
        if (!bleConnected()) {
            connectedAt = 0;
            if (now - start > find) break;
        } else if (!connectedAt) {
            connectedAt = now;
            found = true;
        } else if ((int32_t)(state.timeAt - start) < 0) {       // noch nicht begrüsst
            if (now - connectedAt > GREETING) break;
        } else if (now - state.timeAt > QUIET && now - state.lastAt > QUIET) {
            break;
        }
    }
    missed = found || !displayOff ? 0 : missed + 1;
    bleShortVisit = false;
}

static bool pressed()                             // BOOT gedrückt: warten, ob das Display angeht
{
    if (digitalRead(BOOT)) return false;
    for (uint32_t start = millis(); displayOff && (!digitalRead(BOOT) || millis() - start < 500);) delay(5);
    return !displayOff;
}

void napPoll()
{
    static uint32_t busyAt = 0;                   // am PC bleibt die Uhr wach, sonst verschwindet der USB-Anschluss
    // BOOT gedrückt: Es wird vielleicht ein langer Druck, dann soll Bluetooth nicht aus- und gleich wieder angehen
    if (!displayOff || !digitalRead(BOOT) || uiTest || Serial.isPlugged() || !quietFor()) busyAt = millis();
    if (millis() - busyAt < 1000) return;

    uint32_t every = checkEvery();
    phoneOff(every);
    bool listening = listenBegin();
    uint32_t checkedAt = millis();
    while (displayOff && !Serial.isPlugged() && !pressed()) {
        uint32_t quiet = quietFor(), sinceCheck = millis() - checkedAt;
        bool call = false;
        if (!quiet) { delay(10); continue; }      // Timer abgelaufen, vibriert noch ...
        every = min(every, checkEvery());         // Ruhezeit vorbei: wieder öfter. Beginnt sie erst, bleibt es beim Versprochenen
        if (sinceCheck < every) {
            if (!doze(min(min(quiet, LISTEN_EVERY), every - sinceCheck))) continue;
            if (pressed()) break;
            call = listening && listenForCall();
            if (!call) continue;
        }
        if (listening) listenEnd();
        visit();
        if (!displayOff) break;                   // Anruf oder BOOT: verbunden bleiben
        every = checkEvery();
        phoneOff(every);
        listening = listenBegin();
        checkedAt = millis();
    }
    if (listening) listenEnd();
    if (!bleBegin()) reportRestart(WHY_BLE_ON);
    if (bleConnected()) bleHello();               // war nur kurz angemeldet
    busyAt = millis();
}
