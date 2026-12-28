// Timer mit Namen: bis zu acht gleichzeitig. Gespeichert sind Dauer und Name, auch einstellbar in der Handy-App.
// Klingeln lässt sie alarm.cpp, darum funktionieren sie auch im Schlaf und im Tiefschlaf.
#include "ui_kit.h"

static const uint32_t GREY = 0x9AA3AB;
static const time_t LATE = 15 * 60;               // so lange nach dem Ende klingelt es noch

static int restOf(const Running &r) { return r.end ? max((int)(r.end - time(nullptr)), 0) : r.left; }
time_t timersNext()
{
    time_t next = 0;
    for (const Running &r : settings.running) if (r.end && (!next || r.end < next)) next = r.end;
    return next;
}
void timersShift(long seconds) { for (Running &r : settings.running) if (r.end) r.end += seconds; }
bool timersTake(String &name)
{
    time_t now = time(nullptr);
    bool found = false, changed = false;
    for (size_t i = 0; i < settings.running.size();) {
        const Running &r = settings.running[i];
        if (!r.end || r.end > now || found) { i++; continue; }
        if (now - r.end <= LATE) { name = r.name; found = true; }
        settings.running.erase(settings.running.begin() + i);
        changed = true;
    }
    if (changed) uiOwnSettingChanged();
    return found;
}
bool timersStart(int seconds, const String &name)
{
    if (settings.running.size() >= MAX_TIMERS) return false;
    settings.running.push_back({ time(nullptr) + seconds, seconds, name });
    uiOwnSettingChanged();
    return true;
}
static String lengthText(int s)
{
    char b[16];
    if (s >= 3600) snprintf(b, sizeof(b), "%d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
    else snprintf(b, sizeof(b), "%02d:%02d", s / 60, s % 60);
    return b;
}

// ---------- Bearbeiten ----------
static int editing;                               // Platz in der Liste, -1 = neu
static Timer edited;
static lv_obj_t *rollers[3];
static std::vector<lv_obj_t *> clocks;            // Restzeiten, in der Reihenfolge von settings.running

static void editor();
static void keepTime()
{
    edited.seconds = lv_roller_get_selected(rollers[0]) * 3600 + lv_roller_get_selected(rollers[1]) * 60 + lv_roller_get_selected(rollers[2]);
}
static void onName(lv_event_t *)
{
    keepTime();
    askText("Name", [](const String &t) { edited.name = t.substring(0, 40); edited.name.trim(); editor(); }, edited.name.c_str());
}
static void onSave(lv_event_t *)
{
    keepTime();
    if (!edited.seconds) return;
    if (editing >= 0 && editing < (int)settings.timers.size()) settings.timers[editing] = edited;
    else if (settings.timers.size() < MAX_TIMERS) settings.timers.push_back(edited);
    closeOverlay();
    uiOwnSettingChanged();
}
static void onDelete(lv_event_t *)
{
    if (editing >= 0 && editing < (int)settings.timers.size()) settings.timers.erase(settings.timers.begin() + editing);
    closeOverlay();
    uiOwnSettingChanged();
}
static void editor()
{
    lv_obj_t *o = openOverlay(editing < 0 ? "Neuer Timer" : "Timer ändern");
    const int counts[3] = { 24, 60, 60 }, values[3] = { edited.seconds / 3600, edited.seconds / 60 % 60, edited.seconds % 60 };
    lv_obj_t *r = row(o);
    for (int i = 0; i < 3; i++) {
        rollers[i] = roller(r, counts[i], values[i]);
        lv_obj_set_width(rollers[i], 104);
        if (i < 2) label(r, ":", &font_de_28);
    }
    label(o, "Stunden : Minuten : Sekunden", &font_de_20, GREY);
    lv_obj_t *b = button(o, edited.name.length() ? edited.name.c_str() : "Name eingeben", onName, nullptr, 320);
    lv_obj_t *text = lv_obj_get_child(b, 0);
    lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
    lv_obj_set_size(text, 280, 26);
    lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    r = row(o);
    if (editing >= 0) button(r, "Löschen", onDelete, nullptr, 165, 0xA32626);
    button(r, "Speichern", onSave, nullptr, editing >= 0 ? 165 : 320, 0x1E7F3C);
}
static void edit(int index)
{
    editing = index;
    edited = index >= 0 ? settings.timers[index] : Timer{ 5 * 60, "" };
    editor();
}

// ---------- App ----------
static int indexOf(lv_event_t *e, size_t count)
{
    size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    return i < count ? (int)i : -1;
}
static void onPause(lv_event_t *e)
{
    int i = indexOf(e, settings.running.size());
    if (i < 0) return;
    Running &r = settings.running[i];
    if (r.end) { r.left = max(restOf(r), 1); r.end = 0; }
    else r.end = time(nullptr) + r.left;
    uiOwnSettingChanged();
}
static void onCancel(lv_event_t *e)
{
    int i = indexOf(e, settings.running.size());
    if (i < 0) return;
    settings.running.erase(settings.running.begin() + i);
    uiOwnSettingChanged();
}
static void onStart(lv_event_t *e)
{
    int i = indexOf(e, settings.timers.size());
    if (i < 0) return;
    if (!timersStart(settings.timers[i].seconds, settings.timers[i].name)) uiAlert("Timer", "Es laufen schon acht Timer.");
}
static void onEdit(lv_event_t *e)
{
    int i = indexOf(e, settings.timers.size());
    if (i >= 0) edit(i);
}
static lv_obj_t *nameLabel(lv_obj_t *c, const String &name, uint32_t color)
{
    lv_obj_t *l = label(c, name.length() ? name.c_str() : "Timer", &font_de_20, color);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, 200, 26);
    return l;
}
static void tickTimers()
{
    for (size_t i = 0; i < clocks.size() && i < settings.running.size(); i++) setText(clocks[i], lengthText(restOf(settings.running[i])).c_str());
}
static void open(lv_obj_t *t)
{
    clocks.clear();
    lv_obj_t *p = page(t, "Timer");
    for (size_t i = 0; i < settings.running.size(); i++) {
        const Running &r = settings.running[i];
        lv_obj_t *c = box(p, 354, 116, 24, 0x16301C, 0, 0);
        lv_obj_align(nameLabel(c, r.name, 0xFFFFFF), LV_ALIGN_TOP_LEFT, 20, 12);
        clocks.push_back(label(c, "", restOf(r) < 3600 ? &font_digits_56 : &font_de_44, r.end ? 0xFFFFFF : 0x9AA3AB));
        lv_obj_align(clocks.back(), LV_ALIGN_BOTTOM_LEFT, 20, restOf(r) < 3600 ? -4 : -12);
        lv_obj_t *b = button(c, r.end ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY, onPause, (void *)(intptr_t)i, 60, 0x1F5FAF);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, -80, 0);
        b = button(c, LV_SYMBOL_CLOSE, onCancel, (void *)(intptr_t)i, 60, 0xA32626);
        lv_obj_align(b, LV_ALIGN_RIGHT_MID, -12, 0);
    }
    tickTimers();
    if (settings.timers.empty() && settings.running.empty()) wrapped(p, "Lege einen Timer an, zum Beispiel für Pasta.", &font_de_20, GREY);
    if (!settings.timers.empty()) label(p, "Antippen startet", &font_de_20, GREY);
    for (size_t i = 0; i < settings.timers.size(); i++) {
        lv_obj_t *c = box(p, 354, 92, 24, 0x1A1A1E, 0, 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        pressable(c, 5);
        lv_obj_add_event_cb(c, onStart, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(nameLabel(c, settings.timers[i].name, 0xFFFFFF), LV_ALIGN_TOP_LEFT, 20, 12);
        lv_obj_align(label(c, lengthText(settings.timers[i].seconds).c_str(), &font_de_28, accentColor()), LV_ALIGN_BOTTOM_LEFT, 20, -10);
        lv_obj_align(button(c, LV_SYMBOL_EDIT, onEdit, (void *)(intptr_t)i, 64), LV_ALIGN_RIGHT_MID, -14, 0);
    }
    if (settings.timers.size() < MAX_TIMERS) button(p, LV_SYMBOL_PLUS " Neuer Timer", [](lv_event_t *) { edit(-1); }, nullptr, 320, 0x1F5FAF);
}
const Tool TIMERS_TOOL = { "timers", open, tickTimers, nullptr, nullptr, uiRebuildTool, nullptr };
