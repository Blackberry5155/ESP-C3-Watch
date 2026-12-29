// Ein Foto im Vollbild vergrössern: zwei Finger, doppelt tippen oder die Tasten, verschieben mit einem Finger.
// Liegt in der Überlagerung, aus der es kommt, und geht darum mit ihr zu (Anruf, Wecker, Nachricht).
#include "lvgl_v8_port.h"
#include "ui_kit.h"

static const int W = 410, H = 502;
static const float MOST = 6, TAPPED = 2.5f;       // 1 = das ganze Foto passt gerade auf das Display
static const int MARGIN = 70;                     // so weit lässt sich der Rand hereinziehen: Ecken und Tasten verdecken sonst etwas

static lv_obj_t *view = nullptr, *note;
static bool closing;
static lv_timer_t *resting;                       // malt es schön, sobald es ruht
static uint16_t *screen;                          // was man sieht
static lv_img_dsc_t image;
static ZoomPicture pic;
static float zoom, midX, midY;                    // midX, midY: diese Stelle des Fotos (0 bis 1) ist in der Mitte
static float fromZoom, fromX, fromY, toZoom, toX, toY;

static float fit() { return min((float)W / pic.w, (float)H / pic.h); }
static void keepInside(float z, float &x, float &y)
{
    auto limit = [z](float &mid, float size, int room) {
        const float shown = size * fit() * z;
        const float most = shown > room ? ((shown - room) / 2 + MARGIN) / shown : 0;
        mid = constrain(mid, 0.5f - most, 0.5f + most);
    };
    limit(x, pic.w, W);
    limit(y, pic.h, H);
}

// ---------- Malen ----------
static inline uint32_t spread(uint16_t c) { c = c >> 8 | c << 8; return (c | (uint32_t)c << 16) & 0x07E0F81F; }
static inline uint16_t pack(uint32_t c) { c |= c >> 16; return (uint16_t)c >> 8 | (uint16_t)(c << 8); }
static inline uint32_t blend(uint32_t a, uint32_t b, uint32_t part) { return (a + ((b - a) * part >> 5)) & 0x07E0F81F; }     // part: 0 bis 31
static void paint(bool fine)
{
    keepInside(zoom, midX, midY);
    const float scale = fit() * zoom;
    const float left = W / 2.0f - midX * pic.w * scale, top = H / 2.0f - midY * pic.h * scale;
    const int x0 = max(0, (int)ceilf(left)), x1 = min(W, (int)floorf(left + pic.w * scale));
    const int y0 = max(0, (int)ceilf(top)), y1 = min(H, (int)floorf(top + pic.h * scale));
    const uint16_t *in = (const uint16_t *)pic.pixels;
    const int32_t step = 65536 / scale;
    const int32_t endX = (pic.w << 16) - 1, endY = (pic.h << 16) - 1;
    for (int y = 0; y < H; y++) {
        uint16_t *out = screen + y * W;
        if (y < y0 || y >= y1 || x0 >= x1) { memset(out, 0, W * 2); continue; }
        memset(out, 0, x0 * 2);
        memset(out + x1, 0, (W - x1) * 2);
        int32_t u = (x0 + 0.5f - left) / scale * 65536;
        const int32_t v = (y + 0.5f - top) / scale * 65536;
        // Schnell: der nächste Bildpunkt. Schön: vier davon gemischt, beim Verkleinern gleichmässig verteilte
        const int32_t apart = step > 65536 ? step / 4 : 32768;
        const bool even = step > 65536;
        const int32_t va = constrain(fine ? v - apart : v, 0, endY), vb = constrain(v + apart, 0, endY);
        const uint16_t *a = in + (va >> 16) * pic.w, *b = in + (vb >> 16) * pic.w;
        if (!fine) for (int x = x0; x < x1; x++, u += step) out[x] = a[constrain(u, 0, endX) >> 16];
        else {
            const uint32_t down = even ? 16 : (va >> 11) & 31;
            for (int x = x0; x < x1; x++, u += step) {
                const int32_t ua = constrain(u - apart, 0, endX), ub = constrain(u + apart, 0, endX);
                const uint32_t across = even ? 16 : (ua >> 11) & 31;
                const int l = ua >> 16, r = ub >> 16;
                out[x] = pack(blend(blend(spread(a[l]), spread(a[r]), across), blend(spread(b[l]), spread(b[r]), across), down));
            }
        }
    }
    lv_obj_invalidate(view);
    // Ganz zu sehen: Wischen gilt wieder wie überall. Sonst verschiebt es das Foto
    if (zoom < 1.02f) lv_obj_add_flag(view, LV_OBJ_FLAG_GESTURE_BUBBLE);
    else lv_obj_clear_flag(view, LV_OBJ_FLAG_GESTURE_BUBBLE);
}
static void moved()                               // noch in Bewegung
{
    paint(false);
    lv_timer_reset(resting);
    lv_timer_resume(resting);
}

// ---------- Bewegen ----------
static void onStep(void *, int32_t at)
{
    const float part = at / 256.0f;
    zoom = fromZoom + (toZoom - fromZoom) * part;
    // Der Ausschnitt soll geradewegs wandern: seine Mitte hängt am Kehrwert der Grösse
    const float way = toZoom == fromZoom ? part : (1 / fromZoom - 1 / zoom) / (1 / fromZoom - 1 / toZoom);
    midX = fromX + (toX - fromX) * way;
    midY = fromY + (toY - fromY) * way;
    moved();
}
static void stop() { lv_anim_del(&zoom, onStep); }
// Die Stelle des Fotos unter (x, y) bleibt, wo sie ist
static void around(float z, float x, float y, float &newX, float &newY)
{
    const float before = fit() * zoom, after = fit() * z;
    newX = midX + (x - W / 2) * (1 / before - 1 / after) / pic.w;
    newY = midY + (y - H / 2) * (1 / before - 1 / after) / pic.h;
    keepInside(z, newX, newY);
}
static void go(float z, float x, float y)
{
    stop();
    toZoom = constrain(z, 1.0f, MOST);
    around(toZoom, x, y, toX, toY);
    if (toZoom == zoom) return;
    fromZoom = zoom;
    fromX = midX;
    fromY = midY;
    if (!uiMayMove()) return onStep(nullptr, 256);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &zoom);
    lv_anim_set_exec_cb(&a, onStep);
    lv_anim_set_values(&a, 0, 256);
    lv_anim_set_time(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

static lv_point_t last, first;                    // letzte Stelle des Fingers, Anfang der Berührung
static int fingers;
static bool dragging, pinched;                    // seit der Finger liegt
static float startApart, startZoom;
static uint32_t tapAt;
static lv_point_t tapped;
static void onFinger(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_indev_t *touch = lv_indev_get_act();
    if (!touch) return;
    lv_point_t p, other;
    lv_indev_get_point(touch, &p);
    if (code == LV_EVENT_PRESSED) {
        stop();
        first = last = p;
        fingers = 1;
        dragging = pinched = false;
    } else if (code == LV_EVENT_PRESSING) {
        if (touchSecond(other)) {
            const float apart = max(20.0f, hypotf(p.x - other.x, p.y - other.y));
            const lv_point_t middle = { (lv_coord_t)((p.x + other.x) / 2), (lv_coord_t)((p.y + other.y) / 2) };
            if (fingers != 2) { startApart = apart; startZoom = zoom; }
            else {
                midX -= (middle.x - last.x) / (fit() * zoom * pic.w);
                midY -= (middle.y - last.y) / (fit() * zoom * pic.h);
                const float z = constrain(startZoom * apart / startApart, 1.0f, MOST);
                around(z, middle.x, middle.y, midX, midY);
                zoom = z;
                moved();
            }
            fingers = 2;
            pinched = true;
            last = middle;
            return;
        }
        if (fingers != 1) { fingers = 1; last = p; return; }          // der andere Finger ist weg: hier weitermachen
        if (!dragging && !pinched && abs(p.x - first.x) < 12 && abs(p.y - first.y) < 12) return;
        dragging = true;
        if (zoom < 1.02f || (p.x == last.x && p.y == last.y)) { last = p; return; }
        midX -= (p.x - last.x) / (fit() * zoom * pic.w);
        midY -= (p.y - last.y) / (fit() * zoom * pic.h);
        last = p;
        moved();
    } else if (code == LV_EVENT_RELEASED && !dragging && !pinched) {
        if (tapAt && millis() - tapAt < 400 && abs(p.x - tapped.x) < 50 && abs(p.y - tapped.y) < 50) {
            tapAt = 0;
            go(zoom > 1.05f ? 1 : TAPPED, p.x, p.y);
        } else { tapAt = millis() | 1; tapped = p; }
    }
}

// ---------- Auf und zu ----------
static void onGone(lv_event_t *e)
{
    if (lv_event_get_target(e) != view) return;
    stop();
    lv_timer_del(resting);
    lv_img_cache_invalidate_src(&image);
    free(screen);
    screen = nullptr;
    view = note = nullptr;
}
void zoomOpen(const ZoomPicture &p, float x, float y)
{
    if (view || !overlay) return;
    screen = (uint16_t *)ps_malloc(W * H * 2);
    if (!screen) return;
    pic = p;
    image = {};
    image.header.cf = LV_IMG_CF_TRUE_COLOR;
    image.header.w = W;
    image.header.h = H;
    image.data_size = W * H * 2;
    image.data = (const uint8_t *)screen;
    resting = lv_timer_create([](lv_timer_t *t) {
        if (closing) return lv_obj_del(view);
        lv_timer_pause(t);
        paint(true);
    }, 120, nullptr);
    view = lv_img_create(overlay);
    lv_obj_add_flag(view, (lv_obj_flag_t)(LV_OBJ_FLAG_FLOATING | LV_OBJ_FLAG_CLICKABLE));
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLL_CHAIN);
    lv_obj_set_pos(view, -lv_obj_get_style_pad_left(overlay, 0), -lv_obj_get_style_pad_top(overlay, 0));
    lv_img_set_src(view, &image);
    lv_obj_add_event_cb(view, onFinger, LV_EVENT_ALL, nullptr);
    lv_obj_add_event_cb(view, onGone, LV_EVENT_DELETE, nullptr);
    note = label(view, "", &font_de_20, 0xFFFFFF);
    lv_obj_set_style_bg_color(note, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(note, LV_OPA_60, 0);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, 50);
    lv_obj_set_scrollbar_mode(overlay, LV_SCROLLBAR_MODE_OFF);
    int at = -84;
    auto key = [&](const char *text, lv_event_cb_t cb) {
        lv_obj_t *b = button(view, text, cb, nullptr, 72);
        lv_obj_set_height(b, 52);
        lv_obj_set_style_bg_opa(b, LV_OPA_80, 0);
        lv_obj_align(b, LV_ALIGN_BOTTOM_MID, at, -16);
        at += 84;
    };
    key(LV_SYMBOL_MINUS, [](lv_event_t *) { go(zoom / 1.6f, W / 2, H / 2); });
    key(LV_SYMBOL_CLOSE, [](lv_event_t *) { zoomClose(); });
    key(LV_SYMBOL_PLUS, [](lv_event_t *) { go(zoom * 1.6f, W / 2, H / 2); });
    tapAt = 0;
    pinched = dragging = closing = false;
    zoom = 1;
    midX = midY = 0.5f;
    paint(true);
    const float scale = fit();                    // gleich auf die angetippte Stelle zu
    go(2, W / 2 + (x - 0.5f) * pic.w * scale, H / 2 + (y - 0.5f) * pic.h * scale);
}
void zoomSharper(const ZoomPicture &p)
{
    if (!view || closing) return;
    pic = p;                                      // gleicher Ausschnitt, mehr Bildpunkte
    moved();
}
void zoomNote(const char *text) { if (note) setText(note, text); }
bool zoomClose()
{
    if (!view || closing) return false;
    stop();
    closing = true;                               // gelöscht wird ausserhalb der eigenen Ereignisse
    lv_obj_add_flag(view, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_scrollbar_mode(lv_obj_get_parent(view), LV_SCROLLBAR_MODE_AUTO);
    lv_timer_set_period(resting, 0);
    lv_timer_resume(resting);
    return true;
}
bool zoomPinched() { return view && pinched; }
