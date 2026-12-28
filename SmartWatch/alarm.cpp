// Wecker: bis zu acht, einmalig oder an gewählten Wochentagen. Einstellen kann man sie hier und in der Handy-App.
// Auch die Timer (timers.cpp) klingeln hier.
// Geweckt wird auch aus dem Schlaf (uiQuietFor) und aus dem Tiefschlaf (sleep.cpp).
#include "ui_kit.h"

static const int SNOOZE = 10 * 60;                // Sekunden
static const uint32_t RING_MS = 120000;           // danach von selbst schlummern
static const int MAX_AUTO = 3;                    // und nach so vielen Malen aufgeben
static const time_t VALID = 1700000000;           // vorher ist die Uhr nicht gestellt
static const time_t JUMP = 15 * 60;               // grösserer Sprung: Die Uhr wurde gestellt, nichts nachholen

static time_t last = 0, again = 0;                // bis dahin ist geprüft; Ende des Schlummerns
static bool missed = false;                       // fällig geworden im Tiefschlaf
static uint32_t ringStart = 0;
static int unanswered = 0;
static lv_obj_t *view = nullptr, *viewTime;
static bool timerRings = false;                   // die Ansicht gehört zu einem Timer
static String timerName;

static time_t dueAfter(const Alarm &a, time_t t)
{
    if (!a.on) return 0;
    for (int d = 0; d < 9; d++) {                 // 9: Während der Zeitumstellung fehlt eine Stunde
        struct tm c;
        localtime_r(&t, &c);
        c.tm_mday += d;
        c.tm_hour = a.minutes / 60;
        c.tm_min = a.minutes % 60;
        c.tm_sec = 0;
        c.tm_isdst = -1;
        time_t due = mktime(&c);
        if (due > t && (!a.days || (a.days >> ((c.tm_wday + 6) % 7) & 1))) return due;
    }
    return 0;
}
static time_t checkedUntil()
{
    time_t now = time(nullptr);
    return last && now - last <= JUMP && last - now <= JUMP ? last : now;
}
time_t alarmNextRing()
{
    time_t now = time(nullptr), next = again, from = checkedUntil();
    if (now < VALID) return 0;
    for (const Alarm &a : settings.alarms) {
        time_t due = dueAfter(a, from);
        if (due && (!next || due < next)) next = due;
    }
    if (now > last && (!next || next > now)) last = now;     // im Schlaf läuft alarmTick() selten
    return next;
}
time_t alarmNext()
{
    if (view || missed) return time(nullptr);
    time_t next = alarmNextRing(), timer = timersNext();
    return timer && (!next || timer < next) ? timer : next;
}
void alarmSince(time_t t) { last = t; missed = true; }
bool alarmRinging() { return view; }

static void quiet()
{
    if (!view) return;
    uiLeave(view, TO_BOTTOM);
    view = nullptr;
    vibrateEnd(VIB_WAKE);
}
static void later(int seconds) { quiet(); again = time(nullptr) + seconds; }
void alarmSnooze() { if (timerRings) return quiet(); unanswered = 0; later(SNOOZE); }
static void onSnooze(lv_event_t *) { alarmSnooze(); }
static void onStop(lv_event_t *) { if (!timerRings) unanswered = 0, again = 0; quiet(); }
static void onMinute(lv_event_t *) { quiet(); timersStart(60, timerName); }

static void ring(bool timer)
{
    if (!timer) again = 0;
    ringStart = millis();
    if (view) { if (timerRings == timer) return; quiet(); }             // der Wecker geht einem Timer vor
    timerRings = timer;
    view = box(lv_layer_top(), 410, 502, 0, 0x000000, 0, 0);
    lv_obj_add_flag(view, LV_OBJ_FLAG_CLICKABLE);            // nichts darunter treffen
    lv_obj_align(label(view, timer ? "Timer" : "Wecker", &font_de_28, accentColor()), LV_ALIGN_TOP_MID, 0, timer ? 40 : 62);
    if (timer && timerName.length()) {
        lv_obj_t *n = label(view, timerName.c_str(), &font_de_28);
        lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
        lv_obj_set_size(n, 330, 34);
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(n, LV_ALIGN_TOP_MID, 0, 80);
    }
    viewTime = label(view, "", &font_digits_110);
    lv_obj_align(viewTime, LV_ALIGN_TOP_MID, 0, 112);
    lv_obj_t *b = timer ? button(view, "Noch 1 Minute", onMinute, nullptr, 330, 0x1F5FAF) : button(view, "Schlummern (10 Min)", onSnooze, nullptr, 330, 0x1F5FAF);
    lv_obj_set_height(b, 84);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 258);
    b = button(view, "Stopp", onStop, nullptr, 330, 0xA32626);
    lv_obj_set_height(b, 84);
    lv_obj_align(b, LV_ALIGN_TOP_MID, 0, 358);
    pulse(b, 0xE0524F, 60);
    uiEnter(view, FROM_BOTTOM);
    vibrate(VIB_WAKE);
    uiWantScreen();
    uiWake();
}

static void ringOn(time_t now)                    // solange es klingelt
{
    if (!view) return;
    if (millis() - ringStart > RING_MS) {
        if (timerRings) { quiet(); return uiAlert("Timer abgelaufen", timerName.length() ? timerName : String("Die Zeit ist um.")); }
        if (++unanswered < MAX_AUTO) return later(SNOOZE);
        unanswered = 0;
        return quiet();
    }
    if (!vibrating()) vibrate(VIB_WAKE);                    // der Timer kam dazwischen
    struct tm c;
    localtime_r(&now, &c);
    char text[8];
    snprintf(text, sizeof(text), "%02d:%02d", c.tm_hour, c.tm_min);
    setText(viewTime, text);
}

void alarmTick()
{
    time_t now = time(nullptr);
    if (!view && !uiInCall() && timersTake(timerName)) { missed = false; ring(true); }     // mehrere nacheinander
    if (now < VALID) return ringOn(now);
    const time_t from = checkedUntil();
    bool due = missed || (again && now >= again && now - again <= JUMP), changed = false;
    if (again && now - again > JUMP) again = 0;
    missed = false;
    if (now > from || !last) {
        for (Alarm &a : settings.alarms) {
            time_t at = dueAfter(a, from);
            if (!at || at > now) continue;
            due = true;
            if (!a.days) { a.on = false; changed = true; }
        }
    }
    if (now > from || from == now) last = now;              // stellt das Handy die Uhr leicht zurück, nicht zweimal wecken
    if (changed) uiOwnSettingChanged();
    if (view && timerRings && uiInCall()) { quiet(); timersStart(5, timerName); }      // nach dem Anruf noch einmal
    if ((due || view) && uiInCall()) return later(60);      // der Anruf vibriert schon selbst
    if (due) ring(false);
    ringOn(now);
}

// ---------- App ----------
static const char *const DAYS[] = { "Mo", "Di", "Mi", "Do", "Fr", "Sa", "So" };
static lv_obj_t *lblNext;
static int editing;                               // Platz in der Liste, -1 = neu
static lv_obj_t *rollHour, *rollMinute;
static int editDays;

static String daysText(int days)
{
    if (!days) return "Einmal";
    if (days == 127) return "Jeden Tag";
    if (days == 31) return "Montag bis Freitag";
    if (days == 96) return "Wochenende";
    String s;
    for (int i = 0; i < 7; i++) if (days >> i & 1) { if (s.length()) s += " "; s += DAYS[i]; }
    return s;
}
static void onDay(lv_event_t *e) { editDays ^= 1 << (int)(intptr_t)lv_event_get_user_data(e); }
static void onSave(lv_event_t *)
{
    Alarm a = { lv_roller_get_selected(rollHour) * 60 + lv_roller_get_selected(rollMinute), editDays, true };
    if (editing >= 0 && editing < (int)settings.alarms.size()) settings.alarms[editing] = a;
    else if (settings.alarms.size() < MAX_ALARMS) settings.alarms.push_back(a);
    closeOverlay();
    uiOwnSettingChanged();
}
static void onDelete(lv_event_t *)
{
    if (editing >= 0 && editing < (int)settings.alarms.size()) settings.alarms.erase(settings.alarms.begin() + editing);
    closeOverlay();
    uiOwnSettingChanged();
}
lv_obj_t *roller(lv_obj_t *parent, int count, int selected)
{
    String options;
    for (int i = 0; i < count; i++) options += (i ? "\n" : "") + String(i < 10 ? "0" : "") + String(i);
    lv_obj_t *r = lv_roller_create(parent);
    lv_roller_set_options(r, options.c_str(), LV_ROLLER_MODE_NORMAL);      // endlos würde es höher als LVGL rechnen kann
    lv_obj_set_style_text_font(r, &font_de_28, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(0x8A8A92), 0);
    lv_obj_set_style_text_line_space(r, 16, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x1A1A1E), 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_radius(r, 24, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x3A3A42), LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, lv_color_white(), LV_PART_SELECTED);
    lv_obj_set_width(r, 120);
    lv_roller_set_visible_row_count(r, 3);
    lv_roller_set_selected(r, selected, LV_ANIM_OFF);
    return r;
}
static void edit(int index)
{
    editing = index;
    Alarm a = { 7 * 60, 0, true };
    if (index >= 0) a = settings.alarms[index];
    editDays = a.days;
    lv_obj_t *o = openOverlay(index < 0 ? "Neuer Wecker" : "Wecker ändern");
    lv_obj_t *r = row(o);
    rollHour = roller(r, 24, a.minutes / 60);
    label(r, ":", &font_de_28);
    rollMinute = roller(r, 60, a.minutes % 60);
    r = row(o);
    for (int i = 0; i < 7; i++) {
        lv_obj_t *b = button(r, DAYS[i], onDay, (void *)(intptr_t)i, 48);
        lv_obj_set_height(b, 56);
        lv_obj_set_style_pad_all(b, 0, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1F5FAF), LV_STATE_CHECKED);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CHECKABLE);
        if (editDays >> i & 1) lv_obj_add_state(b, LV_STATE_CHECKED);
    }
    label(o, "Kein Tag gewählt: nur einmal", &font_de_20, 0x9AA3AB);
    r = row(o);
    if (index >= 0) button(r, "Löschen", onDelete, nullptr, 165, 0xA32626);
    button(r, "Speichern", onSave, nullptr, index >= 0 ? 165 : 320, 0x1E7F3C);
}
static void onEdit(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < (int)settings.alarms.size()) edit(i);
}
static void onSwitchAlarm(lv_event_t *e)
{
    size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (i >= settings.alarms.size()) return;
    settings.alarms[i].on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    uiOwnSettingChanged();
}
static void showNext()
{
    time_t now = time(nullptr), next = alarmNextRing();
    String s = now < VALID ? "Die Zeit kommt vom Handy." : "Kein Wecker aktiv";
    if (next) {
        long minutes = (next - now + 59) / 60;
        s = "Klingelt in ";
        if (minutes >= 24 * 60) { long d = minutes / (24 * 60); s += String(d) + (d == 1 ? " Tag" : " Tagen"); if (long h = minutes / 60 % 24) s += ", " + String(h) + " Std"; }
        else { if (minutes >= 60) s += String(minutes / 60) + " Std "; s += String(minutes % 60) + " Min"; }
    }
    setText(lblNext, s.c_str());
}
static void open(lv_obj_t *t)
{
    lv_obj_t *p = page(t, "Wecker");
    lblNext = wrapped(p, "", &font_de_20, 0x9AA3AB);
    showNext();
    for (size_t i = 0; i < settings.alarms.size(); i++) {
        const Alarm &a = settings.alarms[i];
        lv_obj_t *c = box(p, 354, 104, 24, 0x1A1A1E, 0, 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        pressable(c, 5);
        lv_obj_add_event_cb(c, onEdit, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        char time[8];
        snprintf(time, sizeof(time), "%02d:%02d", a.minutes / 60, a.minutes % 60);
        const uint32_t color = a.on ? 0xFFFFFF : 0x8A8A92;
        lv_obj_align(label(c, time, &font_digits_56, color), LV_ALIGN_TOP_LEFT, 20, 8);
        lv_obj_align(label(c, daysText(a.days).c_str(), &font_de_20, color), LV_ALIGN_BOTTOM_LEFT, 20, -10);
        lv_obj_t *sw = lv_switch_create(c);
        lv_obj_set_size(sw, 76, 44);
        lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -16, 0);
        lv_obj_set_ext_click_area(sw, 12);
        lv_obj_set_style_bg_color(sw, lv_color_hex(accentColor()), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
        if (a.on) lv_obj_add_state(sw, LV_STATE_CHECKED);
        lv_obj_add_event_cb(sw, onSwitchAlarm, LV_EVENT_VALUE_CHANGED, (void *)(intptr_t)i);
    }
    if (settings.alarms.size() < MAX_ALARMS) button(p, LV_SYMBOL_PLUS " Neuer Wecker", [](lv_event_t *) { edit(-1); }, nullptr, 320, 0x1F5FAF);
}
const Tool ALARM_TOOL = { "alarm", open, showNext, nullptr, nullptr, uiRebuildTool, nullptr };
