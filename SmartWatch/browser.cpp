// App „Browser“: Webseiten direkt über das WLAN der Uhr lesen, ohne Handy. Laden: webload.cpp, zerlegen: web.cpp
// Eine Seite wird nicht aus Bausteinen von LVGL gebaut, sondern in Zeilen gelegt und gezeichnet: Lange Artikel wären sonst zu gross.
// Eine Anzeigefläche darf höchstens 8191 Punkte hoch sein, darum gibt es lange Seiten in Teilen.
#include <Preferences.h>
#include "lvgl_v8_port.h"
#include "ui_kit.h"
#include "webload.h"

using std::string;
static const uint32_t GREY = 0x9AA3AB, BLUE = 0x1F5FAF, LINK = 0x6CB4FF, PRESSED = 0x27496B;
static const int VIEW_W = 358, PART_H = 6000, TOP = 40, BAR_Y = 432;      // oben bleibt Platz für den Akku
static const size_t MAX_VISITS = 20, MAX_FAVORITES = 12;

struct Position { uint32_t block, at; };          // at: Stelle in WebPage::text
struct Visit { string url, title; bool post; size_t part; int scroll; };
static std::vector<Visit> visits;                 // der letzte ist die offene Seite
static WebPage *shown = nullptr;                  // gehört zum letzten Besuch
static enum Screen { HOME, PAGE, TROUBLE } screen = HOME;
static string troubleText, troubleUrl, troubleDetail;
static bool troubleWifi, troublePlain;            // WLAN wählen oder unverschlüsselt versuchen anbieten

enum Going { FORWARD, BACK, AGAIN, ACT };             // ACT: etwas in der offenen Seite tun, JavaScript entscheidet, was daraus wird
static WebLoad *waiting = nullptr, *running = nullptr;            // noch nicht begonnen / im Netz
static Going going;
static int fieldAsked = -1;                       // gerade offenes Eingabefeld
static unsigned fieldPage;
static unsigned ticket = 0, pictureTicket = 0, pageNumber = 0;
static uint32_t askedAt;
static bool active = false, rebuild = false;
static lv_obj_t *scroller, *view, *note, *reloadLabel, *pictureNote;
static int backTo = 0;                            // so weit war die Seite gescrollt
static bool early = false;                        // gezeigt ist die Seite ohne JavaScript, die richtige kommt gleich
static int anchor = -1;                           // diese Stelle von view soll oben stehen
static struct { size_t part; int scroll, landed; } wanted;        // Zurück: wo man war, falls die Seite ohne JavaScript noch kürzer ist

static string host(const string &url) { WebUrl u; return webSplit(url, u) ? !u.host.compare(0, 4, "www.") ? u.host.substr(4) : u.host : url; }

// ---------- Favoriten und Suche: bleiben im Flash der Uhr ----------
struct Favorite { string url, title; };
static std::vector<Favorite> favorites;
static int engine = 0;
static bool large = false;                        // grosse Schrift
static bool scripts = true;                       // JavaScript
static const struct { const char *name, *url; } ENGINES[] = {
    { "DuckDuckGo", "https://lite.duckduckgo.com/lite/?q=" }, { "Wikipedia", "https://de.wikipedia.org/w/index.php?search=" } };
static Preferences prefs;
static void favoritesLoad()
{
    static bool loaded = false;
    if (loaded) return;
    loaded = true;
    prefs.begin("browser");
    engine = prefs.getString("suche", "0") == "1";
    large = prefs.getString("schrift", "0") == "1";
    scripts = prefs.getString("js", "1") == "1";
    const string all = prefs.getString("favoriten", "https://de.wikipedia.org/\tWikipedia\nhttps://www.tagesschau.de/\tTagesschau\n").c_str();
    for (size_t at = 0; at < all.size();) {
        const size_t end = min(all.size(), all.find('\n', at)), tab = all.find('\t', at);
        if (tab < end) favorites.push_back({ all.substr(at, tab - at), all.substr(tab + 1, end - tab - 1) });
        at = end + 1;
    }
}
static void favoritesSave()
{
    string all;
    for (const Favorite &f : favorites) all += f.url + "\t" + f.title + "\n";
    prefs.putString("favoriten", all.c_str());
}
static int favoriteOf(const string &url)
{
    for (size_t i = 0; i < favorites.size(); i++) if (favorites[i].url == url) return i;
    return -1;
}

// ---------- Zeilen einer Seite ----------
struct Piece { uint32_t at; uint16_t length; int16_t x, w; int link; };
struct Line { int y, h; uint32_t first; uint16_t count; WebKind kind; int16_t x; bool head; uint32_t block; };
static std::vector<Piece> pieces;
static std::vector<Line> lines;
static std::vector<Position> parts;               // Anfang jedes Teils, soweit bekannt
static bool more;                                 // nach diesem Teil geht es weiter
static int viewH;
static struct { int line, link; } touched = { -1, -1 };

static const lv_font_t *fontOf(WebKind k) { return k == W_TITLE || (large && k < W_IMAGE) ? &font_de_28 : &font_de_20; }
static uint32_t decodeAt(const string &s, uint32_t &p)            // web.cpp schreibt nur gültige Zeichen bis drei Bytes
{
    const uint8_t c = s[p];
    const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : 3;
    uint32_t v = n == 1 ? c : c & (n == 2 ? 31 : 15);
    for (int i = 1; i < n; i++) v = v << 6 | ((uint8_t)s[p + i] & 63);
    p += n;
    return v;
}
// Einen Absatz ab from umbrechen, bis die Höhe reicht. Liefert, wo es weitergeht
static uint32_t wrap(const WebBlock &b, uint32_t index, uint32_t from, int x0, int width)
{
    const string &s = shown->text;
    const lv_font_t *font = fontOf(b.kind);
    const int height = lv_font_get_line_height(font) + 3;
    uint32_t p = b.start;
    int link = -1;
    auto marker = [&]() {
        if (s[p] == LINK_ON) { link = webLinkNumber(&s[p + 1]); p += 4; return true; }
        if (s[p] == LINK_OFF) { link = -1; p++; return true; }
        return false;
    };
    while (p < from) if (!marker()) p++;
    bool first = p == b.start;
    while (p < b.end && viewH < PART_H) {
        const size_t begin = pieces.size();
        struct { bool ok; uint32_t p; int link; size_t count; uint16_t length; int16_t w; } stop = {};
        int x = 0;
        while (p < b.end) {
            if (marker()) continue;
            const uint32_t at = p;
            const uint32_t c = decodeAt(s, p);
            if (c == '\n') break;
            if (c == ' ' && !x && b.kind != W_CODE) continue;
            const int w = lv_font_get_glyph_width(font, c, 0);
            auto keep = [&](uint32_t next) { stop = { true, next, link, pieces.size(), 0, 0 }; if (pieces.size() > begin) { stop.length = pieces.back().length; stop.w = pieces.back().w; } };
            if (c == ' ') keep(p);
            if (x + w > width && x) {
                p = at;
                if (!stop.ok || (c != ' ' && stop.count == begin)) break;
                p = stop.p;
                link = stop.link;
                pieces.resize(stop.count);
                if (pieces.size() > begin) { pieces.back().length = stop.length; pieces.back().w = stop.w; }
                break;
            }
            if (pieces.size() == begin || pieces.back().link != link || pieces.back().at + pieces.back().length != at || pieces.back().length > 120)
                pieces.push_back({ at, 0, (int16_t)(x0 + x), 0, link });
            pieces.back().length += p - at;
            pieces.back().w += w;
            x += w;
            if (c == '-' || c == '/') keep(p);
        }
        lines.push_back({ viewH, height, (uint32_t)begin, (uint16_t)(pieces.size() - begin), b.kind, (int16_t)x0, first, index });
        first = false;
        viewH += height;
    }
    return p;
}
static void layout(size_t part)                   // einen Teil der Seite in Zeilen legen
{
    pieces.clear();
    lines.clear();
    touched = { -1, -1 };
    viewH = 0;
    more = false;
    Position pos = parts[part];
    while (pos.block < shown->blocks.size()) {
        const WebBlock &b = shown->blocks[pos.block];
        const uint32_t from = max(pos.at, b.start);
        if (viewH) viewH += b.kind == W_TITLE || b.kind == W_HEAD ? 22 : b.kind == W_CODE || b.kind == W_ITEM ? 8 : 14;
        if (viewH >= PART_H) { more = true; break; }
        if (b.kind == W_RULE) { lines.push_back({ viewH, 9, (uint32_t)pieces.size(), 0, b.kind, 0, true, pos.block }); viewH += 9; }
        else if (b.kind >= W_IMAGE) { lines.push_back({ viewH, 56, (uint32_t)pieces.size(), 0, b.kind, 0, true, pos.block }); viewH += 56; }
        else {
            const int in = b.kind == W_ITEM ? 18 + b.indent * 14 : b.kind == W_QUOTE ? 16 : 0;
            const uint32_t to = wrap(b, pos.block, from, in, VIEW_W - in);
            if (to < b.end) { pos.at = to; more = true; break; }
        }
        pos = { pos.block + 1, 0 };
    }
    if (more && parts.size() == part + 1) parts.push_back(pos);
}

static void drawText(lv_draw_ctx_t *ctx, const lv_draw_label_dsc_t &d, int x, int y, int w, const char *text)
{
    const lv_area_t a = { (lv_coord_t)x, (lv_coord_t)y, (lv_coord_t)(x + w - 1), (lv_coord_t)(y + lv_font_get_line_height(d.font) - 1) };
    lv_draw_label(ctx, &d, &a, text, nullptr);
}
static string fitting(const string &s, int width)                 // auf eine Zeile kürzen
{
    int w = 0;
    for (uint32_t p = 0; p < s.size();) {
        const uint32_t at = p;
        w += lv_font_get_glyph_width(&font_de_20, decodeAt(s, p), 0);
        if (w > width) return s.substr(0, at) + "...";
    }
    return s;
}
static string caption(const WebBlock &b)          // Aufschrift von Bild, Feld und Taste
{
    if (b.kind != W_FIELD) return shown->text.substr(b.start, b.end - b.start);
    const WebField &f = shown->fields[b.ref];
    return !f.value.empty() ? f.value : !f.hint.empty() ? f.hint : "Eingabe";
}
static void onDrawView(lv_event_t *e)
{
    if (!shown) return;
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(e);
    lv_area_t o;
    lv_obj_get_coords(lv_event_get_target(e), &o);
    const int top = ctx->clip_area->y1 - o.y1, bottom = ctx->clip_area->y2 - o.y1;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.flag = LV_TEXT_FLAG_EXPAND;
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    auto rect = [&](int x, int y, int w, int h) {
        const lv_area_t a = { (lv_coord_t)(o.x1 + x), (lv_coord_t)(o.y1 + y), (lv_coord_t)(o.x1 + x + w - 1), (lv_coord_t)(o.y1 + y + h - 1) };
        lv_draw_rect(ctx, &r, &a);
    };
    auto from = std::lower_bound(lines.begin(), lines.end(), top, [](const Line &l, int y) { return l.y + l.h <= y; });
    for (; from != lines.end() && from->y <= bottom; ++from) {
        const Line &l = *from;
        const WebBlock &b = shown->blocks[l.block];
        const bool down = touched.line == from - lines.begin();
        r.radius = 0;
        r.border_width = 0;
        r.bg_opa = LV_OPA_COVER;
        d.font = fontOf(l.kind);
        d.decor = LV_TEXT_DECOR_NONE;
        if (l.kind == W_RULE) { r.bg_color = lv_color_hex(0x3A3A40); rect(0, l.y + 4, VIEW_W, 1); continue; }
        if (l.kind >= W_IMAGE) {
            r.radius = l.kind == W_IMAGE ? 14 : 28;
            r.bg_color = lv_color_hex(l.kind == W_SUBMIT ? down ? 0x2F7FDF : BLUE : down ? 0x34343A : 0x1A1A1E);
            if (l.kind == W_FIELD) { r.border_width = 2; r.border_color = lv_color_hex(0x5A5A62); }
            rect(0, l.y, VIEW_W, l.h);
            const char *icon = l.kind == W_IMAGE ? LV_SYMBOL_IMAGE : l.kind == W_FIELD ? LV_SYMBOL_EDIT : nullptr;
            d.color = lv_color_hex(GREY);
            if (icon) drawText(ctx, d, o.x1 + 18, o.y1 + l.y + 16, 30, icon);
            const string s = fitting(caption(b), icon ? 270 : 310);
            const int x = icon ? 52 : (VIEW_W - lv_txt_get_width(s.c_str(), s.size(), d.font, 0, LV_TEXT_FLAG_EXPAND)) / 2;
            const bool empty = l.kind == W_FIELD && shown->fields[b.ref].value.empty();
            d.color = lv_color_hex(empty || l.kind == W_IMAGE ? 0xC8C8CC : 0xFFFFFF);
            drawText(ctx, d, o.x1 + x, o.y1 + l.y + 16, 320, s.c_str());
            continue;
        }
        if (l.kind == W_QUOTE) { r.bg_color = lv_color_hex(0x5A5A62); rect(2, l.y, 3, l.h); }
        if (l.kind == W_ITEM && l.head) { d.color = lv_color_hex(GREY); drawText(ctx, d, o.x1 + l.x - 14, o.y1 + l.y + 1, 14, "\xE2\x80\xA2"); }
        for (size_t i = l.first; i < l.first + l.count; i++) {
            const Piece &p = pieces[i];
            if (p.link >= 0 && p.link == touched.link) { r.radius = 5; r.bg_color = lv_color_hex(PRESSED); rect(p.x - 2, l.y, p.w + 4, l.h - 1); }
            d.color = lv_color_hex(p.link >= 0 ? LINK : l.kind == W_HEAD ? accentColor() : l.kind == W_CODE ? 0xD6D6A8 : l.kind == W_QUOTE ? 0xC8C8CC : 0xF2F2F2);
            d.decor = p.link >= 0 ? LV_TEXT_DECOR_UNDERLINE : LV_TEXT_DECOR_NONE;
            drawText(ctx, d, o.x1 + p.x, o.y1 + l.y + 1, p.w + 8, shown->text.substr(p.at, p.length).c_str());
        }
    }
}

// ---------- Laden ----------
static void load(const string &url, Going how, const string &body = "", bool image = false)
{
    if (uiWifiOff()) return;
    delete waiting;
    if (running) running->cancel = true;
    waiting = new WebLoad();
    waiting->url = url;
    waiting->body = body;
    waiting->image = image;
    waiting->script = scripts;
    early = false;
    waiting->ticket = ++ticket;
    going = how;
    askedAt = millis();
}
static void stop()
{
    delete waiting;
    waiting = nullptr;
    if (running) running->cancel = true;
    ticket++;
    early = false;
    if (screen == TROUBLE && troubleText.empty()) { troubleText = "Abgebrochen."; rebuild = true; }
}
static bool loading() { return waiting || (running && running->ticket == ticket); }
// In der laufenden Seite etwas antippen (0), eintippen (1) oder auswählen (2)
static void act(int what, int kind, const string &typed = "")
{
    if (loading() || !shown || what < 0 || visits.empty()) return;             // eins nach dem anderen, danach stimmen die Nummern nicht mehr
    load(visits.back().url, ACT);
    if (!waiting) return;
    waiting->act = what;
    waiting->actKind = kind;
    waiting->typed = typed;
    waiting->live = shown->live;
}
static void remember()                            // wo man auf der offenen Seite war
{
    if (screen == PAGE && scroller && !visits.empty()) visits.back().scroll = lv_obj_get_scroll_y(scroller);
}
static void trouble(const string &url, const char *text, bool wifi = false, bool plain = false, const string &detail = "")
{
    if (pictureNote) { setText(pictureNote, text); return; }
    remember();
    screen = TROUBLE;
    troubleUrl = url;
    troubleText = text;
    troubleWifi = wifi;
    troublePlain = plain;
    troubleDetail = detail;
    rebuild = true;
}
static void forgetPage()
{
    delete shown;
    shown = nullptr;
    std::vector<Piece>().swap(pieces);
    std::vector<Line>().swap(lines);
    parts.clear();
}
static void showPicture(const char *title)        // das Bild selbst kommt mit pictureData()
{
    lv_obj_t *o = openOverlay(title);
    pictureNote = pictureBegin(o, "Bild wird geladen...");
    lv_obj_add_event_cb(pictureNote, [](lv_event_t *e) {
        if (lv_event_get_target(e) != pictureNote) return;
        pictureNote = nullptr;
        if (loading() && ticket == pictureTicket) stop();         // geschlossen, bevor das Bild da war
    }, LV_EVENT_DELETE, nullptr);
}
static string plainBlock(const WebPage &p, size_t i)              // Text ohne die Nummern der Verweise
{
    const WebBlock &b = p.blocks[i];
    string s;
    for (uint32_t k = b.start; k < b.end; k++) if (p.text[k] == LINK_ON) k += 3; else if (p.text[k] != LINK_OFF) s += p.text[k];
    return s;
}
static int blockLike(const WebPage &old, size_t i)                // wo steht dieser Absatz jetzt? -1 = nirgends
{
    const string s = plainBlock(old, i);
    const int n = shown->blocks.size();
    if (s.size() < 3) return -1;
    for (int d = 0; d < n; d++) for (const int k : { (int)i - d, (int)i + d })
        if (k >= 0 && k < n && shown->blocks[k].kind == old.blocks[i].kind && plainBlock(*shown, k) == s) return k;
    return -1;
}
// Die Seite austauschen, ohne dass der Text unter dem Finger wegspringt
static void swapPage(WebPage *page)
{
    remember();
    WebPage *old = shown;
    Visit &v = visits.back();
    const bool back = early && going == BACK && screen == PAGE && v.scroll == wanted.landed;          // seit dem Zurück hat niemand gescrollt
    const int top = v.scroll - (view ? lv_obj_get_y(view) : 0);
    uint32_t block = 0;
    int row = 0, offset = 0;
    shown = page;
    bool found = false;
    if (!back && top > 0) for (size_t i = 0; i < lines.size() && !found; i++) {
        const Line &l = lines[i];
        if (l.y + l.h <= top || (i && !l.head && l.y > top)) continue;
        const int to = blockLike(*old, l.block);
        if (to < 0) continue;
        found = true;
        block = to;
        offset = top - l.y;
        for (size_t k = i; k && lines[k - 1].block == l.block; k--) row++;
    }
    if (back) { v.scroll = wanted.scroll; v.part = wanted.part; }
    const size_t last = v.part;
    parts = { { 0, 0 } };
    size_t part = 0;
    do layout(part); while (more && (found ? lines.empty() || lines.back().block < block : part < last) && ++part);
    v.part = part;
    backTo = v.scroll;
    if (found) for (size_t i = 0; i < lines.size(); i++) if (lines[i].block == block) {
        while (row && i + 1 < lines.size() && lines[i + 1].block == block) { i++; row--; }
        anchor = max(0, lines[i].y + offset);
        break;
    }
    // Wer gerade etwas eintippt, soll im selben Feld weiterschreiben
    if (fieldPage == pageNumber && fieldAsked >= 0 && fieldAsked < (int)old->fields.size()) {
        const WebField f = old->fields[fieldAsked];
        fieldAsked = -1;
        for (size_t i = 0; i < shown->fields.size() && fieldAsked < 0; i++) if (shown->fields[i].name == f.name && shown->fields[i].hint == f.hint) fieldAsked = i;
        fieldPage++;
    }
    pageNumber++;
    delete old;
}
void webArrived(WebLoad *job)
{
    if (!job->early) running = nullptr;
    if (job->ticket != ticket || job->cancel || !active) { delete job; return; }
    if (job->image) {
        if (!job->error && !pictureNote && !overlay && uiBrowserVisible()) { showPicture("Bild"); button(overlay, "Zurück", onClose, nullptr, 320); }        // die Adresse war ein Bild
        if (job->error) trouble(job->url, job->error, false, false, job->detail);
        else if (pictureNote) { pictureData(job->data, job->size); job->data = nullptr; }
    } else if (job->gone && shown && !visits.empty()) {
        if (visits.back().post) uiAlert("Browser", "Diese Seite ist die Antwort auf eine Eingabe und läuft nicht mehr. Geh zurück und schick sie noch einmal ab.");
        else { remember(); load(visits.back().url, AGAIN); uiAlert("Browser", "Die Seite wird neu geladen. Tippe danach noch einmal."); }
    } else if (job->error && shown && (job->replaces || going == ACT)) uiAlert("Browser", job->error);
    else if (!job->error && !job->page) early = false;            // JavaScript hat nichts gebracht, die Seite davor bleibt
    else if (job->error) trouble(job->url, job->error, false, job->unreachable && !job->url.compare(0, 8, "https://") && job->body.empty(), job->detail);
    else {
        const string title = job->page->title.empty() ? host(job->url) : job->page->title, notice = job->page->notice;
        const auto path = [](const string &s) { return s.substr(0, s.find('?')); };
        const bool acted = going == ACT && shown && job->page->live && job->page->live == shown->live;
        if (shown && !visits.empty() && (job->replaces || acted) && path(visits.back().url) == path(job->url)) {
            swapPage(job->page);
            if (job->replaces) visits.back().post = !job->body.empty();
            visits.back().url = job->url;
            visits.back().title = title;
        } else {
            remember();
            forgetPage();
            shown = job->page;
            pageNumber++;
            const Visit now = { job->url, title, !job->body.empty(), 0, 0 };
            if (visits.empty() || (!job->replaces && (going == FORWARD || going == ACT))) {
                if (visits.size() >= MAX_VISITS) visits.erase(visits.begin());
                visits.push_back(now);
            } else if (job->replaces) visits.back() = now;
            else { visits.back().url = now.url; visits.back().title = title; }
            parts = { { 0, 0 } };
            wanted = { visits.back().part, visits.back().scroll, -1 };
            size_t part = 0;
            do layout(part); while (part < visits.back().part && more && ++part);       // Zurück: wieder an dieselbe Stelle
            visits.back().part = part;
            backTo = visits.back().scroll;
        }
        job->page = nullptr;
        early = job->early;
        if (!notice.empty()) uiAlert("Meldung der Seite", notice.c_str());
        // Hinweise, was fehlt
        const char *hint = job->status == 401 ? "Diese Seite verlangt eine Anmeldung. Das geht auf der Uhr nicht."
                         : job->status == 403 || job->status == 429 || job->status == 503 ? "Die Website lässt die Uhr gerade nicht hinein."
                         : job->status == 404 || job->status == 410 ? "Diese Seite gibt es nicht."
                         : job->status >= 400 ? "Die Website meldet einen Fehler."
                         : shown->letters < 40 && shown->submits.empty() && shown->images.empty() ? scripts ? "Auf dieser Seite steht fast kein Text. Vielleicht ist sie zu gross für die Uhr."
                                                                                                                 : "Auf dieser Seite steht fast kein Text. Wahrscheinlich braucht sie JavaScript. Du kannst es im Menü einschalten."
                         : shown->missing * 4 > shown->letters ? "Die Schrift dieser Seite kennt die Uhr nicht." : "";
        troubleText = hint;
        screen = PAGE;
        rebuild = true;
    }
    delete job;
}
static bool goBack()                              // false = es gibt keine Seite davor
{
    if (loading()) {
        const bool there = early && screen == PAGE;
        stop();
        if (!there) return true;
    }
    if (screen == HOME) return false;
    if (screen == TROUBLE) { screen = shown ? PAGE : HOME; backTo = shown ? visits.back().scroll : 0; troubleText = ""; rebuild = true; return true; }
    if (visits.size() < 2) { remember(); screen = HOME; rebuild = true; return true; }
    size_t to = visits.size() - 1;
    while (to && visits[to - 1].post) to--;       // eine Eingabe nicht ungefragt noch einmal schicken
    if (!to) { screen = HOME; rebuild = true; return true; }
    visits.resize(to);
    forgetPage();
    screen = TROUBLE;                             // bis die Seite wieder da ist
    troubleUrl = visits.back().url;
    troubleText = "";
    troubleWifi = troublePlain = false;
    troubleDetail = "";
    rebuild = true;
    load(visits.back().url, BACK);
    return true;
}
static void reload()
{
    if (screen == PAGE && !visits.empty()) { remember(); if (!visits.back().post) load(visits.back().url, AGAIN); else uiAlert("Neu laden", "Diese Seite ist die Antwort auf eine Eingabe. Geh zurück und schick sie noch einmal ab."); }
    else if (screen == TROUBLE && troubleUrl.size()) load(troubleUrl, visits.empty() || visits.back().url != troubleUrl ? FORWARD : AGAIN);
}
static void onTyped(const String &s)
{
    const string typed = s.c_str(), url = webAddress(typed);
    if (typed.find_first_not_of(' ') == string::npos) return;
    load(url.empty() ? ENGINES[engine].url + webEncode(typed) : url, FORWARD);
}
static void askAddress(lv_event_t *) { askText("Suche oder Adresse", onTyped); }

// ---------- Antippen ----------
static void sendForm(int form, int submit)
{
    if (form < 0 || form >= (int)shown->forms.size()) return;
    if (shown->forms[form].login) { uiAlert("Anmelden", "Mit einem Passwort anmelden geht auf der Uhr nicht."); return; }
    string body;
    const string url = webSubmit(*shown, form, submit, body);
    if (url.empty()) return;
    WebUrl u;
    if (!body.empty() && webSplit(url, u) && !u.tls && !shown->base.compare(0, 8, "https://")) { uiAlert("Nicht gesendet", "Die Seite würde die Eingabe unverschlüsselt verschicken."); return; }
    load(url, FORWARD, body);
}
static void onField(const String &s)
{
    if (!shown || fieldPage != pageNumber || fieldAsked < 0) return;             // inzwischen ist eine andere Seite da
    WebField &f = shown->fields[fieldAsked];
    if (f.js >= 0 && loading()) return;
    f.value = s.c_str();
    if (view) lv_obj_invalidate(view);
    if (f.js >= 0) { act(f.js, 1, f.value); return; }
    if (early) stop();                            // die Eingabe gehört zu dieser Seite, eine neue würde sie verlieren
    int count = 0;
    for (const WebField &x : shown->fields) count += x.shown && x.form == f.form;
    if (count > 1 || f.value.empty()) return;     // ein einziges Feld, zum Beispiel eine Suche: gleich abschicken
    int submit = -1;
    for (size_t i = 0; i < shown->submits.size() && submit < 0; i++) if (shown->submits[i].form == f.form) submit = i;
    sendForm(f.form, submit);
}
static void find(int x, int y)                    // was liegt unter dem Finger? Verweise dürfen etwas daneben liegen
{
    touched = { -1, -1 };
    int best = 15;
    for (size_t i = 0; i < lines.size(); i++) {
        const Line &l = lines[i];
        if (l.kind >= W_IMAGE && y >= l.y && y < l.y + l.h) { touched.line = i; touched.link = -1; return; }
        const int dy = y < l.y ? l.y - y : y >= l.y + l.h ? y - l.y - l.h + 1 : 0;
        if (dy >= best) continue;
        for (size_t k = l.first; k < l.first + l.count; k++) {
            const Piece &p = pieces[k];
            const int distance = max(dy, x < p.x ? p.x - x : x > p.x + p.w ? x - p.x - p.w : 0);
            if (p.link >= 0 && distance < best) { best = distance; touched.link = p.link; }
        }
    }
}
static void choose(int submit)                    // eine Auswahlliste der Seite
{
    static lv_obj_t *roller;
    static int what;
    static unsigned page;
    const WebField &f = shown->submits[submit];
    what = f.js;
    page = pageNumber;
    lv_obj_t *o = openOverlay("Auswahl");
    roller = lv_roller_create(o);
    lv_roller_set_options(roller, f.choice.c_str(), LV_ROLLER_MODE_NORMAL);
    lv_obj_set_width(roller, 340);
    lv_obj_set_style_text_font(roller, &font_de_20, 0);
    lv_obj_set_style_text_color(roller, lv_color_hex(GREY), 0);
    lv_obj_set_style_text_line_space(roller, 22, 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(0x1A1A1E), 0);
    lv_obj_set_style_border_width(roller, 0, 0);
    lv_obj_set_style_radius(roller, 20, 0);
    lv_obj_set_style_bg_color(roller, lv_color_hex(BLUE), LV_PART_SELECTED);
    lv_obj_set_style_text_color(roller, lv_color_white(), LV_PART_SELECTED);
    lv_roller_set_visible_row_count(roller, 5);
    const WebBlock *b = nullptr;
    for (const WebBlock &x : shown->blocks) if (x.kind == W_SUBMIT && x.ref == submit) b = &x;
    const string now = b ? caption(*b) : "";      // die Taste zeigt, was gewählt ist
    for (size_t at = 0, i = 0; at <= f.choice.size(); i++) {
        const size_t end = min(f.choice.size(), f.choice.find('\n', at));
        if (!now.empty() && !f.choice.compare(at, min(end - at, now.size()), now)) { lv_roller_set_selected(roller, i, LV_ANIM_OFF); break; }
        at = end + 1;
    }
    button(o, "Wählen", [](lv_event_t *) {
        const string row = std::to_string(lv_roller_get_selected(roller));
        closeOverlay();
        if (page == pageNumber) act(what, 2, row);
    }, nullptr, 320, BLUE);
    button(o, "Zurück", onClose, nullptr, 320);
}
static void onView(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    if (!shown || (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST && code != LV_EVENT_CLICKED)) return;
    if (code == LV_EVENT_PRESSED) {
        lv_point_t p;
        lv_area_t a;
        lv_indev_get_point(lv_indev_get_act(), &p);
        lv_obj_get_coords(view, &a);
        find(p.x - a.x1, p.y - a.y1);
    }
    const auto hit = touched;
    if (hit.line >= 0 || hit.link >= 0) lv_obj_invalidate(view);
    if (code == LV_EVENT_PRESS_LOST) touched = { -1, -1 };
    if (code != LV_EVENT_CLICKED) return;
    touched = { -1, -1 };
    if (rebuild) return;                          // eine neue Seite ist schon da
    static string target;
    const auto inside = [](int link) { const string to = shown->linkAt(link); return !to.compare(0, 4, "uhr:") ? atoi(to.c_str() + 4) : -1; };
    if (hit.link >= 0 && inside(hit.link) >= 0) { act(inside(hit.link), 0); return; }
    if (hit.link >= 0) { target = webResolve(shown->base, shown->linkAt(hit.link)); if (!target.empty()) load(target, FORWARD); return; }
    if (hit.line < 0) return;
    const WebBlock &b = shown->blocks[lines[hit.line].block];
    if (b.kind == W_FIELD) {
        fieldAsked = b.ref;
        fieldPage = pageNumber;
        const WebField &f = shown->fields[b.ref];
        askText(f.hint.empty() ? "Eingabe" : fitting(f.hint, 250).c_str(), onField, f.value.c_str());
    } else if (b.kind == W_SUBMIT && shown->submits[b.ref].js >= 0) {
        const WebField &f = shown->submits[b.ref];
        if (f.choice.empty()) act(f.js, 0); else if (!loading()) choose(b.ref);
    } else if (b.kind == W_SUBMIT) {
        sendForm(shown->submits[b.ref].form, b.ref);
    } else if (b.kind == W_IMAGE) {
        const string from = webResolve(shown->base, shown->imageAt(b.ref));
        target = webResolve(shown->base, shown->linkAt(b.link));
        const string name = caption(b);
        static int inner;
        static unsigned page;
        inner = inside(b.link);
        page = pageNumber;
        showPicture("Bild");
        if (name != "Bild") wrapped(overlay, name.c_str(), &font_de_20, GREY);
        if (inner >= 0) button(overlay, "Antippen", [](lv_event_t *) { closeOverlay(); if (page == pageNumber) act(inner, 0); }, nullptr, 320, BLUE);
        else if (!target.empty()) button(overlay, "Verweis öffnen", [](lv_event_t *) { closeOverlay(); load(target, FORWARD); }, nullptr, 320, BLUE);
        button(overlay, "Zurück", onClose, nullptr, 320);
        if (from.empty()) setText(pictureNote, "Dieses Bild kann die Uhr nicht zeigen."); else { load(from, FORWARD, "", true); pictureTicket = ticket; }
    }
}

// ---------- Oberfläche ----------
static void showPart(size_t part)
{
    if (!shown || visits.empty() || part >= parts.size()) return;
    layout(part);
    visits.back().part = part;
    backTo = 0;
    rebuild = true;
}
static void toggleSize()                          // andere Schriftgrösse, an derselben Stelle weiterlesen
{
    uint32_t block = 0;
    remember();
    const bool open = shown && !visits.empty();
    if (open) for (const Line &l : lines) if (l.y <= visits.back().scroll) block = l.block; else break;
    large = !large;
    prefs.putString("schrift", large ? "1" : "0");
    if (!open) return;
    Visit &v = visits.back();
    parts = { { 0, 0 } };
    v.part = 0;
    do layout(v.part); while (more && (lines.empty() || lines.back().block < block) && ++v.part);
    v.scroll = 0;
    for (const Line &l : lines) if (l.block >= block) { if (block) v.scroll = l.y + 40; break; }
    if (screen != PAGE) return;
    backTo = v.scroll;
    rebuild = true;
}
static void onHome() { remember(); stop(); screen = HOME; troubleText = ""; rebuild = true; }
static string current() { return screen == TROUBLE ? troubleUrl : screen == PAGE && !visits.empty() ? visits.back().url : ""; }
static void onFavorite(lv_event_t *)
{
    const string url = current();
    const int i = favoriteOf(url);
    if (i >= 0) favorites.erase(favorites.begin() + i);
    else if (favorites.size() >= MAX_FAVORITES || url.size() > 220) { uiAlert("Favoriten", url.size() > 220 ? "Diese Adresse ist dafür zu lang." : "Mehr als 12 haben nicht Platz."); return; }
    else {
        string title = screen == PAGE ? fitting(visits.back().title, 400) : host(url);
        std::replace(title.begin(), title.end(), '\t', ' ');
        favorites.push_back({ url, title });
    }
    favoritesSave();
    closeOverlay();
}
static void onMenu(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Browser");
    const string url = current();
    if (!url.empty()) {
        lv_obj_t *l = wrapped(o, url.substr(0, 160).c_str(), &font_de_20, GREY);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        button(o, favoriteOf(url) >= 0 ? "Aus Favoriten entfernen" : "Zu den Favoriten", onFavorite, nullptr, 340, BLUE);
        button(o, "Adresse ändern", [](lv_event_t *) { const string url = current(); askText("Suche oder Adresse", onTyped, url.c_str()); }, nullptr, 340);
        button(o, LV_SYMBOL_HOME " Startseite", [](lv_event_t *) { closeOverlay(); onHome(); }, nullptr, 340);
    }
    button(o, (String("Suche mit ") + ENGINES[engine].name).c_str(), [](lv_event_t *e) {
        engine = !engine;
        prefs.putString("suche", engine ? "1" : "0");
        lv_label_set_text(lv_obj_get_child(lv_event_get_current_target(e), 0), (String("Suche mit ") + ENGINES[engine].name).c_str());
    }, nullptr, 340);
    button(o, large ? "Normale Schrift" : "Grosse Schrift", [](lv_event_t *) { closeOverlay(); toggleSize(); }, nullptr, 340);
    button(o, scripts ? "JavaScript: an" : "JavaScript: aus", [](lv_event_t *) {
        scripts = !scripts;
        prefs.putString("js", scripts ? "1" : "0");
        closeOverlay();
        if (screen == PAGE && !visits.empty() && !visits.back().post) reload();
    }, nullptr, 340);
    if (!visits.empty()) button(o, "Verlauf löschen", [](lv_event_t *) { stop(); visits.clear(); forgetPage(); screen = HOME; troubleText = ""; rebuild = true; closeOverlay(); }, nullptr, 340);
    button(o, LV_SYMBOL_WIFI " WLAN wählen", [](lv_event_t *) { uiChooseWifi(); }, nullptr, 340);
    button(o, "Beenden", [](lv_event_t *) { closeOverlay(); uiOpenApps(); }, nullptr, 340);
    button(o, "Zurück", onClose, nullptr, 340);
}
static void listRow(lv_obj_t *p, const char *title, const char *text, lv_event_cb_t cb, void *user)
{
    lv_obj_t *c = box(p, 354, 72, 20, 0x1A1A1E, 0, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    pressable(c, 5);
    lv_obj_add_event_cb(c, cb, LV_EVENT_CLICKED, user);
    int y = -13;
    for (const char *s : { title, text }) {
        lv_obj_t *l = label(c, s, &font_de_20, y < 0 ? 0xFFFFFF : GREY);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 314, 26);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 20, y);
        y = 14;
    }
}
static void buildHome()
{
    page(scroller, "Browser");
    button(scroller, LV_SYMBOL_EDIT " Suche oder Adresse", askAddress, nullptr, 340, BLUE);
    if (!visits.empty()) listRow(scroller, visits.back().title.c_str(), "Weiterlesen", [](lv_event_t *) {
        if (shown) { screen = PAGE; backTo = visits.back().scroll; rebuild = true; }
        else if (visits.back().post) { visits.pop_back(); rebuild = true; }
        else load(visits.back().url, BACK);
    }, nullptr);
    for (size_t i = 0; i < favorites.size(); i++)
        listRow(scroller, favorites[i].title.c_str(), host(favorites[i].url).c_str(), [](lv_event_t *e) {
            const size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
            if (i < favorites.size()) load(favorites[i].url, FORWARD);
        }, (void *)(intptr_t)i);
    wrapped(scroller, scripts ? "Zeigt Text, Verweise und Bilder. Mit JavaScript dauert es länger. Anmelden, Videos und sehr grosse Seiten gehen nicht."
                              : "Zeigt Text, Verweise und Bilder. JavaScript ist aus, du kannst es im Menü einschalten.", &font_de_20, GREY);
}
static void buildPage()
{
    lv_obj_set_style_pad_hor(scroller, 24, 0);
    lv_obj_set_style_pad_row(scroller, 16, 0);
    lv_obj_set_flex_flow(scroller, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(scroller, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    const Visit &v = visits.back();
    const bool safe = !v.url.compare(0, 8, "https://");
    lv_obj_t *l = label(scroller, fitting(host(v.url), 220).c_str(), &font_de_20, safe ? accentColor() : 0xFFB03A);
    lv_obj_set_height(l, 26);
    if (!safe) wrapped(scroller, LV_SYMBOL_WARNING " Nicht verschlüsselt", &font_de_20, 0xFFB03A);
    if (troubleText.size()) wrapped(scroller, troubleText.c_str(), &font_de_20, 0xFFB03A);
    if (v.part) button(scroller, LV_SYMBOL_UP " Teil davor", [](lv_event_t *) { showPart(visits.back().part - 1); }, nullptr, 320);
    view = lv_obj_create(scroller);
    lv_obj_remove_style_all(view);
    lv_obj_set_size(view, VIEW_W, max(1, viewH));
    lv_obj_clear_flag(view, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(view, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(view, onDrawView, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_event_cb(view, onView, LV_EVENT_ALL, nullptr);
    if (more) button(scroller, "Weiterlesen", [](lv_event_t *) { showPart(visits.back().part + 1); }, nullptr, 320, BLUE);
    else if (shown->cut) wrapped(scroller, "Hier endet die Anzeige, die Seite ist zu lang für die Uhr.", &font_de_20, GREY);
}
static void buildTrouble()
{
    page(scroller, "Browser");
    wrapped(scroller, host(troubleUrl).c_str(), &font_de_20, GREY);
    if (troubleText.empty()) return;
    wrapped(scroller, troubleText.c_str());
    if (troubleWifi) button(scroller, LV_SYMBOL_WIFI " WLAN wählen", [](lv_event_t *) { uiChooseWifi(); }, nullptr, 340, BLUE);
    button(scroller, "Nochmals versuchen", [](lv_event_t *) { reload(); }, nullptr, 340, troubleWifi ? 0x2A2A2E : BLUE);
    if (troublePlain) button(scroller, "Ohne Verschlüsselung", [](lv_event_t *) { load("http://" + troubleUrl.substr(8), FORWARD); }, nullptr, 340);
    if (!troubleDetail.empty()) wrapped(scroller, troubleDetail.c_str(), &font_de_20, 0x6E767E);
}
static void build()
{
    rebuild = false;
    view = nullptr;
    lv_obj_clean(scroller);
    lv_obj_remove_style_all(scroller);
    lv_obj_set_size(scroller, 410, BAR_Y - TOP);
    lv_obj_set_y(scroller, TOP);
    lv_obj_scroll_to_y(scroller, 0, LV_ANIM_OFF);
    if (screen == PAGE && !shown) screen = HOME;
    if (screen == HOME) buildHome(); else if (screen == PAGE) buildPage(); else buildTrouble();
    lv_obj_set_style_pad_top(scroller, 4, 0);
    lv_obj_set_style_pad_bottom(scroller, 24, 0);
    lv_obj_update_layout(scroller);
    if (screen == PAGE && anchor >= 0) backTo = lv_obj_get_y(view) + anchor;
    if (screen == PAGE && backTo) lv_obj_scroll_to_y(scroller, backTo, LV_ANIM_OFF);
    wanted.landed = lv_obj_get_scroll_y(scroller);
    backTo = 0;
    anchor = -1;
}
static void browserOpen(lv_obj_t *t)
{
    favoritesLoad();
    lv_obj_clear_flag(t, LV_OBJ_FLAG_SCROLLABLE);
    active = true;
    screen = HOME;
    troubleText = "";
    scroller = lv_obj_create(t);
    lv_obj_t *back = button(t, LV_SYMBOL_LEFT, [](lv_event_t *) { if (!goBack()) uiOpenApps(); }, nullptr, 70);
    lv_obj_t *again = button(t, LV_SYMBOL_REFRESH, [](lv_event_t *) { if (loading()) stop(); else reload(); }, nullptr, 70);
    reloadLabel = lv_obj_get_child(again, 0);
    lv_obj_t *search = button(t, LV_SYMBOL_EDIT, askAddress, nullptr, 70);
    lv_obj_t *menu = button(t, LV_SYMBOL_LIST, onMenu, nullptr, 70);
    int x = -123;
    for (lv_obj_t *b : { back, again, search, menu }) {
        lv_obj_set_height(b, 54);
        lv_obj_align(b, LV_ALIGN_TOP_MID, x, BAR_Y);
        x += 82;
    }
    note = label(t, "");                          // was gerade geladen wird, schwebt über der Leiste
    lv_obj_set_style_bg_color(note, lv_color_hex(0x2A2A2E), 0);
    lv_obj_set_style_bg_opa(note, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(note, 20, 0);
    lv_obj_set_style_pad_hor(note, 18, 0);
    lv_obj_set_style_pad_ver(note, 8, 0);
    lv_obj_align(note, LV_ALIGN_TOP_MID, 0, BAR_Y - 52);
    lv_obj_add_flag(note, LV_OBJ_FLAG_HIDDEN);
    build();
}
static void browserTick()
{
    if (waiting && netConnected()) {
        if (!webBusy()) {
            running = waiting;
            waiting = nullptr;
            webStart(running);
        }
    } else if (waiting && (!netKnown() || millis() - askedAt > 20000)) {
        const string url = waiting->url;
        const bool known = netKnown();
        stop();
        trouble(url, known ? "Die Uhr kommt nicht ins WLAN. Ist das Netz in der Nähe?" : "Die Uhr kennt noch kein WLAN.", true);
    }
    const bool busy = loading();
    if (busy) {
        if (millis() - askedAt < 120000) uiWake();
        const char *step = running && running->ticket == ticket ? running->step.load() : nullptr;
        String text = !netConnected() ? "WLAN verbindet sich..." : step ? step : "Lade...";
        if (running && running->ticket == ticket && running->got) text = "Lade... " + String((unsigned)(running->got / 1000)) + " KB";
        setText(pictureNote ? pictureNote : note, text.c_str());
    }
    if (busy == lv_obj_has_flag(note, LV_OBJ_FLAG_HIDDEN)) {
        if (busy) lv_obj_clear_flag(note, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(note, LV_OBJ_FLAG_HIDDEN);
        setText(reloadLabel, busy ? LV_SYMBOL_CLOSE : LV_SYMBOL_REFRESH);
    }
    if (rebuild) build();
}
static void browserClose()                        // der Verlauf bleibt bis zum Neustart, die Seite selbst nicht
{
    remember();
    active = false;
    stop();
    webHangUp();
    forgetPage();
    scroller = view = note = reloadLabel = nullptr;
    rebuild = false;
}
static bool browserSwipe(lv_dir_t dir) { return dir == LV_DIR_RIGHT && goBack(); }
const Tool BROWSER_TOOL = { "web", browserOpen, browserTick, browserClose, stop, nullptr, browserSwipe };
