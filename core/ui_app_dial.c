/*
 * The radio on the round glass: the glass is the front of a portable. Its speaker sits in the middle and moves with what is
 * heard; the scale runs round the rim with a dot for every station, and a finger on it or the rim itself turns the needle.
 */
#include "radio.h"
#include "ui_kit.h"
#if !defined FOIL_TABLET || FOIL_TABLET != 2

#include <math.h>
#include <stdio.h>

#include "app.h"
#include "port.h"

enum { K_TOGGLE, K_STAR };
enum { FRAME_MS = 40, FROM = FOIL_DIAL_FROM, TO = 1136, BEHIND = 1096, APART = 8 /* where those stand that are only on the net */ };
#define SWEEP 280.0f /* degrees from one end of the scale to the other; the rest is the foot */
#define NEEDLE 0xff6a4d
#define KEY_DOWN 0x4a4a54
#define SPEAKER_X 233
#define SPEAKER_Y 188
#define SPEAKER_R 96

static struct {
    lv_obj_t *face, *name, *place;
    float at, speed, drawn;
    bool ready, held, pressed;
    int under; /* the station nearest to the needle in the hand */
    uint32_t drawn_at;
    foil_radio_now_t shown;
} d;

static float place_of(int station)
{
    int behind = 0;
    for (int i = 0; i < station; i++) behind += foil_station(i)->mhz == 0;
    const int mhz = foil_station(station)->mhz;
    return (float) (mhz ? mhz : BEHIND + APART * behind);
}
/* Counted from the top, clockwise. */
static float degrees(float at) { return ((at - FROM) / (TO - FROM) - .5f) * SWEEP; }
static int nearest(float at)
{
    int best = 0;
    for (int i = 1; i < foil_station_count(); i++) if (fabsf(place_of(i) - at) < fabsf(place_of(best) - at)) best = i;
    return best;
}

/* ------------------------------------------------------------------ the scale */

static void ray(lv_layer_t *layer, lv_draw_line_dsc_t *l, float turned, int from, int to, int wide, uint32_t color)
{
    const float a = turned * 3.14159265f / 180, x = sinf(a), y = -cosf(a);
    const float mx = (float) (ui.x + P(BASE) / 2), my = (float) (ui.y + P(BASE) / 2);
    l->p1.x = (lv_value_precise_t) (mx + x * (float) P(from)), l->p1.y = (lv_value_precise_t) (my + y * (float) P(from));
    l->p2.x = (lv_value_precise_t) (mx + x * (float) P(to)), l->p2.y = (lv_value_precise_t) (my + y * (float) P(to));
    l->width = P(wide) > 0 ? P(wide) : 1;
    l->color = C(color);
    lv_draw_line(layer, l);
}

static void draw_scale(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_draw_line_dsc_t l;
    lv_draw_line_dsc_init(&l);
    l.round_start = l.round_end = true;
    for (int at = FROM; at <= FOIL_DIAL_TO; at += 5) {
        const bool is_long = at % 40 == 0, is_middle = at % 10 == 0;
        ray(layer, &l, degrees((float) at), is_long ? 196 : is_middle ? 204 : 209, 216, is_long ? 4 : 2, INK);
    }
    for (int i = 0; i < foil_station_count(); i++) {
        /* A line of no length with round ends is a dot. */
        const bool on = i == d.under;
        ray(layer, &l, degrees(place_of(i)), 180, 180 + 1, on ? 15 : 8, on ? INK : 0xffffff);
    }
    ray(layer, &l, degrees(d.at), 162, 222, 10, INK);
    ray(layer, &l, degrees(d.at), 163, 221, 5, NEEDLE);
}

static void say(int station)
{
    const foil_station_t *s = foil_station(station);
    if (!s || !d.name) return;
    const foil_radio_now_t *n = &d.shown;
    char where[32], words[80];
    if (s->mhz) snprintf(where, sizeof where, "%d.%d MHz", s->mhz / 10, s->mhz % 10);
    else snprintf(where, sizeof where, "%s", ui_word("Online only"));
    const char *doing = n->failed ? "Could not play it" : n->waiting ? "Connecting" : n->playing ? "On air" : NULL;
    if (doing && station == n->at) snprintf(words, sizeof words, "%s \u00b7 %s", where, ui_word(doing));
    else snprintf(words, sizeof words, "%s", where);
    lv_label_set_text(d.name, ui_word(s->name));
    lv_label_set_text(d.place, words);
}

/* ------------------------------------------------------------------ the hand */

static void on_hand(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const float half = (float) P(BASE) / 2, x = (float) (p.x - ui.x) - half, y = (float) (p.y - ui.y) - half;
    if (code == LV_EVENT_PRESSED) {
        d.held = x * x + y * y > (float) (P(150) * P(150));
        const float up = y + (float) P(BASE / 2 - SPEAKER_Y);
        d.pressed = !d.held && x * x + up * up < (float) (P(SPEAKER_R) * P(SPEAKER_R));
    }
    if ((code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) && d.held) {
        float turned = atan2f(x, -y) * 180 / 3.14159265f;
        turned = turned < -SWEEP / 2 ? -SWEEP / 2 : turned > SWEEP / 2 ? SWEEP / 2 : turned;
        d.at = (turned / SWEEP + .5f) * (TO - FROM) + FROM;
        d.speed = 0;
        const int under = nearest(d.at);
        const float off = fabsf(place_of(d.shown.at) - d.at) / 3;
        foil_radio_between((int) (off < 1 ? off * 100 : 100));
        if (under != d.under) {
            d.under = under;
            foil_radio_notch();
            say(under);
        }
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && d.held) {
        d.held = false;
        foil_radio_tune(d.under);
    } else if (code == LV_EVENT_CLICKED && d.pressed) {
        d.pressed = false;
        foil_radio_toggle();
    }
}

/* ------------------------------------------------------------------ the page */

void ui_dial_screen(void)
{
    foil_radio_now(&d.shown);
    const foil_radio_now_t *n = &d.shown;
    const foil_station_t *s = foil_station(n->at);
    if (!d.ready) d.at = place_of(n->at), d.ready = true;
    d.held = false;
    d.under = n->at;

    lv_obj_set_style_bg_color(ui.root, C(BUTTER), 0);
    ui_speaker(ui.root, SPEAKER_X, SPEAKER_Y, SPEAKER_R);
    d.face = ui_box(ui.root, 0, 0, BASE, BASE, ui.T->paper, R_PILL);
    lv_obj_set_style_bg_opa(d.face, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(d.face, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(d.face, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(d.face, draw_scale, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(d.face, on_hand, LV_EVENT_ALL, NULL);

    d.name = ui_line(299, 176, s->name, &foil_bold_25, INK);
    lv_obj_set_width(d.name, P(172)); /* between the two keys */
    lv_obj_set_style_text_align(d.name, LV_TEXT_ALIGN_CENTER, 0);
    d.place = ui_line(334, 250, "", &foil_text_20, INK);
    say(n->at);

    for (int side = 0; side < 2; side++) {
        const bool lit = side && n->stars >> n->at & 1;
        lv_obj_t *key = ui_box(ui.root, (side ? 346 : 120) - 25, 282 - 25, 50, 50, INK, R_PILL);
        ui_press(key, KEY_DOWN, ACT(A_TOOL, side ? K_STAR : K_TOGGLE));
        if (side) lv_obj_center(ui_icon(key, &foil_icon_star, lit ? BUTTER : 0x77777f));
        else if (n->playing) lv_obj_center(ui_box(key, 0, 0, 16, 16, BUTTER, 3));
        else lv_obj_center(ui_icon(key, &foil_icon_play, BUTTER));
    }
    ui_rim_tab(false, &foil_icon_search, ACT(A_TOOL, UI_RADIO_FIND));
    ui_app_modes();
}

void ui_dial_key(int n)
{
    if (n == K_TOGGLE) foil_radio_toggle();
    else if (n == K_STAR) foil_radio_star(d.shown.at);
    ui_again();
}

void ui_dial_turn(int by) { foil_radio_step(by); }

void ui_dial_tick(bool showing)
{
    if (!showing) {
        d.face = d.name = d.place = NULL;
        return;
    }
    if (d.held) {
        if (d.face && d.at != d.drawn) lv_obj_invalidate(d.face), d.drawn = d.at;
        return;
    }
    foil_radio_now_t n;
    foil_radio_now(&n);
    if (n.at != d.shown.at || n.playing != d.shown.playing || n.waiting != d.shown.waiting || n.failed != d.shown.failed || n.stars != d.shown.stars) return ui_again();
    ui_speaker_tick();
    const float to = place_of(n.at), dt = (float) FRAME_MS / 1000;
    if (!d.face || ui_dark || port_revealing() || lv_tick_elaps(d.drawn_at) < ui_frame_ms(FRAME_MS, 0) || (d.at == to && d.drawn == to)) return;
    /* It swings over a hair, and is there as soon where the pictures are few. From rest it begins with one step. */
    for (int past = lv_tick_elaps(d.drawn_at) > 400 ? 1 : (int) lv_tick_elaps(d.drawn_at); past > 0; past -= FRAME_MS) {
        d.speed += ((to - d.at) * 110 - d.speed * 15) * dt;
        d.at += d.speed * dt;
    }
    d.drawn_at = lv_tick_get();
    if (fabsf(to - d.at) < .2f && fabsf(d.speed) < 3) d.at = to, d.speed = 0;
    d.drawn = d.at;
    lv_obj_invalidate(d.face);
}
#else
void ui_dial_screen(void) {}
void ui_dial_key(int n) { (void) n; }
void ui_dial_turn(int by) { (void) by; }
void ui_dial_tick(bool showing) { (void) showing; }
#endif
