/*
 * The browser build: the whole system on a web page, from the same source as the device.
 * The page draws the screen, passes fingers and the two side keys in, and plays the sound.
 */
#include <emscripten.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "lvgl.h"
#include "port.h"

#define SIDE 466
#define MOST_FINGERS 5
#define SOUND_FRAMES 8192 /* a power of two: about a quarter of a second */

static uint16_t frame[SIDE * SIDE];
static uint8_t canvas[SIDE * SIDE * 4];
static pthread_mutex_t finger_lock = PTHREAD_MUTEX_INITIALIZER;
static port_point_t fingers[MOST_FINGERS];
static int finger_count;
static bool dark, waking;
static int16_t sound[SOUND_FRAMES * 2];
static volatile unsigned sound_in, sound_out;
static int64_t speaker_empty_at;
static struct {
    int x, y, w, h, zoom;
} window;

const char *port_data_dir(void) { return "/data"; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 22u << 20; *free_bytes = 18u << 20; }
uint32_t port_update_size(void) { return 0; } /* a PC and a page have nothing to update */
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent)) { (void) path, (void) sum, (void) progress; return false; }
bool port_update_go(void) { return false; }
void port_update_good(void) {}
const uint8_t *port_asset(const char *name, size_t *size)
{
    char path[200];
    snprintf(path, sizeof path, "/assets/%s", name);
    /* The world font is asked for at every letter; it is read once, as if it lay in flash. */
    static uint8_t *world;
    static size_t world_size;
    if (strcmp(name, "world.ink")) return foil_read_file(path, 4u << 20, size);
    if (!world) world = foil_read_file(path, 4u << 20, &world_size);
    *size = world_size;
    return world;
}

void port_touch_trim(const int trim[4]) { (void) trim; }

int port_touch(port_point_t *points, int max)
{
    pthread_mutex_lock(&finger_lock);
    const int n = dark || waking ? 0 : finger_count < max ? finger_count : max;
    memcpy(points, fingers, (size_t) n * sizeof points[0]);
    pthread_mutex_unlock(&finger_lock);
    return n;
}

void port_game_window(int x, int y, int src_w, int src_h, int zoom)
{
    window.x = x, window.y = y, window.w = src_w, window.h = src_h, window.zoom = zoom;
}

void port_game_present(const uint16_t *fb)
{
    if (!window.zoom) return;
    const int w = window.w * window.zoom / FOIL_ZOOM, h = window.h * window.zoom / FOIL_ZOOM;
    for (int y = 0; y < h; y++) {
        if (window.y + y < 0 || window.y + y >= SIDE) continue;
        const uint16_t *src = fb + (y * FOIL_ZOOM / window.zoom) * window.w;
        uint16_t *dst = frame + (window.y + y) * SIDE + window.x;
        for (int x = 0; x < w; x++) {
            if (window.x + x >= 0 && window.x + x < SIDE) dst[x] = src[x * FOIL_ZOOM / window.zoom];
        }
    }
}

/* The game is paced as if by a speaker that plays at exactly 32 kHz; the page takes the
 * same sound from a ring whenever its own speaker asks. */
bool port_audio_open(void) { speaker_empty_at = 0; return true; }
void port_audio_write(const int16_t *stereo, int frames)
{
    for (int i = 0; i < frames; i++) {
        const unsigned at = sound_in++ % SOUND_FRAMES;
        sound[at * 2] = stereo[i * 2];
        sound[at * 2 + 1] = stereo[i * 2 + 1];
    }
    const int64_t now = port_us();
    if (speaker_empty_at < now) speaker_empty_at = now;
    speaker_empty_at += frames * 1000000LL / FOIL_RATE;
    if (speaker_empty_at - now > 50000) usleep((useconds_t) (speaker_empty_at - now - 50000));
}
void port_audio_close(void) {}
bool port_mic_open(void) { return false; }
int port_mic_read(int16_t *mono, int frames) { (void) mono, (void) frames; return 0; }
void port_mic_close(void) {}

/* Called by the page's speaker: copies out what it can and says how many frames that was. */
EMSCRIPTEN_KEEPALIVE int web_sound(int16_t *out, int frames)
{
    unsigned waiting = sound_in - sound_out;
    if (waiting > SOUND_FRAMES) sound_out = sound_in - SOUND_FRAMES, waiting = SOUND_FRAMES;
    const int n = (int) waiting < frames ? (int) waiting : frames;
    for (int i = 0; i < n; i++) {
        const unsigned at = sound_out++ % SOUND_FRAMES;
        out[i * 2] = sound[at * 2];
        out[i * 2 + 1] = sound[at * 2 + 1];
    }
    return n;
}

int port_battery(bool *charging) { *charging = false; return 82; }
bool port_external_power(void) { return true; }
void port_clock_set(int64_t seconds) { (void) seconds; }
/* A page is as bright as the person's own screen: the device's dimming stays on the device. */
void port_brightness(int percent) { (void) percent; }
/* A page cannot stop and wait, so the screen only goes dark until the next touch or key. */
static int64_t wake_at;
void port_sleep(void) { dark = true; }
void port_wake_at(int64_t us) { wake_at = us; }
void port_power_off(void) { dark = true; }
bool port_fell(char *out, size_t size) { (void) out, (void) size; return false; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }

int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static uint32_t tick(void) { return (uint32_t) (port_us() / 1000); }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px) { (void) a, (void) px; lv_display_flush_ready(d); }

static void read_finger(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void) indev;
    pthread_mutex_lock(&finger_lock);
    const bool down = finger_count > 0 && !dark && !waking;
    if (finger_count > 0) data->point.x = fingers[0].x, data->point.y = fingers[0].y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    pthread_mutex_unlock(&finger_lock);
}

/* The page's fingers, as x and y pairs in screen pixels. */
EMSCRIPTEN_KEEPALIVE void web_fingers(int count, const int16_t *xy)
{
    pthread_mutex_lock(&finger_lock);
    if (count > MOST_FINGERS) count = MOST_FINGERS;
    for (int i = 0; i < count; i++) fingers[i] = (port_point_t){xy[i * 2], xy[i * 2 + 1]};
    /* The touch that lights the screen again presses nothing. */
    if (dark && count > 0) dark = false, waking = true;
    if (count == 0) waking = false;
    finger_count = count;
    pthread_mutex_unlock(&finger_lock);
    lv_display_trigger_activity(NULL);
}

/* The side keys: 0 is the lower one (home), 1 the upper one (power). */
EMSCRIPTEN_KEEPALIVE void web_key(int key, int long_press)
{
    if (dark) {
        dark = false;
        return;
    }
    foil_ui_key(key ? FOIL_KEY_POWER : FOIL_KEY_HOME, long_press != 0);
}

EMSCRIPTEN_KEEPALIVE void web_pad(int buttons) { foil_play_keys((uint32_t) buttons); }
EMSCRIPTEN_KEEPALIVE const char *web_screen(void) { return foil_ui_screen(); }

static void step(void)
{
    lv_timer_handler();
    foil_ui_tick();
    if (dark && wake_at && port_us() >= wake_at) dark = false;
    for (int i = 0; i < SIDE * SIDE; i++) {
        const uint16_t p = dark ? 0 : frame[i];
        canvas[i * 4] = (uint8_t) ((p >> 11) * 255 / 31);
        canvas[i * 4 + 1] = (uint8_t) (((p >> 5) & 63) * 255 / 63);
        canvas[i * 4 + 2] = (uint8_t) ((p & 31) * 255 / 31);
        canvas[i * 4 + 3] = 255;
    }
    EM_ASM({ Module.show($0, $1); }, canvas, SIDE);
}

int main(void)
{
    static const char *const folders[] = {"/data", "/data/games", "/data/saves", "/data/config"};
    for (int i = 0; i < 4; i++) mkdir(folders[i], 0700);
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *display = lv_display_create(SIDE, SIDE);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, frame, NULL, sizeof frame, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_finger);
    foil_ui_start();
    emscripten_set_main_loop(step, 0, 1);
    return 0;
}
