// Oberfläche. 410 x 502, abgerundete Ecken: Ränder freihalten.
#include <time.h>
#include <math.h>
#include "app.h"

enum Tile { T_CLOCK, T_MESSAGES, T_AI, T_NAV, T_SPEED, T_MUSIC, T_TIMER, T_MORE, T_SETTINGS, T_COUNT };
static const int CX = 205, CY = 251;

static lv_obj_t *tv, *tiles[T_COUNT];
static lv_obj_t *lblStatus, *lblTime, *lblSec, *lblDate, *lblWeather, *batteryArc, *lblBattery, *lblCount, *hands[5], *lblSteps, *stepsArc;
static lv_point_t handPts[5][2];
static lv_obj_t *speedValue, *speedUnit, *speedInfo, *settingsList;
static float speedMax = 0;
static void (*setBrightness)(int);
static const uint32_t ACCENTS[ACCENT_COUNT] = { 0x3BD12F, 0xFF7A00, 0x2F9BFF, 0xFF3040 };
static const char *ACCENT_NAMES[ACCENT_COUNT] = { "Grün", "Orange", "Blau", "Rot" };
static const uint32_t CYAN = 0x22E6E0;
static lv_obj_t *titles[T_COUNT], *dots[T_COUNT], *navArrow, *navHead, *navInfo;
static lv_obj_t *mapImg, *mapDot, *mapHeading, *mapCredit, *mapZoom[2];
static lv_point_t headingPts[2];
static lv_point_t arrowPts[8], headPts[3];
static lv_obj_t *msgList, *navDist, *navText, *navEta, *musicTrack, *musicArtist;
static lv_obj_t *swLabel, *cdLabel, *wifiLabel;
static lv_obj_t *overlay = nullptr;
static lv_obj_t *aiList, *aiQuestion, *aiAnswer;
static void (*setScreen)(bool);
static bool screenOn = true, swRunning = false, cdRunning = false;
static lv_timer_t *tickTimer;
static lv_obj_t *otaLabel = nullptr, *otaOverlay = nullptr;
static uint32_t swStart, swSum = 0, cdEnd, cdSeconds = 300, cdLeft = 300;

static const char *REPLIES[] = { "Ja", "Nein", "OK", "Danke!", "Bin unterwegs", "Melde mich später" };

static lv_obj_t *box(lv_obj_t *parent, int w, int h, int radius, uint32_t bg, uint32_t border, int borderWidth);
static lv_obj_t *line(lv_obj_t *parent, lv_point_t *pts, int width, uint32_t color);

// ---------- Bausteine ----------
static void updateClock();
static void setText(lv_obj_t *l, const char *text)     // nur bei Änderung neu zeichnen
{
    if (strcmp(lv_label_get_text(l), text)) lv_label_set_text(l, text);
}
// Linie nur so gross wie nötig anlegen, sonst zeichnet LVGL fast den ganzen Bildschirm neu
static void setLine(lv_obj_t *l, lv_point_t *store, const lv_point_t *abs, int n)
{
    lv_coord_t x = abs[0].x, y = abs[0].y;
    for (int i = 1; i < n; i++) { x = LV_MIN(x, abs[i].x); y = LV_MIN(y, abs[i].y); }
    int pad = lv_obj_get_style_line_width(l, 0) / 2 + 1;
    x -= pad; y -= pad;
    for (int i = 0; i < n; i++) store[i] = { (lv_coord_t)(abs[i].x - x), (lv_coord_t)(abs[i].y - y) };
    lv_obj_set_pos(l, x, y);
    lv_line_set_points(l, store, n);
}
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
    label(parent, title, &font_de_28, ACCENTS[settings.accent]);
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
static void askText(const char *title, TextDone done, const char *initial = "")
{
    textDone = done;
    lv_obj_t *o = openOverlay(title);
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
static lv_obj_t *chatOverlay = nullptr, *chatButtons[APP_COUNT];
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
static void sendReply(const String &text)
{
    if (!text.length()) return;
    if (!bleConnected()) { uiAlert("Nicht gesendet", "Kein Handy verbunden."); return; }
    if (openChat) {
        Chat *c = findChat(openChat);
        if (!c) return;
        openId = c->id;
        c->canReply = false;
        chatAppend(*c, text, true);
    }
    bleSend("{\"t\":\"notify\",\"n\":\"REPLY\",\"id\":" + String(openId) + ",\"msg\":" + jsonQuote(text) + "}");
    if (openChat) showChat(openChat);
    else uiAlert("An Handy übergeben", text);
}
static void onQuickReply(lv_event_t *e) { sendReply((const char *)lv_event_get_user_data(e)); }
static void onTypeReply(lv_event_t *) { askText("Antwort", sendReply); }
static void onSpeakReply(lv_event_t *);
static void onReplyMenu(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Antworten");
    button(o, "Sprechen", onSpeakReply, nullptr, 320, 0x1E7F3C);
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
// ---------- WhatsApp und Signal ----------
static void onChatOpen(lv_event_t *e) { showChat((uint32_t)(uintptr_t)lv_event_get_user_data(e)); }
static void onChatList(lv_event_t *e)
{
    int app = (int)(intptr_t)lv_event_get_user_data(e);
    lv_obj_t *o = openOverlay(APP_NAMES[app]);
    bool any = false;
    for (Chat &c : state.chats) {
        if (c.app != app) continue;
        any = true;
        lv_obj_t *b = button(o, "", onChatOpen, (void *)(uintptr_t)c.uid, 340, 0x1C1C1F);
        lv_obj_set_height(b, 84);
        lv_obj_set_style_radius(b, 22, 0);
        lv_obj_t *t = lv_obj_get_child(b, 0);
        lv_label_set_text(t, (c.unread ? c.name + " (" + String(c.unread) + ")" : c.name).c_str());
        lv_obj_set_style_text_color(t, lv_color_hex(c.unread ? CYAN : 0xFFFFFF), 0);
        lv_obj_t *s = label(b, ((c.lines.back().mine ? "Du: " : "") + c.lines.back().text).c_str(), &font_de_20, 0x999999);
        for (lv_obj_t *l : { t, s }) { lv_label_set_long_mode(l, LV_LABEL_LONG_DOT); lv_obj_set_size(l, 300, 24); }
        lv_obj_align(t, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_align(s, LV_ALIGN_BOTTOM_LEFT, 0, 0);
    }
    if (!any) wrapped(o, "Noch keine Chats. Hier erscheinen Nachrichten, die ab jetzt am Handy ankommen.", &font_de_20, 0xBBBBBB);
    button(o, "Zurück", onClose, nullptr, 320);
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
        char when[8];
        struct tm tmv;
        localtime_r(&m.at, &tmv);
        strftime(when, sizeof(when), "%H:%M", &tmv);
        label(b, (String(when) + (m.mine ? " an Handy übergeben" : "")).c_str(), &font_de_20, 0xAAAAAA);
        last = line;
    }
    if (!c->canReply) last = wrapped(list, "Antworten geht wieder nach der nächsten Nachricht.", &font_de_20, 0x999999);
    lv_obj_t *r = row(o);
    if (c->canReply) button(r, "Antworten", onReplyMenu, nullptr, 150, 0x1F5FAF);
    button(r, "Zurück", onClose, nullptr, 150);
    lv_obj_update_layout(o);
    if (last) lv_obj_scroll_to_view(last, LV_ANIM_OFF);
    if (c->unread) { c->unread = 0; uiMessagesChanged(); }
}
static void showMessage(const Message &m)
{
    if (Chat *c = findChatById(m.id)) { showChat(c->uid); return; }
    openChat = 0;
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
    for (int a = 0; a < APP_COUNT; a++) {
        int unread = 0;
        for (const Chat &c : state.chats) if (c.app == a) unread += c.unread;
        setText(lv_obj_get_child(chatButtons[a], 0), (String(APP_NAMES[a]) + (unread ? " " + String(unread) : String())).c_str());
    }
    lv_obj_clean(msgList);
    if (state.messages.empty()) { label(msgList, "Keine Nachrichten", &font_de_20, 0x888888); return; }
    for (size_t i = 0; i < state.messages.size(); i++) {
        const Message &m = state.messages[i];
        lv_obj_t *b = lv_btn_create(msgList);
        lv_obj_set_size(b, 350, 84);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x1C1C1F), 0);
        lv_obj_set_style_radius(b, 22, 0);
        lv_obj_set_style_border_side(b, LV_BORDER_SIDE_LEFT, 0);
        lv_obj_set_style_border_width(b, 5, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(ACCENTS[settings.accent]), 0);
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
    vibrate(VIB_MESSAGE);
    if (!settings.popup) return;
    uiWake();
    // Ist genau dieser Chat offen, die neue Nachricht dort anzeigen
    if (overlay && overlay == chatOverlay && !state.messages.empty()) {
        Chat *c = findChatById(state.messages.front().id);
        if (c && c->uid == openChat) { showChat(openChat); return; }
    }
    // Eine geöffnete Tastatur oder ein Anruf wird nicht überschrieben
    if (!overlay && !state.messages.empty()) showMessage(state.messages.front());
}

void uiShowClock() { closeOverlay(); lv_obj_set_tile_id(tv, T_CLOCK, 0, LV_ANIM_OFF); updateClock(); }
void uiShowNav() { closeOverlay(); lv_obj_set_tile_id(tv, T_NAV, 0, LV_ANIM_OFF); }
void uiShowMessages() { closeOverlay(); lv_obj_set_tile_id(tv, T_MESSAGES, 0, LV_ANIM_OFF); }

void uiGoalReached()
{
    vibrate(VIB_ALARM);
    if (!overlay) uiAlert("Tagesziel erreicht!", "Du bist heute " + String(STEP_GOAL) + " Schritte gegangen.");
}

// ---------- Anrufe ----------
static lv_obj_t *callOverlay = nullptr;
static void onCall(lv_event_t *e)
{
    vibrate(VIB_STOP);
    const char *action = (const char *)lv_event_get_user_data(e);
    bleSend(String("{\"t\":\"call\",\"n\":\"") + action + "\"}");
    closeOverlay();
}
void uiCall(const String &cmd, const String &who)
{
    vibrate(cmd == "incoming" ? VIB_CALL : VIB_STOP);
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
static void drawArrow(const String &action)
{
    // Linienzug im Feld 140 x 130, letzter Punkt ist die Pfeilspitze
    struct Shape { const char *name; int n; lv_point_t p[5]; };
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
    };
    const Shape *s = &SHAPES[0];
    for (const Shape &x : SHAPES) if (action == x.name) s = &x;
    lv_point_t abs[5];
    for (int i = 0; i < s->n; i++) abs[i] = { (lv_coord_t)(36 + s->p[i].x * 0.55f), (lv_coord_t)(52 + s->p[i].y * 0.55f) };
    setLine(navArrow, arrowPts, abs, s->n);
    lv_point_t tip = abs[s->n - 1], from = abs[s->n - 2];
    float a = atan2f(tip.y - from.y, tip.x - from.x);
    lv_point_t head[3] = {
        { (lv_coord_t)(tip.x - 20 * cosf(a - 0.75f)), (lv_coord_t)(tip.y - 20 * sinf(a - 0.75f)) }, tip,
        { (lv_coord_t)(tip.x - 20 * cosf(a + 0.75f)), (lv_coord_t)(tip.y - 20 * sinf(a + 0.75f)) } };
    setLine(navHead, headPts, head, 3);
}
void uiNavChanged()
{
    bool active = state.navText.length() || state.navDistance.length() || state.navAction.length();
    for (lv_obj_t *o : { navArrow, navHead }) {
        if (active) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
    if (active) drawArrow(state.navAction);
    lv_label_set_text(navDist, active ? state.navDistance.c_str() : "Navigation");
    lv_label_set_text(navText, active ? state.navText.c_str() : "Route in Google Maps am Handy starten.");
    lv_label_set_text(navEta, state.navEta.length() ? ("Ankunft " + state.navEta).c_str() : "");
    if (state.navEta.length()) lv_obj_clear_flag(navEta, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(navEta, LV_OBJ_FLAG_HIDDEN);
    static bool wasActive = false;
    static String lastText;
    if (active && !wasActive) lv_obj_set_tile_id(tv, T_NAV, 0, LV_ANIM_OFF);
    if (active && (!wasActive || state.navText != lastText)) { uiWake(); vibrate(VIB_SHORT); }
    lastText = state.navText;
    wasActive = active;
}
bool uiMapVisible() { return screenOn && lv_tileview_get_tile_act(tv) == tiles[T_NAV]; }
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
             : !netConnected() ? "Für die Karte braucht die Uhr WLAN, zum Beispiel den Hotspot vom Handy."
             : "Karte nicht erreichbar, neuer Versuch folgt.";
    if (bleConnected() && state.lastAt) d += "\n\nZuletzt: " + state.lastType + " vor " + String((millis() - state.lastAt) / 1000) + " s";
    setText(navInfo, d.c_str());
}
static void onZoom(lv_event_t *e)
{
    state.mapZoom = constrain(state.mapZoom + (int)(intptr_t)lv_event_get_user_data(e), 12, 18);
}
void uiMusicChanged()
{
    lv_label_set_text(musicTrack, state.track.length() ? state.track.c_str() : "Titel erscheint beim nächsten Titelwechsel");
    lv_label_set_text(musicArtist, state.artist.c_str());
}
void uiWeatherChanged() { lv_label_set_text(lblWeather, state.weather.c_str()); }
static void onMusic(lv_event_t *e)
{
    const char *n = (const char *)lv_event_get_user_data(e);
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
static lv_timer_t *connectTimer = nullptr;
static int connectTicks;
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
static void settingsChanged(bool rebuild);
static bool wifiOff()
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
    if (wifiOff()) return;
    lv_obj_t *o = openOverlay("WLAN wählen");
    scanOverlay = overlay;
    button(o, "Zurück", onClose, nullptr, 340);
    netScan();
    if (!scanTimer) scanTimer = lv_timer_create(onScanPoll, 500, nullptr);
}
static void onFilesStop(lv_event_t *) { filesStop(); closeOverlay(); }
static void onFiles(lv_event_t *e)
{
    if (wifiOff()) return;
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
static const char *AI_HELP = "Frag etwas: sprechen oder tippen.\n\nDie Uhr braucht dafür WLAN. Fragen und Aufnahmen gehen an Google.";
static bool aiReady()
{
    if (wifiOff()) return false;
    if (!aiHasKey()) {
        uiAlert("Schlüssel fehlt", "1. Am Handy auf aistudio.google.com einen API-Schlüssel erstellen und kopieren\n"
                                   "2. Uhr: Mehr, Dateien über WLAN oder Hotspot\n3. Adresse am Handy öffnen und den Schlüssel bei Gemini einfügen");
        return false;
    }
    if (aiPhase() != AI_IDLE) { uiAlert("Bitte warten", "Die letzte Anfrage läuft noch."); return false; }
    return true;
}
static void onRecDone(lv_event_t *) { aiFinish(); }
static void openRecorder(AiKind kind)
{
    if (!aiReady()) return;
    if (!aiStartVoice(kind)) { uiAlert("Fehler", "Aufnahme nicht möglich."); return; }
    lv_obj_t *o = openOverlay(kind == AI_ASK ? "Frage sprechen" : "Antwort sprechen");
    recOverlay = overlay;
    recTime = wrapped(o, "Jetzt sprechen", &font_de_28, CYAN);
    recBar = lv_bar_create(o);
    lv_obj_set_size(recBar, 300, 24);
    lv_bar_set_range(recBar, 0, 100);
    lv_obj_set_style_bg_color(recBar, lv_color_hex(ACCENTS[settings.accent]), LV_PART_INDICATOR);
    recButton = button(o, "Fertig", onRecDone, nullptr, 320, 0x1E7F3C);
    lv_obj_set_height(recButton, 90);
    button(o, "Abbrechen", onClose, nullptr, 320, 0x6B1F1F);
}
static void onSpeakReply(lv_event_t *) { openRecorder(AI_REPLY); }
static void onSpeakAsk(lv_event_t *) { openRecorder(AI_ASK); }
static void askTyped(const String &question)
{
    if (!question.length()) return;
    if (aiStartText(question)) showAi(question.c_str(), "Gemini denkt nach...", 0x999999);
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
static void onSpokenEdit(lv_event_t *) { askText("Antwort", sendReply, spoken.c_str()); }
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
    wrapped(o, "1. In Gadgetbridge die Uhr trennen\n2. Am PC tools/update.html in Chrome öffnen\n3. Firmware-Datei wählen und senden");
    otaLabel = wrapped(o, "Bereit", &font_de_28, CYAN);
    button(o, "Beenden", onClose, nullptr, 320, 0x6B1F1F);
    otaOverlay = overlay;
    otaEnable(true);
}

// ---------- Zifferblatt: Sportuhr mit Digitalfenstern, Zeiger darüber ----------
static lv_obj_t *line(lv_obj_t *parent, lv_point_t *pts, int width, uint32_t color)
{
    lv_obj_t *l = lv_line_create(parent);
    lv_obj_set_style_line_width(l, width, 0);
    lv_obj_set_style_line_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    if (pts) { lv_point_t a[2] = { pts[0], pts[1] }; setLine(l, pts, a, 2); }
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
    lv_obj_t *plate = box(t, 250, 36, 18, 0x141416, accent, 2);
    place(plate, 0, -222);
    lblSteps = label(plate, "SMARTWATCH", &font_de_20, accent);
    lv_obj_center(lblSteps);
    plate = box(t, 260, 34, 17, 0x141416, accent, 2);
    place(plate, 0, 222);
    lblWeather = label(plate, state.weather.c_str(), &font_de_20, accent);
    lv_label_set_long_mode(lblWeather, LV_LABEL_LONG_DOT);
    lv_obj_set_size(lblWeather, 236, 24);
    lv_obj_set_style_text_align(lblWeather, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(lblWeather);

    place(box(t, 372, 372, LV_RADIUS_CIRCLE, 0x0C0C0E, 0x3A3A40, 4), 0, 0);
    stepsArc = lv_arc_create(t);                                       // Ring um das Zifferblatt: Tagesziel Schritte
    lv_obj_set_size(stepsArc, 388, 388);
    lv_arc_set_rotation(stepsArc, 270);
    lv_arc_set_bg_angles(stepsArc, 0, 360);
    lv_arc_set_range(stepsArc, 0, 200);
    lv_arc_set_value(stepsArc, 0);
    lv_obj_remove_style(stepsArc, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(stepsArc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(stepsArc, 7, LV_PART_MAIN);
    lv_obj_set_style_arc_width(stepsArc, 7, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(stepsArc, lv_color_hex(0x26262A), LV_PART_MAIN);
    lv_obj_set_style_arc_color(stepsArc, lv_color_hex(CYAN), LV_PART_INDICATOR);
    place(stepsArc, 0, 0);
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
    static const int WIDTHS[5] = { 14, 11, 4, 3, 3 };
    for (int i = 0; i < 5; i++) hands[i] = line(t, nullptr, WIDTHS[i], (i == 2 || i == 3) ? 0xFFFFFF : accent);
    if (!settings.seconds || settings.saver) lv_obj_add_flag(hands[4], LV_OBJ_FLAG_HIDDEN);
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
    if (settings.saver) status += "ECO";
    setText(lblStatus, status.c_str());
    lv_arc_set_value(batteryArc, state.battery < 0 ? 0 : state.battery);
    if (state.battery >= 0) lv_label_set_text_fmt(lblBattery, "%d%%", state.battery);
    lv_label_set_text_fmt(lblCount, "%d", (int)state.messages.size());
    if (state.steps >= 0) {
        setText(lblSteps, ("Schritte " + String(state.steps) + "/" + String(STEP_GOAL)).c_str());
        int part = min(200, state.steps / (STEP_GOAL / 200));
        if (lv_arc_get_value(stepsArc) != part) lv_arc_set_value(stepsArc, part);
    }
    if (now < 1700000000) { lv_label_set_text(lblDate, "--"); return; }
    int hour = settings.hour24 ? tm.tm_hour : (tm.tm_hour + 11) % 12 + 1;
    lv_label_set_text_fmt(lblTime, "%02d:%02d", hour, tm.tm_min);
    if (settings.hour24) lv_label_set_text_fmt(lblSec, "%02d", tm.tm_sec);
    else lv_label_set_text(lblSec, tm.tm_hour < 12 ? "AM" : "PM");
    lv_label_set_text_fmt(lblDate, "%s %02d.%02d", DAYS[tm.tm_wday], tm.tm_mday, tm.tm_mon + 1);
    float h = (tm.tm_hour % 12 + tm.tm_min / 60.0f) / 12, m = (tm.tm_min + tm.tm_sec / 60.0f) / 60;
    const lv_point_t c = { CX, CY };
    const lv_point_t ends[5][2] = { { c, polar(h, 105) }, { c, polar(m, 148) }, { polar(h, 45), polar(h, 98) },
                                    { polar(m, 45), polar(m, 141) }, { c, polar(tm.tm_sec / 60.0f, 165) } };
    for (int i = 0; i < 5; i++) setLine(hands[i], handPts[i], ends[i], 2);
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
    bool onSpeed = lv_tileview_get_tile_act(tv) == tiles[T_SPEED];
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
static void applyPower()
{
    setBrightness(settings.saver ? min(settings.brightness, 30) : settings.brightness);
    netEnable(settings.wifi && !settings.saver);
    setCpuFrequencyMhz(settings.saver ? 80 : 240);
}
static void buildSettings();
// Display aus: alles abschalten oder verlangsamen, Bluetooth bleibt für Nachrichten an
static void sleepMode(bool sleep)
{
    lv_indev_t *touch = lv_indev_get_next(nullptr);
    if (touch && sleep) lv_timer_pause(touch->driver->read_timer);    // Antippen weckt nicht, nur die BOOT-Taste
    if (touch && !sleep) {
        lv_indev_reset(touch, nullptr);
        lv_indev_wait_release(touch);                                 // aufliegender Finger löst nichts aus
        lv_timer_resume(touch->driver->read_timer);
    }
    lv_timer_set_period(tickTimer, sleep ? 200 : 100);
    if (sleep) {
        setCpuFrequencyMhz(80);                                       // WLAN schaltet tick() aus
    } else {
        applyPower();
    }
}
static void settingsChanged(bool rebuild)
{
    applyPower();
    bool saved = settingsSave();
    buildClock(tiles[T_CLOCK]);
    updateClock();
    for (int i = 0; i < T_COUNT; i++)
        if (titles[i]) lv_obj_set_style_text_color(titles[i], lv_color_hex(ACCENTS[settings.accent]), 0);
    uiMessagesChanged();
    if (rebuild) lv_async_call([](void *) { buildSettings(); }, nullptr);   // nicht während des eigenen Ereignisses löschen
    static bool warned = false;
    if (!saved && !warned) { warned = true; uiAlert("Nicht gespeichert", "Keine SD-Karte gefunden. Die Einstellungen gelten nur bis zum Neustart."); }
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
    lv_obj_set_style_bg_color(sw, lv_color_hex(ACCENTS[settings.accent]), (lv_style_selector_t)LV_PART_INDICATOR | LV_STATE_CHECKED);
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
    info->text = label(c, "", &font_de_20, ACCENTS[settings.accent]);
    lv_label_set_text_fmt(info->text, "%d %s", *info->value, info->unit);
    lv_obj_align(info->text, LV_ALIGN_TOP_RIGHT, -20, 18);
    lv_obj_t *s = lv_slider_create(c);
    lv_obj_set_size(s, 290, 16);
    lv_obj_align(s, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_obj_set_ext_click_area(s, 20);
    lv_slider_set_range(s, lo / info->step, hi / info->step);
    lv_slider_set_value(s, *info->value / info->step, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s, lv_color_hex(ACCENTS[settings.accent]), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s, lv_color_white(), LV_PART_KNOB);
    lv_obj_add_event_cb(s, onSlider, LV_EVENT_VALUE_CHANGED, info);
    lv_obj_add_event_cb(s, onSlider, LV_EVENT_RELEASED, info);
}
static void onColor(lv_event_t *e)
{
    settings.accent = (int)(intptr_t)lv_event_get_user_data(e);
    settingsChanged(true);
}
static void buildSettings()
{
    static SliderInfo brightness = { &settings.brightness, 5, "%", nullptr };
    static SliderInfo timeout = { &settings.timeout, 5, "s", nullptr };
    lv_obj_clean(settingsList);
    slider("Helligkeit", &brightness, 10, 100);
    slider("Display aus nach", &timeout, 10, 120);
    toggle("Energiesparmodus", &settings.saver);
    toggle("WLAN", &settings.wifi);
    toggle("Nachrichten anzeigen", &settings.popup);
    toggle("Vibration", &settings.vibration);
    lv_obj_t *c = card("Farbe", 112);
    for (int i = 0; i < ACCENT_COUNT; i++) {
        lv_obj_t *d = lv_btn_create(c);
        lv_obj_set_size(d, 50, 50);
        lv_obj_align(d, LV_ALIGN_BOTTOM_LEFT, 30 + i * 80, -10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(ACCENTS[i]), 0);
        lv_obj_set_style_border_width(d, i == settings.accent ? 4 : 0, 0);
        lv_obj_set_style_border_color(d, lv_color_white(), 0);
        lv_obj_add_event_cb(d, onColor, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    toggle("Sekundenzeiger", &settings.seconds);
    toggle("Digitalzeit", &settings.digital);
    toggle("24-Stunden-Format", &settings.hour24);
    toggle("Tempo in mph", &settings.mph);
    lv_obj_t *note = wrapped(settingsList, "Energiesparen: dunkler, früher aus, WLAN aus, langsamerer Prozessor.", &font_de_20, 0x888888);
    lv_obj_set_width(note, 320);
}

// ---------- Takt: Anzeige, Timer, Display aus ----------
static volatile bool bootPressed = false;
static void pollBoot(void *)                      // alle 20 ms, unabhängig von LVGL: auch kurzes Drücken zählt
{
    static uint8_t history = 0xFF;                // 1 = losgelassen
    history = history << 1 | digitalRead(0);
    if ((history & 0x0F) == 0x0C) bootPressed = true;   // zweimal los, dann zweimal gedrückt
}
void uiBootButton() { bootPressed = true; }

static void tick(lv_timer_t *)
{
    static uint32_t lastSecond = 0;
    updateSpeed();
    updateRecorder();
    lv_obj_t *act = lv_tileview_get_tile_act(tv);
    static lv_obj_t *lastAct = nullptr;
    if (act != lastAct) {                                   // Punkte unten
        lastAct = act;
        for (int i = 0; i < T_COUNT; i++) {
            lv_obj_set_style_bg_color(dots[i], lv_color_hex(tiles[i] == act ? 0xFFFFFF : 0x55555A), 0);
            lv_obj_set_width(dots[i], tiles[i] == act ? 18 : 8);
        }
    }
    int timeout = settings.saver ? min(settings.timeout, 10) : settings.timeout;
    if (otaOverlay) {                                       // Update-Modus: wach bleiben
        if (overlay != otaOverlay) { otaOverlay = nullptr; otaEnable(false); }
        else {
            uiWake();
            if (otaPercent() >= 0) lv_label_set_text_fmt(otaLabel, "Empfange... %d %%", otaPercent());
        }
    }
    bool toggle = bootPressed;
    bootPressed = false;
    if (screenOn && (toggle || lv_disp_get_inactive_time(nullptr) > (uint32_t)timeout * 1000)) {
        if (aiPhase() == AI_RECORDING) aiCancel();                    // nicht im Dunkeln weiter aufnehmen
        screenOn = false;
        setScreen(false);
        sleepMode(true);
    } else if (toggle && !screenOn) {
        screenOn = true;
        uiWake();
        sleepMode(false);
        setScreen(true);
        lv_obj_invalidate(lv_scr_act());
    }
    if (!screenOn && !filesActive() && aiPhase() == AI_IDLE) netEnable(false);   // laufende Anfrage noch beenden
    if (screenOn && time(nullptr) != lastSecond) {
        lastSecond = time(nullptr);
        updateClock();
        setText(wifiLabel, netStatus().c_str());
        if (act == tiles[T_NAV]) uiMapChanged();
    }
    uint32_t ms = swSum + (swRunning ? millis() - swStart : 0);
    char buf[16];
    snprintf(buf, sizeof(buf), "%02u:%02u.%u", (unsigned)(ms / 60000), (unsigned)(ms / 1000 % 60), (unsigned)(ms / 100 % 10));
    setText(swLabel, buf);
    uint32_t left = cdLeft;
    if (cdRunning) {
        int32_t rest = cdEnd - millis();
        left = rest > 0 ? (rest + 999) / 1000 : 0;
        if (rest <= 0) { cdRunning = false; cdLeft = cdSeconds; uiAlert("Timer", "Die Zeit ist abgelaufen."); vibrate(VIB_ALARM); }
    }
    snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)(left / 60), (unsigned)(left % 60));
    setText(cdLabel, buf);
}

void uiBegin(void (*screenPower)(bool), void (*brightness)(int))
{
    setScreen = screenPower;
    setBrightness = brightness;
    applyPower();
    pinMode(0, INPUT_PULLUP);
    esp_timer_create_args_t boot = {};
    boot.callback = pollBoot;
    boot.name = "boot";
    esp_timer_handle_t bootTimer;
    if (esp_timer_create(&boot, &bootTimer) == ESP_OK) esp_timer_start_periodic(bootTimer, 20000);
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
    lv_obj_t *apps = row(p);
    for (int a = 0; a < APP_COUNT; a++)
        chatButtons[a] = button(apps, APP_NAMES[a], onChatList, (void *)(intptr_t)a, 165, APP_COLORS[a]);
    msgList = lv_obj_create(p);
    lv_obj_remove_style_all(msgList);
    lv_obj_set_size(msgList, 362, 306);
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
    navDist = label(p, "", &font_de_28, 0xFF9A3C);
    lv_obj_set_pos(navDist, 128, 34);
    navText = label(p, "");
    lv_label_set_long_mode(navText, LV_LABEL_LONG_DOT);
    lv_obj_set_size(navText, 254, 54);
    lv_obj_set_pos(navText, 128, 72);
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
    button(p, LV_SYMBOL_DOWNLOAD " Update über Bluetooth", onUpdateMode, nullptr, 340);

    p = page(tiles[T_SETTINGS], "Einstellungen");
    settingsList = lv_obj_create(p);
    lv_obj_remove_style_all(settingsList);
    lv_obj_set_size(settingsList, 362, 370);
    lv_obj_set_flex_flow(settingsList, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(settingsList, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(settingsList, 10, 0);
    buildSettings();

    // Seitentitel merken (Farbwechsel) und Seitenpunkte anlegen
    for (int i = 0; i < T_COUNT; i++)
        if (i != T_CLOCK && i != T_NAV) titles[i] = lv_obj_get_child(tiles[i], 0);
    lv_obj_t *bar = lv_obj_create(scr);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, LV_SIZE_CONTENT, 10);
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 7, 0);
    lv_obj_align(bar, LV_ALIGN_BOTTOM_MID, 0, -6);
    for (int i = 0; i < T_COUNT; i++) dots[i] = box(bar, 8, 8, 4, 0x55555A, 0, 0);

    uiMessagesChanged();
    uiNavChanged();
    uiMusicChanged();
    tickTimer = lv_timer_create(tick, 100, nullptr);
}
