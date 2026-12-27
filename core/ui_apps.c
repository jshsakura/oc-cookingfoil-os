/*
 * The apps that come with the system: small tools drawn with the same pieces as every
 * other screen. Each is a ui_app_t in a file of its own, and a row in APPS here.
 */
#include <stdio.h>
#include <string.h>

#include "recorder.h"
#include "ui_kit.h"
#include "solo.h"

/* A place on the ring is one app, or several ways of using one that change over on its foot. */
enum { WAYS = 4 };
/* The tablet has two more, which no ring shows. */
#ifdef FOIL_TABLET
enum { PLACES = RING_PLACES + 2 };
#else
enum { PLACES = RING_PLACES };
#endif
static const struct {
    const char *name; /* NULL for the app's own */
    const lv_image_dsc_t *image;
    const ui_app_t *way[WAYS];
} RING[PLACES] = {
    {.way = {&ui_app_note}},
    {.way = {&ui_app_rec}},
    {.way = {&ui_app_todo}},
    {.way = {&ui_app_days}},
    {"시계", &foil_icon_clock, {&ui_app_alarm, &ui_app_world}},
    {"타이머", &foil_icon_timer, {&ui_app_timer, &ui_app_watch, &ui_app_pomo, &ui_app_count}},
    {.way = {&ui_app_weather}},
    {.way = {&ui_app_calc}},
    {.way = {&ui_app_light}},
    {.way = {&ui_app_dice}},
    {.way = {&ui_app_term}},
#ifdef FOIL_TABLET
    {.way = {&ui_app_solo}},
    {.way = {&ui_app_news}},
#endif
};
static uint8_t used[PLACES]; /* the way each was used last */

static const ui_app_t *shown = &ui_app_note;
enum { K_WAY = 2000 };

static const lv_image_dsc_t *image_of(int i) { return RING[i].image ? RING[i].image : RING[i].way[0]->image; }

/* The place on the ring `app` is in, or -1 for the talk, which has its own on the hub. */
static int place_of(const ui_app_t *app)
{
    for (int i = 0; i < PLACES; i++) {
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
    if (which < 0 || which >= PLACES) which = 0;
    show(RING[which].way[used[which]]);
}

void ui_app_show(const ui_app_t *app)
{
    show(app);
    if (ui_now() == S_APP) ui_again();
    else ui_go(S_APP);
}

/*
 * The same ring as the settings. Pressing the lens, or the picked one again, opens it.
 * Turning the rim walks round.
 */
static int at;

void ui_apps_step(int by)
{
    at = (at + by + RING_PLACES) % RING_PLACES;
    ui_again();
}

/* True when the press picked one and there is nothing to open yet. */
bool ui_apps_choose(int which)
{
    if (ui_wide() || which == at || which < 0 || which >= RING_PLACES) return false;
    at = which;
    ui_again();
    return true;
}

/* In the order of the ring. */
static const char *const ABOUT[PLACES] = {
    "짧은 글을\n적어 둡니다",
    "목소리를 녹음하고\n다시 듣습니다",
    "할 일을 적고\n하나씩 지웁니다",
    "날짜와 요일을\n한 달씩 봅니다",
    "알람을 맞추고\n세계 시간을 봅니다",
    "타이머, 스톱워치,\n뽀모도로, 카운터",
    "지금 날씨와\n몇 시간 뒤 하늘",
    "더하고 빼고\n곱하고 나눕니다",
    "화면 전체를\n환하게 켭니다",
    "한 번에 세 개까지\n굴릴 수 있습니다",
    "다른 컴퓨터에\n접속합니다",
#ifdef FOIL_TABLET
    "내 서버의 노래를\n듣고 만듭니다",
    "등록한 RSS의\n새 글을 읽습니다",
#endif
};

/* On the tablet there is room to say what each is for, and one press opens it. The two that are whole
 * worlds of their own come first, in colour. */
#ifdef FOIL_TABLET
enum { MUSIC_PLACE = 11, WIDE_ACROSS = 3, WIDE_GAP = 12, WIDE_TALL = 88, WIDE_TOP = 78 };

static const char *const SHORT[PLACES] = {
    "짧은 글을 적습니다",
    "목소리를 녹음합니다",
    "할 일을 적고 지웁니다",
    "한 달씩 봅니다",
    "알람을 맞춥니다",
    "시간을 재고 셉니다",
    "오늘 하늘을 봅니다",
    "간단히 계산합니다",
    "화면을 환하게 켭니다",
    "세 개까지 굴립니다",
    "컴퓨터에 접속합니다",
    "기기의 노래를 듣습니다",
    "RSS 새 글을 읽습니다",
};

static lv_obj_t *shelf_of_apps;

static void place_app(lv_obj_t *b, int n)
{
    const int width = (ui.page_w - 14 - WIDE_GAP * (WIDE_ACROSS - 1)) / WIDE_ACROSS;
    lv_obj_set_size(b, width, WIDE_TALL);
    lv_obj_set_pos(b, n % WIDE_ACROSS * (width + WIDE_GAP), n / WIDE_ACROSS * (WIDE_TALL + WIDE_GAP));
}

/* One that was installed: its picture is its icon, and a press starts it. */
static void installed_app(int n, int game)
{
    const foil_game_t *g = &foil_games[game];
    lv_obj_t *b = ui_box(shelf_of_apps, 0, 0, 1, 1, ui.T->card, 26);
    place_app(b, n);
    ui_press(b, ui.T->line, ACT(A_PLAY, game));
    lv_obj_t *tile = ui_tile(b, g, 0, 0, 56, 28);
    lv_obj_align(tile, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_remove_flag(tile, LV_OBJ_FLAG_CLICKABLE);
    ui_tile_art(tile, g->file);
    const int width = (ui.page_w - 14 - WIDE_GAP * (WIDE_ACROSS - 1)) / WIDE_ACROSS;
    lv_obj_t *name = ui_text(b, g->name, &foil_bold_25, ui.T->ink);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(name, width - 100, lv_font_get_line_height(&foil_bold_25));
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 86, 14);
    lv_obj_align(ui_text(b, "설치한 앱입니다", &foil_text_20, ui.T->quiet), LV_ALIGN_TOP_LEFT, 86, 46);
}

static void wide_app(int n, const lv_image_dsc_t *image, const char *name, const char *about, bool first, void *action)
{
    const int width = (ui.page_w - 14 - WIDE_GAP * (WIDE_ACROSS - 1)) / WIDE_ACROSS;
    const uint32_t ink = first ? INK : ui.T->ink;
    lv_obj_t *b = ui_box(shelf_of_apps, 0, 0, 1, 1, first ? BUTTER : ui.T->card, 26);
    place_app(b, n);
    ui_press(b, first ? BUTTER_DOWN : ui.T->line, action);
    lv_obj_t *badge = ui_box(b, 0, 0, 1, 1, first ? INK : ui.T->line, 18);
    lv_obj_set_size(badge, 56, 56);
    lv_obj_align(badge, LV_ALIGN_LEFT_MID, 16, 0);
    lv_obj_center(ui_icon(badge, image, first ? BUTTER : ui.T->ink));
    lv_obj_align(ui_text(b, name, &foil_bold_25, ink), LV_ALIGN_TOP_LEFT, 86, 14);
    lv_obj_t *words = ui_text(b, about, &foil_text_20, first ? 0x5a4310 : ui.T->quiet);
    lv_label_set_long_mode(words, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(words, width - 100, lv_font_get_line_height(&foil_text_20));
    lv_obj_align(words, LV_ALIGN_TOP_LEFT, 86, 46);
}

static void apps_wide(void)
{
    ui_head("앱");
    /* There may be more of them than fit: they are pushed up and down. */
    shelf_of_apps = lv_obj_create(ui.root);
    lv_obj_remove_style_all(shelf_of_apps);
    lv_obj_set_size(shelf_of_apps, ui.page_w - 14, ui.page_h - WIDE_TOP);
    lv_obj_set_pos(shelf_of_apps, 0, WIDE_TOP);
    lv_obj_set_style_pad_bottom(shelf_of_apps, 14, 0);
    lv_obj_set_scroll_dir(shelf_of_apps, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(shelf_of_apps, LV_SCROLLBAR_MODE_OFF);
    wide_app(0, &foil_icon_games, "쿠킹호일", "게임과 앱을 받습니다", true, ACT(A_GO, S_HOME));
    wide_app(1, image_of(MUSIC_PLACE), "음악", SHORT[MUSIC_PLACE], true, ACT(A_APP, MUSIC_PLACE));
    wide_app(2, &foil_icon_plus, "앱 설치", "스토어에서 받습니다", false, ACT(A_GO, S_STORE));
    int n = 3;
    for (int i = 0; i < foil_game_count; i++) {
        if (!strcmp(foil_games[i].system, "app")) installed_app(n++, i);
    }
    for (int i = 0; i < PLACES; i++) {
        if (i == MUSIC_PLACE) continue;
        wide_app(n++, image_of(i), RING[i].name ? RING[i].name : RING[i].way[0]->name, SHORT[i], false, ACT(A_APP, i));
    }
}
#endif

void ui_apps_screen(void)
{
#ifdef FOIL_TABLET
    if (ui_wide()) return apps_wide();
#endif
    for (int i = 0; i < RING_PLACES; i++) ui_ring_disc(i, i == at, image_of(i), ACT(A_APP, i));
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

bool ui_app_talking(void) { return shown == &ui_app_chat; }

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
    for (int i = 0; i < PLACES * WAYS; i++) {
        const ui_app_t *app = RING[i / WAYS].way[i % WAYS];
        if (app) visit(app, showing && app == shown);
    }
    visit(&ui_app_chat, showing && shown == &ui_app_chat);
    /* A page of the settings that is made like an app, while it is open. */
    if (showing && shown != &ui_app_chat && place_of(shown) < 0) visit(shown, true);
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
    foil_solo_quiet();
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
