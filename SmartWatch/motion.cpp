// Bewegungen. Ganze Seiten bewegen sich als Bild: einmal gezeichnet, danach nur noch kopiert. So bleibt es auch mit viel Text flüssig.
// Alles hat ein Ende, damit der Prozessor danach wieder langsam laufen kann. Nur unter lvgl_port_lock() benutzen.
#include "ui_kit.h"

// ---------- Eine Fläche mit einem Bild, die sich verschiebt oder wächst ----------
static lv_obj_t *stage = nullptr, *card = nullptr;           // stage liegt über allem und fängt Berührungen ab
static lv_img_dsc_t picture;
static MotionPose from, to;
static uint32_t tint;
static bool tinted;
static int progress;                                         // 0 bis 1024
static void (*finished)() = nullptr;

static int mix(int a, int b) { return a + (b - a) * progress / 1024; }
static int32_t easeOut(const lv_anim_t *a)
{
    const int64_t rest = a->time > 0 ? 1024 - (int64_t)a->act_time * 1024 / a->time : 0;
    return a->end_value - (int32_t)((a->end_value - a->start_value) * rest * rest / (1024 * 1024));
}
static void drawCard(lv_event_t *e)                          // statt des üblichen Hintergrunds; die Mitte des Bilds folgt der Mitte der Fläche
{
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t all, clip, inner;
    lv_obj_get_coords(card, &all);
    lv_event_stop_processing(e);
    if (!_lv_area_intersect(&clip, ctx->clip_area, &all)) return;
    const lv_area_t *before = ctx->clip_area;
    ctx->clip_area = &clip;
    const int radius = lv_obj_get_style_radius(card, 0);
    lv_draw_mask_radius_param_t mask;
    int16_t id = LV_MASK_ID_INV;
    if (radius && !_lv_area_is_in(&clip, &all, radius)) {    // nur an den Ecken nötig, das Maskieren kostet Zeit
        lv_draw_mask_radius_init(&mask, &all, radius, false);
        id = lv_draw_mask_add(&mask, nullptr);
    }
    const int x = (all.x1 + all.x2 + 1 - picture.header.w) / 2, y = (all.y1 + all.y2 + 1 - picture.header.h) / 2;
    inner = { (lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + picture.header.w - 1), (lv_coord_t)(y + picture.header.h - 1) };
    lv_draw_img_dsc_t image;
    lv_draw_img_dsc_init(&image);
    lv_draw_img(ctx, &image, &inner, &picture);
    const int cover = 255 - progress * 255 / 600;            // die Farbe des Symbols geht in die Seite über
    if (tinted && cover > 3) {
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.bg_color = lv_color_hex(tint);
        d.bg_opa = cover;
        lv_draw_rect(ctx, &d, &all);
    }
    if (id != LV_MASK_ID_INV) { lv_draw_mask_remove_id(id); lv_draw_mask_free_param(&mask); }
    ctx->clip_area = before;
}
static void moveCard(void *, int32_t v)
{
    progress = v;
    lv_obj_set_pos(card, mix(from.x, to.x), mix(from.y, to.y));
    lv_obj_set_size(card, mix(from.w, to.w), mix(from.h, to.h));
    lv_obj_set_style_radius(card, mix(from.radius, to.radius), 0);
}
static void dropPicture()
{
    lv_img_cache_invalidate_src(&picture);
    free((void *)picture.data);
    picture = {};
}
void motionFinish()                                          // sofort ans Ende
{
    if (!stage) return;
    lv_anim_del(stage, moveCard);
    lv_obj_del(stage);
    stage = card = nullptr;
    dropPicture();
    void (*done)() = finished;
    finished = nullptr;
    if (done) done();
}
bool motionRunning() { return stage; }
bool motionTake(lv_obj_t *o, lv_img_dsc_t &into)             // false = zu wenig Speicher, dann geht es ohne Bewegung
{
    const uint32_t size = lv_snapshot_buf_size_needed(o, LV_IMG_CF_TRUE_COLOR);
    void *data = size ? ps_malloc(size) : nullptr;
    if (data && lv_snapshot_take_to_buf(o, LV_IMG_CF_TRUE_COLOR, &into, data, size) == LV_RES_OK) return true;
    free(data);
    into = {};
    return false;
}
void motionStart(const lv_img_dsc_t &image, const MotionPose &start, const MotionPose &end, int ms, void (*done)(), int color)
{
    motionFinish();
    picture = image;
    from = start;
    to = end;
    tinted = color >= 0;
    tint = color;
    finished = done;
    stage = box(lv_layer_top(), 410, 502, 0, 0, 0, 0);
    lv_obj_set_style_bg_opa(stage, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(stage, LV_OBJ_FLAG_CLICKABLE);
    card = box(stage, 1, 1, 0, 0, 0, 0);
    lv_obj_add_event_cb(card, drawCard, (lv_event_code_t)(LV_EVENT_DRAW_MAIN | LV_EVENT_PREPROCESS), nullptr);
    moveCard(nullptr, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, stage);
    lv_anim_set_values(&a, 0, 1024);
    lv_anim_set_time(&a, ms);
    lv_anim_set_path_cb(&a, easeOut);
    lv_anim_set_exec_cb(&a, moveCard);
    lv_anim_set_ready_cb(&a, [](lv_anim_t *) { lv_async_call([](void *) { if (progress >= 1024) motionFinish(); }, nullptr); });
    lv_anim_start(&a);
}

// ---------- Kleine Bewegungen ----------
static void simple(lv_obj_t *o, lv_anim_exec_xcb_t set, int a, int b, int ms, lv_anim_path_cb_t path = easeOut, int times = 1, int back = 0)
{
    lv_anim_t m;
    lv_anim_init(&m);
    lv_anim_set_var(&m, o);
    lv_anim_set_exec_cb(&m, set);
    lv_anim_set_values(&m, a, b);
    lv_anim_set_time(&m, ms);
    lv_anim_set_path_cb(&m, path);
    lv_anim_set_repeat_count(&m, times);
    lv_anim_set_playback_time(&m, back);
    lv_anim_start(&m);
}
static void setValue(void *o, int32_t v)
{
    if (lv_obj_check_type((lv_obj_t *)o, &lv_arc_class)) lv_arc_set_value((lv_obj_t *)o, v);
    else lv_bar_set_value((lv_obj_t *)o, v, LV_ANIM_OFF);
}
void glide(lv_obj_t *o, int value, int ms)                   // Ring oder Balken fährt zum neuen Wert
{
    if (!o) return;
    const lv_anim_t *a = lv_anim_get(o, setValue);
    const int now = lv_obj_check_type(o, &lv_arc_class) ? lv_arc_get_value(o) : lv_bar_get_value(o);
    if ((a ? a->end_value : now) == value) return;
    if (!uiMayMove()) { lv_anim_del(o, setValue); setValue(o, value); return; }
    simple(o, setValue, now, value, ms);
}
void refill(lv_obj_t *o)                                     // von null an füllen
{
    if (!o || !uiMayMove()) return;
    const lv_anim_t *a = lv_anim_get(o, setValue);
    const int value = a ? a->end_value : lv_obj_check_type(o, &lv_arc_class) ? lv_arc_get_value(o) : lv_bar_get_value(o);
    lv_anim_del(o, setValue);
    setValue(o, 0);
    if (value > 0) simple(o, setValue, 0, value, 700);
}
void shake(lv_obj_t *o)
{
    if (o && uiMayMove()) simple(o, [](void *l, int32_t v) {
        static const int8_t WAY[] = { 0, 14, -14, 10, -10, 5, -5, 0 };
        lv_obj_set_style_translate_x((lv_obj_t *)l, WAY[constrain(v, 0, 7)], 0);
    }, 0, 7, 350, lv_anim_path_linear);
}
void rise(lv_obj_t *o, int distance)                         // kommt mit etwas Schwung von unten
{
    if (o && uiMayMove()) simple(o, [](void *l, int32_t v) { lv_obj_set_style_translate_y((lv_obj_t *)l, v, 0); }, distance, 0, 280, lv_anim_path_overshoot);
}
void pop(lv_obj_t *o, int size)                              // runder Punkt springt auf
{
    if (o && uiMayMove()) simple(o, [](void *l, int32_t v) { lv_obj_set_size((lv_obj_t *)l, v, v); }, 2, size, 320, lv_anim_path_overshoot);
}
void pulse(lv_obj_t *o, uint32_t color, int seconds)         // Welle um ein Symbol oder einen Knopf
{
    if (!o || settings.saver) return;                        // auch bei dunklem Display: Anruf und Wecker schalten es gleich ein
    lv_obj_set_style_outline_color(o, lv_color_hex(color), 0);
    simple(o, [](void *l, int32_t v) {
        lv_obj_set_style_outline_opa((lv_obj_t *)l, v < 100 ? 200 - v * 2 : 0, 0);
        lv_obj_set_style_outline_width((lv_obj_t *)l, v < 100 ? 2 + v / 5 : 0, 0);
    }, 0, 100, 1100, easeOut, max(seconds * 1000 / 1100, 1));
}
void pressable(lv_obj_t *o, int shrink)                      // wird unter dem Finger etwas kleiner und heller
{
    static lv_style_transition_dsc_t in, out;
    static const lv_style_prop_t PROPS[] = { LV_STYLE_TRANSFORM_WIDTH, LV_STYLE_TRANSFORM_HEIGHT, LV_STYLE_COLOR_FILTER_OPA, LV_STYLE_PROP_INV };
    static lv_color_filter_dsc_t lighter;
    static bool ready = false;
    if (!ready) {
        lv_style_transition_dsc_init(&in, PROPS, lv_anim_path_ease_out, 70, 0, nullptr);
        lv_style_transition_dsc_init(&out, PROPS, lv_anim_path_ease_out, 180, 0, nullptr);
        lv_color_filter_dsc_init(&lighter, [](const lv_color_filter_dsc_t *, lv_color_t c, lv_opa_t opa) { return lv_color_lighten(c, opa); });
        ready = true;
    }
    lv_obj_set_style_transition(o, &out, 0);
    lv_obj_set_style_transition(o, &in, LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(o, -shrink, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(o, -shrink, LV_STATE_PRESSED);
    lv_obj_set_style_color_filter_dsc(o, &lighter, 0);
    lv_obj_set_style_color_filter_opa(o, 0, 0);
    lv_obj_set_style_color_filter_dsc(o, &lighter, LV_STATE_PRESSED);
    lv_obj_set_style_color_filter_opa(o, 45, LV_STATE_PRESSED);
}
