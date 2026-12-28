/*
 * SmartWatch für Waveshare ESP32-S3-Touch-AMOLED-2.06
 * Arduino IDE: ESP32S3 Dev Module, PSRAM "OPI PSRAM", Flash "16MB", Partition "16M Flash (3MB APP/9.9MB FATFS)", USB CDC On Boot "Enabled"
 * Handy: Android mit der App aus dem Ordner SmartWatch-App, siehe README.md
 */
#include <esp_display_panel.hpp>
#include <Preferences.h>
#include <driver/i2c_master.h>
#include <esp_lcd_panel_ops.h>
#include <drivers/lcd/port/esp_lcd_co5300.h>
#include "lvgl_v8_port.h"
#include "app.h"

using namespace esp_panel::drivers;
using namespace esp_panel::board;

SET_LOOP_TASK_STACK_SIZE(12 * 1024);

State state;
volatile bool displayOff = false, sleepWanted = false;
static Board *board = nullptr;
static i2c_master_dev_handle_t pmu = nullptr;     // AXP2101 am selben I2C-Bus wie der Touch

static int panelBrightness = 80;
static void brightness(int percent)
{
    panelBrightness = percent;
    if (displayOff) return;                       // schläft: wird beim Aufwachen gesetzt
    esp_err_t e = esp_lcd_panel_co5300_set_brightness(board->getLCD()->getRefreshPanelHandle(), percent);
    if (e != ESP_OK) Serial.printf("Helligkeit %d %%: %s\n", percent, esp_err_to_name(e));
}

static void screenPower(bool on)
{
    auto panel = board->getLCD()->getRefreshPanelHandle();
    displayOff = !on;
    if (on) {
        esp_lcd_panel_disp_sleep(panel, false);   // richtet das Panel neu ein und stellt dabei 100 % ein
        brightness(panelBrightness);
    }
    board->getLCD()->setDisplayOnOff(on);
    if (!on) esp_lcd_panel_disp_sleep(panel, true);
}

static void pmuBegin()
{
    i2c_master_bus_handle_t bus = nullptr;
    if (i2c_master_get_bus_handle(0, &bus) != ESP_OK) return;
    i2c_device_config_t cfg = {};
    cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
    cfg.device_address = 0x34;
    cfg.scl_speed_hz = 400000;
    if (i2c_master_bus_add_device(bus, &cfg, &pmu) != ESP_OK) pmu = nullptr;
}

static bool pmuRead(uint8_t reg, uint8_t &value)
{
    return pmu && i2c_master_transmit_receive(pmu, &reg, 1, &value, 1, 20) == ESP_OK;
}

void pmuRailOn(int aldo)
{
    static const uint8_t VOLTS[] = { 28, 28, 25, 13 };       // 3,3 / 3,3 / 3,0 / 1,8 V laut Schaltplan (0,5 V + n * 0,1 V)
    uint8_t on;
    if (!pmuRead(0x90, on) || (on & (1 << (aldo - 1)))) return;   // läuft schon: nichts verstellen
    uint8_t volt[2] = { (uint8_t)(0x91 + aldo), VOLTS[aldo - 1] }, enable[2] = { 0x90, (uint8_t)(on | 1 << (aldo - 1)) };
    if (i2c_master_transmit(pmu, volt, 2, 20) == ESP_OK) i2c_master_transmit(pmu, enable, 2, 20);
    delay(5);
}

static void batteryTimer(lv_timer_t *)
{
    RTC_DATA_ATTR static bool warned = false;     // gilt auch über den Tiefschlaf hinweg
    uint8_t v;
    if (pmuRead(0x01, v)) state.charging = ((v >> 5) & 0x03) == 1;
    if (!pmuRead(0xA4, v) || v > 100) return;
    state.battery = v;
    batteryLog(v, state.charging);
    if (state.charging || v >= 23) warned = false;            // etwas Abstand, damit es an der Grenze nicht wiederholt
    else if (v < 20 && !warned) warned = vibrate(VIB_BATTERY);
}

void batteryBeginAlone()
{
    i2c_master_bus_config_t cfg = {};
    cfg.i2c_port = 0;
    cfg.sda_io_num = GPIO_NUM_15;
    cfg.scl_io_num = GPIO_NUM_14;
    cfg.clk_source = I2C_CLK_SRC_DEFAULT;
    cfg.glitch_ignore_cnt = 7;
    cfg.flags.enable_internal_pullup = true;
    i2c_master_bus_handle_t bus;
    if (i2c_new_master_bus(&cfg, &bus) != ESP_OK) return;
    pmuBegin();
    pmuRailOn(3);
    batteryTimer(nullptr);
}

void setup()
{
    Serial.begin(115200);
    heap_caps_malloc_extmem_enable(512);          // internen Speicher fuer Funk und SD freihalten
    setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);   // Schweiz
    tzset();
    bootPinBegin();                               // vor dem Touch: der schaltet die Unterbrechungen ein
    sleepResume();
    reportBegin();

    board = new Board();
    if (!board->init() || !board->begin()) { Serial.println("Board-Start fehlgeschlagen"); board = nullptr; return; }
    if (!lvgl_port_init(board->getLCD(), board->getTouch())) { Serial.println("LVGL-Start fehlgeschlagen"); board = nullptr; return; }

    settingsLoad();
    contactsLoad();
    netBegin();
    { Preferences old; if (old.begin("gemini")) { old.clear(); old.end(); } }    // Schlüssel aus früheren Versionen löschen

    lvgl_port_lock(-1);
    pmuBegin();
    lv_timer_create(batteryTimer, 10000, nullptr);
    vibrateBegin();
    batteryTimer(nullptr);
    if (stepsBegin()) lv_timer_create([](lv_timer_t *) { stepsPoll(); }, 3000, nullptr);
    lockBegin();
    micRest();                                    // stehen nach dem Einschalten nicht von selbst still
    playerRest();
    uiBegin(screenPower, brightness);
    sleepShowMissed();
    lvgl_port_unlock();

    bleBegin();
    Serial.println("SmartWatch bereit");
}

void loop()
{
    loopAt = millis();
    if (board) {
        blePoll();
        netPoll();
        otaPoll();
        backgroundPoll();
        transferPoll();
        photoPoll();
        diagPoll();
        if (sleepWanted) sleepNow(screenPower);
        napPoll();
    }
    // Nur beim Übertragen eilt es; Tasten und Berührungen laufen anderswo
    const bool busy = filesActive() || transferBusy() || photoBusy() || backgroundBusy() || otaPercent() >= 0;
    delay(busy ? 5 : displayOff ? 50 : 15);
}
