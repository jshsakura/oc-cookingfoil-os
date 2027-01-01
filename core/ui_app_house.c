/*
 * The home of Home Assistant on the round glass (ha.h): a page of five for each room, and a dial for what can be more
 * than on and off. A press turns it on or off, a longer one opens its dial; the climate opens it at once.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chime.h"
#include "ha.h"
#include "hub.h"
#include "share.h"
#include "ui_kit.h"

enum { K_TURN = 1, K_AGAIN, K_FORGET, K_THING = 100 };
enum { A_PAGE_OF = 5, PAGES = 48, DIAL = 364, THICK = 26 };
#define ASKS_MS (10 * 60000) /* a token is not made in a moment: for so long the glass is lit and the page open */
#define HEATS 0xff8a5c
#define COOLS 0x5cb4ff

static struct {
    enum { ROOMS, KNOB, LINK, ASK } view;
    int page, seen;
    foil_ha_state_t state;
    foil_wifi_state_t wifi;
    char id[72];            /* what the dial is for: its place in the list may change */
    bool held, was_asked;   /* held: a finger is on the dial */
    uint32_t told_at, since, done_at;
    int value;              /* tenths of a degree, or percent */
    lv_obj_t *arc, *number;
} house;

/* ------------------------------------------------------------------ the pages */

static FOIL_FAR struct { short room, first, count; } sheet[PAGES];
static int sheets;

static bool is_told(const foil_ha_thing_t *t) { return t->kind == FOIL_HA_SENSOR || t->kind == FOIL_HA_CONTACT; }

/* They are sorted by room, and what only tells something comes last in each. */
static void lay_out(void)
{
    sheets = 0;
    for (int i = 0; i < foil_ha_count() && sheets < PAGES; i++) {
        const foil_ha_thing_t *t = foil_ha_thing(i);
        const bool last = sheets && sheet[sheets - 1].room == t->room;
        if (is_told(t)) {
            if (!last && foil_ha_room(t->room)[0]) sheet[sheets].room = (short) t->room, sheet[sheets].first = (short) i, sheet[sheets++].count = 0;
        } else if (last && sheet[sheets - 1].count && sheet[sheets - 1].count < A_PAGE_OF) {
            sheet[sheets - 1].count++;
        } else {
            sheet[sheets].room = (short) t->room, sheet[sheets].first = (short) i, sheet[sheets++].count = 1;
        }
    }
    if (house.page >= sheets) house.page = sheets ? sheets - 1 : 0;
}

static const lv_image_dsc_t *image_of(const foil_ha_thing_t *t)
{
    switch (t->kind) {
    case FOIL_HA_LIGHT: return &foil_icon_lamp;
    case FOIL_HA_CLIMATE: return &foil_icon_cool;
    case FOIL_HA_COVER: return &foil_icon_blind;
    case FOIL_HA_FAN: return &foil_icon_fan;
    case FOIL_HA_MEDIA: return &foil_icon_tv;
    case FOIL_HA_LOCK: return &foil_icon_lock;
    case FOIL_HA_VACUUM: return &foil_icon_robot;
    case FOIL_HA_SCENE: return &foil_icon_scene;
    default: return &foil_icon_plug;
    }
}

static void degrees(char *out, size_t size, float v)
{
    if (isnan(v)) snprintf(out, size, "--");
    else if (fabsf(v - roundf(v)) < .05f) snprintf(out, size, "%d°", (int) lroundf(v));
    else snprintf(out, size, "%.1f°", (double) v);
}

/* What the room tells: how warm, how damp, what stands open. */
static void tidings(int room, char *out, size_t size)
{
    char warm[16] = "", damp[40] = "", open_[40] = "";
    int open = 0;
    float air = NAN;
    for (int i = 0; i < foil_ha_count(); i++) {
        const foil_ha_thing_t *t = foil_ha_thing(i);
        if (t->room != room || !t->there) continue;
        if (t->kind == FOIL_HA_CONTACT) open += t->on;
        else if (t->kind == FOIL_HA_CLIMATE && isnan(air)) air = t->now;
        else if (t->kind == FOIL_HA_SENSOR && !warm[0] && !strcmp(t->type, "temperature")) snprintf(warm, sizeof warm, "%.6s°", t->state);
        else if (t->kind == FOIL_HA_SENSOR && !damp[0] && !strcmp(t->type, "humidity")) snprintf(damp, sizeof damp, ui_word("Humidity %.0f%%"), strtod(t->state, NULL));
    }
    if (!warm[0] && !isnan(air)) degrees(warm, sizeof warm, air);
    if (open) snprintf(open_, sizeof open_, ui_word("%d open"), open);
    snprintf(out, size, "%s%s%s%s%s", warm, warm[0] && damp[0] ? ", " : "", damp, (warm[0] || damp[0]) && open ? ", " : "", open_);
}

static void on_long(lv_event_t *e)
{
    const foil_ha_thing_t *t = foil_ha_thing((int) (intptr_t) lv_event_get_user_data(e));
    if (!t || !t->there || !(t->has_level || t->kind == FOIL_HA_CLIMATE)) return;
    lv_indev_wait_release(lv_indev_active());
    snprintf(house.id, sizeof house.id, "%s", t->id);
    house.view = KNOB;
    foil_chime(CHIME_OPEN);
    ui_again();
}

static void disc(int i, int x, int y)
{
    enum { SIDE = 110 };
    const foil_ha_thing_t *t = foil_ha_thing(i);
    const bool on = t->on && t->there;
    const uint32_t ground = !on ? ui.T->card : t->kind == FOIL_HA_CLIMATE ? strcmp(t->state, "cool") ? HEATS : COOLS : BUTTER, ink = on ? INK : ui.T->ink;
    char words[24];
    lv_obj_t *b = ui_box(ui.root, x - SIDE / 2, y - SIDE / 2, SIDE, SIDE, ground, R_PILL);
    ui_press(b, on ? ui_shade(ground, 80) : ui.T->line, ACT(A_TOOL, K_THING + i));
    lv_obj_add_event_cb(b, on_long, LV_EVENT_LONG_PRESSED, (void *) (intptr_t) i);
    lv_obj_align(ui_icon(b, image_of(t), ink), LV_ALIGN_TOP_MID, 0, P(20));
    lv_obj_t *name;
    if (t->kind == FOIL_HA_CLIMATE && t->there && !isnan(t->want)) {
        degrees(words, sizeof words, t->want);
        UI_AS_IS(name = ui_text(b, words, &foil_bold_25, ink));
    } else {
        UI_AS_IS(name = ui_text(b, t->name, &foil_text_20, ink));
        lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(name, P(90), lv_font_get_line_height(&foil_text_20));
        lv_obj_set_style_text_align(name, LV_TEXT_ALIGN_CENTER, 0);
    }
    lv_obj_align(name, LV_ALIGN_TOP_MID, 0, P(61));
    if (!t->there) lv_obj_set_style_opa(b, LV_OPA_40, 0);
}

/* Five stand as two over three, fewer in the middle. */
static void discs(int first, int count)
{
    static const short AT[A_PAGE_OF][A_PAGE_OF][2] = {
        {{233, 218}}, {{173, 218}, {293, 218}}, {{173, 160}, {293, 160}, {233, 266}},
        {{173, 160}, {293, 160}, {173, 276}, {293, 276}}, {{173, 160}, {293, 160}, {115, 266}, {233, 266}, {351, 266}}};
    for (int i = 0; i < count; i++) disc(first + i, AT[count - 1][i][0], AT[count - 1][i][1]);
}

static void dots(void)
{
    enum { MOST = 11 };
    if (sheets < 2) return;
    const int shown = sheets < MOST ? sheets : MOST, from = LV_CLAMP(0, house.page - MOST / 2, sheets - shown);
    lv_obj_t *row = ui_group(ui.root, 7);
    for (int i = 0; i < shown; i++) ui_box(row, 0, 0, from + i == house.page ? 20 : 8, 8, from + i == house.page ? BUTTER : ui.T->line, R_PILL);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(394));
}

static void rooms_screen(void)
{
    char words[120] = "";
    lay_out();
    if (!sheets) {
        UI_AS_IS(ui_head("Home Assistant"));
        if (house.state == FOIL_HA_WAITING || house.state == FOIL_HA_AWAY) {
            ui_spinner(203, 176, 60);
            ui_words(262, 300, house.state == FOIL_HA_WAITING ? "Connecting" : "No answer yet.\nIt keeps trying.", ui.T->quiet);
        } else if (house.state == FOIL_HA_REFUSED) {
            ui_words(190, 300, "The token was refused", ui.T->ink);
            ui_button(118, 250, 230, 60, "Connect again", ACT(A_TOOL, K_AGAIN));
        } else {
            ui_app_empty(&foil_icon_house, "Nothing is there to show", NULL);
        }
        return;
    }
    const int room = sheet[house.page].room, count = sheet[house.page].count;
    const char *name = foil_ha_room(room);
    if (name[0]) UI_AS_IS(ui_head(name));
    else UI_AS_IS(ui_head("Home Assistant"));
    if (count) discs(sheet[house.page].first, count);
    else lv_obj_align(ui_icon_duo(ui.root, &foil_icon_house), LV_ALIGN_CENTER, 0, P(-30));
    if (house.state == FOIL_HA_AWAY) {
        ui_line(346, 300, "Connecting again", &foil_text_20, ALERT);
    } else if (house.state == FOIL_HA_REFUSED) {
        ui_line(346, 300, "The token was refused", &foil_text_20, ALERT);
    } else {
        tidings(room, words, sizeof words);
        bool has_level = false;
        for (int i = 0; i < count; i++) has_level |= foil_ha_thing(sheet[house.page].first + i)->has_level;
        if (words[0]) UI_AS_IS(ui_line(346, 300, words, &foil_text_20, ui.T->quiet));
        else if (has_level) ui_line(346, 300, "Hold to adjust", &foil_text_20, ui.T->quiet);
    }
    dots();
}

/* ------------------------------------------------------------------ the dial */

static int chosen(void)
{
    for (int i = 0; i < foil_ha_count(); i++) if (!strcmp(foil_ha_thing(i)->id, house.id)) return i;
    return -1;
}

static int value_of(const foil_ha_thing_t *t)
{
    if (t->kind != FOIL_HA_CLIMATE) return t->on || t->kind == FOIL_HA_COVER ? t->level : 0;
    return isnan(t->want) ? (int) (t->least * 10) : (int) lroundf(t->want * 10);
}

static uint32_t tone_of(const foil_ha_thing_t *t)
{
    if (!t->on && t->kind != FOIL_HA_COVER) return ui.T->quiet;
    return t->kind != FOIL_HA_CLIMATE ? BUTTER : strcmp(t->state, "cool") ? HEATS : COOLS;
}

static void say_value(const foil_ha_thing_t *t)
{
    char words[24];
    if (!house.number) return;
    if (t->kind == FOIL_HA_CLIMATE) degrees(words, sizeof words, (float) house.value / 10);
    else snprintf(words, sizeof words, "%d%%", house.value);
    lv_label_set_text(house.number, words);
}

static void tell_value(int i, const foil_ha_thing_t *t)
{
    house.told_at = lv_tick_get();
    if (t->kind == FOIL_HA_CLIMATE) foil_ha_warmth(i, (float) house.value / 10);
    else foil_ha_level(i, house.value);
    house.seen = foil_ha_seen();
}

static void on_arc(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    const int i = chosen();
    /* The page that was here before goes after the new one has come. */
    if (lv_event_get_target(e) != house.arc) return;
    if (code == LV_EVENT_DELETE) house.arc = house.number = NULL, house.held = false;
    if (i < 0 || code == LV_EVENT_DELETE) return;
    const foil_ha_thing_t *t = foil_ha_thing(i);
    if (code == LV_EVENT_PRESSED) house.held = true;
    if (code == LV_EVENT_VALUE_CHANGED) {
        const int step = t->kind != FOIL_HA_CLIMATE ? 1 : t->step > 0 ? (int) lroundf(t->step * 10) : 5, v = lv_arc_get_value(house.arc);
        const int to = step > 1 ? (v + step / 2) / step * step : v;
        if (to == house.value) return;
        house.value = to;
        say_value(t);
        lv_obj_set_style_arc_color(house.arc, C(t->kind == FOIL_HA_CLIMATE ? tone_of(t) : BUTTER), LV_PART_INDICATOR);
        /* The lamp follows the finger, but is not told of every dot it goes. */
        if (lv_tick_elaps(house.told_at) > 350) tell_value(i, t);
    }
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        house.held = false;
        tell_value(i, t);
        ui_again();
    }
}

static void knob_screen(void)
{
    const int i = chosen();
    if (i < 0) {
        house.view = ROOMS;
        return rooms_screen();
    }
    const foil_ha_thing_t *t = foil_ha_thing(i);
    const uint32_t tone = tone_of(t);
    char words[64] = "", air[16];
    house.value = value_of(t);
    house.arc = lv_arc_create(ui.root);
    lv_obj_remove_style_all(house.arc);
    lv_obj_set_size(house.arc, P(DIAL), P(DIAL));
    lv_obj_center(house.arc);
    lv_arc_set_rotation(house.arc, 135);
    lv_arc_set_bg_angles(house.arc, 0, 270);
    if (t->kind == FOIL_HA_CLIMATE) lv_arc_set_range(house.arc, (int) (t->least * 10), (int) (t->most * 10));
    else lv_arc_set_range(house.arc, 0, 100);
    lv_arc_set_value(house.arc, house.value);
    for (int part = 0; part < 2; part++) {
        const lv_style_selector_t of = part ? LV_PART_INDICATOR : LV_PART_MAIN;
        lv_obj_set_style_arc_width(house.arc, P(THICK), of);
        lv_obj_set_style_arc_color(house.arc, C(part ? tone : ui.T->card), of);
        lv_obj_set_style_arc_rounded(house.arc, true, of);
    }
    lv_obj_set_style_bg_color(house.arc, C(ui.T->ink), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(house.arc, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_radius(house.arc, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_style_pad_all(house.arc, P(3), LV_PART_KNOB);
    lv_obj_add_flag(house.arc, LV_OBJ_FLAG_ADV_HITTEST); /* only the ring takes the finger, not what stands in it */
    lv_obj_remove_flag(house.arc, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_set_ext_click_area(house.arc, P(10));
    lv_obj_add_event_cb(house.arc, on_arc, LV_EVENT_ALL, NULL);

    lv_obj_align(ui_icon(ui.root, image_of(t), t->on ? tone : ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(108));
    UI_AS_IS(house.number = ui_line(150, 250, "", ui_font(84), ui.T->ink));
    say_value(t);
    UI_AS_IS(ui_line(250, 230, t->name, &foil_text_20, ui.T->ink));
    if (house.state == FOIL_HA_AWAY) {
        ui_line(276, 230, "Connecting again", &foil_text_20, ALERT);
    } else if (t->kind == FOIL_HA_CLIMATE && !isnan(t->now)) {
        degrees(air, sizeof air, t->now);
        snprintf(words, sizeof words, ui_word("Now %s"), air);
        UI_AS_IS(ui_line(276, 230, words, &foil_text_20, ui.T->quiet));
    }
    const char *key = t->kind == FOIL_HA_COVER ? t->on ? "Close" : "Open" : t->kind == FOIL_HA_MEDIA ? t->on ? "Pause" : "Carry on" : t->on ? "Turn off" : "Turn on";
    lv_obj_t *b = ui_box(ui.root, 163, 312, 140, 54, t->on ? ui.T->card : BUTTER, R_PILL);
    ui_press(b, t->on ? ui.T->line : BUTTER_DOWN, ACT(A_TOOL, K_TURN));
    lv_obj_center(ui_text(b, key, &foil_bold_25, t->on ? ui.T->ink : INK));
}

/* ------------------------------------------------------------------ how it is reached */

static void ask(void)
{
    house.view = ASK;
    house.since = lv_tick_get();
    house.done_at = 0;
    house.was_asked = false;
}

/* The page for the phone is open: the glass stays lit, and nobody else closes it. */
bool ui_house_asks(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_now() == S_APP && ui_tab_house_asks();
#endif
    return ui_now() == S_APP && house.view == ASK && foil_share_is_open() && lv_tick_elaps(house.since) < ASKS_MS;
}

static void ask_screen(void)
{
    UI_AS_IS(ui_head("Home Assistant"));
    house.was_asked = foil_share_ask();
    if (!house.was_asked) {
        const bool comes = house.wifi == FOIL_WIFI_JOINING || house.wifi == FOIL_WIFI_ASLEEP || house.wifi == FOIL_WIFI_UP;
        ui_words(170, 300, comes ? "Connecting" : "Needs Wi-Fi", ui.T->quiet);
        ui_lead(&foil_icon_wifi);
        if (!comes) ui_button(118, 250, 230, 60, "Wi-Fi", ACT(A_GO, S_WIFI));
        return;
    }
    const foil_ha_state_t is = foil_ha_has_token() ? foil_ha_state() : FOIL_HA_UNSET;
    if (house.done_at) {
        lv_obj_t *badge = ui_box(ui.root, 183, 140, 100, 100, BUTTER, R_PILL);
        lv_obj_center(ui_icon(badge, &foil_icon_check, INK));
        ui_line(262, 300, "Connected", &foil_bold_25, ui.T->ink);
        return;
    }
    ui_qr(foil_share_address(), 92, 176);
    ui_words(304, 300, is == FOIL_HA_REFUSED ? "The token was refused" : is == FOIL_HA_AWAY ? "Nobody answers there" : is == FOIL_HA_WAITING ? "Connecting" : "Scan with a phone\non the same Wi-Fi", is == FOIL_HA_REFUSED || is == FOIL_HA_AWAY ? ALERT : ui.T->ink);
}

static void link_screen(void)
{
    UI_AS_IS(ui_head("Home Assistant"));
    lv_obj_t *badge = ui_box(ui.root, 193, 118, 80, 80, ui.T->card, R_PILL);
    lv_obj_center(ui_icon_duo(badge, &foil_icon_house));
    ui_line(214, 320, house.state == FOIL_HA_READY ? "Connected" : house.state == FOIL_HA_REFUSED ? "The token was refused" : "Connecting again", &foil_bold_25, ui.T->ink);
    UI_AS_IS(ui_line(248, 320, foil_ha_address(), &foil_text_20, ui.T->quiet));
    ui_button(118, 290, 230, 56, "Connect again", ACT(A_TOOL, K_AGAIN));
    ui_app_trash(K_FORGET);
}

/* From the settings, which is the only way to it before there is a home. */
void ui_house_link(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house_link();
#endif
    if (foil_ha_has_token()) house.view = LINK;
    else ask();
    ui_app_show(&ui_app_house);
}

static void look(void)
{
    house.seen = foil_ha_seen();
    house.state = foil_ha_state();
    house.wifi = foil_wifi_state();
}

static void house_screen(void)
{
    foil_net_use();
    look();
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house();
#endif
    if (!foil_ha_has_token() && house.view != ASK) ask();
    if (house.view == ASK) ask_screen();
    else if (house.view == LINK) link_screen();
    else if (house.view == KNOB) knob_screen();
    else rooms_screen();
}

static void house_key(int n)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house_key(n);
#endif
    if (n >= K_THING) {
        const foil_ha_thing_t *t = foil_ha_thing(n - K_THING);
        if (!t || !t->there) return;
        if (t->kind == FOIL_HA_CLIMATE) {
            snprintf(house.id, sizeof house.id, "%s", t->id);
            house.view = KNOB;
        } else {
            foil_ha_press(n - K_THING);
        }
    } else if (n == K_TURN) {
        foil_ha_press(chosen());
    } else if (n == K_AGAIN) {
        ask();
    } else if (n == K_FORGET) {
        if (!ui_app_sure()) return;
        foil_ha_forget();
        house.page = 0;
        ask();
    }
    ui_again();
}

static void hear(void)
{
    char address[FOIL_SHARE_ADDRESS], token[FOIL_SHARE_TOKEN];
    if (house.done_at) {
        /* The phone still has to hear of it. */
        if (lv_tick_elaps(house.done_at) < 2500) return;
        foil_share_close();
        house.view = ROOMS, house.page = 0;
        return ui_again();
    }
    if (foil_share_told(address, token)) {
        const bool good = foil_ha_set_address(address) && foil_ha_set_token(token);
        memset(token, 0, sizeof token);
        house.since = lv_tick_get();
        foil_share_reply(good ? 'w' : 'x');
        return ui_again();
    }
    if (!foil_ha_has_token()) return;
    const foil_ha_state_t is = foil_ha_state();
    if (is == house.state) return;
    if (is == FOIL_HA_REFUSED || is == FOIL_HA_AWAY) foil_share_reply(is == FOIL_HA_AWAY ? 'a' : 'n');
    if (is == FOIL_HA_READY) foil_share_reply('y'), house.done_at = lv_tick_get(), foil_chime(CHIME_DONE);
}

static void house_tick(bool showing)
{
    static bool was;
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house_tick(showing);
#endif
    if (!showing) {
        if (was && house.view == ASK) foil_share_close();
        if (was) house.view = ROOMS;
        was = false;
        return;
    }
    was = true;
    if (foil_ha_has_token()) foil_ha_want();
    foil_ha_tick();
    if (house.view == ASK) {
        static uint32_t looked;
        if (foil_share_is_open() && lv_tick_elaps(house.since) >= ASKS_MS) return foil_share_close(), ui_back();
        hear();
        if (house.view != ASK) return;
        if (!house.was_asked && lv_tick_elaps(looked) > 400) {
            looked = lv_tick_get();
            if (foil_share_ask()) return ui_again();
        }
    }
    if (house.held) return;
    if (house.seen != foil_ha_seen() || house.state != foil_ha_state() || house.wifi != foil_wifi_state()) ui_again();
}

static bool house_back(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house_back();
#endif
    if (house.view == ASK) foil_share_close();
    if (house.view != KNOB && !(house.view == ASK && foil_ha_has_token())) return house.view = ROOMS, false;
    if (house.view == ASK) {
        house.view = LINK;
        ui_again();
        return true;
    }
    house.view = ROOMS;
    ui_again();
    return true;
}

static void house_turn(int by)
{
    const int i = chosen();
    if (house.view == KNOB && i >= 0) {
        const foil_ha_thing_t *t = foil_ha_thing(i);
        if (t->kind == FOIL_HA_CLIMATE) house.value = LV_CLAMP((int) (t->least * 10), house.value + by * (t->step > 0 ? (int) lroundf(t->step * 10) : 5), (int) (t->most * 10));
        else house.value = LV_CLAMP(0, house.value + by * 10, 100);
        tell_value(i, t);
        ui_again();
    } else if (house.view == ROOMS && sheets > 1) {
        house.page = (house.page + by + sheets) % sheets;
        ui_again();
    }
}

/* A drag across the rooms. False when there is none on that side. */
bool ui_house_swipe(int by)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return ui_tab_house_swipe(by);
#endif
    if (house.view != ROOMS || house.page + by < 0 || house.page + by >= sheets) return house.view == ROOMS && by > 0;
    house.page += by;
    ui_again();
    return true;
}

const ui_app_t ui_app_house = {&foil_icon_house, "Home Assistant", house_screen, house_key, house_tick, NULL, house_back, house_turn};
