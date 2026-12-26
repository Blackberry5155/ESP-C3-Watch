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

struct Message { uint32_t id; String src, title, body; };
struct State {
    std::vector<Message> messages;            // neueste zuerst
    String navText, navDistance, navEta, navAction;
    String artist, track; bool playing = false;
    String weather;
    int battery = -1; bool charging = false;
    String lastType; uint32_t lastAt = 0;    // Diagnose: letzte Daten vom Handy
    float speed = 0, altitude = 0;             // vom Handy-GPS, km/h und m
    uint32_t gpsAt = 0; bool gpsWanted = false;
};
extern State state;

// Einstellungen (settings.cpp)
static const int ACCENT_COUNT = 4;
struct Settings { int brightness = 80, timeout = 30, accent = 0; bool seconds = true, digital = true, hour24 = true, mph = false, saver = false, wifi = true, popup = true; };
extern Settings settings;
bool sdMount();
void settingsLoad();
bool settingsSave();

// Bluetooth (ble_link.cpp)
void bleBegin();
void blePoll();                               // aus loop(): Zeilen empfangen und senden
bool bleConnected();
void bleSend(const String &json);             // eine Zeile an Gadgetbridge

// Protokoll (gadgetbridge.cpp)
void gbHandleLine(const std::string &line);
String jsonQuote(const String &s);

// Netzwerk und Dateien (net.cpp)
void netBegin();
void netPoll();
void netEnable(bool on);
bool filesActive();

// Update über Bluetooth (ota.cpp)
class BLEServer;
void otaBegin(BLEServer *server);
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

// Oberfläche (ui.cpp)
void uiBegin(void (*screenPower)(bool on), void (*brightness)(int percent));
void uiWake();
void uiMessagesChanged();
void uiNewMessage();
void uiNavChanged();
void uiMusicChanged();
void uiWeatherChanged();
void uiCall(const String &cmd, const String &who);
void uiAlert(const String &title, const String &text);
