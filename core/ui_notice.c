/*
 * Cards that come down from the top for the few things the system itself has to say: a reminder, a game that has
 * come, an alarm nobody heard. One at a time, over whatever is on the glass. A press opens what it is about, a push
 * upwards sends it away. A game has the glass to itself: only what is due at that moment stops it, the rest waits.
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "chime.h"
#include "hangul.h"
#include "music.h"
#include "ui_kit.h"

enum { WAITING = 6, STAYS_MS = 6000, SLIDE_MS = 260, FROM = -170 };

typedef struct {
    const lv_image_dsc_t *image;
    char title[40], words[80];
    void *action;
    foil_chime_t sound;
    bool stays; /* until somebody has seen it */
} notice_t;

static FOIL_FAR notice_t queue[WAITING];
static int waiting;
static struct {
    lv_obj_t *card;
    notice_t is;
    uint32_t since, ticked;
    bool leaving;
} shown;

void ui_notice(const lv_image_dsc_t *image, const char *title, const char *words, void *action, int sound, bool stays)
{
    if (waiting == WAITING) {
        /* What can wait longest is the first to go. */
        int out = 0;
        while (out < WAITING - 1 && queue[out].stays) out++;
        memmove(queue + out, queue + out + 1, (size_t) (--waiting - out) * sizeof *queue);
    }
    notice_t *n = &queue[waiting++];
    n->image = image, n->action = action, n->sound = (foil_chime_t) sound, n->stays = stays;
    snprintf(n->title, sizeof n->title, "%s", ui_word(title));
    snprintf(n->words, sizeof n->words, "%s", words);
    n->words[strcspn(n->words, "\r\n")] = 0;
    foil_whole_letters(n->words);
}

static void slide(void *o, int32_t y) { lv_obj_set_style_translate_y(o, y, 0); }

static void gone(lv_anim_t *a)
{
    lv_obj_delete(a->var);
    shown.card = NULL;
}

static void move(int32_t from, int32_t to, lv_anim_completed_cb_t then)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, shown.card);
    lv_anim_set_exec_cb(&a, slide);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, SLIDE_MS);
    lv_anim_set_path_cb(&a, then ? lv_anim_path_ease_in : lv_anim_path_ease_out);
    lv_anim_set_completed_cb(&a, then);
    lv_anim_start(&a);
}

static void leave(void)
{
    if (!shown.card || shown.leaving) return;
    shown.leaving = true;
    lv_obj_remove_flag(shown.card, LV_OBJ_FLAG_CLICKABLE);
    lv_anim_delete(shown.card, slide);
    move(lv_obj_get_style_translate_y(shown.card, 0), P(FROM), gone);
}

static void pressed(lv_event_t *e)
{
    (void) e;
    leave();
}

static void pushed(lv_event_t *e)
{
    (void) e;
    lv_indev_t *finger = lv_indev_active();
    if (lv_indev_get_gesture_dir(finger) != LV_DIR_TOP) return;
    lv_indev_wait_release(finger); /* and that is not a press */
    leave();
}

static void come(void)
{
    shown.is = queue[0];
    memmove(queue, queue + 1, (size_t) --waiting * sizeof *queue);
    shown.leaving = false;
    shown.since = lv_tick_get();
    const uint32_t ground = ui.T->card, ink = ui.T->ink;
    lv_obj_t *card = shown.card = ui_box(lv_layer_top(), 0, 0, 312, 86, ground, R_CARD);
    lv_obj_set_pos(card, (lv_display_get_horizontal_resolution(NULL) - P(312)) / 2, ui.y + P(56));
    /* The rim keeps it from being taken for a card of the page under it. */
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_border_color(card, C(BUTTER), 0);
    ui_press(card, ui.T->line, shown.is.action);
    lv_obj_add_event_cb(card, pressed, LV_EVENT_CLICKED, NULL);
    lv_obj_remove_flag(card, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(card, pushed, LV_EVENT_GESTURE, NULL);
    lv_obj_t *badge = ui_box(card, 14, 18, 50, 50, BUTTER, R_PILL);
    lv_obj_center(ui_icon(badge, shown.is.image, INK));
    const char *lines[2] = {shown.is.title, shown.is.words};
    for (int i = 0; i < 2; i++) {
        lv_obj_t *t = ui_text(card, "", &foil_text_20, ink);
        lv_label_set_text(t, lines[i]); /* a person's own words are never translated */
        lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
        lv_obj_set_size(t, P(222), lv_font_get_line_height(&foil_text_20));
        lv_obj_set_pos(t, P(76), P(lines[1][0] ? 15 + i * 30 : 30));
        if (!i) lv_obj_set_style_text_opa(t, LV_OPA_60, 0);
    }
    slide(card, P(FROM));
    move(P(FROM), 0, NULL);
    lv_display_trigger_activity(NULL);
    if (shown.is.sound == CHIME_CALL) foil_music_quiet(); /* a song has the speaker, and what is due must be heard */
    foil_chime(shown.is.sound);
}

void ui_notice_tick(void)
{
    /* Asleep the clock went on and nobody could look. */
    if (lv_tick_elaps(shown.ticked) > 2000) shown.since = lv_tick_get();
    shown.ticked = lv_tick_get();
    const screen_t s = ui_now();
    if (shown.card) {
        if (lv_obj_has_state(shown.card, LV_STATE_PRESSED)) shown.since = lv_tick_get();
        if (s == S_PLAY || (!shown.is.stays && lv_tick_elaps(shown.since) > STAYS_MS)) leave();
        return;
    }
    if (!waiting || s == S_NONE) return;
    if (s == S_PLAY) {
        for (int i = 0; i < waiting; i++) {
            if (!queue[i].stays) continue;
            const notice_t due = queue[i];
            memmove(queue + 1, queue, (size_t) i * sizeof *queue);
            queue[0] = due;
            foil_play_pause();
            return ui_go(S_PAUSE);
        }
        return;
    }
    come();
}

/* ------------------------------------------------------------------ reminders */

/* A line each in <data>/config/remind.txt: when, what of ("n" a note, "t" a thing to do), and its words. */
enum { REMINDERS = 24, M_HERE = 1000, M_DROP, M_SOON, M_HOUR, M_EVENING, M_MORNING };

static FOIL_FAR struct {
    struct {
        int64_t at;
        char kind, words[72];
    } one[REMINDERS];
    int count;
    bool read;
    /* the page */
    char kind, words[72];
    int hour, minute;
    lv_obj_t *wheel;
} remind;

static void remind_path(char *out, size_t size) { snprintf(out, size, "%s/config/remind.txt", port_data_dir()); }

static void remind_load(void)
{
    char path[200], line[128];
    remind.read = true;
    remind_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    while (f && remind.count < REMINDERS && fgets(line, sizeof line, f)) {
        long long at;
        char kind;
        int from = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (sscanf(line, "%lld %c %n", &at, &kind, &from) != 2 || !from) continue;
        remind.one[remind.count].at = at;
        remind.one[remind.count].kind = kind;
        snprintf(remind.one[remind.count].words, sizeof remind.one[0].words, "%.71s", line + from);
        foil_whole_letters(remind.one[remind.count++].words);
    }
    if (f) fclose(f);
}

static void remind_save(void)
{
    char path[200];
    const size_t most = REMINDERS * 104;
    char *all = foil_big_alloc(most);
    size_t n = 0;
    if (!all) return;
    all[0] = 0;
    for (int i = 0; i < remind.count; i++) n += (size_t) snprintf(all + n, most - n, "%lld %c %s\n", (long long) remind.one[i].at, remind.one[i].kind, remind.one[i].words);
    remind_path(path, sizeof path);
    const bool good = foil_write_file(path, all, n);
    foil_big_free(all);
    if (!good) ui_fail("Could not save. Please check the storage");
}

static void words_of(const char *words, char out[72])
{
    snprintf(out, 72, "%.*s", LV_MIN((int) strcspn(words, "\r\n"), 71), words);
    foil_whole_letters(out);
}

static int find(char kind, const char *words)
{
    char like[72];
    words_of(words, like);
    if (!remind.read) remind_load();
    for (int i = 0; i < remind.count; i++) {
        if (remind.one[i].kind == kind && !strcmp(remind.one[i].words, like)) return i;
    }
    return -1;
}

static void take_out(int i) { memmove(remind.one + i, remind.one + i + 1, sizeof remind.one[0] * (size_t) (--remind.count - i)); }

void ui_remind_drop(char kind, const char *words)
{
    const int i = find(kind, words);
    if (i < 0) return;
    take_out(i);
    remind_save();
}

const char *ui_remind_when(char kind, const char *words)
{
    static char out[24];
    const int i = find(kind, words);
    if (i < 0) return "";
    const time_t at = (time_t) remind.one[i].at, now = ui_clock();
    struct tm then, today;
    localtime_r(&at, &then);
    localtime_r(&now, &today);
    const int n = then.tm_yday == today.tm_yday ? 0 : snprintf(out, sizeof out, "%s ", ui_word("Tomorrow"));
    snprintf(out + n, sizeof out - (size_t) n, "%d:%02d", then.tm_hour, then.tm_min);
    return out;
}

void ui_remind_ask(char kind, const char *words)
{
    const struct tm tm = ui_time();
    remind.kind = kind;
    words_of(words, remind.words);
    remind.hour = (tm.tm_hour + 1) % 24;
    remind.minute = 0;
    ui_app_show(&ui_app_remind);
}

/* The next time the clock says so. */
static int64_t next_at(int hour, int minute)
{
    const time_t now = ui_clock();
    struct tm tm;
    localtime_r(&now, &tm);
    tm.tm_hour = hour, tm.tm_min = minute, tm.tm_sec = 0;
    const int64_t at = mktime(&tm);
    return at <= now ? at + 24 * 3600 : at;
}

static bool remind_back(void)
{
    ui_app_show(remind.kind == 'n' ? &ui_app_note : &ui_app_todo);
    return true;
}

static void remind_key(int key)
{
    const int64_t now = ui_clock();
    const int old = find(remind.kind, remind.words);
    int64_t at = 0;
    switch (key) {
    case M_SOON: at = now + 10 * 60; break;
    case M_HOUR: at = now + 3600; break;
    case M_EVENING: at = next_at(19, 0); break;
    case M_MORNING: at = next_at(9, 0); break;
    case M_HERE: at = next_at(remind.hour, remind.minute); break;
    default: break;
    }
    if (old >= 0) take_out(old);
    if (at) {
        if (remind.count == REMINDERS) take_out(0);
        remind.one[remind.count].at = at;
        remind.one[remind.count].kind = remind.kind;
        snprintf(remind.one[remind.count++].words, sizeof remind.words, "%s", remind.words);
    }
    remind_save();
    remind_back();
}

static void turned(lv_event_t *e)
{
    lv_obj_t *w = lv_event_get_target(e);
    if (w == remind.wheel) remind.hour = (int) lv_roller_get_selected(w);
    else remind.minute = (int) lv_roller_get_selected(w);
}

static void remind_screen(void)
{
    if (ui_time().tm_year <= 124) {
        ui_head("Reminder");
        return ui_app_empty(&foil_icon_clock, "The clock is not set", "This needs the clock\nto be set");
    }
    lv_obj_t *l = ui_list("Reminder");
    lv_obj_t *t = ui_text(l, "", &foil_text_20, ui.T->quiet);
    lv_label_set_text(t, remind.words);
    lv_label_set_long_mode(t, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(t, P(300), lv_font_get_line_height(&foil_text_20));
    if (ui_wide()) lv_obj_set_width(t, lv_pct(100));
    else lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    if (find(remind.kind, remind.words) >= 0) {
        ui_lead(&foil_icon_trash);
        ui_row(l, "Remove alert", ui_remind_when(remind.kind, remind.words), ACT(A_TOOL, M_DROP));
    }
    ui_lead(&foil_icon_timer);
    ui_row(l, "In 10 minutes", "", ACT(A_TOOL, M_SOON));
    ui_lead(&foil_icon_timer);
    ui_row(l, "In an hour", "", ACT(A_TOOL, M_HOUR));
    ui_lead(&foil_icon_moon);
    ui_row(l, "At 7 PM", "", ACT(A_TOOL, M_EVENING));
    ui_lead(&foil_icon_sun);
    ui_row(l, "At 9 AM", "", ACT(A_TOOL, M_MORNING));
    ui_section(l, "Pick a time");
    lv_obj_t *card = ui_box(l, 0, 0, 342, 158, ui.T->card, R_LARGE);
    if (ui_wide()) lv_obj_set_width(card, lv_pct(100));
    remind.wheel = ui_wheel(card, -78, 24, remind.hour, turned);
    ui_wheel(card, 78, 60, remind.minute, turned);
    lv_obj_align(ui_text(card, ":", ui_font(56), ui.T->ink), LV_ALIGN_CENTER, 0, -P(4));
    ui_lead(&foil_icon_check);
    ui_row(l, "Remind me then", "", ACT(A_TOOL, M_HERE));
}

static void remind_tick(bool showing)
{
    (void) showing;
    static int64_t looked;
    const int64_t now = ui_clock();
    if (now == looked || ui_time().tm_year <= 124) return;
    looked = now;
    if (!remind.read) remind_load();
    bool changed = false;
    for (int i = 0; i < remind.count; i++) {
        if (remind.one[i].at > now) continue;
        const bool note = remind.one[i].kind == 'n';
        ui_notice(note ? &foil_icon_note : &foil_icon_todo, "Reminder", remind.one[i].words, ACT(A_NOTICE, note ? 0 : 1), CHIME_CALL, true);
        take_out(i--);
        changed = true;
    }
    if (changed) remind_save();
}

static int64_t remind_due(void)
{
    if (!remind.read) remind_load();
    if (!remind.count || ui_time().tm_year <= 124) return 0;
    int64_t first = remind.one[0].at;
    for (int i = 1; i < remind.count; i++) first = LV_MIN(first, remind.one[i].at);
    const int64_t wait = first - ui_clock();
    return port_us() + (wait > 0 ? wait : 0) * 1000000 + 200000;
}

const ui_app_t ui_app_remind = {&foil_icon_clock, "Reminder", remind_screen, remind_key, remind_tick, remind_due, remind_back, NULL};
