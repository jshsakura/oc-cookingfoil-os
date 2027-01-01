/*
 * Waveshare ESP32-S3-Touch-AMOLED-1.75C, and the 1.75: the same chips, three other pins.
 *
 *   panel  CO5300, 466x466 round AMOLED, four-wire SPI at 40 MHz
 *   touch  CST9217 on I2C
 *   power  AXP2101 on I2C: battery, and the upper side key
 *   sound  ES8311 on I2S, amplifier enable on GPIO46
 *   keys   upper = power key of the AXP2101, lower = BOOT on GPIO0
 *   store  19 MB of FAT on the flash chip, wear levelled
 */
#include "board.h"
#include "driver/usb_serial_jtag.h"

#include <stdatomic.h>
#include <string.h>
#include <sys/stat.h>

#include "driver/gpio.h"
#include <assert.h>
#include <stdlib.h>
#include <sys/time.h>
#include <time.h>

#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/spi_master.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_flash.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_cst9217.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "guarded.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "cell.h"
#include "come.h"
#include "engine.h"
#include "port.h"
#include "turn.h"
#include "port_blue.h"
#include "port_net.h"

#define TAG "board"

#define SIZE 466
#define PIN_SDA 15
#define PIN_SCL 14
#define PIN_LCD_CLK 38
#define PIN_LCD_CS 12
#define PIN_TOUCH_INT 11
#define PIN_BOOT 0
#define PIN_PA 46

/* The 1.75 has 16 MB of flash and its SD card on the pins that the 1.75C uses for resets, so
 * these are never touched before the board is known. From the schematics of both. */
typedef struct {
    const char *name;
    int8_t lcd_reset, touch_reset, sound_clock;
} model_t;
static const model_t MODEL_175C = {"1.75C", 1, 2, 16}, MODEL_175 = {"1.75", 39, 40, 42};
static const model_t *model = &MODEL_175C;

#define UI_LINES 24
#define GAME_LINES 32
#define TOUCH_POLL_MS 8
#define PANEL_HZ (80 * 1000 * 1000)
#define SHOT_SENT_BYTES ((SIZE * SIZE + 7) / 8)
#define SHOT_ROWS (SIZE + (SHOT_SENT_BYTES + SIZE * 2 - 1) / (SIZE * 2))
#define GAME_MAX_W SIZE
#define LONG_PRESS_US 700000

#define AXP_ADDR 0x34
#define RTC_ADDR 0x51 /* PCF85063: on some boards only; the 1.75C measured here has none */
#define RTC_SECONDS 0x04
#define AXP_STATUS1 0x00
#define AXP_STATUS2 0x01
#define AXP_OFF 0x10
#define AXP_GAUGE 0x18
#define AXP_IRQ_ENABLE2 0x41
#define AXP_IRQ_STATUS1 0x48
#define AXP_IRQ_STATUS2 0x49
#define AXP_PERCENT 0xa4
#define AXP_IRQ_STATUS3 0x4a
#define AXP_ADC 0x30
#define AXP_TS 0x50
#define AXP_CHARGE_CURRENT 0x62
#define AXP_CHARGE_VOLTS 0x64
#define AXP_KEY_SHORT 0x08
#define AXP_KEY_LONG 0x04

static i2c_master_bus_handle_t i2c;
static i2c_master_dev_handle_t axp, rtc;
static esp_lcd_panel_io_handle_t panel_io;
static esp_lcd_panel_handle_t panel;
static esp_lcd_touch_handle_t touch;
static esp_codec_dev_handle_t speaker;
static i2s_chan_handle_t speaker_wire;
static SemaphoreHandle_t panel_lock, panel_done, touch_lock, touch_bus;
static void touch_task(void *unused);
static wl_handle_t wear = WL_INVALID_HANDLE;

/* ------------------------------------------------------------------ power chip */

static void clock_load(void);
static void push(int x, int y, int w, int h, const void *pixels);

static uint8_t axp_read(uint8_t reg)
{
    uint8_t value = 0;
    i2c_master_transmit_receive(axp, &reg, 1, &value, 1, 100);
    return value;
}

static void axp_write(uint8_t reg, uint8_t value)
{
    const uint8_t data[2] = {reg, value};
    i2c_master_transmit(axp, data, 2, 100);
}

static void power_start(void)
{
    const i2c_master_bus_config_t bus = {
        .i2c_port = 0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &i2c));
    const i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = AXP_ADDR, .scl_speed_hz = 400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(i2c, &dev, &axp));
    /* The rails that feed the panel and the touch chip are left as the chip starts them. */
    /* The maker's own setup says that charging goes wrong on these boards while the pin for a battery's temperature is
       heeded. The chip still holds back when it gets hot itself. */
    axp_write(AXP_TS, (axp_read(AXP_TS) & 0xe0) | 0x10);
    axp_write(AXP_ADC, axp_read(AXP_ADC) & ~0x02);
    /* 4.2 V, and 300 mA where the chip came with next to nothing. */
    axp_write(AXP_CHARGE_VOLTS, (axp_read(AXP_CHARGE_VOLTS) & ~0x07) | 0x03);
    if ((axp_read(AXP_CHARGE_CURRENT) & 0x1f) < 8) axp_write(AXP_CHARGE_CURRENT, (axp_read(AXP_CHARGE_CURRENT) & ~0x1f) | 9);
    axp_write(AXP_GAUGE, axp_read(AXP_GAUGE) | 0x0a); /* the gauge and the charger */
    axp_write(AXP_IRQ_ENABLE2, axp_read(AXP_IRQ_ENABLE2) | AXP_KEY_SHORT | AXP_KEY_LONG);
    for (uint8_t reg = AXP_IRQ_STATUS1; reg <= AXP_IRQ_STATUS1 + 2; reg++) axp_write(reg, 0xff);
    clock_load();
}

static foil_charge_t charge;
static int charge_code; /* what the chip complained of when it last gave up */
int port_battery(bool *charging)
{
    static int64_t read_at;
    static int percent = -1;
    const int64_t now = esp_timer_get_time();
    if (!read_at || now - read_at > 2000000) {
        const uint8_t status1 = axp_read(AXP_STATUS1);
        percent = (status1 & 0x08) ? axp_read(AXP_PERCENT) : -1;
        if (percent > 100) percent = 100;
        const uint8_t status2 = axp_read(AXP_STATUS2);
        foil_charge_saw(&charge, foil_axp_charge(status1, status2));
        /* A charger that gave up, on its own clock for one, begins anew when it is switched off and on. Once for every cable. */
        static bool tried;
        if (charge.is == PORT_CHARGE_NONE) tried = false;
        if (charge.is == PORT_CHARGE_PAUSED && (status2 & 7) > 4 && !tried) {
            tried = true;
            charge_code = axp_read(AXP_IRQ_STATUS1) << 8 | axp_read(AXP_IRQ_STATUS3);
            const uint8_t on = axp_read(AXP_GAUGE);
            axp_write(AXP_GAUGE, on & ~0x02);
            vTaskDelay(pdMS_TO_TICKS(20));
            axp_write(AXP_GAUGE, on | 0x02);
            charge.is = PORT_CHARGE_GOING, charge.streak = 0;
        }
        read_at = now;
    }
    if (charging) *charging = charge.is != PORT_CHARGE_NONE;
    return percent;
}
port_charge_t port_charge(void) { return charge.is; }
uint32_t port_charge_code(void) { return (uint32_t) board_power_raw() << 16 | (uint32_t) charge_code; }

/* What the power chip says, as it says it: status 1 in the high byte, status 2 in the low one. */
int board_power_raw(void) { return axp_read(AXP_STATUS1) << 8 | axp_read(AXP_STATUS2); }

/* Until then the cable is taken for unplugged, so that sleep can be tried on the desk. */
static int64_t as_if_out_until;
static bool plugged_in(void) { return esp_timer_get_time() >= as_if_out_until && (axp_read(AXP_STATUS1) & 0x20) != 0; }
void board_as_if_out(int seconds) { as_if_out_until = esp_timer_get_time() + (int64_t) seconds * 1000000; }
bool port_external_power(void) { return plugged_in(); }

#define POWER_LOG "/storage/config/power.log"
#define POWER_LOG_EVERY_S 300
#define POWER_LOG_MOST 16384

/*
 * How fast the battery goes down, written by the device itself because nothing can be
 * measured over USB: the cable charges it. On battery, a line every five minutes and
 * whenever what the device is doing changes: seconds since start, percent, what.
 */
void board_power_note(const char *what)
{
    static char last[12];
    static int64_t noted = -1;
    const int64_t now = esp_timer_get_time() / 1000000;
    if (noted >= 0 && now - noted < POWER_LOG_EVERY_S && strncmp(last, what, sizeof last - 1) == 0) return;
    noted = now;
    snprintf(last, sizeof last, "%s", what);
    if (plugged_in()) return;
    struct stat st;
    FILE *f = fopen(POWER_LOG, stat(POWER_LOG, &st) == 0 && st.st_size > POWER_LOG_MOST ? "w" : "a");
    if (!f) return;
    fprintf(f, "%lld %d %s\n", (long long) now, axp_read(AXP_PERCENT), what);
    fclose(f);
}

void board_power_log(bool clear)
{
    if (clear) {
        remove(POWER_LOG);
        return;
    }
    char line[48];
    FILE *f = fopen(POWER_LOG, "r");
    while (f && fgets(line, sizeof line, f)) printf("POWER %s", line);
    if (f) fclose(f);
    puts("POWER end");
}

static uint8_t bcd(int v) { return (uint8_t) (v / 10 << 4 | v % 10); }
static int plain(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

/* Takes the time of day from the clock chip, unless the chip says it lost count. */
static void clock_load(void)
{
    const i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = RTC_ADDR, .scl_speed_hz = 400000};
    const uint8_t reg = RTC_SECONDS;
    uint8_t t[7];
    setenv("TZ", "KST-9", 1);
    tzset();
    if (i2c_master_probe(i2c, RTC_ADDR, 100) != ESP_OK || i2c_master_bus_add_device(i2c, &dev, &rtc) != ESP_OK) {
        rtc = NULL;
        ESP_LOGW(TAG, "no clock chip answers");
        return;
    }
    if (i2c_master_transmit_receive(rtc, &reg, 1, t, sizeof t, 100) != ESP_OK || (t[0] & 0x80)) return;
    struct tm tm = {.tm_sec = plain(t[0] & 0x7f), .tm_min = plain(t[1] & 0x7f), .tm_hour = plain(t[2] & 0x3f),
                    .tm_mday = plain(t[3] & 0x3f), .tm_mon = plain(t[5] & 0x1f) - 1, .tm_year = plain(t[6]) + 100};
    /* The chip counts in UTC. */
    setenv("TZ", "UTC0", 1);
    tzset();
    const struct timeval now = {.tv_sec = mktime(&tm)};
    setenv("TZ", "KST-9", 1);
    tzset();
    if (tm.tm_year > 124) settimeofday(&now, NULL);
}

/* 0: no clock chip answers; 1: it answers but lost count (it was without power); 2: it is counting. */
int board_clock_chip(void)
{
    const uint8_t reg = RTC_SECONDS;
    uint8_t seconds = 0;
    if (!rtc || i2c_master_transmit_receive(rtc, &reg, 1, &seconds, 1, 100) != ESP_OK) return 0;
    return seconds & 0x80 ? 1 : 2;
}

/* Chips that nothing here uses until asked, and that start out awake: the microphones, the
 * speaker's codec and the motion sensor. The drivers set their chip up anew when it is opened. */
static void chips_rest(void)
{
    static const uint8_t WRITES[][3] = {
        /* ES7210, as its driver stops it */
        {0x40, 0x47, 0xff}, {0x40, 0x48, 0xff}, {0x40, 0x49, 0xff}, {0x40, 0x4a, 0xff}, {0x40, 0x4b, 0xff},
        {0x40, 0x4c, 0xff}, {0x40, 0x40, 0xc0}, {0x40, 0x01, 0x7f}, {0x40, 0x06, 0x07},
        /* ES8311, the same */
        {0x18, 0x32, 0x00}, {0x18, 0x17, 0x00}, {0x18, 0x0e, 0xff}, {0x18, 0x12, 0x02}, {0x18, 0x14, 0x00}, {0x18, 0x0d, 0xfa},
        {0x18, 0x15, 0x00}, {0x18, 0x02, 0x10}, {0x18, 0x00, 0x00}, {0x18, 0x00, 0x1f}, {0x18, 0x01, 0x30}, {0x18, 0x01, 0x00},
        {0x18, 0x45, 0x00}, {0x18, 0x0d, 0xfc}, {0x18, 0x02, 0x00},
        /* QMI8658: both sensors off, then its clock */
        {0x6b, 0x08, 0x00}, {0x6b, 0x02, 0x41}};
    int missed = 0;
    for (size_t i = 0; i < sizeof WRITES / sizeof WRITES[0]; i++) {
        const i2c_device_config_t dev = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = WRITES[i][0], .scl_speed_hz = 400000};
        i2c_master_dev_handle_t chip;
        if (i2c_master_bus_add_device(i2c, &dev, &chip) != ESP_OK) continue;
        if (i2c_master_transmit(chip, &WRITES[i][1], 2, 100) != ESP_OK) missed++;
        i2c_master_bus_rm_device(chip);
    }
    if (missed) ESP_LOGW(TAG, "%d writes that put chips to rest were not taken", missed);
}

/* Naps the way port_sleep does on battery, cable or not, so the clock's drift asleep can be measured. */
static int naps_taken;
void board_nap_test(int count)
{
    for (int i = 0; i < count; i++) {
        esp_sleep_enable_timer_wakeup(330000);
        guarded_hold();
        esp_light_sleep_start();
        guarded_go();
        naps_taken++;
    }
}

void board_clock_print(void)
{
    struct timeval now;
    gettimeofday(&now, NULL);
    printf("NOW %lld %lld %d\n", (long long) esp_timer_get_time(),
           (long long) now.tv_sec * 1000000 + now.tv_usec, naps_taken);
}

/* Moves the picture on the panel and draws rings at its very edge, two dots each: red, green,
 * blue, white, red... from the outside in. Which one is first seen on a side says how much the glass hides there. */
void board_edge_test(int gap_x, int gap_y)
{
    uint16_t *line = heap_caps_calloc(SIZE * 2, 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!line) return;
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    esp_lcd_panel_set_gap(panel, gap_x & ~1, gap_y & ~1);
    static const uint16_t TONES[4] = {0x00f8, 0xe007, 0x1f00, 0xffff}; /* the panel wants the high byte first */
    const int r = SIZE / 2;
    for (int y = 0; y < SIZE; y += 2) {
        for (int x = 0; x < SIZE; x++) {
            const int dx = 2 * x + 1 - SIZE, dy = 2 * y + 2 - SIZE, d = dx * dx + dy * dy;
            int ring = -1;
            for (int k = 0; k < 8 && ring < 0; k++) {
                if (d <= 4 * (r - 2 * k) * (r - 2 * k) && d > 4 * (r - 2 * k - 2) * (r - 2 * k - 2)) ring = k;
            }
            line[x] = line[SIZE + x] = ring < 0 ? 0 : TONES[ring % 4];
        }
        push(0, y, SIZE, 2, line);
    }
    xSemaphoreGive(panel_lock);
    free(line);
}

/* Every address that answers on the board's I2C bus: which chips this revision really has. */
void board_i2c_scan(void)
{
    printf("I2C");
    for (uint8_t at = 0x08; at < 0x78; at++)
        if (i2c_master_probe(i2c, at, 50) == ESP_OK) printf(" %02x", at);
    puts(" end");
}

void port_clock_set(int64_t seconds)
{
    const struct timeval now = {.tv_sec = (time_t) seconds};
    const time_t at = (time_t) seconds;
    struct tm tm;
    settimeofday(&now, NULL);
    if (!rtc) return;
    gmtime_r(&at, &tm);
    const uint8_t data[8] = {RTC_SECONDS, bcd(tm.tm_sec), bcd(tm.tm_min), bcd(tm.tm_hour), bcd(tm.tm_mday),
                             (uint8_t) tm.tm_wday, bcd(tm.tm_mon + 1), bcd(tm.tm_year % 100)};
    i2c_master_transmit(rtc, data, sizeof data, 100);
}

void port_power_off(void)
{
    axp_write(AXP_OFF, axp_read(AXP_OFF) | 0x01);
    vTaskDelay(pdMS_TO_TICKS(500));
}

void port_restart(void) { esp_restart(); }

/* ----------------------------------------------------------------------- store */

static void storage_start(void)
{
    guarded_mount("/storage", &wear);
    mkdir("/storage/games", 0775);
    mkdir("/storage/saves", 0775);
    mkdir("/storage/config", 0775);
    mkdir("/storage/music", 0775);
}

const char *port_data_dir(void) { return "/storage"; }

void port_storage_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    esp_vfs_fat_info("/storage", total, free_bytes);
}

/* ----------------------------------------------------------------------- panel */

static const co5300_lcd_init_cmd_t PANEL_INIT[] = {
    {0xFE, (uint8_t[]){0x20}, 1, 0},
    {0x19, (uint8_t[]){0x10}, 1, 0},
    {0x1C, (uint8_t[]){0xA0}, 1, 0},
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x06, 0x01, 0xD7}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xD1}, 4, 600},
    {0x11, NULL, 0, 600},
    {0x29, NULL, 0, 0},
};

/* The display whose piece is on its way to the panel; the one who sent it did not wait. */
static lv_display_t *volatile sending;
/* The same for a turned piece, which goes out as a copy: the display already draws on. */
static volatile bool sending_copy;

static bool IRAM_ATTR on_sent(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *event, void *ctx)
{
    (void) io, (void) event, (void) ctx;
    BaseType_t woke = pdFALSE;
    lv_display_t *display = sending;
    if (display) {
        /* A piece of the interface: its buffer and the panel are free again, with nobody waiting. */
        sending = NULL;
        lv_display_flush_ready(display);
        xSemaphoreGiveFromISR(panel_lock, &woke);
    } else if (sending_copy) {
        sending_copy = false;
        xSemaphoreGiveFromISR(panel_lock, &woke);
    } else {
        xSemaphoreGiveFromISR(panel_done, &woke);
    }
    return woke == pdTRUE;
}

/* Sends one rectangle and waits until the panel has all of it. Hold panel_lock. */
/* A copy of what goes to the panel, kept only while a check asks for it: the colours as
 * sent, and one bit for each place that got any. */
static uint16_t *shot;
static uint8_t *shot_sent;
static volatile bool shot_on;

static void keep_shot(int x, int y, int w, int h, const void *pixels)
{
    if (shot_on && x >= 0 && y >= 0 && x + w <= SIZE && y + h <= SIZE) {
        for (int row = 0; row < h; row++) {
            memcpy(shot + (y + row) * SIZE + x, (const uint16_t *) pixels + row * w, (size_t) w * 2);
            for (int at = (y + row) * SIZE + x, end = at + w; at < end; at++) shot_sent[at >> 3] |= (uint8_t) (1 << (at & 7));
        }
    }
}

static void push(int x, int y, int w, int h, const void *pixels)
{
    keep_shot(x, y, w, h, pixels);
    if (esp_lcd_panel_draw_bitmap(panel, x, y, x + w, y + h, pixels) == ESP_OK) {
        xSemaphoreTake(panel_done, pdMS_TO_TICKS(500));
    }
}

static void panel_command(uint8_t command)
{
    esp_lcd_panel_io_tx_param(panel_io, (0x02 << 24) | (command << 8), NULL, 0);
}

static void panel_start(void)
{
    panel_lock = xSemaphoreCreateBinary();
    xSemaphoreGive(panel_lock);
    panel_done = xSemaphoreCreateBinary();
    const spi_bus_config_t bus = CO5300_PANEL_BUS_QSPI_CONFIG(PIN_LCD_CLK, 4, 5, 6, 7, SIZE * 64 * 2);
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    esp_lcd_panel_io_spi_config_t io = CO5300_PANEL_IO_QSPI_CONFIG(PIN_LCD_CS, on_sent, NULL);
    /* Twice the driver's own 40 MHz: sending pixels is half of what a screen costs. */
    io.pclk_hz = PANEL_HZ;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi(SPI2_HOST, &io, &panel_io));
    const co5300_vendor_config_t vendor = {
        .init_cmds = PANEL_INIT,
        .init_cmds_size = sizeof PANEL_INIT / sizeof PANEL_INIT[0],
        .flags.use_qspi_interface = 1,
    };
    const esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = model->lcd_reset,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = (void *) &vendor,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(panel_io, &dev, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, 6, 0));

    /* Black before the panel lights, so no stale picture flashes at start. */
    uint16_t *black = heap_caps_calloc(SIZE * 16, 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    for (int y = 0; black && y < SIZE; y += 16) push(0, y, SIZE, y + 16 <= SIZE ? 16 : SIZE - y, black);
    free(black);
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
}

void board_shot_start(void)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    if (!shot) shot = heap_caps_malloc(SIZE * SIZE * 2, MALLOC_CAP_SPIRAM);
    if (!shot_sent) shot_sent = heap_caps_malloc(SHOT_SENT_BYTES, MALLOC_CAP_SPIRAM);
    if (shot && shot_sent) {
        memset(shot, 0, SIZE * SIZE * 2);
        memset(shot_sent, 0, SHOT_SENT_BYTES);
        shot_on = true;
    }
    xSemaphoreGive(panel_lock);
}

static uint32_t crc32_of(const uint8_t *data, int size)
{
    uint32_t crc = 0xffffffff;
    for (int i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xedb88320 & (0u - (crc & 1)));
    }
    return ~crc;
}

/* One row of the copy: its number, a checksum of its bytes, and the bytes in base64.
 * Rows 0 to SIZE-1 are colours as sent; the rows after them say which places got any. */
static void print_row(int row)
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char text[SIZE * 2 * 4 / 3 + 8];
    const uint8_t *data;
    int size = SIZE * 2;
    if (row < SIZE) {
        data = (const uint8_t *) (shot + row * SIZE);
    } else {
        const int at = (row - SIZE) * SIZE * 2;
        data = shot_sent + at;
        if (SHOT_SENT_BYTES - at < size) size = SHOT_SENT_BYTES - at;
    }
    int n = 0;
    for (int i = 0; i < size; i += 3) {
        const uint32_t three = (uint32_t) data[i] << 16 | (i + 1 < size ? data[i + 1] << 8 : 0) | (i + 2 < size ? data[i + 2] : 0);
        text[n++] = letters[three >> 18];
        text[n++] = letters[(three >> 12) & 63];
        text[n++] = i + 1 < size ? letters[(three >> 6) & 63] : '=';
        text[n++] = i + 2 < size ? letters[three & 63] : '=';
    }
    text[n] = 0;
    printf("R %d %08x %s\n", row, (unsigned) crc32_of(data, size), text);
    /* The serial driver drops what does not fit, so each row waits until it has left. */
    fflush(stdout);
    usb_serial_jtag_wait_tx_done(pdMS_TO_TICKS(500));
    vTaskDelay(1);
}

void board_shot_print(int row)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    shot_on = false;
    xSemaphoreGive(panel_lock);
    if (!shot || !shot_sent || row >= SHOT_ROWS) {
        puts("SHOT none");
        return;
    }
    /* Nothing else may write between the rows. */
    esp_log_level_set("*", ESP_LOG_NONE);
    if (row >= 0) {
        print_row(row);
    } else {
        printf("SHOT %d %d\n", SIZE, SHOT_ROWS);
        for (int i = 0; i < SHOT_ROWS; i++) print_row(i);
    }
    puts("SHOT END");
    esp_log_level_set("*", ESP_LOG_INFO);
}

void port_brightness(int percent)
{
    static int shown = -1;
    if (percent == shown) return;
    shown = percent;
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    const uint8_t level = (uint8_t) (percent * 255 / 100);
    esp_lcd_panel_io_tx_param(panel_io, (0x02 << 24) | (0x51 << 8), &level, 1);
    xSemaphoreGive(panel_lock);
}

static void game_covered(const lv_area_t *area);
static struct {
    int x, y, src_w, src_h, out_w, out_h, zoom;
    bool stale; /* the panel no longer shows the last picture there, so all of it goes out again */
} window;

/* How often the device was turned to the right, and where a piece of the picture is turned round. That is the second
 * of the display's two buffers: turned, it draws into the first alone while the copy goes out. */
static int quarters;
static uint16_t *ui_buffer, *ui_other;
static lv_display_t *ui_display;

static void IRAM_ATTR flush_turned(lv_display_t *display, const lv_area_t *area, const uint16_t *pixels)
{
    const int w = lv_area_get_width(area), h = lv_area_get_height(area);
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    const foil_turned_t t = foil_turned(quarters, SIZE, area->x1, area->y1, w, h);
    for (int y = 0; y < h; y++) {
        uint16_t *to = ui_other + t.first + y * t.down;
        for (int x = 0; x < w; x++, to += t.along) *to = __builtin_bswap16(*pixels++);
    }
    keep_shot(t.x, t.y, t.w, t.h, ui_other);
    game_covered(area);
    sending_copy = true;
    if (esp_lcd_panel_draw_bitmap(panel, t.x, t.y, t.x + t.w, t.y + t.h, ui_other) != ESP_OK) {
        sending_copy = false;
        xSemaphoreGive(panel_lock);
    }
    lv_display_flush_ready(display);
}

static uint16_t *strip; /* room for GAME_LINES rows on their way to the panel */

/* A screen that comes in (core/come.h). It is drawn into `next`, as the panel has it, and mixed bit by bit with the one
 * before. The picture that came last is kept, with whatever is drawn on it since: it is the one before of the next time.
 * Where it is missing, after a game, that screen is drawn once more. */
static struct {
    enum { STILL, KEEPING, DRAWING, COMING } state;
    foil_come_t shape;
    uint16_t *before, *next, *kept;
    bool sending;
    int64_t began;
    int steps, worst_us;
} come;

/* It is over, and `is` is what the glass shows. */
static void come_over(uint16_t *is)
{
    heap_caps_free(is == come.next ? come.before : come.next);
    come.next = come.before = NULL;
    come.kept = is;
    come.state = STILL;
}

void port_come_drop(void)
{
    if (come.state != STILL) return;
    heap_caps_free(come.kept);
    come.kept = NULL;
}

/* Where the interface's pixel x, y lies in a picture of the whole glass as the panel has it, and the ways on from there. */
static int come_place(int x, int y, int *along, int *down)
{
    const foil_turned_t t = foil_turned(quarters, SIZE, x, y, 1, 1);
    *along = quarters == 0 ? 1 : quarters == 2 ? -1 : quarters == 1 ? -SIZE : SIZE;
    *down = quarters == 0 ? SIZE : quarters == 2 ? -SIZE : quarters == 1 ? 1 : -1;
    return t.y * SIZE + t.x;
}

static void come_sent(void)
{
    if (come.sending) xSemaphoreTake(panel_done, pdMS_TO_TICKS(500));
    come.sending = false;
}

/* With the panel held. One half of the strip is on its way while the other is mixed. */
static void come_piece(void *ctx, int x, int y, int w, int h)
{
    _Static_assert(FOIL_COME_BAND * 2 <= GAME_LINES, "two pieces have room in the strip");
    int *turn = ctx, along, down, first;
    int at = come_place(x, y, &along, &down);
    if (!foil_come_trim(come.before + at, come.next + at, along, down, w, h, &first, &w)) return;
    x += first, at += first * along;
    const foil_turned_t to = foil_turned(quarters, SIZE, x, y, w, h);
    uint16_t *half = strip + (*turn ^= 1) * GAME_MAX_W * FOIL_COME_BAND;
    for (int row = 0; row < h; row++) {
        foil_come_row(&come.shape, x, y + row, w, half + to.first + row * to.down, to.along, come.before + at + row * down, come.next + at + row * down, along, true);
    }
    come_sent();
    keep_shot(to.x, to.y, to.w, to.h, half);
    come.sending = esp_lcd_panel_draw_bitmap(panel, to.x, to.y, to.x + to.w, to.y + to.h, half) == ESP_OK;
}

/* False when it is all there. */
static bool come_further(int part)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    int turn = 0;
    foil_come_step(&come.shape, part, come_piece, &turn);
    come_sent();
    window.stale = true;
    xSemaphoreGive(panel_lock);
    if (part < 1000) return true;
    come_over(come.next);
    return false;
}

bool port_revealing(void) { return come.state != STILL; }

bool port_come(const port_box_t *from)
{
    if (come.state == COMING) come_further(1000);
    if (!strip) return false;
    if (come.state == DRAWING) return true; /* asked for twice before anything was drawn */
    come.next = heap_caps_malloc(SIZE * SIZE * 2, MALLOC_CAP_SPIRAM);
    come.before = come.kept ? come.kept : heap_caps_malloc(SIZE * SIZE * 2, MALLOC_CAP_SPIRAM);
    if (!come.next || !come.before) {
        heap_caps_free(come.next);
        heap_caps_free(come.before);
        come.next = come.before = come.kept = NULL;
        return false;
    }
    if (!come.kept) {
        come.state = KEEPING;
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(NULL);
    }
    come.kept = NULL;
    foil_come_begin(&come.shape, SIZE, from->x1, from->y1, from->x2, from->y2);
    come.began = esp_timer_get_time();
    come.steps = come.worst_us = 0;
    come.state = DRAWING;
    return true;
}

bool board_come(void)
{
    if (come.state == STILL) return false;
    const int64_t now = esp_timer_get_time();
    if (come.state == DRAWING) {
        /* It was never drawn: as if nothing had been asked for. */
        if (now - come.began > 1000000) {
            come_over(come.before);
            lv_obj_invalidate(lv_screen_active());
        }
        return false;
    }
    port_point_t at;
    const bool more = come_further(foil_come_part(&come.shape, now - come.began, port_touch(&at, 1) > 0));
    const int took = (int) (esp_timer_get_time() - now);
    come.steps++;
    if (took > come.worst_us) come.worst_us = took;
    if (!more) printf("COME steps=%d worst_us=%d\n", come.steps, come.worst_us);
    return more;
}

/* What the interface drew, into a picture of the whole glass as the panel has it. */
static void come_copy(uint16_t *picture, const lv_area_t *area, const uint16_t *pixels)
{
    const int w = lv_area_get_width(area), h = lv_area_get_height(area);
    int along, down;
    uint16_t *first = picture + come_place(area->x1, area->y1, &along, &down);
    for (int y = 0; y < h; y++) {
        uint16_t *to = first + y * down;
        for (int x = 0; x < w; x++, to += along) *to = __builtin_bswap16(*pixels++);
    }
}

static void come_draw(lv_display_t *display, const lv_area_t *area, const uint16_t *pixels)
{
    come_copy(come.state == KEEPING ? come.before : come.next, area, pixels);
    if (come.state == DRAWING && lv_display_flush_is_last(display)) come.state = COMING, come.began = esp_timer_get_time();
    lv_display_flush_ready(display);
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    const int w = lv_area_get_width(area), h = lv_area_get_height(area);
    if (come.state == DRAWING || come.state == KEEPING) return come_draw(display, area, (const uint16_t *) pixels);
    if (come.state == COMING) come_further(1000);
    if (come.kept) come_copy(come.kept, area, (const uint16_t *) pixels);
    if (quarters) return flush_turned(display, area, (const uint16_t *) pixels);
    lv_draw_sw_rgb565_swap(pixels, (uint32_t) (w * h));
    /* Not waited for: the next piece is drawn into the other buffer while this one goes
     * out, and on_sent() lets go of the panel. */
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    keep_shot(area->x1, area->y1, w, h, pixels);
    game_covered(area);
    sending = display;
    if (esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1, area->x2 + 1, area->y2 + 1, pixels) != ESP_OK) {
        sending = NULL;
        xSemaphoreGive(panel_lock);
        lv_display_flush_ready(display);
    }
}

/* The panel only takes rectangles that start and end on even pixels. */
static void even_area(lv_event_t *event)
{
    lv_area_t *area = lv_event_get_param(event);
    area->x1 &= ~1;
    area->y1 &= ~1;
    area->x2 |= 1;
    area->y2 |= 1;
}

/* ------------------------------------------------------------------------ game */

/* The picture as the panel last got it. Most frames of a game leave most of the screen as
 * it was, and a band that did not change is not sent. */
static uint16_t *shown;
static size_t shown_size;

/* Called with the panel held, after the interface drew over `area`. */
static void game_covered(const lv_area_t *area)
{
    if (window.zoom && area->x1 < window.x + window.out_w && area->x2 >= window.x && area->y1 < window.y + window.out_h &&
        area->y2 >= window.y)
        window.stale = true;
}

void port_turn(int to)
{
    if (to == quarters) return;
    /* With the panel held nothing is on its way out of either buffer. */
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    port_come_drop();
    quarters = to & 3;
    window.stale = true;
    lv_display_set_buffers(ui_display, ui_buffer, quarters ? NULL : ui_other, SIZE * UI_LINES * 2, LV_DISPLAY_RENDER_MODE_PARTIAL);
    xSemaphoreGive(panel_lock);
    lv_obj_invalidate(lv_screen_active());
}

static uint16_t column[GAME_MAX_W];
static int present_us;

void port_game_window(int x, int y, int src_w, int src_h, int zoom)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    window.zoom = 0;
    const int out_w = src_w * zoom / FOIL_ZOOM, out_h = src_h * zoom / FOIL_ZOOM;
    if (zoom >= FOIL_ZOOM && out_w <= GAME_MAX_W && x >= 0 && y >= 0 && x + out_w <= SIZE && y + out_h <= SIZE) {
        window.x = x & ~1;
        window.y = y & ~1;
        window.src_w = src_w;
        window.src_h = src_h;
        window.out_w = out_w & ~1;
        window.out_h = out_h & ~1;
        for (int i = 0; i < window.out_w; i++) column[i] = (uint16_t) (i * FOIL_ZOOM / zoom);
        const size_t need = (size_t) src_w * (size_t) src_h * 2;
        if (need > shown_size) {
            heap_caps_free(shown);
            shown = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
            shown_size = shown ? need : 0;
        }
        window.stale = true;
        if (strip) window.zoom = zoom;
    }
    xSemaphoreGive(panel_lock);
}

void IRAM_ATTR port_game_present(const uint16_t *fb)
{
    const int64_t began = esp_timer_get_time();
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    if (window.zoom && come.state == STILL) {
        for (int top = 0; top < window.out_h; top += GAME_LINES) {
            const int lines = window.out_h - top < GAME_LINES ? window.out_h - top : GAME_LINES;
            const int first = top * FOIL_ZOOM / window.zoom, rows = (top + lines - 1) * FOIL_ZOOM / window.zoom - first + 1;
            /* The columns of this band that changed. Sending is the slow part, so a figure
             * that moves on a still ground costs its own width and not the whole glass. */
            int left = 0, right = window.src_w;
            const foil_rows_t *told = window.stale || window.src_h > FOIL_ROWS_MAX ? NULL : foil_engine_rows;
            if (shown) {
                uint16_t *old = shown + (size_t) first * window.src_w;
                const uint16_t *new = fb + (size_t) first * window.src_w;
                if (!window.stale) left = window.src_w, right = 0;
                for (int r = 0; r < rows; r++, old += window.src_w, new += window.src_w) {
                    int a = 0, b = window.src_w;
                    if (!window.stale) {
                        /* What nobody drew on is not even looked at: reading it is slow too. */
                        if (told) a = told->from[first + r], b = told->to[first + r];
                        if (a >= b || memcmp(old + a, new + a, (size_t) (b - a) * 2) == 0) continue;
                        while (old[a] == new[a]) a++;
                        while (old[b - 1] == new[b - 1]) b--;
                        if (a < left) left = a;
                        if (b > right) right = b;
                    }
                    memcpy(old + a, new + a, (size_t) (b - a) * 2);
                }
                if (left >= right) continue;
            }
            const int from_x = left * window.zoom / FOIL_ZOOM & ~1;
            int to_x = (right * window.zoom / FOIL_ZOOM + 2) & ~1;
            if (to_x > window.out_w) to_x = window.out_w;
            const int w = to_x - from_x;
            if (quarters) {
                const foil_turned_t t = foil_turned(quarters, SIZE, window.x + from_x, window.y + top, w, lines);
                for (int y = 0; y < lines; y++) {
                    const uint16_t *src = fb + (top + y) * FOIL_ZOOM / window.zoom * window.src_w;
                    uint16_t *to = strip + t.first + y * t.down;
                    for (int x = 0; x < w; x++, to += t.along) *to = __builtin_bswap16(src[column[from_x + x]]);
                }
                push(t.x, t.y, t.w, t.h, strip);
                continue;
            }
            int last = -1;
            for (int y = 0; y < lines; y++) {
                const int from = (top + y) * FOIL_ZOOM / window.zoom;
                uint16_t *row = strip + y * w;
                if (from == last) {
                    memcpy(row, row - w, (size_t) w * 2);
                    continue;
                }
                const uint16_t *src = fb + from * window.src_w;
                for (int x = 0; x < w; x++) row[x] = __builtin_bswap16(src[column[from_x + x]]);
                last = from;
            }
            push(window.x + from_x, window.y + top, w, lines, strip);
        }
        window.stale = false;
    }
    xSemaphoreGive(panel_lock);
    present_us = (int) (esp_timer_get_time() - began);
}

int board_present_us(void) { return present_us; }

/* ----------------------------------------------------------------------- touch */

static struct {
    bool on, down;
    port_point_t at;
} fake;

static void touch_start(void)
{
    touch_lock = xSemaphoreCreateMutex();
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_CST9217_CONFIG();
    io_config.scl_speed_hz = 400000;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(i2c, &io_config, &io));
    const esp_lcd_touch_config_t config = {
        .x_max = SIZE,
        .y_max = SIZE,
        .rst_gpio_num = model->touch_reset,
        .int_gpio_num = GPIO_NUM_NC,
        .flags = {.mirror_x = 1, .mirror_y = 1},
    };
    if (esp_lcd_touch_new_i2c_cst9217(io, &config, &touch) != ESP_OK) {
        ESP_LOGE(TAG, "touch chip did not answer");
        touch = NULL;
    }
    const gpio_config_t line = {.pin_bit_mask = BIT64(PIN_TOUCH_INT), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&line);
    touch_bus = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(touch_task, "touch", 4096, NULL, 6, NULL, 0);
}

void board_fake_touch(int x, int y, bool down)
{
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    fake.on = true;
    fake.down = down;
    fake.at = (port_point_t){(int16_t) x, (int16_t) y};
    xSemaphoreGive(touch_lock);
}

/* What the chip last reported. Reading it takes a few milliseconds on the bus, and far
 * longer while nothing touches it, so one task does the reading and everyone else,
 * the game loop above all, only looks at the result. */
static port_point_t seen[4];
static int seen_count;
/* A quick tap can come and go while a picture is being drawn. It waits here until the interface asks. */
static port_point_t tap_at;
static bool tapped;
static int64_t tap_when;
static volatile bool touch_quiet;

static _Atomic int trim_x = 1000, trim_dx, trim_y = 1000, trim_dy;

void port_touch_trim(const int trim[4])
{
    trim_x = trim[0];
    trim_dx = trim[1];
    trim_y = trim[2];
    trim_dy = trim[3];
}

static int16_t trimmed(int v, int stretch, int shift)
{
    v = v * stretch / 1000 + shift;
    return (int16_t) (v < 0 ? 0 : v >= SIZE ? SIZE - 1 : v);
}

static void touch_poll(void)
{
    port_point_t now[4];
    int count = 0;
    if (!touch) return;
    xSemaphoreTake(touch_bus, portMAX_DELAY);
    /* The chip answers with an error while nothing touches it. */
    if (esp_lcd_touch_read_data(touch) == ESP_OK) {
        esp_lcd_touch_point_data_t data[4];
        uint8_t n = 0;
        if (esp_lcd_touch_get_data(touch, data, &n, 4) != ESP_OK) n = 0;
        for (int i = 0; i < n; i++) now[count++] = (port_point_t){trimmed(data[i].x, trim_x, trim_dx), trimmed(data[i].y, trim_y, trim_dy)};
    }
    xSemaphoreGive(touch_bus);
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    if (count && !seen_count) tapped = true, tap_at = now[0], tap_when = esp_timer_get_time();
    memcpy(seen, now, sizeof(seen));
    seen_count = count;
    if (count) fake.on = false;
    xSemaphoreGive(touch_lock);
}

static void touch_task(void *unused)
{
    (void) unused;
    for (;;) {
        if (!touch_quiet) touch_poll();
        vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
    }
}

int port_touch(port_point_t *points, int max)
{
    int n = 0;
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    if (fake.on) {
        if (fake.down && max > 0) points[n++] = fake.at;
    } else {
        for (; n < seen_count && n < max; n++) {
            points[n] = seen[n];
            foil_turn_back(quarters, SIZE, &points[n].x, &points[n].y);
        }
    }
    xSemaphoreGive(touch_lock);
    return n;
}

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    static port_point_t last;
    port_point_t p;
    (void) indev;
    bool down = port_touch(&p, 1) > 0;
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    if (!down && tapped && esp_timer_get_time() - tap_when < 900000) {
        p = tap_at;
        foil_turn_back(quarters, SIZE, &p.x, &p.y);
        down = true;
    }
    tapped = false;
    xSemaphoreGive(touch_lock);
    if (down) {
        last = p;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->point.x = last.x;
    data->point.y = last.y;
}

/* How long the interface took to draw its last picture, and the longest so far. */
static int render_ms, render_worst_ms;
static int64_t render_began;

static void on_render(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) {
        render_began = esp_timer_get_time();
        return;
    }
    render_ms = (int) ((esp_timer_get_time() - render_began) / 1000);
    if (render_ms > render_worst_ms) render_worst_ms = render_ms;
}

int board_render_ms(bool worst)
{
    const int ms = worst ? render_worst_ms : render_ms;
    if (worst) render_worst_ms = 0;
    return ms;
}

void board_display(void)
{
    const size_t bytes = SIZE * UI_LINES * 2;
    void *buffer = heap_caps_aligned_alloc(4, bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    void *other = heap_caps_aligned_alloc(4, bytes, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(buffer && other);
    lv_display_t *display = lv_display_create(SIZE, SIZE);
    ui_display = display, ui_buffer = buffer, ui_other = other;
    lv_display_set_buffers(display, buffer, other, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_display_add_event_cb(display, even_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_display_add_event_cb(display, on_render, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(display, on_render, LV_EVENT_RENDER_READY, NULL);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_pointer);
}

/* ----------------------------------------------------------------------- sound */

#define SOUND_PINS {.mclk = model->sound_clock, .bclk = 9, .ws = 45, .dout = 8, .din = 10}

static void sound_start(void)
{
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    /* Short pieces, so a write never waits long for the next one to come free, and enough
     * of them that the game loop can run a little early or late: 8 x 120 samples is 30 ms. */
    channel.dma_desc_num = 8;
    channel.dma_frame_num = 120;
    ESP_ERROR_CHECK(i2s_new_channel(&channel, &tx, NULL));
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(32000),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = SOUND_PINS,
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(tx, &std));
    speaker_wire = tx;

    audio_codec_i2s_cfg_t i2s = {.port = I2S_NUM_0, .tx_handle = tx};
    audio_codec_i2c_cfg_t control = {.port = 0, .addr = ES8311_CODEC_DEFAULT_ADDR, .bus_handle = i2c};
    es8311_codec_cfg_t chip = {
        .ctrl_if = audio_codec_new_i2c_ctrl(&control),
        .gpio_if = audio_codec_new_gpio(),
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .pa_pin = PIN_PA,
        .use_mclk = true,
        .hw_gain = {.pa_voltage = 5.0f, .codec_dac_voltage = 3.3f},
    };
    esp_codec_dev_cfg_t dev = {
        .dev_type = ESP_CODEC_DEV_TYPE_OUT,
        .codec_if = es8311_codec_new(&chip),
        .data_if = audio_codec_new_i2s_data(&i2s),
    };
    speaker = esp_codec_dev_new(&dev);
    if (!speaker) ESP_LOGE(TAG, "sound chip did not answer");
}

bool port_audio_open(void) { return port_audio_open_at(FOIL_RATE); }

bool port_audio_open_at(int rate)
{
    esp_codec_dev_sample_info_t format = {.bits_per_sample = 16, .channel = 2, .sample_rate = (uint32_t) rate};
    if (!speaker || esp_codec_dev_open(speaker, &format) != ESP_CODEC_DEV_OK) return false;
    esp_codec_dev_set_out_vol(speaker, 78);
    return true;
}

void port_audio_write(const int16_t *stereo, int frames)
{
    esp_codec_dev_write(speaker, (void *) stereo, frames * 4);
}

void port_audio_close(void)
{
    if (speaker) esp_codec_dev_close(speaker);
}

/*
 * The two microphones hang on an ES7210 and share the speaker's clock wires. They are heard
 * through the chip's second I2S unit, which exists only while listening: it takes the wires,
 * and afterwards they are given back, so nothing is held or powered in between.
 */
static struct {
    i2s_chan_handle_t wire;
    const audio_codec_ctrl_if_t *control;
    const audio_codec_data_if_t *data;
    const audio_codec_if_t *chip;
    esp_codec_dev_handle_t dev;
} mic;

void port_mic_close(void)
{
    if (mic.dev) {
        esp_codec_dev_close(mic.dev);
        esp_codec_dev_delete(mic.dev);
    }
    if (mic.chip) audio_codec_delete_codec_if(mic.chip);
    if (mic.data) audio_codec_delete_data_if(mic.data);
    if (mic.control) audio_codec_delete_ctrl_if(mic.control);
    if (mic.wire) {
        i2s_del_channel(mic.wire);
        const i2s_std_gpio_config_t pins = SOUND_PINS;
        i2s_channel_reconfig_std_gpio(speaker_wire, &pins);
    }
    memset(&mic, 0, sizeof mic);
}

bool port_mic_open(void)
{
    enum { MIC_HZ = 16000 };
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
    channel.dma_desc_num = 6;
    channel.dma_frame_num = 160;
    if (i2s_new_channel(&channel, NULL, &mic.wire) != ESP_OK) return false;
    const i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(MIC_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = SOUND_PINS,
    };
    bool good = i2s_channel_init_std_mode(mic.wire, &std) == ESP_OK;
    if (good) {
        audio_codec_i2s_cfg_t i2s = {.port = I2S_NUM_1, .rx_handle = mic.wire};
        audio_codec_i2c_cfg_t control = {.port = 0, .addr = ES7210_CODEC_DEFAULT_ADDR, .bus_handle = i2c};
        mic.control = audio_codec_new_i2c_ctrl(&control);
        mic.data = audio_codec_new_i2s_data(&i2s);
        es7210_codec_cfg_t chip = {.ctrl_if = mic.control, .mic_selected = ES7210_SEL_MIC1 | ES7210_SEL_MIC2};
        mic.chip = mic.control ? es7210_codec_new(&chip) : NULL;
        esp_codec_dev_cfg_t dev = {.dev_type = ESP_CODEC_DEV_TYPE_IN, .codec_if = mic.chip, .data_if = mic.data};
        mic.dev = mic.chip && mic.data ? esp_codec_dev_new(&dev) : NULL;
        esp_codec_dev_sample_info_t format = {.bits_per_sample = 16, .channel = 2, .sample_rate = MIC_HZ};
        good = mic.dev && esp_codec_dev_open(mic.dev, &format) == ESP_CODEC_DEV_OK &&
               esp_codec_dev_set_in_gain(mic.dev, 30.0f) == ESP_CODEC_DEV_OK;
    }
    if (!good) {
        ESP_LOGE(TAG, "microphone did not answer");
        port_mic_close();
    }
    return good;
}

int port_mic_read(int16_t *mono, int frames)
{
    int16_t both[160 * 2];
    int have = 0;
    while (have < frames) {
        const int n = frames - have < 160 ? frames - have : 160;
        if (esp_codec_dev_read(mic.dev, both, n * 4) != ESP_CODEC_DEV_OK) break;
        /* The two stand a hand's breadth from the mouth alike: together the voice adds up and the hiss does not. */
        for (int i = 0; i < n; i++) mono[have + i] = (int16_t) ((both[i * 2] + both[i * 2 + 1]) / 2);
        have += n;
    }
    return have;
}

/* ------------------------------------------------------------------------ keys */

static bool boot_down(void) { return gpio_get_level(PIN_BOOT) == 0; }

/* Reads and clears what the power key did since the last call. */
static uint8_t power_key(void)
{
    static int64_t read_at;
    const int64_t now = esp_timer_get_time();
    if (now - read_at < 40000) return 0;
    read_at = now;
    const uint8_t events = axp_read(AXP_IRQ_STATUS2) & (AXP_KEY_SHORT | AXP_KEY_LONG);
    if (events) axp_write(AXP_IRQ_STATUS2, events);
    return events;
}

board_key_t board_key(void)
{
    static int64_t down_at;
    static bool long_sent;
    const int64_t now = esp_timer_get_time();
    if (boot_down()) {
        if (!down_at) down_at = now, long_sent = false;
        if (!long_sent && now - down_at >= LONG_PRESS_US) {
            long_sent = true;
            return BOARD_KEY_HOME_LONG;
        }
    } else if (down_at) {
        const bool tap = !long_sent && now - down_at > 20000;
        down_at = 0;
        if (tap) return BOARD_KEY_HOME;
    }
    const uint8_t events = power_key();
    if (events & AXP_KEY_LONG) return BOARD_KEY_POWER_LONG;
    if (events & AXP_KEY_SHORT) return BOARD_KEY_POWER;
    return BOARD_KEY_NONE;
}

/*
 * Screen off until a key or a touch. On battery the chip itself sleeps and wakes three
 * times a second to ask the power chip about its key. On a cable it only idles: sleeping
 * would drop the USB line each time, and the power is free. The radio must be off before the
 * chip sleeps, so it is waited for: an answer or a download under way still arrives.
 */
#define RADIO_WAIT_US (120 * 1000000LL)
static int64_t wake_at;
/* How the last sleep went, kept because the USB line is not back yet when it ends. */
static struct { int naps, felt; int64_t napped, up, radio; } slept;
void board_slept_print(void)
{
    printf("SLEPT naps=%d asleep_ms=%lld awake_us=%lld felt=%d radio_ms=%lld\n", slept.naps, (long long) (slept.napped / 1000),
           (long long) slept.up, slept.felt, (long long) (slept.radio / 1000));
}
void port_wake_at(int64_t us) { wake_at = us; }

void port_sleep(void)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    panel_command(0x28);
    panel_command(0x10);
    xSemaphoreGive(panel_lock);
    while (boot_down()) vTaskDelay(pdMS_TO_TICKS(10));
    power_key();

    port_point_t point;
    const int64_t began = esp_timer_get_time();
    /* When the last nap ended, 0 if what came after it was spent on a cable. */
    int64_t up_since = 0;
    memset(&slept, 0, sizeof slept);
    /* The touch task stays off the bus while the chip naps; we read the panel ourselves. */
    touch_quiet = true;
    xSemaphoreTake(touch_bus, portMAX_DELAY);
    xSemaphoreGive(touch_bus);
    /* A finger that is still there from before has to go first, or it would end the sleep as it begins. */
    bool lifted = false;
    for (;;) {
        bool felt = true;
        if (foil_asleep_tick() || plugged_in() || ((port_wifi_state() != PORT_WIFI_OFF || port_blue_on()) && esp_timer_get_time() - began < RADIO_WAIT_US)) {
            vTaskDelay(pdMS_TO_TICKS(60));
            up_since = 0;
        } else {
            esp_sleep_enable_timer_wakeup(1000000);
            gpio_wakeup_enable(PIN_BOOT, GPIO_INTR_LOW_LEVEL);
            if (gpio_get_level(PIN_TOUCH_INT)) gpio_wakeup_enable(PIN_TOUCH_INT, GPIO_INTR_LOW_LEVEL);
            else gpio_wakeup_disable(PIN_TOUCH_INT);
            esp_sleep_enable_gpio_wakeup();
            guarded_hold();
            const int64_t down = esp_timer_get_time();
            if (!slept.naps) slept.radio = down - began;
            if (up_since) slept.up += down - up_since;
            esp_light_sleep_start();
            up_since = esp_timer_get_time();
            guarded_go();
            slept.napped += up_since - down;
            slept.naps++;
            /* Asking the touch chip takes long while nothing touches it, so only when it called. */
            felt = gpio_get_level(PIN_TOUCH_INT) == 0 || (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_GPIO));
            slept.felt += felt;
        }
        board_power_note("sleep");
        if (boot_down()) break;
        if (wake_at && port_us() >= wake_at) break;
        if (axp_read(AXP_IRQ_STATUS2) & (AXP_KEY_SHORT | AXP_KEY_LONG)) break;
        if (felt || !lifted) touch_poll();
        const bool on = port_touch(&point, 1) > 0;
        if (on && lifted) break;
        if (!on) lifted = true;
    }
    axp_write(AXP_IRQ_STATUS2, AXP_KEY_SHORT | AXP_KEY_LONG);
    while (boot_down()) vTaskDelay(pdMS_TO_TICKS(10));

    xSemaphoreTake(panel_lock, portMAX_DELAY);
    panel_command(0x11);
    vTaskDelay(pdMS_TO_TICKS(120));
    panel_command(0x29);
    xSemaphoreGive(panel_lock);
    /* The finger that woke the screen should not also press what is under it. */
    touch_quiet = false;
    while (port_touch(&point, 1) > 0) vTaskDelay(pdMS_TO_TICKS(20));
}

/* ------------------------------------------------------------------------ rest */

void port_random(void *out, size_t size) { esp_fill_random(out, size); }
int64_t port_us(void) { return esp_timer_get_time(); }

void board_start(void)
{
    uint32_t flash = 0;
    if (esp_flash_get_physical_size(NULL, &flash) == ESP_OK && flash <= (16u << 20)) model = &MODEL_175;
    printf("BOARD %s, %u MB\n", model->name, (unsigned) (flash >> 20));
    /* Taken before anything else can break the memory into pieces: a game that cannot
     * get this later would run with sound and no picture. */
    strip = heap_caps_malloc(GAME_MAX_W * GAME_LINES * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(strip);
    const gpio_config_t boot = {.pin_bit_mask = BIT64(PIN_BOOT), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&boot);
    power_start();
    storage_start();
    if (model == &MODEL_175) board_card_start();
    panel_start();
    touch_start();
    sound_start();
    chips_rest();
}
