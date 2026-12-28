// Akkuverlauf: ein Ringspeicher, der Schlaf, Tiefschlaf und Neustart übersteht. Das Handy holt ihn ab und zeichnet die Kurve.
#include "app.h"

static const uint32_t MAGIC = 0xBA77E101, FIRST_MINUTE = 28333333;    // 14. November 2023: davor ist die Uhr nicht gestellt
static const int ENTRIES = 360, PER_LINE = 60;
// Eintrag: Minuten seit FIRST_MINUTE (24 Bit), lädt (1 Bit), Prozent (7 Bit)
RTC_NOINIT_ATTR static uint32_t magic, count, start, ring[ENTRIES];

static uint32_t &at(uint32_t i) { return ring[(start + i) % ENTRIES]; }
static bool ready()
{
    if (magic == MAGIC && count <= ENTRIES && start < ENTRIES) return true;
    magic = MAGIC;                                // nach dem Einschalten steht Zufälliges darin
    count = start = 0;
    return false;
}
static uint32_t minuteOf(uint32_t entry) { return (entry >> 8) + FIRST_MINUTE; }

// Bei jeder Änderung, sonst alle 30 Minuten; höchstens alle 5, weil die Anzeige an der Grenze hin und her springt
void batteryLog(int percent, bool charging)
{
    uint32_t minute = time(nullptr) / 60;
    if (minute < FIRST_MINUTE || percent < 0 || percent > 100) return;
    if (ready() && count) {
        uint32_t last = at(count - 1);
        int32_t passed = minute - minuteOf(last);
        bool other = (last >> 7 & 1) != charging;
        if (passed >= 0 && !other && (passed < 5 || (passed < 30 && (int)(last & 127) == percent))) return;
        if (passed < 0 && passed > -5) return;    // das Handy hat die Uhr etwas zurückgestellt
        if (passed < 0) count = 0;                // die Zeit war falsch
    }
    if (count == ENTRIES) { start = (start + 1) % ENTRIES; count--; }
    at(count) = (minute - FIRST_MINUTE) << 8 | (uint32_t)charging << 7 | percent;
    count++;
    batteryReport();
}

void batteryReport()                              // alles, was das Handy noch nicht bestätigt hat
{
    if (!ready() || !state.phoneApp || !bleConnected()) return;
    for (uint32_t i = 0; i < count;) {
        String all;
        for (int n = 0; n < PER_LINE && i < count; n++, i++)
            all += (n ? "," : "") + String((unsigned long)minuteOf(at(i))) + ":" + String((int)(at(i) & 127)) + ":" + String((int)(at(i) >> 7 & 1));
        bleSend("{\"t\":\"battery\",\"v\":\"" + all + "\"}");
    }
}
void batteryDrop(uint32_t untilMinute)            // so weit hat es das Handy gespeichert
{
    if (!ready()) return;
    while (count > 1 && minuteOf(at(0)) <= untilMinute) { start = (start + 1) % ENTRIES; count--; }     // der letzte bleibt zum Vergleichen
}
