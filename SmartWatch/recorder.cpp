// Aufnahmen mit dem Mikrofon der Uhr: WAV mit 16 kHz und 16 Bit im Ordner /aufnahmen auf der SD-Karte.
// Zwei Tasks: Der eine holt den Ton lückenlos ab, der andere schreibt ihn. Die Karte braucht manchmal lange.
#include <SD_MMC.h>
#include <atomic>
#include "app.h"

static const uint32_t ROOM = 4 * MIC_RATE, BLOCK = 4096;          // Vorrat und Portion für die Karte, in Messwerten
static const uint32_t LONGEST = 2 * 60 * 60 * MIC_RATE, HEAD_EVERY = 10 * MIC_RATE;
static std::atomic<bool> active{ false }, finish{ false }, listening{ false };
static std::atomic<uint32_t> heard{ 0 }, written{ 0 };
static std::atomic<int> level{ 0 };
static std::atomic<const char *> problem{ nullptr };
static int16_t *ring;
static int peak;
static char path[64];

// Leises lauter machen, höchstens viermal; Lautes bleibt, wie es ist
static void louder(int16_t *pcm, int n, int &envelope, int &gain)      // gain: 256 = unverändert
{
    int loud = 0;
    for (int i = 0; i < n; i++) loud = max(loud, abs((int)pcm[i]));
    peak = max(peak, loud);
    envelope = max(loud, envelope - envelope / 128);
    const int wanted = constrain(20000 * 256 / max(envelope, 1), 256, 1024), before = gain;
    gain = wanted < gain ? wanted : min(wanted, gain + 4);
    for (int i = 0; i < n; i++) pcm[i] = constrain((int)pcm[i] * (wanted < before ? gain : before + (gain - before) * i / n) / 256, -32768, 32767);
    level = max(min(loud * gain / 256, 32767), level * 9 / 10);
}
static void listenTask(void *)
{
    int16_t part[256];
    int empty = 0, envelope = 20000, gain = 256;
    while (!finish) {
        const int n = micRead(part, 256);
        if (n <= 0) { if (++empty > 5) { problem = "Das Mikrofon antwortet nicht mehr."; break; } continue; }
        empty = 0;
        louder(part, n, envelope, gain);
        const uint32_t at = heard;
        if (at - written + n > ROOM) continue;    // die Karte hängt: lieber eine Lücke als gar nichts
        for (int i = 0; i < n; i++) ring[(at + i) % ROOM] = part[i];
        heard = at + n;
    }
    listening = false;
    vTaskDelete(nullptr);
}
static bool writeHead(File &f, uint32_t samples)
{
    uint8_t h[44];
    auto put = [&](int at, uint32_t v, int n) { while (n--) { h[at++] = v; v >>= 8; } };
    memcpy(h, "RIFF", 4);
    put(4, 36 + samples * 2, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    put(16, 16, 4);
    put(20, 1, 2);
    put(22, 1, 2);
    put(24, MIC_RATE, 4);
    put(28, MIC_RATE * 2, 4);
    put(32, 2, 2);
    put(34, 16, 2);
    memcpy(h + 36, "data", 4);
    put(40, samples * 2, 4);
    if (!f.seek(0) || f.write(h, 44) != 44) return false;
    f.flush();                                    // auch nach einem Absturz ist da, was bis hier kam
    return f.seek(44 + samples * 2);
}
static bool newFile()
{
    if (!sdMount()) return false;
    SD_MMC.mkdir(RECORDINGS);
    const time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year >= 124) {
        strftime(path, sizeof(path), (String(RECORDINGS) + "/%Y-%m-%d %H.%M.%S.wav").c_str(), &t);
        if (!SD_MMC.exists(path)) return true;
    }
    for (int i = 1;; i++) {
        snprintf(path, sizeof(path), "%s/Aufnahme %d.wav", RECORDINGS, i);
        if (!SD_MMC.exists(path)) return true;
    }
}
static const char *record(File &f)                // nullptr = hat geklappt
{
    static const char *FULL = "Die SD-Karte ist voll oder defekt.";
    if (!f || !writeHead(f, 0)) return FULL;
    if (!micStart()) return "Das Mikrofon antwortet nicht.";
    const char *error = nullptr;
    uint32_t safe = 0;
    listening = true;
    if (xTaskCreatePinnedToCore(listenTask, "mikrofon", 4096, nullptr, 6, nullptr, 0) != pdPASS) { listening = false; error = "Zu wenig Speicher."; }
    while (!error) {
        const bool all = !listening;              // vor dem Zählen fragen: danach kommt nichts mehr dazu
        const uint32_t done = written, at = done % ROOM, n = min(min((uint32_t)heard - done, BLOCK), ROOM - at);
        if (!n && all) break;
        if (n < BLOCK && !all && at + n < ROOM) { delay(20); continue; }
        if (f.write((const uint8_t *)(ring + at), n * 2) != n * 2) { error = FULL; break; }
        written = done + n;
        if (written - safe >= HEAD_EVERY) { safe = written; if (!writeHead(f, safe)) error = FULL; }
        if (written >= LONGEST) finish = true;
    }
    finish = true;
    while (listening) delay(5);
    micStop();
    if (!writeHead(f, written) && !error) error = FULL;
    return error ? error : problem.load();
}
static void work()
{
    const char *error = nullptr;
    ring = (int16_t *)ps_malloc(ROOM * 2);
    if (!ring) error = "Zu wenig Speicher.";
    else if (!newFile()) error = "Für Aufnahmen braucht die Uhr eine SD-Karte.";
    else {
        File f = SD_MMC.open(path, FILE_WRITE);
        error = record(f);
        f.close();
        if (written < MIC_RATE / 2) { SD_MMC.remove(path); if (!error) error = "Die Aufnahme war zu kurz."; }
        else if (peak < 50 && !error) error = "Vom Mikrofon kam kein Ton.";
    }
    free(ring);
    ring = nullptr;
    problem = error;
    active = false;
}
static void recordTask(void *)
{
    work();
    vTaskDelete(nullptr);
}

bool recorderStart()
{
    if (active || aiPhase() == AI_RECORDING) return false;
    finish = false;
    heard = written = 0;
    level = peak = 0;
    problem = nullptr;
    path[0] = 0;
    active = true;
    if (xTaskCreatePinnedToCore(recordTask, "aufnahme", 8192, nullptr, 2, nullptr, 0) == pdPASS) return true;
    active = false;
    return false;
}
void recorderStop() { finish = true; }
void recorderEnd() { finish = true; for (int i = 0; i < 300 && active; i++) delay(10); }
bool recorderActive() { return active; }
int recorderSeconds() { return heard / MIC_RATE; }
int recorderLevel() { return level; }
const char *recorderError() { return active ? nullptr : problem.exchange(nullptr); }
bool recorderWrites(const String &file) { return active && file.equalsIgnoreCase(path); }
