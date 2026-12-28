// Fehlersuche ohne Kabel: Nach einem Absturz oder Hänger meldet die Uhr dem Handy, was war. Es steht dann im Protokoll
// der App. Es sind nur Namen und Adressen aus dem Programm, keine Inhalte.
#include <esp_core_dump.h>
#include "app.h"

volatile uint32_t loopAt = 0;
static const uint32_t HANGS = 30000, HANGS_SLEEP = 8000;                 // Millisekunden
static const uint32_t MARK = 0x4A46E201;
RTC_NOINIT_ATTR static uint32_t hung;             // übersteht den Neustart
static String text, last;
static bool odd = false;

void reportBegin()
{
    static const char *const NAMES[] = { "unbekannt", "eingeschaltet", "Taste", "Neustart", "Absturz", "Wachhund (Interrupt)",
        "Wachhund (Task)", "Wachhund", "Tiefschlaf", "Spannung zu tief", "SDIO", "USB" };
    int reason = esp_reset_reason();
    text = String("Start: ") + (reason < (int)(sizeof(NAMES) / sizeof(*NAMES)) ? String(NAMES[reason]) : String(reason));
    static const char *const WHY[] = { "Uhr hing", "Bluetooth ging nicht aus", "Bluetooth ging nicht an" };
    bool known = hung - MARK < 3;
    if (known) text += String(", ") + WHY[hung - MARK];
    String note = sleepNote(odd);
    if (note.length()) text += ", " + note;
    hung = 0;
    odd = odd || known || (reason >= ESP_RST_PANIC && reason <= ESP_RST_WDT) || reason == ESP_RST_BROWNOUT;
    last = text;
    if (esp_core_dump_image_check() != ESP_OK) return;
    odd = true;
    esp_core_dump_summary_t *s = (esp_core_dump_summary_t *)calloc(1, sizeof(*s));
    if (s && esp_core_dump_get_summary(s) == ESP_OK) {
        char part[48];
        snprintf(part, sizeof(part), ", Absturz in %.15s, Grund %u:", s->exc_task, (unsigned)s->ex_info.exc_cause);
        text += part;
        text += " " + String(s->exc_pc, HEX);         // die Prüfsumme sagt, zu welchem Programm die Adressen gehören
        for (uint32_t i = 0; i < s->exc_bt_info.depth && i < 16; i++) text += " " + String(s->exc_bt_info.bt[i], HEX);
        text += " in " + String((const char *)s->app_elf_sha256).substring(0, 9);
    }
    free(s);
    esp_core_dump_image_erase();
    last = text;
}
String reportLast() { return last; }
void reportRestart(uint32_t why)
{
    hung = MARK + why;
    ESP.restart();
}

static void showOdd()                             // nach einem ungewollten Start; mit PIN erst nach dem Entsperren
{
    if (!odd || lockActive()) return;
    odd = false;
    uiAlert("Ungewollter Neustart", "Bitte abfotografieren:\n" + String(FW_VERSION) + " " + last.substring(0, 330));
}

void reportSend()
{
    if (text.isEmpty()) return;
    bleSend("{\"t\":\"log\",\"m\":" + jsonQuote(String(FW_VERSION) + " " + text) + "}");
    text = "";
}

void reportWatch(bool screenOn)
{
    static uint32_t since = 0;                    // im Schlaf läuft loop() nicht: erst ab dem Einschalten zählen
    uint32_t now = millis();
    if (screenOn) showOdd();
    if (!screenOn || filesActive() || otaPercent() >= 0 || now - loopAt < 1000) { since = now; return; }
    if (now - since < (sleepWanted ? HANGS_SLEEP : HANGS)) return;
    if (sleepWanted) sleepPlan();
    reportRestart(WHY_HANG);
}
