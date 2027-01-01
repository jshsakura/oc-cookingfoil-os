/*
 * Music on the round glass: the glass is the record. Its cover turns in the middle, the way through the song goes round
 * the rim, and a finger on the black turns the song back and forth. A press on the cover brings the keys.
 *
 * The record is drawn once, pixel by pixel. Its grooves are circles, so while it turns only the cover has to be drawn
 * again.
 */
#include "music.h"
#include "ui_kit.h"
#if !defined FOIL_TABLET || FOIL_TABLET != 2

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "app.h"
#include "engine.h"
#include "port.h"

enum { K_TOGGLE, K_BACK, K_NEXT, K_LIST, K_AGAIN, K_SONG = 100, ROWS = 80, AGAIN_MS = 400 };
enum { LABEL = FOIL_DISC, FRAME_MS = 40, KEYS_MS = 5000, DIM = 104 /* of 256, behind the keys */ };
#define DEGREES_A_MS 0.2f /* 33 1/3 turns a minute */

static struct {
    bool list, asked;
    char want[112];  /* a file to play as soon as it is found */
    bool keys;
    uint32_t keys_since, drawn_at;
    uint16_t *plate; /* what the page shows: `pressed`, or NULL */
    uint16_t *pressed; /* the whole glass, FOIL's colours. One for all pages: there is hardly room for two */
    int shown_by; /* so many pages that still stand */
    uint32_t missed_at;
    int side;
    char shown[24];  /* the song the page was built for */
    bool dressed, playing;
    float angle;     /* of what is drawn */
    int second;
    lv_obj_t *image, *arc, *line, *sub, *box;
    /* the hand */
    bool held;
    float x, y, speed;
    int64_t at;
} disc;

bool ui_disc_plays(void)
{
    foil_music_now_t now;
    foil_music_now(&now);
    return now.playing && !now.failed;
}

static uint16_t rgb(int r, int g, int b) { return (uint16_t) ((r >> 3) << 11 | (g >> 2) << 5 | b >> 3); }

/* Black, with its grooves and the light that lies across it. The same turned halfway round, so half of it is worked out. */
static void press_record(uint16_t *out, int side)
{
    static const float LIGHT[2][3] = {{0.7317f, -0.6816f, 46}, {0.5817f, 0.8134f, 20}}; /* where it falls, how bright */
    const float half = (float) side / 2, scale = 233.0f / half, label = LABEL / 2;
    for (int y = 0; y < side / 2; y++) {
        for (int x = 0; x < side; x++) {
            const float dx = ((float) x + .5f - half) * scale, dy = ((float) y + .5f - half) * scale;
            const float d2 = dx * dx + dy * dy;
            uint16_t c = 0;
            if (d2 < 234 * 234) {
                const float r = sqrtf(d2);
                /* A fine groove every few pixels, and two gaps between the songs. */
                const int fine = (int) (r * 10) % 26, wide = (int) (r * 10) % 114;
                float v = 22 + (fine < 13 ? fine : 26 - fine) * .55f + (wide < 57 ? wide : 114 - wide) * .06f;
                float shine = 0;
                for (int i = 0; i < 2; i++) {
                    const float a = (dx * LIGHT[i][0] + dy * LIGHT[i][1]) / (r + .01f), a2 = a * a, a4 = a2 * a2;
                    shine += LIGHT[i][2] * (i ? a4 * a4 * a4 * a4 : a4 * a4 * a4 * a2);
                }
                v += shine * (.75f + (float) (fine < 13 ? fine : 26 - fine) * .035f);
                if (fabsf(r - (label + (233 - label) * .55f)) < 1.5f || fabsf(r - (label + (233 - label) * .76f)) < 1.5f) v = 11;
                if (r > 222) v = 14;
                if (r < label + 4) v = 12;
                /* Dithered a little: sixteen shades of black would show their steps. */
                const int grey = (int) (v + (float) ((x * 5 + y * 3) & 7) * .9f);
                c = rgb(grey, grey, grey + 2);
            }
            out[y * side + x] = c;
            out[(side - 1 - y) * side + side - 1 - x] = c;
        }
    }
}

/* The cover on the record, turned; dimmed when the keys are on it. */
static void draw_label(void)
{
    const uint16_t *from = foil_music_disc(disc.shown);
    const int size = LABEL * disc.side / 466 & ~1, half = size / 2, left = disc.side / 2 - half;
    const float a = disc.angle * 3.14159265f / 180, step = (float) LABEL / (float) size;
    const int c = (int) (cosf(a) * step * 65536), s = (int) (sinf(a) * step * 65536);
    const uint32_t dim = disc.keys ? DIM : 256;
    for (int y = 0; y < size; y++) {
        const int dy = y - half, d2 = half * half - dy * dy;
        int reach = (int) sqrtf((float) (d2 > 0 ? d2 : 0));
        uint16_t *to = disc.plate + (size_t) (left + y) * (size_t) disc.side + left + half - reach;
        int u = (LABEL << 15) - reach * c + dy * s, v = (LABEL << 15) + reach * s + dy * c;
        for (int x = -reach; x < reach; x++, u += c, v -= s, to++) {
            const int middle = x * x + dy * dy;
            uint32_t p;
            if (middle < 64) {
                *to = rgb(14, 14, 16);
                continue;
            }
            if (from) {
                const unsigned px = (unsigned) u >> 16, py = (unsigned) v >> 16;
                p = from[(py < LABEL ? py : LABEL - 1) * LABEL + (px < LABEL ? px : LABEL - 1)];
            } else {
                /* A plain label with a lighter side, so that it is seen turning. */
                const int across = (u >> 16) - LABEL / 2;
                p = middle < 1600 || (across > -3 && across < 3) ? rgb(214, 152, 32) : rgb(255, 194, 61);
            }
            if (dim < 256) p = (((p & 0xf81f) * dim >> 8) & 0xf81f) | (((p & 0x07e0) * dim >> 8) & 0x07e0);
            *to = (uint16_t) p;
        }
    }
    if (!disc.image) return;
    const lv_area_t area = {.x1 = ui.x + left, .y1 = ui.y + left, .x2 = ui.x + left + size - 1, .y2 = ui.y + left + size - 1};
    lv_obj_invalidate_area(disc.image, &area);
}

/* The screen that came last is kept for the next one to come over (port_come). That is as large as the record, and can
 * be drawn once more. */
static bool have_record(int side)
{
    if (disc.pressed) return true;
    const size_t size = (size_t) side * (size_t) side * sizeof *disc.pressed;
    disc.pressed = foil_big_alloc(size);
    if (!disc.pressed) port_come_drop(), disc.pressed = foil_big_alloc(size);
    if (!disc.pressed) return false;
    press_record(disc.pressed, side);
    return true;
}

static void on_gone(lv_event_t *e) { (void) e, disc.shown_by--; }

static float angle_of(int ms) { return fmodf((float) ms * DEGREES_A_MS, 360); }

/* ------------------------------------------------------------------ the hand */

static void on_hand(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const float x = (float) p.x - (float) (ui.x + disc.side / 2), y = (float) p.y - (float) (ui.y + disc.side / 2);
    if (code == LV_EVENT_PRESSED) {
        disc.held = false;
        if (x * x + y * y < (float) (LABEL * LABEL / 4) * (float) disc.side * (float) disc.side / (466.0f * 466.0f)) return;
        disc.held = foil_music_grab();
        disc.x = x, disc.y = y, disc.speed = 0, disc.at = port_us();
    } else if (code == LV_EVENT_PRESSING && disc.held) {
        const int64_t now = port_us();
        const float seconds = (float) (now - disc.at) / 1000000;
        if (seconds < .008f) return;
        const float turned = atan2f(disc.x * y - disc.y * x, disc.x * x + disc.y * y) * 57.2958f;
        const float by = turned / (DEGREES_A_MS * 1000);
        disc.speed = disc.speed * .4f + by / seconds * .6f;
        foil_music_turn(by, disc.speed);
        disc.x = x, disc.y = y, disc.at = now;
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && disc.held) {
        disc.held = false;
        foil_music_let_go(disc.speed);
    }
}

/* ------------------------------------------------------------------ the pages */

static void list_page(void)
{
    const int count = foil_music_count();
    if (!foil_music_ready()) {
        ui_head("Music");
        ui_spinner(233, 233, 60);
        return;
    }
    if (!count) {
        ui_app_empty(&foil_icon_music, "No songs yet.\nPut MP3, Opus, FLAC or\nWAV files in the\nmusic folder");
        ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, K_AGAIN));
        ui_app_modes();
        return;
    }
    foil_music_now_t now;
    foil_music_now(&now);
    lv_obj_t *l = ui_list("Music");
    for (int i = 0; i < count && i < ROWS; i++) {
        const foil_song_t *s = foil_music_song(i);
        char time[24];
        snprintf(time, sizeof time, "%d:%02d", s->seconds / 60, s->seconds % 60);
        if (!strcmp(now.song.id, s->id)) ui_lead(&foil_icon_play);
        UI_AS_IS(ui_row(l, s->title, time, ACT(A_TOOL, K_SONG + i)));
    }
    ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, K_AGAIN));
    ui_app_modes();
}

/* `image` NULL: two bars, for pause. `way`: a bar stands beside the triangle, on the side it points to. */
static void round_key(lv_obj_t *on, int x, int size, uint32_t color, const lv_image_dsc_t *image, uint32_t ink, int key, int way)
{
    lv_obj_t *b = ui_box(on, LABEL / 2 + x - size / 2, LABEL / 2 - size / 2, size, size, color, R_PILL);
    ui_press(b, BUTTER_DOWN, ACT(A_TOOL, key));
    for (int side = -1; !image && side <= 1; side += 2) lv_obj_align(ui_box(b, 0, 0, 9, 30, ink, 3), LV_ALIGN_CENTER, P(side * 9), 0);
    if (!image) return;
    lv_obj_t *i = ui_icon(b, image, ink);
    lv_obj_align(i, LV_ALIGN_CENTER, P(way ? -way * 2 : 2), 0);
    if (!way) return;
    if (way < 0) lv_image_set_rotation(i, 1800);
    lv_obj_align(ui_box(b, 0, 0, 4, 20, ink, 2), LV_ALIGN_CENTER, P(way * 11), 0);
}

static void disc_page(const foil_music_now_t *now)
{
    disc.side = ui.stage;
    if (!have_record(disc.side)) {
        /* Something else holds it for the moment. It plays meanwhile, and the tick tries again. */
        disc.missed_at = lv_tick_get();
        UI_AS_IS(ui_words(190, 300, now->song.title, ui.T->ink));
        ui_spinner(233, 290, 40);
        ui_rim_tab(false, &foil_icon_bars, ACT(A_TOOL, K_LIST));
        return;
    }
    disc.plate = disc.pressed;
    disc.image = ui_canvas(ui.root, disc.plate, disc.side, disc.side);
    disc.shown_by++;
    lv_obj_add_event_cb(disc.image, on_gone, LV_EVENT_DELETE, NULL);
    lv_obj_set_pos(disc.image, ui.x, ui.y);
    lv_obj_add_flag(disc.image, LV_OBJ_FLAG_CLICKABLE);
    /* A turn is no swipe; one that begins on the cover still is. */
    lv_obj_add_event_cb(disc.image, on_hand, LV_EVENT_ALL, NULL);
    lv_obj_remove_flag(disc.image, LV_OBJ_FLAG_GESTURE_BUBBLE);

    disc.arc = lv_arc_create(ui.root);
    lv_obj_remove_style_all(disc.arc);
    lv_obj_remove_flag(disc.arc, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(disc.arc, P(456), P(456));
    lv_obj_center(disc.arc);
    lv_arc_set_rotation(disc.arc, 270);
    lv_arc_set_bg_angles(disc.arc, 0, 360);
    lv_arc_set_range(disc.arc, 0, 3600);
    lv_obj_set_style_arc_width(disc.arc, P(6), LV_PART_MAIN);
    lv_obj_set_style_arc_color(disc.arc, C(0x34343a), LV_PART_MAIN);
    lv_obj_set_style_arc_width(disc.arc, P(6), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(disc.arc, C(BUTTER), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(disc.arc, true, LV_PART_INDICATOR);

    UI_AS_IS(disc.line = ui_line(356, 300, now->song.title, &foil_bold_25, 0xf4f4f6));
    UI_AS_IS(disc.sub = ui_line(392, 240, now->song.artist, &foil_text_20, 0xa8a8b0));

    /* The cover takes a press, and with the keys on it they do. */
    disc.box = ui_box(ui.root, (466 - LABEL) / 2, (466 - LABEL) / 2, LABEL, LABEL, 0, R_PILL);
    lv_obj_set_style_bg_opa(disc.box, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(disc.box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(disc.box, ui_on_action, LV_EVENT_CLICKED, ACT(A_TOOL, K_LIST + 1000));
    if (disc.keys) {
        round_key(disc.box, 0, 78, BUTTER, now->playing ? NULL : &foil_icon_play, INK, K_TOGGLE, 0);
        round_key(disc.box, -76, 56, 0x2c2c32, &foil_icon_play, 0xffffff, K_BACK, -1);
        round_key(disc.box, 76, 56, 0x2c2c32, &foil_icon_play, 0xffffff, K_NEXT, 1);
    }
    ui_rim_tab(false, &foil_icon_bars, ACT(A_TOOL, K_LIST));
}

static void show_time(const foil_music_now_t *now)
{
    const int all = now->song.seconds * 1000;
    if (disc.arc) lv_arc_set_value(disc.arc, all > 0 ? (int32_t) ((int64_t) (now->ms < all ? now->ms : all) * 3600 / all) : 0);
    if (!disc.sub || !disc.keys || disc.second == now->ms / 1000) return;
    disc.second = now->ms / 1000;
    char words[32];
    snprintf(words, sizeof words, "%d:%02d / %d:%02d", disc.second / 60, disc.second % 60, now->song.seconds / 60, now->song.seconds % 60);
    lv_label_set_text(disc.sub, words);
}

void ui_disc_screen(void)
{
    foil_music_open();
    if (!disc.asked) disc.asked = disc.list = true;
    foil_music_now_t now;
    foil_music_now(&now);
    disc.image = disc.arc = disc.line = disc.sub = disc.box = NULL;
    disc.plate = NULL;
    disc.held = false;
    snprintf(disc.shown, sizeof disc.shown, "%s", now.song.id);
    disc.playing = now.playing;
    disc.second = -1;
    if (disc.list || !now.song.id[0]) return list_page();
    disc_page(&now);
    if (!disc.plate) return;
    disc.dressed = foil_music_disc(disc.shown) != NULL;
    disc.angle = angle_of(now.ms);
    draw_label();
    show_time(&now);
}

void ui_disc_open(const char *file)
{
    snprintf(disc.want, sizeof disc.want, "%s", file);
    disc.asked = disc.list = true;
    disc.keys = false;
    foil_music_open();
    foil_music_refresh();
    ui_app_show(&ui_app_music);
}

void ui_disc_key(int n)
{
    disc.keys_since = lv_tick_get();
    if (n >= K_LIST + 1000) {
        disc.keys = !disc.keys;
    } else if (n >= K_SONG) {
        foil_music_play(n - K_SONG);
        disc.list = disc.keys = false;
        return ui_go(S_APP), ui_again();
    } else if (n == K_TOGGLE) {
        foil_music_toggle();
    } else if (n == K_BACK || n == K_NEXT) {
        foil_music_step(n == K_NEXT ? 1 : -1);
        return; /* the tick sees the other song */
    } else if (n == K_LIST) {
        disc.list = true;
    } else if (n == K_AGAIN) {
        foil_music_refresh();
    }
    ui_again();
}

bool ui_disc_back(void)
{
    foil_music_now_t now;
    foil_music_now(&now);
    /* From the list to the record that plays, and from there out. */
    if (!disc.list || !now.playing) return false;
    disc.list = false;
    ui_again();
    return true;
}

void ui_disc_tick(bool showing)
{
    const int news = foil_music_tick();
    if (!showing) {
        disc.image = disc.arc = disc.line = disc.sub = disc.box = NULL;
        disc.plate = NULL;
        if (!disc.shown_by) foil_big_free(disc.pressed), disc.pressed = NULL;
        return;
    }
    if (disc.want[0] && foil_music_ready()) {
        const int at = foil_music_find(disc.want);
        disc.want[0] = 0;
        if (at >= 0) {
            foil_music_play(at);
            disc.list = false;
        }
        return ui_again();
    }
    foil_music_now_t now;
    foil_music_now(&now);
    if (disc.list || !disc.plate) {
        const bool missed = !disc.list && now.song.id[0] && !port_revealing() && lv_tick_elaps(disc.missed_at) > AGAIN_MS;
        if (missed || news & FOIL_MUSIC_NEWS) ui_again();
        return;
    }
    if (strcmp(now.song.id, disc.shown) || (disc.keys && now.playing != disc.playing)) return ui_again();
    if (disc.keys && now.playing && lv_tick_elaps(disc.keys_since) > KEYS_MS) {
        disc.keys = false;
        return ui_again();
    }
    if (ui_dark || port_revealing() || lv_tick_elaps(disc.drawn_at) < FRAME_MS) return;
    const bool dressed = foil_music_disc(disc.shown) != NULL;
    const float angle = angle_of(now.ms);
    if (dressed == disc.dressed && fabsf(angle - disc.angle) < .5f) return;
    disc.drawn_at = lv_tick_get();
    disc.dressed = dressed;
    disc.angle = angle;
    draw_label();
    show_time(&now);
}
#else
bool ui_disc_plays(void) { return false; }
void ui_disc_open(const char *file) { (void) file; }
#endif
