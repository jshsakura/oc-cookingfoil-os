/*
 * The clock set by hand, for a tablet that has never been on a network. Whatever a network says later wins.
 */
#include "ui_kit.h"

#ifdef FOIL_TABLET
#include <stdio.h>
#include <time.h>

#include "hub.h"
#include "port.h"
#include "zones.h"

enum { YEAR, MONTH, DAY, HOUR, MINUTE, FIELDS, K_SAVE = 100 };
enum { FIRST_YEAR = 2025, LAST_YEAR = 2060 };

static const ui_app_t ui_app_set;
static int field[FIELDS];
static bool is_open; /* false until it has taken over what the clock says now */

static int most_days(void) { return foil_month_days(field[YEAR], field[MONTH] - 1); }

static void take_over(void)
{
    const struct tm now = ui_time();
    const bool set = now.tm_year + 1900 >= FIRST_YEAR;
    const int then[FIELDS] = {set ? now.tm_year + 1900 : 2027, set ? now.tm_mon + 1 : 1, set ? now.tm_mday : 1, set ? now.tm_hour : 12, set ? now.tm_min : 0};
    for (int i = 0; i < FIELDS; i++) field[i] = then[i];
    is_open = true;
}

static void set_key(int key)
{
    if (key == K_SAVE) {
        struct tm at = {.tm_year = field[YEAR] - 1900, .tm_mon = field[MONTH] - 1, .tm_mday = field[DAY], .tm_hour = field[HOUR], .tm_min = field[MINUTE], .tm_isdst = -1};
        port_clock_set((int64_t) mktime(&at));
        is_open = false;
        ui_go(S_MENU);
        return;
    }
    if (key < 0 || key >= FIELDS * 2) return;
    /* Two keys to a field: the even one goes up. Every field goes round at its ends. */
    const int which = key / 2, by = key % 2 ? -1 : 1;
    const int first[FIELDS] = {FIRST_YEAR, 1, 1, 0, 0}, last[FIELDS] = {LAST_YEAR, 12, most_days(), 23, 59};
    const int next = field[which] + by;
    field[which] = next > last[which] ? first[which] : next < first[which] ? last[which] : next;
    if (field[DAY] > most_days()) field[DAY] = most_days();
    ui_again();
}

/* A network keeps it right by itself: then there is nothing to set, and what is set by hand would not last. */
static bool is_kept(void) { return foil_wifi_state() == FOIL_WIFI_UP && ui_time().tm_year + 1900 >= FIRST_YEAR; }
static int drawn = -1;

static void kept_screen(void)
{
    static const char *const DAYS[7] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    const struct tm now = ui_time();
    char words[64];
    drawn = now.tm_min;
    snprintf(words, sizeof words, "%d:%02d", now.tm_hour, now.tm_min);
    lv_obj_align(ui_text(ui.root, words, ui_font(96), ui.T->ink), LV_ALIGN_CENTER, 0, P(-54));
    snprintf(words, sizeof words, "%d. %d. %d. (%s)", now.tm_year + 1900, now.tm_mon + 1, now.tm_mday, ui_word(DAYS[now.tm_wday]));
    lv_obj_align(ui_text(ui.root, words, &foil_bold_25, ui.T->ink), LV_ALIGN_CENTER, 0, P(22));
    lv_obj_t *row = ui_group(ui.root, 8);
    ui_icon(row, &foil_icon_wifi, ui.T->good);
    ui_text(row, "Set by itself over the internet", &foil_text_20, ui.T->quiet);
    lv_obj_align(row, LV_ALIGN_CENTER, 0, P(74));
}

static void set_tick(bool showing)
{
    static bool was;
    if (!showing) return;
    const bool kept = is_kept();
    if (kept != was || (kept && ui_time().tm_min != drawn)) was = kept, ui_again();
}

static void set_screen(void)
{
    enum { KEY = 58 };
    const int WIDE = ui_tall() ? 78 : 104, STEP = ui_tall() ? 84 : 114, LEFT = (466 - STEP * FIELDS + STEP - WIDE) / 2;
    static const char *const NAMES[FIELDS] = {"Year", "Month", "Day", "Hour", "Minute"};
    if (!is_open) take_over();
    ui_head("Date and time");
    if (is_kept()) return kept_screen();
    for (int i = 0; i < FIELDS; i++) {
        const int x = LEFT + i * STEP;
        char words[8];
        lv_obj_t *card = ui_box(ui.root, x, 72, WIDE, 246, ui.T->card, 24);
        ui_press(card, ui.T->card, ACT(A_TOOL, -1));
        lv_obj_align(ui_text(card, NAMES[i], &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_MID, 0, P(70));
        snprintf(words, sizeof words, i == YEAR ? "%d" : "%02d", field[i]);
        lv_obj_align(ui_text(card, words, ui_font(ui_tall() ? 28 : 34), ui.T->ink), LV_ALIGN_CENTER, 0, P(12));
        for (int down = 0; down < 2; down++) {
            lv_obj_t *key = ui_box(card, 8, down ? 246 - KEY - 8 : 8, WIDE - 16, KEY, ui.T->line, 20);
            ui_press(key, BUTTER, ACT(A_TOOL, i * 2 + down));
            lv_obj_center(ui_text(key, down ? "-" : "+", ui_font(30), ui.T->ink));
        }
    }
    ui_lead(&foil_icon_check);
    ui_button(128, 336, 210, 60, "Save", ACT(A_TOOL, K_SAVE));
}

void ui_clock_ask(void)
{
    is_open = false;
    ui_app_show(&ui_app_set);
}

static const ui_app_t ui_app_set = {&foil_icon_clock, "Date and time", set_screen, set_key, set_tick, NULL, NULL, NULL};

const ui_app_t *ui_app_set_page(void) { return &ui_app_set; }
#endif
