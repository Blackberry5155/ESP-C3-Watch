// Navigation: Die Handy-App sucht Ziele, rechnet die Route und schickt die Abbiegungen. Die Uhr fragt, zeichnet und zeigt an.
#include <math.h>
#include <vector>
#include "lvgl_v8_port.h"
#include "ui_kit.h"

// ---------- Route auf der Karte ----------
static const int FINE = 18;                       // gespeichert in Bildpunkten dieser Zoomstufe
struct Point { int32_t x, y; };
static std::vector<Point> route;

void routeSet(const String &p)
{
    std::vector<Point> fresh;
    int32_t at[2] = { 0, 0 };
    size_t i = 0;
    while (i < p.length()) {
        for (int k = 0; k < 2; k++) {
            uint32_t v = 0, shift = 0;
            int c;
            do {
                if (i >= p.length() || shift > 30) { fresh.clear(); i = p.length(); goto done; }      // beschädigt
                c = p[i++] - 63;
                v |= (uint32_t)(c & 31) << shift;
                shift += 5;
            } while (c >= 32);
            at[k] += v & 1 ? ~(int32_t)(v >> 1) : (int32_t)(v >> 1);
        }
        if (abs(at[0]) > 8500000 || abs(at[1]) > 18000000) { fresh.clear(); break; }
        const double n = 256.0 * (1 << FINE), r = at[0] * 1e-5 * M_PI / 180;
        fresh.push_back({ (int32_t)((at[1] * 1e-5 + 180) / 360 * n), (int32_t)((1 - asinh(tan(r)) / M_PI) / 2 * n) });
    }
done:
    route.swap(fresh);
    mapRouteChanged();
}

// Strecke a-b als Reihe von Scheiben, vorher auf den sichtbaren Teil gekürzt
static void stroke(lv_color_t *to, float ax, float ay, float bx, float by, int radius, lv_color_t color)
{
    float t0 = 0, t1 = 1;
    const float dx = bx - ax, dy = by - ay, p[4] = { -dx, dx, -dy, dy };
    const float q[4] = { ax + radius, MAP_W + radius - ax, ay + radius, MAP_H + radius - ay };
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0) { if (q[i] < 0) return; continue; }
        const float t = q[i] / p[i];
        if (p[i] < 0) t0 = max(t0, t); else t1 = min(t1, t);
    }
    if (t0 > t1) return;
    const int steps = (int)(max(fabsf(dx), fabsf(dy)) * (t1 - t0)) + 1;
    for (int i = 0; i <= steps; i++) {
        const float t = t0 + (t1 - t0) * i / steps;
        const int x = lroundf(ax + dx * t), y = lroundf(ay + dy * t);
        for (int v = -radius; v <= radius; v++) {
            if (y + v < 0 || y + v >= MAP_H) continue;
            const int w = (int)sqrtf(radius * (radius + 1) - v * v);
            for (int u = max(0, x - w); u <= min(MAP_W - 1, x + w); u++) to[(y + v) * MAP_W + u] = color;
        }
    }
}
bool routeDraw(lv_color_t *to, int z, int left, int top)
{
    lvgl_port_lock(-1);
    const std::vector<Point> r = route;           // ab hier ohne Sperre, das Zeichnen dauert ein paar Millisekunden
    lvgl_port_unlock();
    const float f = 1.0f / (1 << (FINE - z));
    const int32_t x = left * (1 << (FINE - z)), y = top * (1 << (FINE - z));      // zuerst abziehen: float kennt nur 24 Bit
    for (int pass = 0; pass < 2; pass++)
        for (size_t i = 1; i < r.size(); i++)
            stroke(to, (r[i - 1].x - x) * f, (r[i - 1].y - y) * f, (r[i].x - x) * f, (r[i].y - y) * f, pass ? 4 : 6, lv_color_hex(pass ? 0x2962FF : 0xFFFFFF));
    return r.size() > 1;
}

// ---------- Ziele ----------
static const uint32_t PATIENCE = 100000;          // das Handy sucht zuerst GPS und rechnet vielleicht selbst
static lv_obj_t *waiting;                         // Überlagerung, die auf das Handy wartet
static uint32_t waitSince;
static int listNumber;
struct Goal { String name, detail; };
static std::vector<Goal> goals;
static int chosen;

static bool able()
{
    if (!phoneReady()) return false;
    if (!state.phoneNav) uiAlert("App zu alt", "Dafür braucht es die Handy-App 1.18.0 oder neuer. Am Handy unter „Update“ gibt es sie.");
    return state.phoneNav;
}
static void ask(const String &what, const char *text)
{
    lv_obj_t *o = openOverlay("Navigation");
    wrapped(o, text);
    button(o, "Abbrechen", [](lv_event_t *) { bleSend("{\"t\":\"dest\",\"do\":\"cancel\"}"); closeOverlay(); }, nullptr, 220);
    waiting = overlay;
    waitSince = millis();
    bleSend("{\"t\":\"dest\"," + what + "}");
}
static void find(const String &text) { if (text.length() && able()) ask("\"do\":\"find\",\"q\":" + jsonQuote(text), "Das Handy sucht..."); }
void navigateFind() { if (able()) askText("Ziel", find); }
void navigateList() { if (able()) ask("\"do\":\"list\"", "Ziele werden geholt..."); }

static void onGo(lv_event_t *e)
{
    if (!able()) return;
    ask("\"do\":\"go\",\"r\":" + String(listNumber) + ",\"i\":" + String(chosen) + ",\"by\":\"" + (const char *)lv_event_get_user_data(e) + "\"", "Das Handy bestimmt den Standort und rechnet die Route...");
}
static void onGoal(lv_event_t *e)
{
    chosen = (int)(uintptr_t)lv_event_get_user_data(e);
    if (chosen >= (int)goals.size()) return;
    lv_obj_t *o = openOverlay("Ziel");
    wrapped(o, goals[chosen].name.c_str(), &font_de_28);
    if (goals[chosen].detail.length()) wrapped(o, goals[chosen].detail.c_str(), &font_de_20, 0x999999);
    button(o, "Auto", onGo, (void *)"car", 320, 0x1E8E4A);
    button(o, "Fahrrad", onGo, (void *)"bike", 320, 0x1E8E4A);
    button(o, "Zu Fuss", onGo, (void *)"foot", 320, 0x1E8E4A);
    button(o, "Abbrechen", onClose, nullptr, 320);
}
void navigateReceive(const String &kind, const String &list, int number, const String &text)
{
    if (!waiting || overlay != waiting) return;   // inzwischen etwas anderes offen
    waiting = nullptr;
    if (kind == "ok") { uiShowNav(); return; }
    if (kind != "list") { uiAlert("Navigation", text.length() ? text : String("Das hat nicht geklappt.")); return; }
    listNumber = number;
    goals.clear();
    for (int from = 0; from < (int)list.length();) {
        int end = list.indexOf('\n', from);
        if (end < 0) end = list.length();
        const String line = list.substring(from, end);
        const int cut = line.indexOf('|');
        goals.push_back({ cut < 0 ? line : line.substring(0, cut), cut < 0 ? String() : line.substring(cut + 1) });
        from = end + 1;
    }
    lv_obj_t *o = openOverlay("Ziele");
    if (goals.empty()) wrapped(o, "Nichts gefunden. Gespeicherte Ziele legst du in der Handy-App an.");
    for (size_t i = 0; i < goals.size(); i++) entry(o, goals[i].name, goals[i].detail, false, 0x1E8E4A, onGoal, i);
    button(o, "Ziel suchen", [](lv_event_t *) { navigateFind(); }, nullptr, 320);
    uiWake();
}
void navigateTick()
{
    if (!waiting) return;
    if (overlay != waiting) { waiting = nullptr; return; }
    if (bleConnected() && millis() - waitSince < PATIENCE) return;
    waiting = nullptr;
    uiAlert("Navigation", bleConnected() ? "Das Handy antwortet nicht." : "Die Verbindung zum Handy ist weg.");
}
void navigateMenu()
{
    lv_obj_t *o = openOverlay("Navigation");
    wrapped(o, state.navText.c_str());
    if (state.navEta.length()) wrapped(o, state.navEta.c_str(), &font_de_20, 0x999999);
    button(o, "Navigation beenden", [](lv_event_t *) { if (bleConnected()) bleSend("{\"t\":\"dest\",\"do\":\"stop\"}"); closeOverlay(); }, nullptr, 320, 0xA32626);
    button(o, "Ziel suchen", [](lv_event_t *) { navigateFind(); }, nullptr, 320);
    button(o, "Meine Ziele", [](lv_event_t *) { navigateList(); }, nullptr, 320);
    button(o, "Zurück", onClose, nullptr, 320);
}
