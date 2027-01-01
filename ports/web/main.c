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
#include "come.h"
#include "lvgl.h"
#include "port.h"
#include "port_net.h"
#include "port_pad.h"

/* The round device, or with the argument "tablet" the wide one: the page asks for either. */
#define SIDE 466
#define WIDE_W 1024
#define WIDE_H 600
#define MOST_FINGERS 5
#define SOUND_FRAMES 8192 /* a power of two: about a quarter of a second */

static int W = SIDE, H = SIDE;
static uint16_t frame[WIDE_W * WIDE_H];
static uint8_t canvas[WIDE_W * WIDE_H * 4];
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
/* A browser has the pads of its machine itself: web_pad(). */
/* A browser has no radio of its own to lend: the page is there all the same, and nobody is ever found. */
static port_pad_state_t pad_state = PORT_PAD_WAITING;
port_pad_state_t port_pad_state(void) { return pad_state; }
void port_pad_power(bool on) { pad_state = on ? PORT_PAD_WAITING : PORT_PAD_OFF; }
void port_pad_search(bool on) { pad_state = on ? PORT_PAD_SEARCHING : PORT_PAD_WAITING; }
const char *port_pad_found(int i) { (void) i; return NULL; }
void port_pad_pick(int i) { (void) i; }
const char *port_pad_name(void) { return ""; }
void port_pad_forget(void) {}
int port_pad_battery(void) { return -1; }
uint32_t port_pad_held(void) { return 0; }
uint32_t port_pad_says(uint16_t *code) { return *code = 0; }
void port_pad_assign(uint16_t code, uint32_t held) { (void) code, (void) held; }
uint16_t port_pad_assigned(uint32_t held) { (void) held; return 0; }
void port_touch_as(int x, int y, bool down) { (void) x, (void) y, (void) down; }
uint32_t port_update_size(void) { return 0; } /* a PC and a page have nothing to update */
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent)) { (void) path, (void) sum, (void) progress; return false; }
uint64_t port_update_room(void) { return 0; }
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
        if (window.y + y < 0 || window.y + y >= H) continue;
        const uint16_t *src = fb + (y * FOIL_ZOOM / window.zoom) * window.w;
        uint16_t *dst = frame + (window.y + y) * W + window.x;
        for (int x = 0; x < w; x++) {
            if (window.x + x >= 0 && window.x + x < W) dst[x] = src[x * FOIL_ZOOM / window.zoom];
        }
    }
}

/* The game is paced as if by a speaker that plays at exactly 32 kHz; the page takes the
 * same sound from a ring whenever its own speaker asks. */
static int speaker_rate = FOIL_RATE;
static uint32_t speaker_step; /* how far into the next frame the last write ended, in 1/FOIL_RATE of one */
bool port_audio_open_at(int rate) { speaker_empty_at = 0; speaker_rate = rate; speaker_step = 0; return true; }
bool port_audio_open(void) { return port_audio_open_at(FOIL_RATE); }
void port_audio_write(const int16_t *stereo, int frames)
{
    /* The page's speaker always runs at FOIL_RATE, so other rates repeat or drop frames. */
    for (int i = 0; i < frames; i++) {
        for (speaker_step += FOIL_RATE; speaker_step >= (uint32_t) speaker_rate; speaker_step -= (uint32_t) speaker_rate) {
            const unsigned at = sound_in++ % SOUND_FRAMES;
            sound[at * 2] = stereo[i * 2];
            sound[at * 2 + 1] = stereo[i * 2 + 1];
        }
    }
    const int64_t now = port_us();
    if (speaker_empty_at < now) speaker_empty_at = now;
    speaker_empty_at += frames * 1000000LL / speaker_rate;
    if (speaker_empty_at - now > 50000) usleep((useconds_t) (speaker_empty_at - now - 50000));
}
void port_audio_close(void) {}

/* rust/tablet/src/reveal.rs. The interface draws into `frame`; while one screen grows over another the page
 * shows `glass`, which gets the new one bit by bit. */
typedef void paint_t(void *ctx, int x, int y, int w, int h);
size_t foil_reveal_size(void);
void foil_reveal_begin(void *reveal, const port_box_t *from, const port_box_t *to, bool closing);
bool foil_reveal_step(void *reveal, uint32_t ms, paint_t *paint, void *ctx);
void foil_reveal_open(const void *reveal, int x1, int y1, int x2, int y2, paint_t *paint, void *ctx);
static uint16_t glass[WIDE_W * WIDE_H];
static struct {
    enum { STILL, DRAWING, OPENING } state;
    void *shape;
    int64_t began;
} reveal;

static void nothing(void *ctx, int x, int y, int w, int h) { (void) ctx, (void) x, (void) y, (void) w, (void) h; }
static void uncover(void *ctx, int x, int y, int w, int h)
{
    (void) ctx;
    for (int row = y; row < y + h; row++) memcpy(glass + row * W + x, frame + row * W + x, (size_t) w * 2);
}

void port_reveal(const port_box_t *from, const port_box_t *to, bool closing)
{
    if (!reveal.shape && !(reveal.shape = calloc(1, foil_reveal_size()))) return;
    if (reveal.state == STILL) memcpy(glass, frame, sizeof glass);
    foil_reveal_begin(reveal.shape, from, to, closing);
    reveal.state = DRAWING;
}

/* The round device's way (core/come.h), over the same two pictures and the one before as it was. */
static uint16_t before[SIDE * SIDE];
static struct {
    enum { COME_STILL, COME_DRAWING, COME_COMING } state;
    foil_come_t shape;
    int64_t began;
} come;

static void come_piece(void *ctx, int x, int y, int w, int h)
{
    (void) ctx;
    for (int row = 0; row < h; row++) {
        uint16_t *to = glass + (y + row) * W + x;
        foil_come_row(&come.shape, x, y + row, w, to, 1, before + (y + row) * W + x, frame + (y + row) * W + x, 1, false);
    }
}

bool port_revealing(void) { return reveal.state != STILL || come.state != COME_STILL; }
void port_come_drop(void) {}
bool port_come(const port_box_t *from)
{
    if (W != SIDE || H != SIDE) return false;
    memcpy(glass, frame, (size_t) (W * H) * 2);
    memcpy(before, frame, sizeof before);
    foil_come_begin(&come.shape, SIDE, from->x1, from->y1, from->x2, from->y2);
    come.began = port_us();
    come.state = COME_DRAWING;
    return true;
}

/* A picture on a screen is always the right way up, so only its shape changes. */
void port_turn(int quarters)
{
    lv_display_t *d = lv_display_get_default();
    if ((H > W) == (quarters & 1)) return;
    const int w = H;
    H = W, W = w;
    window.zoom = 0;
    reveal.state = STILL;
    memset(frame, 0, sizeof frame);
    lv_display_set_resolution(d, W, H);
    lv_display_set_buffers(d, frame, NULL, (uint32_t) (W * H) * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
}
EMSCRIPTEN_KEEPALIVE void web_turn(void) { foil_ui_turn(); }

static const uint16_t *shown(void)
{
    if (come.state != COME_STILL) {
        const int64_t us = port_us() - come.began;
        port_point_t at;
        const int part = come.state == COME_COMING ? foil_come_part(&come.shape, us, port_touch(&at, 1) > 0) : 0;
        if (come.state == COME_COMING) foil_come_step(&come.shape, part, come_piece, NULL);
        /* A second without a picture: there was nothing to draw. */
        if (come.state == COME_COMING ? part < 1000 : (come.state == COME_DRAWING && us < 1000000)) return glass;
        come.state = COME_STILL;
    }
    if (reveal.state != OPENING) return reveal.state == STILL ? frame : glass;
    const bool more = foil_reveal_step(reveal.shape, (uint32_t) ((port_us() - reveal.began) / 1000), nothing, NULL);
    /* What moves on the new screen meanwhile is brought along. */
    foil_reveal_open(reveal.shape, 0, 0, W - 1, H - 1, uncover, NULL);
    if (more) return glass;
    reveal.state = STILL;
    return frame;
}
uint16_t *port_glass_hold(int x, int y) { return (void) x, (void) y, NULL; }
void port_glass_free(int y, int h) { (void) y, (void) h; }
bool port_glass_shift(int x, int y, int w, int h, int by)
{
    if (reveal.state != STILL) return false;
    for (int i = 0; i < h - abs(by); i++) {
        const int to = by > 0 ? y + h - 1 - i : y + i;
        memcpy(frame + to * W + x, frame + (to - by) * W + x, (size_t) w * 2);
    }
    return true;
}
void port_both(void (*work)(void *), void *ctx) { work(ctx); }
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
port_charge_t port_charge(void) { return PORT_CHARGE_NONE; }
uint32_t port_charge_code(void) { return 0; }
bool port_external_power(void) { return true; }
void port_clock_set(int64_t seconds) { (void) seconds; }
static int64_t clock_came;
void port_clock_ask(void) { clock_came = port_us(); } /* the computer keeps its own */
int64_t port_clock_came(void) { return clock_came; }
/* A page is as bright as the person's own screen: the device's dimming stays on the device. */
void port_brightness(int percent) { (void) percent; }
/* A page cannot stop and wait, so the screen only goes dark until the next touch or key. */
static int64_t wake_at;
void port_sleep(void) { dark = true; }
void port_wake_at(int64_t us) { wake_at = us; }
void port_power_off(void) { dark = true; }
void port_restart(void) { emscripten_run_script("location.reload()"); }
bool port_fell(char *out, size_t size) { (void) out, (void) size; return false; }
void port_net_awake(bool on) { (void) on; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }

int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static uint32_t tick(void) { return (uint32_t) (port_us() / 1000); }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void) a, (void) px;
    if (come.state == COME_DRAWING && lv_display_flush_is_last(d)) come.state = COME_COMING, come.began = port_us();
    if (reveal.state == DRAWING && lv_display_flush_is_last(d)) reveal.state = OPENING, reveal.began = port_us();
    lv_display_flush_ready(d);
}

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
    /* As on the device: nothing is drawn while the next screen comes in. */
    if (come.state != COME_COMING) {
        lv_timer_handler();
        foil_ui_tick();
    }
    if (dark && wake_at && port_us() >= wake_at) dark = false;
    const uint16_t *from = shown();
    for (int i = 0; i < W * H; i++) {
        const uint16_t p = dark ? 0 : from[i];
        canvas[i * 4] = (uint8_t) ((p >> 11) * 255 / 31);
        canvas[i * 4 + 1] = (uint8_t) (((p >> 5) & 63) * 255 / 63);
        canvas[i * 4 + 2] = (uint8_t) ((p & 31) * 255 / 31);
        canvas[i * 4 + 3] = 255;
    }
    EM_ASM({ Module.show($0, $1, $2); }, canvas, W, H);
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "tablet")) W = WIDE_W, H = WIDE_H;
        if (!strcmp(argv[i], "ko")) foil_settings.lang = 0; /* the page speaks the visitor's language, and so does the device on it */
    }
    static const char *const folders[] = {"/data", "/data/games", "/data/saves", "/data/config"};
    for (int i = 0; i < 4; i++) mkdir(folders[i], 0700);
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *display = lv_display_create(W, H);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, frame, NULL, (uint32_t) (W * H) * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_finger);
    foil_ui_start();
    emscripten_set_main_loop(step, 0, 1);
    return 0;
}
