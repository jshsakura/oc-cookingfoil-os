/*
 * Waveshare ESP32-P4-WIFI6-Touch-LCD-7B.
 *
 *   panel  EK79007, 1024x600, two-lane MIPI DSI. The chip sends the picture in PSRAM to the
 *          panel sixty times a second by itself; whoever draws only writes to that memory
 *   touch  GT911 on I2C, up to five fingers
 *   sound  ES8311 and ES7210 on I2S, amplifier enable on GPIO53
 *   keys   BOOT on GPIO35
 *
 * The panel sits upside down in its case, so every picture is written back to front and the
 * touch chip's answer is turned round.
 */
#include "board.h"

#include "app.h"
#include "cell.h"
#include "engine.h"

#include <assert.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/i2s_std.h"
#include "driver/ledc.h"
#include "driver/ppa.h"
#include "driver/uart.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_cache.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_heap_caps.h"
#include "esp_lcd_ek79007.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_touch_gt911.h"
#include "esp_ldo_regulator.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "lvgl.h"
#include "port.h"
#include "port_pad.h"

#define TAG "board"

#define WIDTH 1024
#define HEIGHT 600
#define PIN_SDA 7
#define PIN_SCL 8
#define PIN_LCD_RST 33
#define PIN_LIGHT 32
#define PIN_BOOT 35
#define PIN_PA 53
#define DSI_LDO 3
#define DSI_LDO_MV 2500
#define DSI_LANE_MBPS 1000

#define UI_LINES 40
#define TOUCH_POLL_MS 8
#define FINGERS 5
#define LONG_PRESS_US 700000

static i2c_master_bus_handle_t i2c;
static esp_lcd_panel_handle_t panel;
static esp_lcd_touch_handle_t touch;
static esp_codec_dev_handle_t speaker;
static i2s_chan_handle_t speaker_wire;
static SemaphoreHandle_t panel_lock, touch_lock;
/* What the panel shows, from its own first pixel: our last one. */
static uint16_t *glass;
/* What is drawn on. As it was built it is the glass itself. Held any other way it is a picture of its own, laid out
 * in the same way from its last pixel, and sync_rows() turns what changed onto the glass. */
static uint16_t *seen_on;
static int quarters; /* to the right: how it is held */
static int wide = WIDTH, high = HEIGHT;

/* ----------------------------------------------------------------------- panel */

static _Atomic unsigned refreshes;

static bool on_refresh(esp_lcd_panel_handle_t which, esp_lcd_dpi_panel_event_data_t *event, void *ctx)
{
    (void) which, (void) event, (void) ctx;
    atomic_fetch_add(&refreshes, 1);
    return false;
}

unsigned board_refreshes(void) { return atomic_load(&refreshes); }

/* The place of our pixel (x, y); the pixels to its right lie before it. */
static inline uint16_t *spot(int x, int y) { return seen_on + (high - 1 - y) * wide + (wide - 1 - x); }

/* Part of the rows of a turned picture, from its own first row `from` and column `left`, onto the glass. After one quarter its right side comes
 * to lie on top, after three its left. */
/* The chip turns one part while the next is drawn. Whoever hands over another waits only when so many are on their way. */
enum { ON_THE_WAY = 2 };
static SemaphoreHandle_t turns;
static bool on_turned(ppa_client_handle_t client, ppa_event_data_t *event, void *ctx)
{
    (void) client, (void) event, (void) ctx;
    BaseType_t woken = pdFALSE;
    xSemaphoreGiveFromISR(turns, &woken);
    return woken == pdTRUE;
}
/* Until all that was handed over lies on the glass. */
static void turned(void)
{
    if (!turns) return;
    for (int i = 0; i < ON_THE_WAY; i++) xSemaphoreTake(turns, portMAX_DELAY);
    for (int i = 0; i < ON_THE_WAY; i++) xSemaphoreGive(turns);
}
static int whole(int size, int unit, int most) { return LV_MIN((size + unit - 1) / unit * unit, most); }
static void turn_rows(int from, int h, int left, int w)
{
    /* The chip turns blocks of 64 by 32. With too few pixels left over for the last one it waits for more of them
     * for ever, and we with it, so it gets whole blocks: what lies beside the part is the same picture. */
    h = whole(h, 32, high), w = whole(w, 64, wide);
    from = LV_MIN(from, high - h), left = LV_MIN(left, wide - w);
    static ppa_client_handle_t turner;
    static bool asked;
    if (!asked) {
        const ppa_client_config_t client = {.oper_type = PPA_OPERATION_SRM, .max_pending_trans_num = ON_THE_WAY + 1};
        const ppa_event_callbacks_t told = {.on_trans_done = on_turned};
        asked = true;
        turns = xSemaphoreCreateCounting(ON_THE_WAY, ON_THE_WAY);
        if (!turns || ppa_register_client(&client, &turner) != ESP_OK || ppa_client_register_event_callbacks(turner, &told) != ESP_OK) turner = NULL;
    }
    static const ppa_srm_rotation_angle_t ANGLE[] = {PPA_SRM_ROTATION_ANGLE_0, PPA_SRM_ROTATION_ANGLE_90, PPA_SRM_ROTATION_ANGLE_180, PPA_SRM_ROTATION_ANGLE_270};
    const ppa_srm_oper_config_t job = {
        .in = {.buffer = seen_on, .pic_w = (uint32_t) wide, .pic_h = (uint32_t) high, .block_w = (uint32_t) w, .block_h = (uint32_t) h,
               .block_offset_x = (uint32_t) left, .block_offset_y = (uint32_t) from, .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .out = {.buffer = glass, .buffer_size = WIDTH * HEIGHT * 2, .pic_w = WIDTH, .pic_h = HEIGHT, .block_offset_x = (uint32_t) (quarters == 1 ? from : quarters == 3 ? WIDTH - from - h : WIDTH - left - w),
                .block_offset_y = (uint32_t) (quarters == 1 ? HEIGHT - left - w : quarters == 3 ? left : HEIGHT - from - h), .srm_cm = PPA_SRM_COLOR_MODE_RGB565},
        .rotation_angle = ANGLE[quarters],
        .scale_x = 1,
        .scale_y = 1,
        .mode = PPA_TRANS_MODE_NON_BLOCKING,
    };
    if (turner) {
        xSemaphoreTake(turns, portMAX_DELAY);
        if (ppa_do_scale_rotate_mirror(turner, &job) == ESP_OK) return;
        xSemaphoreGive(turns);
        turned();
    }
    for (int y = from; y < from + h; y++) {
        const uint16_t *at = seen_on + y * wide;
        /* Where its first pixel lies on the glass, and how far on the next one. */
        uint16_t *to = quarters == 1 ? glass + (HEIGHT - 1) * WIDTH + y : quarters == 3 ? glass + (WIDTH - 1 - y) : glass + (HEIGHT - y) * WIDTH - 1;
        const int step = quarters == 1 ? -WIDTH : quarters == 3 ? WIDTH : -1;
        to += left * step;
        for (int i = left; i < left + w; i++, to += step) *to = at[i];
    }
    esp_cache_msync(glass, WIDTH * HEIGHT * 2, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}

/* A turned picture gets what the glass shows, as it lies there: the next one then opens over it. */
static void take_glass(void)
{
    for (int y = 0; y < high; y++) {
        uint16_t *to = seen_on + y * wide;
        const uint16_t *at = quarters == 1 ? glass + (HEIGHT - 1) * WIDTH + y : quarters == 3 ? glass + (WIDTH - 1 - y) : glass + (HEIGHT - y) * WIDTH - 1;
        const int step = quarters == 1 ? -WIDTH : quarters == 3 ? WIDTH : -1;
        for (int i = 0; i < wide; i++, at += step) to[i] = *at;
    }
}

/* Rows `y` to `y + h - 1` go from the cache to the memory the panel is fed from. */
static void sync_part(int x, int y, int w, int h)
{
    if (h <= 0) return;
    if (quarters) return turn_rows(high - y - h, h, wide - x - w, w);
    esp_cache_msync(spot(wide - 1, y + h - 1), (size_t) h * (size_t) wide * 2, ESP_CACHE_MSYNC_FLAG_DIR_C2M | ESP_CACHE_MSYNC_FLAG_UNALIGNED);
}
static void sync_rows(int y, int h) { sync_part(0, y, wide, h); }

static void light_start(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_1,
        .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = PIN_LIGHT,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .timer_sel = LEDC_TIMER_1,
        .flags.output_invert = 1,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static int light_percent = 100;

static void light(int percent)
{
    ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, (uint32_t) (1023 * percent / 100));
    ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
}

void port_brightness(int percent)
{
    if (percent == light_percent) return;
    light_percent = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    light(light_percent);
}

static void panel_start(void)
{
    panel_lock = xSemaphoreCreateMutex();
    light_start();
    static esp_ldo_channel_handle_t power;
    const esp_ldo_channel_config_t ldo = {.chan_id = DSI_LDO, .voltage_mv = DSI_LDO_MV};
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo, &power));

    esp_lcd_dsi_bus_handle_t bus;
    const esp_lcd_dsi_bus_config_t bus_config = {.bus_id = 0, .num_data_lanes = 2, .lane_bit_rate_mbps = DSI_LANE_MBPS};
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&bus_config, &bus));
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_dbi_io_config_t io_config = EK79007_PANEL_IO_DBI_CONFIG();
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(bus, &io_config, &io));
    const esp_lcd_dpi_panel_config_t timing = EK79007_1024_600_PANEL_60HZ_CONFIG_CF(LCD_COLOR_FMT_RGB565);
    ek79007_vendor_config_t vendor = {.mipi_config = {.dsi_bus = bus, .dpi_config = &timing}};
    const esp_lcd_panel_dev_config_t dev = {
        .reset_gpio_num = PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ek79007(io, &dev, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    void *fb = NULL;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(panel, 1, &fb));
    glass = seen_on = fb;
    const esp_lcd_dpi_panel_event_callbacks_t events = {.on_refresh_done = on_refresh};
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_register_event_callbacks(panel, &events, NULL));

    /* Black before the light comes on, so no stale picture flashes at start. */
    memset(glass, 0, WIDTH * HEIGHT * 2);
    sync_rows(0, HEIGHT);
    light(light_percent);
}

/* ------------------------------------------------------------------------ shot */

static uint32_t crc32_of(const uint8_t *data, int size)
{
    uint32_t crc = 0xffffffff;
    for (int i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xedb88320 & (0u - (crc & 1)));
    }
    return ~crc;
}

/* One row as it is seen: its number, a checksum of its bytes, and the bytes in base64,
 * each colour with its high byte first. */
static void print_row(int row)
{
    static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static uint16_t line[WIDTH];
    static char text[WIDTH * 2 * 4 / 3 + 8];
    const uint8_t *data = (const uint8_t *) line;
    const int size = wide * 2;
    for (int x = 0; x < wide; x++) { /* from the glass itself */
        const uint16_t *at = quarters == 0 ? spot(x, row) : quarters == 1 ? glass + x * WIDTH + (WIDTH - 1 - row)
                           : quarters == 2 ? glass + row * WIDTH + x : glass + (HEIGHT - 1 - x) * WIDTH + row;
        line[x] = __builtin_bswap16(*at);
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
    fflush(stdout);
}

void board_shot_print(int row)
{
    if (row >= high) {
        puts("SHOT none");
        return;
    }
    /* Nothing else may write between the rows, and the picture holds still. */
    esp_log_level_set("*", ESP_LOG_NONE);
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    if (row >= 0) {
        print_row(row);
    } else {
        printf("SHOT %d %d\n", wide, high);
        for (int i = 0; i < high; i++) print_row(i);
    }
    xSemaphoreGive(panel_lock);
    puts("SHOT END");
    esp_log_level_set("*", CONFIG_LOG_DEFAULT_LEVEL);
}

/* ------------------------------------------------------------------------ game */

static bool reveal_is_still(void);
static struct {
    int x, y, src_w, src_h, out_w, out_h, zoom;
    bool stale; /* the panel no longer shows the last picture there, so all of it goes out again */
} window;
/* The picture as the panel last got it. Most frames of a game leave most of the screen as
 * it was, and what did not change is not written. */
static uint16_t *shown;
static size_t shown_size;
static uint16_t column[WIDTH];
static uint16_t stretched[WIDTH];
static int present_us;

/* Called with the panel held, after the interface drew over `area`. */
static void game_covered(const lv_area_t *area)
{
    if (window.zoom && area->x1 < window.x + window.out_w && area->x2 >= window.x && area->y1 < window.y + window.out_h &&
        area->y2 >= window.y)
        window.stale = true;
}

void port_game_window(int x, int y, int src_w, int src_h, int zoom)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    window.zoom = 0;
    const int out_w = src_w * zoom / FOIL_ZOOM, out_h = src_h * zoom / FOIL_ZOOM;
    if (zoom >= FOIL_ZOOM && x >= 0 && y >= 0 && x + out_w <= wide && y + out_h <= high) {
        window.x = x;
        window.y = y;
        window.src_w = src_w;
        window.src_h = src_h;
        window.out_w = out_w;
        window.out_h = out_h;
        for (int i = 0; i < out_w; i++) column[i] = (uint16_t) (i * FOIL_ZOOM / zoom);
        const size_t need = (size_t) src_w * (size_t) src_h * 2;
        if (need > shown_size) {
            heap_caps_free(shown);
            shown = heap_caps_malloc(need, MALLOC_CAP_SPIRAM);
            shown_size = shown ? need : 0;
        }
        window.stale = true;
        if (shown) window.zoom = zoom;
    }
    xSemaphoreGive(panel_lock);
}

/* The first place that shows source place `i` or a later one. */
static inline int first_of(int i, int zoom) { return (i * zoom + FOIL_ZOOM - 1) / FOIL_ZOOM; }

void port_game_present(const uint16_t *fb, const foil_rows_t *drawn)
{
    enum { TOGETHER = 32 }; /* rows handed to the panel's memory at once */
    const int64_t began = esp_timer_get_time();
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    /* While its screen still opens the game runs unseen, and is drawn whole after that. */
    if (window.zoom && reveal_is_still()) {
        const int w = window.src_w;
        const foil_rows_t *told = window.stale || window.src_h > FOIL_ROWS_MAX ? NULL : drawn;
        int from = 0, to = 0; /* rows written and not yet handed over */
        for (int r = 0; r < window.src_h; r++) {
            const uint16_t *new = fb + (size_t) r * w;
            uint16_t *old = shown + (size_t) r * w;
            int left = 0, right = w;
            if (!window.stale) {
                if (told) {
                    left = told->from[r], right = told->to[r];
                    if (left >= right) continue;
                }
                if (memcmp(old + left, new + left, (size_t) (right - left) * 2) == 0) continue;
                while (old[left] == new[left]) left++;
                while (old[right - 1] == new[right - 1]) right--;
            }
            memcpy(old + left, new + left, (size_t) (right - left) * 2);
            const int x0 = first_of(left, window.zoom);
            int x1 = first_of(right, window.zoom), y1 = first_of(r + 1, window.zoom);
            if (x1 > window.out_w) x1 = window.out_w;
            if (y1 > window.out_h) y1 = window.out_h;
            const int y0 = first_of(r, window.zoom), n = x1 - x0;
            if (n <= 0 || y1 <= y0) continue;
            for (int i = 0; i < n; i++) stretched[n - 1 - i] = new[column[x0 + i]];
            for (int y = y0; y < y1; y++) memcpy(spot(window.x + x1 - 1, window.y + y), stretched, (size_t) n * 2);
            if (y0 > to || to - from >= TOGETHER) {
                sync_rows(window.y + from, to - from);
                from = y0;
            }
            to = y1;
        }
        sync_rows(window.y + from, to - from);
        window.stale = false;
    }
    xSemaphoreGive(panel_lock);
    present_us = (int) (esp_timer_get_time() - began);
}

int board_present_us(void) { return present_us; }

/* ----------------------------------------------------------------------- touch */

static struct {
    bool on;
    int count;
    port_point_t at[FINGERS];
} fake;
static port_point_t seen[FINGERS];
static int seen_count;
/* A tap is over sooner than a large picture is drawn, and the chip says "nobody" now and then in the
 * middle of a press: a finger stays for at least so long, and is gone only when it has been for a while. */
enum { STAYS_US = 90000, GONE_US = 30000 };
/* The last presses as the chip told them, for the serial line. */
static struct {
    int16_t raw_x, raw_y, x, y;
    int ms;
} presses[8];
static unsigned press_count;
/* A second finger came down elsewhere while the first was still held for show: whoever asks next is told
 * "nobody" once, or two taps would look like one that jumped. */
static bool owes_release;
static int64_t came;
enum { ELSEWHERE = 48 };
static bool is_elsewhere(port_point_t a, port_point_t b) { return abs(a.x - b.x) > ELSEWHERE || abs(a.y - b.y) > ELSEWHERE; }
static _Atomic int trim_x = 1000, trim_dx, trim_y = 1000, trim_dy;

void port_touch_trim(const int trim[4])
{
    trim_x = trim[0];
    trim_dx = trim[1];
    trim_y = trim[2];
    trim_dy = trim[3];
}

static int16_t trimmed(int v, int stretch, int shift, int size)
{
    v = v * stretch / 1000 + shift;
    return (int16_t) (v < 0 ? 0 : v >= size ? size - 1 : v);
}

/* One task reads the chip; everyone else, the game loop above all, looks at the result. */
static void cell_tick(void);
static void touch_task(void *unused)
{
    (void) unused;
    int64_t left = 0;
    bool gap = false;
    for (;;) {
        esp_lcd_touch_point_data_t data[FINGERS];
        uint8_t n = 0;
        /* A read that fails says nothing about the fingers, so what was seen stays. */
        if (esp_lcd_touch_read_data(touch) == ESP_OK) {
            if (esp_lcd_touch_get_data(touch, data, &n, FINGERS) != ESP_OK) n = 0;
            xSemaphoreTake(touch_lock, portMAX_DELAY);
            const port_point_t was = seen[0];
            for (int i = 0; i < n; i++)
                seen[i] = (port_point_t){trimmed(data[i].x, trim_x, trim_dx, WIDTH), trimmed(data[i].y, trim_y, trim_dy, HEIGHT)};
            const int64_t at = esp_timer_get_time();
            const bool is_other = n && seen_count && gap && is_elsewhere(was, seen[0]);
            owes_release |= is_other;
            gap = !n;
            if (n && (!seen_count || is_other)) {
                came = at;
                presses[press_count++ % 8] = (typeof(presses[0])){(int16_t) data[0].x, (int16_t) data[0].y, seen[0].x, seen[0].y, 0};
            }
            if (n) left = at;
            else if (seen_count) presses[(press_count - 1) % 8].ms = (int) ((left - came) / 1000);
            if (n || (!owes_release && at - left > GONE_US && at - came > STAYS_US)) seen_count = n;
            if (n) fake.on = false;
            xSemaphoreGive(touch_lock);
        }
        cell_tick();
        vTaskDelay(pdMS_TO_TICKS(TOUCH_POLL_MS));
    }
}

static void touch_start(void)
{
    touch_lock = xSemaphoreCreateMutex();
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_config = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
    io_config.scl_speed_hz = 400000;
    /* The chip answers at one of two places, depending on how a wire stood when it started. */
    if (i2c_master_probe(i2c, io_config.dev_addr, 100) != ESP_OK) io_config.dev_addr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
    const esp_lcd_touch_config_t config = {
        .x_max = WIDTH,
        .y_max = HEIGHT,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .flags = {.mirror_x = 1, .mirror_y = 1},
    };
    if (esp_lcd_new_panel_io_i2c(i2c, &io_config, &io) != ESP_OK || esp_lcd_touch_new_i2c_gt911(io, &config, &touch) != ESP_OK) {
        ESP_LOGE(TAG, "touch chip did not answer");
        touch = NULL;
        return;
    }
    xTaskCreatePinnedToCore(touch_task, "touch", 4096, NULL, 6, NULL, 0);
}

void board_touch_print(void)
{
    for (unsigned i = press_count > 8 ? press_count - 8 : 0; i < press_count; i++)
        printf("PRESS %u raw=%d,%d at=%d,%d ms=%d\n", i, presses[i % 8].raw_x, presses[i % 8].raw_y, presses[i % 8].x, presses[i % 8].y, presses[i % 8].ms);
}

void board_fake_hand(const port_point_t *points, int count)
{
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    fake.on = true;
    fake.count = count < 0 ? 0 : count > FINGERS ? FINGERS : count;
    memcpy(fake.at, points, (size_t) fake.count * sizeof *points);
    xSemaphoreGive(touch_lock);
}
void board_fake_touch(int x, int y, bool down) { board_fake_hand(&(port_point_t){(int16_t) x, (int16_t) y}, down); }

int port_touch(port_point_t *points, int max)
{
    int n = 0;
    xSemaphoreTake(touch_lock, portMAX_DELAY);
    if (fake.on) {
        for (; n < fake.count && n < max; n++) points[n] = fake.at[n];
    } else if (owes_release) {
        owes_release = false;
        came = esp_timer_get_time();
    } else {
        for (; n < seen_count && n < max; n++) {
            const int16_t x = seen[n].x, y = seen[n].y;
            points[n] = quarters == 0 ? seen[n] : quarters == 1 ? (port_point_t){(int16_t) (HEIGHT - 1 - y), x}
                      : quarters == 2 ? (port_point_t){(int16_t) (WIDTH - 1 - x), (int16_t) (HEIGHT - 1 - y)} : (port_point_t){y, (int16_t) (WIDTH - 1 - x)};
        }
    }
    xSemaphoreGive(touch_lock);
    return n;
}

/* The pictures of this board are quick enough to see every tap. */
unsigned port_touch_came(port_point_t *at) { *at = (port_point_t) {-1, -1}; return 0; }

/* ------------------------------------------------------------------- interface */

/* rust/tablet/src/reveal.rs */
typedef void paint_t(void *ctx, int x, int y, int w, int h);
size_t foil_reveal_size(void);
void foil_reveal_begin(void *reveal, const port_box_t *from, const port_box_t *to, bool closing);
bool foil_reveal_step(void *reveal, uint32_t ms, paint_t *paint, void *ctx);
void foil_reveal_open(const void *reveal, int x1, int y1, int x2, int y2, paint_t *paint, void *ctx);

/* One screen opening over another: LVGL draws into `next`, laid out like the glass, and the glass gets it bit by bit. */
static struct {
    enum { STILL, DRAWING, OPENING } state;
    void *shape;
    uint16_t *next;
    int64_t began;
    int steps, worst_us;
} reveal;

static bool reveal_is_still(void) { return reveal.state == STILL; }

/* With the panel held. */
static void uncover(void *ctx, int x, int y, int w, int h)
{
    (void) ctx;
    for (int row = y; row < y + h; row++) {
        uint16_t *to = spot(x + w - 1, row);
        memcpy(to, reveal.next + (to - seen_on), (size_t) w * 2);
    }
}

static bool open_further(uint32_t ms)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    const bool more = foil_reveal_step(reveal.shape, ms, uncover, NULL);
    sync_rows(0, high);
    window.stale = true;
    xSemaphoreGive(panel_lock);
    return more;
}

/* The other core's share of a picture: one helper for who calls from the first core, the interface, and one for who
 * calls from the second, a game. Both may at once. */
typedef struct {
    TaskHandle_t task, asked;
    void (*work)(void *);
    void *ctx;
} helper_t;

static void help(void *ctx)
{
    helper_t *h = ctx;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        h->work(h->ctx);
        xTaskNotifyGive(h->asked);
    }
}

void port_both(void (*work)(void *), void *ctx)
{
    static helper_t helpers[2];
    const int core = xPortGetCoreID();
    helper_t *h = &helpers[core];
    /* That of a game goes before the interface, which has little to do meanwhile. */
    /* Its stack is in the far memory: the near one has to hold the network's, and a game is open for long. */
    if (!h->task && core) xTaskCreatePinnedToCoreWithCaps(help, "draw", 8192, h, 10, &h->task, !core, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    else if (!h->task) xTaskCreatePinnedToCore(help, "draw", 10240, h, uxTaskPriorityGet(NULL), &h->task, !core);
    if (!h->task) return work(ctx);
    h->asked = xTaskGetCurrentTaskHandle();
    h->work = work;
    h->ctx = ctx;
    xTaskNotifyGive(h->task);
    work(ctx);
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
}
void port_both_done(void) {}

static struct { int64_t began; int frames, all_us, worst_us; } live;

bool port_revealing(void) { return reveal.state != STILL; }

uint16_t *port_glass_hold(int x, int y)
{
    live.began = esp_timer_get_time();
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    return spot(x, y);
}

void port_glass_free(int y, int h)
{
    sync_rows(y, h);
    window.stale = true;
    xSemaphoreGive(panel_lock);
    if (h < 200) return; /* only whole pictures are counted */
    const int took = (int) (esp_timer_get_time() - live.began);
    live.frames++;
    live.all_us += took;
    if (took > live.worst_us) live.worst_us = took;
}

bool port_glass_shift(int x, int y, int w, int h, int by)
{
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    const bool free_now = reveal.state == STILL;
    if (free_now) {
        const int rows = h - abs(by);
        for (int i = 0; i < rows; i++) {
            const int to = by > 0 ? y + h - 1 - i : y + i;
            memcpy(spot(x + w - 1, to), spot(x + w - 1, to - by), (size_t) w * 2);
        }
        sync_rows(by > 0 ? y + by : y, rows);
    }
    xSemaphoreGive(panel_lock);
    return free_now;
}

/* How long the pictures drawn on the glass itself took since it was asked last. */
void board_live_stat(int *frames, int *mean_us, int *worst_us)
{
    *frames = live.frames, *mean_us = live.frames ? live.all_us / live.frames : 0, *worst_us = live.worst_us;
    live.frames = live.all_us = live.worst_us = 0;
}

void port_reveal(const port_box_t *from, const port_box_t *to, bool closing)
{
    if (reveal.state != STILL) open_further(UINT32_MAX);
    reveal.state = STILL;
    if (!reveal.next) reveal.next = heap_caps_malloc(WIDTH * HEIGHT * 2, MALLOC_CAP_SPIRAM);
    if (!reveal.shape) reveal.shape = heap_caps_calloc(1, foil_reveal_size(), MALLOC_CAP_SPIRAM);
    if (!reveal.next || !reveal.shape) return;
    foil_reveal_begin(reveal.shape, from, to, closing);
    reveal.state = DRAWING;
    reveal.began = esp_timer_get_time();
    reveal.steps = reveal.worst_us = 0;
}


void port_turn(int to)
{
    static uint16_t *own;
    if (to == quarters) return;
    if (to && !own) own = heap_caps_aligned_calloc(128, 1, WIDTH * HEIGHT * 2, MALLOC_CAP_SPIRAM);
    if (to && !own) return;
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    turned();
    quarters = to;
    wide = to & 1 ? HEIGHT : WIDTH;
    high = to & 1 ? WIDTH : HEIGHT;
    seen_on = to ? own : glass;
    window.zoom = 0;
    reveal.state = STILL;
    if (to) take_glass();
    xSemaphoreGive(panel_lock);
    lv_display_set_resolution(lv_display_get_default(), wide, high);
}

bool board_reveal(void)
{
    if (reveal.state == STILL) return false;
    const int64_t now = esp_timer_get_time();
    if (reveal.state == DRAWING && now - reveal.began < 1000000) return true;
    if (!open_further(reveal.state == DRAWING ? UINT32_MAX : (uint32_t) ((now - reveal.began) / 1000))) reveal.state = STILL;
    const int took = (int) (esp_timer_get_time() - now);
    reveal.steps++;
    if (took > reveal.worst_us) reveal.worst_us = took;
    return true;
}

void board_reveal_stat(int *steps, int *worst_us) { *steps = reveal.steps, *worst_us = reveal.worst_us; }

static int64_t flush_us; /* of the picture being drawn, the part spent handing it to the panel */

/* What LVGL drew comes to lie on the panel turned about: both cores take its rows by turns. */
typedef struct {
    const uint16_t *from;
    uint16_t *to;
    int w, h;
    atomic_int next;
} strip_t;

static void strip_rows(void *ctx)
{
    strip_t *s = ctx;
    for (int y; (y = atomic_fetch_add(&s->next, 1)) < s->h;) {
        const uint16_t *from = s->from + (y + 1) * s->w;
        uint16_t *to = s->to - y * wide;
        int n = s->w;
        if (n && ((uintptr_t) to & 2)) *to++ = *--from, n--;
        for (; n >= 2; n -= 2, to += 2) {
            from -= 2;
            *(uint32_t *) to = (uint32_t) from[0] << 16 | from[1];
        }
        if (n) *to = *--from;
    }
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    const int64_t began = esp_timer_get_time();
    const int w = lv_area_get_width(area), h = lv_area_get_height(area);
    xSemaphoreTake(panel_lock, portMAX_DELAY);
    strip_t strip = {.from = (const uint16_t *) pixels, .to = (reveal.state == STILL ? seen_on : reveal.next) + (spot(area->x2, area->y1) - seen_on), .w = w, .h = h};
    if (w * h < 4000) strip_rows(&strip);
    else port_both(strip_rows, &strip);
    if (reveal.state == OPENING) foil_reveal_open(reveal.shape, area->x1, area->y1, area->x2, area->y2, uncover, NULL);
    sync_part(area->x1, area->y1, w, h);
    game_covered(area);
    xSemaphoreGive(panel_lock);
    flush_us += esp_timer_get_time() - began;
    lv_display_flush_ready(display);
}

static void read_pointer(lv_indev_t *indev, lv_indev_data_t *data)
{
    static port_point_t last;
    port_point_t p;
    (void) indev;
    if (port_touch(&p, 1) > 0) {
        last = p;
        data->state = LV_INDEV_STATE_PRESSED;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
    }
    data->point.x = last.x;
    data->point.y = last.y;
}

/* How long the interface took to draw its last picture, and the longest so far. */
static int render_ms, render_worst_ms, flush_ms;
static int64_t render_began;

static void on_render(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) {
        render_began = esp_timer_get_time();
        flush_us = 0;
        return;
    }
    if (reveal.state == DRAWING) reveal.state = OPENING, reveal.began = esp_timer_get_time();
    render_ms = (int) ((esp_timer_get_time() - render_began) / 1000);
    flush_ms = (int) (flush_us / 1000);
    if (render_ms > render_worst_ms) render_worst_ms = render_ms;
}

int board_flush_ms(void) { return flush_ms; }

int board_render_ms(bool worst)
{
    const int ms = worst ? render_worst_ms : render_ms;
    if (worst) render_worst_ms = 0;
    return ms;
}

void board_display(void)
{
    /* Drawn in the near memory, which is far faster than drawing on the glass's own. */
    static uint8_t buffer[WIDTH * UI_LINES * 2] __attribute__((aligned(64))); /* set aside at link time: the radio's driver starts first */
    lv_display_t *display = lv_display_create(WIDTH, HEIGHT);
    lv_display_set_buffers(display, buffer, NULL, sizeof buffer, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    lv_display_add_event_cb(display, on_render, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(display, on_render, LV_EVENT_RENDER_READY, NULL);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_pointer);
}

/* ----------------------------------------------------------------------- sound */

#define SOUND_PINS {.mclk = 13, .bclk = 12, .ws = 10, .dout = 9, .din = 11}

static void sound_start(void)
{
    i2s_chan_handle_t tx = NULL;
    i2s_chan_config_t channel = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    channel.auto_clear = true;
    /* As on the round board: short pieces, 30 ms of them. */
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
    speaker = dev.codec_if ? esp_codec_dev_new(&dev) : NULL;
    if (!speaker) ESP_LOGE(TAG, "sound chip did not answer");
}

bool port_audio_open(void) { return port_audio_open_at(32000); }

bool port_audio_open_at(int rate)
{
    esp_codec_dev_sample_info_t format = {.bits_per_sample = 16, .channel = 2, .sample_rate = (uint32_t) rate};
    if (!speaker || esp_codec_dev_open(speaker, &format) != ESP_CODEC_DEV_OK) return false;
    esp_codec_dev_set_out_vol(speaker, 70);
    return true;
}

void port_audio_write(const int16_t *stereo, int frames) { esp_codec_dev_write(speaker, (void *) stereo, frames * 4); }

void port_audio_close(void)
{
    if (speaker) esp_codec_dev_close(speaker);
}

/* The microphones share the speaker's wires, as on the round board: they are heard through
 * the second I2S unit, which takes the wires only while listening. */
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
        for (int i = 0; i < n; i++) mono[have + i] = (int16_t) ((both[i * 2] + both[i * 2 + 1]) / 2);
        have += n;
    }
    return have;
}

/* ------------------------------------------------------------- keys and power */

static bool boot_down(void) { return gpio_get_level(PIN_BOOT) == 0; }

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
    return BOARD_KEY_NONE;
}

/* The battery's line comes in at GPIO20 through 200K over 100K: a third of what it is. */
enum { CELL_LINE = ADC_CHANNEL_4, CELL_LOOKS = 50 };
static adc_oneshot_unit_handle_t cell_unit;
static adc_cali_handle_t cell_cali;
static foil_cell_t cell;

static void cell_start(void)
{
    const adc_oneshot_unit_init_cfg_t with = {.unit_id = ADC_UNIT_1};
        if (adc_oneshot_new_unit(&with, &cell_unit) != ESP_OK) return;
    const adc_oneshot_chan_cfg_t line = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    adc_oneshot_config_channel(cell_unit, CELL_LINE, &line);
    const adc_cali_curve_fitting_config_t curve = {.unit_id = ADC_UNIT_1, .chan = CELL_LINE, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if (adc_cali_create_scheme_curve_fitting(&curve, &cell_cali) != ESP_OK) cell_cali = NULL;
}

static int cell_mv(void)
{
    enum { PARTS = 3 };
    int raw = 0, mv = 0;
    if (!cell_unit || adc_oneshot_read(cell_unit, CELL_LINE, &raw) != ESP_OK) return -1;
    if (!cell_cali || adc_cali_raw_to_voltage(cell_cali, raw, &mv) != ESP_OK) mv = raw * 3300 / 4095;
    return mv * PARTS;
}

/* Called every few milliseconds by the task of the touch chip, which has nothing else to do between two reads:
 * a look is fifty readings in a row, and then none for a few seconds. */
static void cell_tick(void)
{
    static int sum, low, high, count;
    static int64_t next_at;
    if (esp_timer_get_time() < next_at) return;
    const int mv = cell_mv();
    if (mv < 0) {
        next_at = esp_timer_get_time() + 1000000;
        return;
    }
    if (!count) sum = 0, low = high = mv;
    sum += mv;
    if (mv < low) low = mv;
    if (mv > high) high = mv;
    if (++count < CELL_LOOKS) return;
    foil_cell_saw(&cell, low, sum / count, high);
    count = 0;
    next_at = esp_timer_get_time() + 5000000;
}

void board_battery_mv(int *least, int *mean, int *most)
{
    *least = *mean = *most = -1;
    int sum = 0, low = INT32_MAX, high = 0;
    for (int i = 0; i < CELL_LOOKS; i++) {
        const int mv = cell_mv();
        if (mv < 0) return;
        sum += mv;
        if (mv < low) low = mv;
        if (mv > high) high = mv;
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    *least = low, *mean = sum / CELL_LOOKS, *most = high;
}

/* Nothing on the board tells whether there is a battery: core/cell.h guesses, unless the owner said that there is one. */
int port_battery(bool *charging)
{
    const bool there = cell.mv && (cell.there || foil_settings.charge == FOIL_CHARGE_SHOWN);
    if (charging) *charging = there && foil_cell_charging(&cell);
    return there ? foil_cell_percent(cell.mv) : -1;
}
uint32_t port_charge_code(void) { return 0; }
port_charge_t port_charge(void)
{
    bool charging = false;
    return port_battery(&charging) >= 0 && charging ? PORT_CHARGE_GOING : PORT_CHARGE_NONE;
}
bool port_external_power(void) { return true; }

static int64_t wake_at;
void port_wake_at(int64_t us) { wake_at = us; }

/* The light goes out and the chip idles: it runs from a cable, and the radio's chip and
 * the panel's picture would both have to be started again after a real sleep. */
void port_sleep(void)
{
    port_point_t point;
    light(0);
    while (boot_down() || port_touch(&point, 1) > 0) vTaskDelay(pdMS_TO_TICKS(20));
    while (!boot_down() && port_touch(&point, 1) == 0 && !port_pad_held() && !(wake_at && port_us() >= wake_at)) {
        foil_asleep_tick();
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    light(light_percent);
    /* What woke the screen should not also press what is under it. */
    while (boot_down() || port_touch(&point, 1) > 0) vTaskDelay(pdMS_TO_TICKS(20));
}

/* The board cannot cut its own power, so off is a sleep with the light out. */
void port_power_off(void) { port_sleep(); }
void port_restart(void) { esp_restart(); }
bool port_fell(char *out, size_t size) { (void) out, (void) size; return false; }

/* ------------------------------------------------------------------------ rest */

static atomic_llong clock_came;
void port_clock_set(int64_t seconds)
{
    const struct timeval now = {.tv_sec = (time_t) seconds};
    settimeofday(&now, NULL);
    atomic_store(&clock_came, esp_timer_get_time());
}
void port_clock_ask(void) { esp_sntp_restart(); }
int64_t port_clock_came(void) { return atomic_load(&clock_came); }

/* Every address that answers on the board's I2C bus. */
void board_i2c_scan(void)
{
    printf("I2C");
    for (uint8_t at = 0x08; at < 0x78; at++)
        if (i2c_master_probe(i2c, at, 50) == ESP_OK) printf(" %02x", at);
    puts(" end");
}

void port_random(void *out, size_t size) { esp_fill_random(out, size); }
int64_t port_us(void) { return esp_timer_get_time(); }

void board_start(void)
{
    setenv("TZ", "KST-9", 1);
    tzset();
    const gpio_config_t boot = {.pin_bit_mask = BIT64(PIN_BOOT), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    gpio_config(&boot);
    const i2c_master_bus_config_t bus = {
        .i2c_port = 0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &i2c));
    panel_start();
    cell_start();
    touch_start();
    sound_start();
}
