/*
 * The radio on the round glass: the glass is the dial. The scale runs round the rim with a dot for every station, a finger
 * on it or the rim itself turns the needle, and in the middle stands what is heard. Drawn by LVGL alone, so that it costs
 * no picture of its own.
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
static const uint32_t COLORS[] = {0xb9c8f0, 0xffc23d, 0x9fd3c7, 0xf4b6c2, 0xcdbdf2};

static struct {
    lv_obj_t *face, *name, *place;
    float at, speed, drawn;
    bool ready, held;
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
        ray(layer, &l, degrees((float) at), is_long ? 196 : is_middle ? 204 : 209, 216, is_long ? 4 : 2, is_long ? ui.T->ink : ui.T->quiet);
    }
    const char *maker = NULL;
    int house = -1;
    for (int i = 0; i < foil_station_count(); i++) {
        const foil_station_t *s = foil_station(i);
        if (s->maker != maker) maker = s->maker, house++;
        /* A line of no length with round ends is a dot. */
        const bool on = i == d.under;
        ray(layer, &l, degrees(place_of(i)), 180, 180 + 1, on ? 15 : 9, COLORS[house % (int) (sizeof COLORS / sizeof *COLORS)]);
    }
    ray(layer, &l, degrees(d.at), 164, 220, 6, NEEDLE);
}

static void say(int station)
{
    const foil_station_t *s = foil_station(station);
    if (!s || !d.name) return;
    char words[32];
    if (s->mhz) snprintf(words, sizeof words, "%d.%d MHz", s->mhz / 10, s->mhz % 10);
    else snprintf(words, sizeof words, "%s", ui_word("Online only"));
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
        d.held = x * x + y * y > (float) (P(140) * P(140));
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

    d.face = ui_box(ui.root, 0, 0, BASE, BASE, ui.T->paper, R_PILL);
    lv_obj_set_style_bg_opa(d.face, LV_OPA_TRANSP, 0);
    lv_obj_add_flag(d.face, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(d.face, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(d.face, draw_scale, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(d.face, on_hand, LV_EVENT_ALL, NULL);

    d.name = ui_line(150, 270, s->name, &foil_bold_25, ui.T->ink);
    d.place = ui_line(186, 220, "", &foil_text_20, ui.T->quiet);
    say(n->at);
    const char *doing = n->failed ? "Could not play it" : n->waiting ? "Connecting" : n->playing ? "On air" : "Off";
    ui_line(212, 240, doing, &foil_text_20, n->playing && !n->waiting ? ui.T->good : ui.T->quiet);

    lv_obj_t *key = ui_box(ui.root, BASE / 2 - 43, 258, 86, 86, BUTTER, R_PILL);
    ui_press(key, BUTTER_DOWN, ACT(A_TOOL, K_TOGGLE));
    if (n->playing) lv_obj_center(ui_box(key, 0, 0, 26, 26, INK, 5));
    else lv_obj_align(ui_icon(key, &foil_icon_play, INK), LV_ALIGN_CENTER, P(2), 0);

    const bool starred = n->stars >> n->at & 1;
    lv_obj_t *star = ui_box(ui.root, BASE / 2 - 27, 86, 54, 54, ui.T->card, R_PILL);
    ui_press(star, ui.T->line, ACT(A_TOOL, K_STAR));
    lv_obj_center(ui_icon(star, &foil_icon_star, starred ? BUTTER : ui.T->quiet));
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
    const float to = place_of(n.at), dt = (float) FRAME_MS / 1000;
    if (!d.face || ui_dark || port_revealing() || lv_tick_elaps(d.drawn_at) < FRAME_MS || (d.at == to && d.drawn == to)) return;
    d.drawn_at = lv_tick_get();
    /* It swings over a hair. */
    d.speed += ((to - d.at) * 110 - d.speed * 15) * dt;
    d.at += d.speed * dt;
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
