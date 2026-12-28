// Musik von der SD-Karte über den Lautsprecher der Uhr: MP3 (libhelix) und WAV mit 16 Bit.
// Lautsprecher: ES8311 (I2C 0x18) über I2S, dahinter ein Verstärker, den GPIO 46 einschaltet.
// Der Player-Task ruft nie die Oberfläche auf und wartet nie auf sie; tick() in ui.cpp schaut nach, was sich geändert hat.
#include <SD_MMC.h>
#include <driver/i2s_std.h>
#include <driver/i2c_master.h>
#include <mp3dec.h>
#include <mutex>
#include "app.h"

static const int AMP = 46;
static i2c_master_dev_handle_t codec = nullptr;
static i2s_chan_handle_t tx = nullptr;
static volatile bool audioOn = false;
static uint32_t rate = 0;
static int loudness = -1;                         // eingestellte Lautstärke, -1 = noch keine

static std::mutex guard;                          // schützt die Texte und task; nie lange halten
typedef std::lock_guard<std::mutex> Lock;
static TaskHandle_t task = nullptr;
static String request, title, playing, error;
static bool alone = false;                         // gehört zu request
static volatile bool active = false, paused = false, quit = false;
static volatile int skip = 0;
static volatile uint32_t seconds = 0;
static volatile int percent = 0;

// ---------- Lautsprecher ----------
static bool wr(uint8_t reg, uint8_t v)
{
    uint8_t b[2] = { reg, v };
    return i2c_master_transmit(codec, b, 2, 50) == ESP_OK;
}
static uint8_t rd(uint8_t reg)
{
    uint8_t v = 0;
    i2c_master_transmit_receive(codec, &reg, 1, &v, 1, 50);
    return v;
}
static bool wrAll(const uint8_t (*regs)[2], int n)
{
    for (int i = 0; i < n; i++) if (!wr(regs[i][0], regs[i][1])) return false;
    return true;
}
static bool findCodec()
{
    if (codec) return true;
    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_master_get_bus_handle(0, &bus) != ESP_OK || i2c_master_probe(bus, 0x18, 50) != ESP_OK) return false;
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = 0x18;
    cfg.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &cfg, &codec) != ESP_OK) codec = nullptr;
    return codec != nullptr;
}
static void setLoudness()
{
    const int wanted = settings.volume;
    if (wanted == loudness) return;
    loudness = wanted;
    wr(0x32, wanted <= 0 ? 0 : min(100 + wanted * 136 / 100, 236));      // 0,5 dB pro Schritt, 191 = 0 dB
}
static void codecOff()
{
    static const uint8_t OFF[][2] = { { 0x32, 0x00 }, { 0x13, 0x00 }, { 0x12, 0x20 }, { 0x0E, 0xFF }, { 0x0D, 0xFC }, { 0x01, 0x00 }, { 0x00, 0x00 } };
    if (codec) wrAll(OFF, sizeof(OFF) / 2);
}
void playerRest() { if (!audioOn && findCodec()) codecOff(); }
static void audioClose()
{
    if (!audioOn) return;
    digitalWrite(AMP, LOW);
    codecOff();
    if (tx) { i2s_channel_disable(tx); i2s_del_channel(tx); tx = nullptr; }
    audioOn = false;
}
static const char *audioOpen(uint32_t wantedRate) // nullptr = läuft
{
    if (audioOn && rate == wantedRate) return nullptr;
    audioClose();
    audioOn = true;                               // ab hier sind die Leitungen belegt, siehe playerSilence()
    rate = wantedRate;
    pinMode(AMP, OUTPUT);
    digitalWrite(AMP, LOW);
    pmuRailOn(1);                                 // A3V3
    if (!findCodec()) { audioClose(); return "Der Lautsprecher antwortet nicht."; }
    for (int buffers = 6; buffers && !tx; buffers -= 3) {                 // 100 ms Vorrat; 50 ms, wenn der Speicher knapp ist
        i2s_chan_config_t c = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
        c.dma_desc_num = buffers;
        c.dma_frame_num = 720;
        c.auto_clear = true;
        if (i2s_new_channel(&c, &tx, nullptr) != ESP_OK) { tx = nullptr; continue; }
        i2s_std_config_t s = {};
        s.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(rate);                     // MCLK = 256 x Abtastrate
        s.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
        s.gpio_cfg.mclk = GPIO_NUM_16;
        s.gpio_cfg.bclk = GPIO_NUM_41;
        s.gpio_cfg.ws = GPIO_NUM_45;
        s.gpio_cfg.dout = GPIO_NUM_40;
        s.gpio_cfg.din = I2S_GPIO_UNUSED;
        if (i2s_channel_init_std_mode(tx, &s) != ESP_OK || i2s_channel_enable(tx) != ESP_OK) { i2s_del_channel(tx); tx = nullptr; }
    }
    if (!tx) { audioClose(); return "Zu wenig Speicher für den Ton."; }
    bool ok = wr(0x00, 0x1F);
    delay(20);
    ok = ok && wr(0x00, 0x00) && wr(0x00, 0x80) && wr(0x01, 0x3F) && wr(0x02, rd(0x02) & 0x07);
    ok = ok && wr(0x03, 0x10) && wr(0x04, 0x10) && wr(0x05, 0x00) && wr(0x06, (rd(0x06) & 0xE0) | 0x03);
    static const uint8_t ON[][2] = { { 0x07, 0x00 }, { 0x08, 0xFF }, { 0x09, 0x0C }, { 0x0A, 0x0C }, { 0x0D, 0x01 }, { 0x0E, 0x02 },
                                     { 0x12, 0x00 }, { 0x13, 0x10 }, { 0x1C, 0x6A }, { 0x37, 0x08 } };
    ok = ok && wrAll(ON, sizeof(ON) / 2);
    if (!ok) { audioClose(); return "Der Lautsprecher antwortet nicht."; }
    loudness = -1;
    setLoudness();
    digitalWrite(AMP, HIGH);
    return nullptr;
}

// ---------- Dateien ----------
static const int IN = 32 * 1024;
struct Reader {                                   // liest auf Vorrat, damit die Karte selten gebraucht wird
    File f;
    uint8_t *buffer = nullptr;
    int at = 0, have = 0;
    bool end = false;
    ~Reader() { free(buffer); f.close(); }
    bool open(const String &path)
    {
        buffer = (uint8_t *)ps_malloc(IN);
        if (!buffer || !SD_MMC.exists(path)) return false;
        f = SD_MMC.open(path);
        return f && !f.isDirectory();
    }
    uint8_t *data() { return buffer + at; }
    void drop(int n) { at += n; have -= n; }
    bool jump(uint32_t to) { at = have = 0; end = false; return f.seek(to); }
    void need(int n)                              // danach sind n Bytes da, oder die Datei ist zu Ende
    {
        if (have >= n || end) return;
        memmove(buffer, data(), have);
        at = 0;
        const size_t got = f.read(buffer + have, IN - have);
        if (!got || got > (size_t)(IN - have)) end = true; else have += got;
    }
};
static bool leave() { return quit || skip; }
static const char *play(const int16_t *stereo, int frames, uint32_t hz, uint64_t &frameCount)      // blockiert, bis Platz ist
{
    if (paused) {
        audioClose();                             // spart Strom und gibt die Leitungen fürs Mikrofon frei
        while (paused && !leave()) vTaskDelay(pdMS_TO_TICKS(30));
        if (leave()) return nullptr;
    }
    if (const char *e = audioOpen(hz)) return e;
    setLoudness();
    size_t written = 0;
    if (i2s_channel_write(tx, stereo, frames * 4, &written, 1000) != ESP_OK) return "Der Ton ist ausgefallen.";
    frameCount += frames;
    seconds = frameCount / hz;
    return nullptr;
}
static uint32_t le(const uint8_t *p, int n) { uint32_t v = 0; while (n--) v = v << 8 | p[n]; return v; }
static const char *playWav(Reader &r)
{
    r.need(12);
    if (r.have < 12 || memcmp(r.data(), "RIFF", 4) || memcmp(r.data() + 8, "WAVE", 4)) return "Das ist keine WAV-Datei.";
    uint32_t pos = 12, hz = 0, left = 0;
    int channels = 0;
    for (;;) {
        if (!r.jump(pos)) return "Die Datei ist beschädigt.";
        r.need(26);
        if (r.have < 8) return "Die Datei ist beschädigt.";
        const uint32_t size = le(r.data() + 4, 4);
        if (!memcmp(r.data(), "fmt ", 4) && r.have >= 24) {
            const uint32_t kind = le(r.data() + 8, 2);
            channels = le(r.data() + 10, 2);
            hz = le(r.data() + 12, 4);
            if ((kind != 1 && kind != 0xFFFE) || le(r.data() + 22, 2) != 16) return "Die Uhr spielt nur WAV mit 16 Bit.";
        } else if (!memcmp(r.data(), "data", 4)) { left = size; r.drop(8); break; }
        if (size > r.f.size() - pos) return "Die Datei ist beschädigt.";
        pos += 8 + size + (size & 1);
    }
    if (channels < 1 || channels > 2 || hz < 8000 || hz > 48000) return "Dieses WAV-Format kann die Uhr nicht spielen.";
    const uint32_t all = max(left, (uint32_t)1);
    static int16_t out[512 * 2];
    uint64_t frames = 0;
    while (left && !leave()) {
        r.need(2048);
        const int n = min(min((uint32_t)r.have, left) / (2 * channels), (uint32_t)512);
        if (!n) break;
        const uint8_t *in = r.data();
        for (int i = 0; i < n; i++) {
            out[2 * i] = (int16_t)le(in + i * 2 * channels, 2);
            out[2 * i + 1] = channels == 2 ? (int16_t)le(in + i * 4 + 2, 2) : out[2 * i];
        }
        r.drop(n * 2 * channels);
        left -= n * 2 * channels;
        percent = (uint64_t)(all - left) * 100 / all;
        if (const char *e = play(out, n, hz, frames)) return e;
    }
    return nullptr;
}
static const char *playMp3(Reader &r)
{
    r.need(10);
    if (r.have >= 10 && !memcmp(r.data(), "ID3", 3)) {                    // Titelbild und Texte überspringen
        const uint8_t *h = r.data();
        if (!r.jump(10 + ((uint32_t)(h[6] & 127) << 21 | (h[7] & 127) << 14 | (h[8] & 127) << 7 | (h[9] & 127)))) return "Die Datei ist beschädigt.";
    }
    HMP3Decoder decoder = MP3InitDecoder();
    int16_t *out = (int16_t *)malloc(MAX_NCHAN * MAX_NGRAN * MAX_NSAMP * 2);
    const char *error = decoder && out ? nullptr : "Zu wenig Speicher.";
    const uint32_t size = max((uint32_t)r.f.size(), (uint32_t)1);
    uint64_t frames = 0;
    int junk = 0;                                 // Bytes ohne Musik am Stück
    while (!error && !leave()) {
        r.need(4096);
        const int before = r.have;
        const int start = MP3FindSyncWord(r.data(), r.have);
        if (start < 0) {
            if (r.end) break;
            r.drop(max(r.have - 3, 0));
        } else {
            r.drop(start);
            unsigned char *in = r.data();
            int left = r.have;
            const int e = MP3Decode(decoder, &in, &left, out, 0);
            if (e == ERR_MP3_INDATA_UNDERFLOW && r.end) break;
            r.drop(left < r.have ? r.have - left : 1);
            MP3FrameInfo info = {};
            if (!e) MP3GetLastFrameInfo(decoder, &info);
            if (!e && info.nChans > 0 && info.outputSamps > 0) {
                junk = 0;
                const int n = info.outputSamps / info.nChans;
                if (info.nChans == 1) for (int i = n - 1; i >= 0; i--) out[2 * i] = out[2 * i + 1] = out[i];
                percent = (uint64_t)(r.f.position() - r.have) * 100 / size;
                error = play(out, n, info.samprate, frames);
                continue;
            }
        }
        junk += before - r.have;
        if (junk > 512 * 1024) break;
        if (junk > 4096) vTaskDelay(1);           // kaputte Datei: nicht den Rechner blockieren
    }
    if (!error && !frames && !leave()) error = "Darin ist keine Musik, die die Uhr spielen kann.";
    free(out);
    if (decoder) MP3FreeDecoder(decoder);
    return error;
}

// ---------- Ablauf ----------
bool playable(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && (!strcasecmp(dot, ".mp3") || !strcasecmp(dot, ".wav"));
}
static void playFolder(const String &path, bool single)      // ab diesem Titel bis zum Ende des Ordners
{
    const int slash = path.lastIndexOf('/');
    const String dir = slash > 0 ? path.substring(0, slash) : "/", name = path.substring(slash + 1);
    Folder folder;
    std::vector<size_t> songs;
    size_t now = 0;
    if (folder.read(dir)) for (size_t i = 0; i < folder.entries.size(); i++) {
        if (folder.entries[i].folder || !playable(folder.name(i)) || (single && name != folder.name(i))) continue;
        if (name == folder.name(i)) now = songs.size();
        songs.push_back(i);
    }
    unsigned failed = 0;
    while (now < songs.size() && !quit) {
        const char *song = folder.name(songs[now]);
        const String full = pathIn(dir, song);
        {
            Lock l(guard);
            title = String(song).substring(0, strlen(song) - 4);
            playing = full;
        }
        seconds = percent = skip = 0;
        const char *problem;
        {
            Reader r;
            if (!r.open(full)) problem = "Die Datei lässt sich nicht lesen.";
            else problem = full.endsWith("3") ? playMp3(r) : playWav(r);
        }
        if (problem) { Serial.printf("Musik: %s\n", problem); Lock l(guard); error = title + ": " + problem; }
        failed = problem ? failed + 1 : 0;
        if (quit || failed >= 3) break;           // eine einzelne kaputte Datei überspringen
        if (skip < 0) { if (seconds < 4 && now) now--; }                  // sonst denselben Titel von vorn
        else now++;
    }
    if (songs.empty()) { Lock l(guard); error = "Die Datei gibt es nicht mehr."; }
}
static void playerTask(void *)
{
    for (;;) {
        String path;
        bool single;
        {
            Lock l(guard);
            playing = "";
            if (!request.length()) { active = false; task = nullptr; break; }
            path = request;
            single = alone;
            request = error = "";
            quit = paused = false;
            skip = 0;
        }
        playFolder(path, single);
        audioClose();
    }
    vTaskDelete(nullptr);
}
void playerStart(const String &path, bool single)
{
    if (aiPhase() == AI_RECORDING) return;
    Lock l(guard);
    if (recorderActive()) { error = "Während einer Aufnahme bleibt der Lautsprecher aus."; return; }
    request = path;
    alone = single;
    title = path.substring(path.lastIndexOf('/') + 1);
    error = "";
    quit = active = true;                         // beendet, was gerade läuft
    paused = false;
    if (!task && xTaskCreatePinnedToCore(playerTask, "musik", 8192, nullptr, 5, &task, 0) != pdPASS) {
        task = nullptr;
        active = false;
        request = "";
        error = "Zu wenig Speicher.";
    }
}
static bool waitFor(bool (*done)()) { for (int i = 0; i < 150 && !done(); i++) delay(10); return done(); }
void playerStop() { Lock l(guard); request = ""; quit = true; }
void playerEnd() { playerStop(); waitFor([] { return !active; }); }                        // vor dem Tiefschlaf
void playerPause(bool on) { paused = (on || recorderActive()) && active; }       // nicht in die eigene Aufnahme spielen
void playerSilence() { playerPause(true); waitFor([] { return !audioOn; }); }               // das Mikrofon braucht die Leitungen
void playerSkip(int by) { skip = by; }            // auch während der Pause: Der Titel wechselt, die Pause bleibt
void playerRelease(const String &path)            // die Datei soll gelöscht werden
{
    { Lock l(guard); if (playing != path) return; }
    playerEnd();
}
bool playerPlays(const String &path) { Lock l(guard); return active && (request.length() ? request : playing) == path; }
bool playerActive() { return active; }
bool playerPlaying() { return active && !paused; }
int playerSeconds() { return seconds; }
int playerPercent() { return percent; }
String playerTitle() { Lock l(guard); return title; }
String playerError() { Lock l(guard); String e = error; error = ""; return e; }             // meldet jeden Fehler einmal
