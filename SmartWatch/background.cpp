// Hintergrundbilder für das Zifferblatt: vom Handy fertig zugeschnitten, auf der SD-Karte unter /bilder.
#include <SD_MMC.h>
#include "app.h"

static const int W = 410, H = 502;
static const uint32_t BYTES = W * H * 2;
static const char *FOLDER = "/bilder";
static_assert(sizeof(lv_color_t) == 2 && LV_COLOR_16_SWAP, "Bilder sind RGB565 mit dem höheren Byte zuerst");

bool backgroundId(const String &id)               // 8 Zeichen 0-9 und a-f: daraus wird ein Dateiname
{
    if (id.length() != 8) return false;
    for (unsigned i = 0; i < 8; i++) if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
    return true;
}
static String pathOf(const String &id) { return String(FOLDER) + "/" + id + ".565"; }
static bool stored(const String &id)
{
    if (!SD_MMC.exists(pathOf(id))) return false;
    File f = SD_MMC.open(pathOf(id));
    bool ok = f && f.size() == BYTES;
    f.close();
    return ok;
}

// ---------- Anzeigen ----------
const lv_img_dsc_t *backgroundImage()
{
    static lv_img_dsc_t image;
    static uint8_t *pixels = nullptr;
    static String shown;
    static int shownDim = -1;
    if (!settings.bg.length()) { free(pixels); pixels = nullptr; shown = ""; return nullptr; }
    if (settings.bg == shown && settings.dim == shownDim) return &image;
    shown = "";
    if (!sdMount() || !stored(settings.bg)) return nullptr;
    if (!pixels) pixels = (uint8_t *)ps_malloc(BYTES);
    if (!pixels) return nullptr;
    File f = SD_MMC.open(pathOf(settings.bg));
    bool ok = f && f.read(pixels, BYTES) == BYTES;
    f.close();
    if (!ok) return nullptr;
    const uint32_t keep = (100 - settings.dim) * 256 / 100;
    if (settings.dim) for (uint32_t i = 0; i < BYTES; i += 2) {        // einmal abdunkeln statt bei jedem Zeichnen
        uint32_t c = pixels[i] << 8 | pixels[i + 1];
        c = ((c >> 11) * keep >> 8) << 11 | ((c >> 5 & 63) * keep >> 8) << 5 | ((c & 31) * keep >> 8);
        pixels[i] = c >> 8;
        pixels[i + 1] = c;
    }
    image.header.always_zero = 0;
    image.header.w = W;
    image.header.h = H;
    image.header.cf = LV_IMG_CF_TRUE_COLOR;
    image.data_size = BYTES;
    image.data = pixels;
    shown = settings.bg;
    shownDim = settings.dim;
    return &image;
}
void backgroundKeep(const String &ids)
{
    if (!sdMount()) return;
    std::vector<String> old;
    File dir = SD_MMC.open(FOLDER);
    if (!dir) return;
    while (File f = dir.openNextFile()) {
        String name = f.name();
        name = name.substring(name.lastIndexOf('/') + 1);
        f.close();
        String id = name.substring(0, 8);
        if (name.endsWith(".565") && id != settings.bg && ids.indexOf(id) < 0) old.push_back(name);
    }
    dir.close();
    for (const String &name : old) SD_MMC.remove(String(FOLDER) + "/" + name);
}

// ---------- Empfangen ----------
// Der Bluetooth-Task füllt nur den Speicher; an die SD-Karte geht loop().
// "IMG <Name> <Bytes>" -> "OK 0" oder gleich "DONE", wenn es das Bild schon gibt; Daten -> "OK <Bytes>"; "END" -> "DONE"
enum Phase { IDLE, ASKED, RECEIVING, COMPLETE };
static volatile Phase phase = IDLE;
static uint8_t *buffer = nullptr;                 // bleibt nach dem ersten Bild belegt (PSRAM)
static volatile uint32_t received = 0, lastAt = 0;
static uint32_t acked = 0;
static char incoming[9];

bool backgroundBusy() { return phase != IDLE; }
bool backgroundControl(const String &cmd)
{
    if (cmd.startsWith("IMG ")) {
        String id = cmd.substring(4, 12);
        if (phase == ASKED || phase == COMPLETE) { bleOtaReport("ERR Das letzte Bild wird noch gespeichert"); return true; }
        if (!backgroundId(id) || strtoul(cmd.c_str() + 12, nullptr, 10) != BYTES) { bleOtaReport("ERR Ungültiges Bild"); return true; }
        strcpy(incoming, id.c_str());
        received = acked = 0;
        lastAt = millis();
        phase = ASKED;
        return true;
    }
    if (phase != RECEIVING) return false;
    if (cmd == "END" && received == BYTES) phase = COMPLETE;
    else { phase = IDLE; bleOtaReport("ERR Bild ist unvollständig"); }
    return true;
}
bool backgroundData(const uint8_t *data, size_t length)
{
    if (phase != RECEIVING) return false;
    if (received + length > BYTES) return true;
    memcpy(buffer + received, data, length);
    received += length;
    lastAt = millis();
    if (received - acked >= 4096 || received == BYTES) { acked = received; bleOtaReport("OK " + String(received)); }
    return true;
}
static const char *save()                         // nullptr = gespeichert
{
    String path = pathOf(incoming), temp = path + ".neu";              // erst fertig geschrieben gilt das Bild
    SD_MMC.mkdir(FOLDER);
    File f = SD_MMC.open(temp, FILE_WRITE);
    bool ok = f && f.write(buffer, BYTES) == BYTES;
    f.close();
    if (ok) SD_MMC.remove(path);
    if (ok && SD_MMC.rename(temp, path)) return nullptr;
    SD_MMC.remove(temp);
    return "ERR Die SD-Karte ist voll oder defekt";
}
void backgroundPoll()
{
    if (phase == ASKED) {
        if (!sdMount()) { phase = IDLE; bleOtaReport("ERR Hintergrundbilder brauchen eine SD-Karte in der Uhr"); return; }
        if (stored(incoming)) { phase = IDLE; bleOtaReport("DONE"); return; }
        if (!buffer) buffer = (uint8_t *)ps_malloc(BYTES);
        if (!buffer) { phase = IDLE; bleOtaReport("ERR Zu wenig Speicher"); return; }
        phase = RECEIVING;
        bleOtaReport("OK 0");
    } else if (phase == COMPLETE) {
        const char *error = save();
        phase = IDLE;
        bleOtaReport(error ? error : "DONE");
    } else if (phase == RECEIVING && (!bleConnected() || millis() - lastAt > 20000)) {
        phase = IDLE;                             // Verbindung weg oder am Handy abgebrochen
    }
}
