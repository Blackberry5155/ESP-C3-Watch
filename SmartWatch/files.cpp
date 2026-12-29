// App „Dateien“: Ordner auf der SD-Karte durchsehen, Bilder und Texte anzeigen, Musik abspielen, löschen
// und dem Handy übergeben. Lesen und Übertragen für die Handy-App: transfer.cpp
#include <SD_MMC.h>
#include <jpeg_decoder.h>
#include <atomic>
#include "lvgl_v8_port.h"
#include "ui_kit.h"

extern "C" unsigned lodepng_decode32(unsigned char **out, unsigned *w, unsigned *h, const unsigned char *in, size_t insize);

static const uint32_t GREY = 0x9AA3AB, RED = 0xA32626, BLUE = 0x1F5FAF;
static const size_t PAGE_ROWS = 50;
static String folder = "/";
static Folder list;
static size_t shownRows = PAGE_ROWS;
static bool rebuild = false, toTop = false;       // erledigt tick(): nicht aus den eigenen Ereignissen
static lv_obj_t *listPage;

static String target;                             // die offene Datei
static uint32_t targetSize, targetTime, textFrom;
static lv_obj_t *phoneNote;                       // was mit dem Handy passiert; nullptr = nicht zu sehen
static String phoneText;
static uint32_t askedAt = 0;                      // Handy gefragt, noch keine Antwort

enum Kind { K_OTHER, K_PICTURE, K_WATCH_MUSIC, K_PHONE_MUSIC };
static Kind kindOf(const char *name)
{
    const char *dot = strrchr(name, '.');
    if (!dot) return K_OTHER;
    if (playable(name)) return K_WATCH_MUSIC;
    for (const char *e : { ".jpg", ".jpeg", ".png", ".565" }) if (!strcasecmp(dot, e)) return K_PICTURE;
    for (const char *e : { ".m4a", ".aac", ".ogg", ".opus", ".flac" }) if (!strcasecmp(dot, e)) return K_PHONE_MUSIC;
    return K_OTHER;
}
static String sizeText(uint32_t bytes)
{
    char text[24];
    if (bytes < 1000) snprintf(text, sizeof(text), "%u Bytes", (unsigned)bytes);
    else if (bytes < 1000000) snprintf(text, sizeof(text), "%u KB", (unsigned)(bytes / 1000));
    else snprintf(text, sizeof(text), "%u,%u MB", (unsigned)(bytes / 1000000), (unsigned)(bytes / 100000 % 10));
    return text;
}
static String nameOf(const String &path) { return path.substring(path.lastIndexOf('/') + 1); }

// ---------- Bilder ----------
// Ein eigener Task liest und verkleinert das Bild, die Oberfläche läuft weiter
static const int PIC_W = 340, PIC_H = 360, PHOTO_W = 362, PHOTO_H = 400;     // PHOTO_W, PHOTO_H: gleich in Photos.kt
static const uint32_t MAX_PICTURE = 5 * 1024 * 1024;
static std::atomic<bool> decoding{ false };
static unsigned ticket = 0;                       // nur das zuletzt verlangte Bild wird gezeigt
static String wantedPicture;
static uint8_t *wantedData = nullptr;             // oder ein Bild aus dem Speicher
static size_t wantedSize;
static bool wantedLarge = false;                  // zum Vergrössern: mit so vielen Bildpunkten wie möglich
static lv_obj_t *pictureLabel;                    // steht da, bis das Bild kommt
bool filesDecoding() { return decoding || songsSearching(); }

struct Picture { uint8_t *pixels = nullptr; int w = 0, h = 0; const char *error = nullptr; };
struct Shown { lv_img_dsc_t image; String path; Picture large; bool asked; };       // path: leer = Foto vom Handy
static Shown *shown;                              // das Bild, das man gerade sieht
// step: Bytes pro Bildpunkt der Quelle (2 = RGB565 mit dem höheren Byte zuerst). turn: 3, 6 oder 8 wie im Exif-Feld
static void shrink(Picture &out, const uint8_t *in, int w, int h, int step, int turn, int maxW, int maxH)
{
    const bool side = turn == 6 || turn == 8;
    const int W = side ? h : w, H = side ? w : h;
    const float scale = min(1.0f, min((float)maxW / W, (float)maxH / H));
    out.w = max(1, (int)(W * scale));
    out.h = max(1, (int)(H * scale));
    out.pixels = (uint8_t *)ps_malloc(out.w * out.h * 2);
    if (!out.pixels) { out.error = "Zu wenig Speicher für dieses Bild."; return; }
    for (int y = 0; y < out.h; y++) for (int x = 0; x < out.w; x++) {
        const int u0 = (int64_t)x * W / out.w, u1 = max(u0 + 1, (int)((int64_t)(x + 1) * W / out.w));
        const int v0 = (int64_t)y * H / out.h, v1 = max(v0 + 1, (int)((int64_t)(y + 1) * H / out.h));
        uint32_t r = 0, g = 0, b = 0, n = 0;
        for (int v = v0; v < v1; v++) for (int u = u0; u < u1; u++, n++) {
            const int sx = turn == 6 ? v : turn == 8 ? w - 1 - v : turn == 3 ? w - 1 - u : u;
            const int sy = turn == 6 ? h - 1 - u : turn == 8 ? u : turn == 3 ? h - 1 - v : v;
            const uint8_t *p = in + ((size_t)sy * w + sx) * step;
            if (step == 2) { const uint32_t c = p[0] << 8 | p[1]; r += c >> 11 << 3; g += (c >> 5 & 63) << 2; b += (c & 31) << 3; }
            else { r += p[0]; g += p[1]; b += p[2]; }
        }
        const uint32_t c = (r / n) >> 3 << 11 | (g / n) >> 2 << 5 | (b / n) >> 3;
        uint8_t *o = out.pixels + ((size_t)y * out.w + x) * 2;
        o[0] = c >> 8;
        o[1] = c;
    }
}
static int exifTurn(const uint8_t *d, size_t size)        // Handys speichern Hochformat liegend, mit einem Vermerk
{
    for (size_t at = 2; at + 4 < size && d[at] == 0xFF;) {
        const size_t length = d[at + 2] << 8 | d[at + 3];
        if (d[at + 1] == 0xDA || length < 2 || at + 2 + length > size) break;
        const uint8_t *t = d + at + 10;           // Anfang der TIFF-Daten
        const size_t n = length > 8 ? length - 8 : 0;
        if (d[at + 1] == 0xE1 && n > 14 && !memcmp(d + at + 4, "Exif", 4)) {
            const bool little = t[0] == 'I';
            auto u16 = [&](size_t o) { return o + 2 > n ? 0 : little ? t[o] | t[o + 1] << 8 : t[o] << 8 | t[o + 1]; };
            const size_t dir = little ? u16(4) : u16(6);
            const int count = u16(dir);
            for (int i = 0; i < count && dir + 2 + i * 12 + 12 <= n; i++) if (u16(dir + 2 + i * 12) == 0x0112) return u16(dir + 2 + i * 12 + 8);
        }
        at += 2 + length;
    }
    return 1;
}
static const char *CANNOT = "Dieses Bild kann die Uhr nicht zeigen. In der Handy-App kannst du es ansehen.";
static const char *TOO_BIG = "Dieses Bild ist zu gross für die Uhr. In der Handy-App kannst du es ansehen.";
static void decode(Picture &out, const uint8_t *data, size_t size, int maxW, int maxH)
{
    if (size > 26 && !memcmp(data, "\x89PNG", 4)) {
        auto be = [&](int o) { return (uint32_t)data[o] << 24 | data[o + 1] << 16 | data[o + 2] << 8 | data[o + 3]; };
        const uint64_t dots = (uint64_t)be(16) * be(20);
        unsigned char *rgba = nullptr;
        unsigned w = 0, h = 0;
        if (!dots || dots > 700000) out.error = dots ? TOO_BIG : CANNOT;
        else if (lodepng_decode32(&rgba, &w, &h, data, size) || !w || !h) out.error = CANNOT;
        else shrink(out, rgba, w, h, 4, 1, maxW, maxH);
        if (rgba) lv_mem_free(rgba);
    } else if (size > 26 && data[0] == 0xFF && data[1] == 0xD8) {
        esp_jpeg_image_cfg_t cfg = {};
        cfg.indata = (uint8_t *)data;
        cfg.indata_size = size;
        cfg.out_format = JPEG_IMAGE_FORMAT_RGB888;
        esp_jpeg_image_output_t info = {};
        uint8_t *rgb = nullptr;
        if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK || info.width < 8 || info.height < 8) out.error = CANNOT;      // auch progressive JPEG
        else {
            int by = 0;                           // so stark verkleinern, wie es ohne sichtbaren Verlust geht
            while (by < 3 && max(info.width, info.height) >> (by + 1) >= max(maxW, maxH)) by++;
            cfg.out_scale = (esp_jpeg_image_scale_t)by;
            const uint64_t dots = (uint64_t)(info.width >> by) * (info.height >> by);
            if (dots <= 1200000) rgb = (uint8_t *)ps_malloc(dots * 3);
            cfg.outbuf = rgb;
            cfg.outbuf_size = dots * 3;
            if (!rgb) out.error = TOO_BIG;
            else if (esp_jpeg_decode(&cfg, &info) != ESP_OK) out.error = CANNOT;
            else shrink(out, rgb, info.width, info.height, 3, exifTurn(data, size), maxW, maxH);
        }
        free(rgb);
    } else if (size == 410 * 502 * 2) shrink(out, data, 410, 502, 2, 1, maxW, maxH);      // Hintergrundbild der Uhr
    else out.error = CANNOT;
}
static const uint32_t LARGE = 1000000;            // so viele Bildpunkte, gleich in Photos.kt
static uint8_t *room(uint64_t dots)               // Übergänge und Nachrichten brauchen auch noch Platz
{
    return heap_caps_get_free_size(MALLOC_CAP_SPIRAM) > dots * 2 + 700000 ? (uint8_t *)ps_malloc(dots * 2) : nullptr;
}
static void decodeLarge(Picture &out, const uint8_t *data, size_t size)
{
    if (size < 4 || data[0] != 0xFF || data[1] != 0xD8) return decode(out, data, size, 1000, 1000);
    esp_jpeg_image_cfg_t cfg = {};
    cfg.indata = (uint8_t *)data;
    cfg.indata_size = size;
    cfg.out_format = JPEG_IMAGE_FORMAT_RGB565;
    cfg.flags.swap_color_bytes = 1;
    esp_jpeg_image_output_t info = {};
    if (esp_jpeg_get_image_info(&cfg, &info) != ESP_OK) { out.error = CANNOT; return; }
    for (int by = 0; by <= 3 && !out.pixels; by++) {
        const uint64_t dots = (uint64_t)(info.width >> by) * (info.height >> by);
        if (!dots || dots > LARGE || max(info.width, info.height) >> by > 16000) continue;      // zoom.cpp rechnet mit 15 Bit
        out.pixels = room(dots);
        cfg.out_scale = (esp_jpeg_image_scale_t)by;
        cfg.outbuf_size = dots * 2;
    }
    cfg.outbuf = out.pixels;
    if (!out.pixels) { out.error = TOO_BIG; return; }
    if (esp_jpeg_decode(&cfg, &info) != ESP_OK) { out.error = CANNOT; return; }
    out.w = info.width;
    out.h = info.height;
    const int turn = exifTurn(data, size);
    if (turn != 3 && turn != 6 && turn != 8) return;
    uint16_t *turned = (uint16_t *)room(out.w * out.h);
    if (!turned) { out.error = TOO_BIG; return; }
    const uint16_t *in = (const uint16_t *)out.pixels;
    const int w = out.w, h = out.h;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++)
        turned[turn == 3 ? (h - 1 - y) * w + w - 1 - x : turn == 6 ? x * h + h - 1 - y : (w - 1 - x) * h + y] = in[y * w + x];
    free(out.pixels);
    out.pixels = (uint8_t *)turned;
    if (turn != 3) { out.w = h; out.h = w; }
}
static Picture decodePicture(const String &path, bool large)
{
    Picture out;
    File f;
    if (SD_MMC.exists(path)) f = SD_MMC.open(path);
    const size_t size = f ? f.size() : 0;
    if (!size) { f.close(); out.error = "Die Datei lässt sich nicht lesen."; return out; }
    uint8_t *data = size <= MAX_PICTURE ? (uint8_t *)ps_malloc(size) : nullptr;
    if (!data) { f.close(); out.error = TOO_BIG; return out; }
    const bool ok = f.read(data, size) == size;
    f.close();
    if (!ok) out.error = "Die Datei lässt sich nicht lesen.";
    else if (large) decodeLarge(out, data, size);
    else decode(out, data, size, PIC_W, PIC_H);
    free(data);
    return out;
}
static void onPicture(lv_event_t *e)              // angetippt
{
    Shown *s = (Shown *)lv_event_get_user_data(e);
    lv_point_t p;
    lv_area_t a;
    if (s != shown || !lv_indev_get_act()) return;
    lv_indev_get_point(lv_indev_get_act(), &p);
    lv_obj_get_coords(lv_event_get_target(e), &a);
    const bool sharp = s->large.pixels;
    zoomOpen({ sharp ? s->large.pixels : s->image.data, sharp ? s->large.w : s->image.header.w, sharp ? s->large.h : s->image.header.h },
             (float)(p.x - a.x1) / lv_area_get_width(&a), (float)(p.y - a.y1) / lv_area_get_height(&a));
    if (sharp || s->asked) return;
    if (s->path.length()) { wantedPicture = s->path; wantedLarge = s->asked = true; }
    else if (!photoWantLarge()) return;           // kommt es nicht an, versucht es das nächste Antippen wieder
    zoomNote("Wird schärfer...");
}
static void showLarge(Picture &p)
{
    zoomNote("");
    shown->asked = true;
    if (p.error || p.w <= shown->image.header.w) return;          // mehr gibt es nicht
    shown->large = p;
    p.pixels = nullptr;
    zoomSharper({ shown->large.pixels, p.w, p.h });
}
struct Job { String path; unsigned ticket; uint8_t *data; size_t size; bool large; };
static void pictureTask(void *arg)
{
    Job *job = (Job *)arg;
    Picture p;
    if (!job->data) p = decodePicture(job->path, job->large);
    else {
        if (job->large) decodeLarge(p, job->data, job->size);
        else decode(p, job->data, job->size, PHOTO_W, PHOTO_H);
        free(job->data);
        if (p.error) p.error = "Das Foto lässt sich nicht anzeigen.";
    }
    lvgl_port_lock(-1);
    if (job->large) { if (job->ticket == ticket && shown) showLarge(p); }
    else if (job->ticket == ticket && pictureLabel) {
        if (p.error) lv_label_set_text(pictureLabel, p.error);
        else {
            shown = new Shown();
            shown->path = job->path;
            lv_img_dsc_t *image = &shown->image;
            image->header.cf = LV_IMG_CF_TRUE_COLOR;
            image->header.w = p.w;
            image->header.h = p.h;
            image->data_size = p.w * p.h * 2;
            image->data = p.pixels;
            p.pixels = nullptr;
            lv_obj_t *o = lv_img_create(lv_obj_get_parent(pictureLabel));
            lv_img_set_src(o, image);
            lv_obj_move_to_index(o, lv_obj_get_index(pictureLabel));
            lv_obj_add_event_cb(o, [](lv_event_t *e) {
                Shown *s = (Shown *)lv_event_get_user_data(e);
                if (s == shown) { shown = nullptr; photoDropLarge(); }
                lv_img_cache_invalidate_src(&s->image);
                free((void *)s->image.data);
                free(s->large.pixels);
                delete s;
            }, LV_EVENT_DELETE, shown);
            lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(o, onPicture, LV_EVENT_CLICKED, shown);
            lv_obj_move_to_index(label(lv_obj_get_parent(o), "Antippen zum Vergrössern", &font_de_20, GREY), lv_obj_get_index(o) + 1);
            lv_obj_del(pictureLabel);
        }
    }
    decoding = false;
    lvgl_port_unlock();
    free(p.pixels);
    delete job;
    vTaskDelete(nullptr);
}
lv_obj_t *pictureBegin(lv_obj_t *parent, const char *text)
{
    ticket++;
    shown = nullptr;
    photoDropLarge();
    wantedLarge = false;
    wantedPicture = "";
    free(wantedData);
    wantedData = nullptr;
    pictureLabel = wrapped(parent, text, &font_de_20, GREY);
    lv_obj_add_event_cb(pictureLabel, [](lv_event_t *e) { if (lv_event_get_target(e) == pictureLabel) pictureLabel = nullptr; }, LV_EVENT_DELETE, nullptr);
    return pictureLabel;
}
void pictureData(uint8_t *data, size_t size) { free(wantedData); wantedData = data; wantedSize = size; }
void pictureLarge(uint8_t *data, size_t size) { pictureData(data, size); wantedLarge = true; }
void pictureTick()                                // immer nur eines aufs Mal
{
    if ((!wantedPicture.length() && !wantedData) || decoding) return;
    Job *job = new Job{ wantedPicture, ticket, wantedData, wantedSize, wantedLarge };
    wantedLarge = false;
    wantedPicture = "";
    wantedData = nullptr;
    decoding = true;
    if (xTaskCreatePinnedToCore(pictureTask, "bild", 8192, job, 1, nullptr, 0) == pdPASS) return;
    decoding = false;
    free(job->data);
    delete job;
    if (pictureLabel) lv_label_set_text(pictureLabel, "Zu wenig Speicher.");
}

// ---------- Texte ----------
static bool wellFormed(const std::string &s, bool whole)      // gültiges UTF-8; geht es noch weiter, darf am Ende ein Zeichen fehlen
{
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = s[i++];
        int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (more < 0) return false;
        for (; more && i < s.size(); more--) if (((uint8_t)s[i++] & 0xC0) != 0x80) return false;
        if (more && whole) return false;
    }
    return true;
}
// Ein Stück ab from. used: so viele Bytes der Datei stecken darin; 0 = das ist kein Text
static String readText(const String &path, uint32_t from, uint32_t &used)
{
    used = 0;
    File f;
    if (SD_MMC.exists(path)) f = SD_MMC.open(path);
    std::string raw(3000, 0);
    if (!f || !f.seek(from)) { f.close(); return ""; }
    const size_t got = f.read((uint8_t *)&raw[0], raw.size());
    f.close();
    if (!got || got > raw.size()) return "";
    raw.resize(got);
    const bool utf8 = wellFormed(raw, got < 3000);
    String out;
    out.reserve(got * 2);
    size_t i = 0;
    if (!from && !raw.compare(0, 3, "\xEF\xBB\xBF")) i = 3;
    for (int lines = 0; i < raw.size() && lines < 100; i++) {
        const uint8_t c = raw[i];
        if (utf8 && c >= 0xC0 && i + (c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : 2) > raw.size() && i) break;      // halbes Zeichen: gehört zum nächsten Stück
        if (c == '\n') lines++;
        if (c == '\t') out += "    ";
        else if (c == '\r') continue;
        else if (c < 32 && c != '\n' && c != 27 && c != 12) return "";
        else if (c < 0x80 || utf8) out += (char)c;
        else { out += (char)(0xC0 | c >> 6); out += (char)(0x80 | (c & 63)); }                          // alte Windows-Datei
    }
    used = i;
    return out;
}

// ---------- Eine Datei ----------
static void showFile();
static bool isTake() { return target.startsWith(RECORDINGS) && target.lastIndexOf('/') == (int)strlen(RECORDINGS) && playable(target.c_str()); }
static String shownName() { return isTake() ? recordingTitle(nameOf(target).c_str()) : nameOf(target); }
static lv_obj_t *takePlay, *takeBar, *takeText;   // Aufnahmen spielt die Uhr gleich auf ihrer Seite ab
static String takePath;
static void takeEnd()
{
    if (takePath.length() && playerPlays(takePath)) playerStop();
    takePath = "";
    takeBar = nullptr;
}
static void updateTake()
{
    if (!takeBar) return;
    const bool mine = playerPlays(takePath), on = mine && playerPlaying();
    setText(takePlay, on ? LV_SYMBOL_PAUSE " Pause" : LV_SYMBOL_PLAY " Anhören");
    glide(takeBar, mine ? playerPercent() : 0);
    char text[48];
    const int now = mine ? playerSeconds() : 0, all = max((int)targetSize - 44, 0) / (MIC_RATE * 2);
    snprintf(text, sizeof(text), "%d:%02d von %d:%02d, Lautstärke %d %%", now / 60, now % 60, all / 60, all % 60, settings.volume);
    setText(takeText, text);
}
static void addTake(lv_obj_t *o)
{
    lv_obj_t *b = button(o, "", [](lv_event_t *) {
        if (playerPlays(takePath)) playerPause(playerPlaying()); else playerStart(takePath, true);
        updateTake();
    }, nullptr, 340, BLUE);
    lv_obj_t *bar = lv_bar_create(o), *r;
    lv_obj_set_size(bar, 320, 8);
    takeText = label(o, "", &font_de_20, GREY);
    r = row(o);
    button(r, LV_SYMBOL_VOLUME_MID, [](lv_event_t *) { uiVolume(-10); }, nullptr, 150);
    button(r, LV_SYMBOL_VOLUME_MAX, [](lv_event_t *) { uiVolume(10); }, nullptr, 150);
    takePlay = lv_obj_get_child(b, 0);
    takeBar = bar;
    takePath = target;
    lv_obj_add_event_cb(bar, [](lv_event_t *e) { if (lv_event_get_target(e) == takeBar) takeEnd(); }, LV_EVENT_DELETE, nullptr);
    updateTake();
}
static void toPhone(const char *what)
{
    if (!phoneNote) return;
    if (!bleConnected() || !state.phoneApp) { phoneText = "Das Handy ist nicht verbunden."; askedAt = 0; return; }
    phoneText = "Frage das Handy...";
    askedAt = millis() | 1;
    bleSend(String("{\"t\":\"file\",\"do\":\"") + what + "\",\"p\":" + jsonQuote(target) + ",\"size\":" + String((unsigned)targetSize) + ",\"time\":" + String((unsigned)targetTime) + "}");
}
void filePhoneSays(const String &text) { askedAt = 0; phoneText = text; }
static void updatePhoneNote()
{
    if (!phoneNote) return;
    String path;
    const int percent = transferPercent(path);
    if (percent >= 0 && path == target) askedAt = 0;
    if (askedAt && millis() - askedAt > 10000) { askedAt = 0; phoneText = "Das Handy antwortet nicht. Ist die App auf dem neusten Stand?"; }
    setText(phoneNote, percent >= 0 && path == target ? ("Wird aufs Handy geladen, " + String(percent) + " %").c_str() : phoneText.c_str());
}
static void onDelete(lv_event_t *)
{
    lv_obj_t *o = openOverlay("Löschen?");
    wrapped(o, shownName().c_str());
    wrapped(o, "Das lässt sich nicht rückgängig machen.", &font_de_20, GREY);
    button(o, "Löschen", [](lv_event_t *) { fileDelete(target); closeOverlay(); }, nullptr, 320, RED);
    button(o, "Behalten", [](lv_event_t *) { showFile(); }, nullptr, 320);
}
static void showFile()
{
    const String name = nameOf(target);
    const Kind kind = kindOf(name.c_str());
    const bool take = isTake();
    uint32_t used = 0;
    const String text = kind == K_OTHER ? readText(target, textFrom, used) : String();
    lv_obj_t *o = openOverlay(kind == K_PICTURE ? "Bild" : take ? "Aufnahme" : kind != K_OTHER ? "Musik" : used ? "Text" : "Datei");
    takeEnd();
    ticket++;
    shown = nullptr;
    photoDropLarge();
    wantedLarge = false;
    wantedPicture = "";
    phoneText = "";
    askedAt = 0;
    wrapped(o, shownName().c_str());
    label(o, sizeText(targetSize).c_str(), &font_de_20, GREY);
    if (kind == K_PICTURE) {
        pictureBegin(o, "Bild wird geladen...");
        wantedPicture = target;
    } else if (used) {
        lv_obj_t *l = wrapped(o, text.c_str());
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_LEFT, 0);
        if (textFrom) button(o, "Zum Anfang", [](lv_event_t *) { textFrom = 0; showFile(); }, nullptr, 320);
        static uint32_t next;
        next = textFrom + used;
        if (next < targetSize) button(o, "Weiterlesen", [](lv_event_t *) { textFrom = next; showFile(); }, nullptr, 320, BLUE);
    } else if (kind == K_OTHER && targetSize) wrapped(o, "Diese Datei kann die Uhr nicht anzeigen.", &font_de_20, GREY);
    if (take) addTake(o);
    else if (kind == K_WATCH_MUSIC) button(o, LV_SYMBOL_VOLUME_MAX " Auf der Uhr abspielen", [](lv_event_t *) { playerStart(target); uiOpenMusic(); }, nullptr, 340, BLUE);
    if (kind == K_WATCH_MUSIC || kind == K_PHONE_MUSIC) button(o, LV_SYMBOL_AUDIO " Am Handy abspielen", [](lv_event_t *) { toPhone("play"); }, nullptr, 340);
    button(o, LV_SYMBOL_DOWNLOAD " Aufs Handy kopieren", [](lv_event_t *) { toPhone("save"); }, nullptr, 340);
    phoneNote = wrapped(o, "", &font_de_20, GREY);
    lv_obj_add_event_cb(phoneNote, [](lv_event_t *e) { if (lv_event_get_target(e) == phoneNote) phoneNote = nullptr; }, LV_EVENT_DELETE, nullptr);
    button(o, LV_SYMBOL_TRASH " Löschen", onDelete, nullptr, 340, RED);
    button(o, "Zurück", onClose, nullptr, 340);
}

void fileShow(const String &path, uint32_t size, uint32_t time)
{
    target = path;
    targetSize = size;
    targetTime = time;
    textFrom = 0;
    showFile();
}
void fileShowTick() { updatePhoneNote(); updateTake(); }

// ---------- Ordner ----------
static void openFolder(const String &path) { folder = path; shownRows = PAGE_ROWS; rebuild = toTop = true; }
static void folderUp() { const int slash = folder.lastIndexOf('/'); openFolder(slash > 0 ? folder.substring(0, slash) : "/"); }
static void onRow(lv_event_t *e)
{
    const size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (rebuild || i >= list.entries.size()) return;
    const String path = pathIn(folder, list.name(i));
    if (list.entries[i].folder) return openFolder(path);
    fileShow(path, list.entries[i].size, list.entries[i].time);
}
static void filesOpen(lv_obj_t *t)
{
    listPage = t;
    lv_obj_t *p = page(t, "Dateien");
    if (!sdMount()) { wrapped(p, "Keine SD-Karte gefunden.", &font_de_20, GREY); return; }
    if (!list.read(folder)) { folder = "/"; list.read(folder); }
    if (folder != "/") {
        lv_obj_t *l = wrapped(p, folder.c_str(), &font_de_20, GREY);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        button(p, LV_SYMBOL_UP " Ordner zurück", [](lv_event_t *) { folderUp(); }, nullptr, 340);
    }
    for (size_t i = 0; i < list.entries.size() && i < shownRows; i++) {
        const Folder::Entry &e = list.entries[i];
        const Kind kind = kindOf(list.name(i));
        lv_obj_t *c = box(p, 354, 72, 20, 0x1A1A1E, 0, 0);
        lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
        pressable(c, 5);
        lv_obj_add_event_cb(c, onRow, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_align(label(c, e.folder ? LV_SYMBOL_DIRECTORY : kind == K_PICTURE ? LV_SYMBOL_IMAGE : kind == K_OTHER ? LV_SYMBOL_FILE : LV_SYMBOL_AUDIO,
                           &font_de_20, e.folder ? 0xE8B339 : 0xBBBBBB), LV_ALIGN_LEFT_MID, 20, 0);
        lv_obj_t *l = label(c, list.name(i));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 276, 26);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 60, e.folder ? 0 : -12);
        if (!e.folder) lv_obj_align(label(c, sizeText(e.size).c_str(), &font_de_20, GREY), LV_ALIGN_LEFT_MID, 60, 14);
    }
    if (list.entries.size() > shownRows) button(p, "Weitere anzeigen", [](lv_event_t *) { shownRows += PAGE_ROWS; rebuild = true; }, nullptr, 340);
    else if (list.more) wrapped(p, "In diesem Ordner liegen noch mehr Dateien.", &font_de_20, GREY);
    if (list.entries.empty()) {
        wrapped(p, "Dieser Ordner ist leer.", &font_de_20, GREY);
        if (folder != "/") button(p, LV_SYMBOL_TRASH " Ordner löschen", [](lv_event_t *) { target = folder; targetSize = 0; fileDelete(folder); }, nullptr, 340, RED);
    }
}
static void filesTick()
{
    fileShowTick();
    String error;
    if (fileDeleted(error)) {
        if (error.length()) uiAlert("Löschen", error + ".");
        rebuild = true;
        if (!error.length() && target == folder) folderUp();
    }
    if (!rebuild) return;
    const bool top = toTop;
    rebuild = toTop = false;
    uiRebuildTool();
    if (top) lv_obj_scroll_to_y(listPage, 0, LV_ANIM_OFF);
}
static void filesClose() { list = Folder(); rebuild = toTop = false; }
static bool filesSwipe(lv_dir_t dir)              // nach rechts: ein Ordner zurück
{
    if (dir != LV_DIR_RIGHT || folder == "/") return false;
    folderUp();
    return true;
}
const Tool FILES_TOOL = { "files", filesOpen, filesTick, filesClose, nullptr, nullptr, filesSwipe };
