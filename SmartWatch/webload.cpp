// Seiten für den Browser aus dem Netz holen, direkt über das WLAN der Uhr. Ein eigener Task, die Oberfläche läuft weiter.
#include <NetworkClientSecure.h>
#include <esp_heap_caps.h>
#include <miniz.h>
#include "lvgl_v8_port.h"
#include "app.h"
#include "webjs.h"

static const size_t MAX_PACKED = 1000000, MAX_BODY = 2000000, MAX_IMAGE = 3000000;
static const uint32_t MAX_TIME = 40000, SILENCE = 10000;          // Millisekunden
const char WEB_AGENT[] = "Mozilla/5.0 (Linux; ESP32-S3) SmartWatch/1.0";
static uint32_t deadline;                         // dann ist der Auftrag im Netz zu Ende
static bool over() { return (int32_t)(millis() - deadline) > 0; }

// gzip auspacken. false = kaputt; cut = länger als erlaubt
bool webUnpack(uint8_t *&data, size_t &size, bool &cut)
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

// Die letzten Verbindungen bleiben kurz offen: Der nächste Verweis auf derselben Website spart so den Aufbau, gut eine Sekunde.
// Skripte kommen oft von einem zweiten und dritten Server.
struct Peer {
    NetworkClientSecure secure;
    NetworkClient plain;
    WebUrl url;                                   // wohin sie geht; leerer host = nirgends
    uint32_t usedAt = 0;
    bool local = false;                           // ein Gerät im eigenen Netz
    NetworkClient &line() { return url.tls ? (NetworkClient &)secure : plain; }
    void hangUp() { secure.stop(); plain.stop(); url.host.clear(); }
};
static Peer peers[3];
static const uint32_t KEEP = 20000;
static std::atomic<bool> lines{ false };          // vielleicht ist eine offen
static void hangUp() { for (Peer &p : peers) p.hangUp(); lines = false; }
// Was eine Seite aus dem Internet auslöst, darf nicht an Router, Drucker und Kameras zu Hause gehen
static bool pageLocal = false;                    // die offene Seite kommt selbst von dort
static bool homeAddress(const IPAddress &ip)
{
    if (ip.type() != IPv4) return true;
    return ip[0] == 0 || ip[0] == 10 || ip[0] == 127 || ip[0] >= 224 || (ip[0] == 100 && (ip[1] & 0xC0) == 64) || (ip[0] == 169 && ip[1] == 254) ||
           (ip[0] == 172 && (ip[1] & 0xF0) == 16) || (ip[0] == 192 && ip[1] == 168);
}

static void explain(WebLoad &job, const char *what, int code)
{
    char text[80];
    snprintf(text, sizeof(text), "%s %s%04X, Speicher %u/%u KB", what, code < 0 ? "-" : "", (unsigned)abs(code),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024), (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024));
    job.detail = text;
    Serial.printf("Browser: %s\n", text);
}
static const char *dial(WebLoad &job, Peer &peer, const WebUrl &u, bool guard)      // nullptr = verbunden
{
    peer.hangUp();
    lines = true;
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
    peer.local = homeAddress(ip);
    if (guard && peer.local && !pageLocal) return "Die Seite wollte ein Gerät in deinem eigenen Netz öffnen. Das lässt die Uhr nicht zu.";
    job.step = "Verbinde...";
    int code = 0;
    for (int i = 0; i < 2; i++) {
        if (i) delay(500);
        if (job.cancel) return "";
        bool ok;
        if (u.tls) {
            peer.secure.useBuiltinCACertBundle();
            peer.secure.setHandshakeTimeout(15);
            peer.secure.setConnectionTimeout(8000);
            ok = peer.secure.connect(ip, u.port, u.host.c_str(), nullptr, nullptr, nullptr);
            char text[8];
            code = ok ? 0 : peer.secure.lastError(text, sizeof(text));
        } else ok = peer.plain.connect(ip, u.port, 8000);
        if (ok) { peer.url = u; return nullptr; }
        explain(job, u.tls && code != -1 ? "TLS" : "TCP", code);
        if (code == -0x2700 || code == -0x3000)   // falscher Name / unbekannter Aussteller
            return "Das Zertifikat dieser Website stimmt nicht. Zur Sicherheit öffnet die Uhr sie nicht.";
    }
    if (code == -0x7F00) return "Zu wenig Speicher für die sichere Verbindung. Starte die Uhr neu.";
    job.unreachable = true;
    if (code == -0x7780) return "Diese Website verlangt eine Verschlüsselung, die die Uhr nicht kann.";
    return u.tls && code != -1 ? "Die sichere Verbindung zu dieser Website klappt nicht." : "Die Website antwortet nicht.";
}
struct Asked { std::string method, heads; const uint8_t *body; size_t size; bool guard; };       // guard: nicht ins eigene Netz
static const char *ask(WebLoad &job, Peer &peer, const WebUrl &u, WebReader &in, const Asked &a)
{
    NetworkClient &net = peer.line();
    job.step = "Warte auf Antwort...";
    std::string ask = a.method + " " + u.path + " HTTP/1.1\r\nHost: " + u.host;
    if (u.port != (u.tls ? 443 : 80)) ask += ":" + std::to_string(u.port);
    ask += std::string("\r\nUser-Agent: ") + WEB_AGENT + "\r\nAccept-Language: de,en;q=0.5\r\nConnection: keep-alive\r\n" + a.heads;
    if (a.size || a.method == "POST") ask += "Content-Length: " + std::to_string(a.size) + "\r\n";
    ask += "\r\n";
    if (a.size <= 1000) ask.append((const char *)a.body, a.size);         // Kleines in einem Paket
    if (net.write((const uint8_t *)ask.data(), ask.size()) != ask.size() || (a.size > 1000 && net.write(a.body, a.size) != a.size)) { explain(job, "Senden", 0); return "Die Verbindung ist abgerissen."; }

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
        if (over()) { if (in.size) in.cut = true; break; }
    }
    if (in.length >= 0 && in.size < (size_t)in.length && a.method != "HEAD") in.cut = true;
    free(buffer);
    if (error || !in.done || !in.keep || in.cut || in.bad) peer.hangUp();
    peer.usedAt = millis();
    if (error) return error;
    if (!in.bad && in.headed()) return nullptr;
    explain(job, "Antwort", in.status);
    return in.bad ? "Die Website antwortet nicht richtig." : "Die Website schickt keine Antwort.";
}
static const char *fetch(WebLoad &job, const std::string &url, WebReader &in, const Asked &a, bool *local = nullptr)     // nullptr = eine Antwort ist da
{
    WebUrl u;
    if (!webSplit(url, u)) return "Diese Adresse kann die Uhr nicht öffnen.";
    Peer *peer = nullptr, *oldest = &peers[0];
    for (Peer &p : peers) {
        if (!p.url.host.empty() && p.url.host == u.host && p.url.port == u.port && p.url.tls == u.tls) peer = &p;
        if (oldest->url.host.empty()) continue;
        if (p.url.host.empty() || p.usedAt - oldest->usedAt > 0x80000000u) oldest = &p;
    }
    // Eine Eingabe nie über eine alte Verbindung: Reisst die ab, wäre unklar, ob sie angekommen ist
    if (peer && (a.method == "GET" || a.method == "HEAD") && !(a.guard && peer->local && !pageLocal) && millis() - peer->usedAt < KEEP && peer->line().connected()) {
        if (local) *local = peer->local;
        const char *error = ask(job, *peer, u, in, a);
        if (!error || job.cancel) return error;
        in.restart();                             // inzwischen hat die Website sie geschlossen: neu verbinden
        job.detail.clear();
    }
    if (!peer) peer = oldest;
    const char *error = dial(job, *peer, u, a.guard);
    if (local) *local = peer->local;
    return error ? error : ask(job, *peer, u, in, a);
}
static bool plainly(WebReader &in)                // auspacken, wenn nötig
{
    if (!in.size || in.encoding.empty() || in.encoding == "identity") return true;
    return in.encoding.find("gzip") != std::string::npos && webUnpack(in.body, in.size, in.cut);
}
static std::string next(const WebReader &in, const std::string &url)       // Ziel einer Weiterleitung
{
    return in.status >= 301 && in.status <= 308 && in.status != 304 && !in.location.empty() ? webResolve(url, in.location) : "";
}
static std::string origin(const WebUrl &u) { return (u.tls ? "https://" : "http://") + u.host + (u.port == (u.tls ? 443 : 80) ? "" : ":" + std::to_string(u.port)); }
bool webAsk(WebLoad &job, const WebAsk &ask, WebAnswer &out)
{
    WebUrl page, u;
    for (const char c : ask.method) if (!isalpha((uint8_t)c)) return false;
    if (ask.method.empty() || ask.method.size() > 10 || ask.heads.find("\n\r") != std::string::npos || ask.heads.size() > 8000 || !webSplit(job.url, page)) return false;
    out.url = ask.url.substr(0, ask.url.find('#'));
    Asked a = { ask.method, ask.heads, ask.body, ask.size, true };
    a.heads += "Accept-Encoding: gzip\r\n";
    if (a.heads.find("accept: ") != 0 && a.heads.find("\naccept: ") == std::string::npos) a.heads += "Accept: */*\r\n";
    bool sent = false;                            // schon gesagt, von welcher Website die Anfrage kommt
    for (int hop = 0; hop < 6; hop++) {
        if (!webSplit(out.url, u) || (page.tls && !u.tls)) return false;
        if (!sent && (origin(u) != origin(page) || (a.method != "GET" && a.method != "HEAD"))) { a.heads += "Origin: " + origin(page) + "\r\n"; sent = true; }
        WebReader in(MAX_PACKED);
        in.wanted = true;
        const char *error = fetch(job, out.url, in, a);
        job.detail.clear();
        if (error || in.cut || !plainly(in) || in.cut) return false;
        const std::string to = next(in, out.url);
        if (to.empty()) {
            out.status = in.status;
            out.heads = in.lines;
            out.data = in.body;
            out.size = in.size;
            in.body = nullptr;
            return true;
        }
        WebUrl v;
        if (!webSplit(to, v)) return false;
        const bool other = origin(v) != origin(u);
        if (in.status == 307 || in.status == 308 || a.method == "GET" || a.method == "HEAD") {
            if (other && a.size) return false;    // Eingaben und selbst gesetzte Kopfzeilen (Schlüssel) nicht an einen anderen Server weiterreichen
        } else { a.method = "GET"; a.body = nullptr; a.size = 0; }
        if (other) { a.heads = "Accept: */*\r\nAccept-Encoding: gzip\r\n"; sent = false; }
        out.url = to;
    }
    return false;
}
// Zuerst die Seite zeigen, wie sie ohne JavaScript ist, dann ihre Skripte laufen lassen
static JsResult script(WebLoad &job, WebReader &in)
{
    const bool html = in.type.empty() || in.type.find("html") != std::string::npos;
    if (!job.script || !html || !in.body || !jsWanted((const char *)in.body, in.size)) { jsClose(); return JS_SAME; }
    const uint32_t letters = job.page->letters;
    if (letters >= 40) {
        WebLoad *first = new WebLoad();
        first->url = job.url;
        first->ticket = job.ticket;
        first->status = job.status;
        first->early = true;
        first->replaces = job.replaces;
        first->page = job.page;
        first->body = job.body;
        job.page = nullptr;
        job.replaces = true;
        lvgl_port_lock(-1);
        webArrived(first);
        lvgl_port_unlock();
    }
    JsResult r;
    if (webOld((const char *)in.body, in.size, in.type)) {
        const std::string utf8 = webUtf8((const char *)in.body, in.size);
        free(in.body);
        in.body = nullptr;
        r = job.cancel ? JS_SAME : jsOpen(job, utf8.data(), utf8.size());
    } else r = job.cancel ? JS_SAME : jsOpen(job, (const char *)in.body, in.size);
    if (r == JS_PAGE && letters > 400 && job.page->letters < letters / 4) {        // die Skripte haben die Seite kaputt gemacht
        jsClose();
        delete job.page;
        job.page = nullptr;
        r = JS_SAME;
    }
    return r;
}
static void run(WebLoad &job)
{
    bool guard = false;                           // ein Skript hat dieses Ziel gewählt
    deadline = job.since + MAX_TIME;
    if (job.act >= 0) {
        if (!jsAlive(job.live)) { job.gone = true; job.error = "Die Seite läuft nicht mehr."; return; }
        deadline = millis() + 12000;
        if (jsAct(job) != JS_GO) {
            if (!job.page) { job.gone = true; job.error = "Die Seite läuft nicht mehr."; }
            return;
        }
        guard = true;
        job.act = -1;
        deadline = millis() + MAX_TIME;
    }
    for (int hop = 0;; hop++) {
        if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM) < (job.image ? 1500000 : 3500000)) jsClose();        // Platz für die neue Seite
        WebReader in(job.image ? MAX_IMAGE : MAX_PACKED);
        Asked a = { job.body.empty() ? "GET" : "POST", "", (const uint8_t *)job.body.data(), job.body.size(), guard };
        a.heads = job.image ? "Accept: image/jpeg,image/png;q=0.9\r\nAccept-Encoding: identity\r\n"
                            : "Accept: text/html,application/xhtml+xml,text/plain;q=0.8,image/jpeg;q=0.5,image/png;q=0.5\r\nAccept-Encoding: gzip\r\n";
        if (!job.body.empty()) a.heads += "Content-Type: application/x-www-form-urlencoded\r\n";
        bool local = false;
        job.error = fetch(job, job.url, in, a, &local);
        if (job.error || job.cancel) return;
        std::string to = next(in, job.url);
        if (to.empty()) {
            if (!plainly(in)) { job.error = "Die Seite lässt sich nicht auspacken."; return; }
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
            if (job.page->refresh.empty() || job.page->refresh == job.url) {
                pageLocal = local;
                const JsResult r = script(job, in);
                if (r != JS_GO) return;
                delete job.page;                  // die von vor der Weiterleitung
                job.page = nullptr;
                guard = true;
                if (millis() - job.since > 90000) { job.error = "Die Website leitet im Kreis weiter."; return; }
                deadline = millis() + MAX_TIME;
                if (hop >= 6) { job.error = "Die Website leitet im Kreis weiter."; return; }
                continue;
            }
            to = job.page->refresh;
            delete job.page;
            job.page = nullptr;
        } else if (in.status != 307 && in.status != 308) job.body.clear();
        else if (!job.body.empty()) {             // eine Eingabe nicht an einen anderen Server weiterreichen
            WebUrl a, b;
            if (!webSplit(job.url, a) || !webSplit(to, b) || a.host != b.host || (a.tls && !b.tls)) { job.error = "Die Website will die Eingabe woanders hin schicken."; return; }
        }
        if (job.cancel) return;
        if (hop >= 6 || over()) { job.error = "Die Website leitet im Kreis weiter."; return; }
        job.url = to;
    }
}
static std::atomic<bool> busy{ false };
bool webBusy() { return busy; }
static std::atomic<bool> drop{ false }, part{ false };
// Ein einziger Task, der auf Aufträge wartet. Sein Stapel liegt im PSRAM: intern ist nach der ersten sicheren
// Verbindung oft kein so grosses Stück mehr frei. Er darf darum nie selbst in den Flash schreiben.
// JavaScript braucht viel davon: Jeder verschachtelte Aufruf einer Seite liegt darauf.
static const uint32_t STACK = 196608;
static TaskHandle_t loader = nullptr;
static std::atomic<WebLoad *> queued{ nullptr };
static void loadTask(void *)
{
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (part.exchange(false)) hangUp();
        if (drop.exchange(false)) { hangUp(); jsClose(); }
        WebLoad *job = queued.exchange(nullptr);
        if (!job) continue;
        run(*job);
        lvgl_port_lock(-1);
        busy = false;
        webArrived(job);
        lvgl_port_unlock();
    }
}
void webHangUp()                                  // im Task, dort gehört alles hin
{
    if (!loader) return;
    drop = true;
    xTaskNotifyGive(loader);
}
bool webOffline()                                 // die offene Seite bleibt. Nur mit gesperrter Anzeige aufrufen, wie webStart()
{
    if (busy) return false;
    if (!lines) return true;
    part = true;
    xTaskNotifyGive(loader);
    return false;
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
        queued = job;
        xTaskNotifyGive(loader);
        return true;
    }
    busy = false;
    job->error = "Zu wenig Speicher.";
    webArrived(job);
    return true;
}
