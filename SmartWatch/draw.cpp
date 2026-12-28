// App „Zeichnen“: mit dem Finger malen, rückgängig machen und als PNG auf der SD-Karte speichern.
// Das Blatt bleibt im Speicher, bis die Uhr neu startet oder man ein neues beginnt.
#include <SD_MMC.h>
#include <atomic>
#include "lvgl_v8_port.h"
#include "ui_kit.h"

extern "C" unsigned lodepng_encode24(unsigned char **out, size_t *outsize, const unsigned char *image, unsigned w, unsigned h);

static const int W = 410, H = 424;
static const size_t BYTES = W * H * sizeof(lv_color_t), MAX_UNDO = 1500000;
static const char *FOLDER = "/zeichnungen";
static const uint32_t PAPER = 0x000000, BAR = 0x1C1C20, ACTIVE = 0x1F5FAF;
static const uint32_t COLORS[] = { 0xFFFFFF, 0x9A9AA0, 0xFF3040, 0xFF7A00, 0xFFD60A, 0x3BD12F, 0x22E6E0, 0x2F9BFF, 0x8E4BFF, 0xFF5FB0, 0x9C6432, 0x0B7A3B };
static const int COLOR_COUNT = sizeof(COLORS) / sizeof(COLORS[0]);
static const int RADIUS[] = { 2, 5, 11 };

static lv_color_t *pixels = nullptr;              // das Blatt; bleibt belegt (PSRAM), die Seite zeigt darauf
static lv_color_t *before = nullptr;              // so sah es vor dem laufenden Strich aus, nur solange die App offen ist
static lv_img_dsc_t image;
struct Step { lv_area_t area; lv_color_t *old; };
static std::vector<Step> steps;                   // was die letzten Striche überdeckt haben
static size_t stepBytes = 0;
static uint32_t color = COLORS[0];
static int width = 1;
static bool erasing = false, saved = false;
static lv_obj_t *canvas, *penButton, *eraserButton;

// ---------- Malen ----------
static bool drawing = false;
static lv_area_t dirty;                           // vom laufenden Strich berührt
static lv_point_t last, middle;                   // letzter Punkt und bis wohin schon gemalt ist

static void show(const lv_area_t &a)
{
    lv_area_t page;
    lv_obj_get_coords(canvas, &page);
    const lv_area_t r = { (lv_coord_t)(a.x1 + page.x1), (lv_coord_t)(a.y1 + page.y1), (lv_coord_t)(a.x2 + page.x1), (lv_coord_t)(a.y2 + page.y1) };
    lv_obj_invalidate_area(canvas, &r);
}
static int radius() { return erasing ? RADIUS[width] * 2 + 4 : RADIUS[width]; }
static void dot(int x, int y, int r, lv_color_t c)
{
    for (int dy = -r; dy <= r; dy++) {
        const int v = y + dy;
        if (v < 0 || v >= H) continue;
        const int half = sqrtf((r + 0.5f) * (r + 0.5f) - dy * dy), from = max(0, x - half), to = min(W - 1, x + half);
        for (int u = from; u <= to; u++) pixels[v * W + u] = c;
    }
}
static void curve(lv_point_t a, lv_point_t via, lv_point_t b)     // weicher Bogen von a nach b
{
    const int r = radius();
    const lv_color_t c = lv_color_hex(erasing ? PAPER : color);
    const float length = hypotf(via.x - a.x, via.y - a.y) + hypotf(b.x - via.x, b.y - via.y);
    const int count = max(1, (int)ceilf(length / max(1.0f, r / 3.0f)));
    for (int i = 0; i <= count; i++) {
        const float t = (float)i / count, s = 1 - t;
        dot(lroundf(s * s * a.x + 2 * s * t * via.x + t * t * b.x), lroundf(s * s * a.y + 2 * s * t * via.y + t * t * b.y), r, c);
    }
    lv_area_t box = { (lv_coord_t)(min(a.x, min(via.x, b.x)) - r), (lv_coord_t)(min(a.y, min(via.y, b.y)) - r),
                      (lv_coord_t)(max(a.x, max(via.x, b.x)) + r), (lv_coord_t)(max(a.y, max(via.y, b.y)) + r) };
    const lv_area_t sheet = { 0, 0, W - 1, H - 1 };
    if (!_lv_area_intersect(&box, &box, &sheet)) return;
    if (dirty.x1 > dirty.x2) dirty = box; else _lv_area_join(&dirty, &dirty, &box);
    show(box);
}
static bool blank()
{
    const lv_color_t paper = lv_color_hex(PAPER);
    for (int i = 0; i < W * H; i++) if (pixels[i].full != paper.full) return false;
    return true;
}
static void copyArea(lv_color_t *to, const lv_color_t *from, const lv_area_t &a, bool packed, bool unpack)
{
    const int w = lv_area_get_width(&a);
    for (int y = a.y1, i = 0; y <= a.y2; y++, i++)
        memcpy(to + (packed ? i * w : y * W + a.x1), from + (unpack ? i * w : y * W + a.x1), w * sizeof(lv_color_t));
}
static void forget(size_t index)
{
    stepBytes -= lv_area_get_size(&steps[index].area) * sizeof(lv_color_t);
    free(steps[index].old);
    steps.erase(steps.begin() + index);
}
static void remember(const lv_area_t &a)          // dieser Bereich hat sich geändert
{
    saved = false;
    if (!before) return;
    const size_t size = lv_area_get_size(&a) * sizeof(lv_color_t);
    while (!steps.empty() && (stepBytes + size > MAX_UNDO || steps.size() >= 50)) forget(0);
    if (lv_color_t *old = (lv_color_t *)ps_malloc(size)) {
        copyArea(old, before, a, true, false);
        steps.push_back({ a, old });
        stepBytes += size;
    } else while (!steps.empty()) forget(0);      // ältere Schritte passen ohne diesen nicht mehr
    copyArea(before, pixels, a, false, false);
}
static void finish()
{
    if (!drawing) return;
    drawing = false;
    curve(middle, last, last);
    if (dirty.x1 <= dirty.x2) remember(dirty);
}
static void undo()
{
    finish();
    if (steps.empty() || !before) return;
    const lv_area_t a = steps.back().area;
    copyArea(pixels, steps.back().old, a, false, true);
    copyArea(before, pixels, a, false, false);
    forget(steps.size() - 1);
    saved = false;
    show(a);
}
static void wipe()
{
    finish();
    if (blank()) return;
    const lv_area_t all = { 0, 0, W - 1, H - 1 };
    for (int i = 0; i < W * H; i++) pixels[i] = lv_color_hex(PAPER);
    remember(all);
    show(all);
}
static void onDraw(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) { finish(); return; }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) return;
    lv_point_t p;
    lv_indev_get_point(lv_indev_get_act(), &p);
    lv_area_t page;
    lv_obj_get_coords(canvas, &page);
    p.x -= page.x1;
    p.y -= page.y1;
    if (code == LV_EVENT_PRESSED) {
        finish();
        drawing = true;
        dirty = { 1, 1, 0, 0 };
        last = middle = p;
        curve(p, p, p);
    } else if (drawing && (p.x != last.x || p.y != last.y)) {
        const lv_point_t half = { (lv_coord_t)((last.x + p.x) / 2), (lv_coord_t)((last.y + p.y) / 2) };
        curve(middle, last, half);
        middle = half;
        last = p;
    }
}

// ---------- Speichern ----------
// Ein eigener Task packt das Bild, auf Kern 1: Kern 0 darf nicht so lange besetzt sein
static std::atomic<bool> saving{ false };
static std::atomic<const char *> failed{ nullptr };
static bool waiting = false;                      // das Ergebnis steht noch nicht da
static lv_obj_t *saveNote = nullptr;
bool drawSaving() { return saving; }

struct SaveJob { uint8_t *rgb; };
static String freeName()
{
    char name[40];
    const time_t now = time(nullptr);
    struct tm t;
    localtime_r(&now, &t);
    if (t.tm_year >= 124) {
        strftime(name, sizeof(name), "%Y-%m-%d %H.%M.%S", &t);
        const String path = String(FOLDER) + "/" + name + ".png";
        if (!SD_MMC.exists(path)) return path;
    }
    for (int i = 1;; i++) {
        const String path = String(FOLDER) + "/Zeichnung " + String(i) + ".png";
        if (!SD_MMC.exists(path)) return path;
    }
}
static const char *write(const uint8_t *rgb)      // nullptr = gespeichert
{
    if (!sdMount()) return "Zum Speichern braucht die Uhr eine SD-Karte.";
    unsigned char *png = nullptr;
    size_t size = 0;
    if (lodepng_encode24(&png, &size, rgb, W, H) || !png) { if (png) lv_mem_free(png); return "Zu wenig Speicher."; }
    SD_MMC.mkdir(FOLDER);
    const String path = freeName(), temp = path + ".neu";
    File f = SD_MMC.open(temp, FILE_WRITE);
    const bool ok = f && f.write(png, size) == size;
    f.close();
    lv_mem_free(png);
    if (ok && SD_MMC.rename(temp, path)) return nullptr;
    SD_MMC.remove(temp);
    return "Die SD-Karte fehlt, ist voll oder defekt.";
}
static void saveTask(void *arg)
{
    SaveJob *job = (SaveJob *)arg;
    failed = write(job->rgb);
    free(job->rgb);
    delete job;
    saving = false;
    vTaskDelete(nullptr);
}
static void save()
{
    finish();
    lv_obj_t *o = openOverlay("Speichern");
    saveNote = wrapped(o, "Wird gespeichert...");
    lv_obj_add_event_cb(saveNote, [](lv_event_t *e) { if (lv_event_get_target(e) == saveNote) saveNote = nullptr; }, LV_EVENT_DELETE, nullptr);
    button(o, "OK", onClose, nullptr, 320);
    if (saving) return;                           // das läuft noch, sein Ergebnis kommt gleich
    if (blank()) { setText(saveNote, "Das Blatt ist leer."); return; }
    if (saved) { setText(saveNote, "Diese Zeichnung ist schon gespeichert."); return; }
    uint8_t *rgb = (uint8_t *)ps_malloc(W * H * 3);
    if (!rgb) { setText(saveNote, "Zu wenig Speicher."); return; }
    for (int i = 0; i < W * H; i++) {
        const uint32_t c = lv_color_to32(pixels[i]);
        rgb[i * 3] = c >> 16;
        rgb[i * 3 + 1] = c >> 8;
        rgb[i * 3 + 2] = c;
    }
    SaveJob *job = new SaveJob{ rgb };
    failed = nullptr;
    saving = waiting = saved = true;              // malt man inzwischen weiter, gilt sie wieder als ungespeichert
    if (xTaskCreatePinnedToCore(saveTask, "zeichnung", 12288, job, 1, nullptr, 1) == pdPASS) return;
    saving = waiting = saved = false;
    free(rgb);
    delete job;
    setText(saveNote, "Zu wenig Speicher.");
}
static void drawTick()
{
    if (!waiting || saving) return;
    waiting = false;
    const char *error = failed;
    if (error) saved = false;
    if (saveNote) setText(saveNote, error ? error : "Gespeichert. Du findest sie unter Dateien im Ordner zeichnungen, auch in der Handy-App.");
    else if (error && !overlay) uiAlert("Nicht gespeichert", error);
}

// ---------- Oberfläche ----------
static void refreshBar()
{
    lv_obj_set_style_bg_color(penButton, lv_color_hex(erasing ? 0x2A2A2E : ACTIVE), 0);
    lv_obj_set_style_bg_color(eraserButton, lv_color_hex(erasing ? ACTIVE : 0x2A2A2E), 0);
    lv_obj_invalidate(penButton);
}
static void drawPen(lv_event_t *e)                // Punkt in Farbe und Dicke des Stifts
{
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2, r = RADIUS[width] + 5;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.radius = LV_RADIUS_CIRCLE;
    d.bg_color = lv_color_hex(color);
    d.border_color = lv_color_white();
    d.border_width = 2;
    const lv_area_t c = { (lv_coord_t)(x - r), (lv_coord_t)(y - r), (lv_coord_t)(x + r), (lv_coord_t)(y + r) };
    lv_draw_rect(lv_event_get_draw_ctx(e), &d, &c);
}
static void drawEraser(lv_event_t *e)             // schräger Radiergummi mit Hülle
{
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2;
    auto point = [&](int dx, int dy) { return lv_point_t{ (lv_coord_t)(x + dx), (lv_coord_t)(y + dy) }; };
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_white();
    const lv_point_t sleeve[4] = { point(5, -16), point(18, -3), point(5, 10), point(-8, -3) };
    lv_draw_polygon(lv_event_get_draw_ctx(e), &d, sleeve, 4);
    d.bg_color = lv_color_hex(0xFF8FA3);
    const lv_point_t tip[4] = { point(-10, -1), point(3, 12), point(-3, 18), point(-16, 5) };
    lv_draw_polygon(lv_event_get_draw_ctx(e), &d, tip, 4);
}
static void drawUndo(lv_event_t *e)               // Pfeil im Bogen zurück
{
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2;
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.color = lv_color_white();
    d.width = 4;
    d.rounded = 1;
    const lv_point_t c = { (lv_coord_t)(x + 2), (lv_coord_t)(y + 4) };
    lv_draw_arc(ctx, &d, &c, 13, 200, 90);
    lv_draw_rect_dsc_t s;
    lv_draw_rect_dsc_init(&s);
    s.bg_color = lv_color_white();
    const lv_point_t head[3] = { { (lv_coord_t)(x - 19), (lv_coord_t)(y - 10) }, { (lv_coord_t)(x - 2), (lv_coord_t)(y - 1) }, { (lv_coord_t)(x - 17), (lv_coord_t)(y + 8) } };
    lv_draw_polygon(ctx, &s, head, 3);
}

static lv_obj_t *widthButtons[3];
static void markWidth()
{
    for (int i = 0; i < 3; i++) lv_obj_set_style_border_width(widthButtons[i], i == width ? 3 : 0, 0);
}
static void openPen(lv_event_t *)                 // Farbe wählen schliesst, die Dicke lässt offen
{
    finish();
    lv_obj_t *o = openOverlay("Stift");
    lv_obj_t *r = row(o);
    for (int i = 0; i < 3; i++) {
        lv_obj_t *b = button(r, "", [](lv_event_t *e) { width = (int)(intptr_t)lv_event_get_user_data(e); markWidth(); refreshBar(); }, (void *)(intptr_t)i, 100);
        lv_obj_set_style_border_color(b, lv_color_white(), 0);
        lv_obj_center(box(b, RADIUS[i] * 2 + 2, RADIUS[i] * 2 + 2, LV_RADIUS_CIRCLE, 0xFFFFFF, 0, 0));
        widthButtons[i] = b;
    }
    markWidth();
    for (int i = 0; i < COLOR_COUNT; i++) {
        if (i % 4 == 0) { r = row(o); lv_obj_add_flag(r, LV_OBJ_FLAG_OVERFLOW_VISIBLE); }
        lv_obj_t *b = button(r, "", [](lv_event_t *e) {
            color = COLORS[(intptr_t)lv_event_get_user_data(e)];
            erasing = false;
            refreshBar();
            closeOverlay();
        }, (void *)(intptr_t)i, 64, COLORS[i]);
        lv_obj_set_height(b, 64);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_color(b, lv_color_white(), 0);
        lv_obj_set_style_outline_color(b, lv_color_white(), 0);
        lv_obj_set_style_outline_pad(b, 3, 0);
        lv_obj_set_style_outline_width(b, COLORS[i] == color ? 3 : 0, 0);
    }
    button(o, "Zurück", onClose, nullptr, 200);
}
static void openMenu(lv_event_t *)
{
    finish();
    lv_obj_t *o = openOverlay("Zeichnung");
    button(o, "Speichern", [](lv_event_t *) { save(); }, nullptr, 320, ACTIVE);
    button(o, "Neues Blatt", [](lv_event_t *) { closeOverlay(); wipe(); }, nullptr, 320);
    button(o, "Weiter zeichnen", onClose, nullptr, 320);
    button(o, "Beenden", [](lv_event_t *) { closeOverlay(); uiOpenApps(); }, nullptr, 320);
}
static void drawOpen(lv_obj_t *t)
{
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_color(t, lv_color_hex(BAR), 0);
    if (!pixels && (pixels = (lv_color_t *)ps_malloc(BYTES))) for (int i = 0; i < W * H; i++) pixels[i] = lv_color_hex(PAPER);
    if (!pixels) { lv_obj_center(wrapped(t, "Zu wenig Speicher zum Zeichnen.")); return; }
    if (!before && (before = (lv_color_t *)ps_malloc(BYTES))) memcpy(before, pixels, BYTES);
    image.header.always_zero = 0;
    image.header.w = W;
    image.header.h = H;
    image.header.cf = LV_IMG_CF_TRUE_COLOR;
    image.data_size = BYTES;
    image.data = (const uint8_t *)pixels;
    canvas = lv_img_create(t);
    lv_img_set_src(canvas, &image);
    lv_obj_add_flag(canvas, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_clear_flag(canvas, LV_OBJ_FLAG_GESTURE_BUBBLE);        // ein Strich ist kein Wischen
    lv_obj_add_event_cb(canvas, onDraw, LV_EVENT_ALL, nullptr);
    penButton = button(t, "", openPen, nullptr, 70);
    lv_obj_add_event_cb(penButton, drawPen, LV_EVENT_DRAW_MAIN_END, nullptr);
    eraserButton = button(t, "", [](lv_event_t *) { finish(); erasing = !erasing; refreshBar(); }, nullptr, 70);
    lv_obj_add_event_cb(eraserButton, drawEraser, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_t *back = button(t, "", [](lv_event_t *) { undo(); }, nullptr, 70);
    lv_obj_add_event_cb(back, drawUndo, LV_EVENT_DRAW_MAIN_END, nullptr);
    lv_obj_t *menu = button(t, LV_SYMBOL_LIST, openMenu, nullptr, 70);
    int x = -123;
    for (lv_obj_t *b : { penButton, eraserButton, back, menu }) {
        lv_obj_set_height(b, 54);
        lv_obj_align(b, LV_ALIGN_TOP_MID, x, H + 8);
        x += 82;
    }
    refreshBar();
}
static void drawClose()                           // das Blatt bleibt, nur Rückgängig ist weg
{
    finish();
    while (!steps.empty()) forget(0);
    free(before);
    before = nullptr;
}
const Tool DRAW_TOOL = { "draw", drawOpen, drawTick, drawClose, finish, nullptr, nullptr };
