// Mikrofon: ES7210 (I2C 0x40, zwei Mikrofone) über I2S, 16 kHz, 16 Bit.
// Registerfolge nach dem ES7210-Treiber von Espressif (esp-bsp, Apache-2.0).
#include <ESP_I2S.h>
#include <driver/i2c_master.h>
#include "app.h"

static i2c_master_dev_handle_t adc = nullptr;
static I2SClass i2s;

static bool wr(uint8_t reg, uint8_t v)
{
    uint8_t b[2] = { reg, v };
    return i2c_master_transmit(adc, b, 2, 50) == ESP_OK;
}
static bool wrAll(const uint8_t (*regs)[2], int n)
{
    for (int i = 0; i < n; i++) if (!wr(regs[i][0], regs[i][1])) return false;
    return true;
}
static bool findAdc()
{
    if (adc) return true;
    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_master_get_bus_handle(0, &bus) != ESP_OK || i2c_master_probe(bus, 0x40, 50) != ESP_OK) return false;
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = 0x40;
    cfg.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &cfg, &adc) != ESP_OK) adc = nullptr;
    return adc != nullptr;
}

bool micStart()
{
    static const uint8_t SETUP[][2] = {
        { 0x00, 0xFF }, { 0x00, 0x32 },           // Neustart
        { 0x09, 0x30 }, { 0x0A, 0x30 },           // Einschaltzeiten
        { 0x23, 0x2A }, { 0x22, 0x0A }, { 0x21, 0x2A }, { 0x20, 0x0A },   // Hochpass
        { 0x11, 0x60 }, { 0x12, 0x00 },           // I2S, 16 Bit, Mikrofon 1 links und 2 rechts
        { 0x40, 0xC3 }, { 0x41, 0x70 }, { 0x42, 0x70 },                   // Analogteil, Mikrofonspannung 2,87 V
        { 0x43, 0x1A }, { 0x44, 0x1A }, { 0x45, 0x10 }, { 0x46, 0x10 },   // Verstärkung 30 dB (3 und 4: 0 dB)
        { 0x47, 0x08 }, { 0x48, 0x08 }, { 0x49, 0x08 }, { 0x4A, 0x08 },
        { 0x07, 0x20 }, { 0x02, 0xC1 }, { 0x04, 0x01 }, { 0x05, 0x00 },   // Takt: MCLK 4,096 MHz, 16 kHz
        { 0x06, 0x04 }, { 0x4B, 0x0F }, { 0x4C, 0x0F },
        { 0x00, 0x71 }, { 0x00, 0x41 },           // los
    };
    playerSilence();                              // Musik benutzt dieselben Leitungen
    pmuRailOn(1);                                 // A3V3
    if (!findAdc()) { Serial.println("Mikrofon: ES7210 antwortet nicht"); return false; }
    i2s.setPins(41 /*BCLK*/, 45 /*WS*/, -1, 42 /*DIN*/, 16 /*MCLK*/);
    if (!i2s.begin(I2S_MODE_STD, MIC_RATE, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
        Serial.println("Mikrofon: I2S-Start fehlgeschlagen");
        return false;
    }
    if (!wrAll(SETUP, sizeof(SETUP) / 2)) { micStop(); return false; }
    int16_t dump[256];
    for (int i = 0; i < 25; i++) micRead(dump, 128);   // rund 200 ms Einschaltgeräusch verwerfen
    return true;
}

int micRead(int16_t *mono, int samples)           // blockiert, bis die Daten da sind; höchstens 256 auf einmal
{
    int16_t raw[512];
    samples = min(samples, 256);
    int got = i2s.readBytes((char *)raw, samples * 4) / 4;
    for (int i = 0; i < got; i++) mono[i] = (raw[2 * i] + raw[2 * i + 1]) / 2;
    return got;
}

static void adcOff()
{
    static const uint8_t OFF[][2] = { { 0x4B, 0xFF }, { 0x4C, 0xFF }, { 0x40, 0x80 }, { 0x01, 0x7F }, { 0x06, 0x07 } };
    if (adc) wrAll(OFF, sizeof(OFF) / 2);
}
void micStop()
{
    adcOff();
    i2s.end();
}
void micRest() { if (findAdc()) adcOff(); }
