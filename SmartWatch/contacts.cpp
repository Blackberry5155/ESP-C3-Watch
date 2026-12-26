// Kontakte: alle, die schon einmal über WhatsApp oder Signal geschrieben haben. /kontakte.txt auf der SD-Karte,
// pro Zeile "<App> <Name>". Gadgetbridge gibt das Telefonbuch vom Handy nicht weiter.
#include <SD_MMC.h>
#include <algorithm>
#include "app.h"

static const char *FILE_NAME = "/kontakte.txt";

void contactsLoad()
{
    if (!sdMount()) return;
    File f = SD_MMC.open(FILE_NAME);
    if (!f) return;
    std::vector<std::pair<int, String>> all;
    while (f.available() && all.size() < MAX_CONTACTS) {
        String l = f.readStringUntil('\n');
        l.trim();
        if (l.length() < 3 || l[1] != ' ' || l[0] < '0' || l[0] >= '0' + APP_COUNT) continue;
        all.push_back({ l[0] - '0', l.substring(2) });
    }
    f.close();
    std::sort(all.begin(), all.end(), [](const std::pair<int, String> &a, const std::pair<int, String> &b) {
        return strcasecmp(a.second.c_str(), b.second.c_str()) < 0; });
    for (auto &c : all) chatAdd(c.first, c.second);
}

bool contactSave(int app, const String &name)
{
    if (!sdMount()) return false;
    File f = SD_MMC.open(FILE_NAME, FILE_APPEND);
    if (!f) return false;
    size_t n = f.printf("%d %s\n", app, name.c_str());
    f.close();
    return n > 0;
}
