/*
 * Alarms by the wall clock. The next one due is worked out as a moment and handed to the
 * device, which wakes for it from sleep; it calls until someone answers or a minute is up.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "chime.h"
#include "ui_kit.h"

enum { ALARMS = 8, CALL_EVERY_MS = 3000, CALLS = 20, LATE = 600 };
enum { L_ADD = 1000, L_ON, L_DAILY, L_DELETE, L_OK };

static struct {
    struct {
        int hour, minute;
        bool on, daily;
    } one[ALARMS];
    int count, open; /* the one being set, or -1 */
    bool read;
    int64_t next;    /* seconds since 1970, 0 for none */
    int which;       /* the one that is due then */
    int ringing;     /* calls left */
    uint32_t called;
    lv_obj_t *hour, *minute;
} alarms = {.open = -1};

static void path_of(char *out, size_t size) { snprintf(out, size, "%s/config/alarms.txt", port_home_dir()); }

static bool clock_known(void) { return ui_time().tm_year > 124; }

static void plan(void)
{
    const time_t now = ui_clock();
    alarms.next = 0;
    if (!clock_known()) return;
    for (int i = 0; i < alarms.count; i++) {
        if (!alarms.one[i].on) continue;
        struct tm tm;
        localtime_r(&now, &tm);
        tm.tm_hour = alarms.one[i].hour;
        tm.tm_min = alarms.one[i].minute;
        tm.tm_sec = 0;
        int64_t at = mktime(&tm);
        if (at <= now) at += 24 * 3600;
        if (alarms.next && at >= alarms.next) continue;
        alarms.next = at;
        alarms.which = i;
    }
}

static void load(void)
{
    char path[200];
    int hour, minute, on, daily;
    alarms.read = true;
    path_of(path, sizeof path);
    FILE *f = fopen(path, "r");
    while (f && alarms.count < ALARMS && fscanf(f, "%d:%d %d %d", &hour, &minute, &on, &daily) == 4) {
        if (hour < 0 || hour > 23 || minute < 0 || minute > 59) continue;
        alarms.one[alarms.count].hour = hour;
        alarms.one[alarms.count].minute = minute;
        alarms.one[alarms.count].on = on != 0;
        alarms.one[alarms.count++].daily = daily != 0;
    }
    if (f) fclose(f);
    plan();
}

static void save(void)
{
    char path[200], all[ALARMS * 16];
    int n = 0;
    for (int i = 0; i < alarms.count; i++) {
        n += snprintf(all + n, sizeof all - (size_t) n, "%02d:%02d %d %d\n", alarms.one[i].hour, alarms.one[i].minute, alarms.one[i].on, alarms.one[i].daily);
    }
    path_of(path, sizeof path);
    if (!foil_write_file(path, all, (size_t) n)) ui_fail("Could not save. Please check the storage");
    plan();
}

static void alarm_key(int key)
{
    if (key == L_OK) {
        alarms.ringing = 0;
        return ui_again();
    }
    if (key == L_ADD) {
        const struct tm tm = ui_time();
        alarms.open = alarms.count++;
        alarms.one[alarms.open].hour = (tm.tm_hour + 1) % 24;
        alarms.one[alarms.open].minute = 0;
        alarms.one[alarms.open].on = alarms.one[alarms.open].daily = true;
    } else if (key == L_ON) {
        alarms.one[alarms.open].on = !alarms.one[alarms.open].on;
    } else if (key == L_DAILY) {
        alarms.one[alarms.open].daily = !alarms.one[alarms.open].daily;
    } else if (key == L_DELETE) {
        if (!ui_app_sure()) return;
        memmove(alarms.one + alarms.open, alarms.one + alarms.open + 1, sizeof alarms.one[0] * (size_t) (--alarms.count - alarms.open));
        alarms.open = -1;
    } else if (key >= 0 && key < alarms.count) {
        alarms.open = key;
        return ui_again();
    }
    ui_again();
    save();
}

/* A wheel came to rest. The file is written when the page is left, not at every notch. */
static void turned(lv_event_t *e)
{
    lv_obj_t *wheel = lv_event_get_target(e);
    if (alarms.open < 0) return;
    if (wheel == alarms.hour) alarms.one[alarms.open].hour = (int) lv_roller_get_selected(wheel);
    else alarms.one[alarms.open].minute = (int) lv_roller_get_selected(wheel);
    alarms.one[alarms.open].on = true;
}

lv_obj_t *ui_wheel(lv_obj_t *card, int x, int count, int at, lv_event_cb_t turned)
{
    char all[60 * 3 + 1];
    int n = 0;
    for (int i = 0; i < count; i++) n += snprintf(all + n, sizeof all - (size_t) n, i ? "\n%02d" : "%02d", i);
    lv_obj_t *w = lv_roller_create(card);
    lv_obj_remove_style_all(w);
    lv_roller_set_options(w, all, LV_ROLLER_MODE_INFINITE);
    lv_obj_set_style_text_font(w, ui_font(56), 0);
    lv_obj_set_style_text_color(w, C(ui.T->line), 0);
    lv_obj_set_style_text_align(w, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(w, P(8), 0);
    lv_obj_set_style_text_color(w, C(ui.T->ink), LV_PART_SELECTED);
    lv_obj_set_style_text_font(w, ui_font(56), LV_PART_SELECTED);
    lv_obj_set_size(w, P(120), P(150));
    lv_obj_align(w, LV_ALIGN_CENTER, P(x), 0);
    lv_roller_set_selected(w, (uint32_t) at, LV_ANIM_OFF);
    lv_obj_add_event_cb(w, turned, LV_EVENT_VALUE_CHANGED, NULL);
    return w;
}

static void set_one(void)
{
    lv_obj_t *l = ui_list("Alarms");
    lv_obj_t *card = ui_box(l, 0, 0, 342, 158, ui.T->card, R_LARGE);
    if (ui_wide()) lv_obj_set_width(card, lv_pct(100));
    alarms.hour = ui_wheel(card, -78, 24, alarms.one[alarms.open].hour, turned);
    alarms.minute = ui_wheel(card, 78, 60, alarms.one[alarms.open].minute, turned);
    lv_obj_align(ui_text(card, ":", ui_font(56), ui.T->ink), LV_ALIGN_CENTER, 0, -P(4));
    ui_lead(&foil_icon_clock);
    ui_row_switch(l, "On", alarms.one[alarms.open].on, ACT(A_TOOL, L_ON));
    ui_lead(&foil_icon_again);
    ui_row_switch(l, "Every day", alarms.one[alarms.open].daily, ACT(A_TOOL, L_DAILY));
    ui_app_trash(L_DELETE);
}

static void ringing(void)
{
    char words[16];
    ui_head("Alarms");
    snprintf(words, sizeof words, "%d:%02d", alarms.one[alarms.which].hour, alarms.one[alarms.which].minute);
    ui_line(128, 400, words, ui_font(118), ui.T->ink);
    ui_lead(&foil_icon_check);
    ui_button(128, 300, 210, 60, "OK", ACT(A_TOOL, L_OK));
}

static void alarm_screen(void)
{
    alarms.hour = alarms.minute = NULL;
    if (alarms.ringing) return ringing();
    if (alarms.open >= 0) return set_one();
    lv_obj_t *l = ui_list("Alarms");
    for (int i = 0; i < alarms.count; i++) {
        char words[16];
        snprintf(words, sizeof words, "%d:%02d", alarms.one[i].hour, alarms.one[i].minute);
        ui_lead(&foil_icon_clock);
        ui_row(l, words, !alarms.one[i].on ? "Off" : alarms.one[i].daily ? "Daily" : "Once", ACT(A_TOOL, i));
    }
    if (alarms.count && !foil_settings.volume) ui_section(l, "Sound is off: alarms only show");
    if (!alarms.count) ui_app_empty(&foil_icon_alarm, "No alarms yet", "Press the plus on the right\nto set an alarm");
    ui_app_modes();
    if (alarms.count < ALARMS) ui_rim_tab(false, &foil_icon_plus, ACT(A_TOOL, L_ADD));
}

static void ring(void)
{
    alarms.ringing--;
    alarms.called = lv_tick_get();
    ui_app_ring(&ui_app_alarm);
}

static bool alarm_back(void)
{
    if (alarms.ringing) {
        alarms.ringing = 0;
    } else {
        if (alarms.open < 0) return false;
        alarms.open = -1;
        save();
    }
    ui_again();
    return true;
}

static void alarm_tick(bool showing)
{
    if (!alarms.read) load();
    if (alarms.open >= 0 && !showing) {
        alarms.open = -1;
        save();
    }
    if (alarms.ringing) {
        if (!showing && ui_now() != S_APP && ui_now() != S_NONE && lv_tick_elaps(alarms.called) > 1000) alarms.ringing = 0; /* sent away by a key */
        else if (lv_tick_elaps(alarms.called) > CALL_EVERY_MS) {
            ring();
            if (!alarms.ringing) {
                char words[16];
                snprintf(words, sizeof words, "%d:%02d", alarms.one[alarms.which].hour, alarms.one[alarms.which].minute);
                ui_notice(&foil_icon_alarm, "Missed alarm", words, ACT(A_NOTICE, 2), CHIME_REPLY, true);
            }
        }
        if (!alarms.ringing) ui_again();
        return;
    }
    static int64_t looked;
    const int64_t now = ui_clock();
    if (now == looked) return;
    /* The clock was set, or runs for the first time: what was planned means nothing now. */
    const bool jumped = now < looked - 2 || (alarms.next && alarms.next > now + 24 * 3600) || (!alarms.next && alarms.count);
    looked = now;
    if (alarms.next && now >= alarms.next && now < alarms.next + LATE) {
        alarms.ringing = CALLS;
        alarms.open = -1;
        if (!alarms.one[alarms.which].daily) alarms.one[alarms.which].on = false;
        const int which = alarms.which;
        save();
        alarms.which = which;
        ring();
    } else if (jumped || (alarms.next && now >= alarms.next)) {
        plan();
    }
}

static int64_t alarm_due(void)
{
    if (!alarms.next) return 0;
    const int64_t wait = alarms.next - ui_clock();
    return port_us() + (wait > 0 ? wait : 0) * 1000000 + 200000;
}

const ui_app_t ui_app_alarm = {&foil_icon_alarm, "Alarms", alarm_screen, alarm_key, alarm_tick, alarm_due, alarm_back, NULL};
