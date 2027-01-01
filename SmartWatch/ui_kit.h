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
lv_obj_t *entry(lv_obj_t *parent, const String &title, const String &text, bool unread, uint32_t color, lv_event_cb_t cb, uint32_t user);   // Zeile einer Liste
bool phoneReady();                                // sonst sagt es, was fehlt
uint32_t accentColor();

extern lv_obj_t *overlay;                         // liegt über den Seiten; nullptr = keine
extern bool overlayLocked;                        // Wischen schliesst sie nicht
lv_obj_t *openOverlay(const char *title);
void closeOverlay();
void onClose(lv_event_t *);
typedef void (*TextDone)(const String &);
void askText(const char *title, TextDone done, const char *initial = "");

// Bewegungen (motion.cpp); im Energiesparmodus und bei dunklem Display springt alles direkt ans Ende
struct MotionPose { int x, y, w, h, radius; };
bool motionTake(lv_obj_t *o, lv_img_dsc_t &into);
void motionStart(const lv_img_dsc_t &image, const MotionPose &start, const MotionPose &end, int ms, void (*done)(), int color = -1);
void motionFinish();                              // sofort ans Ende
bool motionRunning();
void glide(lv_obj_t *arcOrBar, int value, int ms = 400);
void refill(lv_obj_t *arcOrBar);                  // von null an füllen
void shake(lv_obj_t *o);
void rise(lv_obj_t *o, int distance);
void pop(lv_obj_t *o, int size);
void pulse(lv_obj_t *o, uint32_t color, int seconds);
void pressable(lv_obj_t *o, int shrink = 4);      // Rückmeldung unter dem Finger
bool uiMayMove();
enum Way { STILL, FROM_RIGHT, FROM_LEFT, FROM_TOP, FROM_BOTTOM, GROW, TO_RIGHT, TO_BOTTOM, TO_TOP };
void uiEnter(lv_obj_t *full, Way way = FROM_BOTTOM);         // ein neues Vollbild in lv_layer_top() hereinbringen
void uiLeave(lv_obj_t *full, Way way = TO_BOTTOM, bool locked = false);     // hinausschieben und löschen; der Aufrufer vergisst es sofort
void uiBack();                                    // die nächste Überlagerung ist ein Schritt zurück

void uiWantScreen();                              // schaltet das Display ein
void uiForceBrightness(int percent);              // -1 = wie eingestellt
void uiDarkBattery(bool dark);                    // Akkuanzeige auf hellem Grund
bool uiInCall();                                  // es klingelt oder die Anrufanzeige ist offen
bool uiRinging();                                 // ein Anruf klingelt gerade
bool uiOnClock();                                 // das Zifferblatt ist die aktuelle Seite
void uiOpenApps();
void uiOpenMusic(Way way = FROM_RIGHT);
void uiVolume(int by);                            // Lautsprecher lauter oder leiser
bool uiBrowserVisible();
bool uiWifiOff();                                 // true = Energiesparen lässt kein WLAN zu und sagt es; sonst schaltet es WLAN ein
void uiChooseWifi();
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
extern const Tool ALARM_TOOL, SNAKE_TOOL, MERGE_TOOL, TIMERS_TOOL, FILES_TOOL, DRAW_TOOL, BROWSER_TOOL, RECORDER_TOOL, SONGS_TOOL;

// Ein Bild anzeigen (files.cpp): label steht da, bis es gelesen ist
lv_obj_t *pictureBegin(lv_obj_t *parent, const char *text);
void pictureData(uint8_t *data, size_t size);     // JPEG oder PNG aus malloc(), wird danach freigegeben
void pictureTick();
void pictureLarge(uint8_t *data, size_t size);    // dasselbe Foto in einer grösseren Fassung, zum Vergrössern

// Ein Bild vergrössern (zoom.cpp). Die Bildpunkte (RGB565 wie im Display) gehören dem, der sie gibt, und bleiben, solange overlay bleibt
struct ZoomPicture { const uint8_t *pixels; int w, h; };
void zoomOpen(const ZoomPicture &p, float x, float y);       // x, y: die angetippte Stelle, 0 bis 1
void zoomSharper(const ZoomPicture &p);           // dasselbe Bild mit mehr Bildpunkten
void zoomNote(const char *text);
bool zoomClose();                                 // false = es war nicht offen
bool zoomPinched();                               // zwei Finger: das ist kein Wischen

// Die Karte der Navigation (mapview.cpp)
lv_obj_t *mapViewBuild(lv_obj_t *page);           // gibt die Fläche zurück, auf der die Karte liegt
bool mapViewSmall();                              // Vollbild schliessen; false = war nicht offen
bool mapViewBright();                             // eine helle Karte füllt das Display

// Die Seite einer Datei (files.cpp); fileShowTick() ruft die App auf, aus der sie kommt
void fileShow(const String &path, uint32_t size, uint32_t time);
void fileShowTick();

// Mikrofon und Liste der Lieder (sound.cpp)
String recordingTitle(const char *name);
void soundTick();                                 // aus tick()
bool songsSearching();

// Fotos aus Nachrichten (photo.cpp)
void photoShow(lv_obj_t *parent, uint32_t id);
void photoTick();
bool photoWantLarge();                            // das offene Foto grösser holen; false = geht gerade nicht
void photoDropLarge();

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
void faceFill();                                  // Ringe von null an füllen
