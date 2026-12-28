// Seiten für den Browser aus dem Netz holen, direkt über das WLAN der Uhr. Ein eigener Task, die Oberfläche läuft weiter.
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>
#include <miniz.h>
#include "lvgl_v8_port.h"
#include "app.h"
#include "webload.h"

static const size_t MAX_PACKED = 1000000, MAX_BODY = 2000000, MAX_IMAGE = 3000000;
static const uint32_t MAX_TIME = 40000, SILENCE = 10000;          // Millisekunden

// gzip auspacken. false = kaputt; cut = länger als erlaubt
static bool unpack(uint8_t *&data, size_t &size, bool &cut)
{
    if (size < 18 || data[0] != 0x1F || data[1] != 0x8B || data[2] != 8) return false;
    const uint8_t flags = data[3];
    size_t at = 10;
    if (flags & 4) at += 2 + (data[10] | data[11] << 8);
    for (const int bit : { 8, 16 }) if (flags & bit) { while (at < size && data[at]) at++; at++; }
    if (flags & 2) at += 2;
    if (at >= size) return false;
    // Der eine Ausgabepuffer ist auch das Gedächtnis des Entpackers, darum gleich so gross wie nötig
    const size_t told = data[size - 4] | data[size - 3] << 8 | data[size - 2] << 16 | (size_t)data[size - 1] << 24;
    const size_t room = !cut && told && told < MAX_BODY ? told : MAX_BODY;
    uint8_t *out = (uint8_t *)ps_malloc(room + 1);
    tinfl_decompressor *t = (tinfl_decompressor *)ps_malloc(sizeof(tinfl_decompressor));
    bool ok = false;
    if (out && t) {
        tinfl_init(t);
        size_t in = size - at, made = room;
        const tinfl_status s = tinfl_decompress(t, data + at, &in, out, out, &made, TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
        ok = s == TINFL_STATUS_DONE || made;      // eine abgerissene Seite zeigen, so weit sie reicht
        cut = s != TINFL_STATUS_DONE;
        out[made] = 0;
        size = made;
    }
    free(t);
    if (!ok) { free(out); return false; }
    free(data);
    data = out;
    return true;
}

// Die letzte Verbindung bleibt kurz offen: Der nächste Verweis auf derselben Website spart so den Aufbau, gut eine Sekunde.
static NetworkClientSecure secure;
static NetworkClient plain;
static WebUrl peer;                               // wohin sie geht; leerer host = nirgends
static uint32_t usedAt = 0;
static const uint32_t KEEP = 20000;
static NetworkClient &line() { return peer.tls ? (NetworkClient &)secure : plain; }
static void hangUp() { secure.stop(); plain.stop(); peer.host.clear(); }

static void explain(WebLoad &job, const char *what, int code)
{
    char text[80];
    snprintf(text, sizeof(text), "%s %s%04X, Speicher %u/%u KB", what, code < 0 ? "-" : "", (unsigned)abs(code),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    job.detail = text;
    Serial.printf("Browser: %s\n", text);
}
static const char *dial(WebLoad &job, const WebUrl &u)            // nullptr = verbunden
{
    hangUp();
    job.step = "Suche die Website...";
    IPAddress ip;
    bool found = false;
    const uint32_t start = millis();
    for (int i = 0; i < 4 && !found && !job.cancel && millis() - start < 12000; i++) {          // gleich nach dem Einschalten klappt es oft noch nicht
        if (i) delay(400);
        found = Network.hostByName(u.host.c_str(), ip) == 1;
    }
    if (job.cancel) return "";
    if (!found) {
        IPAddress other;
        const bool online = Network.hostByName("pool.ntp.org", other) == 1;
        explain(job, "DNS", online);
        return online ? "Diese Adresse findet die Uhr nicht. Ist sie richtig geschrieben?" : "Das WLAN hat gerade kein Internet.";
    }
    job.step = "Verbinde...";
    int code = 0;
    for (int i = 0; i < 2; i++) {
        if (i) delay(500);
        if (job.cancel) return "";
        bool ok;
        if (u.tls) {
            secure.useBuiltinCACertBundle();
            secure.setHandshakeTimeout(15);
            secure.setConnectionTimeout(8000);
            ok = secure.connect(ip, u.port, u.host.c_str(), nullptr, nullptr, nullptr);
            char text[8];
            code = ok ? 0 : secure.lastError(text, sizeof(text));
        } else ok = plain.connect(ip, u.port, 8000);
        if (ok) { peer = u; return nullptr; }
        explain(job, u.tls && code != -1 ? "TLS" : "TCP", code);
        if (code == -0x2700 || code == -0x3000)   // falscher Name / unbekannter Aussteller
            return "Das Zertifikat dieser Website stimmt nicht. Zur Sicherheit öffnet die Uhr sie nicht.";
    }
    if (code == -0x7F00) return "Zu wenig Speicher für die sichere Verbindung. Starte die Uhr neu.";
    job.unreachable = true;
    if (code == -0x7780) return "Diese Website verlangt eine Verschlüsselung, die die Uhr nicht kann.";
    return u.tls && code != -1 ? "Die sichere Verbindung zu dieser Website klappt nicht." : "Die Website antwortet nicht.";
}
static const char *ask(WebLoad &job, const WebUrl &u, WebReader &in, bool image)
{
    NetworkClient &net = line();
    job.step = "Warte auf Antwort...";
    std::string ask = (job.body.empty() ? "GET " : "POST ") + u.path + " HTTP/1.1\r\nHost: " + u.host;
    if (u.port != (u.tls ? 443 : 80)) ask += ":" + std::to_string(u.port);
    ask += "\r\nUser-Agent: Mozilla/5.0 (Linux; ESP32-S3) SmartWatch/1.0\r\nAccept: ";
    ask += image ? "image/jpeg,image/png;q=0.9" : "text/html,application/xhtml+xml,text/plain;q=0.8,image/jpeg;q=0.5,image/png;q=0.5";
    ask += "\r\nAccept-Language: de,en;q=0.5\r\nAccept-Encoding: ";
    ask += image ? "identity" : "gzip";
    ask += "\r\nConnection: keep-alive\r\n";
    if (!job.body.empty()) ask += "Content-Type: application/x-www-form-urlencoded\r\nContent-Length: " + std::to_string(job.body.size()) + "\r\n";
    ask += "\r\n" + job.body;
    if (net.write((const uint8_t *)ask.data(), ask.size()) != ask.size()) { explain(job, "Senden", 0); return "Die Verbindung ist abgerissen."; }

    uint8_t *buffer = (uint8_t *)malloc(4096);
    if (!buffer) return "Zu wenig Speicher.";
    uint32_t last = millis();
    const char *error = nullptr;
    while (!in.done && !in.bad) {
        if (job.cancel) { error = ""; break; }
        const int n = net.available() > 0 ? net.read(buffer, 4096) : 0;
        if (n > 0) {
            in.feed(buffer, n);
            last = millis();
            job.got = in.size;
        } else {
            if (!net.connected()) break;
            if (millis() - last > SILENCE) { if (in.size) in.cut = true; break; }
            delay(5);
        }
        if (millis() - job.since > MAX_TIME) { if (in.size) in.cut = true; break; }
    }
    if (in.length >= 0 && in.size < (size_t)in.length) in.cut = true;
    free(buffer);
    if (error || !in.done || !in.keep || in.cut || in.bad) hangUp();
    usedAt = millis();
    if (error) return error;
    if (!in.bad && in.headed()) return nullptr;
    explain(job, "Antwort", in.status);
    return in.bad ? "Die Website antwortet nicht richtig." : "Die Website schickt keine Antwort.";
}
static const char *fetch(WebLoad &job, WebReader &in, bool image)          // nullptr = eine Antwort ist da
{
    WebUrl u;
    if (!webSplit(job.url, u)) return "Diese Adresse kann die Uhr nicht öffnen.";
    // Eine Eingabe nie über eine alte Verbindung: Reisst die ab, wäre unklar, ob sie angekommen ist
    if (job.body.empty() && !peer.host.empty() && peer.host == u.host && peer.port == u.port && peer.tls == u.tls && millis() - usedAt < KEEP && line().connected()) {
        const char *error = ask(job, u, in, image);
        if (!error || job.cancel) return error;
        in.restart();                             // inzwischen hat die Website sie geschlossen: neu verbinden
        job.detail.clear();
    }
    const char *error = dial(job, u);
    return error ? error : ask(job, u, in, image);
}
static void run(WebLoad &job)
{
    for (int hop = 0;; hop++) {
        WebReader in(job.image ? MAX_IMAGE : MAX_PACKED);
        job.error = fetch(job, in, job.image);
        if (job.error || job.cancel) return;
        std::string to;
        if (in.status >= 301 && in.status <= 308 && in.status != 304 && !in.location.empty()) to = webResolve(job.url, in.location);
        if (to.empty()) {
            if (in.size && in.encoding.find("gzip") != std::string::npos) {
                if (!unpack(in.body, in.size, in.cut)) { job.error = "Die Seite lässt sich nicht auspacken."; return; }
            } else if (in.size && !in.encoding.empty() && in.encoding != "identity") { job.error = "Die Seite lässt sich nicht auspacken."; return; }
            job.status = in.status;
            const bool picture = in.size > 26 && (!memcmp(in.body, "\x89PNG", 4) || (in.body[0] == 0xFF && in.body[1] == 0xD8));
            if (job.image || picture) {
                if (!picture || in.cut) { job.error = "Dieses Bild kann die Uhr nicht zeigen."; return; }
                job.image = true;
                job.data = in.body;
                job.size = in.size;
                in.body = nullptr;
                return;
            }
            const std::string &t = in.type;
            if (!t.empty() && t.compare(0, 5, "text/") && t.find("html") == std::string::npos && t.find("xml") == std::string::npos && t.find("json") == std::string::npos) {
                job.error = "Diese Datei kann die Uhr nicht anzeigen.";
                return;
            }
            if (ESP.getMaxAllocPsram() < 1200000) { job.error = "Zu wenig Speicher für diese Seite."; return; }
            job.page = new WebPage();
            webParse(*job.page, in.body ? (const char *)in.body : "", in.size, job.url, in.type);
            job.page->cut |= in.cut;
            if (job.page->refresh.empty() || job.page->refresh == job.url) return;
            to = job.page->refresh;
            delete job.page;
            job.page = nullptr;
        } else if (in.status != 307 && in.status != 308) job.body.clear();
        else if (!job.body.empty()) {             // eine Eingabe nicht an einen anderen Server weiterreichen
            WebUrl a, b;
            if (!webSplit(job.url, a) || !webSplit(to, b) || a.host != b.host || (a.tls && !b.tls)) { job.error = "Die Website will die Eingabe woanders hin schicken."; return; }
        }
        if (job.cancel) return;
        if (hop >= 6 || millis() - job.since > MAX_TIME) { job.error = "Die Website leitet im Kreis weiter."; return; }
        job.url = to;
    }
}
static std::atomic<bool> busy{ false };
bool webBusy() { return busy; }
void webHangUp() { if (!busy) hangUp(); }        // sonst schliesst sie der Auftrag, wenn er abbricht
// Ein einziger Task, der auf Aufträge wartet. Sein Stapel liegt im PSRAM: intern ist nach der ersten sicheren
// Verbindung oft kein so grosses Stück mehr frei. Er darf darum nie selbst in den Flash schreiben.
static const uint32_t STACK = 16384;
static TaskHandle_t loader = nullptr;
static WebLoad *next = nullptr;
static void loadTask(void *)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        WebLoad *job = next;
        run(*job);
        if (job->cancel) hangUp();
        lvgl_port_lock(-1);
        busy = false;
        webArrived(job);
        lvgl_port_unlock();
    }
}
static bool ready()
{
    if (loader) return true;
    static StaticTask_t task;                    // die Verwaltung muss intern liegen
    StackType_t *stack = (StackType_t *)heap_caps_malloc(STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (stack) loader = xTaskCreateStaticPinnedToCore(loadTask, "browser", STACK, nullptr, 1, stack, &task, 0);
    return loader;
}
bool webStart(WebLoad *job)
{
    if (busy) return false;
    busy = true;
    job->since = millis();
    if (ready()) {
        next = job;
        xTaskNotifyGive(loader);
        return true;
    }
    busy = false;
    job->error = "Zu wenig Speicher.";
    webArrived(job);
    return true;
}
