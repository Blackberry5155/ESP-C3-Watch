// JavaScript für den Browser: quickjs-ng (src/quickjs) mit einem Dokument aus tools/webdom.js.
// Fremder Code: Er sieht nur, was hier angeschlossen ist, und hat Grenzen für Speicher, Stapel, Zeit und Anfragen.
// Alles liegt im PSRAM. Läuft nur im Browser-Task, die Oberfläche merkt nichts davon.
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <esp_timer.h>
#include "app.h"
#include "webjs.h"
#include "webdom.h"
#include "src/quickjs/quickjs.h"

using std::string;
#ifndef WEB_JS_STACK
#define WEB_JS_STACK 150000                       // vom Stapel in webload.cpp
#endif
static const size_t MAX_HEAP = 4800000, MIN_HEAP = 1500000, RESERVE = 1700000;         // RESERVE bleibt für Skripte im Netz und die fertige Seite
static const size_t MAX_SCRIPTS = 4000000;
static const uint32_t MAX_SCRIPT = 15000, MAX_OPEN = 45000, MAX_ACT = 20000;          // Millisekunden
static const int MAX_REQUESTS = 80;

static JSRuntime *rt = nullptr;
static JSContext *cx = nullptr;
static JSValue api;
static unsigned live = 0;
static WebLoad *now = nullptr;                    // der laufende Auftrag; nullptr = nur aufräumen
static uint32_t begun, limit, scriptAt, breath;
static bool tooLong;
static size_t loaded;
static int requests;

// ---------- Grenzen ----------
static void breathe()                             // auch bei langer Arbeit kommen andere Tasks und die Überwachung dran
{
    const uint32_t t = millis();
    if (t - breath < 40) return;
    delay(1);
    breath = millis();
}
static int interrupted(JSContext *, void *)
{
    breathe();
    if (!now) return 0;
    if (now->cancel || millis() - scriptAt > MAX_SCRIPT || millis() - begun > limit) tooLong = true;
    return tooLong;
}
// Manche Arbeit fragt lange nicht nach interrupted(), braucht aber Speicher
static void share()
{
    static uint8_t count = 0;
    if (!(++count & 63)) breathe();
}
static const uint32_t CAPS = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
// Die Engine nutzt jedes Byte, das jsSize() meldet. heap_caps_get_allocated_size() zählt aber auch Platz hinter der Prüfmarke
// des Speichers mit: Dort zu schreiben startet die Uhr neu. Darum steht die verlangte Grösse vor jedem Block.
static const size_t HEAD = 8;
static void *sized(void *p, size_t n) { if (!p) return nullptr; *(size_t *)p = n; return (uint8_t *)p + HEAD; }
static void *jsMalloc(void *, size_t n) { share(); return n > SIZE_MAX - HEAD ? nullptr : sized(heap_caps_malloc(n + HEAD, CAPS), n); }
static void *jsCalloc(void *, size_t n, size_t size)
{
    share();
    if (size && n > (SIZE_MAX - HEAD) / size) return nullptr;
    return sized(heap_caps_calloc(1, n * size + HEAD, CAPS), n * size);
}
static void jsFree(void *, void *p) { if (p) heap_caps_free((uint8_t *)p - HEAD); }
static void *jsRealloc(void *o, void *p, size_t n)
{
    if (!p) return jsMalloc(o, n);
    share();
    return n > SIZE_MAX - HEAD ? nullptr : sized(heap_caps_realloc((uint8_t *)p - HEAD, n + HEAD, CAPS), n);
}
static size_t jsSize(const void *p) { return p ? *(const size_t *)((const uint8_t *)p - HEAD) : 0; }

// ---------- Hilfen ----------
static string text(JSValueConst v)
{
    size_t n = 0;
    const char *s = JS_ToCStringLen(cx, &n, v);
    if (!s) { JS_FreeValue(cx, JS_GetException(cx)); return ""; }
    string r(s, n);
    JS_FreeCString(cx, s);
    return r;
}
static string member(JSValueConst o, const char *name)
{
    const JSValue v = JS_GetPropertyStr(cx, o, name);
    const string r = JS_IsUndefined(v) || JS_IsNull(v) ? "" : text(v);
    JS_FreeValue(cx, v);
    return r;
}
static void failed()                              // eine Ausnahme melden, die niemand gefangen hat
{
    const JSValue e = JS_GetException(cx);
    if (!tooLong) {
        const JSValue f = JS_GetPropertyStr(cx, api, "report"), r = JS_Call(cx, f, JS_UNDEFINED, 1, (JSValueConst *)&e);
        if (JS_IsException(r)) JS_FreeValue(cx, JS_GetException(cx));
        JS_FreeValue(cx, r);
        JS_FreeValue(cx, f);
    }
    JS_FreeValue(cx, e);
}
static JSValue call(const char *name, int n = 0, JSValueConst *args = nullptr)
{
    scriptAt = millis();
    const JSValue f = JS_GetPropertyStr(cx, api, name), r = JS_Call(cx, f, JS_UNDEFINED, n, args);
    JS_FreeValue(cx, f);
    if (JS_IsException(r)) { failed(); return JS_UNDEFINED; }
    return r;
}
static void jobs()                                // Versprechen einlösen, bis keines mehr wartet
{
    JSContext *c;
    scriptAt = millis();
    for (int r; !tooLong && (r = JS_ExecutePendingJob(rt, &c)); ) if (r < 0) JS_FreeValue(cx, JS_GetException(cx));
}
static JSValue buffer(uint8_t *data, size_t size)                 // übernimmt data
{
    if (!data) return JS_NewArrayBufferCopy(cx, (const uint8_t *)"", 0);
    return JS_NewArrayBuffer(cx, data, size, 0, [](JSRuntime *, void *, void *p, size_t n) -> void * {
        if (n) return realloc(p, n);
        free(p);
        return nullptr;
    }, nullptr, false);
}

// ---------- Was tools/webdom.js von der Uhr braucht ----------
static JSValue hTokens(JSContext *, JSValueConst, int, JSValueConst *a)
{
    size_t n;
    const char *s = JS_ToCStringLen(cx, &n, a[0]);
    if (!s) return JS_EXCEPTION;
    const JSValue list = JS_NewArray(cx);
    uint32_t at = 0;
    bool ok = !JS_IsException(list);
    auto put = [&](JSValue v) { if (JS_IsException(v)) ok = false; else if (JS_DefinePropertyValueUint32(cx, list, at++, v, JS_PROP_C_W_E) < 0) ok = false; };
    auto atom = [&](const string &t) { const JSAtom x = JS_NewAtomLen(cx, t.data(), t.size()); const JSValue v = JS_AtomToString(cx, x); JS_FreeAtom(cx, x); return v; };
    if (ok) webTokens(s, n, [&](WebToken kind, const string &t, const WebPairs &pairs) {
        breathe();
        put(JS_NewInt32(cx, kind));
        put(kind == T_TEXT || kind == T_COMMENT ? JS_NewStringLen(cx, t.data(), t.size()) : atom(t));
        if (kind != T_OPEN && kind != T_SINGLE) put(JS_UNDEFINED);
        else {
            const JSValue l = JS_NewArray(cx);
            uint32_t k = 0;
            if (JS_IsException(l)) ok = false;
            else for (const auto &p : pairs) for (int i = 0; i < 2 && ok; i++) {
                const JSValue v = i ? JS_NewStringLen(cx, p.second.data(), p.second.size()) : atom(p.first);
                if (JS_IsException(v) || JS_DefinePropertyValueUint32(cx, l, k++, v, JS_PROP_C_W_E) < 0) ok = false;
            }
            put(l);
        }
        return ok && !(now && now->cancel);
    });
    JS_FreeCString(cx, s);
    if (ok) return list;
    JS_FreeValue(cx, list);
    return JS_EXCEPTION;
}
static JSValue hLog(JSContext *, JSValueConst, int, JSValueConst *a) { Serial.printf("Seite: %s\n", text(a[0]).substr(0, 400).c_str()); return JS_UNDEFINED; }
static JSValue hNow(JSContext *, JSValueConst, int, JSValueConst *) { return JS_NewFloat64(cx, esp_timer_get_time() / 1000.0); }
static JSValue hBytes(JSContext *, JSValueConst, int, JSValueConst *a)
{
    size_t n;
    const char *s = JS_ToCStringLen(cx, &n, a[0]);
    if (!s) return JS_EXCEPTION;
    const JSValue v = JS_NewArrayBufferCopy(cx, (const uint8_t *)s, n);
    JS_FreeCString(cx, s);
    return v;
}
static JSValue hUtf8(JSContext *, JSValueConst, int, JSValueConst *a)
{
    size_t n;
    const uint8_t *p = JS_GetArrayBuffer(cx, &n, a[0]);
    if (!p) { if (JS_HasException(cx)) return JS_EXCEPTION; return JS_NewStringLen(cx, "", 0); }
    if (n >= 3 && !memcmp(p, "\xEF\xBB\xBF", 3)) { p += 3; n -= 3; }
    return JS_NewStringLen(cx, (const char *)p, n);
}
static JSValue hRandom(JSContext *, JSValueConst, int, JSValueConst *a)
{
    uint32_t n = 0;
    JS_ToUint32(cx, &n, a[0]);
    const JSValue l = JS_NewArray(cx);
    for (uint32_t i = 0; i < n && i < 65536; i++) JS_DefinePropertyValueUint32(cx, l, i, JS_NewInt32(cx, esp_random() & 255), JS_PROP_C_W_E);
    return l;
}
static JSValue hRun(JSContext *, JSValueConst, int, JSValueConst *a)       // Quelltext oder ArrayBuffer aus dem Netz, Name, Modul?
{
    size_t n = 0;
    const string name = text(a[1]);
    const int flags = JS_ToBool(cx, a[2]) ? JS_EVAL_TYPE_MODULE : JS_EVAL_TYPE_GLOBAL;
    const uint32_t before = scriptAt;
    scriptAt = millis();
    JSValue r;
    if (JS_IsString(a[0])) {
        const char *s = JS_ToCStringLen(cx, &n, a[0]);
        if (!s) return JS_EXCEPTION;
        r = JS_Eval(cx, s, n, name.c_str(), flags);
        JS_FreeCString(cx, s);
    } else {
        const uint8_t *p = JS_GetArrayBuffer(cx, &n, a[0]);       // kommt nur aus webAsk(), dort steht nach dem Ende eine 0
        if (!p) return JS_EXCEPTION;
        r = n ? JS_Eval(cx, (const char *)p, n, name.c_str(), flags) : JS_UNDEFINED;
    }
    scriptAt = before;
    return r;
}

// ---------- Netz ----------
static bool request(const WebAsk &ask, WebAnswer &out)
{
    if (++requests > MAX_REQUESTS || loaded > MAX_SCRIPTS || heap_caps_get_largest_free_block(CAPS) < 1100000) return false;
    const uint32_t start = millis();
    const bool ok = webAsk(*now, ask, out);
    scriptAt += millis() - start;                 // Warten zählt nicht als Rechenzeit
    loaded += out.size;
    now->got = 0;
    now->step = "Führe JavaScript aus...";
    return ok;
}
static char *moduleName(JSContext *, const char *base, const char *name, void *)
{
    JSValue a[2] = { JS_NewString(cx, base), JS_NewString(cx, name) };
    const JSValue f = JS_GetPropertyStr(cx, api, "module"), r = JS_Call(cx, f, JS_UNDEFINED, 2, (JSValueConst *)a);
    JS_FreeValue(cx, f);
    JS_FreeValue(cx, a[0]);
    JS_FreeValue(cx, a[1]);
    if (JS_IsException(r)) return nullptr;
    char *s = js_strdup(cx, text(r).c_str());
    JS_FreeValue(cx, r);
    return s;
}
static JSModuleDef *moduleLoad(JSContext *, const char *name, void *)
{
    WebAsk ask;
    WebAnswer got;
    ask.url = name;
    if (!request(ask, got) || got.status < 200 || got.status > 299 || !got.data) { JS_ThrowReferenceError(cx, "Modul fehlt: %s", name); return nullptr; }
    const JSValue f = JS_Eval(cx, (const char *)got.data, got.size, name, JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    if (JS_IsException(f)) return nullptr;
    JSModuleDef *m = (JSModuleDef *)JS_VALUE_GET_PTR(f);
    const JSValue meta = JS_GetImportMeta(cx, m);
    if (!JS_IsException(meta)) JS_DefinePropertyValueStr(cx, meta, "url", JS_NewString(cx, name), JS_PROP_C_W_E);
    JS_FreeValue(cx, meta);
    JS_FreeValue(cx, f);
    return m;
}
static void serve(JSValueConst o)                 // einen Auftrag aus __step() ausführen und antworten
{
    WebAsk ask;
    WebAnswer got;
    ask.url = member(o, "url");
    ask.method = member(o, "method");
    const JSValue heads = JS_GetPropertyStr(cx, o, "headers");
    for (uint32_t i = 0; i < 40; i++) {           // Zeilenumbrüche hat webdom.js entfernt, webAsk() prüft es noch einmal
        const JSValue pair = JS_GetPropertyUint32(cx, heads, i);
        if (!JS_IsObject(pair)) { JS_FreeValue(cx, pair); break; }
        const JSValue k = JS_GetPropertyUint32(cx, pair, 0), v = JS_GetPropertyUint32(cx, pair, 1);
        ask.heads += text(k) + ": " + text(v) + "\r\n";
        JS_FreeValue(cx, k);
        JS_FreeValue(cx, v);
        JS_FreeValue(cx, pair);
    }
    JS_FreeValue(cx, heads);
    const JSValue body = JS_GetPropertyStr(cx, o, "body");
    const char *s = nullptr;
    if (JS_IsString(body)) { s = JS_ToCStringLen(cx, &ask.size, body); ask.body = (const uint8_t *)s; }
    else if (JS_IsObject(body)) ask.body = JS_GetArrayBuffer(cx, &ask.size, body);
    const bool ok = request(ask, got);
    if (s) JS_FreeCString(cx, s);
    JS_FreeValue(cx, body);
    if (now->cancel) return;
    const JSValue f = JS_GetPropertyStr(cx, o, ok ? "done" : "fail");
    JSValue a[4] = { JS_NewInt32(cx, got.status), JS_NewObject(cx), JS_UNDEFINED, JS_NewStringLen(cx, got.url.data(), got.url.size()) };
    if (ok) {
        for (size_t at = 0; at < got.heads.size(); ) {
            const size_t end = got.heads.find('\n', at), colon = got.heads.find(": ", at);
            if (end == string::npos) break;
            if (colon < end) JS_DefinePropertyValueStr(cx, a[1], got.heads.substr(at, colon - at).c_str(), JS_NewStringLen(cx, got.heads.data() + colon + 2, end - colon - 2), JS_PROP_C_W_E);
            at = end + 1;
        }
        a[2] = buffer(got.data, got.size);
        got.data = nullptr;
    }
    scriptAt = millis();
    const JSValue r = JS_Call(cx, f, JS_UNDEFINED, ok ? 4 : 0, (JSValueConst *)a);
    if (JS_IsException(r)) failed();
    JS_FreeValue(cx, r);
    JS_FreeValue(cx, f);
    for (const JSValue &v : a) JS_FreeValue(cx, v);
}

// ---------- Ablauf ----------
void jsClose()
{
    live = 0;
    if (!rt) return;
    now = nullptr;
    JS_FreeValue(cx, api);
    JS_FreeContext(cx);
    JS_FreeRuntime(rt);
    cx = nullptr;
    rt = nullptr;
}
bool jsAlive(unsigned id) { return rt && id && id == live; }
static bool create()
{
    static const JSMallocFunctions MEMORY = { jsCalloc, jsMalloc, jsFree, jsRealloc, jsSize };
    const size_t free = heap_caps_get_free_size(CAPS);
    if (free < RESERVE + MIN_HEAP) return false;
    JSRuntimeOptions options = {};                // Zufall und Zeit gibt es auf der Uhr nicht als Datei oder Betriebssystem
    options.version = JS_RUNTIME_OPTIONS_VERSION;
    options.malloc_functions = &MEMORY;
    options.random_bytes = [](void *, uint8_t *to, size_t n) -> int { esp_fill_random(to, n); return 0; };
    options.monotonic_clock = [](void *) -> int64_t { return esp_timer_get_time() * 1000; };
    rt = JS_NewRuntime3(&options);
    if (!rt) return false;
    JS_SetMemoryLimit(rt, min(MAX_HEAP, free - RESERVE));
    JS_SetMaxStackSize(rt, WEB_JS_STACK);
    JS_SetInterruptHandler(rt, interrupted, nullptr);
    JS_SetModuleLoaderFunc(rt, moduleName, moduleLoad, nullptr);
    JS_SetCanBlock(rt, false);
    cx = JS_NewContext(rt);
    if (!cx) { JS_FreeRuntime(rt); rt = nullptr; return false; }
    api = JS_NewObject(cx);
    static const struct { const char *name; JSCFunction *f; int n; } FUNCTIONS[] = {
        { "tokens", hTokens, 1 }, { "log", hLog, 1 }, { "now", hNow, 0 }, { "bytes", hBytes, 1 }, { "utf8", hUtf8, 1 }, { "random", hRandom, 1 }, { "run", hRun, 3 } };
    for (const auto &f : FUNCTIONS) JS_SetPropertyStr(cx, api, f.name, JS_NewCFunction(cx, f.f, f.name, f.n));
    JS_SetPropertyStr(cx, api, "agent", JS_NewString(cx, WEB_AGENT));
    size_t size = sizeof(WEB_DOM);
    bool cut = false, ok = false;
    uint8_t *source = (uint8_t *)ps_malloc(size);
    if (source) memcpy(source, WEB_DOM, size);
    if (source && webUnpack(source, size, cut)) {
        const JSValue f = JS_Eval(cx, (const char *)source, size, "webdom.js", JS_EVAL_TYPE_GLOBAL);       // eine Funktion (g, H)
        if (JS_IsFunction(cx, f)) {
            JSValue a[2] = { JS_GetGlobalObject(cx), JS_DupValue(cx, api) };
            const JSValue r = JS_Call(cx, f, JS_UNDEFINED, 2, (JSValueConst *)a);
            ok = !JS_IsException(r);
            JS_FreeValue(cx, r);
            JS_FreeValue(cx, a[0]);
            JS_FreeValue(cx, a[1]);
        }
        JS_FreeValue(cx, f);
    }
    ::free(source);
    if (ok) return true;
    if (JS_HasException(cx)) { const JSValue e = JS_GetException(cx); Serial.printf("Browser: JavaScript startet nicht: %s\n", text(e).c_str()); JS_FreeValue(cx, e); }
    jsClose();
    return false;
}
static JsResult settle(WebLoad &job)              // laufen lassen, bis die Seite zur Ruhe kommt, dann ablesen
{
    for (;;) {
        jobs();
        if (job.cancel) return JS_SAME;
        if (tooLong || millis() - begun > limit) break;
        const JSValue r = call("step");
        const bool object = JS_IsObject(r), more = object || JS_ToBool(cx, r) > 0;
        if (object) serve(r);
        JS_FreeValue(cx, r);
        if (!more && !JS_IsJobPending(rt)) break;
        breathe();
    }
    if (job.cancel) return JS_SAME;
    const bool late = tooLong;                    // zu lange gerechnet: zeigen, was bis dahin da ist
    tooLong = false;
    begun = millis();
    limit = 10000;
    const JSValue to = call("nav");
    if (JS_IsObject(to)) {
        const string url = member(to, "url");
        job.body = member(to, "body");
        JS_FreeValue(cx, to);
        WebUrl u;
        if (!webSplit(url, u)) { job.body.clear(); return JS_SAME; }
        job.url = url;
        return JS_GO;
    }
    JS_FreeValue(cx, to);
    if (heap_caps_get_largest_free_block(CAPS) < 900000) JS_RunGC(rt);
    const JSValue html = call("page");
    size_t n = 0;
    const char *s = JS_IsString(html) ? JS_ToCStringLen(cx, &n, html) : nullptr;
    JsResult result = JS_SAME;
    if (s && heap_caps_get_free_size(CAPS) > 900000) {
        const JSValue address = call("url");
        const string url = text(address);
        JS_FreeValue(cx, address);
        WebUrl u;
        if (webSplit(url.substr(0, url.find('#')), u)) job.url = url.substr(0, url.find('#'));
        delete job.page;                          // die ohne JavaScript, wenn sie zu leer zum Zeigen war
        job.page = new WebPage();
        job.page->live = live;
        webParse(*job.page, s, n, job.url, "text/html; charset=utf-8");
        job.page->refresh.clear();
        const JSValue note = call("notice");
        job.page->notice = text(note).substr(0, 600);
        JS_FreeValue(cx, note);
        result = JS_PAGE;
    }
    if (s) JS_FreeCString(cx, s);
    JS_FreeValue(cx, html);
    JSMemoryUsage used;
    JS_ComputeMemoryUsage(rt, &used);
    Serial.printf("Browser: JavaScript %u ms, %u KB, %d Anfragen%s\n", (unsigned)(millis() - job.since), (unsigned)(used.malloc_size / 1024), requests, late ? ", abgebrochen" : "");
    return result;
}
bool jsWanted(const char *d, size_t n)
{
    for (size_t i = 0; i + 8 < n; i++) {
        const char *p = (const char *)memchr(d + i, '<', n - i - 8);
        if (!p) return false;
        i = p - d;
        if (!strncasecmp(p, "<script", 7)) return true;
    }
    return false;
}
static void prepare(WebLoad &job, uint32_t time)
{
    now = &job;
    begun = scriptAt = breath = millis();
    limit = time;
    tooLong = false;
    loaded = 0;
    requests = 0;
    job.got = 0;
    job.step = "Führe JavaScript aus...";
}
JsResult jsOpen(WebLoad &job, const char *html, size_t size)
{
    static unsigned count = 0;
    jsClose();
    prepare(job, MAX_OPEN);
    if (!create()) return JS_SAME;
    JS_UpdateStackTop(rt);
    now = &job;
    live = ++count;
    JSValue a[2] = { JS_NewStringLen(cx, html, size), JS_NewStringLen(cx, job.url.data(), job.url.size()) };
    JS_FreeValue(cx, call("start", 2, (JSValueConst *)a));
    JS_FreeValue(cx, a[0]);
    JS_FreeValue(cx, a[1]);
    const JsResult r = settle(job);
    now = nullptr;
    if (r != JS_PAGE) jsClose();
    return r;
}
JsResult jsAct(WebLoad &job)
{
    prepare(job, MAX_ACT);
    JSValue a[3] = { JS_NewInt32(cx, job.act), JS_NewInt32(cx, job.actKind), JS_NewStringLen(cx, job.typed.data(), job.typed.size()) };
    JS_FreeValue(cx, call("act", 3, (JSValueConst *)a));
    for (const JSValue &v : a) JS_FreeValue(cx, v);
    const JsResult r = settle(job);
    now = nullptr;
    if (r != JS_PAGE) jsClose();
    return r;
}
