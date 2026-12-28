// Gemini und gesprochene Nachrichten über die Handy-App: Die Uhr nimmt auf und schickt den Ton über Bluetooth,
// das Handy macht Text daraus und fragt die Gemini-App. Ein Task pro Auftrag.
#include "lvgl_v8_port.h"
#include "adpcm.h"
#include "app.h"

static const int MAX_SECONDS = 60;
static const uint32_t MAX_WAIT = 150000;          // ms ohne Lebenszeichen vom Handy
static volatile AiPhase phase = AI_IDLE;
static volatile bool finish = false, cancelled = false, fresh = false, answered = false;
static volatile int level = 0, seconds = 0;
static volatile uint32_t acked = 0, heardAt = 0;
static uint32_t job = 0;
static AiKind kind;
static String typed, resultQuestion, resultText;  // Ergebnis nur unter lvgl_port_lock()
static bool resultOk;

AiPhase aiPhase() { return phase; }
AiKind aiKind() { return kind; }
int aiLevel() { return level; }
int aiSeconds() { return seconds; }
void aiFinish() { finish = true; }
void aiCancel() { cancelled = true; }
void aiForget() { fresh = true; }

void aiAck(uint32_t id, uint32_t offset) { if (id == job) { acked = offset; heardAt = millis(); } }
void aiResult(uint32_t id, const String &status, const String &question, const String &text)
{
    if (id != job || phase != AI_WAITING || answered) return;
    heardAt = millis();
    if (status == "note") { uiAiNote(kind, question, text); return; }
    resultOk = status == "ok";
    resultQuestion = question;
    resultText = text;
    answered = true;
}

static size_t record(int16_t *pcm, String &error) // liefert die Anzahl Messwerte
{
    if (!micStart()) { error = "Das Mikrofon antwortet nicht."; return 0; }
    int count = 0, peak = 0, empty = 0;
    const int limit = MAX_SECONDS * MIC_RATE;
    vTaskPrioritySet(nullptr, 3);                 // keine Lücken in der Aufnahme
    while (!finish && !cancelled && count < limit) {
        int n = micRead(pcm + count, min(256, limit - count));
        if (n <= 0) { if (++empty > 5) break; continue; }
        empty = 0;
        int loud = 0;
        for (int i = 0; i < n; i++) loud = max(loud, abs((int)pcm[count + i]));
        count += n;
        peak = max(peak, loud);
        level = max(loud, level * 9 / 10);
        seconds = count / MIC_RATE;
    }
    vTaskPrioritySet(nullptr, 1);
    micStop();
    Serial.printf("Aufnahme: %d ms, Spitze %d\n", count / (MIC_RATE / 1000), peak);
    if (count < MIC_RATE / 2) { error = "Die Aufnahme war zu kurz."; return 0; }
    if (peak < 50) { error = "Vom Mikrofon kommt kein Ton."; return 0; }
    return count;
}

static const uint32_t NOTHING = UINT32_MAX;
static String header(const char *type)
{
    return String("{\"t\":\"") + type + "\",\"id\":" + String(job) + ",\"k\":\"" + (kind == AI_ASK ? "ask" : "text") + "\",\"new\":" +
           (fresh ? "true" : "false");
}
// Das Handy bestätigt, bis wohin alles angekommen ist; bleibt das aus, ab dort noch einmal senden
static bool sendVoice(const uint8_t *data, size_t length, String &error)
{
    error = "Die Handy-App antwortet nicht.";
    acked = NOTHING;
    bleSend(header("voice") + ",\"n\":" + String((uint32_t)length) + "}");
    for (uint32_t start = millis(); acked == NOTHING; delay(10))
        if (cancelled || !bleConnected() || answered || millis() - start > 5000) return answered;
    uint32_t base = 0, next = 0, last = millis();
    int repeats = 0;
    while (base < length) {
        if (cancelled || !bleConnected()) return false;
        if (answered) return true;                // das Handy hat schon abgebrochen
        uint32_t a = acked, chunk = bleVoiceChunk();
        if (a > base && a <= length) { base = a; next = max(next, base); last = millis(); repeats = 0; }
        if (next < length && next - base < 8 * chunk) {
            uint32_t n = min(chunk, (uint32_t)length - next);
            bleSendVoice(next, data + next, n);
            next += n;
            continue;
        }
        if (millis() - last > 700) {
            if (++repeats > 10) return false;
            next = base;
            last = millis();
        }
        delay(3);
    }
    return true;
}

static void work(bool voice)
{
    String error, question = typed, text;
    int16_t *pcm = nullptr;
    size_t length = 0;
    if (voice) {
        pcm = (int16_t *)ps_malloc(MAX_SECONDS * MIC_RATE * 2);
        if (!pcm) error = "Zu wenig Speicher für die Aufnahme.";
        else length = adpcm::encodeAll(pcm, record(pcm, error), (uint8_t *)pcm);
    }
    answered = false;
    heardAt = millis();
    phase = AI_WAITING;
    bool sent = !cancelled && !error.length();
    if (sent && voice) sent = sendVoice((uint8_t *)pcm, length, error);
    else if (sent) bleSend(header("ask") + ",\"msg\":" + jsonQuote(typed) + "}");
    free(pcm);
    if (sent) {
        fresh = false;
        heardAt = millis();
        error = "";
        while (!answered && !cancelled && !error.length()) {
            delay(30);
            if (!bleConnected()) error = "Das Handy ist nicht mehr verbunden.";
            else if (millis() - heardAt > MAX_WAIT) error = "Das Handy hat nicht geantwortet.";
        }
    }
    if (cancelled) bleSend("{\"t\":\"cancel\",\"id\":" + String(job) + "}");
    lvgl_port_lock(-1);
    phase = AI_IDLE;
    bool ok = sent && answered && resultOk;
    if (sent && answered) { text = resultText; if (resultQuestion.length()) question = resultQuestion; }
    if (!cancelled) uiAiDone(kind, ok, question, text.length() ? text : error.length() ? error : String("Keine Antwort erhalten."));
    lvgl_port_unlock();
}
static void task(void *voice)
{
    work(voice != nullptr);                       // eigene Funktion: räumt alles auf, bevor der Task endet
    vTaskDelete(nullptr);
}
static bool start(AiKind k, bool voice)
{
    if (phase != AI_IDLE) return false;
    kind = k;
    finish = cancelled = answered = false;
    level = seconds = 0;
    job = newId();
    phase = voice ? AI_RECORDING : AI_WAITING;
    if (xTaskCreate(task, "sprache", 8 * 1024, (void *)(intptr_t)voice, 1, nullptr) == pdPASS) return true;
    phase = AI_IDLE;
    return false;
}
bool aiStartVoice(AiKind k) { if (recorderActive()) return false; if (phase == AI_IDLE) typed = ""; return start(k, true); }
bool aiStartText(const String &question)
{
    if (phase != AI_IDLE) return false;
    typed = question;
    return start(AI_ASK, false);
}
