/*
 * The three apps that count time: a stopwatch that counts up, a timer that counts down
 * from what it was given, and a pomodoro that takes turns between work and rest. The two
 * that count down fill the rim as they go and ring when they are done, wherever the
 * person has gone meanwhile, and they let the screen rest while they wait.
 */
#include <stdio.h>

#include "ui_kit.h"

#define MINUTE 60000000LL

/* A span that runs down. `left` holds what remains while it stands still. */
typedef struct {
    bool running, rang;
    int64_t until, left, whole;
    int shown; /* seconds on the glass, so the label is only touched when they change */
    lv_obj_t *time, *rim;
} span_t;

static int64_t span_left(const span_t *s)
{
    if (!s->running) return s->left;
    const int64_t left = s->until - port_us();
    return left > 0 ? left : 0;
}

static void span_toggle(span_t *s)
{
    if (s->running) {
        s->left = span_left(s);
        s->running = false;
    } else if (s->left > 0) {
        s->until = port_us() + s->left;
        s->running = true;
    }
}

/* True at the moment it runs out. */
static bool span_over(span_t *s)
{
    if (!s->running || span_left(s) > 0) return false;
    s->running = false;
    s->left = 0;
    return true;
}

static void span_show(span_t *s)
{
    const int64_t left = span_left(s);
    const int seconds = (int) ((left + 999999) / 1000000);
    if (seconds == s->shown) return;
    char words[16];
    ui_span_words(left, words, sizeof words);
    lv_label_set_text(s->time, words);
    if (s->rim && s->whole > 0) ui_rim_set(s->rim, (int) (100 - left * 100 / s->whole));
    s->shown = seconds;
}

static void span_draw(span_t *s, bool with_rim)
{
    s->rim = with_rim ? ui_rim(0) : NULL;
    s->time = ui_line(104, 400, "", ui_font(118), ui.T->ink);
    s->shown = -1;
    span_show(s);
}

static void go_button(const span_t *s, int key)
{
    ui_lead(s->running ? &foil_icon_stop : &foil_icon_play);
    ui_button(128, 300, 210, 60, s->running ? "Stop" : s->left < s->whole ? "Resume" : "Start", ACT(A_TOOL, key));
}

/* ------------------------------------------------------------------ the stopwatch */

static struct {
    bool running;
    int64_t since, kept; /* microseconds: when it last started, and what ran before that */
    int shown;           /* tenths on the glass */
    lv_obj_t *time, *tenth;
} watch = {.shown = -1};

static int64_t watch_us(void) { return watch.kept + (watch.running ? port_us() - watch.since : 0); }

static void watch_show(void)
{
    const int tenths = (int) (watch_us() / 100000);
    if (tenths == watch.shown) return;
    char words[16];
    if (tenths / 10 != watch.shown / 10 || watch.shown < 0) {
        snprintf(words, sizeof words, "%02d:%02d", tenths / 600 % 100, tenths / 10 % 60);
        lv_label_set_text(watch.time, words);
    }
    snprintf(words, sizeof words, ".%d", tenths % 10);
    lv_label_set_text(watch.tenth, words);
    watch.shown = tenths;
}

static void watch_key(int key)
{
    if (key) {
        watch.running = false;
        watch.kept = 0;
    } else if (watch.running) {
        watch.kept = watch_us();
        watch.running = false;
    } else {
        watch.since = port_us();
        watch.running = true;
    }
    ui_again();
}

static void watch_screen(void)
{
    ui_head("Stopwatch");
    watch.time = ui_line(104, 400, "", ui_font(118), ui.T->ink);
    watch.tenth = ui_line(232, 200, "", ui_font(42), BUTTER);
    watch.shown = -1;
    watch_show();
    ui_lead(watch.running ? &foil_icon_stop : &foil_icon_play);
    ui_button(128, 300, 210, 60, watch.running ? "Stop" : watch.kept ? "Resume" : "Start", ACT(A_TOOL, 0));
    ui_app_modes();
    if (!watch.running && watch.kept) {
        ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, 1));
    }
}

/* While it runs under the eye the screen stays awake and the tenths keep turning. */
static void watch_tick(bool showing)
{
    if (!showing) return;
    watch_show();
    if (watch.running) lv_display_trigger_activity(NULL);
}

const ui_app_t ui_app_watch = {&foil_icon_watch, "Stopwatch", watch_screen, watch_key, watch_tick, NULL, NULL, NULL};

/* ------------------------------------------------------------------ the timer */

enum { T_GO = 100, T_CLEAR };
#define TIMER_MOST (99 * MINUTE)

static span_t timer = {.left = 5 * MINUTE, .whole = 5 * MINUTE, .shown = -1};

/* 1, 5 and 10 put that many minutes on. */
static void timer_key(int key)
{
    timer.rang = false;
    if (key == T_GO) {
        span_toggle(&timer);
    } else if (key == T_CLEAR) {
        timer.running = false;
        timer.left = timer.whole = 0;
    } else if (!timer.running) {
        /* Minutes put on a timer that already ran a while start a new whole. */
        timer.left += key * MINUTE;
        if (timer.left > TIMER_MOST) timer.left = TIMER_MOST;
        timer.whole = timer.left;
    }
    ui_again();
}

static void timer_screen(void)
{
    static const int MORE[3] = {1, 5, 10};
    ui_head("Timer");
    span_draw(&timer, timer.running || timer.left < timer.whole);
    if (timer.rang) {
        ui_line(240, 300, "Time is up", &foil_text_20, ui.T->quiet);
        ui_lead(&foil_icon_check);
        ui_button(128, 300, 210, 60, "OK", ACT(A_TOOL, T_CLEAR));
        return;
    }
    if (!timer.running) {
        for (int i = 0; i < 3; i++) {
            char words[16];
            snprintf(words, sizeof words, "+%d%s", MORE[i], ui_word("m"));
            lv_obj_t *more = ui_box(ui.root, 97 + i * 94, 234, 84, 48, ui.T->card, KEY_ROUND);
            ui_press(more, ui.T->line, ACT(A_TOOL, MORE[i]));
            lv_obj_center(ui_text(more, words, &foil_text_20, ui.T->ink));
        }
    }
    if (timer.left > 0 || timer.running) go_button(&timer, T_GO);
    ui_app_modes();
    if (!timer.running && timer.left > 0) {
        ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, T_CLEAR));
    }
}

static void timer_tick(bool showing)
{
    if (span_over(&timer)) {
        timer.rang = true;
        return ui_app_ring(&ui_app_timer);
    }
    if (showing) span_show(&timer);
}

static int64_t timer_due(void) { return timer.running ? timer.until : 0; }

#ifdef FOIL_TABLET
int ui_timer_left(int *whole, bool *running)
{
    *whole = (int) (timer.whole / 1000);
    *running = timer.running;
    return (int) (span_left(&timer) / 1000);
}

void ui_timer_toggle(void) { span_toggle(&timer); }
#endif

const ui_app_t ui_app_timer = {&foil_icon_timer, "Timer", timer_screen, timer_key, timer_tick, timer_due, NULL, NULL};

/* ------------------------------------------------------------------ the pomodoro */

enum { WORK, REST, LONG_REST };
enum { P_GO, P_SKIP, P_CLEAR };
enum { ROUNDS = 4 };
static const int PHASE_MINUTES[3] = {25, 5, 15};
static const char *const PHASE_NAME[3] = {"Focus", "Break", "Long break"};

static struct {
    span_t span;
    int phase;
    int done; /* rounds of work finished since the last long rest */
} pomo = {.span = {.left = 25 * MINUTE, .whole = 25 * MINUTE, .shown = -1}};

static void pomo_phase(int phase)
{
    pomo.phase = phase;
    pomo.span.running = false;
    pomo.span.left = pomo.span.whole = PHASE_MINUTES[phase] * MINUTE;
}

/* Work is followed by a rest, the fourth by a long one, and every rest by work. */
static void pomo_next(void)
{
    if (pomo.phase != WORK) {
        if (pomo.phase == LONG_REST) pomo.done = 0;
        return pomo_phase(WORK);
    }
    pomo.done++;
    pomo_phase(pomo.done >= ROUNDS ? LONG_REST : REST);
}

static void pomo_key(int key)
{
    pomo.span.rang = false;
    if (key == P_GO) {
        span_toggle(&pomo.span);
    } else if (key == P_SKIP) {
        pomo_next();
    } else {
        pomo.done = 0;
        pomo_phase(WORK);
    }
    ui_again();
}

static void pomo_screen(void)
{
    const span_t *s = &pomo.span;
    const bool begun = s->running || s->left < s->whole;
    ui_head("Pomodoro");
    span_draw(&pomo.span, begun);
    /* Which turn it is, then the four rounds as beads: full ones are behind. */
    lv_obj_t *row = ui_group(ui.root, 10);
    ui_chip(row, PHASE_NAME[pomo.phase], pomo.phase == WORK ? BUTTER : ui.T->card, pomo.phase == WORK ? INK : ui.T->ink);
    for (int i = 0; i < ROUNDS; i++) {
        lv_obj_t *bead = lv_obj_create(row);
        lv_obj_remove_style_all(bead);
        lv_obj_set_size(bead, P(12), P(12));
        lv_obj_set_style_radius(bead, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(bead, C(i < pomo.done ? BUTTER : ui.T->line), 0);
        lv_obj_set_style_bg_opa(bead, LV_OPA_COVER, 0);
    }
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(240));
    go_button(s, P_GO);
    ui_app_modes();
    if (begun) {
        ui_rim_tab(false, &foil_icon_next, ACT(A_TOOL, P_SKIP));
    } else if (pomo.done || pomo.phase != WORK) {
        ui_rim_tab(false, &foil_icon_again, ACT(A_TOOL, P_CLEAR));
    }
}

/* A turn that ends rings and leaves the next one ready, waiting for a press. */
static void pomo_tick(bool showing)
{
    if (span_over(&pomo.span)) {
        pomo_next();
        pomo.span.rang = true;
        return ui_app_ring(&ui_app_pomo);
    }
    if (showing) span_show(&pomo.span);
}

static int64_t pomo_due(void) { return pomo.span.running ? pomo.span.until : 0; }

const ui_app_t ui_app_pomo = {&foil_icon_tomato, "Pomodoro", pomo_screen, pomo_key, pomo_tick, pomo_due, NULL, NULL};
