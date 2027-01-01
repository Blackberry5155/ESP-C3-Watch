// Karte auf der Navigationsseite: mapview.cpp bedient sie, mapdraw.cpp malt sie, map.cpp holt die Kacheln.
// Orte stehen in Bildpunkten der Zoomstufe FINE (die ganze Welt ist 256 << FINE breit).
#pragma once
#include "app.h"

static const int FINE = 18;
static const float ZOOM_MIN = 8, ZOOM_MAX = 18;

struct MapView {
    double x, y;                                  // dieser Ort ...
    float ax, ay;                                 // ... liegt hier im Bild
    float zoom, turn;                             // turn: diese Himmelsrichtung ist oben, im Uhrzeigersinn ab Norden, Bogenmass
    int w, h;
    float scale() const { return exp2f(zoom - FINE); }
    void toScreen(double wx, double wy, float &sx, float &sy) const
    {
        const float dx = (float)(wx - x) * scale(), dy = (float)(wy - y) * scale(), c = cosf(turn), s = sinf(turn);
        sx = ax + dx * c + dy * s;
        sy = ay - dx * s + dy * c;
    }
    void toWorld(float sx, float sy, double &wx, double &wy) const
    {
        const float dx = (sx - ax) / scale(), dy = (sy - ay) / scale(), c = cosf(turn), s = sinf(turn);
        wx = x + dx * c - dy * s;
        wy = y + dx * s + dy * c;
    }
};
void mapWorld(double lat, double lon, double &x, double &y);

// Was die Oberfläche sehen will (mapview.cpp), unter lvgl_port_lock()
struct MapWish { MapView view; bool dark, finger; };         // finger: wird gerade verschoben
bool mapWish(MapWish &w);                         // false = die Karte ist nicht zu sehen
void mapShow(const lv_img_dsc_t *image, const MapView &v, int missing, int found);     // ein neues Bild ist fertig
void mapHurry();                                  // gleich malen

// Malen (mapdraw.cpp)
struct Tile { int z = -1, x = 0, y = 0; bool operator==(const Tile &o) const { return z == o.z && x == o.x && y == o.y; } };
static const int MAX_NEED = 16;
bool mapDrawBegin();
int  mapStep();                                   // malt, wenn sich etwas geändert hat; so viele ms warten bis zum nächsten Mal
int  mapNeed(Tile *out);                          // höchstens MAX_NEED fehlende Kacheln, die wichtigste zuerst
bool mapStore(const uint8_t *png, size_t length, const Tile &t);       // false = kein brauchbares Bild
void mapEmpty();                                  // Kacheln aus dem Arbeitsspeicher werfen
void routeDraw(lv_color_t *to, const MapView &v); // navigate.cpp, ohne Sperre aufrufen

// Woran es liegt, dass Kacheln fehlen (map.cpp), unter lvgl_port_lock()
enum MapSource { MAP_IDLE, MAP_WIFI, MAP_PHONE, MAP_STUCK };
MapSource mapSource();
const String &mapTrouble();                       // vom Handy, leer = nichts
