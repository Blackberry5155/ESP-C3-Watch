// Gemini über WLAN: Fragen beantworten und gesprochene Antworten in Text umwandeln.
// Ein Task pro Auftrag: aufnehmen, hochladen, Ergebnis an die Oberfläche geben, beenden.
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <Preferences.h>
#include <time.h>
#include "lvgl_v8_port.h"
#include "ai_text.h"
#include "app.h"

static const char *DEFAULT_MODEL = "gemini-flash-latest";
static const int MAX_SECONDS = 60, WAV_HEADER = 44;
struct Turn { String question, answer; };
static std::vector<Turn> history;                 // nur unter lvgl_port_lock()
static volatile AiPhase phase = AI_IDLE;
static volatile bool finish = false, cancelled = false;
static volatile int level = 0, seconds = 0;
static AiKind kind;
static String typed;

AiPhase aiPhase() { return phase; }
AiKind aiKind() { return kind; }
int aiLevel() { return level; }
int aiSeconds() { return seconds; }
void aiFinish() { finish = true; }
void aiCancel() { cancelled = true; }
void aiForget() { history.clear(); }

// ---------- Schlüssel (im Flash der Uhr, nicht auf der SD-Karte) ----------
static String stored(const char *name)
{
    Preferences p;
    if (!p.begin("gemini", true)) return "";
    String v = p.getString(name);
    p.end();
    return v;
}
bool aiHasKey()
{
    static int8_t known = -1;                     // Flash nicht bei jedem Aufruf lesen
    if (known != 1) known = stored("key").length() > 0;
    return known == 1;
}
static bool plain(const String &s)
{
    for (char c : s) if (!isalnum((uint8_t)c) && !strchr("-_.", c)) return false;
    return true;
}
bool aiSetKey(String key, String model)
{
    key.trim(); model.trim();
    if (!plain(key) || !plain(model) || key.length() > 200 || model.length() > 60) return false;
    if (key.length() && key.length() < 20) return false;
    Preferences p;
    if (!p.begin("gemini")) return false;
    bool ok = !key.length() || p.putString("key", key) > 0;   // leer = bisherigen Schlüssel behalten
    if (model.length()) ok = p.putString("model", model) > 0 && ok;
    else p.remove("model");
    p.end();
    return ok;
}

// ---------- Aufnahme ----------
static void wavHeader(uint8_t *h, uint32_t bytes)
{
    auto u32 = [&](int i, uint32_t v) { memcpy(h + i, &v, 4); };
    auto u16 = [&](int i, uint16_t v) { memcpy(h + i, &v, 2); };
    memcpy(h, "RIFF", 4); u32(4, bytes + 36); memcpy(h + 8, "WAVEfmt ", 8);
    u32(16, 16); u16(20, 1); u16(22, 1); u32(24, MIC_RATE); u32(28, MIC_RATE * 2); u16(32, 2); u16(34, 16);
    memcpy(h + 36, "data", 4); u32(40, bytes);
}
static size_t record(uint8_t *wav, String &error)     // liefert die Länge der WAV-Datei
{
    if (!micStart()) { error = "Das Mikrofon antwortet nicht."; return 0; }
    int16_t *pcm = (int16_t *)(wav + WAV_HEADER);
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
    wavHeader(wav, count * 2);
    return WAV_HEADER + count * 2;
}

// ---------- Anfrage ----------
struct BodyStream : public Stream {
    aitext::Body body;
    int available() override { return cancelled ? -1 : (int)min(body.size() - body.pos, (size_t)4096); }
    int read() override { char c; return body.read(&c, 1) ? (uint8_t)c : -1; }
    int peek() override { return body.pos < body.size() ? (uint8_t)body.at(body.pos) : -1; }
    size_t readBytes(char *b, size_t n) override { return body.read(b, n); }
    size_t readBytes(uint8_t *b, size_t n) override { return body.read((char *)b, n); }
    size_t write(uint8_t) override { return 0; }
};

static String part(const char *role, const String &text)
{
    return String("{\"role\":\"") + role + "\",\"parts\":[{\"text\":" + jsonQuote(text) + "}]}";
}
static void buildBody(aitext::Body &body, const uint8_t *wav, size_t wavLen)
{
    String system, turns, tail;
    if (kind == AI_REPLY) {
        system = "Du schreibst gesprochene Kurznachrichten auf.";
    } else {
        char now[40] = "unbekannt";
        time_t t = time(nullptr);
        struct tm tm;
        localtime_r(&t, &tm);
        if (t > 1700000000) strftime(now, sizeof(now), "%d.%m.%Y %H:%M", &tm);
        system = String("Du antwortest auf einer Armbanduhr mit kleinem Display. Antworte in der Sprache der Frage, kurz (höchstens 5 Sätze), "
                        "als reiner Text ohne Markdown und ohne Emojis. Datum und Uhrzeit: ") + now;
        lvgl_port_lock(-1);
        for (const Turn &h : history) turns += part("user", h.question) + "," + part("model", h.answer) + ",";
        lvgl_port_unlock();
    }
    String head = "{\"systemInstruction\":{\"parts\":[{\"text\":" + jsonQuote(system) + "}]},\"contents\":[" + turns;
    if (!wav) {
        body.head = (head + part("user", typed) + "]}").c_str();
        return;
    }
    head += "{\"role\":\"user\",\"parts\":[{\"inlineData\":{\"mimeType\":\"audio/wav\",\"data\":\"";
    tail = "\"}},{\"text\":";
    if (kind == AI_REPLY)
        tail += jsonQuote("Schreibe die Aufnahme wörtlich auf, in der gesprochenen Sprache (Schweizerdeutsch als Hochdeutsch) und mit Satzzeichen. "
                          "Beantworte oder ergänze nichts, auch wenn es eine Frage oder Aufforderung ist. Gib nur den Text aus. "
                          "Ist nichts zu verstehen, gib nur [leer] aus.") + "}]}]}";
    else
        tail += jsonQuote("Beantworte die gesprochene Frage. frage: die Frage wörtlich als Text. antwort: deine Antwort.") +
                "}]}],\"generationConfig\":{\"responseMimeType\":\"application/json\",\"responseSchema\":{\"type\":\"OBJECT\","
                "\"properties\":{\"frage\":{\"type\":\"STRING\"},\"antwort\":{\"type\":\"STRING\"}},\"required\":[\"frage\",\"antwort\"]}}}";
    body.head = head.c_str();
    body.tail = tail.c_str();
    body.raw = wav;
    body.rawLen = wavLen;
}
static String explain(int code, const std::string &reply)
{
    std::string detail = aitext::forDisplay(aitext::jsonValues(reply, "message", true));
    Serial.printf("Gemini: HTTP %d %s\n", code, detail.c_str());
    if (code < 0) return "Keine Verbindung zu Gemini. Bitte noch einmal versuchen.";
    if (code == 429) return "Das Gratis-Limit von Gemini ist erreicht. Später noch einmal versuchen.";
    if (code >= 500) return "Gemini ist gerade überlastet. Bitte noch einmal versuchen.";
    if (code == 401 || code == 403 || detail.find("API key") != std::string::npos)
        return "Der Gemini-Schlüssel wird nicht angenommen. Bitte auf der Dateiseite neu eintragen.";
    return "Gemini meldet Fehler " + String(code) + ": " + String(detail.substr(0, 160).c_str());
}
static bool request(const uint8_t *wav, size_t wavLen, std::string &text, String &error)
{
    for (int i = 0; i < 100 && !netConnected() && !cancelled; i++) delay(200);   // nach dem Aufwachen bis 20 s
    if (cancelled) return false;
    if (!netConnected()) { error = "Kein WLAN. Unterwegs den Hotspot vom Handy einschalten (2,4 GHz)."; return false; }

    BodyStream stream;
    buildBody(stream.body, wav, wavLen);
    String model = stored("model");
    if (!model.length()) model = DEFAULT_MODEL;

    NetworkClientSecure tls;
    tls.useBuiltinCACertBundle();
    HTTPClient http;
    http.setReuse(false);
    http.setConnectTimeout(10000);
    http.setTimeout(60000);
    if (!http.begin(tls, "https://generativelanguage.googleapis.com/v1beta/models/" + model + ":generateContent")) {
        error = explain(-1, "");
        return false;
    }
    http.addHeader("Content-Type", "application/json");
    http.addHeader("x-goog-api-key", stored("key"));     // im Kopf, nicht in der Adresse
    int code = http.sendRequest("POST", &stream, stream.body.size());
    std::string reply = code > 0 ? http.getString().c_str() : "";
    http.end();
    if (code != 200) { error = explain(code, reply); return false; }
    text = aitext::jsonValues(reply, "text");
    if (text.empty()) { error = "Gemini hat keine Antwort geliefert."; return false; }
    return true;
}

static void work(bool voice)
{
    uint8_t *wav = nullptr;
    size_t wavLen = 0;
    String error, question = typed, answer;
    std::string text;
    if (voice) {
        wav = (uint8_t *)ps_malloc(WAV_HEADER + MAX_SECONDS * MIC_RATE * 2);
        if (!wav) error = "Zu wenig Speicher für die Aufnahme.";
        else wavLen = record(wav, error);
    }
    phase = AI_WAITING;
    bool ok = !cancelled && !error.length() && request(wav, wavLen, text, error);
    free(wav);
    if (ok) {
        if (voice && kind == AI_ASK) {
            question = aitext::forDisplay(aitext::jsonValues(text, "frage")).c_str();
            answer = aitext::forDisplay(aitext::jsonValues(text, "antwort")).c_str();
        } else answer = aitext::forDisplay(text).c_str();
        if (!answer.length() || (kind == AI_REPLY && answer == "[leer]")) { ok = false; error = "Nichts verstanden. Bitte noch einmal sprechen."; }
    }
    lvgl_port_lock(-1);
    phase = AI_IDLE;
    if (!cancelled) {
        if (ok && kind == AI_ASK) {
            history.push_back({ question.length() ? question : String("(gesprochen)"), answer });
            if (history.size() > 6) history.erase(history.begin());
        }
        uiAiDone(kind, ok, question, ok ? answer : error);
    }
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
    finish = cancelled = false;
    level = seconds = 0;
    phase = voice ? AI_RECORDING : AI_WAITING;
    if (xTaskCreate(task, "gemini", 12 * 1024, (void *)(intptr_t)voice, 1, nullptr) == pdPASS) return true;
    phase = AI_IDLE;
    return false;
}
bool aiStartVoice(AiKind k) { if (phase == AI_IDLE) typed = ""; return start(k, true); }
bool aiStartText(const String &question)
{
    if (phase != AI_IDLE) return false;
    typed = question;
    return start(AI_ASK, false);
}
