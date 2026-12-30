/*
 * The tablet with a game pad in the hands. In a game the pad is the game's. Everywhere else its arrows move a ring from
 * one thing to press to the next, and the lower key puts a finger there: whatever a finger can do, and holding it, works
 * the same, and no screen has to know.
 */
#ifdef FOIL_TABLET

#include <stdlib.h>

#include "chime.h"
#include "src/misc/lv_event_private.h"
#include "music.h"
#include "pad.h"
#include "port_pad.h"
#include "ui_kit.h"

enum { MOST = 160, REST_MS = 20000, FIRST_MS = 380, NEXT_MS = 120, PULL = 6, RING = 4, MENU = 110 };

static struct {
    lv_obj_t *ring;
    lv_area_t at;          /* what it is around */
    bool is_shown, is_down;
    port_point_t finger;
    uint32_t moved, seen, repeat; /* when */
    uint32_t was, deaf;    /* held at the last look; held since before this screen, and not meant for it */
    screen_t on;
} my;

typedef struct { lv_obj_t *obj; lv_area_t at; } spot_t;
static spot_t spot[MOST];
static int spots;

/* The page of the keys. */
enum { ANSWER_MS = 10000 };
static struct {
    bool on;
    int waits;        /* which of KEYS wants to be pressed, or -1 */
    uint32_t since, says;
} keys = {.waits = -1};
static const struct { const char *name; uint32_t held; } KEYS[] = {
    {"Up", FOIL_HOLD_UP}, {"Down", FOIL_HOLD_DOWN}, {"Left", FOIL_HOLD_LEFT}, {"Right", FOIL_HOLD_RIGHT},
    {"A", FOIL_HOLD_EAST}, {"B", FOIL_HOLD_SOUTH}, {"X", FOIL_HOLD_NORTH}, {"Y", FOIL_HOLD_WEST},
    {"L", FOIL_HOLD_L}, {"R", FOIL_HOLD_R}, {"Select", FOIL_HOLD_SELECT}, {"Start", FOIL_HOLD_START}, {"Home", FOIL_HOLD_HOME}};
enum { KEY_COUNT = sizeof KEYS / sizeof *KEYS };

static int across(const lv_area_t *a) { return (a->x1 + a->x2) / 2; }
static int along(const lv_area_t *a) { return (a->y1 + a->y2) / 2; }

/* What can be seen of it; all of it when that is nothing, as of a row further down a list. */
static void place(lv_obj_t *o, lv_area_t *at)
{
    lv_obj_get_coords(o, at);
    lv_area_t seen = *at;
    for (lv_obj_t *p = lv_obj_get_parent(o); p; p = lv_obj_get_parent(p)) {
        lv_area_t in;
        lv_obj_get_coords(p, &in);
        seen = (lv_area_t){LV_MAX(seen.x1, in.x1), LV_MAX(seen.y1, in.y1), LV_MIN(seen.x2, in.x2), LV_MIN(seen.y2, in.y2)};
    }
    if (seen.x2 - seen.x1 > 16 && seen.y2 - seen.y1 > 16) *at = seen;
}

/* Does it do anything when it is pressed? Boxes that only scroll take fingers too. */
static bool answers(lv_obj_t *o)
{
    if (!lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) return false;
    for (uint32_t i = 0; i < lv_obj_get_event_count(o); i++) {
        const uint32_t what = lv_obj_get_event_dsc(o, i)->filter & ~(uint32_t) LV_EVENT_PREPROCESS;
        if (what == LV_EVENT_ALL || what == LV_EVENT_CLICKED || what == LV_EVENT_SHORT_CLICKED || what == LV_EVENT_PRESSED || what == LV_EVENT_RELEASED) return true;
    }
    return false;
}

static bool can_scroll(lv_obj_t *o)
{
    return lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && (lv_obj_get_scroll_bottom(o) > 0 || lv_obj_get_scroll_top(o) > 0 || lv_obj_get_scroll_right(o) > 0 || lv_obj_get_scroll_left(o) > 0);
}

static void collect(lv_obj_t *o, bool rolls)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    lv_area_t at;
    place(o, &at);
    const int w = lv_area_get_width(&at), h = lv_area_get_height(&at);
    const bool is_page = w * 10 > lv_display_get_horizontal_resolution(NULL) * 9 && h * 10 > lv_display_get_vertical_resolution(NULL) * 9;
    if (spots < MOST && !is_page && w > 16 && h > 16 && answers(o) && (rolls || lv_obj_is_visible(o))) spot[spots++] = (spot_t){o, at};
    rolls |= can_scroll(o);
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) collect(lv_obj_get_child(o, (int32_t) i), rolls);
}
static void look(void)
{
    spots = 0;
    lv_obj_update_layout(lv_screen_active());
    collect(lv_screen_active(), false);
}

static int gap(int a1, int a2, int b1, int b2) { return b1 > a2 ? b1 - a2 : a1 > b2 ? a1 - b2 : 0; }

/* The nearest one that way: what lies in line with it before what is closer but aside. */
static lv_obj_t *toward(uint32_t way)
{
    const bool level = way & (FOIL_HOLD_LEFT | FOIL_HOLD_RIGHT);
    const int sign = way & (FOIL_HOLD_LEFT | FOIL_HOLD_UP) ? -1 : 1;
    lv_obj_t *best = NULL;
    int least = INT32_MAX;
    for (int i = 0; i < spots; i++) {
        const lv_area_t *a = &spot[i].at;
        const int ahead = sign * (level ? across(a) - across(&my.at) : along(a) - along(&my.at));
        /* It has to reach further that way as well: what lies beside a tall card is not below it. */
        const int beyond = way & FOIL_HOLD_LEFT ? my.at.x1 - a->x1 : way & FOIL_HOLD_RIGHT ? a->x2 - my.at.x2 : way & FOIL_HOLD_UP ? my.at.y1 - a->y1 : a->y2 - my.at.y2;
        if (ahead < 8 || beyond < 8) continue;
        const int far = level ? gap(my.at.x1, my.at.x2, a->x1, a->x2) : gap(my.at.y1, my.at.y2, a->y1, a->y2);
        const int aside = level ? gap(my.at.y1, my.at.y2, a->y1, a->y2) : gap(my.at.x1, my.at.x2, a->x1, a->x2);
        const int off = abs(level ? along(a) - along(&my.at) : across(a) - across(&my.at));
        const int cost = far * 2 + ahead / 4 + aside * 6 + off / 3;
        if (cost < least) least = cost, best = spot[i].obj;
    }
    return best;
}

/* What the ring was around may have been drawn anew, or be gone. */
static lv_obj_t *nearest(int within)
{
    lv_obj_t *best = NULL;
    int least = within;
    for (int i = 0; i < spots; i++) {
        const lv_area_t *a = &spot[i].at;
        const int cost = abs(across(a) - across(&my.at)) + abs(along(a) - along(&my.at)) + (abs(lv_area_get_width(a) - lv_area_get_width(&my.at)) + abs(lv_area_get_height(a) - lv_area_get_height(&my.at))) / 2;
        if (cost < least) least = cost, best = spot[i].obj;
    }
    return best;
}

/* Where to begin: at the upper left of what is not the menu, whatever its size. */
static lv_obj_t *first(void)
{
    const int wide = lv_display_get_horizontal_resolution(NULL), high = lv_display_get_vertical_resolution(NULL);
    lv_obj_t *best = NULL;
    int least = INT32_MAX;
    for (int i = 0; i < spots; i++) {
        const lv_area_t *a = &spot[i].at;
        const bool menu = wide > high ? across(a) < MENU : along(a) > high - MENU;
        const int cost = gap(170, 170, a->x1, a->x2) + gap(110, 110, a->y1, a->y2) + (menu ? 10000 : 0);
        if (cost < least) least = cost, best = spot[i].obj;
    }
    return best;
}

static void hide(void)
{
    if (my.ring) lv_obj_add_flag(my.ring, LV_OBJ_FLAG_HIDDEN);
    my.is_shown = false;
}

static void surround(lv_obj_t *o)
{
    place(o, &my.at);
    if (!my.ring) {
        my.ring = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(my.ring);
        lv_obj_remove_flag(my.ring, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_border_width(my.ring, RING, 0);
        lv_obj_set_style_border_opa(my.ring, LV_OPA_COVER, 0);
    }
    const int radius = lv_obj_get_style_radius(o, 0), low = LV_MIN(lv_area_get_width(&my.at), lv_area_get_height(&my.at)) / 2;
    lv_obj_set_style_radius(my.ring, LV_MIN(radius, low) + RING, 0);
    lv_obj_set_style_border_color(my.ring, C(ui_accent), 0);
    lv_obj_set_pos(my.ring, my.at.x1 - RING, my.at.y1 - RING);
    lv_obj_set_size(my.ring, lv_area_get_width(&my.at) + 2 * RING, lv_area_get_height(&my.at) + 2 * RING);
    lv_obj_remove_flag(my.ring, LV_OBJ_FLAG_HIDDEN);
    my.is_shown = true;
}

/* With nothing more to go to that way, the page itself moves on. */
static void roll(lv_obj_t *o, int by, lv_obj_t **best, int *most)
{
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
    const int size = lv_obj_get_width(o) * lv_obj_get_height(o);
    if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && (by > 0 ? lv_obj_get_scroll_bottom(o) : lv_obj_get_scroll_top(o)) > 0 && size > *most) *best = o, *most = size;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) roll(lv_obj_get_child(o, (int32_t) i), by, best, most);
}

static void move(uint32_t way)
{
    look();
    my.moved = lv_tick_get();
    lv_obj_t *to = NULL;
    if (my.is_shown) {
        lv_obj_t *o = nearest(40);
        const int by = way & FOIL_HOLD_RIGHT ? 1 : way & FOIL_HOLD_LEFT ? -1 : 0;
        if (o && by && lv_obj_has_flag(o, UI_TURNS) && ui_tab_turn(by)) return foil_chime(CHIME_PAGE);
        to = toward(way);
    } else {
        /* The first press only shows where one is: where one was, or in the upper left of what is not the menu. */
        to = my.at.x2 > my.at.x1 ? nearest(INT32_MAX) : first();
    }
    if (to) {
        lv_obj_scroll_to_view_recursive(to, LV_ANIM_OFF);
        lv_obj_update_layout(lv_screen_active());
        surround(to);
        foil_chime_step(CHIME_KEY, way & (FOIL_HOLD_UP | FOIL_HOLD_RIGHT) ? 1 : 0);
    } else if (way & (FOIL_HOLD_UP | FOIL_HOLD_DOWN)) {
        lv_obj_t *page = NULL;
        int most = 0;
        const int by = way & FOIL_HOLD_DOWN ? 1 : -1;
        roll(lv_screen_active(), by, &page, &most);
        if (page) lv_obj_scroll_by_bounded(page, 0, -by * lv_obj_get_height(page) / 3, LV_ANIM_ON);
    }
}

/* Where on it a finger meets it and not something that lies on top. */
static bool meets(lv_obj_t *o, port_point_t *out)
{
    static const uint8_t AT[] = {50, 25, 75, 10, 90};
    /* A bar is taken by its knob, so that taking hold of it changes nothing. */
    if (lv_obj_has_flag(o, UI_BAR)) {
        lv_area_t knob;
        lv_obj_get_coords(lv_obj_get_child(o, -1), &knob);
        *out = (port_point_t){(int16_t) across(&knob), (int16_t) along(&knob)};
        return true;
    }
    for (int i = 0; i < 25; i++) {
        lv_point_t p = {my.at.x1 + lv_area_get_width(&my.at) * AT[i % 5] / 100, my.at.y1 + lv_area_get_height(&my.at) * AT[i / 5] / 100};
        if (p.x < 0 || p.y < 0 || p.x >= lv_display_get_horizontal_resolution(NULL) || p.y >= lv_display_get_vertical_resolution(NULL)) continue;
        for (lv_obj_t *hit = lv_indev_search_obj(lv_screen_active(), &p); hit; hit = lv_obj_get_parent(hit)) {
            if (hit != o && answers(hit)) break;
            if (hit != o) continue;
            *out = (port_point_t){(int16_t) p.x, (int16_t) p.y};
            return true;
        }
    }
    return false;
}

static void press(void)
{
    look();
    lv_obj_t *o = my.is_shown ? nearest(40) : NULL;
    if (!o) return move(0);
    surround(o);
    my.moved = lv_tick_get();
    if (!meets(o, &my.finger)) return;
    my.is_down = true;
    port_touch_as(my.finger.x, my.finger.y, true);
}

static void lift(void)
{
    if (!my.is_down) return;
    my.is_down = false;
    port_touch_as(0, 0, false);
}

/* The finger that is held down goes with the arrows: that pulls a bar, or a widget. */
static void pull(uint32_t held)
{
    if (!(held & FOIL_HOLD_ARROWS)) return;
    const int x = my.finger.x + (held & FOIL_HOLD_RIGHT ? PULL : held & FOIL_HOLD_LEFT ? -PULL : 0), y = my.finger.y + (held & FOIL_HOLD_DOWN ? PULL : held & FOIL_HOLD_UP ? -PULL : 0);
    my.finger.x = (int16_t) LV_CLAMP(0, x, lv_display_get_horizontal_resolution(NULL) - 1);
    my.finger.y = (int16_t) LV_CLAMP(0, y, lv_display_get_vertical_resolution(NULL) - 1);
    port_touch_as(my.finger.x, my.finger.y, true);
}

void ui_pad_tick(screen_t now)
{
    /* The setting is all that decides: the radio follows it. */
    static int powered = -1;
    if (powered != foil_settings.blue && lv_tick_get() > 4000) port_pad_power((powered = foil_settings.blue) != 0);

    const uint32_t held = port_pad_held();
    if (now != my.on) {
        /* What brought this screen is still held, and says nothing here. */
        my.deaf = held, my.on = now;
        hide();
        my.at = (lv_area_t){0};
        if (now != S_PLAY) foil_play_keys(0);
    }
    my.deaf &= held;
    const uint32_t mine = held & ~my.deaf, fresh = mine & ~my.was;
    my.was = mine;
    if (held) lv_display_trigger_activity(NULL);
    if (keys.on && (now != S_BLUE || port_pad_state() != PORT_PAD_ON)) keys.on = false, keys.waits = -1;
    if (keys.waits >= 0) {
        /* Whatever is pressed now is the answer, and nothing else. */
        uint16_t code;
        const uint32_t says = port_pad_says(&code);
        if (says != keys.says) {
            port_pad_assign(code, KEYS[keys.waits].held);
            keys.waits = -1;
            foil_chime(CHIME_ON);
        } else if (lv_tick_elaps(keys.since) > ANSWER_MS) {
            keys.waits = -1;
        }
        my.deaf = port_pad_held(), my.was = 0;
        return;
    }
    port_point_t p;
    if (!my.is_down && my.is_shown && (port_touch(&p, 1) > 0 || lv_tick_elaps(my.moved) > REST_MS)) hide();
    if (now == S_NONE) return lift();
    if (now == S_PLAY) {
        lift();
        foil_play_keys(foil_pad_game(mine));
        if (fresh & FOIL_HOLD_HOME) foil_ui_key(FOIL_KEY_HOME, false);
        return;
    }
    if (my.is_down) {
        if (!(mine & FOIL_HOLD_SOUTH)) lift();
        else if (lv_tick_elaps(my.seen) >= 16) my.seen = lv_tick_get(), pull(mine);
        return;
    }
    if (fresh & FOIL_HOLD_HOME) return foil_ui_key(FOIL_KEY_HOME, false);
    if (fresh & FOIL_HOLD_EAST) return now == S_PAUSE ? foil_ui_key(FOIL_KEY_HOME, false) : ui_do(ACT(A_BACK, 0));
    if (fresh & (FOIL_HOLD_L | FOIL_HOLD_R) && now != S_PAUSE) {
        foil_chime(CHIME_PAGE);
        return ui_tab_dock_step(fresh & FOIL_HOLD_R ? 1 : -1);
    }
    if (fresh & (FOIL_HOLD_START | FOIL_HOLD_PLAY)) foil_music_toggle();
    if (fresh & (FOIL_HOLD_R2 | FOIL_HOLD_NEXT)) foil_music_step(1);
    if (fresh & (FOIL_HOLD_L2 | FOIL_HOLD_PREV)) foil_music_step(-1);
    if (fresh & FOIL_HOLD_SOUTH) return press();
    const uint32_t way = mine & FOIL_HOLD_ARROWS;
    if (fresh & FOIL_HOLD_ARROWS) {
        move(fresh & FOIL_HOLD_ARROWS);
        my.repeat = lv_tick_get() + FIRST_MS;
    } else if (way && (int32_t) (lv_tick_get() - my.repeat) >= 0) {
        move(way);
        my.repeat = lv_tick_get() + NEXT_MS;
    } else if (my.is_shown && lv_tick_elaps(my.seen) > 60) {
        /* The page may have moved or been drawn anew under it. */
        my.seen = lv_tick_get();
        look();
        lv_obj_t *o = nearest(40);
        lv_area_t at = my.at;
        if (o) place(o, &at);
        if (!o) hide();
        else if (at.x1 != my.at.x1 || at.y1 != my.at.y1 || at.x2 != my.at.x2 || at.y2 != my.at.y2) surround(o);
    }
}

/* ------------------------------------------------------------------ the page in the settings */

int ui_pad_stamp(void)
{
    int n = 0;
    while (port_pad_found(n)) n++;
    return (keys.on ? 1 << 17 | (keys.waits + 1) << 18 : 0) | (int) port_pad_state() | n << 4 | (port_pad_battery() + 1) << 8 | (port_pad_name()[0] != 0) << 16;
}

const char *ui_pad_word(void)
{
    switch (port_pad_state()) {
    case PORT_PAD_NONE: return NULL;
    case PORT_PAD_OFF: return "Off";
    case PORT_PAD_ON: return "Connected";
    case PORT_PAD_JOINING: return "Connecting";
    default: return "Not connected";
    }
}

bool ui_pad_on_keys(void) { return keys.on; }
int ui_pad_waits(void) { return keys.waits; }
const char *ui_pad_key(int n) { return n >= 0 && n < KEY_COUNT ? KEYS[n].name : NULL; }
const char *ui_pad_key_now(int n)
{
    static char name[24];
    const uint16_t code = n >= 0 && n < KEY_COUNT ? port_pad_assigned(KEYS[n].held) : 0;
    name[0] = 0;
    if (code) foil_pad_key_name(code, name, sizeof name);
    return name;
}
bool ui_pad_back(void)
{
    const bool was = keys.on;
    keys.on = false, keys.waits = -1;
    return was;
}

void ui_pad_act(int n)
{
    if (n >= UI_PAD_KEY) {
        n -= UI_PAD_KEY;
        if (n >= KEY_COUNT) return;
        /* Pressed again while it waits, it is once more what the pad has it for. */
        if (keys.waits == n) {
            port_pad_assign(0, KEYS[n].held);
            keys.waits = -1;
            return;
        }
        uint16_t code;
        keys.says = port_pad_says(&code);
        keys.since = lv_tick_get();
        keys.waits = n;
    } else if (n == UI_PAD_KEYS || n == UI_PAD_KEYS_BACK) {
        keys.on = n == UI_PAD_KEYS;
        keys.waits = -1;
    } else if (n >= UI_PAD_PICK) {
        port_pad_pick(n - UI_PAD_PICK);
    } else if (n == UI_PAD_FORGET) {
        port_pad_forget();
    } else if (n == UI_PAD_SEARCH) {
        port_pad_search(port_pad_state() != PORT_PAD_SEARCHING);
    } else {
        foil_settings.blue = !foil_settings.blue;
        foil_settings_save();
        port_pad_power(foil_settings.blue);
        if (foil_settings.blue && !port_pad_name()[0]) port_pad_search(true);
    }
}

#endif
