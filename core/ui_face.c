/*
 * The lock screens. Each is drawn once and then touched once a minute; in between a cat
 * blinks or yawns, lights run round the rim, and it rains, snows or glints as it does outside. Left to rest, the picture drifts a few
 * dots so the glass wears evenly.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "backdrop.h"
#include "cat_picture.h"
#include "hub.h"
#include "hub_blue.h"
#include "music.h"
#include "radio.h"
#include "ui_face_art.h"
#include "ui_kit.h"
#include "weather.h"

#define QUIET 0xa9a8a3
#define PALE 0xf2f1ee
#define TRACK 0x1c1c22
#define KEY 0x303037 /* a key that is off, and the same one held */
#define KEY_DOWN 0x4a4a54

/* Kept by number in the settings. */
enum { F_DIGITS, F_HIPHOP, F_HANDS, F_WEATHER, F_TOWER, F_ORBIT, F_HOURS, F_AIR, F_ART = UI_FACE_ART, F_OWN = F_ART + ART_COUNT, F_RADIO };
_Static_assert(F_AIR + 1 == F_ART && F_RADIO == FOIL_LOCKS - 1, "every lock screen has a number and a name");
static bool is_art(int kind) { return kind >= F_ART && kind < F_OWN; }
static const char *const NAMES[FOIL_LOCKS] = {"Digits", "hiphop", "Hands", "Weather clock", "Tall digits", "Orbit", "Hourly sky", "Air",
    "Orb radar", "Light core", "Energy cells", "Sonar", "Old radar", "Ancient stone", "Toy capsule", "Cockpit", "Compass", "Tracking scope", "Mini map", "Cassette", "Turntable", "Silver medal", "Live sky", "My photo or GIF", "Speaker"};
static const char *const DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};

/* What changes with the minute. Whatever a face does not have stays NULL. */
typedef struct {
    bool is_song, playing, waiting, failed;
    char name[120];
} heard_t;

static struct {
    lv_obj_t *all, *hour, *minute, *date, *half, *side[2], *hands[2], *ring;
    int kind, shown, sky;
    bool resting, choosing;
    /* What moves by itself on the plainer ones: lights that run round the rim, and what falls from the sky. */
    lv_timer_t *alive;
    lv_obj_t *bead[4], *bit[14];
    int far, beads, bits, fall;
    uint32_t began;
    /* The key of what is heard, and what it was drawn from. */
    lv_obj_t *radio, *said; /* the latter on the face that is a radio itself */
    heard_t heard;
    lv_obj_t *sheet;        /* all of its keys, while it is open, and when one was last pressed */
    uint32_t sheet_at;
} f;

const char *ui_face_name(int which) { return which >= 0 && which < FOIL_LOCKS ? NAMES[which] : "No clock"; }

static lv_obj_t *at(lv_obj_t *o, int x, int y)
{
    lv_obj_align(o, LV_ALIGN_CENTER, P(x), P(y));
    return o;
}

/* Battery, Bluetooth and Wi-Fi, the same status marks on every face. */
static lv_obj_t *state_row(uint32_t ink)
{
    bool charging = false;
    const int battery = ui_battery_now(&charging);
    lv_obj_t *row = ui_group(f.all, 10);
    if (battery >= 0) ui_battery_told(row, battery, charging, ink);
    if (foil_blue_known() || foil_blue_state() == FOIL_BLUE_PAIRING || foil_blue_state() == FOIL_BLUE_ASKING) ui_icon(row, &foil_icon_blue, ink);
    if (foil_wifi_state() == FOIL_WIFI_UP) ui_icon(row, &foil_icon_wifi, ink);
    return row;
}

/* The battery by itself, where there is no room for more. */
static lv_obj_t *battery_mark(uint32_t ink)
{
    bool charging = false;
    const int battery = ui_battery_now(&charging);
    lv_obj_t *row = ui_group(f.all, 4);
    if (battery >= 0) ui_battery_told(row, battery, charging, ink);
    return row;
}

/* The sky, how warm it is, and the day's reach. NULL while nothing is known. */
static lv_obj_t *weather_row(uint32_t ink, uint32_t quiet)
{
    foil_weather_t w;
    char words[24];
    if (!foil_settings.sky || !foil_weather(&w)) return NULL;
    lv_obj_t *row = ui_group(f.all, 8);
    ui_picture(row, ui_sky(w.sky, true));
    snprintf(words, sizeof words, "%d°", w.temp);
    ui_text(row, words, &foil_bold_25, ink);
    snprintf(words, sizeof words, "%d° / %d°", w.low, w.high);
    ui_text(row, words, &foil_text_20, quiet);
    return row;
}

/* The time on one line: pale hours, butter minutes. */
static lv_obj_t *time_row(int size, uint32_t ink, uint32_t second)
{
    lv_obj_t *row = ui_group(f.all, 2);
    f.hour = ui_text(row, "", ui_font(size), ink);
    lv_obj_t *colon = ui_text(row, ":", ui_font(size), ink);
    lv_obj_set_style_text_opa(colon, 110, 0);
    lv_obj_set_style_translate_y(colon, -P(size / 14), 0);
    f.minute = ui_text(row, "", ui_font(size), second);
    return row;
}

/* The sky as it is, small, and how warm. */
static lv_obj_t *sky_mark(lv_obj_t *row, const foil_weather_t *w, uint32_t ink)
{
    char words[12];
    lv_obj_t *mark = ui_group(row, 4);
    ui_picture(mark, ui_sky(w->sky, true));
    snprintf(words, sizeof words, "%d°", w->temp);
    ui_text(mark, words, &foil_text_20, ink);
    return mark;
}

/* Which half of the day it is on a small label, and the date: either, both or none, as the settings say. */
static void day_row(int y, const lv_font_t *font, uint32_t ground, uint32_t on_it, uint32_t ink)
{
    foil_weather_t w;
    /* Where the weather has no line of its own it stands behind the date. */
    const bool sky = (f.kind == F_ORBIT || (f.kind >= F_ART && f.kind != F_ART + ART_SKY)) && foil_settings.sky && foil_weather(&w);
    if (!foil_settings.ampm && !foil_settings.date && !sky) return;
    lv_obj_t *row = at(ui_group(f.all, 8), 0, y);
    if (foil_settings.ampm) f.half = lv_obj_get_child(ui_chip(row, "AM", ground, on_it), 0);
    if (foil_settings.date) f.date = ui_text(row, "", font, ink);
    if (sky) sky_mark(row, &w, ink);
}

/* ------------------------------------------------------------------ hiphop: Moni, on the whole glass */

static struct {
    lv_obj_t *image;
    lv_timer_t *alive;
    int step;
    const struct move *move;
} cat;

/* His eyes are thick bars and are shut only for the moment of a blink, whatever else he does.
 * What he does, a part at a time, and how long each is held. The first is the wait before. */
struct move {
    int count;
    struct { uint8_t part; int16_t ms; } steps[8];
};
static const struct move BLINK = {3, {{MONI_EYES_HALF, 50}, {MONI_EYES_SHUT, 90}, {MONI_EYES_OPEN, 0}}};
static const struct move YAWN = {4, {{MONI_MOUTH_HALF, 90}, {MONI_MOUTH_OPEN, 900}, {MONI_MOUTH_HALF, 90}, {MONI_MOUTH_SHUT, 0}}};

/* Only the part that changes is drawn again. */
static void cat_wear(int part)
{
    const foil_part_t *p = &foil_moni[part];
    if (!foil_cat_picture(p)) return;
    lv_area_t image;
    lv_obj_get_coords(cat.image, &image);
    lv_area_t box = {image.x1 + P(p->x) - 1, image.y1 + P(p->y) - 1, image.x1 + P(p->x + p->w) + 1, image.y1 + P(p->y + p->h) + 1};
    lv_obj_invalidate_area(cat.image, &box);
}

static void cat_lives(lv_timer_t *t)
{
    if (!cat.move) {
        cat.move = lv_rand(0, 7) ? &BLINK : &YAWN;
        cat.step = 0;
    }
    cat_wear(cat.move->steps[cat.step].part);
    const int hold = cat.move->steps[cat.step].ms;
    if (++cat.step == cat.move->count) cat.move = NULL;
    lv_timer_set_period(t, cat.move ? (uint32_t) hold : lv_rand(2400, 6000));
}

static void cat_gone(lv_event_t *e)
{
    /* The next screen may already hold a cat of its own. */
    if (lv_event_get_target(e) != cat.image) return;
    if (cat.alive) lv_timer_delete(cat.alive);
    memset(&cat, 0, sizeof cat);
    foil_cat_picture_free();
}

static void face_digits(void);
static void face_hiphop(void)
{
    const bool held = cat.image != NULL; /* by the screen that goes */
    if (cat.alive) lv_timer_delete(cat.alive);
    memset(&cat, 0, sizeof cat);
    const lv_image_dsc_t *picture = foil_cat_picture_dsc();
    if (!picture || !foil_cat_picture(&foil_moni[MONI_FACE])) {
        /* Without his cap the time would be black on black: then the plain clock, and he is asked for again. */
        if (!held) foil_cat_picture_free();
        return face_digits();
    }
    cat.image = lv_image_create(f.all);
    lv_obj_add_event_cb(cat.image, cat_gone, LV_EVENT_DELETE, NULL);
    lv_image_set_src(cat.image, picture);
    lv_image_set_pivot(cat.image, 0, 0);
    if (ui.stage != BASE) lv_image_set_scale(cat.image, (uint32_t) (ui.stage * 256 / BASE));
    /* On his cap, which is butter from the top of the glass to his brow. */
    foil_weather_t w;
    const bool has_sky = foil_settings.sky && foil_weather(&w);
    if (has_sky) {
        char deg[16];
        snprintf(deg, sizeof deg, "%d°", w.temp);
        at(time_row(74, INK, INK), -32, -134);
        lv_obj_t *temp = ui_group(f.all, 4);
        ui_picture(temp, ui_sky(w.sky, true));
        ui_text(temp, deg, &foil_bold_25, INK);
        at(temp, 114, -130);
    } else {
        at(time_row(80, INK, INK), 0, -134);
    }
    day_row(-190, &foil_text_20, INK, BUTTER, INK);
    at(state_row(0xe6e4df), 0, 196);
    if (!ui_frozen()) cat.alive = lv_timer_create(cat_lives, 1500, NULL);
}

/* ------------------------------------------------------------------------- the plainer ones */

static void face_digits(void)
{
    day_row(-118, ui_font(27), BUTTER, INK, QUIET);
    at(time_row(118, PALE, BUTTER), 0, -24);
    lv_obj_t *sky = weather_row(PALE, QUIET);
    if (sky) at(sky, 0, 78);
    at(state_row(QUIET), 0, sky ? 126 : 96);
    const char *game = ui_waiting_game();
    if (!game) return;
    /* A game that waits to be gone back to. */
    lv_obj_t *chip;
    UI_AS_IS(chip = ui_chip(f.all, game, TRACK, QUIET));
    lv_obj_t *words = lv_obj_get_child(chip, 0);
    lv_obj_set_style_max_width(words, P(190), 0);
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(words, lv_font_get_line_height(&foil_text_20));
    at(chip, 0, 168);
}

static void face_weather(void)
{
    foil_weather_t w;
    char words[48];
    at(time_row(62, PALE, BUTTER), 0, 102);
    day_row(152, &foil_text_20, BUTTER, INK, QUIET);
    at(state_row(QUIET), 0, 188);
    if (!foil_weather(&w)) {
        at(ui_picture(f.all, ui_sky(SKY_PARTLY, false)), 0, -100);
        at(ui_text(f.all, "No weather yet", &foil_text_20, QUIET), 0, -20);
        return;
    }
    at(ui_picture(f.all, ui_sky(w.sky, false)), 0, -152);
    snprintf(words, sizeof words, "%d°", w.temp);
    at(ui_text(f.all, words, ui_font(84), PALE), 8, -58);
    snprintf(words, sizeof words, "%s  %d° / %d°", ui_word(ui_sky_words(w.sky)), w.low, w.high);
    at(ui_text(f.all, words, &foil_bold_25, QUIET), 0, 18);
}

static void face_tower(void)
{
    foil_weather_t w;
    char words[16];
    f.hour = at(ui_text(f.all, "", ui_font(196), PALE), 0, -88);
    f.minute = at(ui_text(f.all, "", ui_font(196), BUTTER), 0, 88);
    /* What is left of the glass, either side. */
    if (foil_settings.date) {
        f.side[0] = at(ui_text(f.all, "", &foil_bold_25, PALE), -184, -16);
        f.side[1] = at(ui_text(f.all, "", &foil_text_20, QUIET), -184, 14);
    }
    if (foil_settings.ampm) f.half = lv_obj_get_child(at(ui_chip(f.all, "AM", BUTTER, INK), -184, foil_settings.date ? -54 : 0), 0);
    if (foil_settings.sky && foil_weather(&w)) {
        at(ui_picture(f.all, ui_sky(w.sky, true)), 184, -18);
        snprintf(words, sizeof words, "%d°", w.temp);
        at(ui_text(f.all, words, &foil_bold_25, PALE), 186, 16);
    }
    at(battery_mark(QUIET), 182, 50);
}

/* A line from one distance off the middle to another, at so many degrees past twelve. */
static void spoke(lv_obj_t *line, lv_point_precise_t *ends, int degrees, int from, int to)
{
    for (int i = 0; i < 2; i++) {
        const int far = P(i ? to : from);
        ends[i].x = ui.stage / 2 + far * lv_trigo_sin((int16_t) degrees) / 32767;
        ends[i].y = ui.stage / 2 - far * lv_trigo_cos((int16_t) degrees) / 32767;
    }
    lv_line_set_points(line, ends, 2);
}

static lv_obj_t *line(int thick, uint32_t color)
{
    lv_obj_t *l = lv_line_create(f.all);
    lv_obj_set_size(l, ui.stage, ui.stage);
    lv_obj_set_style_line_width(l, P(thick), 0);
    lv_obj_set_style_line_color(l, C(color), 0);
    lv_obj_set_style_line_rounded(l, true, 0);
    return l;
}

/* Two hands on the whole glass, with the hours out at its rim. */
static void face_hands(void)
{
    static lv_point_precise_t marks[12][2];
    foil_weather_t w;
    for (int i = 0; i < 12; i++) spoke(line(i % 3 ? 5 : 9, i % 3 ? 0x55555c : PALE), marks[i], i * 30, i % 3 ? 210 : 192, 224);
    day_row(92, &foil_text_20, BUTTER, INK, QUIET);
    if (foil_settings.sky && foil_weather(&w)) {
        char words[8];
        lv_obj_t *sky = ui_group(f.all, 8);
        ui_picture(sky, ui_sky(w.sky, true));
        snprintf(words, sizeof words, "%d°", w.temp);
        ui_text(sky, words, &foil_bold_25, PALE);
        at(sky, 0, -98);
    }
    at(state_row(QUIET), 0, 128);
    f.hands[0] = line(18, PALE);
    f.hands[1] = line(10, BUTTER);
    at(ui_box(f.all, 0, 0, 30, 30, BUTTER, R_PILL), 0, 0);
    at(ui_box(f.all, 0, 0, 10, 10, NIGHT, R_PILL), 0, 0);
}

/* The hour fills the rim, minute by minute. */
static void face_orbit(void)
{
    f.ring = lv_arc_create(f.all);
    lv_obj_remove_style_all(f.ring); /* or the light ground of LVGL's own look comes with it */
    lv_obj_set_style_arc_rounded(f.ring, false, LV_PART_INDICATOR);
    lv_obj_remove_flag(f.ring, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(f.ring, ui.stage, ui.stage);
    lv_obj_center(f.ring);
    lv_arc_set_rotation(f.ring, 270);
    lv_arc_set_bg_angles(f.ring, 0, 360);
    lv_arc_set_range(f.ring, 0, 60);
    lv_obj_set_style_arc_width(f.ring, P(26), 0);
    lv_obj_set_style_arc_color(f.ring, C(TRACK), 0);
    lv_obj_set_style_arc_width(f.ring, P(26), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(f.ring, C(BUTTER), LV_PART_INDICATOR);
    f.hour = at(ui_text(f.all, "", ui_font(196), PALE), 0, -34);
    f.minute = at(ui_text(f.all, "", ui_font(62), BUTTER), 0, 84);
    day_row(134, &foil_text_20, BUTTER, INK, QUIET);
    at(state_row(QUIET), 0, 168);
}

/* False, and a word about it, when there is no weather to show. */
static bool sky_known(foil_weather_t *w)
{
    if (foil_weather(w)) return true;
    at(ui_picture(f.all, ui_sky(SKY_PARTLY, false)), 0, -100);
    at(ui_text(f.all, "No weather yet", &foil_text_20, QUIET), 0, -20);
    at(time_row(62, PALE, BUTTER), 0, 102);
    day_row(152, &foil_text_20, BUTTER, INK, QUIET);
    at(state_row(QUIET), 0, 188);
    return false;
}

/* Now on top, the next hours in a row across the widest of the glass. */
static void face_hours(void)
{
    foil_weather_t w;
    char words[24];
    if (!sky_known(&w)) return;
    at(state_row(QUIET), 0, -204);
    lv_obj_t *now = ui_group(f.all, 10);
    ui_picture(now, ui_sky(w.sky, false));
    snprintf(words, sizeof words, "%d°", w.temp);
    ui_text(now, words, ui_font(84), PALE);
    at(now, 0, -126);
    lv_obj_t *band = at(ui_box(f.all, 0, 0, BASE, 128, TRACK, 0), 0, 8);
    for (int i = 0; i < FOIL_HOURS; i++) {
        const int x = (i * 2 - FOIL_HOURS + 1) * 50;
        snprintf(words, sizeof words, ui_word("%d:00"), w.next[i].hour);
        lv_obj_align(ui_text(band, words, &foil_text_20, QUIET), LV_ALIGN_CENTER, P(x), P(-40));
        lv_obj_align(ui_picture(band, ui_sky(w.next[i].sky, true)), LV_ALIGN_CENTER, P(x), P(-4));
        snprintf(words, sizeof words, "%d°", w.next[i].temp);
        lv_obj_align(ui_text(band, words, &foil_bold_25, PALE), LV_ALIGN_CENTER, P(x), P(38));
    }
    at(time_row(62, PALE, BUTTER), 0, 112);
    day_row(160, &foil_text_20, BUTTER, INK, QUIET);
}

/* The glass in four, a thing about the air in each, and the time where they meet. */
static void face_air(void)
{
    foil_weather_t w;
    if (!sky_known(&w)) return;
    const struct { const char *name, *form; int value; uint32_t color; const lv_image_dsc_t *icon; } four[4] = {
        {"Feels", "%d°", w.feels, BUTTER, &foil_icon_warm}, {"Rain", "%d%%", w.rain, 0x7cc4f4, &foil_icon_rain},
        {"Humidity", "%d%%", w.humidity, 0x7fd6a8, &foil_icon_drop}, {"Wind", "%dkm/h", w.wind, PALE, &foil_icon_wind}};
    at(ui_box(f.all, 0, 0, 4, BASE, TRACK, 0), 0, 0);
    at(ui_box(f.all, 0, 0, BASE, 4, TRACK, 0), 0, 0);
    for (int i = 0; i < 4; i++) {
        char words[16];
        const int x = i % 2 ? 98 : -98, y = i / 2 ? 106 : -106;
        snprintf(words, sizeof words, four[i].form, four[i].value);
        at(ui_text(f.all, words, ui_font(i == 3 ? 34 : 50), four[i].color), x, y + (i / 2 ? 0 : 4));
        lv_obj_t *name = ui_group(f.all, 5);
        ui_icon(name, four[i].icon, four[i].color);
        ui_text(name, four[i].name, &foil_text_20, QUIET);
        at(name, x, y + (i / 2 ? 42 : -38));
    }
    at(ui_box(f.all, 0, 0, 100, 34, NIGHT, R_PILL), 0, -206);
    at(state_row(QUIET), 0, -204);
    const bool day = foil_settings.ampm || foil_settings.date;
    at(ui_box(f.all, 0, 0, day ? 244 : 196, day ? 120 : 104, NIGHT, R_PILL), 0, 0);
    at(time_row(62, PALE, BUTTER), 0, day ? 16 : 0);
    day_row(-34, &foil_text_20, BUTTER, INK, QUIET);
}

/* The front of a portable: a tap on its speaker plays the station that was heard last. */
static void face_radio(void)
{
    ui_box(f.all, 0, 0, BASE, BASE, BUTTER, 0);
    lv_obj_t *speaker = ui_speaker(f.all, BASE / 2, 274, 100);
    if (speaker) ui_press(speaker, BUTTER, ACT(A_LISTEN, 0));
    day_row(-176, &foil_text_20, INK, BUTTER, INK);
    at(time_row(88, INK, INK), 0, -112);
    f.said = ui_text(f.all, "", &foil_bold_25, INK);
    lv_obj_set_style_max_width(f.said, P(270), 0);
    lv_label_set_long_mode(f.said, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_height(f.said, lv_font_get_line_height(&foil_bold_25));
    at(f.said, 0, 165);
    at(state_row(INK), 0, 197);
}

static void face_art(int kind)
{
    const ui_art_words_t *on = ui_art_words(kind);
    if (!ui_art_begin(f.all, kind, f.resting)) return face_digits();
    at(time_row(on->size, on->ink, on->second), 0, on->y);
    if (kind == ART_SKY) {
        foil_weather_t w;
        char words[64];
        if (foil_weather(&w)) snprintf(words, sizeof words, "%d°  %s  %d° / %d°", w.temp, ui_word(ui_sky_words(w.sky)), w.low, w.high);
        else snprintf(words, sizeof words, "%s", ui_word("No weather yet"));
        at(ui_text(f.all, words, &foil_bold_25, PALE), 0, 70);
    }
    const bool narrow = kind == ART_CORE || kind == ART_SONAR || kind == ART_RECORD;
    if (narrow) {
        /* Inside a disc there is no room for both side by side. */
        if (foil_settings.ampm) f.half = lv_obj_get_child(at(ui_chip(f.all, "AM", on->second, kind == ART_SONAR ? INK : PALE), 0, -57), 0);
        if (foil_settings.date) f.date = at(ui_text(f.all, "", &foil_text_20, on->quiet), 0, on->day);
        foil_weather_t w;
        if (foil_settings.sky && foil_weather(&w)) at(sky_mark(f.all, &w, on->quiet), 0, foil_settings.date ? on->day + 29 : on->day);
    } else day_row(on->day, &foil_text_20, on->second, kind == ART_CAPSULE || kind == ART_TAPE ? PALE : INK, on->quiet);
    /* The battery is on every one of them, where the picture leaves room. */
    static const int16_t STATE[ART_COUNT] = {[ART_ORBS] = 168, [ART_CORE] = -89, [ART_CELLS] = 92, [ART_SONAR] = -84, [ART_GLOW] = 94, [ART_STONE] = 98, [ART_CAPSULE] = 154, [ART_PLANE] = 154,
        [ART_COMPASS] = 166, [ART_SCOPE] = 180, [ART_MAP] = 170, [ART_TAPE] = 203, [ART_RECORD] = -76, [ART_MEDAL] = 190, [ART_SKY] = 106};
    at(narrow ? battery_mark(on->quiet) : state_row(on->quiet), 0, STATE[kind]);
}

/* ------------------------------------------------------------------------- a picture of one's own */

static struct { lv_obj_t *image, *words; lv_timer_t *alive; lv_image_dsc_t dsc[2]; int at; } own;

static void own_show(const uint16_t *px)
{
    lv_image_dsc_t *d = &own.dsc[own.at ^= 1]; /* another one each time, or it would be taken for the same picture */
    *d = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565, .w = BASE, .h = BASE, .stride = BASE * 2}, .data_size = BASE * BASE * 2, .data = (const uint8_t *) px};
    lv_image_set_src(own.image, d);
}
static void own_step(lv_timer_t *t)
{
    (void) t;
    const uint16_t *px = foil_backdrop_new();
    if (px) own_show(px);
    if (own.words && (px || foil_backdrop_failed())) {
        if (px) lv_obj_add_flag(own.words, LV_OBJ_FLAG_HIDDEN);
        else lv_label_set_text(own.words, ui_word("This picture cannot be shown.\nIt may be too large."));
    }
}
static void own_gone(lv_event_t *e)
{
    /* The next screen may already show it. */
    if (lv_event_get_target(e) != own.image) return;
    if (own.alive) lv_timer_delete(own.alive);
    memset(&own, 0, sizeof own);
    foil_backdrop_close();
}
static void face_own(bool choosing)
{
    if (own.alive) lv_timer_delete(own.alive);
    memset(&own, 0, sizeof own);
    if (!foil_backdrop_count(choosing)) {
        foil_backdrop_close();
        if (!choosing) return face_digits();
        lv_obj_t *words = at(ui_text(f.all, "Send a photo or GIF\nfrom your phone", &foil_bold_25, PALE), 0, -60);
        lv_obj_set_style_text_align(words, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_t *send = at(ui_box(f.all, 0, 0, 190, 64, BUTTER, R_PILL), 0, 34);
        ui_press(send, BUTTER_DOWN, ACT(A_OWN, 1));
        lv_obj_t *in = ui_group(send, 8);
        ui_icon(in, &foil_icon_phone, INK);
        ui_text(in, "Send", &foil_bold_25, INK);
        lv_obj_center(in);
        return;
    }
    if (foil_backdrop_find(foil_settings.gif) < 0) snprintf(foil_settings.gif, sizeof foil_settings.gif, "%s", foil_backdrop_name(0));
    own.image = lv_image_create(f.all);
    lv_obj_add_event_cb(own.image, own_gone, LV_EVENT_DELETE, NULL);
    lv_image_set_pivot(own.image, 0, 0);
    if (ui.stage != BASE) lv_image_set_scale(own.image, (uint32_t) (ui.stage * 256 / BASE));
    foil_backdrop_open(foil_settings.gif, BASE, f.resting || ui_frozen());
    const uint16_t *px = foil_backdrop_new();
    if (!px) px = foil_backdrop_now();
    if (px) own_show(px);
    else own.words = at(ui_text(f.all, "Opening", &foil_text_20, QUIET), 0, -40), lv_obj_set_style_text_align(own.words, LV_TEXT_ALIGN_CENTER, 0);
    own.alive = lv_timer_create(own_step, 20, NULL);
    at(time_row(84, 0xffffff, 0xffe27a), 0, 88);
    day_row(144, &foil_text_20, BUTTER, INK, 0xffffff);
    at(state_row(0xffffff), 0, 180);
}

/* -------------------------------------------------------------------------- what moves on the plainer ones */

static void place(lv_obj_t *o, float deg, int far)
{
    lv_obj_align(o, LV_ALIGN_CENTER, (int) lroundf(sinf(deg * .0174533f) * (float) P(far)), (int) lroundf(-cosf(deg * .0174533f) * (float) P(far)));
}

static void lives(lv_timer_t *timer)
{
    lv_timer_set_period(timer, ui_frame_ms(40, 0));
    const float t = (float) lv_tick_elaps(f.began) / 1000.f;
    if (f.beads) {
        /* The large one is the second hand. The others run round the other way and draw together and apart. */
        static int second = -1;
        static uint32_t turned;
        const int now = ui_time().tm_sec;
        if (now != second) second = now, turned = lv_tick_get();
        place(f.bead[0], (float) now * 6 + 6 * (float) LV_MIN(lv_tick_elaps(turned), 1000) / 1000.f, f.far);
        for (int i = 1; i < f.beads; i++) place(f.bead[i], 360 - fmodf(t * 72, 360) + (float) i * (16 + 12 * sinf(t * 1.7f)), f.far);
    }
    for (int i = 0; i < f.bits; i++) {
        const int seed = i * 7919 % 1000;
        if (f.fall == SKY_CLEAR || f.fall == SKY_NIGHT || f.fall == SKY_PARTLY) {
            /* Glints that come and go where they are. */
            const float lit = sinf(t * (1.2f + (float) (i % 5) * .35f) + (float) i * 2.1f);
            /* In steps the eye does not see: one that stays as it was, or is out, is not sent to the glass again. */
            const lv_opa_t now = (lv_opa_t) (lit > 0 ? (int) (lit * 15) * 15 : 0);
            if (lv_obj_get_style_bg_opa(f.bit[i], 0) != now) lv_obj_set_style_bg_opa(f.bit[i], now, 0);
            continue;
        }
        const bool rain = f.fall == SKY_RAIN || f.fall == SKY_STORM, snow = f.fall == SKY_SNOW;
        const float k = fmodf(t * (rain ? 1.1f + (float) (i % 4) * .16f : snow ? .17f + (float) (i % 4) * .04f : .06f + (float) (i % 3) * .02f) + (float) seed / 1000, 1);
        if (rain || snow) lv_obj_set_pos(f.bit[i], P(20 + i * 31 + (snow ? (int) (sinf(t * 1.6f + (float) i) * 12) : (int) (k * 30))), P((int) (k * 500) - 24));
        else lv_obj_set_pos(f.bit[i], P((int) (k * 640) - 120), P(30 + i * 397 % 400)); /* cloud and fog go by */
    }
}
static void life_gone(lv_event_t *e)
{
    /* The next screen may already hold lights of its own. */
    if (lv_event_get_target(e) != f.all || !f.alive) return;
    lv_timer_delete(f.alive);
    f.alive = NULL;
}

/* Behind everything else, so nothing that is to be read is covered. */
static void live(void)
{
    if (f.resting || ui_frozen() || f.kind < 0 || f.kind >= F_ART || f.kind == F_HIPHOP) return;
    foil_weather_t w;
    if (foil_weather(&w) && (f.kind == F_WEATHER || f.kind == F_HOURS || f.kind == F_AIR || foil_settings.sky)) {
        const bool rain = w.sky == SKY_RAIN || w.sky == SKY_STORM, snow = w.sky == SKY_SNOW, grey = w.sky == SKY_CLOUDY || w.sky == SKY_FOG;
        f.fall = w.sky;
        f.bits = grey ? 6 : 14;
        for (int i = 0; i < f.bits; i++) {
            const int size = snow ? 5 + i % 3 * 2 : 3 + i % 3;
            f.bit[i] = ui_box(f.all, rain || snow || grey ? -200 : 40 + i * 173 % 390, rain || snow || grey ? -200 : 40 + i * 251 % 390, rain ? 3 : grey ? 90 + i * 12 : size, rain ? 18 : grey ? 12 : size,
                              rain ? 0x5aa8e0 : snow ? 0xdfe8f4 : grey ? 0x24262e : w.sky == SKY_NIGHT ? 0xcdd8ff : 0xffd978, R_PILL);
            if (!rain && !snow && !grey) lv_obj_set_style_bg_opa(f.bit[i], LV_OPA_TRANSP, 0);
            lv_obj_move_to_index(f.bit[i], i);
        }
    }
    if (f.kind != F_AIR && f.kind != F_HOURS) {
        f.beads = 4;
        f.far = f.kind == F_ORBIT ? 220 : f.kind == F_HANDS ? 182 : 224;
        for (int i = 0; i < f.beads; i++) f.bead[i] = ui_box(f.all, 0, 0, i ? 12 - i * 2 : 16, i ? 12 - i * 2 : 16, i ? 0x8a8a90 : f.kind == F_ORBIT ? PALE : BUTTER, R_PILL);
    }
    static uint32_t began, seen;
    static int same = -1;
    if (same != f.kind || lv_tick_elaps(seen) > 1500) began = lv_tick_get();
    same = f.kind;
    seen = lv_tick_get();
    f.began = began;
    lv_obj_add_event_cb(f.all, life_gone, LV_EVENT_DELETE, NULL);
    f.alive = lv_timer_create(lives, 40, NULL);
    lives(f.alive);
}

/* -------------------------------------------------------------------------------- the minute */

static void say(lv_obj_t *label, const char *words)
{
    if (label && strcmp(lv_label_get_text(label), words)) lv_label_set_text(label, words);
}

static void date_words(const struct tm *tm, char *out, size_t size)
{
    static const char *const MONTHS[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (tm->tm_year <= 124) snprintf(out, size, "%s", ui_word("Setting the time"));
    else if (foil_settings.lang) snprintf(out, size, "%s, %s %d", ui_word(DAYS[tm->tm_wday]), MONTHS[tm->tm_mon], tm->tm_mday);
    else snprintf(out, size, "%d월 %d일 %s요일", tm->tm_mon + 1, tm->tm_mday, ui_word(DAYS[tm->tm_wday]));
}

/* The faces with nothing at their foot. The others carry the date or the battery there. */
static bool foot_is_free(int kind)
{
    switch (kind) {
    case F_DIGITS: return !ui_waiting_game();
    case F_OWN: case F_ART + ART_CORE: case F_ART + ART_CELLS: case F_ART + ART_SONAR: case F_ART + ART_GLOW: case F_ART + ART_STONE:
    case F_ART + ART_RECORD: case F_ART + ART_SKY: return true;
    }
    return false;
}

bool ui_heard_music;

/* The radio, or the song when that was heard after it. */
static heard_t what_is_heard(void)
{
#ifdef FOIL_MUSIC
    foil_music_now_t song;
    foil_music_now(&song);
    if (song.song.id[0] && (ui_heard_music || !foil_radio_known())) {
        heard_t h = {.is_song = true, .playing = song.playing, .waiting = song.waiting, .failed = song.failed};
        snprintf(h.name, sizeof h.name, "%s", song.song.title);
        return h;
    }
#endif
    foil_radio_now_t radio;
    foil_radio_now(&radio);
    heard_t h = {.playing = radio.playing, .waiting = radio.waiting, .failed = radio.failed};
    const foil_station_t *s = foil_station(radio.at);
    if (s) snprintf(h.name, sizeof h.name, "%s", s->name);
    return h;
}

/* It is offered from the moment something plays until it has been silent for a while or was sent away. A device that was
 * only just started shows a clock and nothing else. */
enum { OFFERED_MS = 10 * 60000, SHEET_MS = 6000 };
static bool offered;
static uint32_t silent_at;
static bool is_offered(const heard_t *h)
{
    if (h->playing || h->waiting) offered = true, silent_at = lv_tick_get();
    else if (offered && lv_tick_elaps(silent_at) > OFFERED_MS) offered = false;
    return offered && h->name[0];
}

static void heard_key(void);
static void sheet(void);
static void sheet_gone(void)
{
    if (f.sheet) lv_obj_delete(f.sheet);
    f.sheet = NULL;
}

void ui_heard_do(int what)
{
    const bool song = what_is_heard().is_song;
    if (what == UI_HEARD_TOGGLE) {
#ifdef FOIL_MUSIC
        if (song) foil_music_toggle();
        else
#endif
            foil_radio_toggle();
    } else if (what == UI_HEARD_BACK || what == UI_HEARD_NEXT) {
        const int by = what == UI_HEARD_NEXT ? 1 : -1;
#ifdef FOIL_MUSIC
        if (song) foil_music_step(by);
        else
#endif
            foil_radio_step(by);
    } else if (what == UI_HEARD_AWAY) {
        foil_music_quiet();
        foil_radio_quiet();
        offered = false;
    }
    if (!f.all || f.said) return;
    (void) song;
    if (what == UI_HEARD_AWAY) sheet_gone();
    heard_key();
    if (what != UI_HEARD_AWAY) sheet();
}

/* Its name and its keys over the clock. Closes by itself. */
static void sheet(void)
{
    sheet_gone();
    f.sheet_at = lv_tick_get();
    /* Over the foot of the glass, so that the time stays in sight. */
    lv_obj_t *card = f.sheet = ui_box(ui.root, 0, 284, BASE, BASE - 284, 0x1c1c22, 0);
    lv_obj_add_flag(card, LV_OBJ_FLAG_CLICKABLE); /* beside its keys nothing is pressed */
    const char *words = f.heard.failed ? "Could not play it" : f.heard.waiting ? "Connecting" : f.heard.name;
    lv_obj_t *name = ui_text(card, ui_word(words), &foil_bold_25, f.heard.failed ? ALERT : PALE);
    lv_obj_set_size(name, P(220), lv_font_get_line_height(&foil_bold_25));
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, P(104));
    static const int16_t X[4] = {-126, -42, 42, 126};
    static const uint8_t DOES[4] = {UI_HEARD_BACK, UI_HEARD_TOGGLE, UI_HEARD_NEXT, UI_HEARD_AWAY};
    for (int i = 0; i < 4; i++) {
        const bool main = i == 1;
        lv_obj_t *key = ui_box(card, 0, 0, 68, 68, main ? BUTTER : KEY, R_PILL);
        lv_obj_align(key, LV_ALIGN_TOP_MID, P(X[i]), P(20));
        ui_press(key, main ? BUTTER_DOWN : KEY_DOWN, ACT(A_LISTEN, DOES[i]));
        if (main && f.heard.playing) lv_obj_center(ui_box(key, 0, 0, 22, 22, INK, 4));
        else if (main) lv_obj_align(ui_icon(key, &foil_icon_play, INK), LV_ALIGN_CENTER, P(2), 0);
        else {
            lv_obj_t *icon = ui_icon(key, i == 3 ? &foil_icon_power : &foil_icon_back, i == 3 ? ALERT : PALE);
            if (i == 2) lv_image_set_rotation(icon, 1800);
            lv_obj_center(icon);
        }
    }
}

/* What is heard, a press away: a small key, and where there is room its name beside it while it plays. It opens the rest. */
static void heard_key(void)
{
    if (f.radio) lv_obj_delete(f.radio);
    f.radio = NULL;
    f.heard = what_is_heard();
    if (f.said) {
        lv_label_set_text(f.said, ui_word(f.heard.failed ? "Could not play it" : f.heard.waiting ? "Connecting" : f.heard.name));
        return;
    }
    if (!is_offered(&f.heard)) return;
    const bool on = f.heard.playing, roomy = foot_is_free(f.kind);
    f.radio = ui_box(f.all, 0, 0, 48, 48, on ? BUTTER : KEY, R_PILL);
    ui_press(f.radio, on ? BUTTER_DOWN : KEY_DOWN, ACT(A_LISTEN, UI_HEARD_OPEN));
    lv_obj_set_ext_click_area(f.radio, P(10));
    const lv_image_dsc_t *what = f.heard.is_song ? &foil_icon_music : &foil_icon_radio;
    if (!on || !roomy) lv_obj_center(ui_icon(f.radio, what, f.heard.failed ? ALERT : on ? INK : PALE));
    else {
        lv_obj_t *row = ui_group(f.radio, 10);
        ui_icon(row, what, INK);
        lv_obj_t *name = ui_text(row, ui_word(f.heard.waiting && !f.heard.is_song ? "Connecting" : f.heard.name), &foil_text_20, INK);
        lv_obj_set_style_max_width(name, P(150), 0);
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_height(name, lv_font_get_line_height(&foil_text_20));
        lv_obj_update_layout(row);
        lv_obj_set_width(f.radio, lv_obj_get_width(row) + P(36));
        lv_obj_center(row);
    }
    if (roomy || f.kind == F_AIR) at(f.radio, 0, 174);
    else if (f.kind == F_TOWER) at(f.radio, 160, 128);
    else if (f.kind == F_ORBIT) at(f.radio, 138, 92);
    else at(f.radio, 140, 140);
}

static void heard_tick(void)
{
    if (!f.all || f.resting || f.choosing) return;
    const heard_t n = what_is_heard();
    if (n.is_song != f.heard.is_song || n.playing != f.heard.playing || n.waiting != f.heard.waiting || n.failed != f.heard.failed || strcmp(n.name, f.heard.name)) {
        heard_key();
        if (f.sheet) {
            const uint32_t since = f.sheet_at;
            sheet();
            f.sheet_at = since;
        }
    } else if (!f.said && (f.radio != NULL) != is_offered(&n)) heard_key();
    if (f.sheet && lv_tick_elaps(f.sheet_at) > SHEET_MS) sheet_gone();
}

void ui_face_tick(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_lock_tick();
#endif
    /* New weather is a new picture. */
    if (f.sky != foil_weather_seen()) {
        f.sky = foil_weather_seen();
        return ui_again();
    }
    heard_tick();
    if (f.said && !f.resting) ui_speaker_tick();
    const struct tm tm = ui_time();
    if (tm.tm_min == f.shown) return;
    if (f.kind == F_HIPHOP && !cat.image && f.shown >= 0) return ui_again();
    f.shown = tm.tm_min;
    if (is_art(f.kind)) ui_art_minute();
    char words[48];
    const bool set = tm.tm_year > 124;
    snprintf(words, sizeof words, set ? (f.kind == F_TOWER ? "%02d" : "%d") : "--", foil_settings.ampm ? (tm.tm_hour + 11) % 12 + 1 : tm.tm_hour);
    say(f.hour, words);
    snprintf(words, sizeof words, set ? "%02d" : "--", tm.tm_min);
    say(f.minute, words);
    date_words(&tm, words, sizeof words);
    say(f.date, words);
    say(f.half, tm.tm_hour < 12 ? "AM" : "PM");
    if (f.side[0] && set) {
        say(f.side[0], ui_word(DAYS[tm.tm_wday]));
        snprintf(words, sizeof words, "%d.%d", tm.tm_mon + 1, tm.tm_mday);
        say(f.side[1], words);
    }
    if (f.hands[0]) {
        static lv_point_precise_t ends[2][2];
        spoke(f.hands[0], ends[0], tm.tm_hour % 12 * 30 + tm.tm_min / 2, 0, 112);
        spoke(f.hands[1], ends[1], tm.tm_min * 6, 0, 176);
    }
    if (f.ring) lv_arc_set_value(f.ring, set ? tm.tm_min : 0);
    /* A picture that never moves wears an AMOLED unevenly, so the resting face drifts. */
    lv_obj_set_style_translate_x(f.all, f.resting ? (tm.tm_min % 5 - 2) * P(3) : 0, 0);
    lv_obj_set_style_translate_y(f.all, f.resting ? (tm.tm_min % 3 - 1) * P(3) : 0, 0);
}

/* A lock screen opens upwards: a short bar at its foot says so, and a touch makes it start to go. */
static void handle(void)
{
    const int y = f.kind == F_HANDS ? 164 : f.kind == F_ORBIT ? 194 : f.kind == F_ART + ART_PLANE ? 176 : 220;
    at(ui_box(f.all, 0, 0, 52, 5, 0x8a8a90, R_PILL), 0, y);
}

static void lift(void *all, int32_t y) { lv_obj_set_y(all, y); }

void ui_face_nudge(void)
{
    if (f.all && f.sheet) return sheet_gone(); /* a press beside it */
    if (!f.all || ui_frozen()) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, f.all);
    lv_anim_set_exec_cb(&a, lift);
    lv_anim_set_values(&a, 0, -P(26));
    lv_anim_set_duration(&a, 130);
    lv_anim_set_reverse_duration(&a, 220);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* The faces the weather is an extra on. The rest are made of it. */
static bool sky_is_extra(int kind) { return kind != F_WEATHER && kind != F_HOURS && kind != F_AIR && kind != F_ART + ART_SKY; }

/* What a lock screen may carry, each a press away and seen at once on the clock behind. Butter is on, dark is off. */
static void marks(int kind)
{
    const bool is_own = kind == F_OWN && foil_backdrop_count(false) > 0;
    lv_obj_t *row = ui_group(ui.root, 6);
    for (int i = 0; i < (sky_is_extra(kind) ? 3 : 2); i++) {
        const bool on = i == 2 ? foil_settings.sky : i ? foil_settings.date : foil_settings.ampm;
        const uint32_t ink = on ? INK : QUIET;
        lv_obj_t *key = ui_box(row, 0, 0, is_own ? 56 : 72, 50, on ? BUTTER : KEY, R_PILL);
        ui_press(key, on ? BUTTER_DOWN : KEY_DOWN, ACT(A_MARK, i));
        lv_obj_center(i ? ui_icon(key, i == 2 ? &foil_icon_sky : &foil_icon_cal, ink) : ui_text(key, "AM", &foil_text_20, ink));
    }
    /* The next picture, and more of them from a phone. */
    if (is_own) for (int i = 0; i < 2; i++) {
        lv_obj_t *key = ui_box(row, 0, 0, 56, 50, PALE, R_PILL);
        ui_press(key, QUIET, ACT(A_OWN, i));
        lv_obj_center(ui_icon(key, i ? &foil_icon_phone : &foil_icon_again, INK));
    }
    lv_obj_align(row, LV_ALIGN_CENTER, 0, P(143));
}

/* A press beside the keys turns to the one on that side as well, so none is ever lost. */
static void on_side(lv_event_t *e)
{
    lv_point_t p;
    lv_area_t all;
    lv_indev_get_point(lv_indev_active(), &p);
    lv_obj_get_coords(lv_event_get_target(e), &all);
    ui_do(ACT(A_FACE, p.x < (all.x1 + all.x2) / 2 ? -1 : 1));
}

/* While choosing: a key on either side of the glass for the one before and the one after, and below what the
 * clock carries, and the key that takes it. */
static void chooser(int kind)
{
    /* The keys lie on a ground of their own, and the clock moves up so that its date stays in sight. */
    static const uint8_t UP[FOIL_LOCKS] = {[F_DIGITS] = 36, [F_HANDS] = 24, [F_WEATHER] = 50, [F_TOWER] = 52, [F_ORBIT] = 62, [F_HOURS] = 59, [F_AIR] = 44,
        [F_ART + ART_ORBS] = 40, [F_ART + ART_CAPSULE] = 28, [F_ART + ART_PLANE] = 36, [F_ART + ART_TAPE] = 84, [F_ART + ART_MEDAL] = 74, [F_ART + ART_SCOPE] = 70, [F_ART + ART_MAP] = 60, [F_ART + ART_COMPASS] = 60, [F_OWN] = 80, [F_RADIO] = 30};
    if (kind >= 0) lv_obj_set_y(f.all, -P(UP[kind]));
    ui_box(ui.root, 0, 344, BASE, BASE - 344, TRACK, 0);
    for (int side = 0; side < 2; side++) {
        lv_obj_t *turn = ui_box(ui.root, 0, 0, 52, 52, BUTTER, R_PILL);
        ui_press(turn, BUTTER_DOWN, ACT(A_FACE, side ? 1 : -1));
        lv_obj_set_ext_click_area(turn, P(40)); /* small to look at, large to hit */
        lv_obj_align(turn, LV_ALIGN_CENTER, P(side ? 198 : -198), 0);
        lv_obj_t *arrow = ui_icon(turn, &foil_icon_back, INK);
        if (side) lv_image_set_rotation(arrow, 1800);
        lv_obj_center(arrow);
    }
    if (kind >= 0) marks(kind);
    lv_obj_t *apply = ui_box(ui.root, 0, 0, 148, 38, BUTTER, R_PILL);
    ui_press(apply, BUTTER_DOWN, ACT(A_GO, ui_wide() ? S_SET : S_GROUP));
    lv_obj_t *row = ui_group(apply, 6);
    ui_icon(row, &foil_icon_check, INK);
    ui_text(row, "Apply", &foil_text_20, INK);
    lv_obj_center(row);
    lv_obj_align(apply, LV_ALIGN_CENTER, 0, P(195));
}

void ui_face_screen(bool resting, bool choosing, void *action)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_lock(choosing, action);
#endif
    if (f.alive) lv_timer_delete(f.alive);
    memset(&f, 0, sizeof f);
    f.kind = choosing && !foil_settings.rest_clock ? -1 : foil_settings.lock;
    f.shown = -1;
    f.sky = foil_weather_seen();
    f.resting = resting;
    f.choosing = choosing;
    f.all = ui_box(ui.root, 0, 0, BASE, BASE, NIGHT, 0);
    lv_obj_set_style_bg_opa(f.all, LV_OPA_TRANSP, 0);
    switch (f.kind) {
    case -1: at(ui_text(f.all, "Only the screen turns off", &foil_bold_25, QUIET), 0, 0); break;
    case F_HIPHOP: face_hiphop(); break;
    case F_HANDS: face_hands(); break;
    case F_ORBIT: face_orbit(); break;
    case F_HOURS: face_hours(); break;
    case F_AIR: face_air(); break;
    case F_RADIO: face_radio(); break;
    case F_WEATHER: face_weather(); break;
    case F_TOWER: face_tower(); break;
    default:
        if (f.kind == F_OWN) face_own(choosing);
        else if (f.kind >= F_ART) face_art(f.kind - F_ART);
        else face_digits();
        break;
    }
    lv_obj_add_flag(ui.root, LV_OBJ_FLAG_CLICKABLE);
    if (choosing) lv_obj_add_event_cb(ui.root, on_side, LV_EVENT_CLICKED, NULL);
    else lv_obj_add_event_cb(ui.root, ui_on_action, LV_EVENT_CLICKED, action);
    live();
    if (choosing) chooser(f.kind);
    else {
        handle();
        if (!resting || f.said) heard_key();
    }
    ui_face_tick();
}
