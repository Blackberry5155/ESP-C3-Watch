// Vibrationsmotor an GPIO18 (Speisung ALDO3 vom AXP2101). Läuft in einem eigenen Task, damit nichts wartet.
#include <driver/gpio.h>
#include "app.h"

static const int MOTOR = 18;
static TaskHandle_t task = nullptr;
static volatile Vibration active = VIB_STOP;

// Millisekunden an, aus, an, aus ...; 0 beendet das Muster
static const uint16_t SHAPES[][8] = {
    { 0 },                                        // VIB_STOP
    { 120, 0 },                                   // VIB_SHORT
    { 200, 150, 200, 0 },                         // VIB_MESSAGE
    { 500, 250, 500, 250, 500, 0 },               // VIB_ALARM
    { 700, 500, 0 },                              // VIB_CALL, wird wiederholt
    { 300, 200, 300, 200, 300, 200, 300, 0 },     // VIB_BATTERY: viermal
    { 700, 300, 700, 300, 700, 900, 0 },          // VIB_WAKE, wird wiederholt
};

static void vibrateTask(void *)
{
    uint32_t cmd = VIB_STOP;
    for (;;) {
        active = VIB_STOP;
        xTaskNotifyWait(0, UINT32_MAX, &cmd, portMAX_DELAY);
    restart:
        active = (Vibration)cmd;
        int rounds = cmd == VIB_CALL ? 25 : cmd == VIB_WAKE ? 40 : 1;    // Anruf: höchstens 30 s; den Wecker beendet alarm.cpp
        for (int r = 0; r < rounds; r++)
            for (int i = 0; SHAPES[active][i]; i++) {
                digitalWrite(MOTOR, i % 2 == 0);
                if (xTaskNotifyWait(0, UINT32_MAX, &cmd, pdMS_TO_TICKS(SHAPES[active][i])) == pdTRUE) {
                    digitalWrite(MOTOR, LOW);
                    goto restart;
                }
                digitalWrite(MOTOR, LOW);
            }
    }
}

void vibrateBegin()
{
    pmuRailOn(3);
    if (task) return;
    pinMode(MOTOR, OUTPUT);
    digitalWrite(MOTOR, LOW);
    gpio_hold_dis((gpio_num_t)MOTOR);             // war im Tiefschlaf festgehalten
    xTaskCreate(vibrateTask, "motor", 2560, nullptr, 2, &task);
}

bool vibrating() { return active != VIB_STOP || (task && digitalRead(MOTOR)); }
bool vibrate(Vibration v)
{
    if (!task || (v != VIB_STOP && v != VIB_WAKE && !settings.vibration)) return false;    // der Wecker weckt immer
    if ((v == VIB_SHORT || v == VIB_MESSAGE || v == VIB_BATTERY) && quietTime()) return false;
    if ((active == VIB_CALL || active == VIB_WAKE) && (v == VIB_SHORT || v == VIB_MESSAGE || v == VIB_BATTERY)) return false;   // die gehen vor
    if (active == VIB_BATTERY && (v == VIB_SHORT || v == VIB_MESSAGE)) return false;                    // zu Ende zählen lassen
    xTaskNotify(task, v, eSetValueWithOverwrite);
    return true;
}
void vibrateEnd(Vibration v) { if (active == v) vibrate(VIB_STOP); }
