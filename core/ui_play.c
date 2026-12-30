/*
 * The screen a game is played on. With fingers it is a small handheld of CookingFoil's
 * own: a dark window for the picture set into a shell in the theme's colours, a cross,
 * two butter keys and, for systems that have them, two small keys underneath. With a
 * controller the shell goes away and the picture takes the room.
 */
#include <string.h>

#include "glass.h"
#include "music.h"
#include "ui_kit.h"

#define WINDOW 0x24242b
#define TURBO 0xff7033 /* a key that presses itself */
#define DPAD_REACH 14
#define KEY_REACH 10
#define SMALL_REACH 4 /* they stand close together */

static struct {
    foil_play_layout_t at;
    uint32_t tinted; /* the keys that wear the colour of turbo */
    lv_obj_t *a, *b, *l, *r, *x, *y, *start, *select, *arm[4]; /* arms: left, right, up, down */
} keys;

/* The corner of the wide screen: its one key, and what the picture leaves free on either side for it. */
enum { WIDE_AT = FOIL_KEY_AT, WIDE_MENU = FOIL_KEY_SIDE, WIDE_SIDE = FOIL_KEY_ROOM,
    /* and for the keys to stay as large as a thumb, however broad the picture */
    WIDE_KEYS = 190, WIDE_FOUR = 204 };

/* The battery beside the picture: looked at every two seconds, so that a cable shows at once, and drawn again only when it changed. */
#define CHARGE_EVERY 2000
static struct {
    lv_obj_t *mark;
    int percent;
    bool charging;
    port_charge_t is;
    uint32_t at;
} charge;

static foil_rect_t rect(int x, int y, int w, int h)
{
    return (foil_rect_t){(int16_t) (ui.x + P(x)), (int16_t) (ui.y + P(y)), (int16_t) P(w), (int16_t) P(h)};
}

/* X above, A at the right, B below, Y at the left, in a square of `side`. */
static void four_keys(foil_play_layout_t *out, int x, int y, int side)
{
    const int16_t key = (int16_t) (side / 3 + 4), mid = (int16_t) ((side - key) / 2), far = (int16_t) (side - key);
    out->x = (foil_rect_t){(int16_t) (x + mid), (int16_t) y, key, key};
    out->a = (foil_rect_t){(int16_t) (x + far), (int16_t) (y + mid), key, key};
    out->b = (foil_rect_t){(int16_t) (x + mid), (int16_t) (y + far), key, key};
    out->y = (foil_rect_t){(int16_t) x, (int16_t) (y + mid), key, key};
}

/* Where the picture and the controls go for this engine and this way of playing. */
void ui_play_layout(const foil_engine_t *e, foil_play_layout_t *out)
{
    memset(out, 0, sizeof *out);
    if (ui_wide()) ui_tab_frame(S_PLAY); /* asked before the screen changes: a game has the whole glass */
    const lv_display_t *d = lv_display_get_default();
    const int dw = lv_display_get_horizontal_resolution(d), dh = lv_display_get_vertical_resolution(d);
    const bool small_keys = e->keys & FOIL_PAD_START, shoulders = e->keys & FOIL_PAD_L, four = e->keys & FOIL_PAD_X;
    int zoom;
    if (e->fit) {
        /* It takes the glass as it is, whatever way it stands. */
        out->zoom = FOIL_ZOOM;
        out->picture = (foil_rect_t){0, 0, (int16_t) dw, (int16_t) dh};
        out->bare = true;
        return;
    }
    if (!strcmp(e->id, "app")) {
        /* The program is the whole glass and reads the fingers itself. The lower key is the way out. */
        out->zoom = ui.stage * FOIL_ZOOM / e->height;
        if (out->zoom < FOIL_ZOOM) out->zoom = FOIL_ZOOM;
        const int w = e->width * out->zoom / FOIL_ZOOM, h = e->height * out->zoom / FOIL_ZOOM;
        out->picture = (foil_rect_t){(int16_t) (ui.x + (ui.stage - w) / 2), (int16_t) (ui.y + (ui.stage - h) / 2), (int16_t) w, (int16_t) h};
        out->bare = true;
        return;
    }
    if (ui_tall()) {
        /* As the first of them was held: the picture above, the keys under it. */
        zoom = dw * FOIL_ZOOM / e->width;
        const int most = dh - WIDE_SIDE - (foil_settings.pad ? 16 : 330);
        if (e->height * zoom / FOIL_ZOOM > most) zoom = most * FOIL_ZOOM / e->height;
        out->picture = (foil_rect_t){0, WIDE_SIDE, (int16_t) (e->width * zoom / FOIL_ZOOM), (int16_t) (e->height * zoom / FOIL_ZOOM)};
        out->picture.x = (int16_t) ((dw - out->picture.w) / 2);
        if (!foil_settings.pad) {
            const int foot = out->picture.y + out->picture.h, over = shoulders ? 64 : 0;
            const int middle = foot + over + (dh - foot - over - (small_keys ? 60 : 0)) / 2;
            out->dpad = (foil_rect_t){34, (int16_t) (middle - 110), 220, 220};
            out->a = (foil_rect_t){(int16_t) (dw - 34 - 108), (int16_t) (middle - 112), 108, 108};
            out->b = (foil_rect_t){(int16_t) (dw - 34 - 108 - 116), (int16_t) (middle - 8), 108, 108};
            if (four) four_keys(out, dw - 34 - 230, middle - 115, 230);
            if (shoulders) {
                out->l = (foil_rect_t){34, (int16_t) (middle - 115 - 62), 150, 50};
                out->r = (foil_rect_t){(int16_t) (dw - 34 - 150), out->l.y, 150, 50};
            }
            if (small_keys) {
                out->select = (foil_rect_t){(int16_t) (dw / 2 - 118), (int16_t) (dh - 66), 104, 44};
                out->start = (foil_rect_t){(int16_t) (dw / 2 + 14), (int16_t) (dh - 66), 104, 44};
            }
        }
    } else if (ui_wide()) {
        zoom = (dh - 24) * FOIL_ZOOM / e->height;
        /* However broad the picture, the way out stands beside it. */
        const int beside = foil_settings.pad ? WIDE_SIDE : four ? WIDE_FOUR : WIDE_KEYS;
        const int broad = (dw - 2 * beside) * FOIL_ZOOM / e->width;
        if (zoom > broad) zoom = broad;
        out->picture = (foil_rect_t){0, 0, (int16_t) (e->width * zoom / FOIL_ZOOM), (int16_t) (e->height * zoom / FOIL_ZOOM)};
        out->picture.x = (int16_t) ((dw - out->picture.w) / 2);
        out->picture.y = (int16_t) ((dh - out->picture.h) / 2);
        if (!foil_settings.pad) {
            const int side = (dw - out->picture.w) / 2, pad = side * 3 / 4, key = side / 3;
            out->dpad = (foil_rect_t){(int16_t) ((side - pad) / 2), (int16_t) (dh - pad - 40), (int16_t) pad, (int16_t) pad};
            out->a = (foil_rect_t){(int16_t) (dw - key - 24), (int16_t) (dh - key * 2 - 60), (int16_t) key, (int16_t) key};
            out->b = (foil_rect_t){(int16_t) (dw - side + 24), (int16_t) (dh - key - 40), (int16_t) key, (int16_t) key};
            if (four) four_keys(out, dw - side + 22, dh - 40 - (side - 30), side - 30);
            if (shoulders) {
                out->l = (foil_rect_t){24, (int16_t) (dh / 2 - 70), (int16_t) (side - 48), 56};
                out->r = (foil_rect_t){(int16_t) (dw - side + 24), out->l.y, (int16_t) (side - 48), 56};
            }
            if (small_keys) {
                out->select = (foil_rect_t){(int16_t) (dw - side + 24), 40, (int16_t) (side / 3), 44};
                out->start = (foil_rect_t){(int16_t) (dw - side / 2), 40, (int16_t) (side / 3), 44};
            }
        }
    } else if (foil_settings.pad) {
        /* The picture is 360 high whatever the system, so the round glass trims a little off each
         * corner and leaves a strip above and below: the menu key, the battery and the view key above,
         * the two round keys below with the small ones on either side. The picture itself is the
         * cross and its middle is A, unless the game reads the fingers on it. */
        zoom = 360 * FOIL_ZOOM / e->height;
        out->picture = rect((BASE - e->width * zoom / FOIL_ZOOM) / 2, 53, 0, 0);
        out->glass = !e->uses_touch;
        out->b = rect(182, 416, 44, 44);
        out->a = rect(240, 416, 44, 44);
        if (small_keys) {
            out->select = rect(126, 415, 46, 36);
            out->start = rect(294, 415, 46, 36);
        }
        out->view = rect(276, 9, 48, 40);
    } else {
        /* Every system is held the same way: the picture is as high and as low whatever its shape,
         * and the deck under it never moves. The round glass trims the top corners a little.
         * Large takes the picture further, to the top of the glass, and trims more. */
        const int high = foil_settings.big ? 324 : 288, bottom = 332;
        zoom = high * FOIL_ZOOM / e->height;
        out->picture = rect((BASE - e->width * zoom / FOIL_ZOOM) / 2, bottom - e->height * zoom / FOIL_ZOOM, 0, 0);
        out->dpad = rect(112, 343, 100, 100);
        out->a = rect(320, 346, 66, 66);
        out->b = rect(246, 376, 66, 66);
        /* East on the rim, three in a column whose middle is level with the menu tab on the west.
         * Beside the larger picture they are marks, narrow enough to leave it alone. */
        const int east = foil_settings.big ? 426 : 404;
        out->view = rect(east, small_keys ? 173 : 216, 466 - east, 34);
        if (small_keys) {
            out->start = rect(east, 216, 466 - east, 34);
            out->select = rect(east, 259, 466 - east, 34);
        }
    }
    if (!(e->keys & FOIL_PAD_SELECT)) memset(&out->select, 0, sizeof out->select);
    /* Whole device pixels: the picture is copied, never resampled by the interface. */
    if (!ui_wide()) zoom = zoom * ui.stage / BASE;
    if (zoom < FOIL_ZOOM) zoom = FOIL_ZOOM;
    out->zoom = zoom;
    out->picture.w = (int16_t) (e->width * zoom / FOIL_ZOOM);
    out->picture.h = (int16_t) (e->height * zoom / FOIL_ZOOM);
}

static lv_obj_t *raw(const foil_rect_t *r, uint32_t color, int radius)
{
    lv_obj_t *o = ui_box(ui.root, 0, 0, 0, 0, color, 0);
    lv_obj_set_pos(o, r->x, r->y);
    lv_obj_set_size(o, r->w, r->h);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

static bool arriving;
void ui_play_arrive(bool yes) { arriving = yes; }

static void rise(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

/* A group of keys: it comes up from under the glass when the game opens, each a beat after the
 * last. The game itself waits for them, UI_PLAY_ARRIVES. */
static lv_obj_t *deck(foil_rect_t box, int order)
{
    lv_obj_t *d = raw(&box, 0, 0);
    lv_obj_set_height(d, box.h + P(CAP_LIFT));
    lv_obj_set_style_bg_opa(d, LV_OPA_TRANSP, 0);
    if (!arriving) return d;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, d);
    lv_anim_set_exec_cb(&a, rise);
    lv_anim_set_values(&a, P(170), 0);
    lv_anim_set_delay(&a, 40 + order * 70);
    lv_anim_set_duration(&a, 320);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
    return d;
}

static lv_obj_t *part(lv_obj_t *d, int x, int y, int w, int h, uint32_t color, int radius)
{
    lv_obj_t *o = ui_box(d, 0, 0, 0, 0, color, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    return o;
}

static foil_rect_t around(const foil_rect_t *a, const foil_rect_t *b)
{
    const int x = a->x < b->x ? a->x : b->x, y = a->y < b->y ? a->y : b->y;
    const int r = a->x + a->w > b->x + b->w ? a->x + a->w : b->x + b->w, t = a->y + a->h > b->y + b->h ? a->y + a->h : b->y + b->h;
    return (foil_rect_t){(int16_t) x, (int16_t) y, (int16_t) (r - x), (int16_t) (t - y)};
}

/* What a press looks like: a thumb covers the key, so a ring stands out round it. */
static void ringed(lv_obj_t *o, uint32_t pressed)
{
    const bool dark = (ui.T->paper >> 8 & 255) < 128 || ui_wide();
    lv_obj_set_style_bg_color(o, C(pressed), LV_STATE_PRESSED);
    lv_obj_set_style_outline_width(o, P(5), LV_STATE_PRESSED);
    lv_obj_set_style_outline_color(o, dark ? lv_color_white() : C(INK), LV_STATE_PRESSED);
    lv_obj_set_style_outline_opa(o, LV_OPA_COVER, LV_STATE_PRESSED);
}

/* With room for that ring. */
static foil_rect_t roomy(foil_rect_t r)
{
    const int more = P(8);
    return (foil_rect_t){(int16_t) (r.x - more), (int16_t) (r.y - more), (int16_t) (r.w + more * 2), (int16_t) (r.h + more * 2)};
}

/* A cap on a darker base, so it has an edge to sink onto. */
static lv_obj_t *key(lv_obj_t *d, const foil_rect_t *box, const foil_rect_t *r, uint32_t color, const char *words,
                     const lv_font_t *font, uint32_t ink)
{
    const int x = r->x - box->x, y = r->y - box->y;
    part(d, x, y + P(CAP_LIFT), r->w, r->h, ui_shade(color, 68), LV_RADIUS_CIRCLE);
    lv_obj_t *k = part(d, x, y, r->w, r->h, color, LV_RADIUS_CIRCLE);
    ui_cap_look(k, ui_shade(color, 88));
    ringed(k, ui_shade(color, 72));
    lv_obj_center(ui_text(k, words, font, ink));
    return k;
}

static lv_obj_t *lone_key(const foil_rect_t *r, int order, uint32_t color, const char *words, const lv_font_t *font, uint32_t ink)
{
    const foil_rect_t box = roomy(*r);
    return key(deck(box, order), &box, r, color, words, font, ink);
}

/* The cross. Where it is wider than it is tall the arms keep one thickness. */
static void cross(const foil_rect_t *r)
{
    lv_obj_t *d = deck(*r, 0);
    const int t = r->w == r->h ? r->w / 3 : P(30), round = t / 4, lift = P(CAP_LIFT), groove = t / 3, thin = P(4);
    const int sx = (r->w - t) / 2, sy = (r->h - t) / 2;
    const uint32_t color = ui.T->pill, under = ui_shade(color, 60), mark = ui.T->pill_text;
    part(d, 0, sy + lift, r->w, t, under, round);
    part(d, sx, lift, t, r->h, under, round);
    part(d, 0, sy, r->w, t, color, round);
    part(d, sx, 0, t, r->h, color, round);
    const int at[4][4] = {{0, sy, sx, t}, {sx + t, sy, r->w - sx - t, t}, {sx, 0, t, sy}, {sx, sy + t, t, r->h - sy - t}};
    for (int i = 0; i < 4; i++) {
        keys.arm[i] = part(d, at[i][0], at[i][1], at[i][2], at[i][3], color, round);
        ui_cap_look(keys.arm[i], BUTTER);
        lv_obj_t *g = part(keys.arm[i], 0, 0, i < 2 ? thin : groove, i < 2 ? groove : thin, mark, thin / 2);
        lv_obj_set_style_bg_opa(g, LV_OPA_40, 0);
        lv_obj_center(g);
    }
    lv_obj_t *dimple = part(d, sx + t / 3, sy + t / 3, t / 3, t / 3, under, LV_RADIUS_CIRCLE);
    lv_obj_remove_flag(dimple, LV_OBJ_FLAG_CLICKABLE);
}

/* A small key on the east rim: flush with the edge of the glass, as the menu tab is on the west. */
static lv_obj_t *east_key(const foil_rect_t *r, const char *words, const lv_image_dsc_t *icon)
{
    const bool dark = (ui.T->paper >> 8 & 255) < 128;
    const uint32_t ground = dark ? ui.T->card : ui.T->pill, ink = dark ? ui.T->ink : ui.T->pill_text;
    foil_rect_t box = *r;
    box.w = (int16_t) (box.w + P(20));
    lv_obj_t *o = raw(&box, ground, P(14));
    lv_obj_set_style_bg_color(o, C(BUTTER), LV_STATE_PRESSED);
    lv_obj_t *mark = icon ? ui_icon(o, icon, ink) : ui_text(o, words, ui_font(11), ink);
    lv_obj_update_layout(mark);
    lv_obj_align(mark, LV_ALIGN_LEFT_MID, (r->w - lv_obj_get_width(mark)) / 2, 0);
    return o;
}

/* On the strip of glass the picture leaves free, which is another one in each way of playing. */
static void charge_draw(const foil_play_layout_t *l)
{
    if (charge.mark) lv_obj_delete(charge.mark);
    charge.mark = NULL;
    charge.percent = ui_battery_now(&charge.charging);
    charge.at = lv_tick_get();
    charge.is = ui_charge();
    foil_glass_charge(charge.percent, charge.charging, charge.is == PORT_CHARGE_PAUSED);
    if (charge.percent < 0 || l->bare) return;
    const bool dark = (ui.T->paper >> 8 & 255) < 128, bare = ui_wide() && !l->dpad.w;
    charge.mark = ui_battery(ui.root, charge.percent, charge.charging, bare ? 0x8e8e96 : dark ? ui.T->quiet : ui_shade(ui.T->paper, 45));
    if (ui_tall()) lv_obj_align(charge.mark, LV_ALIGN_TOP_LEFT, WIDE_SIDE + 4, WIDE_AT + 17);
    else if (ui_wide()) lv_obj_align(charge.mark, LV_ALIGN_TOP_LEFT, WIDE_AT + 4, WIDE_AT + WIDE_MENU + 10); /* under the way out */
    else if (!l->dpad.w) lv_obj_align(charge.mark, LV_ALIGN_TOP_MID, 0, ui.y + P(20));
    else if (foil_settings.big) lv_obj_align(charge.mark, LV_ALIGN_TOP_MID, P(46), ui.y + P(346)); /* over the B key */
    else lv_obj_align(charge.mark, LV_ALIGN_TOP_MID, 0, ui.y + P(13));
}

static void charge_tick(void)
{
    if (!charge.at || lv_tick_elaps(charge.at) < CHARGE_EVERY) return;
    bool charging = false;
    const int percent = ui_battery_now(&charging);
    charge.at = lv_tick_get();
    if (percent != charge.percent || charging != charge.charging || ui_charge() != charge.is) charge_draw(&keys.at);
}

/* A mark with no key drawn round it. It dims under a finger. */
static lv_obj_t *bare_key(const foil_rect_t *r, const lv_image_dsc_t *icon)
{
    lv_obj_t *o = raw(r, 0, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_style_opa(o, LV_OPA_40, LV_STATE_PRESSED);
    lv_obj_center(ui_icon(o, icon, ui.T->ink));
    return o;
}

static lv_obj_t *round_key(const foil_rect_t *r, const char *name)
{
    lv_obj_t *o = raw(r, BUTTER, LV_RADIUS_CIRCLE);
    ringed(o, ui_shade(BUTTER, 72));
    lv_obj_center(ui_text(o, name, ui_font(20), INK));
    return o;
}

/* On the tablet the way out is one key in the corner of every game and program, whatever draws the picture. */
static void wide_menu(void)
{
    const theme_t *t = ui_page_theme();
    foil_glass_key_look(t->card, t->line, t->ink);
    const foil_rect_t r = {WIDE_AT, WIDE_AT, WIDE_MENU, WIDE_MENU};
    lv_obj_t *k = raw(&r, t->card, WIDE_KEY_ROUND);
    lv_obj_set_style_border_width(k, 2, 0);
    lv_obj_set_style_border_color(k, C(t->line), 0);
    ui_press(k, BUTTER, ACT(A_GO, S_PAUSE));
    lv_obj_set_ext_click_area(k, WIDE_AT);
    lv_obj_center(ui_icon(k, &foil_icon_bars, t->ink));
}

/* The menu tab and the small keys: they stand beside the picture however the game is played. */
static void side_keys(const foil_play_layout_t *l)
{
    if (ui_wide()) wide_menu();
    if (!ui_wide() && foil_settings.pad) {
        /* The picture covers both rims here, so the keys stand over and under it: marks alone, and
         * only the two that are played with are filled. */
        const foil_rect_t top = rect(142, 9, 48, 40);
        lv_obj_t *menu = bare_key(&top, &foil_icon_bars);
        lv_obj_add_flag(menu, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(menu, P(8));
        lv_obj_add_event_cb(menu, ui_on_action, LV_EVENT_CLICKED, ACT(A_GO, S_PAUSE));
        lv_obj_t *view = bare_key(&l->view, &foil_icon_view);
        lv_obj_add_flag(view, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_ext_click_area(view, P(8));
        lv_obj_add_event_cb(view, ui_on_action, LV_EVENT_CLICKED, ACT(A_PAD, 0));
        keys.b = round_key(&l->b, "B");
        keys.a = round_key(&l->a, "A");
        if (l->start.w) {
            keys.start = bare_key(&l->start, &foil_icon_begin);
            if (l->select.w) keys.select = bare_key(&l->select, &foil_icon_pick);
        }
        return;
    }
    if (!ui_wide()) {
        /* The way out to the menu is a tab on the left rim, where the way back is on every other screen. */
        ui_rim_tab(true, &foil_icon_bars, ACT(A_GO, S_PAUSE));
        if (l->view.w) {
            lv_obj_t *view = east_key(&l->view, NULL, &foil_icon_view);
            lv_obj_add_flag(view, LV_OBJ_FLAG_CLICKABLE);
            lv_obj_add_event_cb(view, ui_on_action, LV_EVENT_CLICKED, ACT(A_PAD, 0));
        } else {
            ui_rim_tab(false, &foil_icon_view, ACT(A_PAD, 0));
        }
    }
    if (l->start.w && !ui_wide()) {
        /* Their names while there is room; from the larger picture on, a mark each. */
        keys.start = east_key(&l->start, "START", foil_settings.big ? &foil_icon_begin : NULL);
        if (l->select.w) keys.select = east_key(&l->select, "SELECT", foil_settings.big ? &foil_icon_pick : NULL);
    } else if (l->start.w) {
        keys.start = lone_key(&l->start, 2, ui.T->pill, "START", ui_font(12), ui.T->pill_text);
        if (l->select.w) keys.select = lone_key(&l->select, 2, ui.T->pill, "SELECT", ui_font(12), ui.T->pill_text);
    }
}

/* The recess a key sits in: its own shape, a little larger. */
static void recess(int x, int y, int w, int h, int radius, uint32_t color)
{
    const int more = P(4);
    const foil_rect_t r = {(int16_t) (x - more), (int16_t) (y - more), (int16_t) (w + more * 2), (int16_t) (h + P(CAP_LIFT) + more * 2)};
    raw(&r, color, radius + more);
}

/* The lower half of the body. The theme colours it, and it is the same for every system. */
static void plate(const foil_play_layout_t *l, bool dark)
{
    const uint32_t face = dark ? ui.T->card : ui.T->paper, hole = ui_shade(face, dark ? 50 : 84);
    const int top = l->picture.y + l->picture.h + P(5);
    const foil_rect_t at = {(int16_t) ui.x, (int16_t) top, (int16_t) ui.stage, (int16_t) (ui.y + ui.stage - top)};
    part(raw(&at, face, 0), 0, 0, at.w, P(2), dark ? ui.T->line : ui_shade(face, 80), 0);

    const foil_rect_t *c = &l->dpad;
    const int arm = c->w / 3, in = (c->w - arm) / 2;
    recess(c->x, c->y + in, c->w, arm, arm / 4, hole);
    recess(c->x + in, c->y, arm, c->h, arm / 4, hole);
    recess(l->a.x, l->a.y, l->a.w, l->a.h, l->a.w, hole);
    recess(l->b.x, l->b.y, l->b.w, l->b.h, l->b.w, hole);
}

/* The shell: one colour from rim to rim, the game's own, and a dark bezel round the glass. */
static void shell(const foil_play_layout_t *l)
{
    const bool dark = (ui.T->paper >> 8 & 255) < 128;
    /* One shell for every system: the colour of the device's own theme, not of the game. */
    /* On dark paper it stays near the paper, so the tabs and the bezel, which are cards, still show. */
    const uint32_t tint = dark ? ui_shade(ui.T->card, 62) : ui_shade(ui.T->paper, 93);
    const int rim = P(5);
    if (l->dpad.w) {
        /* Above the deck the shell wears the game's colour and the weave its page wears. */
        const foil_rect_t band = {(int16_t) ui.x, (int16_t) ui.y, (int16_t) ui.stage, (int16_t) (l->picture.y + l->picture.h + rim - ui.y)};
        ui_weave(raw(&band, tint, 0), tint);
        plate(l, dark);
    } else {
        lv_obj_t *all = ui_box(ui.root, 0, 0, BASE, BASE, tint, 0);
        ui_weave(all, tint);
    }
    const foil_rect_t bezel = {(int16_t) (l->picture.x - rim), (int16_t) (l->picture.y - rim), (int16_t) (l->picture.w + rim * 2),
                               (int16_t) (l->picture.h + rim * 2)};
    raw(&bezel, dark ? ui.T->card : NIGHT, P(9));
    if (l->picture.y - ui.y >= P(56)) {
        lv_obj_t *name;
        UI_AS_IS(name = ui_text(ui.root, foil_games[foil_ui_picked()].name, ui_font(16), dark ? ui.T->quiet : ui_shade(tint, 45)));
        lv_obj_set_width(name, P(170));
        lv_obj_set_height(name, lv_font_get_line_height(ui_font(16)));
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(name, LV_ALIGN_TOP_MID, 0, ui.y + P(24));
    }
}

void ui_play_screen(void)
{
    const foil_engine_t *e = foil_play_engine();
    foil_play_layout_t *l = &keys.at;
    memset(&keys, 0, sizeof keys);
    memset(&charge, 0, sizeof charge); /* its mark went with the screen before */
    if (!e) return;
    ui_play_layout(e, l);
    if (l->bare) {
        if (ui_wide()) {
            lv_obj_set_style_bg_color(ui.root, C(NIGHT), 0);
            wide_menu();
        }
        charge_draw(l);
        return;
    }
    if (!ui_wide()) shell(l);
    if (!l->dpad.w) {
        if (ui_wide()) lv_obj_set_style_bg_color(ui.root, C(NIGHT), 0);
        side_keys(l);
        charge_draw(l);
        return;
    }
    if (ui_wide()) {
        const int edge = P(14);
        const foil_rect_t window = {(int16_t) (l->picture.x - edge), (int16_t) (l->picture.y - edge),
                                    (int16_t) (l->picture.w + edge * 2), (int16_t) (l->picture.h + edge + P(6))};
        raw(&window, WINDOW, P(R_LARGE));
    }
    if (ui_wide() && l->picture.y - ui.y > P(26)) {
        const foil_rect_t stripe = {(int16_t) (l->picture.x + l->picture.w / 2 - P(50)), (int16_t) (l->picture.y - P(16)),
                                    (int16_t) P(100), (int16_t) P(3)};
        raw(&stripe, BUTTER, 2);
    }
    const foil_rect_t glass = l->picture;
    raw(&glass, NIGHT, 0);

    cross(&l->dpad);
    foil_rect_t pair = around(&l->a, &l->b);
    if (l->x.w) {
        const foil_rect_t other = around(&l->x, &l->y);
        pair = around(&pair, &other);
    }
    pair = roomy(pair);
    lv_obj_t *d = deck(pair, 1);
    const lv_font_t *font = ui_font(l->x.w ? 20 : 28);
    keys.b = key(d, &pair, &l->b, BUTTER, "B", font, INK);
    keys.a = key(d, &pair, &l->a, BUTTER, "A", font, INK);
    if (l->x.w) {
        keys.x = key(d, &pair, &l->x, ui.T->pill, "X", font, ui.T->pill_text);
        keys.y = key(d, &pair, &l->y, ui.T->pill, "Y", font, ui.T->pill_text);
    }
    if (l->l.w) {
        keys.l = lone_key(&l->l, 0, ui.T->pill, "L", ui_font(20), ui.T->pill_text);
        keys.r = lone_key(&l->r, 1, ui.T->pill, "R", ui_font(20), ui.T->pill_text);
    }
    side_keys(l);
    charge_draw(l);
}

static bool within(const foil_rect_t *r, const port_point_t *p, int reach)
{
    return r->w && p->x >= r->x - reach && p->x < r->x + r->w + reach && p->y >= r->y - reach && p->y < r->y + r->h + reach;
}

static void hold(lv_obj_t *o, bool on)
{
    if (!o || lv_obj_has_state(o, LV_STATE_PRESSED) == on) return;
    if (on) lv_obj_add_state(o, LV_STATE_PRESSED);
    else lv_obj_remove_state(o, LV_STATE_PRESSED);
}

static void tint(uint32_t turbo)
{
    const struct { lv_obj_t *key; uint32_t bit, own; } all[] = {{keys.a, FOIL_PAD_A, BUTTER}, {keys.b, FOIL_PAD_B, BUTTER}, {keys.x, FOIL_PAD_X, ui.T->pill}, {keys.y, FOIL_PAD_Y, ui.T->pill}};
    for (int i = 0; i < 4 && turbo != keys.tinted; i++) {
        if (!all[i].key || !((turbo ^ keys.tinted) & all[i].bit)) continue;
        const uint32_t color = turbo & all[i].bit ? TURBO : all[i].own;
        lv_obj_set_style_bg_color(all[i].key, C(color), 0);
        lv_obj_set_style_bg_color(all[i].key, C(ui_shade(color, 72)), LV_STATE_PRESSED);
    }
    keys.tinted = turbo;
}

/* The game reads fingers by itself, several at once; this only makes the keys under them sink. */
void ui_play_tick(void)
{
    const foil_play_layout_t *l = &keys.at;
    port_point_t points[5];
    bool a = false, b = false, x = false, y = false, left = false, right = false, start = false, select = false, arm[4] = {false};
    const int n = port_touch(points, 5);
    charge_tick();
    /* One that presses itself only wears its colour: going up and down it would draw the eye from the game. */
    tint(foil_play_turbo());
    if (!l->dpad.w) {
        const uint32_t pad = foil_play_pressed();
        hold(keys.a, pad & FOIL_PAD_A);
        hold(keys.b, pad & FOIL_PAD_B);
        hold(keys.start, pad & FOIL_PAD_START);
        hold(keys.select, pad & FOIL_PAD_SELECT);
        return;
    }
    for (int i = 0; i < n; i++) {
        const port_point_t *p = &points[i];
        a |= within(&l->a, p, KEY_REACH);
        b |= within(&l->b, p, KEY_REACH);
        x |= within(&l->x, p, KEY_REACH);
        y |= within(&l->y, p, KEY_REACH);
        left |= within(&l->l, p, KEY_REACH);
        right |= within(&l->r, p, KEY_REACH);
        start |= within(&l->start, p, SMALL_REACH);
        select |= within(&l->select, p, SMALL_REACH);
        if (!within(&l->dpad, p, DPAD_REACH)) continue;
        const int dx = p->x - (l->dpad.x + l->dpad.w / 2), dy = p->y - (l->dpad.y + l->dpad.h / 2);
        const int dead = l->dpad.w / 9;
        arm[0] |= dx < -dead;
        arm[1] |= dx > dead;
        arm[2] |= dy < -dead;
        arm[3] |= dy > dead;
    }
    hold(keys.a, a);
    hold(keys.b, b);
    hold(keys.x, x);
    hold(keys.y, y);
    hold(keys.l, left);
    hold(keys.r, right);
    hold(keys.start, start);
    hold(keys.select, select);
    for (int i = 0; i < 4; i++) hold(keys.arm[i], arm[i]);
}

/* rust/inkpress/src/moving.rs */
void foil_scene_paint(uint16_t *out, uint32_t side, const uint16_t *from, uint32_t w, uint32_t h, float dim);

/* A round key on the picture, and under it what it is set to. */
static void pause_key(int x, int y, const lv_image_dsc_t *image, const char *says, void *action)
{
    lv_obj_t *key = ui_box(ui.root, x - 30, y - 30, 60, 60, 0x303037, R_PILL);
    ui_press(key, 0x4a4a54, action);
    lv_obj_center(ui_icon(key, image, 0xffffff));
    lv_obj_t *words = ui_text(ui.root, says, &foil_text_20, 0xffffff);
    lv_obj_align(words, LV_ALIGN_CENTER, P(x - BASE / 2), P(y - BASE / 2 + 47));
}

/* On the round glass: the picture the game stopped at, dark, from rim to rim, and on it the key that goes on. */
static void round_pause(const char *picture, const char *colors, int next, bool program)
{
    lv_obj_set_style_bg_color(ui.root, C(NIGHT), 0);
#ifdef FOIL_MUSIC
    int w, h;
    uint16_t *px;
    const uint16_t *seen = foil_play_picture(&w, &h);
    lv_obj_t *sheet = seen ? ui_sheet(ui.root, ui.stage, ui.stage, &px) : NULL;
    if (sheet) {
        foil_scene_paint(px, (uint32_t) ui.stage, seen, (uint32_t) w, (uint32_t) h, .28f);
        lv_obj_set_pos(sheet, ui.x, ui.y);
    }
#endif
    UI_AS_IS(ui_line(50, 280, foil_games[foil_ui_picked()].name, &foil_bold_25, 0xffffff));

    lv_obj_t *play = ui_box(ui.root, BASE / 2 - 54, 100, 108, 108, BUTTER, R_PILL);
    ui_press(play, BUTTER_DOWN, ACT(A_GO, S_PLAY));
    lv_obj_align(ui_icon(play, &foil_icon_play, INK), LV_ALIGN_CENTER, P(2), 0);

    char loud[8];
    snprintf(loud, sizeof loud, "%d", foil_settings.volume);
    UI_AS_IS(pause_key(104, 142, &foil_icon_sound, loud, ACT(A_VOLUME, 0)));
    if (picture) pause_key(362, 142, &foil_icon_pad, picture, ACT(A_PAD, 0));

    lv_obj_t *leave = ui_box(ui.root, BASE / 2 - 150, 240, 300, 60, 0xffffff, R_PILL);
    ui_press(leave, 0xd6d6da, ACT(A_QUIT, 0));
    lv_obj_t *row = ui_group(leave, 10);
    ui_icon(row, &foil_icon_leave, INK);
    ui_text(row, "Save and leave", &foil_bold_25, INK);
    lv_obj_center(row);
    /* A program keeps what it wants as it goes, so there is no sitting to throw away. */
    if (!program) {
        leave = ui_box(ui.root, BASE / 2 - 130, 312, 260, 54, 0x303037, R_PILL);
        ui_press(leave, 0x4a4a54, ACT(A_QUIT, 1));
        lv_obj_center(ui_text(leave, "Leave without saving", &foil_text_20, 0xffffff));
    }
    /* A game made for one colour can be worn in several. */
    if (colors) {
        lv_obj_t *key = ui_box(ui.root, BASE / 2 - 75, 380, 150, 46, 0x303037, R_PILL);
        ui_press(key, 0x4a4a54, ACT(A_PALETTE, next));
        row = ui_group(key, 8);
        ui_icon(row, &foil_icon_paint, 0xffffff);
        ui_text(row, colors, &foil_text_20, 0xffffff);
        lv_obj_center(row);
    }
}

void ui_pause_screen(void)
{
    static const char *const TINTS[FOIL_GB_PALETTES] = {"Auto", "Leaf", "Gray", "Orange", "Blue", "Rose", "Sea", "Olive"};
    const char *const picture = foil_settings.pad ? "Full" : foil_settings.big ? "Large" : "Fit";
    const int next = (foil_settings.palette + 1) % FOIL_GB_PALETTES;
    const bool program = foil_play_engine() && !strcmp(foil_play_engine()->id, "app");
#ifdef FOIL_TABLET
    if (ui_wide()) {
        ui_tab_pause(program ? NULL : picture, foil_gb_tinted() ? TINTS[foil_settings.palette] : NULL, next, program);
        return;
    }
#endif
    round_pause(program ? NULL : picture, foil_gb_tinted() ? TINTS[foil_settings.palette] : NULL, next, program);
}
