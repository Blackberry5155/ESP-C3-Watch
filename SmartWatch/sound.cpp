// App „Mikrofon“ (Aufnahmen: recorder.cpp) und die Liste aller Lieder auf der SD-Karte für die Seite Musik (player.cpp)
#include <atomic>
#include "lvgl_v8_port.h"
#include "ui_kit.h"

static const uint32_t GREY = 0x9AA3AB, RED = 0xE5484D;
static const size_t PAGE_ROWS = 50;
static bool rebuild = false;

static lv_obj_t *item(lv_obj_t *p, const char *icon, const char *title, const char *info, lv_event_cb_t cb, size_t i)
{
    lv_obj_t *c = box(p, 354, 72, 20, 0x1A1A1E, 0, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE);
    pressable(c, 5);
    lv_obj_add_event_cb(c, cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    lv_obj_align(label(c, icon, &font_de_20, 0xBBBBBB), LV_ALIGN_LEFT_MID, 20, 0);
    for (int line = 0; line < 2; line++) {
        lv_obj_t *l = label(c, line ? info : title, &font_de_20, line ? GREY : 0xFFFFFF);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, 276, 26);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 60, line ? 14 : -12);
    }
    return c;
}

// ---------- Mikrofon ----------
static Folder takes;
static size_t takeRows = PAGE_ROWS;
static bool wasActive = false;
static lv_obj_t *recTime, *recLevel, *recSign, *recHint;

String recordingTitle(const char *name)           // „2026-12-28 14.05.30.wav“: 28.12.2026, 14:05
{
    int y, mo, d, h, mi, s;
    char text[32];
    if (sscanf(name, "%4d-%2d-%2d %2d.%2d.%2d", &y, &mo, &d, &h, &mi, &s) != 6) return String(name).substring(0, max((int)strlen(name) - 4, 0));
    snprintf(text, sizeof(text), "%02d.%02d.%04d, %02d:%02d", d, mo, y, h, mi);
    return text;
}
static String clockText(int seconds)
{
    char text[24];
    if (seconds >= 3600) snprintf(text, sizeof(text), "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
    return text;
}
static void showRecording()                       // Knopf und Hinweis passend zu dem, was läuft
{
    const bool on = recorderActive();
    lv_obj_set_size(recSign, on ? 44 : 68, on ? 44 : 68);
    lv_obj_set_style_radius(recSign, on ? 10 : 34, 0);
    lv_obj_center(recSign);
    setText(recHint, on ? "Läuft auch weiter, wenn das Display ausgeht." : "Antippen zum Aufnehmen");
}
static void onRecord(lv_event_t *)
{
    if (recorderActive()) { recorderStop(); return; }
    if (!recorderStart()) { uiAlert("Mikrofon", "Das Mikrofon ist gerade besetzt."); return; }
    showRecording();
}
static void onTake(lv_event_t *e)
{
    const size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (rebuild || i >= takes.entries.size()) return;
    const String path = pathIn(RECORDINGS, takes.name(i));
    if (!recorderWrites(path)) fileShow(path, takes.entries[i].size, takes.entries[i].time);
}
static void recorderOpen(lv_obj_t *t)
{
    lv_obj_t *p = page(t, "Mikrofon");
    recTime = label(p, "0:00", &font_digits_56);
    recLevel = lv_bar_create(p);
    lv_obj_set_size(recLevel, 280, 12);
    lv_obj_set_style_bg_color(recLevel, lv_color_hex(RED), LV_PART_INDICATOR);
    lv_obj_t *b = box(p, 112, 112, 56, 0x1A1A1E, 0xFFFFFF, 4);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    pressable(b, 6);
    lv_obj_add_event_cb(b, onRecord, LV_EVENT_CLICKED, nullptr);
    recSign = box(b, 68, 68, 34, RED, 0, 0);
    lv_obj_clear_flag(recSign, LV_OBJ_FLAG_CLICKABLE);
    recHint = wrapped(p, "", &font_de_20, GREY);
    showRecording();
    if (!sdMount()) { wrapped(p, "Für Aufnahmen braucht die Uhr eine SD-Karte.", &font_de_20, GREY); return; }
    takes.read(RECORDINGS);
    size_t shown = 0, count = 0;
    for (size_t i = takes.entries.size(); i-- > 0;) {                     // die neuste zuoberst
        const Folder::Entry &e = takes.entries[i];
        if (e.folder || !playable(takes.name(i)) || recorderWrites(pathIn(RECORDINGS, takes.name(i)))) continue;
        if (++count > takeRows) break;
        item(p, LV_SYMBOL_AUDIO, recordingTitle(takes.name(i)).c_str(), clockText(max((int)e.size - 44, 0) / (MIC_RATE * 2)).c_str(), onTake, i);
        shown++;
    }
    if (count > shown) button(p, "Weitere anzeigen", [](lv_event_t *) { takeRows += PAGE_ROWS; rebuild = true; }, nullptr, 340);
}
static void recorderTick()
{
    const bool on = recorderActive();
    fileShowTick();
    String error;
    if (fileDeleted(error)) {
        if (error.length()) uiAlert("Löschen", error + ".");
        rebuild = true;
    }
    if (on != wasActive) { if (!on) rebuild = true; wasActive = on; }
    if (rebuild) { rebuild = false; uiRebuildTool(); }
    setText(recTime, clockText(on ? recorderSeconds() : 0).c_str());
    lv_bar_set_value(recLevel, on ? min(100, recorderLevel() / 250) : 0, LV_ANIM_OFF);
}
static void recorderClose() { takes = Folder(); takeRows = PAGE_ROWS; rebuild = false; }
const Tool RECORDER_TOOL = { "recorder", recorderOpen, recorderTick, recorderClose, nullptr, nullptr, nullptr };

void soundTick()                                  // aus tick(): Fehler auch melden, wenn die App zu ist
{
    if (uiRinging()) return;
    if (const char *error = recorderError()) uiAlert("Mikrofon", error);
}

// ---------- Musik auf der SD-Karte ----------
struct Songs {
    std::vector<char> paths;                      // am Stück, das schont den Speicher
    std::vector<uint32_t> at;
    const char *path(size_t i) const { return &paths[at[i]]; }
};
static const size_t MAX_SONGS = 2000, MAX_FOLDERS = 500;
static Songs songs;                               // nur unter lvgl_port_lock()
static std::atomic<bool> searching{ false };
static bool searched = false, looked = false;
static size_t songRows = PAGE_ROWS;
bool songsSearching() { return searching; }

static void search(Songs &found)
{
    std::vector<String> open = { "/" };
    for (size_t folders = 0; !open.empty() && folders < MAX_FOLDERS; folders++) {
        const String dir = open.back();
        open.pop_back();
        Folder f;
        if (!f.read(dir)) continue;
        for (size_t i = 0; i < f.entries.size(); i++) {
            if (f.entries[i].folder || !playable(f.name(i))) continue;
            if (found.at.size() >= MAX_SONGS) return;
            const String path = pathIn(dir, f.name(i));
            found.at.push_back(found.paths.size());
            found.paths.insert(found.paths.end(), path.c_str(), path.c_str() + path.length() + 1);
        }
        for (size_t i = f.entries.size(); i-- > 0;) {                     // der erste kommt zuletzt auf den Stapel und so zuerst dran
            const String path = pathIn(dir, f.name(i));
            if (f.entries[i].folder && path != RECORDINGS && open.size() < MAX_FOLDERS) open.push_back(path);
        }
    }
}
static void searchTask(void *)
{
    {
        Songs found;
        search(found);
        lvgl_port_lock(-1);
        if (!searched || found.paths != songs.paths) { songs = std::move(found); rebuild = true; }
        searched = true;
        searching = false;
        lvgl_port_unlock();
    }
    vTaskDelete(nullptr);
}
static void onSong(lv_event_t *e)
{
    const size_t i = (size_t)(intptr_t)lv_event_get_user_data(e);
    if (rebuild || i >= songs.at.size()) return;
    playerStart(songs.path(i));
    uiOpenMusic();
}
static void songsBuild(lv_obj_t *t)
{
    lv_obj_t *p = page(t, "Musik der Uhr");
    if (!sdMount()) { wrapped(p, "Keine SD-Karte gefunden.", &font_de_20, GREY); return; }
    if (songs.at.empty()) {
        wrapped(p, searched ? "Auf der SD-Karte ist keine Musik, die die Uhr spielen kann. Sie spielt MP3 und WAV.\n\n"
                              "Mit der Handy-App kannst du Lieder auf die Uhr kopieren: Seite Uhr, dann Dateien." : "Suche Musik...", &font_de_20, GREY);
        return;
    }
    for (size_t i = 0; i < songs.at.size() && i < songRows; i++) {
        const String path = songs.path(i);
        const int slash = path.lastIndexOf('/');
        const String dir = path.substring(0, slash);
        item(p, LV_SYMBOL_AUDIO, path.substring(slash + 1, path.length() - 4).c_str(),
             slash > 0 ? dir.substring(dir.lastIndexOf('/') + 1).c_str() : "SD-Karte", onSong, i);
    }
    if (songs.at.size() > songRows) button(p, "Weitere anzeigen", [](lv_event_t *) { songRows += PAGE_ROWS; rebuild = true; }, nullptr, 340);
}
static void songsOpen(lv_obj_t *t)
{
    songsBuild(t);
    if (looked || searching) return;              // nur einmal pro Öffnen, nicht bei jedem Neuaufbau
    looked = searching = true;
    if (xTaskCreatePinnedToCore(searchTask, "lieder", 6144, nullptr, 1, nullptr, 0) != pdPASS) searching = false;
}
static void songsTick()
{
    if (!rebuild) return;
    rebuild = false;
    uiRebuildTool();
}
static void songsClose() { songRows = PAGE_ROWS; rebuild = looked = false; }
static bool songsSwipe(lv_dir_t dir)              // nach rechts: zurück zur Seite Musik
{
    if (dir != LV_DIR_RIGHT) return false;
    uiOpenMusic(TO_RIGHT);
    return true;
}
const Tool SONGS_TOOL = { "songs", songsOpen, songsTick, songsClose, nullptr, nullptr, songsSwipe };
