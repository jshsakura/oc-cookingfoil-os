/* The month as a sheet, and what time it is elsewhere. Both only look. */
#include <stdio.h>
#include <time.h>

#include "ui_kit.h"
#include "zones.h"

/* ------------------------------------------------------------------ the calendar */

enum { D_BEFORE, D_AFTER, D_TODAY };
enum { CELL_W = 48, CELL_H = 43, LEFT = 65, TOP = 104 };

static int off; /* months from the one it is */

static void days_turn(int by)
{
    if (off + by < -1200 || off + by > 1200) return;
    off += by;
    ui_again();
}

static void days_key(int key)
{
    if (key == D_TODAY) off = 0, ui_again();
    else days_turn(key == D_AFTER ? 1 : -1);
}

static void days_screen(void)
{
    static const char *const WEEK[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const MONTHS[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    const struct tm now = ui_time();
    const int months = (now.tm_year + 1900) * 12 + now.tm_mon + off, year = months / 12, month = months % 12;
    char words[32];
    if (foil_settings.lang == 0) snprintf(words, sizeof words, "%d년 %d월", year, month + 1);
    else snprintf(words, sizeof words, "%s %d", MONTHS[month], year);
    ui_head(words);
    /* The month's own arrows, on either side of its name. */
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = ui_box(ui.root, i ? 316 : 110, 13, 40, 40, ui_wide() ? ui.T->card : ui_frame_tone(), KEY_ROUND);
        if (ui_wide()) lv_obj_set_pos(b, i ? ui.page_w - (ui_tall() ? 70 : 100) : ui_tall() ? 28 : 48, ui.page_h / 2 - 30); /* at the sides of the card */
        lv_obj_t *arrow = ui_icon(b, &foil_icon_next, ui_frame_mark());
        if (!i) lv_image_set_rotation(arrow, 1800);
        lv_obj_center(arrow);
        ui_press(b, BUTTER, ACT(A_TOOL, i ? D_AFTER : D_BEFORE));
        lv_obj_set_ext_click_area(b, P(10));
    }
    const int first = foil_weekday(year, month, 1), days = foil_month_days(year, month);
    /* A month of five weeks has more air than one of six. */
    const int weeks = (first + days + 6) / 7, tall = weeks > 5 ? CELL_H : CELL_H + 6;
    for (int i = 0; i < 7; i++) {
        lv_obj_t *t = ui_text(ui.root, WEEK[i], &foil_text_20, i ? ui.T->quiet : ALERT);
        lv_obj_align(t, LV_ALIGN_TOP_MID, P(LEFT + i * CELL_W + CELL_W / 2 - BASE / 2), ui.y + P(70));
    }
    for (int d = 1; d <= days; d++) {
        const int place = first + d - 1, x = LEFT + place % 7 * CELL_W, y = TOP + place / 7 * tall;
        const bool today = off == 0 && d == now.tm_mday;
        lv_obj_t *cell = ui_box(ui.root, x + (CELL_W - 42) / 2, y, 42, 42, BUTTER, R_PILL);
        if (!today) lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
        snprintf(words, sizeof words, "%d", d);
        lv_obj_center(ui_text(cell, words, &foil_bold_25, today ? INK : place % 7 ? ui.T->ink : ALERT));
    }
    if (off) ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, D_TODAY));
    ui_app_modes();
}

const ui_app_t ui_app_days = {&foil_icon_cal, "Calendar", days_screen, days_key, NULL, NULL, NULL, days_turn};

/* ------------------------------------------------------------------ elsewhere */

static int minute = -1;

static void world_screen(void)
{
    struct tm here = ui_time();
    minute = here.tm_min;
    if (here.tm_year <= 124) {
        ui_head("World clock");
        ui_app_empty(&foil_icon_world, "Setting the time");
        return ui_app_modes();
    }
    const int64_t now = mktime(&here);
    lv_obj_t *l = ui_list("World clock");
    for (int i = 0; i < FOIL_ZONES; i++) {
        const struct tm there = foil_zone_time(i, now);
        const int days = there.tm_year != here.tm_year ? there.tm_year - here.tm_year : there.tm_yday - here.tm_yday;
        char words[48];
        snprintf(words, sizeof words, "%s%s%d:%02d", days ? ui_word(days > 0 ? "Tomorrow" : "Yesterday") : "", days ? "  " : "", there.tm_hour, there.tm_min);
        ui_lead(there.tm_hour >= 6 && there.tm_hour < 18 ? &foil_icon_sun : &foil_icon_moon);
        ui_row(l, foil_zone_name(i), words, NULL);
    }
    ui_app_modes();
}

static void world_tick(bool showing)
{
    if (showing && ui_time().tm_min != minute) ui_again();
}

#ifdef FOIL_TABLET
int ui_world_minute(int zone, const char **name)
{
    struct tm here = ui_time();
    const struct tm there = foil_zone_time(zone, mktime(&here));
    *name = foil_zone_name(zone);
    return there.tm_hour * 60 + there.tm_min;
}

int ui_month(int *days)
{
    const struct tm now = ui_time();
    *days = foil_month_days(now.tm_year + 1900, now.tm_mon);
    return foil_weekday(now.tm_year + 1900, now.tm_mon, 1);
}
#endif

const ui_app_t ui_app_world = {&foil_icon_world, "World clock", world_screen, NULL, world_tick, NULL, NULL, NULL};
