// Gemeinsame Datentypen. Alle Daten und die Oberfläche werden nur unter lvgl_port_lock() angefasst.
#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include <vector>
#include <map>
#include <string>

LV_FONT_DECLARE(font_de_20);
LV_FONT_DECLARE(font_de_28);
LV_FONT_DECLARE(font_de_44);
LV_FONT_DECLARE(font_digits_110);
LV_FONT_DECLARE(font_digits_56);

struct Message { uint32_t id; String src, title, body; bool chat, unread; std::vector<uint32_t> photos = {}; };   // chat: steht auch in State.chats
static const char *const FW_VERSION = "2.22.0";   // bei jeder Änderung erhöhen: daraus entsteht das Release auf GitHub
// WhatsApp und Signal: Namen dauerhaft (contacts.cpp), Verlauf nur im Arbeitsspeicher
enum ChatApp { APP_WHATSAPP, APP_SIGNAL, APP_COUNT, APP_NONE = -1 };
struct ChatLine {
    String text; bool mine; time_t at;
    uint32_t id; String note;                 // eigene Nachricht: Auftrag und sein Stand; sonst Nummer vom Handy
    std::vector<uint32_t> photos = {};        // Nummern der Fotos, die das Handy dazu hat (photo.cpp)
};
struct Chat {
    uint32_t uid; int app; String name;
    uint32_t id;                              // letzte Mitteilung
    bool saved, book;                         // hat schon geschrieben / steht im Telefonbuch vom Handy
    int unread;
    std::vector<ChatLine> lines;              // älteste zuerst
};
static const int NAV_ICON = 64;
struct State {
    std::vector<Chat> chats;                  // alle Kontakte, zuletzt aktive zuerst, dann nach Name
    std::vector<Message> messages;            // neueste zuerst
    bool phoneApp = false;                    // die SmartWatch-App ist verbunden
    String navText, navDistance, navEta, navAction;
    bool phoneNav = false, navOwn = false, navBuzz = false, phoneMap = false;     // die Handy-App kann navigieren; sie tut es gerade; kurz vor dem Abbiegen; sie schickt Kacheln
    uint8_t navIcon[NAV_ICON * NAV_ICON / 8]; bool hasNavIcon = false;   // Pfeil aus Google Maps, 1 Bit pro Punkt
    String artist, track; bool playing = false;
    String weather;
    String forecast, events;                  // Zeilen für die Apps Wetter und Kalender, siehe tools.cpp
    bool eventsAllowed = true;                // das Handy darf den Kalender lesen
    int battery = -1; bool charging = false;
    uint32_t lastAt = 0;                     // letzte Daten vom Handy
    float speed = 0, altitude = 0;             // vom Handy-GPS, km/h und m
    uint32_t gpsAt = 0; bool gpsWanted = false;
    double lat = 0, lon = 0; float course = -1; bool hasPos = false; uint32_t posAt = 0;
    uint32_t timeAt = 0;                       // millis() der letzten Uhrzeit vom Handy (Anfang jeder Verbindung)
    int steps = -1;                            // heute; -1 = kein Sensor
};
extern State state;

// Einstellungen (settings.cpp)
// Ab FACE_LAYOUTS aus einer Liste von Elementen (face.cpp): erst die eingebauten, FACE_CUSTOM ist selbst gestaltet
enum Face { FACE_SPORT, FACE_DIGITAL, FACE_SIMPLE, FACE_LAYOUTS, FACE_AGENDA = FACE_LAYOUTS, FACE_BIG, FACE_CLASSIC, FACE_CUSTOM, FACE_COUNT };
// Wecker (alarm.cpp). days: Bit 0 = Montag bis Bit 6 = Sonntag, 0 = einmal
struct Alarm { int minutes; int days; bool on; };
struct Note { bool done; String text; };
struct Timer { int seconds; String name; };       // gespeicherter Timer (timers.cpp)
struct Running { time_t end; int left; String name; };    // gestarteter Timer; end 0 = angehalten, dann bleiben left Sekunden
static const size_t MAX_ALARMS = 8, MAX_NOTES = 20, MAX_TIMERS = 8, MAX_FACES = 6, MAX_FACE = 600;      // MAX_FACE: Bytes
// Kennungen der Apps, die Einzelheiten stehen in APPS (ui.cpp). "more" und "settings" bleiben immer: Dort koppelt man die Uhr
static const char *const APP_IDS[] = { "messages", "ai", "nav", "speed", "music", "timer", "alarm", "light", "calc", "notes", "weather",
                                       "calendar", "camera", "dice", "snake", "2048", "timers", "files", "draw", "web", "recorder", "more", "settings" };
struct Settings {
    int brightness = 80, timeout = 30, goal = 10000;      // Prozent, Sekunden, Schritte am Tag
    int volume = 60;                                      // Lautsprecher, Prozent (player.cpp)
    bool hour24 = true, mph = false, saver = false, wifi = true, popup = true, vibration = true;
    bool quiet = false, lockWake = false;                 // Ruhezeit; bei jedem Einschalten sperren (lock.cpp)
    int quietFrom = 22 * 60, quietTo = 7 * 60;            // Minuten seit Mitternacht
    bool mapTurn = true;                                  // Karte: Fahrtrichtung oben statt Norden
    int mapLook = 0;                                      // Karte: 0 = dunkel, sobald es draussen dunkel ist, 1 = hell, 2 = dunkel
    // Zifferblatt
    int face = FACE_SPORT, custom = 0, dim = 30;          // custom: Platz in faces; dim: Hintergrund so viele Prozent dunkler
    uint32_t hands = 0x3BD12F, rings = 0x3BD12F, text = 0x22E6E0;
    bool seconds = true, digital = true, steps = true, weather = true, battery = true, messages = true, date = true;
    String bg;                                            // Hintergrundbild (background.cpp), leer = keines
    std::vector<String> replies = { "Ja", "Nein", "OK", "Danke!", "Bin unterwegs", "Melde mich später" };
    std::vector<String> apps = { "messages", "ai", "nav", "speed", "music", "timer", "timers", "alarm", "light", "files", "web", "recorder", "more", "settings" };   // in dieser Reihenfolge
    std::vector<Alarm> alarms;
    std::vector<Note> notes;
    std::vector<Timer> timers = { { 9 * 60, "Pasta" }, { 45 * 60, "Wäsche" } };
    std::vector<Running> running;                         // nur an der Uhr, das Handy bekommt sie nicht
    std::vector<String> faces;                            // eigene Zifferblätter, siehe face.cpp
};
static const int PRESET_COUNT = 4;
static const uint32_t PRESETS[PRESET_COUNT] = { 0x3BD12F, 0xFF7A00, 0x2F9BFF, 0xFF3040 };
extern Settings settings;
bool sdMount();
void settingsLoad();
bool settingsSave();
bool settingsSet(const String &key, const String &value);   // prüft den Wert; false = unbekannt oder ungültig
bool quietTime();                             // jetzt ist Ruhezeit
String settingsJson();                        // alles für die Handy-App
void settingsReport();

// Hintergrundbilder auf der SD-Karte (background.cpp): 410 x 502, RGB565, höheres Byte zuerst
bool backgroundId(const String &id);          // gültiger Name eines Bildes
const lv_img_dsc_t *backgroundImage();        // Bild aus den Einstellungen; nullptr = keines. Nur unter lvgl_port_lock()
void backgroundKeep(const String &ids);       // alle anderen löschen, das eingestellte bleibt
bool backgroundControl(const String &cmd);    // Übertragung vom Handy, siehe ota.cpp
bool backgroundData(const uint8_t *data, size_t length);
bool backgroundBusy();
void backgroundPoll();

// Dateien auf der SD-Karte (transfer.cpp). Pfade beginnen mit "/"
struct Folder {
    struct Entry { uint32_t name, size, time; bool folder; };                 // time: Datum und Zeit wie auf der Karte (FAT)
    std::vector<Entry> entries;                   // Ordner zuerst, dann nach Name
    std::vector<char> names;                      // alle Namen am Stück, das schont den Speicher
    bool more = false;                            // es gibt noch mehr, als hier Platz haben
    const char *name(size_t i) const { return &names[entries[i].name]; }
    bool read(const String &path);
};
bool pathOk(const String &path);
String pathIn(const String &folder, const char *name);
bool transferControl(const String &cmd);      // vom Handy, siehe ota.cpp
bool transferData(const uint8_t *data, size_t length);
void transferPoll();
bool transferBusy();
int  transferPercent(String &path);           // -1 = nichts unterwegs
void fileDelete(const String &path);          // Datei oder leerer Ordner; geschieht in loop()
bool fileDeleted(String &error);              // true = erledigt, error leer = gelöscht
void filePhoneSays(const String &text);       // Antwort der Handy-App auf Abspielen oder Kopieren (files.cpp)
bool filesDecoding();                         // ein Bild wird gerade gelesen

// Fotos aus Nachrichten (photo.cpp)
bool photoControl(const String &cmd);         // vom Handy, siehe ota.cpp
bool photoData(const uint8_t *data, size_t length);
void photoPoll();
bool photoBusy();
bool webBusy();                               // der Browser lädt gerade (webload.cpp)
bool webOffline();                            // true = keine Verbindung mehr offen; sonst schliesst der Browser sie jetzt
bool drawSaving();                            // eine Zeichnung wird gerade gespeichert (draw.cpp)
void photoPhoneSays(uint32_t id, const String &text);    // das Handy kann es nicht schicken

// Musik aus dem Lautsprecher (player.cpp)
bool playable(const char *name);
void playerStart(const String &path, bool alone = false);      // spielt ab hier den ganzen Ordner; alone: nur diese Datei
bool playerPlays(const String &path);         // diese Datei läuft, macht Pause oder kommt gleich
bool playerActive();                          // spielt oder macht Pause
bool playerPlaying();
void playerPause(bool on);
void playerSkip(int by);                      // 1 = weiter, -1 = zurück
void playerStop();
void playerEnd();                             // wartet, bis es wirklich still ist
void playerSilence();                         // Pause, und die Leitungen fürs Mikrofon freigeben
void playerRelease(const String &path);       // aufhören, falls gerade diese Datei spielt
int  playerSeconds();
int  playerPercent();
String playerTitle();
String playerError();                         // leer = kein Fehler seit dem letzten Aufruf

// Bluetooth (ble_link.cpp)
bool bleBegin();                              // false = Bluetooth startet nicht
void blePoll(void (*line)(const std::string &) = nullptr);   // Zeilen empfangen und senden; ohne line an gbHandleLine
bool bleEnd();                                // trennen und Funk ganz ausschalten; geht nur, wenn kein Auftrag läuft
void bleGoodbye();                            // nur noch trennen, vor einem Neustart
bool bleIdle();                               // nichts mehr zu senden
void bleHello();                              // meldet sich beim Handy noch einmal an, z. B. nach der kurzen Kontrolle
bool bleOtaReport(const String &s);           // false = Puffer voll
bool bleConnected();                          // verbunden, gekoppelt und verschlüsselt
int  bleBonds();                              // Anzahl gekoppelter Geräte; -1 = Bluetooth ist aus
void bleSetPairing(bool open);                // ein weiteres Gerät darf sich koppeln; das erste darf es immer
int  blePairCode();                           // diesen Code am Handy eingeben; -1 = gerade keine Kopplung
void blePairCancel();                         // Kopplung abbrechen
void bleForgetAll();                          // alle Kopplungen löschen
extern bool uiTest;                           // Testbetrieb (diag.cpp): nichts mit dem Handy austauschen
void bleSend(const String &json);             // eine Zeile an das Handy
uint32_t bleVoiceChunk();                     // so viele Bytes passen in ein Tonpaket
void bleSendVoice(uint32_t offset, const uint8_t *data, size_t length);
bool bleSendFile(uint32_t offset, const uint8_t *data, size_t length);     // false = Puffer voll, noch einmal versuchen
extern bool bleShortVisit;                    // Kontrolle im Schlaf: das Handy soll nur Mitteilungen schicken

// Protokoll (gadgetbridge.cpp)
void gbHandleLine(const std::string &line);
void gbSetTime(const std::string &line);
String jsonQuote(const String &s);
void appsReport(const String &known);         // Liste aller Apps für die Handy-App (ui.cpp)
uint32_t newId();                             // Nummer für einen Auftrag ans Handy
void chatSend(uint32_t uid, const String &text);   // eigene Nachricht anhängen und dem Handy übergeben
void chatAdd(int app, const String &name, bool book);   // Kontakt ohne Verlauf
void chatSort();                              // Kontakte ohne Verlauf nach Name ordnen
char nameLetter(const String &name);          // A bis Z, sonst #

// Kontakte (contacts.cpp)
static const size_t MAX_CONTACTS = 600;
void contactsLoad();
bool contactSave(int app, const String &name);
void contactsCheck(const String &phoneRevision);
void contactsReceive(int app, const String &name);
void contactsFinish(const String &phoneRevision, size_t count);

// Netzwerk und Dateien (net.cpp)
void netBegin();
void netPoll();
void netEnable(bool on, bool force = false);  // aus erst, wenn Browser und Karte ihre Verbindungen geschlossen haben: weiter aufrufen, bis !netOn()
bool netOn();
bool netLeaving();                            // soll ausgehen: nichts Neues mehr verbinden
bool filesActive();

// Update über Bluetooth (ota.cpp)
void otaControl(const String &cmd);           // vom Handy, siehe ble_link.cpp
void otaData(const uint8_t *data, size_t length);
void otaEnable(bool on);
int  otaPercent();                            // -1 = kein Update läuft
void otaPoll();
void diagPoll();                              // diag.cpp
extern volatile bool displayOff;
void netScan();
int  netScanResult(std::vector<String> &names);  // -1 = läuft noch
void netConnect(const String &ssid, const String &pass);
String netStatus();
bool netConnected();
bool netKnown();                              // ein WLAN ist gespeichert
String filesStart(bool hotspot);              // liefert die Anleitung für den Bildschirm
void filesStop();

// Schrittzähler (steps.cpp)
bool stepsBegin();
void stepsPoll();
void stepsReport();                           // Stand von heute ans Handy
void stepsDiag();
void stepsSleep();                            // speichern und Sensor abschalten
void stepDaysReport();                        // die letzten Tage, falls das Handy sie verpasst hat
void uiGoalReached();

// Akkuverlauf (battery.cpp): bleibt im Schlaf erhalten, bis das Handy ihn hat
void batteryLog(int percent, bool charging);
void batteryReport();
void batteryDrop(uint32_t untilMinute);

// Sperre mit PIN (lock.cpp)
void lockBegin();
bool lockActive();                            // Gesperrt: nur Zifferblatt, Wecker, Licht und der Hinweis auf Neues
void lockScreenOn();                          // das Display geht an
void lockTick();
void lockNews();                              // eine neue Nachricht kam
void lockCommand(const String &salt, const String &hash, bool setPin, const String &lost);     // vom Handy
void lockReport();

// Stromregler AXP2101 (SmartWatch.ino): Ausgang ALDO1 bis ALDO4 einschalten, falls er aus ist
void pmuRailOn(int aldo);

// Schlaf bei dunklem Display (nap.cpp): Bluetooth ist aus, der Speicher bleibt erhalten
void napPoll();
unsigned napCount();

// Fehlersuche (report.cpp)
extern volatile uint32_t loopAt;               // wann loop() zuletzt lief
void reportBegin();                           // warum die Uhr neu gestartet ist
void reportSend();                            // dem Handy melden, landet dort im Protokoll
void reportWatch(bool screenOn);              // aus der Anzeige: startet neu, wenn loop() hängt
// Hört kurz, ob das Handy einen Anruf meldet (listen.cpp). Nur zwischen bleEnd() und bleBegin()
bool listenBegin();
bool listenForCall();
void listenEnd();

// Tiefschlaf (sleep.cpp)
static const uint32_t BOOT_HOLD_MS = 3000;
void sleepResume();                           // ganz am Anfang von setup(): kehrt nur zurück, wenn die Uhr starten soll
void sleepNow(void (*screenPower)(bool on));  // kehrt nicht zurück
void restartNow(void (*screenPower)(bool on));        // ebenso, startet aber gleich neu
void bootPinBegin();                          // BOOT einrichten, ohne Unterbrechung
void sleepHolding(bool on);                    // BOOT wird schon länger gehalten; false = doch losgelassen
enum { WHY_HANG, WHY_BLE_OFF, WHY_BLE_ON };
void reportRestart(uint32_t why);             // neu starten und danach sagen, warum
String reportLast();                          // Grund des letzten Starts, für „Mehr“
void sleepAnnounced();                        // langer Druck: Ab jetzt führt auch ein Absturz in den Tiefschlaf
String sleepNote(bool &odd);                  // wie die Uhr aus dem Tiefschlaf kam; odd = wohl ungewollt
void sleepPlan();                             // der nächste Neustart führt in den Tiefschlaf
extern volatile bool sleepWanted, restartWanted;      // von ui.cpp gesetzt, von loop() ausgeführt

// Wecker (alarm.cpp)
time_t alarmNext();                           // wann der nächste klingelt, auch Timer und nach dem Schlummern; 0 = keiner
time_t alarmNextRing();                       // dasselbe ohne Timer
void alarmSince(time_t t);                    // nach dem Tiefschlaf: auch klingeln, was seit t fällig war

void timersShift(long seconds);               // die Uhr wurde zum ersten Mal gestellt

// Vibration (vibrate.cpp)
enum Vibration { VIB_STOP, VIB_SHORT, VIB_MESSAGE, VIB_ALARM, VIB_CALL, VIB_BATTERY, VIB_WAKE };
void vibrateEnd(Vibration v);                 // nur beenden, wenn gerade dieses Muster läuft
void vibrateBegin();
bool vibrate(Vibration v);                    // kehrt sofort zurück; false = vibriert nicht
bool vibrating();

// Mikrofon (audio.cpp)
static const int MIC_RATE = 16000;
bool micStart();
int  micRead(int16_t *mono, int samples);
void micStop();
void micRest();                               // Baustein in Ruhe; zählt auch, wenn er nie lief
void playerRest();

// Aufnahmen auf die SD-Karte (recorder.cpp)
static const char *const RECORDINGS = "/aufnahmen";
bool recorderStart();                         // false = Mikrofon besetzt
void recorderStop();                          // speichert, was da ist; kehrt sofort zurück
void recorderEnd();                           // wartet, bis die Datei fertig ist
bool recorderActive();
int  recorderSeconds();
int  recorderLevel();                         // Lautstärke 0..32767
const char *recorderError();                  // einmal nach dem Ende; nullptr = kein Fehler
bool recorderWrites(const String &file);      // in diese Datei wird gerade aufgenommen

// Gemini und Diktat über das Handy (ai.cpp). Aufrufe nur unter lvgl_port_lock()
enum AiKind { AI_ASK, AI_REPLY };             // Frage beantworten / gesprochene Nachricht aufschreiben
enum AiPhase { AI_IDLE, AI_RECORDING, AI_WAITING };
void aiAck(uint32_t id, uint32_t offset);     // vom Handy: Ton bis hier angekommen
void aiResult(uint32_t id, const String &status, const String &question, const String &text);   // status: note, ok, fail
bool aiStartVoice(AiKind kind);               // false = letzter Auftrag läuft noch
bool aiStartText(const String &question);
void aiFinish();                              // Aufnahme beenden und absenden
void aiCancel();
void aiForget();                              // neues Gespräch
AiPhase aiPhase();
AiKind aiKind();
int  aiLevel();                               // Lautstärke 0..32767
int  aiSeconds();
void uiAiNote(AiKind kind, const String &question, const String &text);
void uiAiDone(AiKind kind, bool ok, const String &question, const String &text);

// Karte (map.cpp, mapdraw.cpp, mapview.cpp), der Rest steht in map.h
void mapBegin();
bool mapLoading();
bool mapOffline();                            // true = keine Verbindung mehr offen; sonst schliesst die Karte sie, siehe netLeaving()
bool mapByPhone();                            // das Handy kann gerade Kacheln schicken
bool mapArrived(uint8_t *data, size_t length, int z, int x, int y);      // vom Handy, aus malloc(); false = später nochmals
void mapPhoneSays(const String &text);        // das Handy kann keine schicken
unsigned mapStackFree();
void mapRouteChanged();

// Navigation über die Handy-App (navigate.cpp), nur unter lvgl_port_lock()
void routeSet(const String &polyline);        // leer = keine Route
void navigateReceive(const String &kind, const String &list, int number, const String &text);
void navigateTick();
void navigateFind();
void navigateList();
void navigateMenu();


// Oberfläche (ui.cpp)
bool uiMapVisible();
void uiMapChanged();
void uiBegin(void (*screenPower)(bool on), void (*brightness)(int percent));
void uiWake();                                // hält das eingeschaltete Display an; schaltet es nicht ein
uint32_t uiQuietFor();                        // so viele ms darf die Uhr schlafen; 0 = gerade beschäftigt. Unter lvgl_port_lock()
void uiBootButton();                          // Display ein/aus
void uiMessagesChanged();
void uiNewMessage();
void uiChatChanged(uint32_t uid);              // offenen Chat neu zeichnen
void uiPhotoAdded(uint32_t id);               // zu dieser Mitteilung gibt es jetzt ein Foto
void uiShowMessages();
void uiShowNav();
void uiShowClock();
void uiNavChanged();
void uiMusicChanged();
void uiWeatherChanged();
void uiToolChanged();                         // neue Daten für die offene App
void uiCameraDone(const String &text);
void uiOwnSettingChanged();                   // Wecker oder Notizen an der Uhr geändert: speichern und dem Handy melden
void uiSettingsChanged();                     // die Handy-App hat etwas umgestellt
void uiUpdateOffer(const String &version);
void uiCall(const String &cmd, const String &who);
void uiAlert(const String &title, const String &text);
