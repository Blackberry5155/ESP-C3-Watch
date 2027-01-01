// Die Karte bedienen: klein unter dem Abbiegehinweis oder angetippt im Vollbild, dort mit den Fingern verschieben und zoomen.
#include <math.h>
#include "lvgl_v8_port.h"
#include "ui_kit.h"
#include "map.h"

static const int SMALL_Y = 142, SMALL_H = 360, FULL_H = 502, WIDTH = 410;
static const uint32_t BLUE = 0x1A73E8;
static const uint32_t REST = 20000;               // beim Navigieren so lange nach dem Verschieben zurück zur eigenen Position
static const uint32_t BY_HAND = 60000;            // so lange gilt von Hand gewählter Zoom beim Navigieren

static lv_obj_t *area, *picture, *dot, *beam, *credit, *note, *turnText, *eta, *zoomKeys[2], *closeKey, *homeKey;
static lv_point_t beamPts[2];
static bool full = false, loose = false, finger = false;     // loose: verschoben, folgt nicht mehr der eigenen Position
static double looseX, looseY;
static float zoom = 16, turn = 0;
static uint32_t handAt = 0, touchedAt = 0;
static int missing = 0, found = 0;
static bool painted = false, dark = false;

static void show(lv_obj_t *o, bool on) { if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); }
static bool guiding() { return state.navText.length() || state.navDistance.length(); }

// ---------- Was zu sehen sein soll ----------
static bool nightOutside()                        // steht die Sonne am Ort tiefer als 3 Grad unter dem Horizont?
{
    const time_t now = time(nullptr);
    if (now < 1700000000) return false;
    const float day = (now % 31557600) / 86400.0f, tilt = -0.4093f * cosf(2 * (float)M_PI * (day + 10) / 365.25f);
    const float noon = ((now % 86400) / 240.0f - 180 + (float)state.lon) * (float)M_PI / 180, lat = state.lat * M_PI / 180;
    return sinf(lat) * sinf(tilt) + cosf(lat) * cosf(tilt) * cosf(noon) < -0.052f;
}
static bool darkMap() { return settings.mapLook == 2 || (settings.mapLook == 0 && nightOutside()); }
static void autoZoom()                            // auf langen Strecken weiter weg, vor dem Abbiegen näher
{
    if (!guiding() || (handAt && millis() - handAt < BY_HAND)) return;
    handAt = 0;
    const float v = state.gpsAt && millis() - state.gpsAt < 10000 ? state.speed : 0;
    float want = v < 12 ? 17 : v < 40 ? 16 : v < 90 ? 15 : 14;
    String d = state.navDistance;                 // "250 m" oder "1,2 km"
    d.replace(',', '.');
    const float meters = d.toFloat() * (d.indexOf("km") > 0 ? 1000 : 1);
    if (meters > 0) {                             // die Abbiegung soll gerade noch ins Bild passen
        const float ahead = (full ? FULL_H : SMALL_H) * 0.55f;
        want = constrain(log2f(156543 * cosf(state.lat * M_PI / 180) * ahead / meters), want, 17.0f);
    }
    if (fabsf(want - zoom) > 0.7f) zoom = roundf(want);      // nicht hin und her
}
bool mapWish(MapWish &w)
{
    if (!uiMapVisible() || !state.hasPos) return false;
    if (loose && !finger && guiding() && millis() - touchedAt > REST) loose = false;
    if (!loose) {
        autoZoom();
        // Im Stehen gibt es keine Richtung: die letzte bleibt. Kleine Schwankungen nicht mitmachen
        const float to = !settings.mapTurn ? 0 : state.course >= 0 ? state.course * (float)M_PI / 180 : turn;
        if (!settings.mapTurn || fabsf(remainderf(to - turn, 2 * (float)M_PI)) > 0.09f) turn = to;
    }
    MapView &v = w.view;
    v.w = WIDTH;
    v.h = full ? FULL_H : SMALL_H;
    v.ax = v.w / 2;
    v.ay = (int)(v.h * (settings.mapTurn ? 0.66f : 0.5f));   // mehr von dem zeigen, was kommt
    v.zoom = zoom;
    v.turn = turn;
    if (loose) { v.x = looseX; v.y = looseY; } else {
        mapWorld(state.lat, state.lon, v.x, v.y);
        v.x = floor(v.x);
        v.y = floor(v.y);
    }
    static uint32_t checkedAt = 0;
    static int look = -1;
    if (look != settings.mapLook || millis() - checkedAt > 60000) { look = settings.mapLook; checkedAt = millis(); dark = darkMap(); }
    w.dark = dark;
    w.finger = finger;
    return true;
}
void mapShow(const lv_img_dsc_t *image, const MapView &v, int missingNow, int foundNow)
{
    missing = missingNow;
    found = foundNow;
    painted = true;
    lv_img_set_src(picture, image);
    double x, y;
    float sx, sy;
    mapWorld(state.lat, state.lon, x, y);
    v.toScreen(x, y, sx, sy);
    const bool inside = sx > -20 && sy > -20 && sx < v.w + 20 && sy < v.h + 20;
    show(dot, inside);
    show(beam, inside && state.course >= 0);
    if (inside) {
        lv_obj_set_pos(dot, lroundf(sx) - 13, lroundf(sy) - 13);
        const float a = state.course * (float)M_PI / 180 - v.turn, dx = 34 * sinf(a), dy = -34 * cosf(a);
        const float left = min(0.0f, dx), top = min(0.0f, dy);
        beamPts[0] = { (lv_coord_t)lroundf(-left), (lv_coord_t)lroundf(-top) };
        beamPts[1] = { (lv_coord_t)lroundf(dx - left), (lv_coord_t)lroundf(dy - top) };
        lv_line_set_points(beam, beamPts, 2);
        lv_obj_set_pos(beam, lroundf(sx + left), lroundf(sy + top));
    }
    uiMapChanged();
}

// ---------- Anzeige ----------
static String hint()
{
    if (!state.hasPos) return bleConnected() ? "Warte auf den Standort vom Handy..." : "Kein Handy verbunden. Von ihm kommt der Standort.";
    if (!painted || !missing) return "";
    switch (mapSource()) {
        case MAP_WIFI: return found ? "" : "Karte wird geladen...";
        case MAP_PHONE: return found ? "" : "Karte kommt übers Handy...";
        case MAP_IDLE: return "";
        default: break;
    }
    if (mapTrouble().length()) return mapTrouble();
    if (bleConnected() && !state.phoneMap && !netConnected()) return "Die Kartenbilder brauchen WLAN oder die Handy-App 1.19.0.";
    if (!bleConnected() && !netConnected()) return "Keine Kartenbilder: kein WLAN und kein Handy.";
    return "Kartenbilder nicht erreichbar, neuer Versuch folgt.";
}
void uiMapChanged()
{
    if (!area) return;
    const bool map = state.hasPos && painted;
    for (lv_obj_t *o : { picture, credit, zoomKeys[0], zoomKeys[1] }) show(o, map);
    if (!map) { show(dot, false); show(beam, false); }
    show(closeKey, full);
    show(homeKey, map && loose);
    lv_obj_set_style_bg_color(dot, lv_color_hex(state.posAt && millis() - state.posAt < 10000 ? BLUE : 0x777777), 0);     // grau = veraltet
    const String text = hint();
    setText(note, text.c_str());
    show(note, text.length());
    const bool arrival = state.navEta.length();
    if (arrival) setText(eta, ((state.navAction == "arrive" && !state.navDistance.length() ? "" : "Ankunft ") + state.navEta).c_str());
    show(eta, arrival && !full);
    const bool turning = full && guiding();       // im Vollbild verdeckt die Karte den grossen Hinweis
    show(turnText, turning);
    if (turning) setText(turnText, (state.navDistance + (state.navDistance.length() && state.navText.length() ? "  " : "") + state.navText + (state.navEta.length() ? "\n" + state.navEta : "")).c_str());
}
static void setFull(bool on)
{
    full = on;
    loose = finger = false;
    lv_obj_set_pos(area, 0, on ? 0 : SMALL_Y);
    lv_obj_set_size(area, WIDTH, on ? FULL_H : SMALL_H);
    lv_obj_align(credit, LV_ALIGN_BOTTOM_MID, 0, on ? -6 : -24);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, on ? 200 : 60);
    if (on) { lv_obj_move_foreground(area); lv_obj_clear_flag(picture, LV_OBJ_FLAG_GESTURE_BUBBLE); }
    else lv_obj_add_flag(picture, LV_OBJ_FLAG_GESTURE_BUBBLE);
    uiMapChanged();
    mapHurry();
}
bool mapViewBright() { return full && !dark && painted; }
bool mapViewSmall()
{
    if (!full) return false;
    setFull(false);
    return true;
}

// ---------- Finger ----------
static MapView view()                             // wie sie gerade gewünscht ist
{
    MapWish w;
    mapWish(w);
    return w.view;
}
static void holdAt(MapView v, double wx, double wy, float sx, float sy)      // dieser Ort soll an dieser Stelle liegen
{
    double x, y;
    v.toWorld(sx, sy, x, y);
    looseX = constrain(v.x + wx - x, 0.0, 256.0 * (1 << FINE));
    looseY = constrain(v.y + wy - y, 0.0, 256.0 * (1 << FINE));
    loose = true;
    zoom = v.zoom;
    uiMapChanged();
    mapHurry();
}
static void onFinger(lv_event_t *e)
{
    static lv_point_t first, last;
    static int fingers;
    static bool used;
    static float apart0, zoom0;
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CLICKED && !full) { if (painted) setFull(true); return; }
    if (!full || !state.hasPos) return;
    lv_indev_t *touch = lv_indev_get_act();
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        if (finger) { finger = false; touchedAt = millis(); mapHurry(); }
        return;
    }
    if (!touch || (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING)) return;
    lv_point_t p, other;
    lv_indev_get_point(touch, &p);
    if (code == LV_EVENT_PRESSED) { first = last = p; fingers = 1; used = false; return; }
    touchedAt = millis();
    const bool two = touchSecond(other);
    if (!two && !used && abs(p.x - first.x) < 10 && abs(p.y - first.y) < 10) return;
    used = finger = true;
    MapView v = view();
    double wx, wy;
    if (two) {
        const float apart = max(20.0f, hypotf(p.x - other.x, p.y - other.y));
        const lv_point_t middle = { (lv_coord_t)((p.x + other.x) / 2), (lv_coord_t)((p.y + other.y) / 2) };
        if (fingers != 2) { apart0 = apart; zoom0 = zoom; last = middle; }
        fingers = 2;
        handAt = millis() | 1;
        v.toWorld(last.x, last.y, wx, wy);
        v.zoom = constrain(zoom0 + log2f(apart / apart0), ZOOM_MIN, ZOOM_MAX);
        last = middle;
        return holdAt(v, wx, wy, middle.x, middle.y);
    }
    if (fingers != 1) { fingers = 1; last = p; return; }     // der andere Finger ist weg: hier weitermachen
    if (p.x == last.x && p.y == last.y) return;
    v.toWorld(last.x, last.y, wx, wy);
    last = p;
    holdAt(v, wx, wy, p.x, p.y);
}
static void onZoom(lv_event_t *e)
{
    zoom = constrain(roundf(zoom) + (int)(intptr_t)lv_event_get_user_data(e), ZOOM_MIN, ZOOM_MAX);
    handAt = touchedAt = millis() | 1;
    mapHurry();
}

lv_obj_t *mapViewBuild(lv_obj_t *page)
{
    area = box(page, WIDTH, SMALL_H, 0, 0, 0, 0);
    lv_obj_clear_flag(area, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(area, LV_OBJ_FLAG_GESTURE_BUBBLE);
    picture = lv_img_create(area);
    lv_obj_add_flag(picture, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(picture, onFinger, LV_EVENT_ALL, nullptr);
    beam = lv_line_create(area);
    lv_obj_set_style_line_width(beam, 8, 0);
    lv_obj_set_style_line_rounded(beam, true, 0);
    lv_obj_set_style_line_color(beam, lv_color_hex(BLUE), 0);
    dot = box(area, 26, 26, 13, BLUE, 0xFFFFFF, 4);
    for (lv_obj_t *o : { beam, dot }) lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    credit = label(area, "© OpenStreetMap");
    note = wrapped(area, "");
    turnText = wrapped(area, "", &font_de_20);
    eta = label(area, "");
    for (lv_obj_t *o : { credit, note, turnText, eta }) {
        lv_obj_set_style_bg_color(o, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_70, 0);
        lv_obj_set_style_radius(o, 12, 0);
        lv_obj_set_style_pad_hor(o, 10, 0);
        lv_obj_set_style_pad_ver(o, 2, 0);
    }
    lv_obj_set_pos(eta, 12, 10);
    lv_obj_set_width(note, 300);
    lv_obj_set_width(turnText, 300);
    lv_obj_align(turnText, LV_ALIGN_TOP_MID, 0, 62);
    auto key = [](const char *text, lv_event_cb_t cb, void *user, int w) {
        lv_obj_t *b = button(area, text, cb, user, w);
        lv_obj_set_height(b, 56);
        return b;
    };
    for (int i = 0; i < 2; i++) {
        zoomKeys[i] = key(i ? LV_SYMBOL_MINUS : LV_SYMBOL_PLUS, onZoom, (void *)(intptr_t)(i ? -1 : 1), 56);
        lv_obj_align(zoomKeys[i], LV_ALIGN_RIGHT_MID, -10, i ? 48 : -20);
    }
    closeKey = key(LV_SYMBOL_CLOSE, [](lv_event_t *) { mapViewSmall(); }, nullptr, 72);
    lv_obj_align(closeKey, LV_ALIGN_BOTTOM_MID, -42, -40);
    homeKey = key(LV_SYMBOL_GPS, [](lv_event_t *) { loose = false; uiMapChanged(); mapHurry(); }, nullptr, 72);
    lv_obj_set_style_bg_color(homeKey, lv_color_hex(BLUE), 0);
    lv_obj_align(homeKey, LV_ALIGN_BOTTOM_MID, 42, -40);
    setFull(false);
    return area;
}
