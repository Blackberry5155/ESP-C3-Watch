// Oberfläche. 410 x 502, abgerundete Ecken: Ränder freihalten.
#include <time.h>
#include <math.h>
#include <algorithm>
#include "ui_kit.h"

enum Tile { T_CLOCK, T_MESSAGES, T_AI, T_NAV, T_SPEED, T_MUSIC, T_TIMER, T_MORE, T_SETTINGS, T_APPS, T_TOOL, T_COUNT };
static const int CX = 205, CY = 251;

static lv_obj_t *tiles[T_COUNT], *lblTopBattery, *newDot;
static int current = T_CLOCK;
static lv_obj_t *stepsBar, *lblStatus, *lblTime, *lblSec, *lblDate, *lblWeather, *batteryArc, *lblBattery, *lblCount, *hands[5], *lblSteps, *stepsArc;
static lv_point_t handPts[5][2];
static lv_obj_t *speedValue, *speedUnit, *speedInfo, *settingsList;
static float speedMax = 0;
static void (*setBrightness)(int);
static const uint32_t CYAN = 0x22E6E0;
static lv_obj_t *titles[T_COUNT], *navArrow, *navHead, *navIcon, *navInfo, *navFind[2], *navMore;
static lv_obj_t *mapImg, *mapDot, *mapHeading, *mapCredit, *mapZoom[2];
static lv_point_t headingPts[2];
static lv_point_t arrowPts[8], headPts[3];
static lv_obj_t *msgList, *navDist, *navText, *navEta, *musicTrack, *musicArtist;
static lv_obj_t *swLabel, *wifiLabel;
lv_obj_t *overlay = nullptr;
static lv_obj_t *aiList, *aiQuestion, *aiAnswer;
static void (*setScreen)(bool);
static int forcedBrightness = -1;
static bool darkBattery = false;
static const Tool *tool = nullptr;                 // was gerade in tiles[T_TOOL] steht
static bool screenOn = true, swRunning = false;
static lv_timer_t *tickTimer;
static lv_obj_t *otaLabel = nullptr, *otaOverlay = nullptr;
static uint32_t swStart, swSum = 0;

uint32_t accentColor()                            // Farbe der Ringe auch in den Menüs, dort aber immer lesbar
{
    uint32_t c = settings.rings;
    int light = ((c >> 16) * 3 + (c >> 8 & 255) * 6 + (c & 255)) / 10;
    return light < 70 ? 0xC8C8CC : c;
}

static lv_obj_t *line(lv_obj_t *parent, lv_point_t *pts, int width, uint32_t color);

// ---------- Bausteine ----------
static void updateClock();
void setText(lv_obj_t *l, const char *text)            // nur bei Änderung neu zeichnen
{
    if (l && strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
}
// Linie nur so gross wie nötig anlegen, sonst zeichnet LVGL fast den ganzen Bildschirm neu
static void setLine(lv_obj_t *l, lv_point_t *store, const lv_point_t *abs, int n)
{
    lv_coord_t x = abs[0].x, y = abs[0].y;
    for (int i = 1; i < n; i++) { x = LV_MIN(x, abs[i].x); y = LV_MIN(y, abs[i].y); }
    int pad = lv_obj_get_style_line_width(l, 0) / 2 + 1;
    x -= pad; y -= pad;
    bool same = lv_obj_get_style_x(l, 0) == x && lv_obj_get_style_y(l, 0) == y && ((lv_line_t *)l)->point_num == n;
    for (int i = 0; i < n; i++) {
        lv_point_t p = { (lv_coord_t)(abs[i].x - x), (lv_coord_t)(abs[i].y - y) };
        same = same && store[i].x == p.x && store[i].y == p.y;
        store[i] = p;
    }
    if (same) return;                             // Stunden- und Minutenzeiger stehen meistens still
    lv_obj_set_pos(l, x, y);
    lv_line_set_points(l, store, n);
}
lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    return l;
}
lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user, int w, uint32_t color)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, w, 60);
    lv_obj_set_style_bg_color(b, lv_color_hex(color), 0);
    lv_obj_set_style_radius(b, 30, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    lv_obj_center(label(b, text));
    pressable(b);
    return b;
}
lv_obj_t *page(lv_obj_t *parent, const char *title)
{
    lv_obj_set_style_pad_hor(parent, 24, 0);
    lv_obj_set_style_pad_ver(parent, 36, 0);
    lv_obj_set_style_pad_row(parent, 14, 0);
    lv_obj_set_flex_flow(parent, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(parent, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(parent, title, &font_de_28, accentColor());
    return parent;
}
lv_obj_t *row(lv_obj_t *parent)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, 362, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    return r;
}
lv_obj_t *wrapped(lv_obj_t *parent, const char *text, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = label(parent, text, font, color);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_width(l, 350);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

// ---------- Überlagerungen (Nachricht, Antworten, Anruf, WLAN ...) ----------
static lv_obj_t *chatOverlay = nullptr, *messageOverlay = nullptr, *photoOverlay = nullptr;     // gleich overlay, wenn gerade das offen ist
static bool photoBack();
bool overlayLocked = false;                       // Wischen schliesst sie nicht (Anruf, Tastatur, Aufnahme, Update)

// Übergänge: Seiten und Überlagerungen wechseln sofort. Vor dem nächsten Bild schaut settle(), was vorher und was nachher
// zuoberst war, und zeigt den Weg dazwischen. So darf man in einem Ereignis mehrmals schliessen und öffnen.
static lv_obj_t *leaving = nullptr, *entering = nullptr;      // altes Vollbild (wird noch gelöscht), neues Vollbild
static int pageFrom = -1;                         // Seite, die vorher sichtbar war
static Way pageWay = STILL, enterWay = STILL, leaveWay = STILL, nextWay = STILL, cameBy = STILL;
static bool goingBack = false, lockedMove = false;
static lv_img_dsc_t oldPage;                      // Bild einer App, die beim Verlassen ihren Speicher freigibt
static lv_area_t growFrom;
static uint32_t growColor;
static lv_timer_t *settleTimer = nullptr;
static void updateCpu();
static void onlyCurrent();
bool uiMayMove() { return screenOn && !settings.saver; }
void uiBack() { goingBack = true; }

static MotionPose poseOf(Way way)
{
    const MotionPose full = { 0, 0, 410, 502, 60 };               // die Ecken des Displays sind ohnehin rund
    MotionPose p = full;
    switch (way) {
    case FROM_RIGHT: case TO_RIGHT: p.x = 410; break;
    case FROM_LEFT: p.x = -410; break;
    case FROM_TOP: case TO_TOP: p.y = -502; break;
    case FROM_BOTTOM: case TO_BOTTOM: p.y = 502; break;
    case GROW: p = { growFrom.x1, growFrom.y1, lv_area_get_width(&growFrom), lv_area_get_height(&growFrom), lv_area_get_width(&growFrom) / 2 }; break;
    default: break;
    }
    return p;
}
static void arrive()                              // Ende eines Übergangs, bei dem Neues über das Alte kommt
{
    if (entering) lv_obj_clear_flag(entering, LV_OBJ_FLAG_HIDDEN);
    if (leaving) lv_obj_del(leaving);
    entering = leaving = nullptr;
    lv_obj_clear_flag(tiles[current], LV_OBJ_FLAG_HIDDEN);
    onlyCurrent();
}
static void settle(lv_timer_t *)
{
    lv_timer_del(settleTimer);
    settleTimer = nullptr;
    const bool turned = pageFrom >= 0 && pageFrom != current;
    Way way = entering ? enterWay : turned && pageWay ? pageWay : leaving ? leaveWay : STILL;
    if (!uiMayMove() || (lockActive() && !lockedMove)) way = STILL;
    lv_img_dsc_t image = {};
    if (way != STILL) {
        setCpuFrequencyMhz(240);                                  // nicht erst beim nächsten Takt
        const bool out = way >= TO_RIGHT;
        const MotionPose full = poseOf(STILL);
        if (out) {
            const bool saved = !leaving && turned && pageFrom == T_TOOL && oldPage.data;
            lv_obj_t *old = leaving ? leaving : turned ? tiles[pageFrom] : nullptr;
            if (saved) { image = oldPage; oldPage = {}; }
            if (saved || (old && motionTake(old, image))) {
                arrive();
                motionStart(image, full, poseOf(way), 260, nullptr);
            } else arrive();
        } else if (motionTake(entering ? entering : tiles[current], image)) {
            if (entering) lv_obj_add_flag(entering, LV_OBJ_FLAG_HIDDEN);
            if (turned) {                                         // die alte Seite bleibt darunter stehen
                lv_obj_clear_flag(tiles[pageFrom], LV_OBJ_FLAG_HIDDEN);
                lv_obj_add_flag(tiles[current], LV_OBJ_FLAG_HIDDEN);
            }
            motionStart(image, poseOf(way), full, way == GROW ? 300 : 260, arrive, way == GROW ? (int)growColor : -1);
        } else arrive();
        updateCpu();
    } else arrive();
    if (oldPage.data) { free((void *)oldPage.data); oldPage = {}; }
    pageFrom = -1;
    pageWay = enterWay = leaveWay = nextWay = STILL;
    goingBack = lockedMove = false;
}
static void plan()
{
    motionFinish();                                               // ein laufender Übergang ist damit fertig
    if (!settleTimer) settleTimer = lv_timer_create(settle, 0, nullptr);      // neue Timer kommen vor dem Zeichnen dran
}
void uiEnter(lv_obj_t *full, Way way)
{
    plan();
    entering = full;
    enterWay = way;
    lockedMove = true;
}
void uiLeave(lv_obj_t *full, Way way, bool locked)
{
    plan();
    if (full == entering) entering = nullptr;
    if (leaving) { lv_obj_del_async(full); return; }              // war noch gar nie zu sehen
    leaving = full;
    leaveWay = way;
    lockedMove = lockedMove || locked;
}
void closeOverlay()
{
    overlayLocked = false;
    chatOverlay = messageOverlay = photoOverlay = nullptr;
    if (!overlay) return;
    lv_obj_t *old = overlay;
    overlay = nullptr;
    uiLeave(old, nextWay ? nextWay : cameBy == FROM_RIGHT ? TO_RIGHT : TO_BOTTOM);
}
lv_obj_t *openOverlay(const char *title)
{
    closeOverlay();
    plan();
    overlay = lv_obj_create(lv_layer_top());
    lv_obj_set_size(overlay, 410, 502);
    lv_obj_set_style_bg_color(overlay, lv_color_black(), 0);
    lv_obj_set_style_border_width(overlay, 0, 0);
    lv_obj_set_style_radius(overlay, 96, 0);
    lv_obj_t *before = leaving && lv_obj_check_type(lv_obj_get_child(leaving, 0), &lv_label_class) ? lv_obj_get_child(leaving, 0) : nullptr;
    const bool same = before && !strcmp(lv_label_get_text(before), title);          // nur neu aufgebaut
    // Angetippt: von der Seite, wie eine Seite tiefer. Von selbst: von unten
    cameBy = nextWay == FROM_BOTTOM || !lv_indev_get_act() ? FROM_BOTTOM : FROM_RIGHT;
    entering = overlay;
    enterWay = same ? STILL : goingBack && leaving ? TO_RIGHT : cameBy;
    if (same && !leaving) enterWay = cameBy;
    nextWay = STILL;
    return page(overlay, title);
}
void onClose(lv_event_t *) { closeOverlay(); }

// ---------- Seiten: Zifferblatt, Apps und die einzelnen Apps ----------
static uint32_t mapSince = 0;                     // seit wann die Karte offen ist
static void onlyCurrent()
{
    for (int i = 0; i < T_COUNT; i++) if (i != current) lv_obj_add_flag(tiles[i], LV_OBJ_FLAG_HIDDEN);
}
static void showPage(int page, Way way = STILL)
{
    if (page == current) return;
    plan();
    int old = current;
    if (pageFrom < 0) pageFrom = old;
    pageWay = way;
    if (page == T_NAV && old != page) mapSince = millis();
    if (old == T_TOOL && way >= TO_RIGHT && !oldPage.data && uiMayMove() && !lockActive() && !leaving) motionTake(tiles[T_TOOL], oldPage);
    if (old == T_TOOL && tool && tool->close) tool->close();
    current = page;
    onlyCurrent();
    lv_obj_clear_flag(tiles[page], LV_OBJ_FLAG_HIDDEN);
    if (page == T_CLOCK) updateClock();
}
static void clearPage(lv_obj_t *t)
{
    lv_obj_clean(t);
    lv_obj_remove_style_all(t);
    lv_obj_set_size(t, 410, 502);
    lv_obj_set_style_bg_color(t, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_add_flag(t, LV_OBJ_FLAG_SCROLLABLE);
}
static void openTool(const Tool *t, Way way = FROM_RIGHT)
{
    if (current == T_TOOL) return;
    tool = t;
    clearPage(tiles[T_TOOL]);
    tool->open(tiles[T_TOOL]);
    showPage(T_TOOL, way);
}
static bool toolVisible() { return current == T_TOOL && tool; }
void uiToolChanged() { if (toolVisible() && tool->changed) tool->changed(); }
void uiRebuildTool()                              // Stelle in der Liste behalten
{
    lv_obj_t *t = tiles[T_TOOL];
    const lv_coord_t y = lv_obj_get_scroll_y(t);
    clearPage(t);
    tool->open(t);
    lv_obj_update_layout(t);
    lv_obj_scroll_to_y(t, y, LV_ANIM_OFF);
}
bool uiBrowserVisible() { return screenOn && toolVisible() && tool == &BROWSER_TOOL; }
void uiOpenApps() { showPage(T_APPS, TO_RIGHT); }
// Nach unten: Zifferblatt. Vom Zifferblatt zur Seite: Apps. In einer App nach rechts: zurück
static void onGesture(lv_event_t *)
{
    lv_indev_t *touch = lv_indev_get_act();
    lv_dir_t dir = lv_indev_get_gesture_dir(touch);
    bool side = dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT;
    lv_obj_t *pressed = lv_indev_get_obj_act();
    if (alarmRinging() || lockActive() || zoomPinched()) return;
    if (pressed && lv_obj_check_type(pressed, &lv_roller_class)) return;
    if (side && pressed && lv_obj_check_type(pressed, &lv_slider_class)) return;     // Regler schieben ist kein Zurückwischen
    if (!overlay && toolVisible() && tool->swipe && tool->swipe(dir)) { lv_indev_wait_release(touch); return; }
    if (overlay) {
        if (overlayLocked || (dir != LV_DIR_BOTTOM && dir != LV_DIR_RIGHT)) return;
        if (dir == LV_DIR_RIGHT && (zoomClose() || photoBack())) { lv_indev_wait_release(touch); return; }
        nextWay = dir == LV_DIR_RIGHT ? TO_RIGHT : TO_BOTTOM;
        closeOverlay();
        if (dir == LV_DIR_BOTTOM) showPage(T_CLOCK, FROM_TOP);
    } else if (dir == LV_DIR_BOTTOM && current != T_CLOCK) showPage(T_CLOCK, FROM_TOP);
    else if (side && current == T_CLOCK) showPage(T_APPS, dir == LV_DIR_LEFT ? FROM_RIGHT : FROM_LEFT);
    else if (dir == LV_DIR_RIGHT) showPage(current == T_APPS ? T_CLOCK : T_APPS, TO_RIGHT);
    else if (dir != LV_DIR_LEFT) return;
    lv_indev_wait_release(touch);                                  // Taste unter dem Finger nicht auslösen
}
// Liste ganz oben: Wischen nach unten nicht als Scrollen behandeln, sonst käme die Geste nie an
static void updateCpu();
static void onTouch(lv_indev_drv_t *, uint8_t event)
{
    if (event != LV_EVENT_PRESSED) return;
    updateCpu();                                  // sofort, nicht erst beim nächsten Takt
    for (lv_obj_t *o = lv_indev_get_obj_act(); o; o = lv_obj_get_parent(o))
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE)) lv_obj_set_scroll_dir(o, lv_obj_get_scroll_top(o) > 0 ? LV_DIR_VER : LV_DIR_BOTTOM);
}

void uiWake() { lv_disp_trig_activity(nullptr); }

void uiAlert(const String &title, const String &text)
{
    if (lockActive()) return;                     // verdeckt nur das Zifferblatt
    nextWay = FROM_BOTTOM;
    lv_obj_t *o = openOverlay(title.c_str());
    wrapped(o, text.c_str());
    button(o, "OK", onClose);
    uiWake();
}

// ---------- Tastatur ----------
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
    if (!strcmp(key, LV_SYMBOL_OK) || !strcmp(key, LV_SYMBOL_CLOSE)) lv_indev_wait_release(lv_indev_get_act());   // trifft sonst die Taste darunter
    if (!strcmp(key, "ABC")) lv_btnmatrix_set_map(kb, KB_UPPER);
    else if (!strcmp(key, "abc")) lv_btnmatrix_set_map(kb, KB_LOWER);
    else if (!strcmp(key, "1#")) lv_btnmatrix_set_map(kb, KB_SIGNS);
    else if (!strcmp(key, LV_SYMBOL_BACKSPACE)) lv_textarea_del_char(ta);
    else if (!strcmp(key, LV_SYMBOL_CLOSE)) closeOverlay();
    else if (!strcmp(key, LV_SYMBOL_OK)) { String t = lv_textarea_get_text(ta); closeOverlay(); textDone(t); }
    else lv_textarea_add_text(ta, key);
}
void askText(const char *title, TextDone done, const char *initial)
{
    textDone = done;
    nextWay = FROM_BOTTOM;
    lv_obj_t *o = openOverlay(title);
    overlayLocked = true;
    lv_obj_set_style_pad_hor(o, 4, 0);
    lv_obj_t *ta = lv_textarea_create(o);
    lv_obj_set_size(ta, 360, 120);
    lv_obj_set_style_text_font(ta, &font_de_20, 0);
    lv_textarea_set_text(ta, initial);
    lv_obj_t *kb = lv_btnmatrix_create(o);
    lv_btnmatrix_set_map(kb, KB_LOWER);
    lv_obj_set_size(kb, 400, 250);
    lv_obj_set_style_text_font(kb, &font_de_20, 0);
    lv_obj_set_style_pad_all(kb, 2, 0);
    lv_obj_set_style_pad_gap(kb, 3, 0);
    lv_obj_add_event_cb(kb, onKey, LV_EVENT_VALUE_CHANGED, ta);
}

// ---------- Nachrichten ----------
static uint32_t openId, openChat = 0;                       // openChat: Chat.uid oder 0
static const char *APP_NAMES[APP_COUNT] = { "WhatsApp", "Signal" };
static const uint32_t APP_COLORS[APP_COUNT] = { 0x1E7F3C, 0x2C5FD0 };
static void showChat(uint32_t uid);
static Chat *findChat(uint32_t uid)
{
    for (Chat &c : state.chats) if (c.uid == uid) return &c;
    return nullptr;
}
static Chat *findChatById(uint32_t id)
{
    for (Chat &c : state.chats) if (c.id == id) return &c;
    return nullptr;
}
bool phoneReady()
{
    if (!bleConnected()) uiAlert("Nicht möglich", "Kein Handy verbunden.");
    else if (!state.phoneApp) uiAlert("App fehlt", "Am Handy die SmartWatch-App öffnen und die Uhr dort verbinden. Mit Gadgetbridge geht das nicht.");
    else return true;
    return false;
}
static void sendReply(const String &text)
{
    if (!text.length()) return;
    if (openChat) {
        if (!phoneReady()) return;
        chatSend(openChat, text);
        uiMessagesChanged();
        uiBack();
        showChat(openChat);
        return;
    }
    if (!bleConnected()) { uiAlert("Nicht gesendet", "Kein Handy verbunden."); return; }
    bleSend("{\"t\":\"notify\",\"n\":\"REPLY\",\"id\":" + String(openId) + ",\"msg\":" + jsonQuote(text) + "}");
    uiAlert("An Handy übergeben", text);
}
static void onQuickReply(lv_event_t *e) { sendReply((const char *)lv_event_get_user_data(e)); }
static void onTypeReply(lv_event_t *) { askText(openChat ? "Nachricht" : "Antwort", sendReply); }
static void onSpeakReply(lv_event_t *);
static void onReplyMenu(lv_event_t *)
{
    lv_obj_t *o = openOverlay(openChat ? "Schreiben" : "Antworten");
    button(o, "Sprechen", onSpeakReply, nullptr, 320, 0x1E7F3C);
    static std::vector<String> shown;                  // das Handy darf die Liste ändern, während sie offen ist
    shown = settings.replies;
    for (String &r : shown) {
        lv_obj_t *l = lv_obj_get_child(button(o, r.c_str(), onQuickReply, (void *)r.c_str(), 320), 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 280, 26);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(l);
    }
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
// ---------- WhatsApp und Signal ----------
static void onChatOpen(lv_event_t *e) { showChat((uint32_t)(uintptr_t)lv_event_get_user_data(e)); }
lv_obj_t *entry(lv_obj_t *parent, const String &title, const String &text, bool unread, uint32_t color, lv_event_cb_t cb, uint32_t user)
{
    lv_obj_t *b = lv_btn_create(parent);
    lv_obj_set_size(b, 350, 84);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1F), 0);
    lv_obj_set_style_radius(b, 22, 0);
    lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_width(b, 5, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(color), 0);
    pressable(b, 5);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, (void *)(uintptr_t)user);
    lv_obj_t *t = label(b, title.c_str());
    lv_obj_t *s = label(b, text.c_str(), &font_de_20, 0x999999);
    for (lv_obj_t *l : { t, s }) { lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_size(l, unread && l == t ? 285 : 310, 24); }
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    if (unread) lv_obj_align(box(b, 14, 14, 7, 0x2F9BFF, 0, 0), LV_ALIGN_TOP_RIGHT, 0, 5);
    return b;
}
static void onPhoto(lv_event_t *e)
{
    lv_obj_t *o = openOverlay("Foto");
    photoOverlay = overlay;
    photoShow(o, (uint32_t)(uintptr_t)lv_event_get_user_data(e));
    button(o, "Zurück", [](lv_event_t *) { photoBack(); }, nullptr, 320);
}
static void photoButtons(lv_obj_t *parent, const std::vector<uint32_t> &photos, int w)
{
    for (size_t i = 0; i < photos.size(); i++)
        button(parent, (LV_SYMBOL_IMAGE + String(photos.size() > 1 ? " Foto " + String((int)i + 1) : String(" Foto")) + " ansehen").c_str(),
               onPhoto, (void *)(uintptr_t)photos[i], w, 0x1F5FAF);
}
static void showChat(uint32_t uid)
{
    Chat *c = findChat(uid);
    if (!c) { closeOverlay(); return; }
    openChat = uid;
    openId = c->id;
    lv_obj_t *o = openOverlay(c->name.c_str());
    chatOverlay = overlay;
    lv_obj_t *title = lv_obj_get_child(o, 0);
    lv_label_set_long_mode(title, LV_LABEL_LONG_DOT);
    lv_obj_set_size(title, 270, 34);
    lv_obj_set_style_text_align(title, LV_TEXT_ALIGN_CENTER, 0);

    lv_obj_t *list = lv_obj_create(o);
    lv_obj_remove_style_all(list);
    lv_obj_set_size(list, 362, 290);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_t *last = nullptr;
    for (const ChatLine &m : c->lines) {
        lv_obj_t *line = lv_obj_create(list);                    // ganze Breite, Blase links oder rechts
        lv_obj_remove_style_all(line);
        lv_obj_set_size(line, 356, LV_SIZE_CONTENT);
        lv_obj_t *b = lv_obj_create(line);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, 296, LV_SIZE_CONTENT);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(m.mine ? APP_COLORS[c->app] : 0x26262A), 0);
        lv_obj_set_style_radius(b, 18, 0);
        lv_obj_set_style_pad_all(b, 12, 0);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_align(b, m.mine ? LV_ALIGN_TOP_RIGHT : LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *t = label(b, m.text.c_str());
        lv_label_set_long_mode(t, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(t, 272);
        photoButtons(b, m.photos, 272);
        char when[8];
        struct tm tmv;
        localtime_r(&m.at, &tmv);
        strftime(when, sizeof(when), "%H:%M", &tmv);
        lv_obj_t *note = label(b, (String(when) + (m.note.length() ? "  " + m.note : String())).c_str(), &font_de_20, 0xCCCCCC);
        lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
        lv_obj_set_width(note, 272);
        last = line;
    }
    if (!last) wrapped(list, "Noch keine Nachrichten auf der Uhr.", &font_de_20, 0x999999);
    lv_obj_t *r = row(o);
    button(r, "Schreiben", onReplyMenu, nullptr, 150, 0x1F5FAF);
    button(r, "Zurück", onClose, nullptr, 150);
    lv_obj_update_layout(o);
    if (last) lv_obj_scroll_to_view(last, LV_ANIM_OFF);
    bool fresh = c->unread;
    c->unread = 0;
    for (Message &m : state.messages) if (m.id == c->id && m.unread) { m.unread = false; fresh = true; }
    if (fresh) uiMessagesChanged();
}
static void showMessage(const Message &m)
{
    if (Chat *c = m.chat ? findChatById(m.id) : nullptr) { showChat(c->uid); return; }
    for (Message &x : state.messages) if (x.id == m.id && x.unread) { x.unread = false; uiMessagesChanged(); }
    openChat = 0;
    openId = m.id;
    lv_obj_t *o = openOverlay(m.src.length() ? m.src.c_str() : "Nachricht");
    wrapped(o, m.title.c_str(), &font_de_28);
    wrapped(o, m.body.c_str());
    messageOverlay = overlay;
    photoButtons(o, m.photos, 320);
    button(o, "Antworten", onReplyMenu, nullptr, 320, 0x1F5FAF);
    button(o, "Auf Handy löschen", onDismiss, nullptr, 320, 0x6B1F1F);
    button(o, "Schliessen", onClose, nullptr, 320);
}
static void onOpenMessage(lv_event_t *e)
{
    uint32_t id = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    for (const Message &m : state.messages) if (m.id == id) { showMessage(m); return; }
    closeOverlay();                                               // inzwischen am Handy gelöscht
}
static void onOthers(lv_event_t *)                               // Mitteilungen von allen anderen Apps
{
    lv_obj_t *o = openOverlay("Mitteilungen");
    for (const Message &m : state.messages)
        if (!m.chat) entry(o, m.src + ": " + m.title, m.body, m.unread, accentColor(), onOpenMessage, m.id);
    button(o, "Zurück", onClose, nullptr, 320);
}
// ---------- Alle Kontakte: erst der Buchstabe, dann der Name ----------
static void onLetters(lv_event_t *);
static void onLetter(lv_event_t *e)
{
    char letter = (char)(intptr_t)lv_event_get_user_data(e);
    char title[2] = { letter, 0 };
    std::vector<const Chat *> found;
    for (const Chat &c : state.chats) if (nameLetter(c.name) == letter) found.push_back(&c);
    std::sort(found.begin(), found.end(), [](const Chat *a, const Chat *b) { return strcasecmp(a->name.c_str(), b->name.c_str()) < 0; });
    lv_obj_t *o = openOverlay(title);
    for (const Chat *c : found) entry(o, c->name, APP_NAMES[c->app], c->unread, APP_COLORS[c->app], onChatOpen, c->uid);
    button(o, "Zurück", onLetters, nullptr, 320);
}
static void onLetters(lv_event_t *)
{
    if (overlay) uiBack();                                        // von einem Buchstaben zurück
    bool used[128] = {};
    for (const Chat &c : state.chats) used[(int)nameLetter(c.name)] = true;
    lv_obj_t *o = openOverlay("Alle Kontakte");
    lv_obj_t *grid = lv_obj_create(o);
    lv_obj_remove_style_all(grid);
    lv_obj_set_size(grid, 350, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_gap(grid, 10, 0);
    for (const char *l = "ABCDEFGHIJKLMNOPQRSTUVWXYZ#"; *l; l++) {
        char text[2] = { *l, 0 };
        if (used[(int)*l]) button(grid, text, onLetter, (void *)(intptr_t)*l, 60);
    }
    button(o, "Zurück", onClose, nullptr, 320);
}
void uiMessagesChanged()                                         // Liste: andere Apps, alle Kontakte (A bis Z), zuletzt aktive
{
    lv_coord_t scroll = lv_obj_get_scroll_y(msgList);
    lv_obj_clean(msgList);
    int others = 0;
    bool unread = false;
    String last;
    for (const Message &m : state.messages) {
        if (m.chat) continue;
        if (!others++) last = m.src + ": " + m.title;
        unread = unread || m.unread;
    }
    if (others) entry(msgList, "Mitteilungen (" + String(others) + ")", last, unread, accentColor(), onOthers, 0);
    if (!state.chats.empty()) button(msgList, "Alle Kontakte", onLetters, nullptr, 350, 0x1F5FAF);
    size_t shown = 0;
    for (const Chat &c : state.chats) {
        if (c.lines.empty() && ++shown > 40) break;               // der Rest steht unter "Alle Kontakte"
        entry(msgList, c.name, c.lines.empty() ? String(APP_NAMES[c.app]) : (c.lines.back().mine ? "Du: " : "") + c.lines.back().text,
              c.unread, APP_COLORS[c.app], onChatOpen, c.uid);
    }
    if (state.chats.empty())
        wrapped(msgList, "Noch keine Kontakte. Sie kommen von der SmartWatch-App am Handy, sobald sie verbunden ist.", &font_de_20, 0x888888);
    lv_obj_update_layout(msgList);
    lv_obj_scroll_to_y(msgList, scroll, LV_ANIM_OFF);
}
void uiChatChanged(uint32_t uid) { if (overlay && overlay == chatOverlay && openChat == uid) showChat(uid); }
static bool photoBack()                                          // vom Foto zurück zu seiner Nachricht
{
    if (!overlay || overlay != photoOverlay) return false;
    uiBack();
    if (openChat) { showChat(openChat); return true; }
    for (const Message &m : state.messages) if (m.id == openId) { showMessage(m); return true; }
    closeOverlay();                                               // inzwischen am Handy gelöscht
    return true;
}
void uiPhotoAdded(uint32_t id)
{
    if (!overlay) return;
    if (overlay == chatOverlay) return showChat(openChat);
    if (overlay == messageOverlay && openId == id && !openChat)
        for (const Message &m : state.messages) if (m.id == id) return showMessage(m);
}
void uiNewMessage()
{
    vibrate(VIB_MESSAGE);
    if (lockActive()) return lockNews();          // nur der Hinweis, ohne Name und Text
    // Ist genau dieser Chat offen, die neue Nachricht dort anzeigen, auch ohne „Nachrichten anzeigen“
    if (overlay && overlay == chatOverlay && !state.messages.empty()) {
        Chat *c = findChatById(state.messages.front().id);
        if (c && c->uid == openChat) { uiWake(); showChat(openChat); return; }
    }
    if (!settings.popup) return;
    uiWake();
    // Eine geöffnete Tastatur oder ein Anruf wird nicht überschrieben
    if (!overlay && !state.messages.empty()) showMessage(state.messages.front());
}

void uiShowClock() { closeOverlay(); showPage(T_CLOCK); updateClock(); }
void uiShowNav() { closeOverlay(); showPage(T_NAV, FROM_BOTTOM); }
void uiShowMessages() { closeOverlay(); showPage(T_MESSAGES, FROM_BOTTOM); }

void uiGoalReached()
{
    vibrate(VIB_ALARM);
    if (!overlay) uiAlert("Tagesziel erreicht!", "Du bist heute " + String(settings.goal) + " Schritte gegangen.");
}

// ---------- Anrufe ----------
static lv_obj_t *callOverlay = nullptr;
static bool ringing = false, screenWanted = false;
void uiWantScreen() { screenWanted = true; }
bool uiRinging() { return ringing; }
bool uiOnClock() { return current == T_CLOCK; }
bool uiInCall() { return ringing || (overlay && overlay == callOverlay); }
static void onCall(lv_event_t *e)
{
    vibrate(VIB_STOP);
    ringing = false;
    const char *action = (const char *)lv_event_get_user_data(e);
    bleSend(String("{\"t\":\"call\",\"n\":\"") + action + "\"}");
    closeOverlay();
}
void uiCall(const String &cmd, const String &who)
{
    static String ringingWho;
    bool was = ringing;
    ringing = cmd == "incoming";
    if (ringing && was && who == ringingWho) return;        // nach dem Verbinden meldet das Handy den Anruf noch einmal
    ringingWho = who;
    if (cmd == "incoming" || cmd == "outgoing") { playerPause(true); recorderStop(); }       // kein Gespräch mitschneiden
    if (ringing) { vibrate(VIB_CALL); screenWanted = true; }   // nur ein Anruf schaltet das Display ein
    else if (was) vibrate(VIB_STOP);
    if (cmd == "incoming" || cmd == "outgoing") {
        lv_obj_t *o = openOverlay(cmd == "incoming" ? "Anruf" : "Ruft an...");
        callOverlay = overlay;
        overlayLocked = true;
        lv_obj_t *phone = box(o, 76, 76, 38, 0x1E7F3C, 0, 0);
        lv_obj_center(label(phone, LV_SYMBOL_CALL, &font_de_28));
        wrapped(o, who.c_str(), &font_de_28);
        if (cmd == "incoming") button(o, "Annehmen", onCall, (void *)"ACCEPT", 320, 0x1E7F3C);
        button(o, cmd == "incoming" ? "Ablehnen" : "Auflegen", onCall,
               (void *)(cmd == "incoming" ? "REJECT" : "END"), 320, 0xA32626);
        if (cmd == "incoming") pulse(phone, 0x3BD16F, 40);
        uiWake();
    } else if (overlay && overlay == callOverlay) {
        closeOverlay();
    }
}

// ---------- Navigation, Musik, Wetter ----------
static void drawArrow(const String &action)
{
    // Linienzug im Feld 140 x 130, letzter Punkt ist die Pfeilspitze
    struct Shape { const char *name; int n; lv_point_t p[7]; };
    static const Shape SHAPES[] = {
        { "continue",     2, {{70,125},{70,10}} },
        { "left",         3, {{100,125},{100,45},{15,45}} },
        { "right",        3, {{40,125},{40,45},{125,45}} },
        { "left_slight",  3, {{90,125},{90,75},{35,20}} },
        { "right_slight", 3, {{50,125},{50,75},{105,20}} },
        { "keep_left",    3, {{90,125},{90,75},{35,20}} },
        { "keep_right",   3, {{50,125},{50,75},{105,20}} },
        { "left_sharp",   3, {{95,125},{95,30},{30,95}} },
        { "right_sharp",  3, {{45,125},{45,30},{110,95}} },
        { "uturn_left",   4, {{105,125},{105,25},{35,25},{35,105}} },
        { "uturn_right",  4, {{35,125},{35,25},{105,25},{105,105}} },
        { "roundabout",   7, {{78,125},{78,102},{114,76},{112,34},{72,14},{32,34},{28,82}} },
        { "arrive",       4, {{45,125},{45,15},{115,42},{45,70}} },          // Fahne
    };
    const Shape *s = &SHAPES[0];
    for (const Shape &x : SHAPES) if (action == x.name) s = &x;
    lv_point_t abs[7];
    for (int i = 0; i < s->n; i++) abs[i] = { (lv_coord_t)(36 + s->p[i].x * 0.55f), (lv_coord_t)(52 + s->p[i].y * 0.55f) };
    setLine(navArrow, arrowPts, abs, s->n);
    lv_point_t tip = abs[s->n - 1], from = abs[s->n - 2];
    float a = atan2f(tip.y - from.y, tip.x - from.x);
    lv_point_t head[3] = {
        { (lv_coord_t)(tip.x - 20 * cosf(a - 0.75f)), (lv_coord_t)(tip.y - 20 * sinf(a - 0.75f)) }, tip,
        { (lv_coord_t)(tip.x - 20 * cosf(a + 0.75f)), (lv_coord_t)(tip.y - 20 * sinf(a + 0.75f)) } };
    if (action == "arrive") head[0] = head[2] = tip;
    setLine(navHead, headPts, head, 3);
}
void uiNavChanged()
{
    bool active = state.navText.length() || state.navDistance.length() || state.navAction.length();
    for (lv_obj_t *o : { navArrow, navHead }) {
        if (active && !state.hasNavIcon) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    static lv_img_dsc_t icon = {};
    icon.header.cf = LV_IMG_CF_ALPHA_1BIT;
    icon.header.w = icon.header.h = NAV_ICON;
    icon.data_size = sizeof(state.navIcon);
    icon.data = state.navIcon;
    if (active && state.hasNavIcon) {
        lv_img_cache_invalidate_src(&icon);
        lv_img_set_src(navIcon, &icon);
        lv_obj_invalidate(navIcon);
        lv_obj_clear_flag(navIcon, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(navIcon, LV_OBJ_FLAG_HIDDEN);
    if (active) drawArrow(state.navAction);
    lv_label_set_text(navDist, active ? state.navDistance.c_str() : "");
    lv_label_set_text(navText, active ? state.navText.c_str() : "");
    lv_label_set_text(navEta, state.navEta.length() ? ((state.navAction == "arrive" && !state.navDistance.length() ? "" : "Ankunft ") + state.navEta).c_str() : "");
    if (state.navEta.length()) lv_obj_clear_flag(navEta, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(navEta, LV_OBJ_FLAG_HIDDEN);
    static bool wasActive = false;
    static String lastText;
    if (active && !wasActive && !lockActive()) showPage(T_NAV, FROM_BOTTOM);
    for (lv_obj_t *o : navFind) if (active) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    if (active && state.navOwn) lv_obj_clear_flag(navMore, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(navMore, LV_OBJ_FLAG_HIDDEN);
    if (active && (!wasActive || (state.navOwn ? state.navBuzz : state.navText != lastText))) { uiWake(); vibrate(VIB_SHORT); }
    lastText = state.navText;
    wasActive = active;
}
bool uiMapVisible() { return screenOn && current == T_NAV; }
void uiMapChanged()                               // Karte, Positionspunkt und Hinweistext
{
    bool map = mapShown() && state.hasPos, heading = map && state.course >= 0;
    for (lv_obj_t *o : { mapImg, mapDot, mapCredit, mapZoom[0], mapZoom[1] }) {
        if (map) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    if (heading) {
        float a = state.course * (float)M_PI / 180;
        lv_point_t p[2] = { { MAP_W / 2, MAP_Y + MAP_H / 2 },
            { (lv_coord_t)(MAP_W / 2 + 34 * sinf(a)), (lv_coord_t)(MAP_Y + MAP_H / 2 - 34 * cosf(a)) } };
        setLine(mapHeading, headingPts, p, 2);
        lv_obj_clear_flag(mapHeading, LV_OBJ_FLAG_HIDDEN);
    } else lv_obj_add_flag(mapHeading, LV_OBJ_FLAG_HIDDEN);
    bool fresh = state.posAt && millis() - state.posAt < 10000;
    lv_obj_set_style_bg_color(mapDot, lv_color_hex(fresh ? 0x1A73E8 : 0x777777), 0);     // grau = Position veraltet

    if (map) { lv_obj_add_flag(navInfo, LV_OBJ_FLAG_HIDDEN); return; }
    lv_obj_clear_flag(navInfo, LV_OBJ_FLAG_HIDDEN);
    String d = !bleConnected() ? "Kein Handy verbunden"
             : !state.hasPos ? "Karte: warte auf GPS vom Handy..."
             : mapLoading() ? "Karte wird geladen..."
             : !netConnected() && settings.wifi && !settings.saver && millis() - mapSince < 15000 ? "WLAN verbindet sich..."
             : !netConnected() ? "Für die Karte braucht die Uhr WLAN, zum Beispiel den Hotspot vom Handy."
             : "Karte nicht erreichbar, neuer Versuch folgt.";
    if (bleConnected() && state.lastAt) d += "\n\nZuletzt: " + state.lastType + " vor " + String((millis() - state.lastAt) / 1000) + " s";
    setText(navInfo, d.c_str());
}
static void onZoom(lv_event_t *e)
{
    state.mapZoom = constrain(state.mapZoom + (int)(intptr_t)lv_event_get_user_data(e), 12, 18);
}
// Seite Musik: steuert das Handy, oder den Lautsprecher der Uhr, solange dort etwas spielt
static lv_obj_t *musicBar, *musicVolume, *musicEnd;
static bool onWatch = false;                      // die Seite zeigt gerade die Musik der Uhr
void uiMusicChanged()
{
    if (onWatch) return;
    setText(musicTrack, state.track.length() ? state.track.c_str() : "Titel erscheint beim nächsten Titelwechsel");
    setText(musicArtist, state.artist.c_str());
}
static void updateMusic()                         // aus tick()
{
    const String error = playerError();
    if (error.length() && !ringing) uiAlert("Musik", error);
    if (onWatch != playerActive()) {
        onWatch = !onWatch;
        for (lv_obj_t *o : { musicBar, musicVolume, musicEnd })
            if (onWatch) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        uiMusicChanged();
    }
    if (!onWatch || !screenOn || current != T_MUSIC) return;
    setText(musicTrack, playerTitle().c_str());
    char text[48];
    snprintf(text, sizeof(text), "%s%d:%02d", playerPlaying() ? "Lautsprecher der Uhr, " : "Pause, ", playerSeconds() / 60, playerSeconds() % 60);
    setText(musicArtist, text);
    glide(musicBar, playerPercent());
    snprintf(text, sizeof(text), "Lautstärke %d %%", settings.volume);
    setText(musicVolume, text);
}
void uiOpenMusic(Way way) { closeOverlay(); showPage(T_MUSIC, way); }
void uiVolume(int by) { settings.volume = constrain(settings.volume + by, 0, 100); uiOwnSettingChanged(); }
static void onSongs(lv_event_t *) { openTool(&SONGS_TOOL); }
void uiWeatherChanged() { setText(lblWeather, state.weather.c_str()); uiToolChanged(); }
static void onMusic(lv_event_t *e)
{
    const char *n = (const char *)lv_event_get_user_data(e);
    if (playerActive()) {
        if (!strcmp(n, "playpause")) playerPause(playerPlaying());
        else if (!strcmp(n, "next")) playerSkip(1);
        else if (!strcmp(n, "previous")) playerSkip(-1);
        else uiVolume(strcmp(n, "volumeup") ? -10 : 10);
        return;
    }
    if (!bleConnected()) { onSongs(nullptr); return; }              // ohne Handy bleibt die Musik auf der Karte
    bleSend(String("{\"t\":\"music\",\"n\":\"") + n + "\"}");
}

// ---------- Stoppuhr ----------
static void onStopwatch(lv_event_t *)
{
    if (swRunning) swSum += millis() - swStart; else swStart = millis();
    swRunning = !swRunning;
}
static void onStopwatchReset(lv_event_t *) { swRunning = false; swSum = 0; }

// ---------- WLAN, Dateien, Handy suchen ----------
static String chosenSsid;
static std::vector<String> networks;
static lv_timer_t *scanTimer = nullptr;
static lv_timer_t *connectTimer = nullptr, *filesTimer = nullptr;
static uint32_t wifiUsedAt = 0;                   // 0 = gerade nicht nötig
static lv_obj_t *scanOverlay;
static int connectTicks;
static void wifiFor(bool now);
static void onConnectPoll(lv_timer_t *t)
{
    connectTicks++;
    bool ok = connectTicks > 3 && netConnected();
    if (!ok && connectTicks < 40) return;                   // höchstens 20 s warten
    lv_timer_del(t);
    connectTimer = nullptr;
    if (ok) uiAlert("WLAN verbunden", netStatus());
    else uiAlert("WLAN nicht verbunden", "Passwort prüfen. Die Uhr kann nur 2,4-GHz-Netze.");
}
static void connectWith(const String &pass)
{
    wifiFor(true);
    netConnect(chosenSsid, pass);
    uiAlert("WLAN", "Verbinde mit " + chosenSsid);
    connectTicks = 0;
    if (!connectTimer) connectTimer = lv_timer_create(onConnectPoll, 500, nullptr);
}
static void onNetwork(lv_event_t *e)
{
    size_t i = (size_t)lv_event_get_user_data(e);
    if (i >= networks.size()) return;
    chosenSsid = networks[i];
    askText("WLAN-Passwort", connectWith);
}
static void onScanPoll(lv_timer_t *t)
{
    int n = scanOverlay && overlay == scanOverlay ? netScanResult(networks) : 0;
    if (n < 0) return;
    if (scanOverlay && overlay == scanOverlay) {
        if (n == 0) wrapped(overlay, "Keine Netzwerke gefunden.");
        for (size_t i = 0; i < networks.size(); i++) button(overlay, networks[i].c_str(), onNetwork, (void *)i, 340);
    }
    lv_timer_del(t);
    scanTimer = nullptr;
}
static void settingsChanged(bool rebuild, bool report = true);
bool uiWifiOff()
{
    if (settings.saver) {
        uiAlert("WLAN ist aus", "Zuerst in den Einstellungen den Energiesparmodus ausschalten.");
        return true;
    }
    if (!settings.wifi) { settings.wifi = true; settingsChanged(true); }   // wer WLAN öffnet, will es auch an haben
    return false;
}
static void onWifi(lv_event_t *)
{
    if (uiWifiOff()) return;
    lv_obj_t *o = openOverlay("WLAN wählen");
    scanOverlay = overlay;
    wifiUsedAt = 0;                                         // danach neu verbinden: Die Suche trennt
    button(o, "Zurück", onClose, nullptr, 340);
    netScan();
    if (!scanTimer) scanTimer = lv_timer_create(onScanPoll, 500, nullptr);
}
void uiChooseWifi() { onWifi(nullptr); }
static void onFilesStop(lv_event_t *) { filesStop(); closeOverlay(); }
static lv_obj_t *filesInfo = nullptr;               // null, sobald der Hinweis geschlossen ist
static int filesTicks;
static void onFilesPoll(lv_timer_t *t)                      // WLAN geht erst jetzt an: auf die Verbindung warten
{
    if (filesInfo && !netConnected() && ++filesTicks < 30) return;                // höchstens 15 s
    lv_timer_del(t);
    filesTimer = nullptr;
    if (filesInfo) lv_label_set_text(filesInfo, filesStart(false).c_str());
}
static void onFiles(lv_event_t *e)
{
    if (uiWifiOff()) return;
    const bool hotspot = lv_event_get_user_data(e) != nullptr;
    wifiFor(true);
    const bool wait = !hotspot && !netConnected();
    String info = wait ? "Verbinde mit dem WLAN ..." : filesStart(hotspot);
    lv_obj_t *o = openOverlay("Dateien");
    filesInfo = wrapped(o, info.c_str());
    lv_obj_add_event_cb(filesInfo, [](lv_event_t *e) { if (lv_event_get_target(e) == filesInfo) filesInfo = nullptr; }, LV_EVENT_DELETE, nullptr);
    button(o, "Beenden", onFilesStop, nullptr, 320, 0x6B1F1F);
    filesTicks = 0;
    if (wait && !filesTimer) filesTimer = lv_timer_create(onFilesPoll, 500, nullptr);
}
static void onFindPhone(lv_event_t *e)
{
    bool on = lv_event_get_user_data(e) != nullptr;
    bleSend(String("{\"t\":\"findPhone\",\"n\":") + (on ? "true" : "false") + "}");
}

// ---------- Gemini und gesprochene Antworten ----------
static lv_obj_t *recOverlay = nullptr, *recTime, *recBar, *recButton;
static String spoken;
static void showAi(const char *question, const char *answer, uint32_t color = 0xFFFFFF)
{
    lv_label_set_text(aiQuestion, question);
    lv_label_set_text(aiAnswer, answer);
    lv_obj_set_style_text_color(aiAnswer, lv_color_hex(color), 0);
    lv_obj_scroll_to_y(aiList, 0, LV_ANIM_OFF);
}
static const char *AI_HELP = "Frag etwas: sprechen oder tippen.\n\nDie Frage geht an die Gemini-App am Handy. Das Handy muss dafür entsperrt sein.";
static bool aiReady()
{
    if (!phoneReady()) return false;
    if (aiPhase() != AI_IDLE) { uiAlert("Bitte warten", "Die letzte Anfrage läuft noch."); return false; }
    return true;
}
static void onRecDone(lv_event_t *) { aiFinish(); }
static void openRecorder(AiKind kind)
{
    if (!aiReady()) return;
    if (!aiStartVoice(kind)) { uiAlert("Fehler", recorderActive() ? "In der App Mikrofon läuft eine Aufnahme. Stoppe sie zuerst." : "Aufnahme nicht möglich."); return; }
    lv_obj_t *o = openOverlay(kind == AI_ASK ? "Frage sprechen" : "Nachricht sprechen");
    recOverlay = overlay;
    overlayLocked = true;
    recTime = wrapped(o, "Jetzt sprechen", &font_de_28, CYAN);
    recBar = lv_bar_create(o);
    lv_obj_set_size(recBar, 300, 24);
    lv_bar_set_range(recBar, 0, 100);
    lv_obj_set_style_bg_color(recBar, lv_color_hex(accentColor()), LV_PART_INDICATOR);
    recButton = button(o, "Fertig", onRecDone, nullptr, 320, 0x1E7F3C);
    lv_obj_set_height(recButton, 90);
    button(o, "Abbrechen", onClose, nullptr, 320, 0x6B1F1F);
}
static void onSpeakReply(lv_event_t *) { openRecorder(AI_REPLY); }
static void onSpeakAsk(lv_event_t *) { openRecorder(AI_ASK); }
static void askTyped(const String &question)
{
    if (!question.length()) return;
    if (aiStartText(question)) showAi(question.c_str(), "Frage geht ans Handy...", 0x999999);
    else uiAlert("Bitte warten", "Die letzte Anfrage läuft noch.");
}
static void onTypeAsk(lv_event_t *) { if (aiReady()) askText("Frage", askTyped); }
static void onAiNew(lv_event_t *)
{
    if (aiPhase() != AI_IDLE) return;
    aiForget();
    showAi("", AI_HELP, 0x999999);
}
static void onSpokenSend(lv_event_t *) { sendReply(spoken); }
static void onSpokenEdit(lv_event_t *) { askText("Nachricht", sendReply, spoken.c_str()); }
void uiAiNote(AiKind kind, const String &question, const String &text)      // Zwischenstand vom Handy
{
    bool open = recOverlay && overlay == recOverlay;
    if (kind == AI_ASK && question.length()) {                        // Frage verstanden: weiter auf der Gemini-Seite
        if (open) { recOverlay = nullptr; closeOverlay(); }
        showAi(question.c_str(), text.c_str(), 0x999999);
    } else if (open) setText(recTime, text.c_str());
    else if (kind == AI_ASK) lv_label_set_text(aiAnswer, text.c_str());
}
void uiAiDone(AiKind kind, bool ok, const String &question, const String &text)
{
    bool open = recOverlay && overlay == recOverlay;
    recOverlay = nullptr;
    if (!screenOn) vibrate(VIB_SHORT);
    if (kind == AI_ASK) {
        if (open) closeOverlay();
        showAi(question.c_str(), text.c_str(), ok ? 0xFFFFFF : 0xFF9A3C);
        return;
    }
    if (!open) return;
    spoken = text;
    lv_obj_t *o = openOverlay(ok ? "Text prüfen" : "Nicht geklappt");
    wrapped(o, text.c_str());
    if (ok) {
        button(o, "Senden", onSpokenSend, nullptr, 320, 0x1E7F3C);
        button(o, LV_SYMBOL_KEYBOARD " Ändern", onSpokenEdit, nullptr, 320, 0x1F5FAF);
    }
    button(o, "Nochmal sprechen", onSpeakReply, nullptr, 320);
    button(o, "Abbrechen", onClose, nullptr, 320);
}
static void updateRecorder()                      // aus tick()
{
    if (aiPhase() != AI_IDLE && screenOn) uiWake();                   // nicht mitten im Auftrag ausgehen
    if (!recOverlay) return;
    if (overlay != recOverlay) { recOverlay = nullptr; aiCancel(); return; }   // geschlossen oder von einem Anruf verdrängt
    if (aiPhase() == AI_RECORDING) {
        if (aiSeconds()) setText(recTime, ("0:" + String(aiSeconds() < 10 ? "0" : "") + String(aiSeconds())).c_str());
        lv_bar_set_value(recBar, min(100, aiLevel() / 120), LV_ANIM_OFF);
    } else if (aiPhase() == AI_WAITING && !lv_obj_has_flag(recButton, LV_OBJ_FLAG_HIDDEN)) {
        setText(recTime, "Wird verarbeitet...");
        lv_obj_add_flag(recBar, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(recButton, LV_OBJ_FLAG_HIDDEN);
    }
}

// ---------- Update über Bluetooth ----------
static void onUpdateMode(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Update-Modus");
    wrapped(o, "In der SmartWatch-App am Handy unter Update die Version wählen und installieren.\n\nWährenddessen die Uhr beim Handy lassen.");
    otaLabel = wrapped(o, "Bereit", &font_de_28, CYAN);
    button(o, "Beenden", onClose, nullptr, 320, 0x6B1F1F);
    otaOverlay = overlay;
    overlayLocked = true;
    recorderStop();                               // danach startet die Uhr neu
    otaEnable(true);
}

void uiUpdateOffer(const String &version)         // das Handy möchte ein Update schicken: erst hier bestätigen
{
    if (otaOverlay || overlayLocked) return;
    lv_obj_t *o = openOverlay("Update");
    wrapped(o, ("Firmware " + version + " vom Handy installieren?").c_str(), &font_de_28);
    button(o, "Installieren", onUpdateMode, nullptr, 320, 0x1E7F3C);
    button(o, "Nein", onClose, nullptr, 320, 0x6B1F1F);
    vibrate(VIB_SHORT);
    uiWake();
}

// ---------- Handy koppeln ----------
static const uint32_t PAIRING_TIME = 3 * 60000;   // so lange bleibt die Seite offen
static lv_obj_t *pairOverlay = nullptr, *codeOverlay = nullptr;
static uint32_t pairAt = 0;
static void onForgetAll(lv_event_t *) { bleForgetAll(); uiAlert("Handy koppeln", "Alle Kopplungen sind gelöscht. Zum Verbinden neu koppeln."); }
static void onPair(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Handy koppeln");
    wrapped(o, "In der SmartWatch-App am Handy auf Koppeln tippen. Den Code zeigt dann die Uhr.");
    int n = bleBonds();
    if (n > 0) wrapped(o, (String("Gekoppelte Geräte: ") + n).c_str(), &font_de_20, 0xBBBBBB);
    button(o, "Beenden", onClose, nullptr, 320, 0x1F5FAF);
    if (n > 0) button(o, "Alle Kopplungen löschen", onForgetAll, nullptr, 320, 0x6B1F1F);
    pairOverlay = overlay;
    pairAt = millis();
}
static void updatePairing()                       // aus tick()
{
    static int shown = -1;
    int code = blePairCode();
    if (code != shown && (code < 0 || (screenOn && !ringing && !otaOverlay && !lockActive()))) {
        shown = code;
        if (code >= 0) {
            char text[8];
            snprintf(text, sizeof(text), "%03d %03d", code / 1000, code % 1000);
            lv_obj_t *o = openOverlay("Code");
            label(o, text, &font_de_28, CYAN);
            wrapped(o, "Diesen Code am Handy eingeben. Nur wenn du selbst gerade koppelst.");
            button(o, "Abbrechen", onClose, nullptr, 320, 0x6B1F1F);
            codeOverlay = overlay;
            pairAt = millis();
            vibrate(VIB_SHORT);
        } else if (codeOverlay && overlay == codeOverlay) {
            closeOverlay();
            if (bleConnected()) uiAlert("Gekoppelt", "Das Handy ist sicher verbunden.");
            else uiAlert("Nicht gekoppelt", "Der Code war falsch oder kam zu spät. Am Handy noch einmal auf Koppeln tippen.");
        }
    }
    if (pairOverlay && overlay != pairOverlay && !(codeOverlay && overlay == codeOverlay)) pairOverlay = nullptr;
    if (codeOverlay && overlay != codeOverlay) { codeOverlay = nullptr; if (code >= 0) blePairCancel(); }
    bool open = pairOverlay || codeOverlay;
    if (open && (!screenOn || millis() - pairAt > PAIRING_TIME)) { closeOverlay(); pairOverlay = codeOverlay = nullptr; open = false; }
    if (open) uiWake();
    bleSetPairing(open);
}

// ---------- Zifferblätter ----------
static lv_obj_t *line(lv_obj_t *parent, lv_point_t *pts, int width, uint32_t color)
{
    lv_obj_t *l = lv_line_create(parent);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    if (pts) { lv_point_t a[2] = { pts[0], pts[1] }; setLine(l, pts, a, 2); }
    return l;
}
// Was sich auf dem Zifferblatt nie ändert, zeichnet die Uhr nur einmal, in ein Bild. Danach muss sie es nur noch kopieren
static std::vector<lv_obj_t *> dial;
static lv_img_dsc_t *dialImage = nullptr;
static lv_obj_t *fixed(lv_obj_t *o) { dial.push_back(o); return o; }
static bool isFixed(lv_obj_t *o) { return std::find(dial.begin(), dial.end(), o) != dial.end(); }
static void hideMoving(lv_obj_t *parent, bool hide)
{
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(parent); i++) {
        lv_obj_t *o = lv_obj_get_child(parent, i);
        if (isFixed(o)) hideMoving(o, hide);
        else if (hide) lv_obj_set_style_opa(o, LV_OPA_TRANSP, 0);
        else lv_obj_remove_local_style_prop(o, LV_STYLE_OPA, 0);
    }
}
static void bakeDial(lv_obj_t *t)
{
    lv_obj_update_layout(t);
    hideMoving(t, true);
    dialImage = lv_snapshot_take(t, LV_IMG_CF_TRUE_COLOR);
    hideMoving(t, false);
    if (dialImage) {
        for (size_t i = dial.size(); i--;) {                          // Kinder kommen nach ihren Eltern
            if (!lv_obj_get_child_cnt(dial[i])) { lv_obj_del(dial[i]); continue; }
            lv_obj_set_style_bg_opa(dial[i], LV_OPA_TRANSP, 0);       // hält noch eine Beschriftung
            lv_obj_set_style_border_opa(dial[i], LV_OPA_TRANSP, 0);
        }
        lv_obj_t *picture = lv_img_create(t);
        lv_img_set_src(picture, dialImage);
        lv_obj_move_background(picture);
    }
}
static lv_point_t polar(float turn, int radius)
{
    float a = turn * 2 * PI;
    return { (lv_coord_t)(CX + radius * sinf(a)), (lv_coord_t)(CY - radius * cosf(a)) };
}
lv_obj_t *box(lv_obj_t *parent, int w, int h, int radius, uint32_t bg, uint32_t border, int borderWidth)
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

static uint32_t darker(uint32_t c, int percent)
{
    return ((c >> 16) * percent / 100) << 16 | ((c >> 8 & 255) * percent / 100) << 8 | (c & 255) * percent / 100;
}
static lv_obj_t *arc(lv_obj_t *parent, int size, int width, int range)
{
    lv_obj_t *a = lv_arc_create(parent);
    lv_obj_set_size(a, size, size);
    lv_arc_set_rotation(a, 270);
    lv_arc_set_bg_angles(a, 0, 360);
    lv_arc_set_range(a, 0, range);
    lv_arc_set_value(a, 0);
    lv_obj_remove_style(a, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(a, width, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, width, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(a, lv_color_hex(0x26262A), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, lv_color_hex(settings.rings), LV_PART_INDICATOR);
    return a;
}
static lv_obj_t *weatherLabel(lv_obj_t *parent)
{
    lv_obj_t *l = label(parent, state.weather.c_str(), &font_de_20, settings.text);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, 236, 24);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}
static void buildHands(lv_obj_t *t, const int (&widths)[5])          // 2 und 3: weisser Kern
{
    for (int i = 0; i < 5; i++)
        if (widths[i] && (i < 4 || (settings.seconds && !settings.saver)))
            hands[i] = line(t, nullptr, widths[i], i == 2 || i == 3 ? 0xFFFFFF : settings.hands);
}
static void buildTicks(lv_obj_t *t, bool minutes, int inner, int width)
{
    static lv_point_t ticks[60][2];
    for (int i = 0; i < 60; i++) {
        bool hour = i % 5 == 0;
        if (minutes ? i % 30 == 0 : !hour) continue;                   // mit Minuten stehen dort 12 und 6
        ticks[i][0] = polar(i / 60.0f, hour ? inner : 172);
        ticks[i][1] = polar(i / 60.0f, 178);
        fixed(line(t, ticks[i], hour ? width : 2, hour ? 0xF0F0F0 : 0x8A8A90));
    }
}

// Sportuhr mit Digitalfenstern, Zeiger darüber
static void buildSport(lv_obj_t *t, bool picture)
{
    const uint32_t rings = settings.rings, text = settings.text, inside = darker(text, 17);
    const lv_opa_t glass = picture ? LV_OPA_60 : LV_OPA_COVER;
    auto window = [&](int w, int h, int radius, uint32_t bg, uint32_t border, int width, int dx, int dy) {
        lv_obj_t *o = fixed(box(t, w, h, radius, bg, border, width));
        lv_obj_set_style_bg_opa(o, glass, 0);
        place(o, dx, dy);
        return o;
    };
    // Gehäuse mit runden Ecken wie das Display, Schilder oben und unten
    lv_obj_t *shape = window(402, 494, 96, 0x000000, 0x2A2A2E, 6, 0, 0);
    if (picture) lv_obj_set_style_bg_opa(shape, LV_OPA_TRANSP, 0);
    if (settings.steps) {
        lblSteps = label(window(250, 36, 18, 0x141416, rings, 2, 0, -222), "SMARTWATCH", &font_de_20, text);
        lv_obj_center(lblSteps);
    }
    if (settings.weather) lv_obj_center(lblWeather = weatherLabel(window(260, 34, 17, 0x141416, rings, 2, 0, 222)));
    shape = window(372, 372, LV_RADIUS_CIRCLE, 0x0C0C0E, 0x3A3A40, 4, 0, 0);
    if (picture) lv_obj_set_style_bg_opa(shape, LV_OPA_TRANSP, 0);
    if (settings.steps) place(stepsArc = arc(t, 388, 7, 200), 0, 0);   // Ring um das Zifferblatt: Tagesziel Schritte
    buildTicks(t, true, 160, 7);
    place(fixed(label(t, "12", &font_de_28)), 0, -158);
    place(fixed(label(t, "6", &font_de_28)), 0, 158);

    if (settings.date) {
        lblDate = label(window(170, 46, 12, inside, 0x3A3A40, 2, 0, -98), "", &font_de_28, text);
        lv_obj_center(lblDate);
    }
    lblStatus = label(t, "", &font_de_20, 0xE0E0E0);
    place(lblStatus, 0, -50);
    if (settings.battery) {
        place(batteryArc = arc(t, 88, 8, 100), -104, 0);
        lblBattery = label(t, "", &font_de_20, text);
        place(lblBattery, -104, 0);
    }
    if (settings.messages) {
        lv_obj_t *gauge = window(88, 88, LV_RADIUS_CIRCLE, inside, rings, 4, 104, 0);
        lblCount = label(gauge, "", &font_de_28, text);
        place(lblCount, 0, -8);
        place(fixed(label(gauge, LV_SYMBOL_ENVELOPE, &font_de_20, 0xAAAAAA)), 0, 22);
    }
    if (settings.digital) {
        lv_obj_t *win = window(250, 70, 14, inside, 0x3A3A40, 2, 0, 90);
        lblTime = label(win, "--:--", &font_digits_56, text);
        lblSec = label(win, "", &font_de_28, text);
        bool side = settings.seconds || !settings.hour24;
        place(lblTime, side ? -22 : 0, 0);
        place(lblSec, 96, 8);
    }
    buildHands(t, { 14, 11, 4, 3, 3 });
    place(box(t, 22, 22, LV_RADIUS_CIRCLE, 0x000000, settings.hands, 6), 0, 0);
}
static lv_obj_t *countRow(lv_obj_t *t, int dy)                         // Akku und Nachrichten nebeneinander
{
    lv_obj_t *r = row(t);
    lv_obj_set_width(r, 230);
    place(r, 0, dy);
    if (settings.battery) lblBattery = label(r, "", &font_de_28, settings.text);
    if (settings.messages) {
        lv_obj_t *m = row(r);
        lv_obj_set_width(m, 84);
        label(m, LV_SYMBOL_ENVELOPE, &font_de_20, 0xAAAAAA);
        lblCount = label(m, "", &font_de_28, settings.text);
    }
    return r;
}
static void buildDigital(lv_obj_t *t)
{
    lblStatus = label(t, "", &font_de_20, 0xE0E0E0);
    place(lblStatus, 0, -200);
    if (settings.date) place(lblDate = label(t, "", &font_de_28, settings.text), 0, -138);
    lblTime = label(t, "--:--", &font_digits_110, settings.hands);
    place(lblTime, 0, -50);
    lblSec = label(t, "", &font_de_28, settings.text);
    place(lblSec, 0, 30);
    if (settings.steps) {
        lblSteps = label(t, "", &font_de_20, settings.text);
        place(lblSteps, 0, 78);
        stepsBar = lv_bar_create(t);
        lv_obj_set_size(stepsBar, 270, 10);
        lv_bar_set_range(stepsBar, 0, 200);
        lv_obj_set_style_bg_color(stepsBar, lv_color_hex(0x3A3A40), LV_PART_MAIN);
        lv_obj_set_style_bg_opa(stepsBar, LV_OPA_COVER, LV_PART_MAIN);
        lv_obj_set_style_bg_color(stepsBar, lv_color_hex(settings.rings), LV_PART_INDICATOR);
        place(stepsBar, 0, 104);
    }
    countRow(t, 150);
    if (settings.weather) place(lblWeather = weatherLabel(t), 0, 200);
}
static void buildSimple(lv_obj_t *t)
{
    if (settings.steps) place(stepsArc = arc(t, 388, 4, 200), 0, 0);
    buildTicks(t, false, 164, 4);
    lblStatus = label(t, "", &font_de_20, 0xE0E0E0);
    place(lblStatus, 0, -222);
    if (settings.digital) place(lblTime = label(t, "--:--", &font_de_28, settings.text), 0, -84);
    if (settings.date) place(lblDate = label(t, "", &font_de_28, settings.text), 0, 70);
    countRow(t, 112);
    if (settings.weather) place(lblWeather = weatherLabel(t), 0, 222);
    buildHands(t, { 9, 7, 0, 0, 2 });
    place(box(t, 16, 16, LV_RADIUS_CIRCLE, settings.hands, 0, 0), 0, 0);
}
static void buildClock(lv_obj_t *t)
{
    lv_obj_clean(t);
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    stepsBar = lblStatus = lblTime = lblSec = lblDate = lblWeather = batteryArc = lblBattery = lblCount = lblSteps = stepsArc = nullptr;
    for (lv_obj_t *&h : hands) h = nullptr;
    const lv_img_dsc_t *picture = backgroundImage();
    lv_snapshot_free(dialImage);
    dialImage = nullptr;
    if (picture) lv_img_set_src(fixed(lv_img_create(t)), picture);
    if (faceBuild(t)) { dial.clear(); return; }
    if (settings.face == FACE_DIGITAL) buildDigital(t);
    else if (settings.face == FACE_SIMPLE) buildSimple(t);
    else buildSport(t, picture);
    if (settings.face == FACE_SPORT) bakeDial(t);          // die anderen haben kaum etwas Festes, dort wäre das Kopieren nicht schneller
    dial.clear();
}
static void updateClock()
{
    static const char *DAYS[] = { "So", "Mo", "Di", "Mi", "Do", "Fr", "Sa" };
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    faceUpdate();
    String status;
    if (bleConnected()) status += LV_SYMBOL_BLUETOOTH "  ";
    if (netStatus() != "nicht verbunden") status += LV_SYMBOL_WIFI "  ";
    if (state.charging) status += LV_SYMBOL_CHARGE;
    if (settings.saver) status += "ECO";
    setText(lblStatus, status.c_str());
    glide(batteryArc, max(state.battery, 0));
    if (state.battery >= 0) setText(lblBattery, (String(state.battery) + "%").c_str());
    setText(lblCount, String((int)state.messages.size()).c_str());
    if (state.steps >= 0) {
        setText(lblSteps, ("Schritte " + String(state.steps) + "/" + String(settings.goal)).c_str());
        int part = min((int64_t)200, (int64_t)state.steps * 200 / settings.goal);
        glide(stepsArc, part);
        glide(stepsBar, part);
    }
    if (now < 1700000000) { setText(lblDate, "--"); return; }
    char buf[16];
    snprintf(buf, sizeof(buf), "%02d:%02d", settings.hour24 ? tm.tm_hour : (tm.tm_hour + 11) % 12 + 1, tm.tm_min);
    setText(lblTime, buf);
    if (!settings.hour24) setText(lblSec, tm.tm_hour < 12 ? "AM" : "PM");
    else if (settings.seconds) { snprintf(buf, sizeof(buf), "%02d", tm.tm_sec); setText(lblSec, buf); }
    snprintf(buf, sizeof(buf), "%s %02d.%02d", DAYS[tm.tm_wday], tm.tm_mday, tm.tm_mon + 1);
    setText(lblDate, buf);
    float h = (tm.tm_hour % 12 + tm.tm_min / 60.0f) / 12, m = (tm.tm_min + tm.tm_sec / 60.0f) / 60;
    const lv_point_t c = { CX, CY };
    const lv_point_t ends[5][2] = { { c, polar(h, 105) }, { c, polar(m, 148) }, { polar(h, 45), polar(h, 98) },
                                    { polar(m, 45), polar(m, 141) }, { c, polar(tm.tm_sec / 60.0f, 165) } };
    for (int i = 0; i < 5; i++) if (hands[i]) setLine(hands[i], handPts[i], ends[i], 2);
}

// ---------- Tacho (GPS des Handys) ----------
static void onMaxReset(lv_event_t *) { speedMax = 0; }
static void gpsPower(bool on)
{
    bleSend(String("{\"t\":\"gps_power\",\"status\":") + (on ? "true" : "false") + "}");
}
static void updateSpeed()
{
    static bool wasConnected = false;
    bool onSpeed = current == T_SPEED;
    bool wanted = screenOn && (onSpeed || uiMapVisible());
    if (wanted != state.gpsWanted || (bleConnected() && !wasConnected && wanted)) {
        state.gpsWanted = wanted;
        gpsPower(wanted);
    }
    wasConnected = bleConnected();
    if (!wanted || !onSpeed) return;
    if (state.speed > 3 && millis() - state.gpsAt < 5000) uiWake();   // nur während der Fahrt anlassen
    float factor = settings.mph ? 0.621371f : 1.0f;
    bool fresh = state.gpsAt && millis() - state.gpsAt < 5000;
    if (fresh) {
        speedMax = max(speedMax, state.speed);
        setText(speedValue, String((int)lroundf(state.speed * factor)).c_str());
    } else {
        setText(speedValue, "0");
    }
    lv_opa_t opa = fresh ? LV_OPA_COVER : LV_OPA_30;
    if (lv_obj_get_style_text_opa(speedValue, 0) != opa) lv_obj_set_style_text_opa(speedValue, opa, 0);
    setText(speedUnit, settings.mph ? "mph" : "km/h");
    String info = "Max. " + String((int)lroundf(speedMax * factor));
    if (fresh) info += "\nHöhe " + String((int)state.altitude) + " m";
    else info += bleConnected() ? "\nWarte auf GPS vom Handy..." : "\nKein Handy verbunden";
    setText(speedInfo, info.c_str());
}

// ---------- Einstellungen ----------
// Prozessortakt: voll beim Berühren, bei Bewegung und Arbeit, sonst sparsam. Nur aus dem LVGL-Task aufrufen
static void updateCpu()
{
    const bool work = lv_disp_get_inactive_time(nullptr) < 1500 || lv_anim_count_running() || uiMapVisible() || mapLoading() ||
                      backgroundBusy() || transferBusy() || photoBusy() || filesDecoding() || drawSaving() || webBusy() || filesActive() ||
                      otaPercent() >= 0 || aiPhase() != AI_IDLE;
    const bool middle = playerPlaying() || recorderActive() || (screenOn && toolVisible());
    setCpuFrequencyMhz(screenOn && !settings.saver && work ? 240 : middle && !(screenOn && settings.saver) ? 160 : 80);
}
// WLAN braucht mit Display am meisten Strom, darum nur einschalten, solange es etwas zu tun gibt
static void wifiFor(bool now)                     // now: gleich einschalten, nicht erst beim nächsten Takt
{
    if (overlay != scanOverlay) scanOverlay = nullptr;
    const bool allowed = settings.wifi && !settings.saver;
    const bool browsing = uiBrowserVisible() && lv_disp_get_inactive_time(nullptr) < 60000;      // beim langen Lesen aus
    if (now || browsing || uiMapVisible() || filesActive() || connectTimer || filesTimer) wifiUsedAt = millis() | 1;
    else if (wifiUsedAt && millis() - wifiUsedAt > 20000) wifiUsedAt = 0;             // kurz weg und zurück: verbunden bleiben
    const bool noTime = time(nullptr) < 1700000000;                                   // Uhrzeit aus dem Internet
    netEnable(allowed && (wifiUsedAt || noTime || scanOverlay));
}
static int shownLight = 0;
static int wantedLight() { return forcedBrightness >= 0 ? forcedBrightness : settings.saver ? min(settings.brightness, 30) : settings.brightness; }
static void lightStep(void *, int32_t percent) { shownLight = percent; setBrightness(percent); }
static void lightUp()                             // nach dem Einschalten weich hell werden; kostet nichts, das Display macht es selbst
{
    if (!uiMayMove()) return lightStep(nullptr, wantedLight());
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &shownLight);
    lv_anim_set_exec_cb(&a, lightStep);
    lv_anim_set_values(&a, 1, wantedLight());
    lv_anim_set_time(&a, 260);
    lv_anim_set_delay(&a, 40);                    // zuerst das neue Bild zeichnen
    lv_anim_set_ready_cb(&a, [](lv_anim_t *) { lightStep(nullptr, wantedLight()); });       // inzwischen vielleicht verstellt
    lv_anim_start(&a);
}
static void lightDown()
{
    lv_anim_del(&shownLight, lightStep);
    if (settings.saver) return;
    const int before = shownLight;
    for (int i = 7; i > 0; i--) { setBrightness(before * i / 8); delay(14); }
}
static void applyPower()
{
    if (!lv_anim_get(&shownLight, lightStep)) lightStep(nullptr, wantedLight());
    wifiFor(false);
    updateCpu();
}
void uiForceBrightness(int percent) { forcedBrightness = percent; if (screenOn) applyPower(); }
void uiDarkBattery(bool dark) { darkBattery = dark; }
static void buildSettings();
static void buildApps();
// Display aus: alles abschalten oder verlangsamen; schlafen legt sich die Uhr in nap.cpp
static void sleepMode(bool sleep)
{
    lv_indev_t *touch = lv_indev_get_next(nullptr);
    if (touch && sleep) lv_timer_pause(touch->driver->read_timer);    // Antippen weckt nicht, nur die BOOT-Taste
    if (touch && !sleep) {
        lv_indev_reset(touch, nullptr);
        lv_indev_wait_release(touch);                                 // aufliegender Finger löst nichts aus
        lv_timer_resume(touch->driver->read_timer);
    }
    lv_timer_set_period(tickTimer, sleep ? 50 : 100);             // dunkel: BOOT soll sofort wirken; meistens schläft die Uhr ohnehin
    if (sleep) {
        updateCpu();                                                  // WLAN schaltet tick() aus
    } else {
        applyPower();
    }
}
static void warnUnsaved()
{
    static bool warned = false;
    if (!warned) uiAlert("Nicht gespeichert", "Keine SD-Karte gefunden. Die Einstellungen gelten nur bis zum Neustart.");
    warned = true;
}
static void settingsChanged(bool rebuild, bool report)
{
    if (screenOn) applyPower();                   // sonst beim Einschalten, siehe sleepMode()
    bool saved = settingsSave();
    buildClock(tiles[T_CLOCK]);
    updateClock();
    for (int i = 0; i < T_COUNT; i++)
        if (titles[i]) lv_obj_set_style_text_color(titles[i], lv_color_hex(accentColor()), 0);
    uiMessagesChanged();
    buildApps();
    lv_async_call([](void *) { uiToolChanged(); }, nullptr);                // nicht während des eigenen Ereignisses löschen
    if (report) settingsReport();
    if (rebuild) lv_async_call([](void *) { buildSettings(); }, nullptr);   // nicht während des eigenen Ereignisses löschen
    if (!saved) warnUnsaved();
}
void uiOwnSettingChanged()
{
    if (!settingsSave()) warnUnsaved();
    settingsReport();
    lv_async_call([](void *) { uiToolChanged(); }, nullptr);
}
void uiSettingsChanged()
{
    uiWake();                                     // beim Einstellen am Handy bleibt das Display an
    settingsChanged(true, false);
}
static lv_obj_t *card(const char *title, int h)
{
    lv_obj_t *c = box(settingsList, 350, h, 24, 0x1A1A1E, 0, 0);
    lv_obj_align(label(c, title), LV_ALIGN_TOP_LEFT, 20, 18);
    return c;
}
static void onSwitch(lv_event_t *e)
{
    *(bool *)lv_event_get_user_data(e) = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    if (lv_event_get_user_data(e) == &settings.vibration) vibrate(VIB_MESSAGE);      // gleich spüren
    settingsChanged(false);
}
static void toggle(const char *title, bool *value)
{
    lv_obj_t *sw = lv_switch_create(card(title, 62));
    lv_obj_set_size(sw, 76, 40);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -16, 0);
    lv_obj_set_style_bg_color(sw, lv_color_hex(accentColor()), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
    if (*value) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, onSwitch, LV_EVENT_VALUE_CHANGED, value);
}
struct SliderInfo { int *value; int step; const char *unit; lv_obj_t *text; };
static void onSlider(lv_event_t *e)
{
    SliderInfo *i = (SliderInfo *)lv_event_get_user_data(e);
    *i->value = lv_slider_get_value(lv_event_get_target(e)) * i->step;
    lv_label_set_text_fmt(i->text, "%d %s", *i->value, i->unit);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED) settingsChanged(false);
    else if (i->value == &settings.brightness) applyPower();
}
static void slider(const char *title, SliderInfo *info, int lo, int hi)
{
    lv_obj_t *c = card(title, 112);
    info->text = label(c, "", &font_de_20, accentColor());
    lv_label_set_text_fmt(info->text, "%d %s", *info->value, info->unit);
    lv_obj_align(info->text, LV_ALIGN_TOP_RIGHT, -20, 18);
    lv_obj_t *s = lv_slider_create(c);
    lv_obj_set_size(s, 290, 16);
    lv_obj_align(s, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_obj_set_ext_click_area(s, 20);
    lv_slider_set_range(s, lo / info->step, hi / info->step);
    lv_slider_set_value(s, *info->value / info->step, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, lv_color_hex(accentColor()), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
    lv_obj_add_event_cb(s, onSlider, LV_EVENT_VALUE_CHANGED, info);
    lv_obj_add_event_cb(s, onSlider, LV_EVENT_RELEASED, info);
}
static void onColor(lv_event_t *e)
{
    settings.hands = settings.rings = PRESETS[(intptr_t)lv_event_get_user_data(e)];
    settingsChanged(true);
}
static void onFace(lv_event_t *e)
{
    settings.face = (int)(intptr_t)lv_event_get_user_data(e);
    settingsChanged(true);
}
static void onOwnFace(lv_event_t *e)
{
    settings.custom = (int)(intptr_t)lv_event_get_user_data(e);
    settings.face = FACE_CUSTOM;
    settingsChanged(true);
}
static lv_obj_t *quietRollers[4];
static void onQuiet(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Ruhezeit");
    const int minutes[2] = { settings.quietFrom, settings.quietTo };
    for (int i = 0; i < 2; i++) {
        lv_obj_t *r = row(o);
        label(r, i ? "bis" : "von");
        quietRollers[2 * i] = roller(r, 24, minutes[i] / 60);
        label(r, ":", &font_de_28);
        quietRollers[2 * i + 1] = roller(r, 60, minutes[i] % 60);
        for (int k = 0; k < 2; k++) lv_obj_set_width(quietRollers[2 * i + k], 104);
    }
    button(o, "Speichern", [](lv_event_t *) {
        int v[4];
        for (int i = 0; i < 4; i++) v[i] = lv_roller_get_selected(quietRollers[i]);
        settings.quietFrom = v[0] * 60 + v[1];
        settings.quietTo = v[2] * 60 + v[3];
        settings.quiet = true;
        closeOverlay();
        settingsChanged(true);
    }, nullptr, 320, 0x1E7F3C);
}
static void buildSettings()
{
    static SliderInfo goal = { &settings.goal, 500, "", nullptr };
    static SliderInfo brightness = { &settings.brightness, 5, "%", nullptr };
    static SliderInfo timeout = { &settings.timeout, 5, "s", nullptr };
    const lv_coord_t scrolled = lv_obj_get_scroll_y(settingsList);
    lv_obj_clean(settingsList);
    slider("Helligkeit", &brightness, 10, 100);
    slider("Display aus nach", &timeout, 10, 120);
    toggle("Energiesparmodus", &settings.saver);
    toggle("WLAN", &settings.wifi);
    toggle("Nachrichten anzeigen", &settings.popup);
    toggle("Vibration", &settings.vibration);
    toggle("Ruhezeit", &settings.quiet);
    char times[40];
    snprintf(times, sizeof(times), "Ruhe: %02d:%02d bis %02d:%02d", settings.quietFrom / 60, settings.quietFrom % 60, settings.quietTo / 60, settings.quietTo % 60);
    button(settingsList, times, onQuiet, nullptr, 350);
    slider("Schrittziel", &goal, 1000, 30000);
    toggle("24-Stunden-Format", &settings.hour24);
    toggle("Tempo in mph", &settings.mph);
    static const char *const FACES[FACE_CUSTOM] = { "Sport", "Digital", "Schlicht", "Termine", "Groß", "Klassisch" };
    const int count = FACE_CUSTOM + settings.faces.size();          // danach die selbst gestalteten
    lv_obj_t *c = card("Zifferblatt", 60 + (count + 1) / 2 * 68);
    for (int i = 0; i < count; i++) {
        const int own = i - FACE_CUSTOM;
        const bool chosen = own < 0 ? i == settings.face : settings.face == FACE_CUSTOM && settings.custom == own;
        String name = own < 0 ? String(FACES[i]) : settings.faces[own].substring(0, max(settings.faces[own].indexOf('|'), 0));
        lv_obj_t *b = button(c, name.c_str(), own < 0 ? onFace : onOwnFace, (void *)(intptr_t)(own < 0 ? i : own), 155, chosen ? 0x1E7F3C : 0x2A2A2E);
        lv_obj_align(b, LV_ALIGN_TOP_LEFT, 14 + i % 2 * 167, 52 + i / 2 * 68);
        lv_obj_t *text = lv_obj_get_child(b, 0);
        lv_label_set_long_mode(text, LV_LABEL_LONG_DOT);
        lv_obj_set_size(text, 125, 26);
        lv_obj_set_style_text_align(text, LV_TEXT_ALIGN_CENTER, 0);
    }
    c = card("Farbe", 112);
    for (int i = 0; i < PRESET_COUNT; i++) {
        lv_obj_t *d = lv_btn_create(c);
        lv_obj_set_size(d, 50, 50);
        lv_obj_align(d, LV_ALIGN_BOTTOM_LEFT, 30 + i * 80, -10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(PRESETS[i]), 0);
        lv_obj_set_style_border_width(d, PRESETS[i] == settings.rings ? 4 : 0, 0);
        lv_obj_set_style_border_color(d, lv_color_white(), 0);
        lv_obj_add_event_cb(d, onColor, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    toggle("Sekunden", &settings.seconds);
    toggle("Digitalzeit", &settings.digital);
    toggle("Schritte", &settings.steps);
    toggle("Wetter", &settings.weather);
    toggle("Akku", &settings.battery);
    toggle("Nachrichtenzähler", &settings.messages);
    toggle("Datum", &settings.date);
    wrapped(settingsList, "Hintergrundbild, eigene Zifferblätter, freie Farben, Schnellantworten und PIN-Sperre: in der Handy-App unter Anpassen.", &font_de_20, 0x888888);
    lv_obj_t *note = wrapped(settingsList, "Energiesparen: dunkler, früher aus, WLAN aus, langsamerer Prozessor.", &font_de_20, 0x888888);
    lv_obj_set_width(note, 320);
    lv_obj_update_layout(settingsList);
    lv_obj_scroll_to_y(settingsList, scrolled, LV_ANIM_OFF);
}

// ---------- Apps und obere Leiste ----------
// Die Handy-App bekommt diese Liste von der Uhr (appsReport). Eine neue App braucht darum keine neue Handy-App: unten anfügen,
// mit Beschreibung und Symbol fürs Handy. Das Symbol ist ein SVG-Pfad in 24 x 24, gezeichnet als weisse Linie der Breite 2.
struct App { const char *id; int page; const char *name, *icon; uint32_t color; const char *about, *path; };       // ohne icon: drawIcon()
static constexpr App APPS[] = {
    { "messages", T_MESSAGES, "Nachrichten", LV_SYMBOL_ENVELOPE, 0x1F6FEB, "WhatsApp und Signal lesen und schreiben" },
    { "ai", T_AI, "Gemini", nullptr, 0x6A4BD8, "Fragen sprechen oder tippen" },
    { "nav", T_NAV, "Navigation", LV_SYMBOL_GPS, 0x1E8E4A, "Ziele suchen, Abbiegehinweise und Karte" },
    { "speed", T_SPEED, "Tempo", nullptr, 0xC23B3B, "Tacho mit dem GPS des Handys" },
    { "music", T_MUSIC, "Musik", LV_SYMBOL_AUDIO, 0xD0427F, "Handy steuern oder Lieder von der SD-Karte über die Uhr hören" },
    { "timer", T_TIMER, "Stoppuhr", nullptr, 0xD9822B, "Zeit stoppen" },
    { "more", T_MORE, "Mehr", LV_SYMBOL_LIST, 0x0F8B8D, "Koppeln, Akku, Update und Version" },
    { "settings", T_SETTINGS, "Optionen", LV_SYMBOL_SETTINGS, 0x5A5A62, "Einstellungen der Uhr" },
    { "alarm", T_TOOL, "Wecker", LV_SYMBOL_BELL, 0xE0512F, "Bis zu 8 Wecker, vibriert auch aus dem Schlaf" },
    { "light", T_TOOL, "Licht", nullptr, 0xB98A00, "Taschenlampe in Weiss oder Rot" },
    { "calc", T_TOOL, "Rechner", "÷", 0x3D6E8F, "Grundrechenarten mit Klammern" },
    { "notes", T_TOOL, "Notizen", LV_SYMBOL_EDIT, 0xA8761E, "Listen zum Abhaken, am Handy geschrieben" },
    { "weather", T_TOOL, "Wetter", nullptr, 0x2C8FD6, "Vorhersage für 7 Tage" },
    { "calendar", T_TOOL, "Kalender", "31", 0xB5394E, "Termine der nächsten 7 Tage" },
    { "camera", T_TOOL, "Kamera", nullptr, 0x4B5563, "Löst die Kamera am Handy aus" },
    { "dice", T_TOOL, "Würfel", nullptr, 0x7A4BB0, "Ein oder zwei Würfel, dazu Münzwurf" },
    { "snake", T_TOOL, "Snake", nullptr, 0x2E7D32, "Spiel, mit Wischen gesteuert" },
    { "2048", T_TOOL, "2048", "2k", 0xC46A1B, "Zahlen zusammenschieben" },
    { "timers", T_TOOL, "Timer", LV_SYMBOL_LOOP, 0x9A5B13, "Mehrere Timer mit Namen" },
    { "files", T_TOOL, "Dateien", LV_SYMBOL_DIRECTORY, 0x3B6EA8, "SD-Karte: Bilder, Texte und Musik" },
    { "draw", T_TOOL, "Zeichnen", nullptr, 0xC2417A, "Mit dem Finger malen, speichert auf die SD-Karte" },
    { "web", T_TOOL, "Browser", nullptr, 0x1D7FA8, "Webseiten lesen über das WLAN der Uhr" },
    { "recorder", T_TOOL, "Mikrofon", nullptr, 0xB3373C, "Aufnehmen, anhören und aufs Handy kopieren" },
};
static constexpr int APP_COUNT_ALL = sizeof(APPS) / sizeof(APPS[0]), DRAWN_AT_PHONE = 23;     // so viele Symbole bringt die Handy-App selbst mit
static constexpr bool appsComplete()
{
    for (int i = 0; i < APP_COUNT_ALL; i++) if (!APPS[i].about || (i >= DRAWN_AT_PHONE && !APPS[i].path)) return false;
    return APP_COUNT_ALL == sizeof(APP_IDS) / sizeof(APP_IDS[0]);
}
static_assert(appsComplete(), "Jede App braucht eine Kennung in APP_IDS, eine Beschreibung und ein Symbol fürs Handy");
void appsReport(const String &known)              // known: Kennzeichen der Liste, die das Handy schon hat
{
    String list;
    for (const char *id : APP_IDS) for (const App &a : APPS) {
        if (strcmp(a.id, id)) continue;
        char color[8];
        snprintf(color, sizeof(color), "%06X", (unsigned)a.color);
        list += String(list.length() ? "," : "") + "{\"id\":\"" + id + "\",\"n\":" + jsonQuote(a.name) + ",\"a\":" + jsonQuote(a.about) + ",\"c\":\"" + color + "\"" +
                (a.path ? ",\"p\":" + jsonQuote(a.path) : String()) + "}";
    }
    list = "\"v\":[" + list + "]";
    uint32_t sum = 2166136261u;                   // FNV-1a
    for (unsigned i = 0; i < list.length(); i++) sum = (sum ^ (uint8_t)list[i]) * 16777619u;
    char mark[12];
    snprintf(mark, sizeof(mark), "%08x", (unsigned)sum);
    if (known != mark) bleSend(String("{\"t\":\"apps\",\"r\":\"") + mark + "\"," + list + "}");
}
static const Tool *findTool(const char *id)
{
    if (!strcmp(id, ALARM_TOOL.id)) return &ALARM_TOOL;
    if (!strcmp(id, TIMERS_TOOL.id)) return &TIMERS_TOOL;
    if (!strcmp(id, FILES_TOOL.id)) return &FILES_TOOL;
    if (!strcmp(id, DRAW_TOOL.id)) return &DRAW_TOOL;
    if (!strcmp(id, BROWSER_TOOL.id)) return &BROWSER_TOOL;
    if (!strcmp(id, RECORDER_TOOL.id)) return &RECORDER_TOOL;
    if (!strcmp(id, SNAKE_TOOL.id)) return &SNAKE_TOOL;
    if (!strcmp(id, MERGE_TOOL.id)) return &MERGE_TOOL;
    for (int i = 0; i < TOOL_COUNT; i++) if (!strcmp(id, TOOLS[i].id)) return &TOOLS[i];
    return nullptr;
}
static void onApp(lv_event_t *e)
{
    const App *a = (const App *)lv_event_get_user_data(e);
    lv_obj_get_coords(lv_obj_get_child(lv_event_get_current_target(e), 0), &growFrom);       // die App wächst aus ihrem Symbol
    growColor = a->color;
    if (a->page != T_TOOL) showPage(a->page, GROW);
    else if (const Tool *t = findTool(a->id)) openTool(t, GROW);
}
static void drawIcon(lv_event_t *e)               // Symbole, die es in der Schrift nicht gibt
{
    const String app = ((const App *)lv_event_get_user_data(e))->id;
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const int x = (a.x1 + a.x2) / 2, y = (a.y1 + a.y2) / 2;
    auto point = [&](int dx, int dy) { return lv_point_t{ (lv_coord_t)(x + dx), (lv_coord_t)(y + dy) }; };
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.color = lv_color_white();
    l.width = 4;
    l.round_start = l.round_end = 1;
    auto stroke = [&](int x1, int y1, int x2, int y2) { const lv_point_t p = point(x1, y1), q = point(x2, y2); lv_draw_line(ctx, &l, &p, &q); };
    auto ring = [&](int dx, int dy, int radius, int from, int to) {
        lv_draw_arc_dsc_t d;
        lv_draw_arc_dsc_init(&d);
        d.color = lv_color_white();
        d.width = 4;
        const lv_point_t c = point(dx, dy);
        lv_draw_arc(ctx, &d, &c, radius, from, to);
    };
    lv_draw_rect_dsc_t solid;
    lv_draw_rect_dsc_init(&solid);
    solid.bg_color = lv_color_white();
    auto block = [&](int x1, int y1, int x2, int y2, int radius) {
        const lv_area_t r = { (lv_coord_t)(x + x1), (lv_coord_t)(y + y1), (lv_coord_t)(x + x2), (lv_coord_t)(y + y2) };
        solid.radius = radius;
        lv_draw_rect(ctx, &solid, &r);
    };
    if (app == "ai") {                            // Stern mit vier Spitzen
        const lv_point_t tall[4] = { point(0, -24), point(7, 0), point(0, 24), point(-7, 0) };
        const lv_point_t wide[4] = { point(-24, 0), point(0, -7), point(24, 0), point(0, 7) };
        lv_draw_polygon(ctx, &solid, tall, 4);
        lv_draw_polygon(ctx, &solid, wide, 4);
    } else if (app == "speed") {
        ring(0, 0, 22, 135, 45);
        stroke(0, 0, 10, -10);
    } else if (app == "timer") {
        ring(0, 0, 20, 0, 360);
        stroke(0, 0, 0, -11);
        stroke(0, 0, 7, 0);
        stroke(-5, -26, 5, -26);
    } else if (app == "light") {                  // Taschenlampe mit Strahlen
        block(-12, -4, 12, 5, 3);
        block(-7, 8, 7, 26, 3);
        stroke(0, -12, 0, -22);
        stroke(-12, -12, -18, -20);
        stroke(12, -12, 18, -20);
    } else if (app == "weather") {                // Sonne
        block(-9, -9, 9, 9, LV_RADIUS_CIRCLE);
        for (int i = 0; i < 8; i++) {
            float w = i * PI / 4;
            stroke(lroundf(16 * cosf(w)), lroundf(16 * sinf(w)), lroundf(23 * cosf(w)), lroundf(23 * sinf(w)));
        }
    } else if (app == "camera") {
        block(-24, -13, 24, 18, 7);
        block(-9, -19, 9, -8, 4);
        solid.bg_color = lv_color_hex(0x4B5563);
        block(-10, -8, 10, 12, LV_RADIUS_CIRCLE);
        solid.bg_color = lv_color_white();
        block(-5, -3, 5, 7, LV_RADIUS_CIRCLE);
    } else if (app == "dice") {
        block(-20, -20, 20, 20, 8);
        solid.bg_color = lv_color_hex(0x7A4BB0);
        for (int i = 0; i < 5; i++) {
            const int dx = i == 4 ? 0 : i % 2 ? 10 : -10, dy = i == 4 ? 0 : i < 2 ? -10 : 10;
            block(dx - 4, dy - 4, dx + 4, dy + 4, LV_RADIUS_CIRCLE);
        }
    } else if (app == "draw") {                   // Stift über einer Linie
        l.width = 9;
        stroke(-7, 7, 13, -13);
        const lv_point_t tip[3] = { point(-13, 13), point(-11, 3), point(-3, 11) };
        lv_draw_polygon(ctx, &solid, tip, 3);
        l.width = 4;
        stroke(-16, 23, 16, 23);
    } else if (app == "web") {                    // Weltkugel
        l.width = 3;
        ring(0, 0, 23, 0, 360);
        stroke(-21, 0, 21, 0);
        stroke(0, -21, 0, 21);
        for (int side : { -1, 1 }) for (int i = 0; i < 8; i++) {
            const float a = i * PI / 8 - PI / 2, b = a + PI / 8;
            stroke(lroundf(side * 11 * cosf(a)), lroundf(21 * sinf(a)), lroundf(side * 11 * cosf(b)), lroundf(21 * sinf(b)));
        }
    } else if (app == "recorder") {
        block(-7, -24, 7, 4, 7);
        ring(0, -3, 15, 0, 180);
        stroke(0, 13, 0, 22);
        stroke(-9, 23, 9, 23);
    } else {                                      // Schlange
        l.width = 8;
        stroke(-18, 14, 4, 14);
        stroke(4, 14, 4, -2);
        stroke(4, -2, -12, -2);
        stroke(-12, -2, -12, -16);
        stroke(-12, -16, 8, -16);
        block(14, -20, 22, -12, LV_RADIUS_CIRCLE);
    }
}
static void buildApps()                           // Auswahl und Reihenfolge stellt man in der Handy-App ein
{
    static std::vector<String> shown;
    if (shown == settings.apps) return;
    shown = settings.apps;
    lv_obj_t *t = tiles[T_APPS];
    lv_obj_clean(t);
    for (const String &id : shown) for (const App &a : APPS) {
        if (id != a.id) continue;
        lv_obj_t *cell = lv_obj_create(t);
        lv_obj_remove_style_all(cell);
        lv_obj_set_size(cell, 126, 134);
        lv_obj_clear_flag(cell, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_event_cb(cell, onApp, LV_EVENT_CLICKED, (void *)&a);
        lv_obj_t *icon = box(cell, 84, 84, LV_RADIUS_CIRCLE, a.color, 0, 0);
        lv_obj_align(icon, LV_ALIGN_TOP_MID, 0, 0);
        pressable(icon, 7);
        lv_obj_add_event_cb(cell, [](lv_event_t *e) {         // die Zelle ist grösser als das Symbol und nimmt die Berührung an
            const lv_event_code_t c = lv_event_get_code(e);
            lv_obj_t *icon = lv_obj_get_child(lv_event_get_current_target(e), 0);
            if (c == LV_EVENT_PRESSED) lv_obj_add_state(icon, LV_STATE_PRESSED);
            else if (c == LV_EVENT_RELEASED || c == LV_EVENT_PRESS_LOST) lv_obj_clear_state(icon, LV_STATE_PRESSED);
        }, LV_EVENT_ALL, nullptr);
        if (a.icon) lv_obj_center(label(icon, a.icon, &font_de_28));
        else lv_obj_add_event_cb(icon, drawIcon, LV_EVENT_DRAW_MAIN_END, (void *)&a);
        lv_obj_align(label(cell, a.name), LV_ALIGN_TOP_MID, 0, 90);
    }
    lv_obj_scroll_to_y(t, 0, LV_ANIM_OFF);
}
static void updateTopBar()                        // aus tick(): Akku und blauer Punkt, überall ausser auf dem Zifferblatt
{
    bool show = overlay || alarmRinging() || lockActive() || current != T_CLOCK, unread = false;
    for (const Chat &c : state.chats) unread = unread || c.unread;
    for (const Message &m : state.messages) unread = unread || m.unread;
    auto visible = [](lv_obj_t *o, bool on) {
        if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
        if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    };
    setText(lblTopBattery, ((state.charging ? LV_SYMBOL_CHARGE " " : "") + String(max(state.battery, 0)) + "%").c_str());
    const lv_color_t color = darkBattery && !overlay && !alarmRinging() ? lv_color_black() : lv_color_white();
    if (lv_obj_get_style_text_color(lblTopBattery, 0).full != color.full) {
        lv_obj_set_style_text_color(lblTopBattery, color, 0);
        lv_obj_set_style_bg_opa(lblTopBattery, color.full ? LV_OPA_70 : LV_OPA_TRANSP, 0);
    }
    visible(lblTopBattery, show && state.battery >= 0);
    const lv_color_t dot = lv_color_hex(recorderActive() ? 0xFF3B30 : 0x2F9BFF);      // rot: Das Mikrofon nimmt auf
    if (lv_obj_get_style_bg_color(newDot, 0).full != dot.full) lv_obj_set_style_bg_color(newDot, dot, 0);
    unread = unread || recorderActive();
    if (show && unread && lv_obj_has_flag(newDot, LV_OBJ_FLAG_HIDDEN)) pop(newDot, 14);
    visible(newDot, show && unread);
    lv_obj_align_to(newDot, lblTopBattery, LV_ALIGN_OUT_LEFT_MID, -8, 0);
}

// ---------- Takt: Anzeige, Timer, Display aus ----------
static volatile bool bootPressed = false, bootLong = false;
static volatile uint16_t bootFor = 0;             // so lange ist BOOT schon gedrückt, in 20 ms
static void pollBoot(void *)                      // alle 20 ms, unabhängig von LVGL: auch kurzes Drücken zählt
{
    static uint8_t history = 0;                   // 1 = losgelassen; beim Aufwecken ist die Taste noch gedrückt
    static uint16_t held = 0;                     // 0 = kein gültiger Druck
    history = history << 1 | digitalRead(0);
    if ((history & 0x0F) == 0x0C) { bootFor = held = 1; bootPressed = true; }   // zweimal los, dann zweimal gedrückt
    else if (history & 1) held = 0;
    else if (held && held++ == BOOT_HOLD_MS / 20) bootLong = true;
    bootFor = held;
}
void uiBootButton() { bootPressed = true; }
uint32_t uiQuietFor()
{
    if (screenOn || bootPressed || bootLong || screenWanted || ringing || alarmRinging() || otaOverlay || aiPhase() != AI_IDLE) return 0;
    if (state.navOwn && bleConnected()) return 0;          // sonst kämen die Abbiegungen nicht an
    uint32_t quiet = UINT32_MAX;
    if (time_t due = alarmNext()) { time_t rest = due - time(nullptr); quiet = min(quiet, rest > 0 ? (uint32_t)rest * 1000 : 0u); }
    return quiet;
}

static lv_obj_t *holdHint;
static void fillRings()                           // beim Einschalten füllen sich Ringe und Balken auf dem Zifferblatt
{
    for (lv_obj_t *o : { batteryArc, stepsArc, stepsBar }) refill(o);
    faceFill();
}
static void tick(lv_timer_t *)
{
    static uint32_t lastSecond = 0;
    reportWatch(screenOn);
    updateSpeed();
    updateRecorder();
    updatePairing();
    updateTopBar();
    updateMusic();
    soundTick();
    photoTick();
    navigateTick();
    int timeout = settings.saver ? min(settings.timeout, 10) : settings.timeout;
    if (backgroundBusy()) uiWake();
    if (otaOverlay) {                                       // Update-Modus: wach bleiben
        if (overlay != otaOverlay) { otaOverlay = nullptr; otaEnable(false); }
        else {
            uiWake();
            if (otaPercent() >= 0) lv_label_set_text_fmt(otaLabel, "Empfange... %d %%", otaPercent());
        }
    }
    static uint32_t sleepAt = 0;                            // Tiefschlaf angekündigt
    bool toggle = bootPressed, announce = bootLong && !sleepAt && otaPercent() < 0;
    bootPressed = bootLong = false;
    static uint32_t phoneAt = 0;
    if (bleConnected()) phoneAt = millis();
    if (ringing) {
        uiWake();                                           // zeigen, solange es klingelt
        if (millis() - phoneAt > 10000) uiCall("end", "");  // Handy weg: das Ende kommt nicht mehr
    }
    if (toggle && alarmRinging()) { alarmSnooze(); toggle = false; }
    // Ausschalten erst beim Loslassen: So sieht man beim Halten, was passiert
    static bool offLater = false, holding = false;
    if (toggle && screenOn) { offLater = true; toggle = false; }
    if (offLater && !screenOn) offLater = false;
    if (announce) offLater = false;
    if (offLater) { if (bootFor) uiWake(); else { toggle = true; offLater = false; } }
    bool hold = screenOn && !sleepAt && !announce && bootFor > 50;
    if (hold != holding) {
        holding = hold;
        if (hold || !announce) sleepHolding(hold);
        if (hold) {
            lv_obj_clear_flag(holdHint, LV_OBJ_FLAG_HIDDEN);
            rise(holdHint, 100);
            const int full = BOOT_HOLD_MS / 20, now = min((int)bootFor, full);
            lv_bar_set_value(holdHint, now * 100 / full, LV_ANIM_OFF);
            glide(holdHint, 100, (full - now) * 20);        // voll heisst: jetzt loslassen
        } else lv_obj_add_flag(holdHint, LV_OBJ_FLAG_HIDDEN);
    }
    alarmTick();
    if (alarmRinging()) { uiWake(); playerPause(true); }        // sonst überhört man, dass sie vibriert
    if (screenWanted && !screenOn) toggle = true;
    screenWanted = false;
    if (sleepAt) { toggle = false; uiWake(); }
    if (announce && alarmRinging()) alarmSnooze();
    if (announce) { sleepAnnounced(); sleepAt = millis() | 1; toggle = !screenOn; uiWake(); }
    if (screenOn && (toggle || lv_disp_get_inactive_time(nullptr) > (uint32_t)timeout * 1000)) {
        if (aiPhase() == AI_RECORDING) aiCancel();                    // nicht im Dunkeln weiter aufnehmen
        if (toolVisible() && tool->dark) tool->dark();
        motionFinish();
        lightDown();
        screenOn = false;
        setScreen(false);
        sleepMode(true);
    } else if (toggle && !screenOn) {
        screenOn = true;
        uiWake();
        sleepMode(false);
        if (!sleepAt) lockScreenOn();                       // vorher, damit nichts aufblitzt
        if (uiMayMove()) lightStep(nullptr, 1);
        setScreen(true);
        lightUp();
        lv_obj_invalidate(lv_scr_act());
        if (current == T_CLOCK && !overlay && !alarmRinging()) fillRings();
    }
    if (announce) {
        vibrate(VIB_SHORT);
        wrapped(openOverlay("Tiefschlaf"), "Zum Aufwecken BOOT 3 Sekunden lang drücken.\n\nNachrichten holt die Uhr erst dann.");
        overlayLocked = true;
    }
    if (!sleepAt) lockTick();                               // zuletzt: liegt über allem, was gerade aufging
    if (sleepAt && millis() - sleepAt > 2500 && digitalRead(0)) sleepWanted = true;    // erst nach dem Loslassen
    if (screenOn || filesActive()) wifiFor(false);
    else { wifiUsedAt = 0; netEnable(false); }
    updateCpu();
    if (screenOn && time(nullptr) != lastSecond) {
        lastSecond = time(nullptr);
        updateClock();
        setText(wifiLabel, netConnected() ? netStatus().c_str() : settings.saver || !settings.wifi ? "WLAN ist aus" : "WLAN: geht an, sobald es gebraucht wird");
        if (current == T_NAV) uiMapChanged();
    }
    if (screenOn && toolVisible() && tool->tick) tool->tick();
    uint32_t ms = swSum + (swRunning ? millis() - swStart : 0);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u.%u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60), (unsigned)(ms / 100 % 10));
    setText(swLabel, buf);
}

void uiBegin(void (*screenPower)(bool), void (*brightness)(int))
{
    setScreen = screenPower;
    setBrightness = brightness;
    applyPower();
    bootPinBegin();
    esp_timer_create_args_t boot = {};
    boot.callback = pollBoot;
    boot.name = "boot";
    boot.skip_unhandled_events = true;            // nach dem Schlaf nicht hunderte Male nachholen
    esp_timer_handle_t bootTimer;
    if (esp_timer_create(&boot, &bootTimer) == ESP_OK) esp_timer_start_periodic(bootTimer, 20000);
    lv_obj_t *scr = lv_scr_act();
    lv_disp_set_theme(nullptr, lv_theme_default_init(nullptr, lv_palette_main(LV_PALETTE_BLUE),
                      lv_palette_main(LV_PALETTE_ORANGE), true, &font_de_20));
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    for (lv_obj_t *&t : tiles) {
        t = lv_obj_create(scr);
        clearPage(t);
    }
    onlyCurrent();
    for (lv_obj_t *o : { scr, lv_layer_top() }) lv_obj_add_event_cb(o, onGesture, LV_EVENT_GESTURE, nullptr);
    if (lv_indev_t *touch = lv_indev_get_next(nullptr)) touch->driver->feedback_cb = onTouch;
    lblTopBattery = label(lv_layer_sys(), "");                // über allen Seiten; Ecke ist rund
    lv_obj_align(lblTopBattery, LV_ALIGN_TOP_RIGHT, -58, 10);
    lv_obj_set_style_bg_color(lblTopBattery, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(lblTopBattery, LV_OPA_70, 0);       // die App-Liste läuft darunter durch
    newDot = box(lv_layer_sys(), 14, 14, 7, 0x2F9BFF, 0, 0);
    holdHint = lv_bar_create(lv_layer_sys());                 // füllt sich, bis die drei Sekunden um sind
    lv_obj_remove_style_all(holdHint);
    lv_obj_set_size(holdHint, 340, 64);
    for (lv_style_selector_t part : { (lv_style_selector_t)LV_PART_MAIN, (lv_style_selector_t)LV_PART_INDICATOR }) {
        lv_obj_set_style_radius(holdHint, 32, part);
        lv_obj_set_style_bg_opa(holdHint, LV_OPA_COVER, part);
        lv_obj_set_style_bg_color(holdHint, lv_color_hex(part == LV_PART_MAIN ? 0x2A2A2A : 0x1F5FAF), part);
    }
    lv_obj_clear_flag(holdHint, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(holdHint, LV_ALIGN_BOTTOM_MID, 0, -30);
    lv_obj_center(label(holdHint, "Weiter halten: Tiefschlaf"));
    lv_obj_add_flag(holdHint, LV_OBJ_FLAG_HIDDEN);

    buildClock(tiles[T_CLOCK]);

    lv_obj_t *p = page(tiles[T_MESSAGES], "Nachrichten");
    msgList = lv_obj_create(p);
    lv_obj_remove_style_all(msgList);
    lv_obj_set_size(msgList, 362, 380);
    lv_obj_set_flex_flow(msgList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(msgList, 8, 0);

    p = page(tiles[T_AI], "Gemini");
    aiList = lv_obj_create(p);
    lv_obj_remove_style_all(aiList);
    lv_obj_set_size(aiList, 362, 296);
    lv_obj_set_flex_flow(aiList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(aiList, 10, 0);
    lv_obj_set_scroll_dir(aiList, LV_DIR_VER);
    aiQuestion = wrapped(aiList, "", &font_de_20, CYAN);
    aiAnswer = wrapped(aiList, "");
    for (lv_obj_t *l : { aiQuestion, aiAnswer }) lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
    showAi("", AI_HELP, 0x999999);
    lv_obj_t *asks = row(p);
    button(asks, "Sprechen", onSpeakAsk, nullptr, 150, 0x1F5FAF);
    button(asks, "Tippen", onTypeAsk, nullptr, 110);
    button(asks, "Neu", onAiNew, nullptr, 80);

    p = tiles[T_NAV];                                       // feste Positionen wegen des Pfeils
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    mapImg = lv_img_create(p);
    lv_obj_set_pos(mapImg, 0, MAP_Y);
    mapHeading = line(p, nullptr, 8, 0x1A73E8);
    mapDot = box(p, 26, 26, 13, 0x1A73E8, 0xFFFFFF, 4);
    lv_obj_set_pos(mapDot, MAP_W / 2 - 13, MAP_Y + MAP_H / 2 - 13);
    navArrow = line(p, nullptr, 13, 0xFFFFFF);
    navHead = line(p, nullptr, 13, 0xFFFFFF);
    navIcon = lv_img_create(p);                             // Pfeil aus Google Maps
    lv_obj_set_pos(navIcon, 42, 56);
    lv_obj_set_style_img_recolor(navIcon, lv_color_white(), 0);
    lv_obj_set_style_img_recolor_opa(navIcon, LV_OPA_COVER, 0);
    navDist = label(p, "", &font_de_28, 0xFF9A3C);
    lv_obj_set_pos(navDist, 128, 34);
    navText = label(p, "");
    lv_label_set_long_mode(navText, LV_LABEL_LONG_DOT);
    lv_obj_set_size(navText, 254, 54);
    lv_obj_set_pos(navText, 128, 72);
    for (int i = 0; i < 2; i++) {
        navFind[i] = button(p, i ? "Meine Ziele" : "Ziel suchen", [](lv_event_t *e) { if (lv_event_get_user_data(e)) navigateList(); else navigateFind(); }, (void *)(intptr_t)i, 176, i ? 0x2A2A2E : 0x1E8E4A);
        lv_obj_set_height(navFind[i], 64);
        lv_obj_set_pos(navFind[i], i ? 211 : 23, 62);
    }
    navInfo = wrapped(p, "", &font_de_20, 0x999999);
    lv_obj_align(navInfo, LV_ALIGN_TOP_MID, 0, 220);
    navEta = label(p, "");
    mapCredit = label(p, "© OpenStreetMap");
    for (lv_obj_t *o : { navEta, mapCredit }) {              // lesbar auf der hellen Karte
        lv_obj_set_style_bg_color(o, lv_color_black(), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_70, 0);
        lv_obj_set_style_radius(o, 12, 0);
        lv_obj_set_style_pad_hor(o, 10, 0);
        lv_obj_set_style_pad_ver(o, 2, 0);
    }
    lv_obj_set_pos(navEta, 12, MAP_Y + 10);
    lv_obj_align(mapCredit, LV_ALIGN_TOP_MID, 0, 454);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = button(p, i ? LV_SYMBOL_MINUS : LV_SYMBOL_PLUS, onZoom, (void *)(intptr_t)(i ? -1 : 1), 56);
        lv_obj_set_height(b, 56);
        lv_obj_set_pos(b, 344, MAP_Y + 90 + i * 70);
        mapZoom[i] = b;
    }
    navMore = button(p, LV_SYMBOL_LIST, [](lv_event_t *) { navigateMenu(); }, nullptr, 56);
    lv_obj_set_height(navMore, 56);
    lv_obj_set_pos(navMore, 344, MAP_Y + 230);
    mapBegin(mapImg);
    uiMapChanged();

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
    button(r, LV_SYMBOL_PLAY LV_SYMBOL_PAUSE, onMusic, (void *)"playpause", 100, 0x1F5FAF);
    button(r, LV_SYMBOL_NEXT, onMusic, (void *)"next", 100);
    musicBar = lv_bar_create(p);
    lv_obj_set_size(musicBar, 320, 8);
    r = row(p);
    button(r, LV_SYMBOL_VOLUME_MID, onMusic, (void *)"volumedown", 150);
    button(r, LV_SYMBOL_VOLUME_MAX, onMusic, (void *)"volumeup", 150);
    musicVolume = label(p, "", &font_de_20, 0xBBBBBB);
    musicEnd = button(p, "Beenden", [](lv_event_t *) { playerStop(); }, nullptr, 320);
    for (lv_obj_t *o : { musicBar, musicVolume, musicEnd }) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    button(p, LV_SYMBOL_SD_CARD " Musik von der SD-Karte", onSongs, nullptr, 340, 0x1F5FAF);

    p = page(tiles[T_TIMER], "Stoppuhr");
    swLabel = label(p, "", &font_de_28);
    r = row(p);
    button(r, "Start/Stopp", onStopwatch);
    button(r, "Nullen", onStopwatchReset);
    button(p, "Zu den Timern", [](lv_event_t *) { openTool(&TIMERS_TOOL); }, nullptr, 320, 0x1F5FAF);

    p = page(tiles[T_MORE], "Mehr");
    wrapped(p, (String("Version ") + FW_VERSION).c_str());
    wrapped(p, reportLast().substring(0, 330).c_str());
    wifiLabel = wrapped(p, "", &font_de_20, 0xBBBBBB);
    button(p, LV_SYMBOL_BLUETOOTH " Handy koppeln", onPair, nullptr, 340);
    button(p, LV_SYMBOL_WIFI " WLAN verbinden", onWifi, nullptr, 340);
    button(p, "Browser", [](lv_event_t *) { openTool(&BROWSER_TOOL); }, nullptr, 340);       // auch ohne Handy erreichbar
    button(p, "Mikrofon", [](lv_event_t *) { openTool(&RECORDER_TOOL); }, nullptr, 340);
    button(p, LV_SYMBOL_DIRECTORY " Dateien ansehen", [](lv_event_t *) { openTool(&FILES_TOOL); }, nullptr, 340);
    button(p, LV_SYMBOL_SD_CARD " Dateien über WLAN", onFiles, nullptr, 340);
    button(p, LV_SYMBOL_SD_CARD " Dateien über Hotspot", onFiles, (void *)1, 340);
    button(p, LV_SYMBOL_CALL " Handy klingeln lassen", onFindPhone, (void *)1, 340);
    button(p, "Klingeln stoppen", onFindPhone, nullptr, 340);
    button(p, LV_SYMBOL_DOWNLOAD " Update vom Handy", onUpdateMode, nullptr, 340);

    p = page(tiles[T_SETTINGS], "Einstellungen");
    settingsList = lv_obj_create(p);
    lv_obj_remove_style_all(settingsList);
    lv_obj_set_size(settingsList, 362, 370);
    lv_obj_set_flex_flow(settingsList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(settingsList, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(settingsList, 10, 0);
    buildSettings();
    p = tiles[T_APPS];
    lv_obj_set_style_pad_top(p, 54, 0);
    lv_obj_set_style_pad_bottom(p, 40, 0);
    lv_obj_set_style_pad_hor(p, 16, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(p, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    buildApps();

    // Seitentitel merken (Farbwechsel)
    for (int i = 0; i < T_COUNT; i++)
        if (i != T_CLOCK && i != T_NAV && i != T_APPS && i != T_TOOL) titles[i] = lv_obj_get_child(tiles[i], 0);

    uiMessagesChanged();
    uiNavChanged();
    uiMusicChanged();
    tickTimer = lv_timer_create(tick, 100, nullptr);
    lockScreenOn();
    if (uiMayMove()) { lightStep(nullptr, 1); lightUp(); fillRings(); }
}
