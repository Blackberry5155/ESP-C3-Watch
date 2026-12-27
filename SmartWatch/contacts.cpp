// Kontakte auf der SD-Karte, pro Zeile "<App> <Name>".
// /kontakte.txt: alle, die schon einmal geschrieben haben. /telefonbuch.txt: von der Handy-App, wird bei Änderungen ersetzt.
#include <SD_MMC.h>
#include <Preferences.h>
#include <algorithm>
#include "app.h"

static const char *WROTE = "/kontakte.txt", *BOOK = "/telefonbuch.txt";

static void load(const char *file, bool book)
{
    File f = SD_MMC.open(file);
    if (!f) return;
    while (f.available()) {
        String l = f.readStringUntil('\n');
        l.trim();
        if (l.length() < 3 || l[1] != ' ' || l[0] < '0' || l[0] >= '0' + APP_COUNT) continue;
        chatAdd(l[0] - '0', l.substring(2), book);
    }
    f.close();
}
static String revision;                           // Stand des Telefonbuchs, von der Handy-App vergeben
void contactsLoad()
{
    if (!sdMount()) return;
    load(WROTE, false);
    load(BOOK, true);
    chatSort();
    Preferences p;
    if (SD_MMC.exists(BOOK) && p.begin("kontakte", true)) { revision = p.getString("stand"); p.end(); }
}

static String oneLine(String s) { s.replace('\n', ' '); s.replace('\r', ' '); return s; }    // sonst entstünde ein zweiter Eintrag
bool contactSave(int app, const String &name)
{
    if (!sdMount()) return false;
    File f = SD_MMC.open(WROTE, FILE_APPEND);
    if (!f) return false;
    size_t n = f.printf("%d %s\n", app, oneLine(name).c_str());
    f.close();
    return n > 0;
}

// ---------- Abgleich mit der Handy-App ----------
struct Entry { int app; String name; };
static std::vector<Entry> incoming;
void contactsCheck(const String &phoneRevision)
{
    incoming.clear();
    if (phoneRevision.length() && phoneRevision != revision) bleSend("{\"t\":\"contacts\"}");
}
void contactsReceive(int app, const String &name)
{
    if (app >= 0 && app < APP_COUNT && name.length() && incoming.size() < MAX_CONTACTS) incoming.push_back({ app, oneLine(name) });
}
void contactsFinish(const String &phoneRevision, size_t count)
{
    if (min(count, MAX_CONTACTS) != incoming.size()) { incoming.clear(); return; }     // etwas verloren: beim nächsten Verbinden wieder
    for (size_t i = state.chats.size(); i-- > 0;) {
        Chat &c = state.chats[i];
        c.book = false;
        if (c.lines.empty() && !c.saved) state.chats.erase(state.chats.begin() + i);
    }
    for (const Entry &e : incoming) chatAdd(e.app, e.name, true);
    chatSort();
    revision = phoneRevision;
    File f;
    if (sdMount()) f = SD_MMC.open(BOOK, FILE_WRITE);
    if (f) {
        for (const Entry &e : incoming) f.printf("%d %s\n", e.app, e.name.c_str());
        f.close();
        Preferences p;
        if (p.begin("kontakte")) { p.putString("stand", revision); p.end(); }
    }
    std::vector<Entry>().swap(incoming);
    uiMessagesChanged();
}
