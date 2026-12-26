// Einstellungen als Textdatei /smartwatch.cfg auf der SD-Karte.
#include <SD_MMC.h>
#include "app.h"

Settings settings;
static const char *FILE_NAME = "/smartwatch.cfg";

bool sdMount()
{
    static bool mounted = false;
    if (mounted) return true;
    pinMode(17, OUTPUT);
    digitalWrite(17, HIGH);                       // Karte im SD-Modus halten
    SD_MMC.setPins(2 /*CLK*/, 1 /*CMD*/, 3 /*D0*/);
    mounted = SD_MMC.begin("/sdcard", true);
    return mounted;
}

void settingsLoad()
{
    if (!sdMount()) return;
    File f = SD_MMC.open(FILE_NAME);
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n');
        int eq = l.indexOf('=');
        if (eq < 0) continue;
        String k = l.substring(0, eq);
        int v = l.substring(eq + 1).toInt();
        if (k == "brightness") settings.brightness = constrain(v, 10, 100);
        else if (k == "timeout") settings.timeout = constrain(v, 10, 300);
        else if (k == "accent") settings.accent = constrain(v, 0, ACCENT_COUNT - 1);
        else if (k == "seconds") settings.seconds = v;
        else if (k == "digital") settings.digital = v;
        else if (k == "hour24") settings.hour24 = v;
        else if (k == "mph") settings.mph = v;
        else if (k == "saver") settings.saver = v;
        else if (k == "wifi") settings.wifi = v;
        else if (k == "popup") settings.popup = v;
        else if (k == "vibration") settings.vibration = v;
    }
    f.close();
}

bool settingsSave()
{
    if (!sdMount()) return false;
    File f = SD_MMC.open(FILE_NAME, FILE_WRITE);
    if (!f) return false;
    size_t n = f.printf("brightness=%d\ntimeout=%d\naccent=%d\nseconds=%d\ndigital=%d\nhour24=%d\nmph=%d\n",
                        settings.brightness, settings.timeout, settings.accent, settings.seconds,
                        settings.digital, settings.hour24, settings.mph);
    n += f.printf("saver=%d\nwifi=%d\npopup=%d\nvibration=%d\n", settings.saver, settings.wifi, settings.popup, settings.vibration);
    f.close();
    return n > 0;
}
