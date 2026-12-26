// Oberfläche. 410 x 502, abgerundete Ecken: Ränder freihalten.
#include <time.h>
#include <math.h>
#include "app.h"

enum Tile { T_CLOCK, T_MESSAGES, T_NAV, T_SPEED, T_MUSIC, T_TIMER, T_MORE, T_SETTINGS, T_COUNT };
static const int CX = 205, CY = 251;

static lv_obj_t *tv, *tiles[T_COUNT];
static lv_obj_t *lblStatus, *lblTime, *lblSec, *lblDate, *lblWeather, *batteryArc, *lblBattery, *lblCount, *hands[5];
static lv_point_t handPts[5][2];
static lv_obj_t *speedValue, *speedUnit, *speedInfo, *settingsList;
static float speedMax = 0;
static void (*setBrightness)(int);
static const uint32_t ACCENTS[ACCENT_COUNT] = { 0x3BD12F, 0xFF7A00, 0x2F9BFF, 0xFF3040 };
static const char *ACCENT_NAMES[ACCENT_COUNT] = { "Grün", "Orange", "Blau", "Rot" };
static const uint32_t CYAN = 0x22E6E0;
static lv_obj_t *msgList, *navDist, *navText, *navEta, *musicTrack, *musicArtist, *playLabel;
static lv_obj_t *swLabel, *cdLabel, *wifiLabel;
static lv_obj_t *overlay = nullptr, *blocker = nullptr;
static void (*setScreen)(bool);
static bool screenOn = true, swRunning = false, cdRunning = false;
static uint32_t swStart, swSum = 0, cdEnd, cdSeconds = 300, cdLeft = 300;

static const char *REPLIES[] = { "Ja", "Nein", "OK", "Danke!", "Bin unterwegs", "Melde mich später" };

// ---------- Bausteine ----------
static lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font = &font_de_20, uint32_t color = 0xFFFFFF)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}
static lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user = nullptr, int w = 170, uint32_t color = 0x2A2A2E)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, w, 60);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_radius(b, 30, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    lv_obj_center(label(b, text));
    return b;
}
static lv_obj_t *page(lv_obj_t *parent, const char *title)     // senkrecht angeordnete Seite
{
    lv_obj_set_style_pad_hor(parent, 24, 0);
    lv_obj_set_style_pad_ver(parent, 36, 0);
    lv_obj_set_style_pad_row(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(parent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(parent, title, &font_de_28, 0x4DA3FF);
    return parent;
}
static lv_obj_t *row(lv_obj_t *parent)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, 362, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
}
static lv_obj_t *wrapped(lv_obj_t *parent, const char *text, const lv_font_t *font = &font_de_20, uint32_t color = 0xFFFFFF)
{
    lv_obj_t *l = label(parent, text, font, color);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 350);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

// ---------- Überlagerungen (Nachricht, Antworten, Anruf, WLAN ...) ----------
static void closeOverlay()
{
    if (overlay) { lv_obj_del_async(overlay); overlay = nullptr; }
}
static lv_obj_t *openOverlay(const char *title)
{
    closeOverlay();
    overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(overlay, 410, 502);
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_radius(overlay, 96, 0);
    return page(overlay, title);
}
static void onClose(lv_event_t *) { closeOverlay(); }

void uiWake() { lv_disp_trig_activity(nullptr); }

void uiAlert(const String &title, const String &text)
{
    lv_obj_t *o = openOverlay(title.c_str());
    wrapped(o, text.c_str());
    button(o, "OK", onClose);
    uiWake();
}

// ---------- Tastatur ----------
typedef void (*TextDone)(const String &);
static TextDone textDone;
static const char *KB_LOWER[] = { "q","w","e","r","t","z","u","i","o","p","ü","\n", "a","s","d","f","g","h","j","k","l","ö","ä","\n",
    "ABC","y","x","c","v","b","n","m",LV_SYMBOL_BACKSPACE,"\n", "1#",LV_SYMBOL_CLOSE," ",".",LV_SYMBOL_OK,"" };
static const char *KB_UPPER[] = { "Q","W","E","R","T","Z","U","I","O","P","Ü","\n", "A","S","D","F","G","H","J","K","L","Ö","Ä","\n",
    "abc","Y","X","C","V","B","N","M",LV_SYMBOL_BACKSPACE,"\n", "1#",LV_SYMBOL_CLOSE," ",".",LV_SYMBOL_OK,"" };
static const char *KB_SIGNS[] = { "1","2","3","4","5","6","7","8","9","0","\n", "+","-","*","/","=","_","#","@","&","%","\n",
    "!","?",",",";",":","(",")","\"","'",LV_SYMBOL_BACKSPACE,"\n", "abc",LV_SYMBOL_CLOSE," ","$",LV_SYMBOL_OK,"" };

static void onKey(lv_event_t *e)
{
    lv_obj_t *kb = lv_event_get_target(e);
    lv_obj_t *ta = (lv_obj_t *)lv_event_get_user_data(e);
    const char *key = lv_btnmatrix_get_btn_text(kb, lv_btnmatrix_get_selected_btn(kb));
    if (!key) return;
    if (!strcmp(key, "ABC")) lv_btnmatrix_set_map(kb, KB_UPPER);
    else if (!strcmp(key, "abc")) lv_btnmatrix_set_map(kb, KB_LOWER);
    else if (!strcmp(key, "1#")) lv_btnmatrix_set_map(kb, KB_SIGNS);
    else if (!strcmp(key, LV_SYMBOL_BACKSPACE)) lv_textarea_del_char(ta);
    else if (!strcmp(key, LV_SYMBOL_CLOSE)) closeOverlay();
    else if (!strcmp(key, LV_SYMBOL_OK)) { String t = lv_textarea_get_text(ta); closeOverlay(); textDone(t); }
    else lv_textarea_add_text(ta, key);
}
static void askText(const char *title, TextDone done)
{
    textDone = done;
    lv_obj_t *o = openOverlay(title);
    lv_obj_set_style_pad_hor(o, 4, 0);
    lv_obj_t *ta = lv_textarea_create(o);
    lv_obj_set_size(ta, 360, 120);
    lv_obj_set_style_text_font(ta, &font_de_20, 0);
    lv_obj_t *kb = lv_btnmatrix_create(o);
    lv_btnmatrix_set_map(kb, KB_LOWER);
    lv_obj_set_size(kb, 400, 250);
    lv_obj_set_style_text_font(kb, &font_de_20, 0);
    lv_obj_set_style_pad_all(kb, 2, 0);
    lv_obj_set_style_pad_gap(kb, 3, 0);
    lv_obj_add_event_cb(kb, onKey, LV_EVENT_VALUE_CHANGED, ta);
}

// ---------- Nachrichten ----------
static uint32_t openId;
static void sendReply(const String &text)
{
    if (!text.length()) return;
    if (!bleConnected()) { uiAlert("Nicht gesendet", "Kein Handy verbunden."); return; }
    bleSend("{\"t\":\"notify\",\"n\":\"REPLY\",\"id\":" + String(openId) + ",\"msg\":" + jsonQuote(text) + "}");
    uiAlert("An Handy übergeben", text);
}
static void onQuickReply(lv_event_t *e) { sendReply((const char *)lv_event_get_user_data(e)); }
static void onTypeReply(lv_event_t *) { askText("Antwort", sendReply); }
static void onReplyMenu(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Antworten");
    for (const char *r : REPLIES) button(o, r, onQuickReply, (void *)r, 320);
    button(o, LV_SYMBOL_KEYBOARD " Eigener Text", onTypeReply, nullptr, 320, 0x1F5FAF);
    button(o, "Abbrechen", onClose, nullptr, 320);
}
static void onDismiss(lv_event_t *)
{
    bleSend("{\"t\":\"notify\",\"n\":\"DISMISS\",\"id\":" + String(openId) + "}");
    for (size_t i = 0; i < state.messages.size(); i++)
        if (state.messages[i].id == openId) { state.messages.erase(state.messages.begin() + i); break; }
    closeOverlay();
    uiMessagesChanged();
}
static void showMessage(const Message &m)
{
    openId = m.id;
    lv_obj_t *o = openOverlay(m.src.length() ? m.src.c_str() : "Nachricht");
    wrapped(o, m.title.c_str(), &font_de_28);
    wrapped(o, m.body.c_str());
    button(o, "Antworten", onReplyMenu, nullptr, 320, 0x1F5FAF);
    button(o, "Auf Handy löschen", onDismiss, nullptr, 320, 0x6B1F1F);
    button(o, "Schliessen", onClose, nullptr, 320);
}
static void onOpenMessage(lv_event_t *e)
{
    size_t i = (size_t)lv_event_get_user_data(e);
    if (i < state.messages.size()) showMessage(state.messages[i]);
}
void uiMessagesChanged()
{
    lv_obj_clean(msgList);
    if (state.messages.empty()) { label(msgList, "Keine Nachrichten", &font_de_20, 0x888888); return; }
    for (size_t i = 0; i < state.messages.size(); i++) {
        const Message &m = state.messages[i];
        lv_obj_t *b = lv_btn_create(msgList);
        lv_obj_set_size(b, 350, 84);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1F), 0);
        lv_obj_add_event_cb(b, onOpenMessage, LV_EVENT_CLICKED, (void *)i);
        lv_obj_t *t = label(b, (m.src + ": " + m.title).c_str());
        lv_obj_t *s = label(b, m.body.c_str(), &font_de_20, 0x999999);
        for (lv_obj_t *l : { t, s }) { lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_size(l, 320, 24); }
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }
}
void uiNewMessage()
{
    uiWake();
    // Eine geöffnete Tastatur oder ein Anruf wird nicht überschrieben
    if (!overlay && !state.messages.empty()) showMessage(state.messages.front());
}

// ---------- Anrufe ----------
static lv_obj_t *callOverlay = nullptr;
static void onCall(lv_event_t *e)
{
    const char *action = (const char *)lv_event_get_user_data(e);
    bleSend(String("{\"t\":\"call\",\"n\":\"") + action + "\"}");
    closeOverlay();
}
void uiCall(const String &cmd, const String &who)
{
    if (cmd == "incoming" || cmd == "outgoing") {
        lv_obj_t *o = openOverlay(cmd == "incoming" ? "Anruf" : "Ruft an...");
        callOverlay = overlay;
        wrapped(o, who.c_str(), &font_de_28);
        if (cmd == "incoming") button(o, "Annehmen", onCall, (void *)"ACCEPT", 320, 0x1E7F3C);
        button(o, cmd == "incoming" ? "Ablehnen" : "Auflegen", onCall,
               (void *)(cmd == "incoming" ? "REJECT" : "END"), 320, 0xA32626);
        uiWake();
    } else if (overlay && overlay == callOverlay) {
        closeOverlay();
    }
}

// ---------- Navigation, Musik, Wetter ----------
void uiNavChanged()
{
    lv_label_set_text(navDist, state.navDistance.c_str());
    lv_label_set_text(navText, state.navText.length() ? state.navText.c_str() : "Starte eine Route in Google Maps auf dem Handy.");
    lv_label_set_text(navEta, state.navEta.length() ? ("Ankunft " + state.navEta).c_str() : "");
    static String last;
    if (state.navText.length() && state.navText != last) { last = state.navText; uiWake(); lv_obj_set_tile_id(tv, T_NAV, 0, LV_ANIM_OFF); }
}
void uiMusicChanged()
{
    lv_label_set_text(musicTrack, state.track.length() ? state.track.c_str() : "Keine Wiedergabe");
    lv_label_set_text(musicArtist, state.artist.c_str());
    lv_label_set_text(playLabel, state.playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}
void uiWeatherChanged() { lv_label_set_text(lblWeather, state.weather.c_str()); }
static void onMusic(lv_event_t *e)
{
    const char *n = (const char *)lv_event_get_user_data(e);
    if (!strcmp(n, "toggle")) n = state.playing ? "pause" : "play";
    bleSend(String("{\"t\":\"music\",\"n\":\"") + n + "\"}");
}

// ---------- Stoppuhr und Timer ----------
static void onStopwatch(lv_event_t *)
{
    if (swRunning) swSum += millis() - swStart; else swStart = millis();
    swRunning = !swRunning;
}
static void onStopwatchReset(lv_event_t *) { swRunning = false; swSum = 0; }
static void onTimerChange(lv_event_t *e)
{
    if (cdRunning) return;
    int v = (int)cdSeconds + (int)(intptr_t)lv_event_get_user_data(e);
    cdSeconds = cdLeft = constrain(v, 60, 99 * 60);
}
static void onTimerStart(lv_event_t *)
{
    if (cdRunning) cdLeft = (int32_t)(cdEnd - millis()) > 0 ? (cdEnd - millis()) / 1000 : 0;
    else cdEnd = millis() + cdLeft * 1000;
    cdRunning = !cdRunning;
}
static void onTimerReset(lv_event_t *) { cdRunning = false; cdLeft = cdSeconds; }

// ---------- WLAN, Dateien, Handy suchen ----------
static String chosenSsid;
static std::vector<String> networks;
static lv_timer_t *scanTimer = nullptr;
static void connectWith(const String &pass) { netConnect(chosenSsid, pass); uiAlert("WLAN", "Verbinde mit " + chosenSsid); }
static void onNetwork(lv_event_t *e)
{
    size_t i = (size_t)lv_event_get_user_data(e);
    if (i >= networks.size()) return;
    chosenSsid = networks[i];
    askText("WLAN-Passwort", connectWith);
}
static lv_obj_t *scanOverlay;
static void onScanPoll(lv_timer_t *t)
{
    int n = overlay == scanOverlay ? netScanResult(networks) : 0;
    if (n < 0) return;
    if (overlay == scanOverlay) {
        if (n == 0) wrapped(overlay, "Keine Netzwerke gefunden.");
        for (size_t i = 0; i < networks.size(); i++) button(overlay, networks[i].c_str(), onNetwork, (void *)i, 340);
    }
    lv_timer_del(t);
    scanTimer = nullptr;
}
static void onWifi(lv_event_t *)
{
    lv_obj_t *o = openOverlay("WLAN wählen");
    scanOverlay = overlay;
    button(o, "Zurück", onClose, nullptr, 340);
    netScan();
    if (!scanTimer) scanTimer = lv_timer_create(onScanPoll, 500, nullptr);
}
static void onFilesStop(lv_event_t *) { filesStop(); closeOverlay(); }
static void onFiles(lv_event_t *e)
{
    String info = filesStart(lv_event_get_user_data(e) != nullptr);
    lv_obj_t *o = openOverlay("Dateien");
    wrapped(o, info.c_str());
    button(o, "Beenden", onFilesStop, nullptr, 320, 0x6B1F1F);
}
static void onFindPhone(lv_event_t *e)
{
    bool on = lv_event_get_user_data(e) != nullptr;
    bleSend(String("{\"t\":\"findPhone\",\"n\":") + (on ? "true" : "false") + "}");
}

// ---------- Zifferblatt: Sportuhr mit Digitalfenstern, Zeiger darüber ----------
static lv_obj_t *line(lv_obj_t *parent, lv_point_t *pts, int width, uint32_t color)
{
    lv_obj_t *l = lv_line_create(parent);
    lv_line_set_points(l, pts, 2);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    return l;
}
static lv_point_t polar(float turn, int radius)
{
    float a = turn * 2 * PI;
    return { (lv_coord_t)(CX + radius * sinf(a)), (lv_coord_t)(CY - radius * cosf(a)) };
}
static lv_obj_t *box(lv_obj_t *parent, int w, int h, int radius, uint32_t bg, uint32_t border, int borderWidth)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(border), 0);
    lv_obj_set_style_border_width(o, borderWidth, 0);
    lv_obj_clear_flag(o, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
    return o;
}
static void place(lv_obj_t *o, int dx, int dy) { lv_obj_align(o, LV_ALIGN_CENTER, dx, dy); }

static void buildClock(lv_obj_t *t)
{
    const uint32_t accent = ACCENTS[settings.accent];
    lv_obj_clean(t);
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);

    // Gehäuse mit runden Ecken wie das Display, Akzent-Schilder oben und unten
    place(box(t, 402, 494, 96, 0x000000, 0x2A2A2E, 6), 0, 0);
    lv_obj_t *plate = box(t, 220, 36, 18, 0x141416, accent, 2);
    place(plate, 0, -222);
    lv_obj_center(label(plate, "SMARTWATCH", &font_de_20, accent));
    plate = box(t, 260, 34, 17, 0x141416, accent, 2);
    place(plate, 0, 222);
    lblWeather = label(plate, state.weather.c_str(), &font_de_20, accent);
    lv_label_set_long_mode(lblWeather, LV_LABEL_LONG_DOT);
    lv_obj_set_size(lblWeather, 236, 24);
    lv_obj_set_style_text_align(lblWeather, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(lblWeather);

    place(box(t, 372, 372, LV_RADIUS_CIRCLE, 0x0C0C0E, 0x3A3A40, 4), 0, 0);
    static lv_point_t ticks[60][2];
    for (int i = 0; i < 60; i++) {
        bool hour = i % 5 == 0;
        if (i == 0 || i == 30) continue;           // dort stehen 12 und 6
        ticks[i][0] = polar(i / 60.0f, hour ? 160 : 172);
        ticks[i][1] = polar(i / 60.0f, 178);
        line(t, ticks[i], hour ? 7 : 2, hour ? 0xF0F0F0 : 0x66666C);
    }
    place(label(t, "12", &font_de_28), 0, -158);
    place(label(t, "6", &font_de_28), 0, 158);

    lv_obj_t *win = box(t, 170, 46, 12, 0x04282A, 0x3A3A40, 2);      // Datum
    place(win, 0, -98);
    lblDate = label(win, "", &font_de_28, CYAN);
    lv_obj_center(lblDate);
    lblStatus = label(t, "", &font_de_20, 0xE0E0E0);
    place(lblStatus, 0, -50);

    batteryArc = lv_arc_create(t);                                     // links: Akku
    lv_obj_set_size(batteryArc, 88, 88);
    lv_arc_set_rotation(batteryArc, 270);
    lv_arc_set_bg_angles(batteryArc, 0, 360);
    lv_obj_remove_style(batteryArc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(batteryArc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(batteryArc, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_width(batteryArc, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(batteryArc, lv_color_hex(0x26262A), LV_PART_MAIN);
    lv_obj_set_style_arc_color(batteryArc, lv_color_hex(accent), LV_PART_INDICATOR);
    place(batteryArc, -104, 0);
    lblBattery = label(t, "", &font_de_20, CYAN);
    place(lblBattery, -104, 0);

    lv_obj_t *gauge = box(t, 88, 88, LV_RADIUS_CIRCLE, 0x04282A, accent, 4);   // rechts: Nachrichten
    place(gauge, 104, 0);
    lblCount = label(gauge, "", &font_de_28, CYAN);
    place(lblCount, 0, -8);
    place(label(gauge, LV_SYMBOL_ENVELOPE, &font_de_20, 0xAAAAAA), 0, 22);

    win = box(t, 250, 70, 14, 0x04282A, 0x3A3A40, 2);                  // Digitalzeit
    place(win, 0, 90);
    lblTime = label(win, "--:--", &font_digits_56, CYAN);
    place(lblTime, -22, 0);
    lblSec = label(win, "", &font_de_28, CYAN);
    place(lblSec, 96, 8);
    if (!settings.digital) lv_obj_add_flag(win, LV_OBJ_FLAG_HIDDEN);

    // Zeiger: Akzentfarbe mit weissem Kern
    for (auto &p : handPts) p[0] = p[1] = { CX, CY };
    hands[0] = line(t, handPts[0], 14, accent);
    hands[1] = line(t, handPts[1], 11, accent);
    hands[2] = line(t, handPts[2], 4, 0xFFFFFF);
    hands[3] = line(t, handPts[3], 3, 0xFFFFFF);
    hands[4] = line(t, handPts[4], 3, accent);
    if (!settings.seconds) lv_obj_add_flag(hands[4], LV_OBJ_FLAG_HIDDEN);
    place(box(t, 22, 22, LV_RADIUS_CIRCLE, 0x000000, accent, 6), 0, 0);
}
static void updateClock()
{
    static const char *DAYS[] = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    String status;
    if (bleConnected()) status += LV_SYMBOL_BLUETOOTH "  ";
    if (netStatus() != "nicht verbunden") status += LV_SYMBOL_WIFI "  ";
    if (state.charging) status += LV_SYMBOL_CHARGE;
    lv_label_set_text(lblStatus, status.c_str());
    lv_arc_set_value(batteryArc, state.battery < 0 ? 0 : state.battery);
    if (state.battery >= 0) lv_label_set_text_fmt(lblBattery, "%d%%", state.battery);
    lv_label_set_text_fmt(lblCount, "%d", (int)state.messages.size());
    if (now < 1700000000) { lv_label_set_text(lblDate, "--"); return; }
    int hour = settings.hour24 ? tm.tm_hour : (tm.tm_hour + 11) % 12 + 1;
    lv_label_set_text_fmt(lblTime, "%02d:%02d", hour, tm.tm_min);
    if (settings.hour24) lv_label_set_text_fmt(lblSec, "%02d", tm.tm_sec);
    else lv_label_set_text(lblSec, tm.tm_hour < 12 ? "AM" : "PM");
    lv_label_set_text_fmt(lblDate, "%s %02d.%02d", DAYS[tm.tm_wday], tm.tm_mday, tm.tm_mon + 1);
    float h = (tm.tm_hour % 12 + tm.tm_min / 60.0f) / 12, m = (tm.tm_min + tm.tm_sec / 60.0f) / 60;
    handPts[0][1] = polar(h, 105);
    handPts[1][1] = polar(m, 148);
    handPts[2][0] = polar(h, 45); handPts[2][1] = polar(h, 98);
    handPts[3][0] = polar(m, 45); handPts[3][1] = polar(m, 141);
    handPts[4][1] = polar(tm.tm_sec / 60.0f, 165);
    for (int i = 0; i < 5; i++) lv_line_set_points(hands[i], handPts[i], 2);
}

// ---------- Tacho (GPS des Handys über Gadgetbridge) ----------
static void onMaxReset(lv_event_t *) { speedMax = 0; }
static void gpsPower(bool on)
{
    bleSend(String("{\"t\":\"gps_power\",\"status\":") + (on ? "true" : "false") + "}");
}
static void updateSpeed()
{
    static bool wasConnected = false;
    bool wanted = lv_tileview_get_tile_act(tv) == tiles[T_SPEED];
    if (wanted != state.gpsWanted || (bleConnected() && !wasConnected && wanted)) {
        state.gpsWanted = wanted;
        gpsPower(wanted);
    }
    wasConnected = bleConnected();
    if (!wanted) return;
    uiWake();                                     // Display bleibt beim Tacho an
    float factor = settings.mph ? 0.621371f : 1.0f;
    bool fresh = state.gpsAt && millis() - state.gpsAt < 5000;
    if (fresh) {
        speedMax = max(speedMax, state.speed);
        lv_label_set_text_fmt(speedValue, "%d", (int)lroundf(state.speed * factor));
    } else {
        lv_label_set_text(speedValue, "0");
    }
    lv_obj_set_style_text_opa(speedValue, fresh ? LV_OPA_COVER : LV_OPA_30, 0);
    lv_label_set_text(speedUnit, settings.mph ? "mph" : "km/h");
    String info = "Max. " + String((int)lroundf(speedMax * factor));
    if (fresh) info += "\nHöhe " + String((int)state.altitude) + " m";
    else info += bleConnected() ? "\nWarte auf GPS vom Handy..." : "\nKein Handy verbunden";
    lv_label_set_text(speedInfo, info.c_str());
}

// ---------- Einstellungen ----------
static void buildSettings();
static void onSetting(lv_event_t *e)
{
    static const int TIMEOUTS[] = { 15, 30, 60, 120 };
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
    case 0: settings.brightness = settings.brightness >= 100 ? 20 : settings.brightness + 20; setBrightness(settings.brightness); break;
    case 1: { int i = 0; while (i < 3 && TIMEOUTS[i] <= settings.timeout) i++;
              settings.timeout = settings.timeout >= 120 ? 15 : TIMEOUTS[i]; } break;
    case 2: settings.accent = (settings.accent + 1) % ACCENT_COUNT; break;
    case 3: settings.seconds = !settings.seconds; break;
    case 4: settings.digital = !settings.digital; break;
    case 5: settings.hour24 = !settings.hour24; break;
    case 6: settings.mph = !settings.mph; break;
    }
    bool saved = settingsSave();
    buildClock(tiles[T_CLOCK]);
    updateClock();
    lv_async_call([](void *) { buildSettings(); }, nullptr);   // Knopf nicht während seines Ereignisses löschen
    if (!saved) uiAlert("Nicht gespeichert", "Keine SD-Karte gefunden. Die Einstellung gilt nur bis zum Neustart.");
}
static void buildSettings()
{
    lv_obj_clean(settingsList);
    const String items[] = {
        "Helligkeit: " + String(settings.brightness) + " %",
        "Display aus: " + String(settings.timeout) + " s",
        String("Farbe: ") + ACCENT_NAMES[settings.accent],
        String("Sekundenzeiger: ") + (settings.seconds ? "an" : "aus"),
        String("Digitalzeit: ") + (settings.digital ? "an" : "aus"),
        String("Zeitformat: ") + (settings.hour24 ? "24 h" : "12 h"),
        String("Tempo: ") + (settings.mph ? "mph" : "km/h"),
    };
    for (int i = 0; i < 7; i++) button(settingsList, items[i].c_str(), onSetting, (void *)(intptr_t)i, 340);
}

// ---------- Takt: Anzeige, Timer, Display aus ----------
static void onBlocker(lv_event_t *) { lv_obj_del_async(blocker); blocker = nullptr; }

static void tick(lv_timer_t *)
{
    static uint32_t lastSecond = 0;
    if (digitalRead(0) == LOW) uiWake();          // BOOT-Taste weckt auch ohne Touch
    updateSpeed();
    bool off = lv_disp_get_inactive_time(nullptr) > (uint32_t)settings.timeout * 1000;
    if (off && screenOn) {
        screenOn = false;
        setScreen(false);
        blocker = blocker ? blocker : lv_obj_create(lv_layer_sys());   // erster Tipp weckt nur
        lv_obj_set_size(blocker, 410, 502);
        lv_obj_set_style_opa(blocker, LV_OPA_TRANSP, 0);
        lv_obj_add_event_cb(blocker, onBlocker, LV_EVENT_CLICKED, nullptr);
    } else if (!off && !screenOn) {
        screenOn = true;
        setScreen(true);
    }
    if (screenOn && time(nullptr) != lastSecond) {
        lastSecond = time(nullptr);
        updateClock();
        lv_label_set_text(wifiLabel, netStatus().c_str());
    }
    uint32_t ms = swSum + (swRunning ? millis() - swStart : 0);
    lv_label_set_text_fmt(swLabel, "%02u:%02u.%u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60), (unsigned)(ms / 100 % 10));
    uint32_t left = cdLeft;
    if (cdRunning) {
        int32_t rest = cdEnd - millis();
        left = rest > 0 ? (rest + 999) / 1000 : 0;
        if (rest <= 0) { cdRunning = false; cdLeft = cdSeconds; uiAlert("Timer", "Die Zeit ist abgelaufen."); }
    }
    lv_label_set_text_fmt(cdLabel, "%02u:%02u", (unsigned)(left / 60), (unsigned)(left % 60));
}

void uiBegin(void (*screenPower)(bool), void (*brightness)(int))
{
    setScreen = screenPower;
    setBrightness = brightness;
    setBrightness(settings.brightness);
    pinMode(0, INPUT_PULLUP);
    lv_obj_t *scr = lv_scr_act();
    lv_disp_set_theme(nullptr, lv_theme_default_init(nullptr, lv_palette_main(LV_PALETTE_BLUE),
                      lv_palette_main(LV_PALETTE_ORANGE), true, &font_de_20));
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    tv = lv_tileview_create(scr);
    lv_obj_set_style_bg_color(tv, lv_color_black(), 0);
    lv_obj_set_scrollbar_mode(tv, LV_SCROLLBAR_MODE_OFF);
    for (int i = 0; i < T_COUNT; i++) tiles[i] = lv_tileview_add_tile(tv, i, 0, LV_DIR_HOR);

    buildClock(tiles[T_CLOCK]);

    lv_obj_t *p = page(tiles[T_MESSAGES], "Nachrichten");
    msgList = lv_obj_create(p);
    lv_obj_remove_style_all(msgList);
    lv_obj_set_size(msgList, 362, 380);
    lv_obj_set_flex_flow(msgList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(msgList, 8, 0);

    p = page(tiles[T_NAV], "Navigation");
    navDist = wrapped(p, "", &font_de_28, 0xFF9A3C);
    navText = wrapped(p, "", &font_de_28);
    navEta = wrapped(p, "", &font_de_20, 0xBBBBBB);

    p = page(tiles[T_SPEED], "Tempo");
    speedValue = label(p, "0", &font_digits_110, CYAN);
    speedUnit = label(p, "km/h", &font_de_28, 0xBBBBBB);
    speedInfo = wrapped(p, "");
    button(p, "Max. nullen", onMaxReset, nullptr, 220);

    p = page(tiles[T_MUSIC], "Musik");
    musicTrack = wrapped(p, "", &font_de_28);
    musicArtist = wrapped(p, "", &font_de_20, 0xBBBBBB);
    lv_obj_t *r = row(p);
    button(r, LV_SYMBOL_PREV, onMusic, (void *)"previous", 100);
    playLabel = lv_obj_get_child(button(r, LV_SYMBOL_PLAY, onMusic, (void *)"toggle", 100, 0x1F5FAF), 0);
    button(r, LV_SYMBOL_NEXT, onMusic, (void *)"next", 100);
    r = row(p);
    button(r, LV_SYMBOL_VOLUME_MID, onMusic, (void *)"volumedown", 150);
    button(r, LV_SYMBOL_VOLUME_MAX, onMusic, (void *)"volumeup", 150);

    p = page(tiles[T_TIMER], "Stoppuhr");
    swLabel = label(p, "", &font_de_28);
    r = row(p);
    button(r, "Start/Stopp", onStopwatch);
    button(r, "Nullen", onStopwatchReset);
    label(p, "Timer", &font_de_28, 0x4DA3FF);
    cdLabel = label(p, "", &font_de_28);
    r = row(p);
    button(r, "-1 Min", onTimerChange, (void *)(intptr_t)-60);
    button(r, "+1 Min", onTimerChange, (void *)(intptr_t)60);
    r = row(p);
    button(r, "Start/Pause", onTimerStart, nullptr, 170, 0x1F5FAF);
    button(r, "Reset", onTimerReset);

    p = page(tiles[T_MORE], "Mehr");
    wifiLabel = wrapped(p, "", &font_de_20, 0xBBBBBB);
    button(p, LV_SYMBOL_WIFI " WLAN verbinden", onWifi, nullptr, 340);
    button(p, LV_SYMBOL_SD_CARD " Dateien über WLAN", onFiles, nullptr, 340);
    button(p, LV_SYMBOL_SD_CARD " Dateien über Hotspot", onFiles, (void *)1, 340);
    button(p, LV_SYMBOL_CALL " Handy klingeln lassen", onFindPhone, (void *)1, 340);
    button(p, "Klingeln stoppen", onFindPhone, nullptr, 340);

    p = page(tiles[T_SETTINGS], "Einstellungen");
    settingsList = lv_obj_create(p);
    lv_obj_remove_style_all(settingsList);
    lv_obj_set_size(settingsList, 362, 370);
    lv_obj_set_flex_flow(settingsList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(settingsList, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(settingsList, 10, 0);
    buildSettings();

    uiMessagesChanged();
    uiNavChanged();
    uiMusicChanged();
    lv_timer_create(tick, 100, nullptr);
}
