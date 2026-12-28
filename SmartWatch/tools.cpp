// Kleine Apps: Licht, Rechner, Notizen, Wetter, Kalender, Kamera-Auslöser, Würfel
#include "ui_kit.h"

static const uint32_t GREY = 0x9AA3AB;

// ---------- Taschenlampe ----------
static const uint32_t LIGHT_MS = 5 * 60000;       // so lange bleibt sie von selbst an
static uint32_t lightSince;
static bool red;
static lv_obj_t *lightPage, *lightHint;

static void lightColor()
{
    lv_obj_set_style_bg_color(lightPage, red ? lv_color_make(255, 0, 0) : lv_color_white(), 0);
    lv_obj_set_style_text_color(lightHint, red ? lv_color_white() : lv_color_hex(0x606060), 0);
    uiDarkBattery(!red);
}
static void lightOpen(lv_obj_t *t)
{
    lightPage = t;
    red = false;
    lightSince = millis();
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_t *all = lv_obj_create(t);             // die Seite selbst behält ihre Ereignisse nicht beim Neuaufbau
    lv_obj_remove_style_all(all);
    lv_obj_set_size(all, 410, 502);
    lv_obj_add_event_cb(all, [](lv_event_t *) { red = !red; lightSince = millis(); lightColor(); }, LV_EVENT_CLICKED, nullptr);
    lightHint = label(t, "Tippen: rotes Licht");
    lv_obj_align(lightHint, LV_ALIGN_BOTTOM_MID, 0, -36);
    lightColor();
    uiForceBrightness(100);
}
static void lightTick()
{
    if (millis() - lightSince < LIGHT_MS) uiWake();
    setText(lightHint, red ? "Tippen: weisses Licht" : "Tippen: rotes Licht");
}
static void lightClose() { uiForceBrightness(-1); uiDarkBattery(false); }

// ---------- Rechner ----------
static String sum = "0";
static bool finished = true;                      // die nächste Ziffer beginnt neu
static lv_obj_t *lblSum;
static const char *const CALC_KEYS[] = { "C", "(", ")", "÷", "\n", "7", "8", "9", "×", "\n", "4", "5", "6", "-", "\n",
                                         "1", "2", "3", "+", "\n", "0", ",", LV_SYMBOL_BACKSPACE, "=", "" };

struct Parser {
    const char *p;
    bool ok = true;
    double number()
    {
        if (*p == '-') { p++; return -number(); }
        if (*p == '(') {
            p++;
            double v = add();
            if (*p == ')') p++;                   // fehlende Klammern am Schluss sind in Ordnung
            else if (*p) ok = false;
            return v;
        }
        if (!isdigit((unsigned char)*p) && *p != '.') { ok = false; return 0; }
        char *end;
        double v = strtod(p, &end);
        if (end == p) ok = false;
        p = end;
        return v;
    }
    double multiply()
    {
        double v = number();
        while (ok && (*p == '*' || *p == '/')) { if (*p++ == '*') v *= number(); else v /= number(); }
        return v;
    }
    double add()
    {
        double v = multiply();
        while (ok && (*p == '+' || *p == '-')) { if (*p++ == '+') v += multiply(); else v -= multiply(); }
        return v;
    }
};
static String calculate(String s)
{
    s.replace("×", "*");
    s.replace("÷", "/");
    s.replace(",", ".");
    Parser parser{ s.c_str() };
    double v = parser.add();
    if (!parser.ok || *parser.p || !std::isfinite(v)) return "Fehler";
    char text[32];
    snprintf(text, sizeof(text), "%.10g", v == 0 ? 0.0 : v);         // kein "-0"
    String out = text;
    out.replace(".", ",");
    return out;
}
static void onCalc(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    const char *text = lv_btnmatrix_get_btn_text(m, lv_btnmatrix_get_selected_btn(m));
    if (!text) return;
    const String key = text;
    const bool sign = key == "+" || key == "-" || key == "×" || key == "÷";
    if (key == "C") { sum = "0"; finished = true; }
    else if (key == "=") { sum = calculate(sum); finished = true; }
    else if (key == LV_SYMBOL_BACKSPACE) {
        if (finished || sum.length() <= 1) { sum = "0"; finished = true; }
        else {
            int cut = sum.length() - 1;
            while (cut > 0 && ((uint8_t)sum[cut] & 0xC0) == 0x80) cut--;
            sum = sum.substring(0, cut);
            if (!sum.length()) { sum = "0"; finished = true; }
        }
    } else if (sum.length() < 40) {
        if (finished && (!sign || sum == "Fehler" || (key == "-" && sum == "0"))) sum = key == "," || (sign && key != "-") ? "0" : "";
        finished = false;
        sum += key;
    }
    lv_label_set_text(lblSum, sum.c_str());
}
static void calcOpen(lv_obj_t *t)
{
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    lblSum = label(t, sum.c_str(), &font_de_28);
    lv_obj_set_width(lblSum, 330);
    lv_label_set_long_mode(lblSum, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(lblSum, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_align(lblSum, LV_ALIGN_BOTTOM_MID, 0, -390);      // wächst nach oben
    lv_obj_t *m = lv_btnmatrix_create(t);
    lv_btnmatrix_set_map(m, (const char **)CALC_KEYS);
    lv_obj_set_size(m, 350, 356);
    lv_obj_align(m, LV_ALIGN_TOP_MID, 0, 118);
    lv_obj_set_style_text_font(m, &font_de_28, 0);
    lv_obj_set_style_text_color(m, lv_color_white(), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x2A2A2E), LV_PART_ITEMS);
    lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_set_style_radius(m, 30, LV_PART_ITEMS);
    lv_obj_set_style_pad_all(m, 0, 0);
    lv_obj_set_style_pad_gap(m, 8, 0);
    lv_obj_add_event_cb(m, onCalc, LV_EVENT_VALUE_CHANGED, nullptr);
}

// ---------- Notizen ----------
static void onNote(lv_event_t *e)
{
    size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (i >= settings.notes.size()) return;
    settings.notes[i].done = !settings.notes[i].done;
    uiOwnSettingChanged();
}
static void noteTyped(const String &text)
{
    String clean = text;
    clean.replace('\n', ' ');
    clean.trim();
    if (!clean.length() || settings.notes.size() >= MAX_NOTES) return;
    settings.notes.push_back({ false, clean });
    uiOwnSettingChanged();
}
static void onNotesClean(lv_event_t *)
{
    std::vector<Note> &n = settings.notes;
    n.erase(std::remove_if(n.begin(), n.end(), [](const Note &x) { return x.done; }), n.end());
    uiOwnSettingChanged();
}
static void notesOpen(lv_obj_t *t)
{
    lv_obj_t *p = page(t, "Notizen");
    bool done = false;
    if (settings.notes.empty()) wrapped(p, "Noch keine Notizen. Am bequemsten schreibst du sie in der Handy-App.", &font_de_20, GREY);
    for (size_t i = 0; i < settings.notes.size(); i++) {
        const Note &n = settings.notes[i];
        lv_obj_t *c = box(p, 354, LV_SIZE_CONTENT, 20, 0x1A1A1E, 0, 0);
        lv_obj_set_style_min_height(c, 60, 0);
        lv_obj_set_style_pad_ver(c, 16, 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        pressable(c, 5);
        lv_obj_add_event_cb(c, onNote, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *tick = box(c, 28, 28, 8, n.done ? 0x1E7F3C : 0x1A1A1E, n.done ? 0x1E7F3C : GREY, 2);
        lv_obj_align(tick, LV_ALIGN_LEFT_MID, 18, 0);
        if (n.done) lv_obj_center(label(tick, LV_SYMBOL_OK));
        lv_obj_t *l = label(c, n.text.c_str(), &font_de_20, n.done ? GREY : 0xFFFFFF);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(l, 274);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 62, 0);
        done = done || n.done;
    }
    if (settings.notes.size() < MAX_NOTES) button(p, LV_SYMBOL_PLUS " Neue Notiz", [](lv_event_t *) { askText("Neue Notiz", noteTyped); }, nullptr, 320, 0x1F5FAF);
    if (done) button(p, "Erledigte löschen", onNotesClean, nullptr, 320);
}

// ---------- Wetter und Kalender: "|" trennt die Felder, Zeilenende die Einträge ----------
static std::vector<String> parts(const String &s, char between)
{
    std::vector<String> out;
    String one;
    for (size_t i = 0; i <= s.length(); i++) {
        if (i < s.length() && s[i] != between) { one += s[i]; continue; }
        out.push_back(one);
        one = "";
    }
    return out;
}
static String dayName(time_t t)
{
    static const char *const NAMES[] = { "Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag" };
    time_t now = time(nullptr);
    struct tm a, b;
    localtime_r(&now, &a);
    localtime_r(&t, &b);
    a.tm_hour = b.tm_hour = 12;
    a.tm_min = b.tm_min = a.tm_sec = b.tm_sec = 0;
    a.tm_isdst = b.tm_isdst = -1;
    long days = lroundf(difftime(mktime(&b), mktime(&a)) / 86400);
    if (days == 0) return "Heute";
    if (days == 1) return "Morgen";
    String s = NAMES[b.tm_wday];
    if (days > 6 || days < 0) s += " " + String(b.tm_mday) + "." + String(b.tm_mon + 1) + ".";
    return s;
}
static void weatherOpen(lv_obj_t *t)              // "Zeit|Text|Tiefst|Höchst|Regen in %"
{
    lv_obj_t *p = page(t, "Wetter");
    if (state.weather.length()) wrapped(p, state.weather.c_str(), &font_de_28);
    int shown = 0;
    time_t now = time(nullptr);
    for (const String &line : parts(state.forecast, '\n')) {
        std::vector<String> f = parts(line, '|');
        if (f.size() < 5) continue;
        time_t day = strtoll(f[0].c_str(), nullptr, 10);     // Mittag dieses Tages
        if (day + 12 * 3600 <= now) continue;
        shown++;
        lv_obj_t *c = box(p, 354, 84, 20, 0x1A1A1E, 0, 0);
        lv_obj_align(label(c, dayName(day).c_str()), LV_ALIGN_TOP_LEFT, 20, 12);
        lv_obj_align(label(c, f[1].c_str(), &font_de_20, GREY), LV_ALIGN_BOTTOM_LEFT, 20, -12);
        lv_obj_align(label(c, (f[2] + "° / " + f[3] + "°").c_str()), LV_ALIGN_TOP_RIGHT, -20, 12);
        if (f[4].length()) lv_obj_align(label(c, ("Regen " + f[4] + " %").c_str(), &font_de_20, 0x5AB0F0), LV_ALIGN_BOTTOM_RIGHT, -20, -12);
    }
    if (!shown) wrapped(p, "Die Vorhersage kommt vom Handy. Dafür braucht die App den Standort.", &font_de_20, GREY);
}
static void calendarOpen(lv_obj_t *t)             // "Beginn|Ende|ganztags|Titel"
{
    lv_obj_t *p = page(t, "Kalender");
    if (!state.eventsAllowed) { wrapped(p, "Bitte in der Handy-App unter Einstellungen den Kalender freigeben.", &font_de_20, GREY); return; }
    String day;
    time_t now = time(nullptr);
    for (const String &line : parts(state.events, '\n')) {
        std::vector<String> f = parts(line, '|');
        if (f.size() < 4) continue;
        time_t from = strtoll(f[0].c_str(), nullptr, 10), to = strtoll(f[1].c_str(), nullptr, 10);
        if (to <= now) continue;
        String name = dayName(max(from, now));
        if (name != day) { day = name; label(p, name.c_str(), &font_de_20, accentColor()); }
        String when = "Ganztägig";
        if (f[2] != "1") {
            struct tm a, b;
            localtime_r(&from, &a);
            localtime_r(&to, &b);
            char s[24];
            snprintf(s, sizeof(s), "%02d:%02d – %02d:%02d", a.tm_hour, a.tm_min, b.tm_hour, b.tm_min);
            when = s;
        }
        lv_obj_t *c = box(p, 354, LV_SIZE_CONTENT, 20, 0x1A1A1E, 0, 0);
        lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_style_pad_all(c, 14, 0);
        lv_obj_set_style_pad_row(c, 4, 0);
        label(c, when.c_str(), &font_de_20, GREY);
        lv_obj_t *l = label(c, f[3].c_str());
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(l, 320);
    }
    if (!day.length()) wrapped(p, bleConnected() ? "Keine Termine in den nächsten 7 Tagen." : "Die Termine kommen vom Handy.", &font_de_20, GREY);
}

// ---------- Kamera ----------
static lv_obj_t *lblCamera;
static uint32_t cameraAt = 0, cameraAsked = 0;    // Selbstauslöser; Auftrag ans Handy
static void camera(const char *what)
{
    cameraAt = 0;
    if (!bleConnected()) { setText(lblCamera, "Kein Handy verbunden"); return; }
    bleSend(String("{\"t\":\"camera\",\"n\":\"") + what + "\"}");
    cameraAsked = millis() | 1;
    setText(lblCamera, "...");
}
static void onCamera(lv_event_t *e) { camera((const char *)lv_event_get_user_data(e)); }
static void cameraOpen(lv_obj_t *t)
{
    cameraAt = cameraAsked = 0;
    lv_obj_t *p = page(t, "Kamera");
    lblCamera = wrapped(p, "Öffne am Handy die Kamera.", &font_de_20, GREY);
    lv_obj_t *b = button(p, "", onCamera, (void *)"SHOOT", 140, 0xFFFFFF);
    lv_obj_set_height(b, 140);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_outline_width(b, 5, 0);
    lv_obj_set_style_outline_pad(b, 5, 0);
    lv_obj_set_style_outline_color(b, lv_color_hex(GREY), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), lv_color_black(), 0);
    lv_label_set_text(lv_obj_get_child(b, 0), "Foto");
    button(p, "In 3 Sekunden", [](lv_event_t *) { cameraAt = (millis() + 3000) | 1; }, nullptr, 300);
    button(p, "Kamera öffnen", onCamera, (void *)"OPEN", 300);
}
static void cameraTick()
{
    if (cameraAt) {
        int32_t left = cameraAt - millis();
        uiWake();
        if (left <= 0) camera("SHOOT");
        else setText(lblCamera, String((left + 999) / 1000).c_str());
    }
    if (cameraAsked && millis() - cameraAsked > 15000) { cameraAsked = 0; setText(lblCamera, "Das Handy antwortet nicht."); }
}
static void cameraClose() { cameraAt = cameraAsked = 0; lblCamera = nullptr; }
void uiCameraDone(const String &text)
{
    if (!lblCamera || !cameraAsked) return;
    cameraAsked = 0;
    setText(lblCamera, text.c_str());
    vibrate(VIB_SHORT);
}

// ---------- Würfel ----------
static lv_obj_t *diceArea, *lblDice;
static int diceKind = 1, rolls = 0;               // 0 = Münze, sonst Anzahl Würfel; noch so viele Bilder bis zum Ergebnis
static void die(int value, int x)
{
    static const uint16_t DOTS[] = { 0b000010000, 0b100000001, 0b100010001, 0b101000101, 0b101010101, 0b101101101 };
    lv_obj_t *d = box(diceArea, 144, 144, 28, 0xF4F4F6, 0, 0);
    lv_obj_align(d, LV_ALIGN_CENTER, x, 0);
    for (int i = 0; i < 9; i++)
        if (DOTS[value - 1] >> i & 1) lv_obj_align(box(d, 26, 26, LV_RADIUS_CIRCLE, 0x1A1A1E, 0, 0), LV_ALIGN_CENTER, (i % 3 - 1) * 42, (i / 3 - 1) * 42);
}
static void showRoll()
{
    lv_obj_clean(diceArea);
    if (!diceKind) {
        bool heads = esp_random() & 1;
        lv_obj_t *c = box(diceArea, 160, 160, LV_RADIUS_CIRCLE, 0xD9A521, 0x9C7410, 8);
        lv_obj_center(c);
        lv_obj_center(label(c, heads ? "Kopf" : "Zahl", &font_de_28, 0x2A1F00));
        setText(lblDice, rolls ? "" : heads ? "Kopf" : "Zahl");
        return;
    }
    int total = 0;
    for (int i = 0; i < diceKind; i++) {
        int v = 1 + esp_random() % 6;
        total += v;
        die(v, diceKind == 1 ? 0 : i ? 82 : -82);
    }
    setText(lblDice, rolls ? "" : diceKind == 1 ? String(total).c_str() : ("Zusammen " + String(total)).c_str());
}
static void onRoll(lv_event_t *e) { diceKind = (int)(intptr_t)lv_event_get_user_data(e); rolls = 7; }
static void diceOpen(lv_obj_t *t)
{
    rolls = 0;
    lv_obj_t *p = page(t, "Würfel");
    diceArea = lv_obj_create(p);
    lv_obj_remove_style_all(diceArea);
    lv_obj_set_size(diceArea, 350, 180);
    lv_obj_clear_flag(diceArea, LV_OBJ_FLAG_SCROLLABLE);
    lblDice = label(p, "", &font_de_28);
    die(6, 0);
    lv_obj_t *r = row(p);
    button(r, "1 Würfel", onRoll, (void *)1, 160, 0x1F5FAF);
    button(r, "2 Würfel", onRoll, (void *)2, 160, 0x1F5FAF);
    button(p, "Münze werfen", onRoll, (void *)0, 330);
}
static void diceTick()
{
    if (!rolls) return;
    rolls--;
    showRoll();
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(diceArea); i++) {
        lv_obj_t *d = lv_obj_get_child(diceArea, i);
        if (rolls) lv_obj_set_style_translate_y(d, i % 2 == rolls % 2 ? -10 : 8, 0);          // hüpfen, bis sie liegen
        else rise(d, -14);
    }
    if (!rolls) vibrate(VIB_SHORT);
}

const Tool TOOLS[] = {
    { "light", lightOpen, lightTick, lightClose, uiShowClock, nullptr, nullptr },
    { "calc", calcOpen, nullptr, nullptr, nullptr, nullptr, nullptr },
    { "notes", notesOpen, nullptr, nullptr, nullptr, uiRebuildTool, nullptr },
    { "weather", weatherOpen, nullptr, nullptr, nullptr, uiRebuildTool, nullptr },
    { "calendar", calendarOpen, nullptr, nullptr, nullptr, uiRebuildTool, nullptr },
    { "camera", cameraOpen, cameraTick, cameraClose, nullptr, nullptr, nullptr },
    { "dice", diceOpen, diceTick, nullptr, nullptr, nullptr, nullptr },
};
const int TOOL_COUNT = sizeof(TOOLS) / sizeof(TOOLS[0]);
