// Zifferblätter aus einzelnen Elementen: die eingebauten ab FACE_LAYOUTS und die in der Handy-App selbst gestalteten.
// Aufbau: "Name|Art,x,y,Grösse,Farbe;Art,x,y,..." mit der Mitte des Elements in Pixeln (410 x 502), Grösse 1 bis 3
// und der Farbe als RRGGBB oder t, h, r für die eingestellte Farbe von Schrift, Zeigern und Ringen.
// Die Handy-App zeichnet dasselbe (FaceLayout.kt); die Buchstaben und Masse müssen gleich bleiben.
#include "ui_kit.h"

static const char *const LAYOUTS[] = {
    "Termine|T,205,120,3,h;D,205,205,2,t;E,205,275,2,FFFFFF;A,205,325,2,t;W,205,378,1,t;B,150,430,2,t;M,260,430,2,t",
    "Groß|U,205,130,3,h;V,205,245,3,FFFFFF;D,205,345,3,t;A,205,405,1,t;B,205,440,1,t",
    "Klassisch|R,205,251,3,r;I,205,251,3,F0F0F0;E,205,176,1,t;D,205,326,2,t;A,205,362,1,t;H,205,251,3,h",
};
static const char KINDS[] = "TUVSDPBMWEAHIRC";
static const size_t MAX_ELEMENTS = 20;
static const int HAND[] = { 0, 60, 110, 172 }, RING[] = { 0, 90, 190, 388 };      // Halbmesser der Uhr, Durchmesser der Ringe

struct Element {
    char kind; int x, y, size; uint32_t color;
    lv_obj_t *object = nullptr;                   // Schrift oder Ring
    lv_obj_t *hands[3] = {};
    lv_point_t points[3][2];
};
static std::vector<Element> elements;
static std::vector<lv_point_t> ticks;

static bool parse(const String &all)
{
    elements.clear();
    int from = all.indexOf('|') + 1;
    while (from > 0 && from < (int)all.length() && elements.size() < MAX_ELEMENTS) {
        int end = all.indexOf(';', from);
        if (end < 0) end = all.length();
        String one = all.substring(from, end);
        from = end + 1;
        Element e;
        char color[8] = "";
        if (sscanf(one.c_str(), "%c,%d,%d,%d,%7s", &e.kind, &e.x, &e.y, &e.size, color) != 5 || !strchr(KINDS, e.kind)) continue;
        if (e.x < 0 || e.x > 410 || e.y < 0 || e.y > 502 || e.size < 1 || e.size > 3) continue;
        e.color = !strcmp(color, "t") ? settings.text : !strcmp(color, "h") ? settings.hands : !strcmp(color, "r") ? settings.rings : strtoul(color, nullptr, 16);
        elements.push_back(e);
    }
    return !elements.empty();
}

static void setSegment(lv_obj_t *l, lv_point_t *store, float x0, float y0, float x1, float y1)
{
    int pad = lv_obj_get_style_line_width(l, 0) / 2 + 1;
    lv_coord_t x = min(x0, x1) - pad, y = min(y0, y1) - pad;
    const lv_point_t a = { (lv_coord_t)(x0 - x), (lv_coord_t)(y0 - y) }, b = { (lv_coord_t)(x1 - x), (lv_coord_t)(y1 - y) };
    if (lv_obj_get_style_x(l, 0) == x && lv_obj_get_style_y(l, 0) == y && !memcmp(&store[0], &a, sizeof(a)) && !memcmp(&store[1], &b, sizeof(b))) return;
    store[0] = a;
    store[1] = b;
    lv_obj_set_pos(l, x, y);
    lv_line_set_points(l, store, 2);
}
static lv_obj_t *segment(lv_obj_t *t, int width, uint32_t color)
{
    lv_obj_t *l = lv_line_create(t);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    return l;
}
static void centered(lv_obj_t *o, const Element &e) { lv_obj_align(o, LV_ALIGN_CENTER, e.x - 205, e.y - 251); }

bool faceBuild(lv_obj_t *t)                       // false = nichts Gültiges da
{
    elements.clear();
    String all;
    if (settings.face == FACE_CUSTOM) { if (settings.custom < (int)settings.faces.size()) all = settings.faces[settings.custom]; }
    else if (settings.face >= FACE_LAYOUTS) all = LAYOUTS[settings.face - FACE_LAYOUTS];
    if (!all.length() || !parse(all)) return false;
    int dials = 0;
    for (const Element &e : elements) dials += e.kind == 'I';
    ticks.assign(dials * 24, {});                 // die Linien zeigen in dieses Feld, darum vorher fertig anlegen
    int tick = 0;
    for (Element &e : elements) {
        if (e.kind == 'H') {
            static const int WIDTHS[4][3] = { {}, { 6, 4, 2 }, { 8, 6, 2 }, { 11, 8, 3 } };
            for (int i = 0; i < 3; i++) if (i < 2 || (settings.seconds && !settings.saver)) e.hands[i] = segment(t, WIDTHS[e.size][i], e.color);
            centered(box(t, 6 + e.size * 4, 6 + e.size * 4, LV_RADIUS_CIRCLE, e.color, 0, 0), e);
        } else if (e.kind == 'I') {
            for (int i = 0; i < 12; i++, tick += 2) {
                float a = i * PI / 6, r = HAND[e.size] + 6, in = r - (i % 3 ? 5 : 9) * e.size;
                setSegment(segment(t, 1 + e.size, e.color), &ticks[tick], e.x + in * sinf(a), e.y - in * cosf(a), e.x + r * sinf(a), e.y - r * cosf(a));
            }
        } else if (e.kind == 'R' || e.kind == 'C') {
            lv_obj_t *a = e.object = lv_arc_create(t);
            lv_obj_set_size(a, RING[e.size], RING[e.size]);
            lv_arc_set_rotation(a, 270);
            lv_arc_set_bg_angles(a, 0, 360);
            lv_arc_set_range(a, 0, 200);
            lv_arc_set_value(a, 0);
            lv_obj_remove_style(a, nullptr, LV_PART_KNOB);
            lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
            for (lv_style_selector_t part : { (lv_style_selector_t)LV_PART_MAIN, (lv_style_selector_t)LV_PART_INDICATOR }) lv_obj_set_style_arc_width(a, 4 + e.size * 2, part);
            lv_obj_set_style_arc_color(a, lv_color_hex(0x26262A), LV_PART_MAIN);
            lv_obj_set_style_arc_color(a, lv_color_hex(e.color), LV_PART_INDICATOR);
            centered(a, e);
        } else {
            static const lv_font_t *const TEXT[] = { nullptr, &font_de_20, &font_de_28, &font_de_44 }, *const TIME[] = { nullptr, &font_de_28, &font_digits_56, &font_digits_110 };
            const lv_font_t *font = strchr("TUVS", e.kind) ? TIME[e.size] : TEXT[e.size];
            e.object = label(t, "", font, e.color);
            if (strchr("WEA", e.kind)) {          // können lang sein
                lv_label_set_long_mode(e.object, LV_LABEL_LONG_DOT);
                lv_obj_set_size(e.object, constrain(2 * min(e.x, 410 - e.x) - 20, 80, 340), font->line_height);
                lv_obj_set_style_text_align(e.object, LV_TEXT_ALIGN_CENTER, 0);
            }
            centered(e.object, e);
        }
    }
    return true;
}

static const char *const DAYS[] = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
static String clockOf(time_t t, time_t now)       // heute nur die Zeit, sonst mit Wochentag
{
    struct tm c, n;
    localtime_r(&t, &c);
    localtime_r(&now, &n);
    char text[24];
    snprintf(text, sizeof(text), "%s%s%02d:%02d", c.tm_yday == n.tm_yday ? "" : DAYS[c.tm_wday], c.tm_yday == n.tm_yday ? "" : " ", c.tm_hour, c.tm_min);
    return text;
}
static String nextEvent(time_t now)               // "Beginn|Ende|ganztags|Titel"
{
    for (int from = 0; from < (int)state.events.length();) {
        int end = state.events.indexOf('\n', from);
        if (end < 0) end = state.events.length();
        String l = state.events.substring(from, end);
        from = end + 1;
        int a = l.indexOf('|'), b = l.indexOf('|', a + 1), c = l.indexOf('|', b + 1);
        if (a < 0 || b < 0 || c < 0) continue;
        time_t start = strtoll(l.c_str(), nullptr, 10);
        if (start <= now || l[b + 1] == '1') continue;       // läuft schon oder ganztägig
        return clockOf(start, now) + " " + (lockActive() ? String("Termin") : l.substring(c + 1));
    }
    return "Kein Termin";
}

void faceUpdate()
{
    if (elements.empty()) return;
    const time_t now = time(nullptr);
    const bool valid = now >= 1700000000;
    struct tm c;
    localtime_r(&now, &c);
    const int hour = settings.hour24 ? c.tm_hour : (c.tm_hour + 11) % 12 + 1;
    const int goal = max(settings.goal, 1);
    for (Element &e : elements) {
        char text[24] = "";
        String s;
        switch (e.kind) {
        case 'T': if (valid) snprintf(text, sizeof(text), "%02d:%02d", hour, c.tm_min); break;
        case 'U': if (valid) snprintf(text, sizeof(text), "%02d", hour); break;
        case 'V': if (valid) snprintf(text, sizeof(text), "%02d", c.tm_min); break;
        case 'S': if (valid) snprintf(text, sizeof(text), "%02d", c.tm_sec); break;
        case 'D': if (valid) snprintf(text, sizeof(text), "%s %02d.%02d", DAYS[c.tm_wday], c.tm_mday, c.tm_mon + 1); break;
        case 'P': if (state.steps >= 0) snprintf(text, sizeof(text), "%d Schritte", state.steps); break;
        case 'B': if (state.battery >= 0) snprintf(text, sizeof(text), "%s%d%%", state.charging ? LV_SYMBOL_CHARGE " " : "", state.battery); break;
        case 'M': snprintf(text, sizeof(text), LV_SYMBOL_ENVELOPE " %d", (int)state.messages.size()); break;
        case 'W': s = state.weather; break;
        case 'E': if (valid) s = nextEvent(now); break;
        case 'A': if (valid) { time_t next = alarmNextRing(); s = next ? LV_SYMBOL_BELL " " + clockOf(next, now) : String("Kein Wecker"); } break;
        case 'R': case 'C': {
            int part = e.kind == 'R' ? (int)min((int64_t)200, (int64_t)max(state.steps, 0) * 200 / goal) : max(state.battery, 0) * 2;
            glide(e.object, part);
            continue;
        }
        case 'H': {
            if (!valid) continue;
            const float turns[3] = { (c.tm_hour % 12 + c.tm_min / 60.0f) / 12, (c.tm_min + c.tm_sec / 60.0f) / 60, c.tm_sec / 60.0f }, lengths[3] = { 0.6f, 0.86f, 0.95f };
            for (int i = 0; i < 3; i++) {
                if (!e.hands[i]) continue;
                float a = turns[i] * 2 * PI, r = HAND[e.size] * lengths[i];
                setSegment(e.hands[i], e.points[i], e.x, e.y, e.x + r * sinf(a), e.y - r * cosf(a));
            }
            continue;
        }
        default: continue;
        }
        setText(e.object, s.length() ? s.c_str() : text);
    }
}

void faceFill() { for (const Element &e : elements) if (e.kind == 'R' || e.kind == 'C') refill(e.object); }
