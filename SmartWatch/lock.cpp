// Sperre mit PIN. Das Handy stellt sie ein und schickt nur Salz und Prüfwert; die PIN selbst kennt nur, wer sie tippt.
// Sperren geht bei jedem Einschalten (settings.lockWake) oder vom Handy aus (lost), zum Beispiel wenn die Uhr weg ist.
// Eine Fläche über allem anderen verdeckt, was dahinter offen ist. Frei bleiben Zifferblatt, Wecker, Licht und "Neue Nachricht".
#include <Preferences.h>
#include <mbedtls/sha256.h>
#include "ui_kit.h"

static const int ROUNDS = 1000, FREE_TRIES = 5, MAX_PIN = 8;
static const uint32_t PAD_MS = 15000, LIGHT_MS = 5 * 60000;
enum View { FACE, PAD, LIGHT, CALL };

static Preferences prefs;
static String salt, hash;
static bool active = false, lost = false, news = false;
static uint32_t wrong = 0, waitUntil = 0, touchedAt = 0;
static lv_obj_t *view = nullptr, *hint, *title, *dots, *clockText;
static View shown;
static bool shownOpen;                            // Zifferblatt dahinter sichtbar
static String entered;

static bool waiting() { return waitUntil && (int32_t)(waitUntil - millis()) > 0; }
static void wait()                                // nach fünf Fehlversuchen 30 s, dann jedes Mal doppelt so lange, höchstens 32 Minuten
{
    if (wrong < FREE_TRIES) return;
    waitUntil = (millis() + (30000UL << min(wrong - FREE_TRIES, (uint32_t)6))) | 1;
}
void lockBegin()
{
    prefs.begin("sperre");
    salt = prefs.getString("salz", "");
    hash = prefs.getString("wert", "");
    lost = prefs.getBool("weg", false);
    wrong = prefs.getUInt("falsch", 0);
    wait();                                       // ein Neustart spart keine Wartezeit
}
static String hashOf(const String &pin)
{
    uint8_t h[32];
    String first = salt + pin;
    mbedtls_sha256((const uint8_t *)first.c_str(), first.length(), h, 0);
    for (int i = 1; i < ROUNDS; i++) { uint8_t from[32]; memcpy(from, h, 32); mbedtls_sha256(from, 32, h, 0); }
    char text[65];
    for (int i = 0; i < 32; i++) snprintf(text + 2 * i, 3, "%02x", h[i]);
    return text;
}
bool lockActive() { return active; }
void lockReport()
{
    if (state.phoneApp) bleSend(String("{\"t\":\"lock\",\"pin\":") + (hash.length() ? "true" : "false") + ",\"lost\":" + (lost ? "true" : "false") + "}");
}
static void setLost(bool on)
{
    if (lost == on) return;
    lost = on;
    prefs.putBool("weg", on);
}
static void setWrong(uint32_t n) { wrong = n; prefs.putUInt("falsch", n); if (!n) waitUntil = 0; }

static void removeView(Way way = STILL)           // STILL: ohne Bewegung
{
    if (!view) return;
    if (shown == LIGHT) { uiForceBrightness(-1); uiDarkBattery(false); }
    motionFinish();
    if (way == STILL) lv_obj_del_async(view); else uiLeave(view, way, true);
    view = nullptr;
}
static void unlock()
{
    active = false;
    entered = "";
    setWrong(0);
    if (lost) { setLost(false); lockReport(); }   // die Handy-App zeigt es an
    removeView(TO_TOP);                           // gibt frei, was dahinter liegt
    if (news && !uiInCall() && !overlay) uiShowMessages();
    news = false;
}
static void lock()
{
    if (active || !hash.length()) return;
    active = true;
    motionFinish();                               // zeigt sonst noch einen Moment die Seite von vorher
    news = false;
    entered = "";
    if (overlay && !overlayLocked) closeOverlay();
    if (!overlay) uiShowClock();                  // Tastatur, Anruf und Update bleiben dahinter offen
    lockTick();
}
void lockScreenOn()
{
    if (lost || settings.lockWake) lock();
    if (view && shown != CALL) removeView();      // wieder beim Zifferblatt anfangen
    entered = "";
    lockTick();
}
void lockNews() { news = true; }
void lockCommand(const String &newSalt, const String &newHash, bool setPin, const String &nowLost)
{
    if (setPin && (!newHash.length() || newHash.length() == 64)) {
        salt = newSalt;
        hash = newHash;
        prefs.putString("salz", salt);
        prefs.putString("wert", hash);
        setWrong(0);
        if (!hash.length()) { setLost(false); if (active) unlock(); }
    }
    if (nowLost == "true" && hash.length()) {
        setLost(true);
        filesStop();
        if (aiPhase() == AI_RECORDING) aiCancel();
        recorderStop();
        lock();
    } else if (nowLost == "false") {
        setLost(false);
        setWrong(0);
        if (active) unlock();
    }
    lockReport();
}

// ---------- Ansicht ----------
static void show(View v);
static void onFace(lv_event_t *) { show(PAD); }
static void onKey(lv_event_t *e)
{
    touchedAt = millis();
    if (waiting()) return;
    int key = (int)(intptr_t)lv_event_get_user_data(e);
    if (key < 10) { if ((int)entered.length() < MAX_PIN) entered += String(key); }
    else if (key == 10) entered = entered.substring(0, max((int)entered.length() - 1, 0));
    else if (entered.length()) {
        setWrong(wrong + 1);                      // zuerst zählen: Strom weg während der Prüfung hilft nicht
        bool right = hashOf(entered) == hash;
        entered = "";
        if (right) return unlock();
        wait();
        vibrate(VIB_SHORT);
        setText(title, "Falsche PIN");
        shake(title);
    }
    String s;
    for (unsigned i = 0; i < entered.length(); i++) s += i ? " " LV_SYMBOL_BULLET : LV_SYMBOL_BULLET;
    setText(dots, s.c_str());
}
static void onLight(lv_event_t *) { show(LIGHT); }
static bool faceVisible() { return !overlay && uiOnClock(); }
static void show(View v)
{
    const bool pad = v == PAD && view && shown == FACE;
    removeView(pad ? TO_BOTTOM : STILL);
    shown = v;
    shownOpen = v == FACE && faceVisible();
    touchedAt = millis();
    entered = "";
    view = box(lv_layer_top(), 410, 502, 0, v == LIGHT ? 0xFFFFFF : 0x000000, 0, 0);
    lv_obj_add_flag(view, LV_OBJ_FLAG_CLICKABLE); // nichts darunter treffen
    title = dots = clockText = hint = nullptr;
    if (v == LIGHT) {
        uiForceBrightness(100);
        uiDarkBattery(true);
        lv_obj_align(label(view, "Tippen: aus", &font_de_20, 0x000000), LV_ALIGN_BOTTOM_MID, 0, -40);
        lv_obj_add_event_cb(view, onFace, LV_EVENT_CLICKED, nullptr);
        return;
    }
    if (v == PAD) {
        title = label(view, "PIN eingeben", &font_de_28);
        lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 36);
        dots = label(view, "", &font_de_44, accentColor());
        lv_obj_align(dots, LV_ALIGN_TOP_MID, 0, 62);
        static const char *const KEYS[] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", LV_SYMBOL_BACKSPACE, "0", "OK" };
        static const int VALUES[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11 };
        for (int i = 0; i < 12; i++) {
            lv_obj_t *b = button(view, KEYS[i], onKey, (void *)(intptr_t)VALUES[i], 104, i == 11 ? 0x1E7F3C : 0x2A2A2E);
            lv_obj_set_height(b, 70);
            lv_obj_set_style_text_font(lv_obj_get_child(b, 0), &font_de_28, 0);
            lv_obj_align(b, LV_ALIGN_TOP_MID, (i % 3 - 1) * 114, 114 + i / 3 * 78);
        }
        lv_obj_align(button(view, "Licht", onLight, nullptr, 150, 0x6B5200), LV_ALIGN_BOTTOM_MID, 0, -8);
        if (pad) uiEnter(view, FROM_BOTTOM);
        return;
    }
    lv_obj_add_event_cb(view, onFace, LV_EVENT_CLICKED, nullptr);
    if (shownOpen) lv_obj_set_style_bg_opa(view, LV_OPA_TRANSP, 0);
    else lv_obj_align(clockText = label(view, "", &font_digits_110), LV_ALIGN_CENTER, 0, -60);
    hint = box(view, LV_SIZE_CONTENT, 38, 19, 0x1F1F24, 0, 0);
    lv_obj_set_style_pad_hor(hint, 18, 0);
    lv_obj_align(hint, LV_ALIGN_BOTTOM_MID, 0, shownOpen ? -4 : -60);
    title = label(hint, "Gesperrt", &font_de_20);
    lv_obj_align(title, LV_ALIGN_LEFT_MID, 0, 0);
}
void lockTick()                                   // aus tick()
{
    if (!active) return;
    const View rest = uiRinging() ? CALL : FACE;  // was man ohne Tippen sieht
    if (!view || ((shown == FACE || shown == CALL) && shown != rest)) show(rest);
    else if (shown == PAD && !waiting() && millis() - touchedAt > PAD_MS) show(rest);
    else if (shown == FACE && shownOpen != faceVisible()) show(FACE);
    if (shown == LIGHT) {
        if (millis() - touchedAt < LIGHT_MS) uiWake(); else show(FACE);
    } else if (shown == PAD) {
        if (waiting()) setText(title, ("Noch " + String((unsigned long)((waitUntil - millis()) / 1000 + 1)) + " s warten").c_str());
        else if (!strncmp(lv_label_get_text(title), "Noch", 4)) setText(title, "PIN eingeben");
    } else setText(title, shown == CALL ? "Anruf" : news ? LV_SYMBOL_ENVELOPE "  Neue Nachricht" : "Gesperrt");
    if (hint && shownOpen && !news && millis() - touchedAt > 3000) lv_obj_add_flag(hint, LV_OBJ_FLAG_HIDDEN);     // gibt das Zifferblatt frei
    else if (hint) lv_obj_clear_flag(hint, LV_OBJ_FLAG_HIDDEN);
    if (clockText) {
        time_t now = time(nullptr);
        struct tm c;
        localtime_r(&now, &c);
        char text[8];
        snprintf(text, sizeof(text), "%02d:%02d", c.tm_hour, c.tm_min);
        setText(clockText, text);
    }
    lv_obj_t *top = lv_layer_top();
    if (!alarmRinging() && lv_obj_get_child(top, lv_obj_get_child_cnt(top) - 1) != view) lv_obj_move_foreground(view);
}
