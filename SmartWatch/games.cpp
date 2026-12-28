// Spiele: Snake und 2048. Gesteuert wird mit Wischen, darum hat jedes Spiel einen Knopf zum Beenden.
#include "ui_kit.h"

static lv_obj_t *field, *lblScore, *lblHint;
static const int BOARD = 340;

static void rebuildGame(lv_obj_t *t, lv_event_cb_t draw, lv_event_cb_t restart)
{
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lblScore = label(t, "", &font_de_28);
    lv_obj_align(lblScore, LV_ALIGN_TOP_MID, 0, 30);
    field = box(t, BOARD, BOARD, 12, 0x16161A, 0, 0);
    lv_obj_align(field, LV_ALIGN_TOP_MID, 0, 76);
    lv_obj_add_event_cb(field, draw, LV_EVENT_DRAW_MAIN_END, nullptr);
    lblHint = label(t, "", &font_de_28);
    lv_obj_set_style_text_align(lblHint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_bg_color(lblHint, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(lblHint, LV_OPA_70, 0);
    lv_obj_set_style_radius(lblHint, 16, 0);
    lv_obj_set_style_pad_all(lblHint, 14, 0);
    lv_obj_align_to(lblHint, field, LV_ALIGN_CENTER, 0, 90);
    lv_obj_t *b = button(t, "Neu", restart, nullptr, 140);
    lv_obj_align(b, LV_ALIGN_TOP_MID, -76, 426);
    b = button(t, "Beenden", [](lv_event_t *) { uiOpenApps(); }, nullptr, 140);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 76, 426);
}
static void hint(const char *text)
{
    setText(lblHint, text);
    if (*text) lv_obj_clear_flag(lblHint, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(lblHint, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align_to(lblHint, field, LV_ALIGN_CENTER, 0, 90);
}
static void rect(lv_event_t *e, int x, int y, int w, int h, int radius, uint32_t color)
{
    lv_area_t a;
    lv_obj_get_coords(field, &a);
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(color);
    d.radius = radius;
    lv_area_t r = { (lv_coord_t)(a.x1 + x), (lv_coord_t)(a.y1 + y), (lv_coord_t)(a.x1 + x + w - 1), (lv_coord_t)(a.y1 + y + h - 1) };
    lv_draw_rect(lv_event_get_draw_ctx(e), &d, &r);
}

// ---------- Snake ----------
static const int CELLS = 17, CELL = BOARD / CELLS;
struct Cell { int8_t x, y; };
static bool same(Cell a, Cell b) { return a.x == b.x && a.y == b.y; }
static std::vector<Cell> snake;                   // vorn ist der Kopf
static Cell food, heading, turn;
static enum { READY, RUNNING, OVER } phase;
static int steps, best = 0;

static void redraw(Cell c)
{
    lv_area_t a;
    lv_obj_get_coords(field, &a);
    lv_area_t r = { (lv_coord_t)(a.x1 + c.x * CELL), (lv_coord_t)(a.y1 + c.y * CELL), (lv_coord_t)(a.x1 + c.x * CELL + CELL - 1), (lv_coord_t)(a.y1 + c.y * CELL + CELL - 1) };
    lv_obj_invalidate_area(field, &r);
}
static bool onSnake(Cell c) { for (const Cell &s : snake) if (same(s, c)) return true; return false; }
static void newFood()
{
    int at = esp_random() % (CELLS * CELLS - snake.size());       // eines der freien Felder
    for (int i = 0; i < CELLS * CELLS; i++) {
        food = { (int8_t)(i % CELLS), (int8_t)(i / CELLS) };
        if (!onSnake(food) && !at--) return;
    }
}
static void showScore() { lv_label_set_text_fmt(lblScore, best ? "%d  (Rekord %d)" : "%d", (int)snake.size() - 3, best); }
static void snakeNew()
{
    snake = { { 8, 8 }, { 7, 8 }, { 6, 8 } };
    heading = turn = { 1, 0 };
    phase = READY;
    steps = 0;
    newFood();
}
static void snakeShow()
{
    showScore();
    hint(phase == READY ? "Wischen zum Starten" : phase == OVER ? "Vorbei!" : "");
    lv_obj_invalidate(field);
}
static void snakeDraw(lv_event_t *e)
{
    rect(e, food.x * CELL + 3, food.y * CELL + 3, CELL - 6, CELL - 6, LV_RADIUS_CIRCLE, 0xFF4F5E);
    for (size_t i = 0; i < snake.size(); i++) rect(e, snake[i].x * CELL + 1, snake[i].y * CELL + 1, CELL - 2, CELL - 2, 6, i ? 0x3BA13F : 0x7BE07F);
}
static void snakeOpen(lv_obj_t *t)
{
    if (snake.empty() || phase != READY) snakeNew();
    rebuildGame(t, snakeDraw, [](lv_event_t *) { snakeNew(); snakeShow(); });
    snakeShow();
}
static void snakeTick()
{
    if (phase != RUNNING || overlay) return;                         // eine Nachricht liegt darüber: Pause
    if (++steps % (snake.size() > 20 ? 2 : 3)) return;
    uiWake();
    heading = turn;
    const Cell head = { (int8_t)(snake[0].x + heading.x), (int8_t)(snake[0].y + heading.y) };
    const bool eats = same(head, food);
    const Cell tail = snake.back();
    if (!eats) snake.pop_back();                                     // das Ende rückt weg, dorthin darf der Kopf
    if (head.x < 0 || head.y < 0 || head.x >= CELLS || head.y >= CELLS || onSnake(head)) {
        if (!eats) snake.push_back(tail);
        phase = OVER;
        best = max(best, (int)snake.size() - 3);
        vibrate(VIB_SHORT);
        return snakeShow();
    }
    snake.insert(snake.begin(), head);
    if (snake.size() == (size_t)(CELLS * CELLS)) { phase = OVER; best = snake.size() - 3; return snakeShow(); }
    if (eats) { newFood(); redraw(food); showScore(); }
    redraw(tail);
    redraw(snake[0]);
    redraw(snake[1]);
}
static bool snakeSwipe(lv_dir_t dir)
{
    if (phase == OVER) return false;
    const Cell d = dir == LV_DIR_LEFT ? Cell{ -1, 0 } : dir == LV_DIR_RIGHT ? Cell{ 1, 0 } : dir == LV_DIR_TOP ? Cell{ 0, -1 } : Cell{ 0, 1 };
    if (phase == READY) {
        if (d.x == -1) snake = { { 8, 8 }, { 9, 8 }, { 10, 8 } };    // sonst liefe sie in sich selbst
        if (onSnake(food)) newFood();
        heading = d;
        phase = RUNNING;
        snakeShow();
    }
    if (d.x != -heading.x || d.y != -heading.y) turn = d;
    return true;
}
static void snakeStop() { if (phase == RUNNING) { snakeNew(); snakeShow(); } }
const Tool SNAKE_TOOL = { "snake", snakeOpen, snakeTick, nullptr, snakeStop, nullptr, snakeSwipe };

// ---------- 2048 ----------
static uint8_t cells[16];                         // Zweierpotenz, 0 = leer
static int points = -1;                           // -1 = noch kein Spiel
static bool stuck = false;
static uint16_t fresh = 0;                        // gerade erschienene oder verschmolzene Steine, ein Bit je Feld
static int freshSize = 0;                         // so viel kleiner sind sie noch gezeichnet

static bool slide(uint8_t *c, int from, int step)     // eine Reihe nach vorn schieben; true = etwas hat sich bewegt
{
    uint8_t out[4] = {};
    int n = 0;
    bool open = false;                            // der letzte Stein darf noch verschmelzen
    for (int i = 0; i < 4; i++) {
        uint8_t v = c[from + i * step];
        if (!v) continue;
        if (open && out[n - 1] == v) {
            points += 1 << ++out[n - 1];
            open = false;
            if (c == cells) fresh |= 1 << (from + (n - 1) * step);
        }
        else { out[n++] = v; open = true; }
    }
    bool moved = false;
    for (int i = 0; i < 4; i++) { moved = moved || c[from + i * step] != out[i]; c[from + i * step] = out[i]; }
    return moved;
}
static bool move(uint8_t *c, lv_dir_t dir)
{
    bool moved = false;
    for (int i = 0; i < 4; i++)
        moved = (dir == LV_DIR_LEFT ? slide(c, i * 4, 1) : dir == LV_DIR_RIGHT ? slide(c, i * 4 + 3, -1) :
                 dir == LV_DIR_TOP ? slide(c, i, 4) : slide(c, 12 + i, -4)) || moved;
    return moved;
}
static void drop()
{
    int free = 0;
    for (uint8_t c : cells) free += !c;
    if (!free) return;
    int at = esp_random() % free;
    for (uint8_t &c : cells) if (!c && !at--) { c = esp_random() % 10 ? 1 : 2; fresh |= 1 << (&c - cells); return; }
}
static void mergeNew() { memset(cells, 0, sizeof(cells)); points = 0; fresh = 0; stuck = false; drop(); drop(); }
static void popStep(void *, int32_t v)
{
    freshSize = max((int)v, -4);                  // -4: der Abstand zum Nachbarn
    lv_area_t a;
    lv_obj_get_coords(field, &a);
    for (int i = 0; i < 16; i++) if (fresh >> i & 1) {
        const int step = (BOARD - 5 * 8) / 4 + 8, x = a.x1 + 4 + i % 4 * step, y = a.y1 + 4 + i / 4 * step;
        lv_area_t r = { (lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + step), (lv_coord_t)(y + step) };
        lv_obj_invalidate_area(field, &r);
    }
}
static void mergeShow()
{
    lv_label_set_text_fmt(lblScore, "%d Punkte", points);
    hint(stuck ? "Vorbei!" : "");
    lv_obj_invalidate(field);
    lv_anim_del(field, popStep);
    freshSize = 0;
    if (!fresh || !uiMayMove()) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, field);
    lv_anim_set_exec_cb(&a, popStep);
    lv_anim_set_values(&a, 24, 0);
    lv_anim_set_time(&a, 170);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_start(&a);
}
static void mergeDraw(lv_event_t *e)
{
    static const uint32_t COLORS[] = { 0x24242A, 0x4A5568, 0x3B6EA5, 0x2A8C82, 0x3A8F3E, 0x8A7A12, 0xB5651D, 0xC2452D, 0xB8336A, 0x8E3BB0, 0x5B45C9, 0xC79A00 };
    const int size = (BOARD - 5 * 8) / 4;
    lv_area_t a;
    lv_obj_get_coords(field, &a);
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.color = lv_color_white();
    d.align = LV_TEXT_ALIGN_CENTER;
    for (int i = 0; i < 16; i++) {
        const int x = 8 + i % 4 * (size + 8), y = 8 + i / 4 * (size + 8);
        const int less = fresh >> i & 1 ? freshSize : 0;
        if (less > 0) rect(e, x, y, size, size, 12, COLORS[0]);
        rect(e, x + less, y + less, size - 2 * less, size - 2 * less, 12, COLORS[min((int)cells[i], 11)]);
        if (!cells[i]) continue;
        const String text(1 << cells[i]);
        d.font = text.length() > 4 ? &font_de_20 : &font_de_28;
        const int h = lv_font_get_line_height(d.font);
        lv_area_t r = { (lv_coord_t)(a.x1 + x), (lv_coord_t)(a.y1 + y + (size - h) / 2), (lv_coord_t)(a.x1 + x + size - 1), (lv_coord_t)(a.y1 + y + (size + h) / 2) };
        lv_draw_label(lv_event_get_draw_ctx(e), &d, &r, text.c_str(), nullptr);
    }
}
static void mergeOpen(lv_obj_t *t)                // ein angefangenes Spiel geht weiter
{
    if (points < 0) mergeNew();
    rebuildGame(t, mergeDraw, [](lv_event_t *) { mergeNew(); mergeShow(); });
    mergeShow();
}
static bool mergeSwipe(lv_dir_t dir)
{
    if (stuck) return false;
    fresh = 0;
    if (!move(cells, dir)) return true;
    drop();
    stuck = true;
    const int before = points;
    for (lv_dir_t d : { LV_DIR_LEFT, LV_DIR_RIGHT, LV_DIR_TOP, LV_DIR_BOTTOM }) {
        uint8_t test[16];
        memcpy(test, cells, sizeof(test));
        if (move(test, d)) stuck = false;
    }
    points = before;
    mergeShow();
    return true;
}
const Tool MERGE_TOOL = { "2048", mergeOpen, nullptr, nullptr, nullptr, nullptr, mergeSwipe };
