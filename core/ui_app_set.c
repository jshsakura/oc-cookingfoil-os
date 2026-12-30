/*
 * The page of the date and the time: turned by hand, asked from the internet, or from a phone by Bluetooth.
 *
 * What is set by hand is kept as how far it is from the clock the networks set. So that one stays right for whatever
 * needs it (a certificate, the age of a file), nothing a network says later moves the hands back, and asking the
 * internet again is all it takes to be done with it.
 */
#include "ui_kit.h"

#ifdef FOIL_TABLET
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "hub.h"
#include "hub_blue.h"
#include "port.h"
#include "zones.h"

enum { YEAR, MONTH, DAY, HOUR, MINUTE, FIELDS };
enum { FIRST_YEAR = 2025, LAST_YEAR = 2060 };
#define CLOCK_SET 1735689600 /* 2025; a clock before this was never set */
#define ASK_US (20 * 1000000LL)
#define AGAIN_US (5 * 1000000LL)

static const ui_app_t ui_app_set;
static lv_obj_t *wheel[FIELDS];
static struct {
    ui_clock_said_t said;
    int64_t asked_at, next_at, told; /* when the internet was asked, is asked again; what the phone had said before */
} ask;
static bool is_stale;  /* who told the time is another than what is written */
static int drawn = -1; /* the minute that is shown */

static bool is_known(void) { return time(NULL) >= CLOCK_SET; }
static int most_days(const struct tm *t) { return foil_month_days(t->tm_year + 1900, t->tm_mon); }
static int first_of(int which) { return which == YEAR ? FIRST_YEAR : which == MONTH || which == DAY ? 1 : 0; }
static int value_of(const struct tm *t, int which)
{
    const int of[FIELDS] = {t->tm_year + 1900, t->tm_mon + 1, t->tm_mday, t->tm_hour, t->tm_min};
    return of[which];
}

static void keep(long ahead)
{
    if (foil_settings.ahead == ahead) return;
    foil_settings.ahead = ahead;
    foil_settings_save();
}

/* ------------------------------------------------------------------ the wheels */

static void fill(int which, const struct tm *t)
{
    static char lines[60 * 12];
    const int last[FIELDS] = {LAST_YEAR, 12, most_days(t), 23, 59};
    size_t n = 0;
    for (int v = first_of(which); v <= last[which]; v++) {
        const char *end = v < last[which] ? "\n" : "";
        if (which == HOUR && foil_settings.ampm) n += (size_t) snprintf(lines + n, sizeof lines - n, "%s %d%s", ui_word(v < 12 ? "AM" : "PM"), (v + 11) % 12 + 1, end);
        else n += (size_t) snprintf(lines + n, sizeof lines - n, which == HOUR || which == MINUTE ? "%02d%s" : "%d%s", v, end);
    }
    lv_roller_set_options(wheel[which], lines, LV_ROLLER_MODE_NORMAL);
}

static struct tm shown(void)
{
    struct tm t = ui_time();
    if (t.tm_year + 1900 < FIRST_YEAR) t = (struct tm) {.tm_year = 127, .tm_mday = 1, .tm_hour = 12};
    return t;
}

static void on_wheel(lv_event_t *e)
{
    const int which = (int) (intptr_t) lv_event_get_user_data(e);
    struct tm t = shown();
    const int to = first_of(which) + (int) lv_roller_get_selected(wheel[which]);
    int *const at[FIELDS] = {&t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min};
    const int was_days = most_days(&t);
    const bool was_ahead = foil_settings.ahead != 0;
    *at[which] = which == YEAR ? to - 1900 : which == MONTH ? to - 1 : to;
    if (t.tm_mday > most_days(&t)) t.tm_mday = most_days(&t);
    if (which == HOUR || which == MINUTE) t.tm_sec = 0;
    t.tm_isdst = -1;
    const int64_t want = (int64_t) mktime(&t);
    if (is_known()) keep((long) (want - (int64_t) time(NULL)));
    else port_clock_set(want), keep(0);
    if (most_days(&t) != was_days) fill(DAY, &t);
    lv_roller_set_selected(wheel[DAY], (uint32_t) t.tm_mday - 1, LV_ANIM_OFF);
    if (ask.said != UI_CLOCK_QUIET || was_ahead != (foil_settings.ahead != 0)) is_stale = true; /* not from within the wheel */
    ask.said = UI_CLOCK_QUIET;
    drawn = ui_time().tm_min;
    ui_tab_clock_face();
}

static void on_gone(lv_event_t *e) { wheel[(int) (intptr_t) lv_event_get_user_data(e)] = NULL; }

/* In pixels, wherever the stage stands. */
void ui_clock_wheel(lv_obj_t *on, int which, int x, int y, int w, int h)
{
    const struct tm t = shown();
    lv_obj_t *r = wheel[which] = lv_roller_create(on);
    fill(which, &t);
    lv_obj_set_pos(r, x, y);
    lv_obj_set_width(r, w);
    lv_obj_set_style_bg_opa(r, 0, 0);
    lv_obj_set_style_border_width(r, 0, 0);
    lv_obj_set_style_text_font(r, &foil_bold_25, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(ui.T->quiet), 0);
    lv_obj_set_style_text_align(r, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(r, 26, 0);
    lv_obj_set_style_text_color(r, lv_color_hex(ui.T->ink), LV_PART_SELECTED);
    lv_obj_set_style_text_font(r, &foil_bold_25, LV_PART_SELECTED);
    lv_obj_set_style_bg_opa(r, 0, LV_PART_SELECTED);
    lv_obj_set_style_anim_duration(r, 200, 0);
    lv_obj_set_height(r, h);
    lv_obj_remove_flag(r, (lv_obj_flag_t) (LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_SCROLL_CHAIN));
    lv_roller_set_selected(r, (uint32_t) (value_of(&t, which) - first_of(which)), LV_ANIM_OFF);
    lv_obj_add_event_cb(r, on_wheel, LV_EVENT_VALUE_CHANGED, (void *) (intptr_t) which);
    lv_obj_add_event_cb(r, on_gone, LV_EVENT_DELETE, (void *) (intptr_t) which);
}

/* ------------------------------------------------------------------ asking for it */

static void set_key(int key)
{
    switch (key) {
    case UI_CLOCK_NET:
        keep(0);
        foil_net_use();
        ask.asked_at = port_us(), ask.next_at = ask.asked_at + AGAIN_US;
        ask.said = UI_CLOCK_ASKING;
        port_clock_ask();
        break;
    case UI_CLOCK_PHONE:
        if (foil_blue_state() == FOIL_BLUE_NONE) {
            ask.said = UI_CLOCK_NO_BLUE;
            break;
        }
        keep(0);
        ask.told = foil_blue_told();
        ask.said = foil_blue_known() ? UI_CLOCK_CALLING : UI_CLOCK_PAIRING;
        foil_blue_known() ? foil_blue_ask() : foil_blue_pair();
        break;
    case UI_CLOCK_FORGET:
        foil_blue_forget();
        ask.said = UI_CLOCK_QUIET;
        break;
    case UI_CLOCK_STOP:
        if (ask.said == UI_CLOCK_PAIRING || ask.said == UI_CLOCK_CALLING) foil_blue_stop();
        ask.said = UI_CLOCK_QUIET;
        break;
    case UI_CLOCK_HOURS:
        foil_settings.ampm = !foil_settings.ampm;
        foil_settings_save();
        break;
    default: return;
    }
    ui_again();
}

static void listen(void)
{
    const int64_t now = port_us();
    const ui_clock_said_t was = ask.said;
    if (was == UI_CLOCK_ASKING) {
        if (port_clock_came() >= ask.asked_at) ask.said = UI_CLOCK_BY_NET;
        else if (now - ask.asked_at > ASK_US) ask.said = foil_wifi_state() == FOIL_WIFI_UP ? UI_CLOCK_NO_ANSWER : UI_CLOCK_NO_NET;
        else if (now > ask.next_at) ask.next_at = now + AGAIN_US, foil_net_use(), port_clock_ask();
    } else if (was == UI_CLOCK_PAIRING || was == UI_CLOCK_CALLING) {
        const foil_blue_state_t is = foil_blue_state();
        if (foil_blue_told() != ask.told) ask.said = UI_CLOCK_BY_PHONE;
        else if (is != FOIL_BLUE_PAIRING && is != FOIL_BLUE_ASKING) ask.said = UI_CLOCK_NO_PHONE;
    }
    if (ask.said != was) ui_again();
}

static void set_tick(bool showing)
{
    if (!showing) return;
    listen();
    if (is_stale && lv_indev_get_state(lv_indev_get_next(NULL)) != LV_INDEV_STATE_PRESSED) {
        is_stale = false;
        ui_again();
        return;
    }
    const struct tm now = ui_time();
    if (now.tm_min == drawn || lv_indev_get_state(lv_indev_get_next(NULL)) == LV_INDEV_STATE_PRESSED) return;
    drawn = now.tm_min;
    for (int i = 0; i < FIELDS; i++) {
        if (wheel[i] && now.tm_year + 1900 >= FIRST_YEAR) lv_roller_set_selected(wheel[i], (uint32_t) (value_of(&now, i) - first_of(i)), LV_ANIM_ON);
    }
    ui_tab_clock_face();
}

static void set_screen(void)
{
    drawn = ui_time().tm_min;
    const ui_clock_t c = {.said = ask.said, .is_known = is_known(), .is_by_hand = foil_settings.ahead != 0, .has_phone = foil_blue_known(), .phone_finds = foil_blue_name()};
    ui_tab_clock(&c);
}

void ui_clock_ask(void)
{
    /* A phone may still be on its way in since the page was left. */
    ask.said = foil_blue_state() == FOIL_BLUE_PAIRING ? UI_CLOCK_PAIRING : UI_CLOCK_QUIET;
    ask.told = foil_blue_told();
    ui_app_show(&ui_app_set);
}

static const ui_app_t ui_app_set = {&foil_icon_clock, "Date and time", set_screen, set_key, set_tick, NULL, NULL, NULL};

const ui_app_t *ui_app_set_page(void) { return &ui_app_set; }
#endif
