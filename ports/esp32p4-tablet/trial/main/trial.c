/*
 * Panel, touch, sound, microphone and SD card of the tablet, one after the other, through
 * the very code the firmware uses. Runs from memory and writes nowhere.
 */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "port.h"

enum { W = 240, H = 160, ZOOM = 75, RATE = 32000 };

/* Red top left, green top right, blue bottom left, white bottom right, and a bar that moves:
 * whoever looks can tell which way up the picture is and whether it tears. */
static void paint(uint16_t *fb, int bar)
{
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            uint16_t c = (x / 8 + y / 8) & 1 ? 0x2104 : 0x4208;
            if (x < 48 && y < 32) c = 0xf800;
            if (x >= W - 48 && y < 32) c = 0x07e0;
            if (x < 48 && y >= H - 32) c = 0x001f;
            if (x >= W - 48 && y >= H - 32) c = 0xffff;
            if (x >= bar && x < bar + 6) c = 0xffe0;
            fb[y * W + x] = c;
        }
    }
}

static void picture(void)
{
    uint16_t *fb = heap_caps_malloc_prefer(W * H * 2, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_SPIRAM);
    if (!fb) {
        puts("TRIAL picture no room");
        return;
    }
    port_game_window((1024 - W * ZOOM / FOIL_ZOOM) / 2, (600 - H * ZOOM / FOIL_ZOOM) / 2, W, H, ZOOM);
    paint(fb, 0);
    port_game_present(fb);
    printf("TRIAL present whole_us=%d\n", board_present_us());
    const unsigned first = board_refreshes();
    const int64_t began = esp_timer_get_time();
    int64_t spent = 0;
    int worst = 0;
    for (int i = 0; i < 120; i++) {
        paint(fb, i * 2 % W);
        port_game_present(fb);
        spent += board_present_us();
        if (board_present_us() > worst) worst = board_present_us();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    const int64_t took = esp_timer_get_time() - began;
    printf("TRIAL moving mean_us=%d worst_us=%d panel_hz=%.1f\n", (int) (spent / 120), worst, (board_refreshes() - first) * 1e6 / took);
    free(fb);
}

static void sound(void)
{
    static int16_t piece[320 * 2];
    if (!port_audio_open()) {
        puts("TRIAL sound none");
        return;
    }
    const int64_t began = esp_timer_get_time();
    for (int at = 0; at < RATE; at += 320) {
        /* Left lower, right higher, for one second, softly. */
        for (int i = 0; i < 320; i++) {
            piece[i * 2] = (int16_t) (6000 * sinf((float) (at + i) * 2 * (float) M_PI * 440 / RATE));
            piece[i * 2 + 1] = (int16_t) (6000 * sinf((float) (at + i) * 2 * (float) M_PI * 660 / RATE));
        }
        port_audio_write(piece, 320);
    }
    printf("TRIAL sound second_took_ms=%d\n", (int) ((esp_timer_get_time() - began) / 1000));
    port_audio_close();
}

static void listen(void)
{
    static int16_t heard[1600];
    if (!port_mic_open()) {
        puts("TRIAL mic none");
        return;
    }
    port_mic_read(heard, 1600);
    int low = 0, high = 0, got = 0;
    for (int k = 0; k < 5; k++) {
        const int n = port_mic_read(heard, 1600);
        got += n;
        for (int i = 0; i < n; i++) {
            if (heard[i] < low) low = heard[i];
            if (heard[i] > high) high = heard[i];
        }
    }
    printf("TRIAL mic frames=%d low=%d high=%d\n", got, low, high);
    port_mic_close();
}

static void card(void)
{
    const bool in = store_card_mount();
    printf("TRIAL card mounted=%d\n", in);
    store_card_print();
    DIR *d = in ? opendir("/sd") : NULL;
    int n = 0;
    for (struct dirent *e; d && (e = readdir(d)) != NULL; n++) (void) e;
    if (d) closedir(d);
    /* Only how many: what the files are called is their owner's business. */
    printf("TRIAL card entries=%d\n", n);
}

void app_main(void)
{
    board_start();
    printf("TRIAL start ram=%u psram=%u\n", (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    board_i2c_scan();
    picture();
    sound();
    listen();
    card();
    puts("TRIAL touch: corners now");
    port_point_t last = {-1, -1}, p[5];
    for (const int64_t end = esp_timer_get_time() + CONFIG_TRIAL_TOUCH_SECONDS * 1000000LL; esp_timer_get_time() < end;) {
        const int n = port_touch(p, 5);
        if (n && (abs(p[0].x - last.x) > 15 || abs(p[0].y - last.y) > 15)) {
            last = p[0];
            printf("TRIAL touch fingers=%d x=%d y=%d\n", n, last.x, last.y);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    puts("TRIAL end");
}
