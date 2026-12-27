// Gemeinsame Datentypen. Alle Daten und die Oberfläche werden nur unter lvgl_port_lock() angefasst.
#pragma once
#include <Arduino.h>
#include <lvgl.h>
#include <vector>
#include <map>
#include <string>

LV_FONT_DECLARE(font_de_20);
LV_FONT_DECLARE(font_de_28);
LV_FONT_DECLARE(font_digits_110);
LV_FONT_DECLARE(font_digits_56);

struct Message { uint32_t id; String src, title, body; bool chat, unread; };   // chat: steht auch in State.chats
static const char *const FW_VERSION = "2.2.0";   // bei jeder Änderung erhöhen: daraus entsteht das Release auf GitHub
// WhatsApp und Signal: Namen dauerhaft (contacts.cpp), Verlauf nur im Arbeitsspeicher
enum ChatApp { APP_WHATSAPP, APP_SIGNAL, APP_COUNT, APP_NONE = -1 };
struct ChatLine { String text; bool mine; time_t at; uint32_t id; String note; };   // id/note: eigene Nachricht und ihr Stand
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
    uint8_t navIcon[NAV_ICON * NAV_ICON / 8]; bool hasNavIcon = false;   // Pfeil aus Google Maps, 1 Bit pro Punkt
    String artist, track; bool playing = false;
    String weather;
    int battery = -1; bool charging = false;
    String lastType; uint32_t lastAt = 0;    // Diagnose: letzte Daten vom Handy
    float speed = 0, altitude = 0;             // vom Handy-GPS, km/h und m
    uint32_t gpsAt = 0; bool gpsWanted = false;
    double lat = 0, lon = 0; float course = -1; bool hasPos = false; uint32_t posAt = 0;
    int mapZoom = 16;
    uint32_t timeAt = 0;                       // millis() der letzten Uhrzeit vom Handy (Anfang jeder Verbindung)
    int steps = -1;                            // heute; -1 = kein Sensor
};
extern State state;

// Einstellungen (settings.cpp)
static const int ACCENT_COUNT = 4;
struct Settings { int brightness = 80, timeout = 30, accent = 0; bool seconds = true, digital = true, hour24 = true, mph = false, saver = false, wifi = true, popup = true, vibration = true; };
extern Settings settings;
bool sdMount();
void settingsLoad();
bool settingsSave();

// Bluetooth (ble_link.cpp)
bool bleBegin();                              // false = Bluetooth startet nicht
void blePoll(void (*line)(const std::string &) = nullptr);   // Zeilen empfangen und senden; ohne line an gbHandleLine
bool bleEnd();                                // trennen und Funk ganz ausschalten; geht nur, wenn kein Auftrag läuft
bool bleIdle();                               // nichts mehr zu senden
void bleHello();                              // meldet sich beim Handy noch einmal an, z. B. nach der kurzen Kontrolle
void bleOtaReport(const String &s);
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
extern bool bleShortVisit;                    // Kontrolle im Schlaf: das Handy soll nur Mitteilungen schicken

// Protokoll (gadgetbridge.cpp)
void gbHandleLine(const std::string &line);
void gbSetTime(const std::string &line);
bool gbIsMessage(const std::string &line);
extern time_t chatTime;                       // Uhrzeit für neue Chatzeilen; 0 = jetzt
String jsonQuote(const String &s);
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
void netEnable(bool on);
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
String filesStart(bool hotspot);              // liefert die Anleitung für den Bildschirm
void filesStop();

// Schrittzähler (steps.cpp)
static const int STEP_GOAL = 10000;            // Tagesziel
bool stepsBegin();
void stepsPoll();
void stepsReport();                           // Stand von heute ans Handy
void stepsDiag();
void stepsSleep();                            // speichern und Sensor abschalten
void uiGoalReached();

// Stromregler AXP2101 (SmartWatch.ino): Ausgang ALDO1 bis ALDO4 einschalten, falls er aus ist
void pmuRailOn(int aldo);
void batteryBeginAlone();                     // Akku einmal prüfen, ohne dass Display und Touch laufen

// Schlaf bei dunklem Display (nap.cpp): Bluetooth ist aus, der Speicher bleibt erhalten
void napPoll();
unsigned napCount();
// Hört kurz, ob das Handy einen Anruf meldet (listen.cpp). Nur zwischen bleEnd() und bleBegin()
bool listenBegin();
bool listenForCall();
void listenEnd();

// Tiefschlaf (sleep.cpp)
static const uint32_t BOOT_HOLD_MS = 3000;
void sleepResume();                           // ganz am Anfang von setup(): kehrt nur zurück, wenn die Uhr starten soll
void sleepNow(void (*screenPower)(bool on));  // kehrt nicht zurück
void sleepShowMissed();                       // im Schlaf gefundene Mitteilungen anzeigen
extern volatile bool sleepWanted;             // von ui.cpp gesetzt, von loop() ausgeführt

// Vibration (vibrate.cpp)
enum Vibration { VIB_STOP, VIB_SHORT, VIB_MESSAGE, VIB_ALARM, VIB_CALL, VIB_BATTERY };
void vibrateBegin();
bool vibrate(Vibration v);                    // kehrt sofort zurück; false = vibriert nicht
bool vibrating();

// Mikrofon (audio.cpp)
static const int MIC_RATE = 16000;
bool micStart();
int  micRead(int16_t *mono, int samples);
void micStop();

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

// Karte (map.cpp)
static const int MAP_W = 410, MAP_H = 360, MAP_Y = 142;
void mapBegin(lv_obj_t *image);
bool mapShown();
bool mapLoading();
unsigned mapStackFree();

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
void uiShowMessages();
void uiShowNav();
void uiShowClock();
void uiNavChanged();
void uiMusicChanged();
void uiWeatherChanged();
void uiUpdateOffer(const String &version);
void uiCall(const String &cmd, const String &who);
void uiAlert(const String &title, const String &text);
