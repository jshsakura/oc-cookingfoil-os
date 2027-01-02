/*
 * The PC build: the whole system without a board.
 *
 *   foil_host --size 466x466 --round --data <dir> --shots <dir>
 *
 * It walks through the interface with real presses, checks that every press lands on the
 * screen it should, and writes a picture of each step. A wrong screen fails the run.
 * With --commands it does what it reads: `go N` and `app N` open a screen or an app, `heap` and `work` say what is
 * held and what drawing has cost, `same` whether all that changed was drawn.
 */
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "ui_kit.h"
#include "round_glass.h"
#include "lvgl.h"
#include "net_console.h"
#include "pad.h"
#include "engine.h"
#include "slow.h"
#include "port.h"
#include "port_net.h"
#include "pad.h"
#include "port_pad.h"

static int W = 466, H = 466;
static bool round_screen;
static const char *data_dir = ".", *shots_dir;
static uint16_t *frame;
static int failures, shot_number;

/* scripted finger */
static pthread_mutex_t finger_lock = PTHREAD_MUTEX_INITIALIZER;
static port_point_t finger;
static bool finger_down;
static unsigned fingers_came;

static struct {
    int x, y, w, h, zoom;
} window;

const char *port_data_dir(void) { return data_dir; }
void port_storage_usage(uint64_t *total, uint64_t *free_bytes) { *total = 18u << 20; *free_bytes = 15u << 20; }
/* FOIL_FAKE_CARD is a folder that stands for a card and is taken out by moving it away, or "none" or "bad". */
port_card_t port_card(void)
{
    const char *card = getenv("FOIL_FAKE_CARD");
    return !card ? PORT_CARD_NO_SLOT : !strcmp(card, "none") ? PORT_CARD_NONE : !strcmp(card, "bad") ? PORT_CARD_UNREADABLE : access(card, F_OK) ? PORT_CARD_NONE : PORT_CARD_IN;
}
const char *port_card_dir(void) { return port_card() == PORT_CARD_IN ? getenv("FOIL_FAKE_CARD") : NULL; }
void port_card_usage(uint64_t *total, uint64_t *free_bytes) { *total = 59ull << 30; *free_bytes = 58ull << 30; }
/* A pad of the script's: "pads <state> <how many are near>" and "press <FOIL_HOLD_* in hex> <ms>". */
static uint32_t pad_held;
static int pad_near;
static port_pad_state_t pad_state = PORT_PAD_WAITING;
static char pad_name[40];
port_pad_state_t port_pad_state(void) { return pad_state; }
void port_pad_power(bool on) { pad_state = !on ? PORT_PAD_OFF : pad_state == PORT_PAD_OFF ? PORT_PAD_WAITING : pad_state; }
void port_pad_search(bool on) { pad_state = on ? PORT_PAD_SEARCHING : PORT_PAD_WAITING; }
const char *port_pad_found(int i)
{
    static const char *const NAMES[] = {"Xbox Wireless Controller", "StadiaXKTQ-c2d5", "GameSir-T4k with a long name of its own", "Pad 4", "Pad 5", "Pad 6"};
    return pad_state == PORT_PAD_SEARCHING && i < pad_near && i < 6 ? NAMES[i] : NULL;
}
void port_pad_pick(int i) { snprintf(pad_name, sizeof pad_name, "%s", port_pad_found(i) ? port_pad_found(i) : ""), pad_state = PORT_PAD_ON; }
const char *port_pad_name(void) { return pad_name; }
void port_pad_forget(void) { pad_name[0] = 0, pad_state = PORT_PAD_WAITING; }
int port_pad_battery(void) { return pad_state == PORT_PAD_ON ? 80 : -1; }
uint32_t port_pad_held(void) { return pad_held; }
static foil_pad_key_t pad_keys[FOIL_PAD_KEYS];
static int pad_key_count;
static uint32_t pad_says;
static uint16_t pad_said;
uint32_t port_pad_says(uint16_t *code) { return *code = pad_said, pad_says; }
void port_pad_assign(uint16_t code, uint32_t held) { foil_pad_assign(pad_keys, &pad_key_count, code, held); }
uint16_t port_pad_assigned(uint32_t held) { return foil_pad_assigned(pad_keys, pad_key_count, held); }
uint32_t port_update_size(void) { return 0; } /* a PC and a page have nothing to update */
bool port_update_keep(const char *path, uint8_t sum[32], void (*progress)(int percent)) { (void) path, (void) sum, (void) progress; return false; }
uint64_t port_update_room(void) { return 0; }
bool port_update_go(void) { return false; }
void port_update_good(void) {}

const uint8_t *port_asset(const char *name, size_t *size)
{
    char path[400];
    snprintf(path, sizeof path, FOIL_ASSETS "/%s", name);
    /* The world font is asked for at every letter; it is read once, as if it lay in flash. */
    static uint8_t *world;
    static size_t world_size;
    if (strcmp(name, "world.ink")) return foil_read_file(path, 4u << 20, size);
    if (!world) world = foil_read_file(path, 4u << 20, &world_size);
    *size = world_size;
    return world;
}

void port_asset_done(const uint8_t *data) { (void) data; }
bool port_asset_read(const char *name, size_t at, void *to, size_t size)
{
    size_t whole = 0;
    const uint8_t *data = port_asset(name, &whole); /* only the typeface is read so, which is kept */
    return data && at <= whole && size <= whole - at && memcpy(to, data + at, size);
}

void port_touch_trim(const int trim[4]) { (void) trim; }

int port_touch(port_point_t *points, int max)
{
    pthread_mutex_lock(&finger_lock);
    const int n = finger_down && max > 0 ? 1 : 0;
    if (n) points[0] = finger;
    pthread_mutex_unlock(&finger_lock);
    return n;
}

unsigned port_touch_came(port_point_t *at)
{
    pthread_mutex_lock(&finger_lock);
    *at = finger;
    const unsigned n = fingers_came;
    pthread_mutex_unlock(&finger_lock);
    return n;
}

void port_game_window(int x, int y, int src_w, int src_h, int zoom)
{
    window.x = x, window.y = y, window.w = src_w, window.h = src_h, window.zoom = zoom;
}

/* FOIL_SLOW_GLASS: nanoseconds a place, to see here what a slow board makes of it. The round one takes some 800. */
static long slow_glass(void)
{
    static long slow = -1;
    if (slow < 0) slow = getenv("FOIL_SLOW_GLASS") ? atol(getenv("FOIL_SLOW_GLASS")) : 0;
    return slow;
}

void port_game_present(const uint16_t *fb, const foil_rows_t *drawn)
{
    if (!window.zoom) return;
    if (slow_glass()) {
        long dots = (long) window.w * window.h;
        if (drawn) for (int y = dots = 0; y < window.h; y++) if (drawn->to[y] > drawn->from[y]) dots += drawn->to[y] - drawn->from[y];
        usleep((useconds_t) (dots * slow_glass() / 1000));
    }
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

/* A speaker that plays at exactly 32 kHz and holds 30 ms, as those of the boards do. */
static int64_t speaker_empty_at;
static int speaker_rate = FOIL_RATE;
bool port_audio_open_at(int rate) { speaker_empty_at = 0; speaker_rate = rate; return true; }
bool port_audio_open(void) { return port_audio_open_at(FOIL_RATE); }
void port_audio_write(const int16_t *stereo, int frames)
{
    (void) stereo;
    const int64_t now = port_us();
    if (speaker_empty_at < now) speaker_empty_at = now;
    speaker_empty_at += frames * 1000000LL / speaker_rate;
    if (speaker_empty_at - now > 30000) usleep((useconds_t) (speaker_empty_at - now - 30000));
}
void port_audio_close(void) {}
void port_reveal(const port_box_t *from, const port_box_t *to, bool closing) { (void) from, (void) to, (void) closing; }

bool port_revealing(void) { return false; }
/* A picture on a screen is always the right way up, so only its shape changes. */
void port_turn(int quarters)
{
    lv_display_t *d = lv_display_get_default();
    if ((H > W) == (quarters & 1)) return;
    const int w = H;
    H = W, W = w;
    window.zoom = 0;
    memset(frame, 0, (size_t) W * H * 2);
    lv_display_set_resolution(d, W, H);
    lv_display_set_buffers(d, frame, NULL, (uint32_t) W * H * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
}
uint16_t *port_glass_hold(int x, int y) { return (void) x, (void) y, NULL; }
void port_glass_free(int y, int h) { (void) y, (void) h; }
bool port_glass_shift(int x, int y, int w, int h, int by)
{
    if (getenv("FOIL_NO_SHIFT")) return false; /* to compare with */
    for (int i = 0; i < h - abs(by); i++) {
        const int to = by > 0 ? y + h - 1 - i : y + i;
        memcpy(frame + to * W + x, frame + (to - by) * W + x, (size_t) w * 2);
    }
    return true;
}
void port_both(void (*work)(void *), void *ctx) { work(ctx); }
void port_both_done(void) {}

/* The PC hears a file: raw 16 kHz mono samples named by FOIL_MIC, then silence. */
static FILE *mic;
bool port_mic_open(void)
{
    const char *path = getenv("FOIL_MIC");
    return (mic = path ? fopen(path, "rb") : NULL) != NULL;
}
int port_mic_read(int16_t *mono, int frames)
{
    const size_t n = fread(mono, 2, (size_t) frames, mic);
    memset(mono + n, 0, ((size_t) frames - n) * 2);
    usleep((useconds_t) (frames * 1000 / 16));
    return frames;
}
void port_mic_close(void)
{
    if (mic) fclose(mic);
    mic = NULL;
}
static int charge; /* a port_charge_t, set by `charge N` */
int port_battery(bool *charging) { *charging = charge != PORT_CHARGE_NONE; return 82; }
port_charge_t port_charge(void) { return (port_charge_t) charge; }
uint32_t port_charge_code(void) { return 0x28150802; }
static bool cable = true; /* set by `cable 0|1` */
bool port_external_power(void) { return cable; }
void port_clock_set(int64_t seconds) { (void) seconds; }
static int64_t clock_came;
void port_clock_ask(void) { clock_came = port_us(); } /* the computer keeps its own */
int64_t port_clock_came(void) { return clock_came; }
void port_brightness(int percent) { (void) percent; }
void port_sleep(void) { puts("asleep"); }
void port_wake_at(int64_t us) { (void) us; }
void port_power_off(void) { puts("off"); }
void port_restart(void) { puts("restarts"); }
bool port_fell(char *out, size_t size) { const char *how = getenv("FOIL_FAKE_FALL"); return how && snprintf(out, size, "%s", how); }
void port_net_awake(bool on) { (void) on; }
void port_random(void *out, size_t size) { for (size_t i = 0; i < size; i++) ((uint8_t *) out)[i] = (uint8_t) rand(); }

int64_t port_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}

static uint32_t stopped; /* the moment the clock of LVGL stands at while two pictures are compared */
static uint32_t tick(void) { return stopped ? stopped : (uint32_t) (port_us() / 1000); }
static unsigned flushes;
static uint64_t flushed, glass_us; /* places, and what a slow glass took for them */
static bool banded; /* FOIL_GLASS: drawn in pieces of 24 rows, as on the round board. "round" leaves the corners out, "square" does not */
static unsigned frames;
static int64_t drawn_since, drawn_us, drawn_worst;
static int64_t work_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
}
/* The round panel takes even places only, and LVGL is told so there as here: a piece of one row is never done with. */
static void even_area(lv_event_t *e)
{
    lv_area_t *a = lv_event_get_param(e);
    a->x1 &= ~1, a->y1 &= ~1, a->x2 |= 1, a->y2 |= 1;
}

static void on_drawing(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) { drawn_since = work_us(); return; }
    const int64_t took = work_us() - drawn_since;
    frames++, drawn_us += took;
    if (took > drawn_worst) drawn_worst = took;
}
static uint64_t sent;
static void no_wait(void) {}
static uint16_t *panel_room(void) { static uint16_t dots[FOIL_ROUND_DOTS]; return dots; }
static void panel_send(int x, int y, int w, int h, const uint16_t *dots)
{
    for (int i = 0; i < h; i++) memcpy(frame + (y + i) * W + x, dots + i * w, (size_t) w * 2);
    sent += (uint64_t) w * (uint64_t) h;
}
static const foil_round_panel_t PANEL = {no_wait, panel_room, panel_send, no_wait};
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const bool later = banded && foil_round_take(a, (const uint16_t *) (const void *) px);
    if (!later) sent += lv_area_get_size(a);
    if (banded && !later) for (int y = a->y1, w = lv_area_get_width(a); y <= a->y2; y++) memcpy(frame + y * W + a->x1, px + (size_t) (y - a->y1) * (size_t) w * 2, (size_t) w * 2);
    flushes++, flushed += (uint64_t) lv_area_get_size(a);
    const long slow = slow_glass();
    if (slow) usleep((useconds_t) (lv_area_get_size(a) * (uint64_t) slow / 1000)), glass_us += lv_area_get_size(a) * (uint64_t) slow / 1000;
    lv_display_flush_ready(d);
}

static void read_finger(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void) indev;
    pthread_mutex_lock(&finger_lock);
    data->point.x = finger.x;
    data->point.y = finger.y;
    data->state = finger_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    pthread_mutex_unlock(&finger_lock);
}

static void run(int ms)
{
    const int64_t until = port_us() + ms * 1000LL;
    while (port_us() < until) {
        lv_timer_handler();
        foil_ui_tick();
        usleep(4000);
    }
}

static void touch(int x, int y, bool down)
{
    const int stage = W < H ? W : H;
    pthread_mutex_lock(&finger_lock);
    finger.x = (int16_t) ((W - stage) / 2 + x * stage / 466);
    finger.y = (int16_t) ((H - stage) / 2 + y * stage / 466);
    if (down && !finger_down) fingers_came++;
    finger_down = down;
    pthread_mutex_unlock(&finger_lock);
}

void port_touch_as(int x, int y, bool down)
{
    pthread_mutex_lock(&finger_lock);
    if (down) finger = (port_point_t){(int16_t) x, (int16_t) y};
    finger_down = down;
    pthread_mutex_unlock(&finger_lock);
}

static void tap(int x, int y)
{
    touch(x, y, true);
    run(80);
    touch(x, y, false);
    run(120);
}

/* A press while the screen is drawn anew again and again, as when pictures arrive under the finger. */
static void tap_busy(int x, int y)
{
    for (int i = 0; i < 40; i++) {
        touch(x, y, i < 20);
        ui_again();
        lv_timer_handler();
        foil_ui_tick();
        usleep(5000);
    }
    run(120);
}

static void swipe(int x0, int x1, int y)
{
    for (int i = 0; i <= 8; i++) {
        touch(x0 + (x1 - x0) * i / 8, y, true);
        run(16);
    }
    touch(x1, y, false);
    run(150);
}

static void shot(const char *name, const char *expect)
{
    const bool right = strcmp(foil_ui_screen(), expect) == 0;
    printf("%-22s screen=%-8s %s\n", name, foil_ui_screen(), right ? "ok" : "WRONG");
    failures += !right;
    if (!shots_dir) return;
    char path[400];
    snprintf(path, sizeof path, "%s/%02d-%s.ppm", shots_dir, ++shot_number, name);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            uint16_t c = frame[y * W + x];
            const int dx = x * 2 - W + 1, dy = y * 2 - H + 1;
            if (round_screen && dx * dx + dy * dy > W * W) c = 0x4208;
            const uint8_t rgb[3] = {(uint8_t) ((c >> 11) * 255 / 31), (uint8_t) (((c >> 5) & 63) * 255 / 63), (uint8_t) ((c & 31) * 255 / 31)};
            fwrite(rgb, 1, 3, f);
        }
    }
    fclose(f);
}

static void expect_play(const char *name, int ms)
{
    run(ms);
    int fps = 0, drawn = 0, us = 0;
    foil_play_stats(&fps, &drawn, &us);
    const bool good = foil_play_state() == FOIL_PLAY_RUNNING && fps >= 55 && fps <= 65;
    printf("%-22s fps=%d drawn=%d%% work=%dus %s\n", name, fps, drawn, us, good ? "ok" : "WRONG");
    failures += !good;
}

/* Takes the lines a device takes on its serial port, so one script can drive both:
 *   go N (a screen by its number), pad (the keys a game is held by), both on the PC alone
 *   home | hold | power | tap X Y | down X Y | up | freeze H M B C | wait MS | save FILE
 * and the network commands of core/net_console.h.
 * `save` writes the picture as it stands: width, height, then the colours, two bytes each. */
int foil_letters_test(void); /* tests/letters_test.c */
static bool commands;

/* "fits": whatever is cut off by the glass or by what it lies on, though nothing there can be pushed along, and keys
 * that lie over each other. */
static const char *told_as(lv_obj_t *o)
{
    if (lv_obj_check_type(o, &lv_label_class)) return lv_label_get_text(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        const char *words = told_as(lv_obj_get_child(o, (int32_t) i));
        if (words) return words;
    }
    return NULL;
}
static void check_fit(lv_obj_t *o, lv_area_t room, bool pushed)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const bool label = lv_obj_check_type(o, &lv_label_class), key = lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE) && lv_obj_get_event_count(o);
    const char *words = told_as(o);
    if (a.x1 >= W || a.x2 < 0) return; /* put aside on purpose */
    if ((label || key) && !pushed && lv_area_get_width(&a) > 1) {
        const int out = LV_MAX(LV_MAX(room.x1 - a.x1, a.x2 - room.x2), LV_MAX(room.y1 - a.y1, a.y2 - room.y2));
        if (out > 3) printf("FIT %s cut by %d at %d,%d %dx%d \"%.40s\"\n", label ? "words" : "key", out, (int) a.x1, (int) a.y1, (int) lv_area_get_width(&a), (int) lv_area_get_height(&a), words ? words : "");
    }
    if (label) {
        lv_point_t size;
        const lv_label_long_mode_t mode = lv_label_get_long_mode(o);
        /* What has room for more lines than one may use them. */
        const bool many = mode == LV_LABEL_LONG_MODE_DOTS && lv_obj_get_content_height(o) >= 2 * lv_font_get_line_height(lv_obj_get_style_text_font(o, 0));
        lv_text_get_size(&size, words, lv_obj_get_style_text_font(o, 0), lv_obj_get_style_text_letter_space(o, 0), lv_obj_get_style_text_line_space(o, 0),
                         mode == LV_LABEL_LONG_MODE_WRAP || many ? lv_obj_get_content_width(o) : LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (size.x > lv_obj_get_content_width(o) + 3 || (many && size.y > lv_obj_get_content_height(o) + 3)) printf("FIT words run on (%s) at %d,%d %d of %d \"%.40s\"\n", mode == LV_LABEL_LONG_MODE_DOTS ? "dots" : "slides", (int) a.x1, (int) a.y1, (int) lv_obj_get_content_width(o), (int) size.x, words);
    }
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && lv_obj_get_scroll_bottom(o) + lv_obj_get_scroll_top(o) + lv_obj_get_scroll_left(o) + lv_obj_get_scroll_right(o) > 0) pushed = true;
    if (lv_area_get_width(&a) > 1) {
        if (a.x1 > room.x1) room.x1 = a.x1;
        if (a.y1 > room.y1) room.y1 = a.y1;
        if (a.x2 < room.x2) room.x2 = a.x2;
        if (a.y2 < room.y2) room.y2 = a.y2;
    }
    const uint32_t n = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(o, (int32_t) i);
        check_fit(c, room, pushed);
        const char *mine = told_as(c);
        for (uint32_t k = i + 1; k < n; k++) {
            lv_obj_t *d = lv_obj_get_child(o, (int32_t) k);
            lv_area_t p, q, both;
            lv_obj_get_coords(c, &p), lv_obj_get_coords(d, &q);
            const bool talks = lv_obj_check_type(c, &lv_label_class) && lv_obj_check_type(d, &lv_label_class);
            const bool presses = lv_obj_has_flag(c, LV_OBJ_FLAG_CLICKABLE) && lv_obj_get_event_count(c) && lv_obj_has_flag(d, LV_OBJ_FLAG_CLICKABLE) && lv_obj_get_event_count(d);
            if (lv_obj_has_flag(c, LV_OBJ_FLAG_HIDDEN) || lv_obj_has_flag(d, LV_OBJ_FLAG_HIDDEN) || !(talks || presses)) continue;
            both = (lv_area_t) {LV_MAX(p.x1, q.x1), LV_MAX(p.y1, q.y1), LV_MIN(p.x2, q.x2), LV_MIN(p.y2, q.y2)};
            if (lv_area_get_width(&both) > 4 && lv_area_get_height(&both) > (talks ? 8 : 4)) printf("FIT over each other by %dx%d at %d,%d \"%.30s\" \"%.30s\"\n", (int) lv_area_get_width(&both), (int) lv_area_get_height(&both), (int) both.x1, (int) both.y1, mine ? mine : "", told_as(d) ? told_as(d) : "");
        }
    }
}

static int follow_commands(void)
{
    char line[400];
    while (fgets(line, sizeof line, stdin)) {
        int x = 0, y = 0, battery = 0, charging = 0;
        char name[300];
        line[strcspn(line, "\r\n")] = 0;
        if (foil_net_command(line, name, sizeof name)) {
            puts(name);
            fflush(stdout);
        } else if (!strcmp(line, "home")) foil_ui_key(FOIL_KEY_HOME, false);
        else if (!strcmp(line, "hold")) foil_ui_key(FOIL_KEY_HOME, true);
        else if (!strncmp(line, "write ", 6)) {
            /* What some words look like in the fonts of the interface; a bar begins a new line. */
            int at = 60;
            for (char *w = strtok(line + 6, "|"); w; w = strtok(NULL, "|"), at += 44) {
                lv_obj_t *l = lv_label_create(lv_layer_top());
                lv_label_set_text(l, w);
                lv_obj_set_style_text_font(l, at / 44 % 2 ? &foil_text_20 : &foil_bold_25, 0);
                lv_obj_set_style_text_color(l, lv_color_white(), 0);
                lv_obj_set_style_bg_color(l, lv_color_black(), 0);
                lv_obj_set_style_bg_opa(l, LV_OPA_COVER, 0);
                lv_obj_align(l, LV_ALIGN_TOP_MID, 0, at);
            }
        } else if (!strcmp(line, "fits")) {
            printf("FITS %s\n", foil_ui_screen());
            check_fit(lv_screen_active(), (lv_area_t) {0, 0, W - 1, H - 1}, false);
            fflush(stdout);
        } else if (!strcmp(line, "letters")) return foil_letters_test();
        else if (!strcmp(line, "power")) foil_ui_key(FOIL_KEY_POWER, false);
        else if (!strcmp(line, "up")) finger_down = false;
        else if (sscanf(line, "tap %d %d", &x, &y) == 2) {
            touch(x, y, true);
            run(90);
            touch(x, y, false);
        } else if (sscanf(line, "press %x %d", (unsigned *) &x, &y) == 2) {
            pad_held = (uint32_t) x;
            run(y);
            pad_held = 0;
            run(60);
        } else if (sscanf(line, "pads %d %d", &x, &y) == 2) pad_state = (port_pad_state_t) x, pad_near = y;
        else if (sscanf(line, "padkey %x", (unsigned *) &x) == 1) pad_said = (uint16_t) x, pad_says++, run(60);
        else if (sscanf(line, "busy %d %d", &x, &y) == 2) tap_busy(x, y);
        else if (sscanf(line, "down %d %d", &x, &y) == 2) touch(x, y, true);
        else if (sscanf(line, "freeze %d %d %d %d", &x, &y, &battery, &charging) == 4) foil_ui_freeze(x, y, battery, charging != 0);
        else if (sscanf(line, "charge %d", &x) == 1) charge = x;
        else if (sscanf(line, "cable %d", &x) == 1) cable = x != 0;
        else if (!strcmp(line, "news")) ui_news_open();
        else if (!strcmp(line, "page")) printf("page %s%s\n", foil_ui_screen(), ui_news_is_open() ? " with news" : "");
        else if (sscanf(line, "go %d", &x) == 1) ui_go((screen_t) x);
        else if (sscanf(line, "app %d", &x) == 1) ui_apps_pick(x), ui_go(S_APP);
        else if (sscanf(line, "wait %d", &x) == 1) run(x);
        else if (!strcmp(line, "work")) {
            /* what has been drawn and worked since it was last asked: a screen that stands still should ask for little */
            static struct timespec before;
            struct timespec at;
            clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &at);
            printf("WORK ms=%ld flushes=%u pixels=%llu sent=%llu glass_ms=%llu frames=%u draw_us=%lld worst_us=%lld screen=%s\n", (at.tv_sec - before.tv_sec) * 1000 + (at.tv_nsec - before.tv_nsec) / 1000000, flushes, (unsigned long long) flushed, (unsigned long long) sent, (unsigned long long) glass_us / 1000, frames, (long long) drawn_us, (long long) drawn_worst, foil_ui_screen());
            fflush(stdout);
            before = at, flushes = frames = 0, flushed = sent = glass_us = 0, drawn_us = drawn_worst = 0;
        }
        else if (sscanf(line, "play %299s", name) == 1) {
            for (int i = 0; i < foil_game_count; i++) if (!strcmp(foil_games[i].file, name)) ui_play_game(i, false);
        }
        else if (!strncmp(line, "pace", 4)) foil_slow_say(line[4] != 0), fflush(stdout);
        else if (!strcmp(line, "cost")) {
            /* the least that drawing all of this screen takes here, of a few times */
            int64_t least = INT64_MAX;
            for (int i = 0; i < 12; i++) {
                drawn_us = 0;
                lv_obj_invalidate(lv_screen_active());
                lv_refr_now(NULL);
                if (drawn_us < least) least = drawn_us;
            }
            printf("COST %lld screen=%s\n", (long long) least, foil_ui_screen());
            fflush(stdout);
        }
        else if (!strcmp(line, "same")) {
            /* is the glass what it would be with all of it drawn anew? What is not was changed and not sent */
            const size_t dots = (size_t) W * H;
            uint16_t *was = malloc(dots * 2);
            stopped = tick();
            lv_refr_now(NULL);
            lv_refr_now(NULL);
            memcpy(was, frame, dots * 2);
            lv_obj_invalidate(lv_screen_active());
            lv_refr_now(NULL);
            stopped = 0;
            size_t off = 0;
            int first = -1;
            for (size_t i = 0; i < dots; i++) {
                const int x = 2 * (int) (i % (size_t) W) + 1 - W, y = 2 * (int) (i / (size_t) W) + 1 - H;
                if (was[i] == frame[i] || (banded && x * x + y * y > W * W)) continue; /* past the round glass */
                if (!off++) first = (int) i;
            }
            free(was);
            printf("SAME %zu from %d,%d screen=%s\n", off, first % W, first / W, foil_ui_screen());
            fflush(stdout);
        }
        else if (!strcmp(line, "heap")) {
            /* what is asked for and not given back: a number that grows with every visit to a screen is a leak */
            const struct mallinfo2 m = mallinfo2();
            printf("HEAP %zu screen=%s\n", m.uordblks + m.hblkhd, foil_ui_screen());
            fflush(stdout);
        }
        else if (!strcmp(line, "pad")) printf("pad %03x\n", (unsigned) foil_play_pressed()); /* the FOIL_PAD_* the game was last given */
        else if (sscanf(line, "save %299s", name) == 1) {
            FILE *f = fopen(name, "wb");
            const uint16_t size[2] = {(uint16_t) W, (uint16_t) H};
            if (!f || fwrite(size, 2, 2, f) != 2 || fwrite(frame, 2, (size_t) W * H, f) != (size_t) W * H) {
                printf("could not write %s\n", name);
                return 1;
            }
            fclose(f);
            printf("saved %s screen=%s\n", name, foil_ui_screen());
            fflush(stdout);
        } else if (line[0]) {
            printf("unknown: %s\n", line);
            return 1;
        }
        run(20);
    }
    return 0;
}

/* foil_host --back: the way back leads back from everywhere. */
static int back_test(void)
{
    char path[60];
    /* the way back: past a message, past the keys, and with the screen drawn anew under the finger */
    static const struct { screen_t by[4]; const char *to[3]; } ways[] = {
        {{S_SET, S_STORAGE, S_MESSAGE, S_STORAGE}, {"set", "menu", "menu"}},
        {{S_SET, S_WIFI, S_KEYS, S_WIFI}, {"set", "menu", "menu"}},
        {{S_SET, S_STORAGE, S_PICKS, S_PICKS}, {"storage", "set", "menu"}},
    };
    for (int i = 0; i < 3; i++) {
        ui_go(S_MENU);
        run(150);
        for (int k = 0; k < 4; k++) {
            ui_go(ways[i].by[k]);
            run(150);
        }
        for (int k = 0; k < 3; k++) {
            if (k) tap(20, 233);
            else tap_busy(20, 233);
            snprintf(path, sizeof path, "back-%d-%d", i, k);
            shot(path, ways[i].to[k]);
            if (!strcmp(foil_ui_screen(), "menu")) break;
        }
    }
    return failures != 0;
}

/* FOIL_GLASS=round foil_host --round --push: every long list goes up and down a row at a time, past both of its ends. What
 * the glass shows is what it would be drawn anew, and no step of it lasts for ever. */
static int push_test(void)
{
    static const screen_t lists[] = {S_STORAGE, S_WIFI, S_VERSION, S_PICKS, S_BLUE, S_HUB, S_PLACE};
    uint16_t *was = malloc((size_t) W * H * 2);
    int pushed = 0, bad = 0;
    alarm(90);
    for (size_t s = 0; s < sizeof lists / sizeof *lists; s++) {
        ui_go(lists[s]);
        run(400);
        lv_obj_t *list = lv_obj_get_child_count(ui.root) ? lv_obj_get_child(ui.root, 0) : NULL;
        if (!list || lv_obj_get_scroll_bottom(list) < 40) continue;
        pushed++;
        int y = 400;
        touch(200, y, true);
        for (int i = 0; i < 240; i++) {
            y += i < 20 ? -6 : i < 90 ? -1 : i < 160 ? 1 : i < 180 ? 6 : -1;
            touch(200, y, true);
            run(16);
        }
        touch(200, y, false);
        run(900);
        stopped = tick();
        lv_refr_now(NULL);
        lv_refr_now(NULL);
        memcpy(was, frame, (size_t) W * H * 2);
        lv_obj_invalidate(lv_screen_active());
        lv_refr_now(NULL);
        stopped = 0;
        int off = 0;
        for (int i = 0; i < W * H; i++) {
            const int a = 2 * (i % W) + 1 - W, b = 2 * (i / W) + 1 - H;
            off += was[i] != frame[i] && a * a + b * b <= W * W;
        }
        printf("push: %s, %d dots off\n", foil_ui_screen(), off);
        fflush(stdout);
        bad += off != 0;
    }
    free(was);
    printf("push: %d lists, %d wrong\n", pushed, bad);
    return !pushed || bad;
}

int main(int argc, char **argv)
{
    bool back_only = false, push_only = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--round")) round_screen = true;
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) sscanf(argv[++i], "%dx%d", &W, &H);
        else if (!strcmp(argv[i], "--data") && i + 1 < argc) data_dir = argv[++i];
        else if (!strcmp(argv[i], "--shots") && i + 1 < argc) shots_dir = argv[++i];
        else if (!strcmp(argv[i], "--commands")) commands = true;
        else if (!strcmp(argv[i], "--back")) back_only = true;
        else if (!strcmp(argv[i], "--push")) push_only = true;
    }
    char path[400];
    static const char *const folders[] = {"games", "saves", "config"};
    for (int i = 0; i < 3; i++) {
        snprintf(path, sizeof path, "%s/%s", data_dir, folders[i]);
        mkdir(path, 0700);
    }

    lv_init();
    lv_tick_set_cb(tick);
    frame = calloc((size_t) W * H, 2);
    lv_display_t *display = lv_display_create(W, H);
    lv_display_set_flush_cb(display, flush);
    lv_display_set_buffers(display, frame, NULL, (uint32_t) W * H * 2, LV_DISPLAY_RENDER_MODE_DIRECT);
    if (getenv("FOIL_GLASS") && W == H) {
        lv_display_add_event_cb(display, even_area, LV_EVENT_INVALIDATE_AREA, NULL);
        banded = true;
        lv_display_set_buffers(display, malloc((size_t) W * 48), malloc((size_t) W * 48), (uint32_t) W * 48, LV_DISPLAY_RENDER_MODE_PARTIAL);
        if (!strcmp(getenv("FOIL_GLASS"), "round")) foil_round_glass(display, &PANEL);
    }
    lv_display_add_event_cb(display, on_drawing, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(display, on_drawing, LV_EVENT_RENDER_READY, NULL);
    lv_indev_t *pointer = lv_indev_create();
    lv_indev_set_type(pointer, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(pointer, read_finger);

    foil_ui_start();
    run(200);
    if (commands) return follow_commands();
    if (back_only) return back_test();
    if (push_only) return push_test();
    shot("home", "home");
    if (foil_game_count < 3) {
        puts("the tour needs three games in <data>/games");
        return 1;
    }
    swipe(340, 120, 196);
    shot("home-next", "home");
    swipe(120, 340, 196);
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    shot("menu", "menu");
    tap(233, 381);
    shot("settings", "set");
    tap(233, 143);
    shot("settings-dark", "set");
    for (int i = 0; i < 5; i++) tap(233, 143);
    /* the lower key steps back: settings, then the menu, then home */
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    shot("menu-again", "menu");
    tap(233, 233);
    shot("clock", "clock");
    tap(233, 233);
    shot("home-from-clock", "home");
    tap(233, 196);
    shot("detail", "detail");
    tap(233, 348);
    expect_play("play-first", 2500);
    shot("play-touch", "play");
    foil_ui_key(FOIL_KEY_HOME, false);
    run(200);
    shot("pause", "pause");
    tap(233, 229); /* controls: pad */
    tap(233, 138); /* continue */
    expect_play("play-pad", 1500);
    shot("play-pad", "play");
    foil_ui_key(FOIL_KEY_HOME, false);
    run(200);
    tap(233, 229);
    tap(233, 325); /* save and leave */
    shot("home-after", "home");
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    tap(381, 233);
    shot("saves", "saves");
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    tap(233, 83);
    shot("store", "store");
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    foil_ui_key(FOIL_KEY_HOME, false);
    run(150);
    /* every other game starts, runs at speed, and leaves cleanly */
    for (int i = 0; i < foil_game_count && i < 3; i++) {
        swipe(120, 340, 196);
        swipe(120, 340, 196);
        for (int k = 0; k < i; k++) swipe(340, 120, 196);
        tap(233, 410);
        snprintf(path, sizeof path, "game-%d", i);
        expect_play(path, 1800);
        /* hold right, then press A, through the same path a finger takes */
        touch(194, 343, true);
        run(400);
        touch(369, 323, true);
        run(200);
        touch(0, 0, false);
        shot(path, "play");
        foil_ui_key(FOIL_KEY_HOME, false);
        run(150);
        foil_ui_key(FOIL_KEY_HOME, false);
        run(200);
    }
    puts(failures ? "FAILED" : "tour passed");
    return failures != 0;
}
