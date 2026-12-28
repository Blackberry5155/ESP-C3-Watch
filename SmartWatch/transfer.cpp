// Dateien auf der SD-Karte: Ordner lesen, löschen und über Bluetooth mit der Handy-App austauschen.
// Befehle vom Handy (Merkmal CTRL, siehe ota.cpp), immer nur einer aufs Mal:
//   "LIST <Ordner>"        -> "SIZE <Bytes>", dann die Zeilen "D\tName" und "F\tBytes\tZeit\tName"
//   "GET <ab> <Datei>"     -> "SIZE <Bytes>", dann der Inhalt ab dieser Stelle
//     Die Daten kommen als Pakete [Position | 2^31][Daten] über das Merkmal für den Ton. Das Handy bestätigt sie mit "ACK <Position>"
//   "PUT <Bytes> <Datei>"  -> "OK 0", danach Daten wie bei einem Update; "OK <Bytes>" kommt, wenn sie gespeichert sind; "END" -> "DONE"
//   "DEL <Datei>"          -> "DONE"
//   "STOP"                 bricht ab
// Der Bluetooth-Task legt nur ab, was ankommt; an die SD-Karte geht loop().
#include <SD_MMC.h>
#include <ff.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include "app.h"

static const size_t MAX_ENTRIES = 1000, MAX_PATH = 400;
static const char *TEMP = "/.empfang.neu";                       // erst fertig empfangen bekommt die Datei ihren Namen

// ---------- Ordner und Namen ----------
bool pathOk(const String &p)
{
    if (!p.length() || p[0] != '/' || p.length() > MAX_PATH || (p.length() > 1 && p.endsWith("/"))) return false;
    for (unsigned i = 0; i < p.length(); i++) {
        const char c = p[i], before = i ? p[i - 1] : 'x';
        if ((uint8_t)c < 32 || strchr("\\:*?\"<>|", c)) return false;
        if (c == '/' && (before == '/' || before == '.' || before == ' ')) return false;       // auch "..", und FAT lässt Punkte am Ende weg
    }
    const char last = p[p.length() - 1];
    return last != '.' && last != ' ';
}
String pathIn(const String &folder, const char *name) { return folder == "/" ? "/" + String(name) : folder + "/" + name; }
static bool ownFile(const String &path)           // ohne diese vergisst die Uhr Einstellungen oder Kontakte
{
    for (const char *own : { "/smartwatch.cfg", "/smartwatch.neu", "/kontakte.txt", "/telefonbuch.txt" }) if (path.equalsIgnoreCase(own)) return true;
    return false;
}
bool Folder::read(const String &path)
{
    entries.clear();
    names.clear();
    more = false;
    if (!pathOk(path) || !sdMount()) return false;
    FF_DIR dir;                                   // direkt über FATFS: So kommen Name, Grösse und Zeit in einem Zug
    if (f_opendir(&dir, ("0:" + path).c_str()) != FR_OK) return false;
    FILINFO *info = (FILINFO *)malloc(sizeof(FILINFO));
    while (info && f_readdir(&dir, info) == FR_OK && info->fname[0]) {
        if (info->fname[0] == '.' || !strcmp(info->fname, "System Volume Information")) continue;
        if (entries.size() >= MAX_ENTRIES) { more = true; break; }
        entries.push_back({ (uint32_t)names.size(), (uint32_t)info->fsize, (uint32_t)info->fdate << 16 | info->ftime, (info->fattrib & AM_DIR) != 0 });
        names.insert(names.end(), info->fname, info->fname + strlen(info->fname) + 1);
    }
    free(info);
    f_closedir(&dir);
    std::sort(entries.begin(), entries.end(), [this](const Entry &a, const Entry &b) {
        if (a.folder != b.folder) return a.folder;
        const int order = strcasecmp(&names[a.name], &names[b.name]);
        return order ? order < 0 : a.name < b.name;
    });
    return true;
}
static const char *removePath(const String &path)     // nullptr = gelöscht
{
    if (!pathOk(path) || path == "/") return "Ungültiger Name";
    if (ownFile(path)) return "Diese Datei braucht die Uhr selbst";
    if (!sdMount()) return "Keine SD-Karte in der Uhr";
    if (recorderWrites(path)) return "Diese Aufnahme läuft noch";
    playerRelease(path);
    switch (f_unlink(("0:" + path).c_str())) {
        case FR_OK: return nullptr;
        case FR_NO_FILE: case FR_NO_PATH: return "Die Datei gibt es nicht mehr";
        case FR_DENIED: return "Der Ordner ist nicht leer, oder die Datei ist schreibgeschützt";
        default: return "Löschen hat nicht geklappt";
    }
}

// ---------- Aufträge ----------
enum Phase { IDLE, SENDING, RECEIVING };
static std::atomic<Phase> phase{ IDLE };
static char command[512];                         // vom Handy; gehört loop(), solange waiting gesetzt ist
static std::atomic<bool> waiting{ false }, stopWanted{ false };
static volatile uint32_t acked = 0, heardAt = 0;
static uint32_t total = 0, position = 0;          // position: gesendet oder gespeichert
static String reply;                              // noch nicht gesendet, weil der Puffer voll war
static std::mutex guard;                          // current, toDelete und deleted braucht auch die Anzeige
static String current;
static File file;
static uint8_t *block = nullptr;                  // PSRAM, bleibt nach dem ersten Mal belegt
static const uint32_t BLOCK = 32 * 1024, WINDOW = 48 * 1024, TIMEOUT = 20000;
static uint32_t blockAt = 0, blockSize = 0;
static std::string listing;                       // Antwort auf LIST; leer = es geht um file
static std::atomic<uint32_t> filled{ 0 };            // RECEIVING: so viel liegt in block
static std::atomic<bool> full{ false }, tooMuch{ false };      // full: loop() ist dran

static void setCurrent(const String &path) { std::lock_guard<std::mutex> l(guard); current = path; }
static void say(const String &text) { reply = text; }
static void fail(const char *why) { say(String("ERR ") + why); }
static void finish()
{
    if (phase == RECEIVING) { file.close(); SD_MMC.remove(TEMP); }
    phase = IDLE;
    file.close();
    listing.clear();
    listing.shrink_to_fit();
    setCurrent("");
}
bool transferControl(const String &cmd)
{
    if (cmd.startsWith("ACK ")) {
        acked = strtoul(cmd.c_str() + 4, nullptr, 10);
        heardAt = millis();
        return true;
    }
    if (cmd == "STOP") { waiting = false; stopWanted = true; return true; }
    if (!cmd.startsWith("LIST ") && !cmd.startsWith("GET ") && !cmd.startsWith("PUT ") && !cmd.startsWith("DEL ") &&
        !(cmd == "END" && phase == RECEIVING)) return false;
    if (waiting || cmd.length() >= sizeof(command)) { bleOtaReport("ERR Die Uhr ist noch beschäftigt"); return true; }
    strcpy(command, cmd.c_str());
    waiting = true;
    return true;
}
bool transferData(const uint8_t *data, size_t length)
{
    if (phase != RECEIVING) return false;
    heardAt = millis();
    if (full || filled + length > BLOCK || position + filled + length > total) { tooMuch = true; return true; }
    memcpy(block + filled, data, length);
    filled = filled + length;
    if (filled >= 4096 || position + filled == total) full = true;
    return true;
}
bool transferBusy() { return phase != IDLE || waiting; }
int transferPercent(String &path)                 // -1 = nichts unterwegs
{
    std::lock_guard<std::mutex> l(guard);
    if (phase == IDLE || !total || !current.length()) return -1;
    path = current;
    return (uint64_t)(phase == SENDING ? min((uint32_t)acked, total) : position) * 100 / total;
}

static void startList(const String &path)
{
    Folder folder;
    if (!sdMount()) return fail("Keine SD-Karte in der Uhr");
    if (!folder.read(path)) return fail("Den Ordner gibt es nicht");
    char line[48];
    for (size_t i = 0; i < folder.entries.size(); i++) {
        const Folder::Entry &e = folder.entries[i];
        if (e.folder) strcpy(line, "D\t");
        else snprintf(line, sizeof(line), "F\t%u\t%u\t", (unsigned)e.size, (unsigned)e.time);
        listing += line;
        listing += folder.name(i);
        listing += '\n';
    }
    if (folder.more) listing += "M\n";            // es gibt noch mehr
    total = listing.size();
}
static void startGet(const String &path, uint32_t from)
{
    if (!pathOk(path)) return fail("Ungültiger Name");
    if (!sdMount()) return fail("Keine SD-Karte in der Uhr");
    if (!block) block = (uint8_t *)ps_malloc(BLOCK);
    if (!block) return fail("Zu wenig Speicher");
    if (SD_MMC.exists(path)) file = SD_MMC.open(path);
    if (!file || file.isDirectory()) { file.close(); return fail("Die Datei gibt es nicht mehr"); }
    if (file.size() > 0x7FFFFFFFu || from > file.size()) { file.close(); return fail("Die Datei ist zu gross"); }
    total = file.size();
    blockAt = blockSize = 0;
    setCurrent(path);
}
static void startPut(const String &path, uint32_t bytes)
{
    if (!pathOk(path) || path == "/") return fail("Diesen Namen kann die SD-Karte nicht speichern");
    if (!sdMount()) return fail("Keine SD-Karte in der Uhr");
    if (SD_MMC.exists(path)) return fail("Eine Datei mit diesem Namen gibt es schon");
    if (!block) block = (uint8_t *)ps_malloc(BLOCK);
    if (!block) return fail("Zu wenig Speicher");
    file = SD_MMC.open(TEMP, FILE_WRITE);
    if (!file) return fail("Die SD-Karte lässt sich nicht beschreiben");
    total = bytes;
    position = filled = 0;
    full = tooMuch = false;
    setCurrent(path);
    heardAt = millis();
    phase = RECEIVING;
    say("OK 0");
}
static void endPut()
{
    if (position != total || filled) { finish(); return fail("Die Datei ist unvollständig"); }
    const String path = current;
    file.close();
    phase = IDLE;                                 // finish() soll die fertige Datei nicht löschen
    const bool ok = !SD_MMC.exists(path) && SD_MMC.rename(TEMP, path);
    if (!ok) SD_MMC.remove(TEMP);
    finish();
    if (ok) say("DONE"); else fail("Die Datei liess sich nicht speichern");
}
static void run(const String &cmd)
{
    if (cmd == "END") { if (phase == RECEIVING) endPut(); return; }
    finish();                                     // ein neuer Auftrag beendet den alten
    const int space = cmd.indexOf(' '), next = cmd.indexOf(' ', space + 1);
    const String rest = cmd.substring(space + 1);
    if (cmd.startsWith("DEL ")) {
        const char *error = removePath(rest);
        if (error) fail(error); else say("DONE");
        return;
    }
    const uint32_t number = strtoul(rest.c_str(), nullptr, 10);
    if (cmd.startsWith("PUT ")) return startPut(cmd.substring(next + 1), number);
    reply = "";
    if (cmd.startsWith("LIST ")) startList(rest); else startGet(cmd.substring(next + 1), number);
    if (reply.length()) return;                   // ging nicht
    position = cmd.startsWith("GET ") ? number : 0;
    acked = position;
    heardAt = millis();
    phase = SENDING;
    say("SIZE " + String((unsigned)total));
}
static const uint8_t *load(size_t &length)        // Daten ab position; nullptr = Lesefehler
{
    length = min((uint32_t)length, total - position);
    if (!file) return (const uint8_t *)listing.data() + position;
    if (position < blockAt || position >= blockAt + blockSize) {
        blockAt = position;
        blockSize = file.seek(position) ? file.read(block, min(BLOCK, total - position)) : 0;
        if (!blockSize || blockSize > BLOCK) { blockSize = 0; return nullptr; }
    }
    length = min((uint32_t)length, blockAt + blockSize - position);
    return block + (position - blockAt);
}
static void sendMore()
{
    const uint32_t chunk = bleVoiceChunk();
    for (int packets = 0; packets < 16 && position < total && position < acked + WINDOW; packets++) {
        size_t length = chunk;
        const uint8_t *data = load(length);
        if (!data) { finish(); return fail("Die SD-Karte lässt sich nicht lesen"); }
        if (!bleSendFile(position, data, length)) return;       // Puffer voll: beim nächsten Mal
        position += length;
    }
    if (position >= total && acked >= total) finish();
}
static void storeMore()
{
    if (tooMuch) { finish(); return fail("Übertragung gestört"); }
    if (!full) return;
    if (file.write(block, filled) != filled) { finish(); return fail("Die SD-Karte ist voll oder defekt"); }
    position += filled;
    filled = 0;
    full = false;
    say("OK " + String((unsigned)position));
}

// An der Uhr gelöscht: auch das macht loop(), dann kommt es keiner Übertragung in die Quere
static String toDelete, deleted;
static std::atomic<bool> deleteWaiting{ false }, deleteDone{ false };
void fileDelete(const String &path)
{
    if (deleteWaiting) return;
    std::lock_guard<std::mutex> l(guard);
    toDelete = path;
    deleteDone = false;
    deleteWaiting = true;
}
bool fileDeleted(String &error)
{
    if (!deleteDone) return false;
    std::lock_guard<std::mutex> l(guard);
    error = deleted;
    deleteDone = false;
    return true;
}

void transferPoll()
{
    if (deleteWaiting) {
        if (current == toDelete) { finish(); fail("Die Datei wurde an der Uhr gelöscht"); }
        const char *error = removePath(toDelete);
        { std::lock_guard<std::mutex> l(guard); deleted = error ? error : ""; }
        deleteWaiting = false;
        deleteDone = true;
    }
    if (stopWanted) { stopWanted = false; reply = ""; finish(); }
    if (waiting) {
        const String cmd = command;
        waiting = false;
        run(cmd);
    }
    if (phase != IDLE && (!bleConnected() || millis() - heardAt > TIMEOUT)) { reply = ""; finish(); }
    if (reply.length()) {
        if (!bleOtaReport(reply)) return;         // Puffer voll: vor den Daten muss die Antwort hinaus
        reply = "";
    }
    if (phase == SENDING) sendMore();
    else if (phase == RECEIVING) storeMore();
}
