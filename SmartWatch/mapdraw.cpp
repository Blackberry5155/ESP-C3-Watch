// Die Karte malen: verschoben, vergrössert und gedreht aus den Kacheln, die da sind. Darüber die Route.
#include <math.h>
#include <mutex>
#include "lvgl_v8_port.h"
#include "ui_kit.h"
#include "map.h"
#include "pixels.h"
// PNG-Dekoder aus LVGL (C, der dortige Header deklariert ihn für C++ falsch)
extern "C" unsigned lodepng_decode32(unsigned char **out, unsigned *w, unsigned *h, const unsigned char *in, size_t insize);

static const int TILE = 256, W = 410, H = 502;
struct Slot { Tile t; uint16_t *px = nullptr; uint32_t used = 0; };
static Slot slots[20];                            // sichtbar sind höchstens MAX_NEED; PSRAM bekommen sie erst, wenn man sie braucht
static std::mutex guard;                          // slots, need und dark benutzen zwei Tasks
static uint32_t counter = 0;
static bool dark = false, fresh = false;          // fresh: es kam eine Kachel dazu
static Tile need[MAX_NEED];
static int needs = 0;

void mapWorld(double lat, double lon, double &x, double &y)
{
    const double n = (double)TILE * (1 << FINE), r = lat * M_PI / 180;
    x = (lon + 180) / 360 * n;
    y = (1 - asinh(tan(r)) / M_PI) / 2 * n;
}

// ---------- Farben ----------
// Hell: kräftiger als das Original, das auf dem kleinen Display blass wirkt.
// Dunkel: Helligkeit umgekehrt, Farbtöne bleiben. Weisse Strassen werden heller als das Land, farbige leuchten
static uint16_t tint(int r, int g, int b)
{
    const int hi = max(r, max(g, b)), lo = min(r, min(g, b)), light = (hi + lo) / 2, rich = hi - lo;
    int base = light, more = 27;                  // Sechzehntel
    if (dark) {
        base = light > 238 ? 24 + (light - 238) * 70 / 17 : 24 + (238 - light) * 205 / 238;
        if (r == hi && rich > 30) base += min(rich - 30, 60);
        more = 20;
    }
    auto out = [&](int c) { return (uint32_t)constrain(base + (c - light) * more / 16, 0, 255); };
    const uint16_t c = (out(r) & 0xF8) << 8 | (out(g) & 0xFC) << 3 | out(b) >> 3;
    return c >> 8 | c << 8;
}
static uint16_t land() { return tint(0xF2, 0xEF, 0xE9); }

// ---------- Kacheln ----------
static Slot *findSlot(int z, int x, int y)
{
    for (Slot &s : slots) if (s.t.z == z && s.t.x == x && s.t.y == y) { s.used = ++counter; return &s; }
    return nullptr;
}
bool mapStore(const uint8_t *png, size_t length, const Tile &t)
{
    if (length < 24 || memcmp(png, "\x89PNG\r\n\x1a\n", 8)) return false;
    auto be32 = [&](int i) { return (uint32_t)png[i] << 24 | png[i + 1] << 16 | png[i + 2] << 8 | png[i + 3]; };
    if (be32(16) != TILE || be32(20) != TILE) return false;
    unsigned char *rgba = nullptr;
    unsigned w = 0, h = 0;
    const unsigned error = lodepng_decode32(&rgba, &w, &h, png, length);
    if (error || !rgba) { Serial.printf("Karte: PNG-Fehler %u\n", error); if (rgba) lv_mem_free(rgba); return false; }
    std::lock_guard<std::mutex> l(guard);
    Slot *s = nullptr;
    for (Slot &c : slots) {                       // ein leerer Platz, sonst der am längsten unbenutzte
        if (c.t == t) { s = &c; break; }
        if (!s || c.used < s->used) s = &c;
    }
    if (!s->px && !(s->px = (uint16_t *)ps_malloc(TILE * TILE * 2))) {
        s = nullptr;                              // kein Speicher mehr: einen belegten Platz nehmen
        for (Slot &c : slots) if (c.px && (!s || c.used < s->used)) s = &c;
    }
    if (s) {
        uint32_t last = 0xFFFFFFFF;
        uint16_t color = 0;
        for (int i = 0; i < TILE * TILE; i++) {   // gleiche Farben stehen meist nebeneinander
            const uint8_t *c = rgba + i * 4;
            const uint32_t now = c[0] << 16 | c[1] << 8 | c[2];
            if (now != last) { last = now; color = tint(c[0], c[1], c[2]); }
            s->px[i] = color;
        }
        s->t = t;
        s->used = ++counter;
        for (int i = 0; i < needs; i++) if (need[i] == t) { need[i] = need[--needs]; break; }
        fresh = true;
    }
    lv_mem_free(rgba);
    return s;
}
void mapEmpty()
{
    std::lock_guard<std::mutex> l(guard);
    for (Slot &s : slots) { free(s.px); s = Slot(); }
    needs = 0;
}
int mapNeed(Tile *out)
{
    std::lock_guard<std::mutex> l(guard);
    std::copy(need, need + needs, out);
    return needs;
}

// ---------- Malen ----------
// Ein Feld der Karte: die Kachel selbst, sonst ein Ausschnitt einer gröberen oder die vier feineren. So bleibt beim Zoomen nichts leer
struct Cell { const uint16_t *px[4] = {}; uint8_t up = 0; bool split = false; int ox = 0, oy = 0; };
static const int GRID = 7;
static Cell cells[GRID * GRID];

static bool fill(Cell &c, int z, int x, int y)    // true = genau diese Kachel
{
    c = Cell();
    if (Slot *s = findSlot(z, x, y)) { c.px[0] = s->px; return true; }
    bool any = false;
    if (z < 18) for (int i = 0; i < 4; i++) if (Slot *s = findSlot(z + 1, x * 2 + (i & 1), y * 2 + (i >> 1))) { c.px[i] = s->px; any = true; }
    if (any) { c.split = true; return false; }
    for (int up = 1; up <= 3 && z - up >= 0; up++)
        if (Slot *s = findSlot(z - up, x >> up, y >> up)) {
            c.px[0] = s->px;
            c.up = up;
            c.ox = (x & ((1 << up) - 1)) << (8 - up);
            c.oy = (y & ((1 << up) - 1)) << (8 - up);
            break;
        }
    return false;
}
static void paint(uint16_t *to, const MapView &v, bool fine, int &found)
{
    std::lock_guard<std::mutex> l(guard);
    const int z = constrain((int)floorf(v.zoom + 0.3f), 1, 18);
    const float scale = exp2f(v.zoom - z), c = cosf(v.turn), s = sinf(v.turn);       // Bildpunkte je Kachelpunkt
    const double shrink = 1.0 / (1 << (FINE - z)), cx = v.x * shrink, cy = v.y * shrink;
    auto world = [&](float sx, float sy, double &u, double &w) {
        const float dx = (sx - v.ax) / scale, dy = (sy - v.ay) / scale;
        u = cx + dx * c - dy * s;
        w = cy + dx * s + dy * c;
    };
    double left = 1e12, top = 1e12, right = -1e12, bottom = -1e12;
    for (int i = 0; i < 4; i++) {
        double u, w;
        world(i & 1 ? v.w : 0, i & 2 ? v.h : 0, u, w);
        left = min(left, u); right = max(right, u); top = min(top, w); bottom = max(bottom, w);
    }
    const int x0 = (int)floor((left - 1) / TILE), y0 = (int)floor((top - 1) / TILE);
    const int nx = min(GRID, (int)floor((right + 1) / TILE) - x0 + 1), ny = min(GRID, (int)floor((bottom + 1) / TILE) - y0 + 1), count = 1 << z;
    float away[MAX_NEED];
    needs = found = 0;
    for (int j = 0; j < ny; j++)
        for (int i = 0; i < nx; i++) {
            Cell &cell = cells[j * GRID + i];
            cell = Cell();
            const int tx = x0 + i, ty = y0 + j;
            if (tx < 0 || ty < 0 || tx >= count || ty >= count) continue;
            // Liegt die gedrehte Kachel überhaupt im Bild?
            const float dx = (float)((tx + 0.5) * TILE - cx) * scale, dy = (float)((ty + 0.5) * TILE - cy) * scale;
            const float mx = v.ax + dx * c + dy * s, my = v.ay - dx * s + dy * c, reach = TILE / 2 * scale * (fabsf(c) + fabsf(s));
            if (mx + reach < 0 || my + reach < 0 || mx - reach > v.w || my - reach > v.h) continue;
            if (fill(cell, z, tx, ty)) { found++; continue; }
            const float d = hypotf(mx - v.w / 2, my - v.h / 2);          // die Mitte zuerst
            int at = min(needs, MAX_NEED - 1);
            if (needs == MAX_NEED && d >= away[at]) continue;
            for (; at && away[at - 1] > d; at--) { away[at] = away[at - 1]; need[at] = need[at - 1]; }
            away[at] = d;
            need[at].z = z; need[at].x = tx; need[at].y = ty;
            if (needs < MAX_NEED) needs++;
        }
    fresh = false;
    const uint16_t nothing = land();
    const int32_t ux = lroundf(c / scale * 65536), wx = lroundf(s / scale * 65536);
    const bool mix = fine && (fabsf(v.turn) > 0.001f || fabsf(scale - 1) > 0.001f);      // sonst passt Punkt auf Punkt
    for (int y = 0; y < v.h; y++) {
        uint16_t *out = to + y * v.w;
        double u0, w0;
        world(0.5f, y + 0.5f, u0, w0);
        int32_t u = (int32_t)((u0 - x0 * (double)TILE) * 65536), w = (int32_t)((w0 - y0 * (double)TILE) * 65536);
        if (mix) { u -= 32768; w -= 32768; }
        for (int x = 0; x < v.w; x++, u += ux, w += wx) {
            const uint32_t i = (uint32_t)u >> 24, j = (uint32_t)w >> 24;
            if (i >= (uint32_t)nx || j >= (uint32_t)ny) { out[x] = nothing; continue; }
            const Cell &cell = cells[j * GRID + i];
            uint32_t fu = u & 0xFFFFFF, fw = w & 0xFFFFFF;
            const uint16_t *px = cell.px[0];
            if (cell.split) {
                fu <<= 1;
                fw <<= 1;
                px = cell.px[fu >> 24 | (fw >> 24) << 1];
                fu &= 0xFFFFFF;
                fw &= 0xFFFFFF;
            } else if (cell.up) {
                fu = (fu >> cell.up) + (cell.ox << 16);
                fw = (fw >> cell.up) + (cell.oy << 16);
            }
            if (!px) { out[x] = nothing; continue; }
            const uint16_t *a = px + (fw >> 16) * TILE + (fu >> 16);
            if (!mix) { out[x] = *a; continue; }
            const int next = (fu >> 16) < TILE - 1, down = (fw >> 16) < TILE - 1 ? TILE : 0;
            const uint32_t across = fu >> 11 & 31;
            const uint16_t *b = a + down;
            if (*a == a[next] && *b == b[next] && *a == *b) { out[x] = *a; continue; }       // Flächen sind einfarbig
            out[x] = pack(blend(blend(spread(*a), spread(a[next]), across), blend(spread(*b), spread(b[next]), across), fw >> 11 & 31));
        }
    }
}

// ---------- Ein Schritt ----------
static uint16_t *frame[2];
static lv_img_dsc_t img[2];
static volatile bool routeNew = false;
void mapRouteChanged() { routeNew = true; }

bool mapDrawBegin()
{
    for (int i = 0; i < 2; i++) {
        if (!(frame[i] = (uint16_t *)ps_malloc(W * H * 2))) return false;
        img[i].header.cf = LV_IMG_CF_TRUE_COLOR;
        img[i].data = (const uint8_t *)frame[i];
    }
    return true;
}
static float half(float by) { return remainderf(by, 2 * (float)M_PI); }        // auf kürzestem Weg
int mapStep()
{
    static MapView shown = {};
    static bool open = false, rough = false;
    static int front = 0;
    MapWish wish;
    lvgl_port_lock(-1);
    const bool visible = mapWish(wish);
    lvgl_port_unlock();
    if (!visible) { open = false; return 200; }
    MapView v = wish.view;
    bool moving = wish.finger;
    if (open && !wish.finger && uiMayMove()) {    // Drehen und Zoomen in kleinen Schritten, damit man die Richtung behält
        const float z = v.zoom - shown.zoom, t = half(v.turn - shown.turn);
        if (fabsf(z) > 0.04f) { v.zoom = shown.zoom + constrain(z * 0.4f, -0.5f, 0.5f); moving = true; }
        if (fabsf(t) > 0.03f) { v.turn = half(shown.turn + t * 0.4f); moving = true; }
    }
    bool again = !open || routeNew || v.x != shown.x || v.y != shown.y || v.zoom != shown.zoom || v.turn != shown.turn || v.h != shown.h || v.ay != shown.ay;
    bool repaint;
    {
        std::lock_guard<std::mutex> l(guard);
        repaint = dark != wish.dark;
        if (repaint) { dark = wish.dark; for (Slot &s : slots) s.t = Tile(); }        // in den anderen Farben neu lesen
        again |= fresh && !moving;
    }
    if (!again && !repaint && !(rough && !moving)) return moving ? 10 : 200;
    routeNew = false;
    int found = 0;
    const int back = front ^ 1;
    paint(frame[back], v, !moving, found);
    routeDraw((lv_color_t *)frame[back], v);
    open = true;
    rough = moving;
    shown = v;
    front = back;
    img[back].header.w = v.w;
    img[back].header.h = v.h;
    img[back].data_size = v.w * v.h * 2;
    Tile unused[MAX_NEED];
    const int missing = mapNeed(unused);
    lvgl_port_lock(-1);
    lv_img_cache_invalidate_src(&img[back]);
    mapShow(&img[back], v, missing, found);
    lvgl_port_unlock();
    return moving ? 5 : 50;
}
