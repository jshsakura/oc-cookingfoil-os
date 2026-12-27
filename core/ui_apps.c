/*
 * The apps that come with the system: small tools drawn with the same pieces as every
 * other screen. Each is a ui_app_t in a file of its own, and a row in APPS here.
 */
#include <stdio.h>

#include "recorder.h"
#include "ui_kit.h"

/* A place on the ring is one app, or several ways of using one that change over on its foot. */
enum { WAYS = 4, APP_SLOTS = 10 };
static const struct {
    const char *name; /* NULL for the app's own */
    const lv_image_dsc_t *image;
    const ui_app_t *way[WAYS];
} RING[APP_SLOTS] = {
    {.way = {&ui_app_note}},
    {.way = {&ui_app_rec}},
    {.way = {&ui_app_todo}},
    {"시계", &foil_icon_clock, {&ui_app_alarm, &ui_app_days, &ui_app_world}},
    {"타이머", &foil_icon_timer, {&ui_app_timer, &ui_app_watch, &ui_app_pomo}},
    {.way = {&ui_app_weather}},
    {.way = {&ui_app_calc}},
    {.way = {&ui_app_ftp}},
    {.way = {&ui_app_term}},
    {.way = {&ui_app_utils}},
};
static uint8_t used[APP_SLOTS]; /* the way each was used last */

static const ui_app_t *shown = &ui_app_note;
enum { K_WAY = 2000 };

static const lv_image_dsc_t *image_of(int i) { return RING[i].image ? RING[i].image : RING[i].way[0]->image; }

/* The place on the ring `app` is in, or -1 for the talk, which has its own on the hub. */
static int place_of(const ui_app_t *app)
{
    for (int i = 0; i < APP_SLOTS; i++) {
        for (int w = 0; w < WAYS; w++) {
            if (RING[i].way[w] == app) return i;
        }
    }
    return -1;
}

static void show(const ui_app_t *app)
{
    shown = app;
    const int place = place_of(app);
    for (int w = 0; place >= 0 && w < WAYS; w++) {
        if (RING[place].way[w] == app) used[place] = (uint8_t) w;
    }
}

void ui_apps_pick(int which)
{
    if (which < 0 || which >= APP_SLOTS) which = 0;
    show(RING[which].way[used[which]]);
}

void ui_app_show(const ui_app_t *app)
{
    show(app);
    ui_go(S_APP);
}

/*
 * The same ring as the settings. Pressing the lens, or the picked one again, opens it.
 * Turning the rim walks round.
 */
static int at;

void ui_apps_step(int by)
{
    at = (at + by + APP_SLOTS) % APP_SLOTS;
    ui_again();
}

/* True when the press picked one and there is nothing to open yet. */
bool ui_apps_choose(int which)
{
    if (which == at || which < 0 || which >= APP_SLOTS) return false;
    at = which;
    ui_again();
    return true;
}

/* In the order of the ring. */
static const char *const ABOUT[APP_SLOTS] = {
    "짧은 글을\n적어 둡니다",
    "목소리를 녹음하고\n다시 듣습니다",
    "할 일을 적고\n하나씩 지웁니다",
    "알람, 달력,\n세계 시간을 봅니다",
    "타이머, 스톱워치,\n뽀모도로",
    "지금 날씨와\n몇 시간 뒤 하늘",
    "기본 사칙연산과\n공학용 계산기",
    "와이파이 FTP로\n파일을 주고받습니다",
    "다른 컴퓨터에\n접속합니다",
    "카운터, 주사위,\n손전등",
};

void ui_apps_screen(void)
{
    for (int i = 0; i < APP_SLOTS; i++) ui_ring_disc(i, i == at, image_of(i), ACT(A_APP, i));
    const ui_ring_item_t it = {.image = image_of(at), .name = RING[at].name ? RING[at].name : RING[at].way[0]->name, .value = "", .hint = "열기", .about = ABOUT[at], .action = ACT(A_APP, at)};
    ui_ring_lens(&it);
}

void ui_app_modes(void)
{
    enum { SIDE = 50, STEP = 60, FOOT = 374 };
    const int place = place_of(shown);
    int ways = 0;
    while (ways < WAYS && RING[place].way[ways]) ways++;
    ui_foot(FOOT);
    for (int w = 0; w < ways; w++) {
        const ui_app_t *app = RING[place].way[w];
        const bool on = app == shown;
        lv_obj_t *b = ui_box(ui.root, BASE / 2 - (ways * STEP - (STEP - SIDE)) / 2 + w * STEP, FOOT + 12, SIDE, SIDE, on ? BUTTER : ui.T->paper, R_PILL);
        ui_press(b, on ? BUTTER_DOWN : ui.T->card, ACT(A_TOOL, K_WAY + w));
        lv_obj_center(on ? ui_icon(b, app->image, INK) : ui_icon_duo(b, app->image));
        lv_obj_set_ext_click_area(b, P(5));
    }
}

/* ------------------------------------------------------------------ what the apps share */

static bool armed;
static uint32_t armed_at;

bool ui_app_sure(void)
{
    armed = !armed;
    armed_at = lv_tick_get();
    if (armed) ui_again();
    return !armed;
}

void ui_app_trash(int key)
{
    lv_obj_t *tab = ui_rim_tab(false, &foil_icon_trash, ACT(A_TOOL, key));
    if (!armed) return;
    lv_obj_set_style_bg_color(tab, C(ALERT), 0);
    lv_obj_set_style_image_recolor(lv_obj_get_child(tab, 0), lv_color_white(), 0);
    ui_foot(392);
    ui_line(410, 250, "한 번 더 누르면 삭제됩니다", &foil_text_20, ui_frame_mark());
}

void ui_app_empty(const lv_image_dsc_t *image, const char *words)
{
    lv_obj_t *badge = ui_box(ui.root, 193, 152, 80, 80, ui.T->card, R_PILL);
    lv_obj_center(ui_icon_duo(badge, image));
    ui_words(262, 300, words, ui.T->quiet);
}

bool ui_app_back(void) { return armed = false, shown->back && shown->back(); }

bool ui_app_turn(int by)
{
    if (!shown->turn) return false;
    if (by) shown->turn(by);
    return true;
}

void ui_app_screen(void) { shown->screen(); }

void ui_app_key(int n)
{
    if (n >= K_WAY) {
        show(RING[place_of(shown)].way[n - K_WAY]);
        ui_again();
    } else if (shown->key) {
        shown->key(n);
    }
}

static int64_t first; /* the earliest anything wants the device awake */

/* Every app there is, on the ring or not. */
static void each(void (*visit)(const ui_app_t *app, bool showing), bool showing)
{
    for (int i = 0; i < APP_SLOTS * WAYS; i++) {
        const ui_app_t *app = RING[i / WAYS].way[i % WAYS];
        if (app) visit(app, showing && app == shown);
    }
    visit(&ui_app_light, showing && shown == &ui_app_light);
    visit(&ui_app_dice, showing && shown == &ui_app_dice);
    visit(&ui_app_chat, showing && shown == &ui_app_chat);
}

static void tick(const ui_app_t *app, bool showing)
{
    if (app->tick) app->tick(showing);
}

static void due(const ui_app_t *app, bool showing)
{
    (void) showing;
    const int64_t when = app->due ? app->due() : 0;
    if (when && (!first || when < first)) first = when;
}

void ui_apps_tick(bool showing)
{
    if (armed && (!showing || lv_tick_elaps(armed_at) > 3000)) {
        armed = false;
        if (showing) ui_again();
    }
    each(tick, showing);
}

int64_t ui_apps_due(void)
{
    first = 0;
    each(due, false);
    return first;
}

/* Three short notes. A game owns the speaker while it is open, so then the screen alone calls. */
void ui_app_call(void)
{
    enum { RATE = 32000, NOTE = RATE / 8, REST = RATE / 12, WAVE = RATE / 1760 };
    static FOIL_FAR int16_t sound[(NOTE + REST) * 2];
    foil_rec_stop(false);
    if (!foil_settings.volume || foil_play_state() != FOIL_PLAY_IDLE || !port_audio_open()) return;
    const int loud = 9000 * foil_settings.volume / 100;
    for (int i = 0; i < NOTE + REST; i++) {
        /* The note fades at both ends so it does not click. */
        const int edge = i < 200 ? i : NOTE - i < 200 ? NOTE - i : 200;
        const int v = i < NOTE ? (i % WAVE < WAVE / 2 ? loud : -loud) * edge / 200 : 0;
        sound[i * 2] = sound[i * 2 + 1] = (int16_t) v;
    }
    for (int i = 0; i < 3; i++) port_audio_write(sound, NOTE + REST);
    port_audio_close();
}

void ui_app_ring(const ui_app_t *app)
{
    show(app);
    lv_display_trigger_activity(NULL);
    if (ui_now() == S_APP) ui_again();
    else ui_go(S_APP);
    ui_app_call();
}

void ui_span_words(int64_t us, char *out, int size)
{
    const int seconds = (int) ((us + 999999) / 1000000);
    snprintf(out, size, "%02d:%02d", seconds / 60 % 100, seconds % 60);
}
