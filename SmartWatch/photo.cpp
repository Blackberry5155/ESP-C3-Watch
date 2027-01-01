// Fotos aus Nachrichten: Erst wer „Foto ansehen“ antippt, lässt es vom Handy holen. Es kommt verkleinert als JPEG und
// bleibt nur im Arbeitsspeicher, solange man es ansieht. Vergrössert man es, kommt dasselbe noch einmal mit mehr Bildpunkten.
#include "lvgl_v8_port.h"
#include "ui_kit.h"

// Der Bluetooth-Task füllt nur den Speicher, den Rest macht loop().
// "PIC <Nummer> <Bytes>" -> "OK 0"; Daten -> "OK <Bytes>"; "END" -> "DONE"
// "MAP <z> <x> <y> <Bytes>": ebenso eine Kachel für die Karte (map.cpp)
enum Phase { IDLE, ASKED, RECEIVING, COMPLETE };
static const uint32_t MAX_BYTES = 400000, PATIENCE = 15000;
static volatile Phase phase = IDLE;
static volatile uint32_t wanted = 0;              // dieses Foto ist offen und noch nicht da; 0 = keines
static volatile uint32_t incoming = 0, total = 0, received = 0, lastAt = 0;
static uint32_t acked = 0;
static int tile[3];                               // incoming == 0: diese Kachel
static uint8_t *buffer = nullptr;
static uint32_t askedAt = 0;
static lv_obj_t *waiting;
static uint32_t opened = 0;                       // Nummer des offenen Fotos
static bool large = false;                        // wanted ist die grössere Fassung davon

bool photoBusy() { return phase != IDLE || wanted; }

// ---------- Empfangen ----------
bool photoControl(const String &cmd)
{
    if (cmd.startsWith("PIC ")) {
        char *end;
        const uint32_t id = strtoul(cmd.c_str() + 4, &end, 10), bytes = strtoul(end, nullptr, 10);
        if (phase == ASKED || phase == COMPLETE) bleOtaReport("ERR Das letzte Foto wird noch gelesen");
        else if (!id || id != wanted) bleOtaReport("ERR Das Foto ist an der Uhr nicht mehr offen");
        else if (!bytes || bytes > MAX_BYTES) bleOtaReport("ERR Ungültiges Foto");
        else { incoming = id; total = bytes; lastAt = millis(); phase = ASKED; }
        return true;
    }
    if (cmd.startsWith("MAP ")) {
        int z, x, y;
        unsigned bytes;
        if (phase == ASKED || phase == COMPLETE) bleOtaReport("ERR Die Uhr ist noch beschäftigt");
        else if (sscanf(cmd.c_str() + 4, "%d %d %d %u", &z, &x, &y, &bytes) != 4 || z < 0 || z > 18 || x < 0 || y < 0 || x >> z || y >> z ||
                 !bytes || bytes > MAX_BYTES) bleOtaReport("ERR Ungültige Kachel");
        else { tile[0] = z; tile[1] = x; tile[2] = y; incoming = 0; total = bytes; lastAt = millis(); phase = ASKED; }
        return true;
    }
    if (phase != RECEIVING) return false;
    const bool all = received == total;
    phase = cmd == "END" && all ? COMPLETE : IDLE;
    if (cmd == "END" && !all) bleOtaReport("ERR Das Foto ist unvollständig");
    return cmd == "END" || cmd == "STOP";
}
bool photoData(const uint8_t *data, size_t length)
{
    if (phase != RECEIVING) return false;
    if (received + length > total) return true;
    memcpy(buffer + received, data, length);
    received += length;
    lastAt = millis();
    if (received - acked >= 4096 || received == total) { acked = received; bleOtaReport("OK " + String((unsigned)received)); }
    return true;
}
void photoPoll()
{
    if (phase == ASKED) {
        free(buffer);
        buffer = (uint8_t *)ps_malloc(total);
        received = acked = 0;
        lastAt = millis();
        phase = buffer ? RECEIVING : IDLE;
        bleOtaReport(buffer ? "OK 0" : "ERR Zu wenig Speicher");
    } else if (phase == COMPLETE && !incoming) {
        if (!mapArrived(buffer, total, tile[0], tile[1], tile[2])) return;     // die letzte wird noch gelesen
        buffer = nullptr;
        phase = IDLE;
        bleOtaReport("DONE");
    } else if (phase == COMPLETE) {
        lvgl_port_lock(-1);
        if (incoming == wanted) { wanted = 0; (large ? pictureLarge : pictureData)(buffer, total); }      // gehört jetzt files.cpp
        else free(buffer);
        lvgl_port_unlock();
        buffer = nullptr;
        phase = IDLE;
        bleOtaReport("DONE");
    } else if (phase == RECEIVING && (!bleConnected() || millis() - lastAt > PATIENCE)) phase = IDLE;
    else if (phase == IDLE && buffer && millis() - lastAt > 2000) { free(buffer); buffer = nullptr; }
}

// ---------- Anzeigen (unter lvgl_port_lock()) ----------
static void fail(const char *text)
{
    wanted = 0;
    if (large) zoomNote("");                       // man sieht es ja, nur nicht ganz scharf
    else if (waiting) setText(waiting, text);
}
void photoShow(lv_obj_t *parent, uint32_t id)
{
    opened = id;
    large = false;
    waiting = pictureBegin(parent, "Foto wird geholt...");
    lv_obj_add_event_cb(waiting, [](lv_event_t *e) { if (lv_event_get_target(e) == waiting) { waiting = nullptr; if (!large) wanted = 0; } }, LV_EVENT_DELETE, nullptr);
    if (!bleConnected() || !state.phoneApp) return fail("Das Handy ist nicht verbunden.");
    wanted = id;
    askedAt = millis();
    bleSend("{\"t\":\"photo\",\"id\":" + String((unsigned)id) + "}");
}
bool photoWantLarge()
{
    if (phase != IDLE || wanted || !bleConnected() || !state.phoneApp) return false;
    large = true;
    askedAt = millis();
    wanted = opened;
    bleSend("{\"t\":\"photo\",\"id\":" + String((unsigned)opened) + ",\"big\":true}");      // eine ältere App schickt nochmals das kleine
    return true;
}
void photoDropLarge() { if (large) wanted = 0; }
void photoPhoneSays(uint32_t id, const String &text) { if (id && id == wanted) fail(text.c_str()); }
void photoTick()
{
    pictureTick();
    if (!wanted) return;
    if (phase == RECEIVING && incoming == wanted) {
        askedAt = millis();
        const String percent = String((unsigned)(received * 100 / total)) + " %";
        if (large) zoomNote(("Wird schärfer, " + percent).c_str());
        else setText(waiting, ("Foto wird geladen, " + percent).c_str());
    } else if (!bleConnected()) fail("Die Verbindung zum Handy ist weg.");
    else if (millis() - askedAt > PATIENCE) fail("Das Handy schickt das Foto nicht. Versuch es noch einmal.");
}
