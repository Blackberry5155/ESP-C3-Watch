// Vibrationsmotor an GPIO18 (Speisung ALDO3 vom AXP2101). Läuft in einem eigenen Task, damit nichts wartet.
#include "app.h"

static const int MOTOR = 18;
static TaskHandle_t task = nullptr;
static volatile Vibration active = VIB_STOP;

// Millisekunden an, aus, an, aus ...; 0 beendet das Muster
static const uint16_t SHAPES[][7] = {
    { 0 },                                        // VIB_STOP
    { 120, 0 },                                   // VIB_SHORT
    { 200, 150, 200, 0 },                         // VIB_MESSAGE
    { 500, 250, 500, 250, 500, 0 },               // VIB_ALARM
    { 700, 500, 0 },                              // VIB_CALL, wird wiederholt
};

static void vibrateTask(void *)
{
    uint32_t cmd = VIB_STOP;
    for (;;) {
        active = VIB_STOP;
        xTaskNotifyWait(0, UINT32_MAX, &cmd, portMAX_DELAY);
    restart:
        active = (Vibration)cmd;
        int rounds = cmd == VIB_CALL ? 25 : 1;    // Anruf: höchstens 30 s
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
    pinMode(MOTOR, OUTPUT);
    digitalWrite(MOTOR, LOW);
    pmuRailOn(3);
    xTaskCreate(vibrateTask, "motor", 2560, nullptr, 2, &task);
}

void vibrate(Vibration v)
{
    if (!task || (v != VIB_STOP && !settings.vibration)) return;
    if (active == VIB_CALL && (v == VIB_SHORT || v == VIB_MESSAGE)) return;   // Anruf geht vor
    xTaskNotify(task, v, eSetValueWithOverwrite);
}
