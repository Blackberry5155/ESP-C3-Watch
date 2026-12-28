// Bausteine der Oberfläche (ui.cpp) für die Apps in alarm.cpp, tools.cpp und games.cpp. Nur unter lvgl_port_lock() benutzen.
#pragma once
#include "app.h"

void setText(lv_obj_t *label, const char *text);  // nur bei Änderung neu zeichnen
lv_obj_t *label(lv_obj_t *parent, const char *text, const lv_font_t *font = &font_de_20, uint32_t color = 0xFFFFFF);
lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *user = nullptr, int w = 170, uint32_t color = 0x2A2A2E);
lv_obj_t *page(lv_obj_t *parent, const char *title);     // senkrecht angeordnete Seite
lv_obj_t *row(lv_obj_t *parent);
lv_obj_t *wrapped(lv_obj_t *parent, const char *text, const lv_font_t *font = &font_de_20, uint32_t color = 0xFFFFFF);
lv_obj_t *box(lv_obj_t *parent, int w, int h, int radius, uint32_t bg, uint32_t border, int borderWidth);
uint32_t accentColor();

extern lv_obj_t *overlay;                         // liegt über den Seiten; nullptr = keine
extern bool overlayLocked;                        // Wischen schliesst sie nicht
lv_obj_t *openOverlay(const char *title);
void closeOverlay();
void onClose(lv_event_t *);
typedef void (*TextDone)(const String &);
void askText(const char *title, TextDone done, const char *initial = "");

void uiWantScreen();                              // schaltet das Display ein
void uiForceBrightness(int percent);              // -1 = wie eingestellt
void uiDarkBattery(bool dark);                    // Akkuanzeige auf hellem Grund
bool uiInCall();                                  // es klingelt oder die Anrufanzeige ist offen
bool uiRinging();                                 // ein Anruf klingelt gerade
bool uiOnClock();                                 // das Zifferblatt ist die aktuelle Seite
void uiOpenApps();
void uiOpenMusic();
void uiRebuildTool();                             // die offene App neu aufbauen; nicht aus ihren eigenen Ereignissen

// Eine App, die erst beim Öffnen aufgebaut wird. Alles ausser open darf nullptr sein
struct Tool {
    const char *id;                               // wie in APP_IDS
    void (*open)(lv_obj_t *page);
    void (*tick)();                               // alle 100 ms, solange man sie sieht
    void (*close)();                              // man verlässt sie
    void (*dark)();                               // das Display geht aus
    void (*changed)();                            // neue Daten vom Handy oder andere Einstellungen
    bool (*swipe)(lv_dir_t dir);                  // true = Wischen verbraucht
};
extern const Tool TOOLS[];                        // tools.cpp
extern const int TOOL_COUNT;
extern const Tool ALARM_TOOL, SNAKE_TOOL, MERGE_TOOL, TIMERS_TOOL, FILES_TOOL, DRAW_TOOL;

// Ein Bild anzeigen (files.cpp): label steht da, bis es gelesen ist
lv_obj_t *pictureBegin(lv_obj_t *parent, const char *text);
void pictureData(uint8_t *data, size_t size);     // JPEG oder PNG aus malloc(), wird danach freigegeben
void pictureTick();

// Fotos aus Nachrichten (photo.cpp)
void photoShow(lv_obj_t *parent, uint32_t id);
void photoTick();

// Wecker (alarm.cpp)
void alarmTick();                                 // aus tick()
bool alarmRinging();
void alarmSnooze();
lv_obj_t *roller(lv_obj_t *parent, int count, int selected);     // Zahlen von 00 an

// Timer (timers.cpp)
time_t timersNext();                              // wann der nächste abläuft; 0 = keiner
bool timersTake(String &name);                    // ein abgelaufener wird aus der Liste genommen
bool timersStart(int seconds, const String &name);

// Zifferblätter aus Elementen (face.cpp)
bool faceBuild(lv_obj_t *t);
void faceUpdate();
