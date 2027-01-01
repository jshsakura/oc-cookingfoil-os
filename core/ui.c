/* Which screen shows, how a person gets from one to the next, and the everyday screens. */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

#include "carry.h"
#include "slow.h"
#include "foil_app.h"
#include "widget.h"
#include "chime.h"
#include "art.h"
#include "card.h"
#include "clean.h"
#include "port_pad.h"
#include "ha.h"
#include "hub_blue.h"
#include "music.h"
#include "radio.h"
#include "hub_chat.h"
#include "ui_kit.h"

#define REST_AFTER_MS 60000
#define REST_AFTER_BAT_MS 30000
#define REST_READING_MS 180000 /* there is something long to read, and nobody touches the glass for that */
#define REST_BRIGHTNESS 12

static const theme_t THEMES[FOIL_THEMES] = {
    {0xf2f1ee, 0xffffff, 0x16161a, 0x55555e, 0xe2e0da, 0x16161a, 0xffffff, 0x14633f},
    /* Dark is black: on this glass a black dot is a dot that is switched off. */
    {0x000000, 0x303037, 0xf2f1ee, 0xb4b3ae, 0x4a4a54, 0xf2f1ee, 0x16161a, 0x5ccc94},
    {0x2e3440, 0x3e4658, 0xeceff4, 0xc4ccda, 0x4c566a, 0xeceff4, 0x16161a, 0xa3be8c},
    {0x1e1e2e, 0x313244, 0xcdd6f4, 0xa6adc8, 0x45475a, 0xcdd6f4, 0x16161a, 0xa6e3a1},
    {0x2d353b, 0x3c484f, 0xd3c6aa, 0xa5afa0, 0x4c585e, 0xd3c6aa, 0x16161a, 0xa7c080},
    {0xf9e7ec, 0xfff7f9, 0x4a3442, 0x745a68, 0xeed2dc, 0x4a3442, 0xffffff, 0x14633f},
    /* A radar: a dark green glass with a lit net on it. */
    {0x03170b, 0x0f3a20, 0xb8ffca, 0x7fcf98, 0x1f6b3c, 0xb8ffca, 0x03170b, 0xffc23d},
    /* A cat: warm fur, dark ears. */
    {0xfbf1de, 0xffffff, 0x2b2420, 0x6f6156, 0xeaddc4, 0x2b2420, 0xffffff, 0x14633f},
};
static const uint32_t ACCENTS[FOIL_THEMES] = {GOLD, GOLD, 0x88c0d0, 0xcba6f7, 0xa7c080, 0xff94b4, 0x4ee07a, 0xf2a35a};
static const char *const THEME_NAMES[FOIL_THEMES] = {"Default", "Dark", "Navy", "Purple", "Green", "Pink", "Radar", "Cat"};
static const char *const SCREEN_NAMES[] = {"none", "home", "menu", "store", "detail", "play", "pause", "saves",
                                           "set", "message", "clock", "storage", "wifi", "hub", "touch", "apps", "app", "shop", "keys", "item", "picks", "clean", "blue", "version", "place", "spots", "spot", "group", "send", "slow"};

static screen_t now, wanted;
static int picked, shown, armed = -1;
static int put_at; /* where the app of the store that is looked at goes, 0 where all go */
static int place_for; /* the game in the hub's list that waits for an answer */
static char message[160];
static lv_obj_t *clock_label;
static int clock_minute = -1;

/* What a check holds still so that two devices draw the same picture. */
static struct {
    bool on;
    int hour, minute, battery;
    bool charging;
} frozen;

screen_t ui_now(void) { return now; }
bool ui_frozen(void) { return frozen.on; }
void ui_go(screen_t s) { wanted = s; }

/* Draws the screen anew at the next tick. Until then it is still the screen one is on, and a
 * press that asks for another one meanwhile is kept. */
static bool anew;
void ui_again(void) { anew = true; }

void ui_fail(const char *why)
{
    snprintf(message, sizeof message, "%s", why && why[0] ? why : "Something went wrong");
    wanted = S_MESSAGE;
}

void foil_ui_freeze(int hour, int minute, int battery, bool charging)
{
    frozen.on = true;
    frozen.hour = hour;
    frozen.minute = minute;
    frozen.battery = battery;
    frozen.charging = charging;
    ui_again();
}

/* The time of day; `tm_year` stays under 125 while the clock has never been set. */
time_t ui_clock(void) { return time(NULL) + (time_t) foil_settings.ahead; }

struct tm ui_time(void)
{
    struct tm tm = {0};
    if (frozen.on) {
        tm.tm_year = 126, tm.tm_mon = 11, tm.tm_mday = 26, tm.tm_wday = 6;
        tm.tm_hour = frozen.hour;
        tm.tm_min = frozen.minute;
        return tm;
    }
    const time_t t = ui_clock();
    localtime_r(&t, &tm);
    return tm;
}

int ui_battery_now(bool *charging)
{
#ifdef FOIL_TABLET
    if (!frozen.on && foil_settings.charge == FOIL_CHARGE_HIDDEN) {
        *charging = false;
        return -1;
    }
#endif
    if (!frozen.on) return port_battery(charging);
    *charging = frozen.charging;
    return frozen.battery;
}

port_charge_t ui_charge(void)
{
    bool charging = false;
    if (ui_battery_now(&charging) < 0 || !charging) return PORT_CHARGE_NONE;
    return frozen.on ? PORT_CHARGE_GOING : port_charge();
}

/* Says once for every time the cable goes in why the number does not rise. */
static void charge_tick(void)
{
    static uint32_t looked;
    static bool told;
    if (frozen.on || lv_tick_elaps(looked) < 2000) return;
    looked = lv_tick_get();
    const port_charge_t is = ui_charge();
    if (is == PORT_CHARGE_NONE) told = false;
    if (is != PORT_CHARGE_PAUSED || told) return;
    told = true;
    char code[24];
    const unsigned c = (unsigned) port_charge_code();
    snprintf(code, sizeof code, ui_word("Code %s"), "");
    snprintf(code + strlen(code), sizeof code - strlen(code), "%04X-%04X", c >> 16, c & 0xffff);
    ui_notice(&foil_icon_bolt, "Charging paused", code, NULL, CHIME_PLUG, false);
}

/* How bright the glass is now. Left on automatic it follows the hour: full by day, softer in the evening, low at night. */
static int lit(void)
{
    if (foil_settings.brightness) return foil_settings.brightness;
    const struct tm tm = ui_time();
    /* On the careful side: the glass is bright, and anyone who wants more has a plus key. */
    if (tm.tm_year <= 124) return 50;
    return tm.tm_hour >= 7 && tm.tm_hour < 18 ? 70 : tm.tm_hour >= 18 && tm.tm_hour < 22 ? 40 : 20;
}

int ui_lit(void) { return lit(); }

void ui_moment(ui_moment_t *out)
{
    const struct tm tm = ui_time();
    *out = (ui_moment_t) {tm.tm_year > 124, (uint8_t) (tm.tm_mon + 1), (uint8_t) tm.tm_mday, (uint8_t) tm.tm_wday, (uint8_t) tm.tm_hour, (uint8_t) tm.tm_min};
}

#ifdef FOIL_TABLET
const char *ui_home_dir(void) { return port_home_dir(); }
int ui_year(void) { return ui_time().tm_year + 1900; }
int ui_second(void) { return ui_time().tm_sec; }
#endif

static void time_words(char *out, int size)
{
    const struct tm tm = ui_time();
    out[0] = 0;
    if (tm.tm_year > 124) snprintf(out, (size_t) size, "%d:%02d", tm.tm_hour, tm.tm_min);
}

/* The screen the lock screen was laid over: a touch on the lock screen goes back to it. */
static screen_t lock_back = S_NONE;
static bool rest_lit; /* the lock screen was touched, or just woke: bright for a moment */
static bool resting, choosing;
/* A new version put in while the glass was dark: it starts dark too, shows that it works, and goes back to sleep. */
static bool quiet;
bool ui_dark;
static uint32_t rest_since;

const char *ui_waiting_game(void) { return foil_play_state() == FOIL_PLAY_PAUSED && picked < foil_game_count ? foil_games[picked].name : NULL; }

/* Heard when the lock screen is opened, and not when a clock put up by hand is left. */
static void unlocked(void)
{
    if (now == S_CLOCK && !choosing && lock_back != S_NONE) foil_chime(CHIME_UNLOCK);
}

static void chosen(void)
{
    if (choosing) foil_settings_save();
    choosing = false;
}

/* One lock screen on or back. After the last comes none at all: the glass just goes out. */
static void next_face(int by)
{
#ifdef FOIL_TABLET
    if (ui_wide()) {
        ui_tab_lock_step(by);
        return;
    }
#endif
    const int at = ((foil_settings.rest_clock ? foil_settings.lock : FOIL_LOCKS) + by + FOIL_LOCKS + 1) % (FOIL_LOCKS + 1);
    foil_settings.rest_clock = at < FOIL_LOCKS;
    if (at < FOIL_LOCKS) foil_settings.lock = at;
    /* Kept once it is chosen: writing at every step would hold up the finger. */
    if (!choosing) foil_settings_save();
    ui_again();
}

/* ---------------------------------------------------------------------- everyday screens */

static void wordmark(int y)
{
    /* Small: the name signs the screen, under the time, and leaves the room to the games. */
    lv_obj_t *row = ui_group(ui.root, 5);
    lv_obj_t *mark = lv_image_create(row);
    lv_image_set_src(mark, &foil_mark);
    lv_obj_set_size(mark, 26, 17);
    lv_image_set_inner_align(mark, LV_IMAGE_ALIGN_STRETCH);
    lv_obj_t *word = ui_text(row, "cookingfoil", &foil_word_20, ui.T->ink);
    lv_obj_set_style_pad_right(word, -4, 0);
    ui_text(row, ".", &foil_word_20, BUTTER);
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
}

static void status(int y)
{
    lv_obj_t *row = ui_group(ui.root, 10);
    char words[16];
    time_words(words, sizeof words);
    clock_label = ui_text(row, words, &foil_text_20, ui.T->quiet);
    clock_minute = ui_time().tm_min;
    bool charging = false;
    const int battery = ui_battery_now(&charging);
    if (battery >= 0) ui_battery_told(row, battery, charging, ui.T->quiet);
    if (foil_wifi_state() == FOIL_WIFI_UP) ui_icon(row, &foil_icon_wifi, ui.T->quiet); /* asleep it is off, and the mark says so */
    lv_obj_align(row, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
}

/* The keyboard goes back to whoever opened it. */
static screen_t keys_from = S_MENU;

static screen_t behind(screen_t s);
static screen_t trail[8];
static int depth;
static bool backing;

/* What was pressed last, on the glass: the next screen grows out of it, and draws together there on the way back. */
static struct { lv_area_t box; uint32_t at; bool any; } pressed;
static bool leaving; /* a step back */
#ifdef FOIL_TABLET
static bool turning; /* the same screen with something else on it */
static lv_area_t came_from[SCREENS];
#endif

static struct { bool on, at_once; int lifted; } arrange; /* see ui_arranging() */
static void arrange_press(int place);
static void *menu_action(int place);
static void step_game(int by)
{
    const int next = picked + by;
    if (now != S_HOME || next < 0 || next >= foil_plays()) return;
    picked = next;
    ui_again();
}

static void go(screen_t to);
static void unlock(void)
{
    unlocked();
    go(lock_back != S_NONE ? lock_back : S_MENU);
}

/* The menu key lays the menu over whatever is showing, and the same key lifts it again.
   `under` is the screen it was laid over. */
static screen_t under = S_NONE;
static bool peeking;

/* What a phone was asked in to for ends with its screen. */
static void stop_setup(void)
{
    if (now == S_WIFI && foil_wifi_state() == FOIL_WIFI_SETUP) foil_wifi_setup_end();
    if (now == S_BLUE && foil_blue_alone() && foil_blue_state() == FOIL_BLUE_PAIRING) foil_blue_stop();
}

/* One step back along the way in. The side key, a drag to the right and the arrow all end here. */
/* The page of one that is here is of an app: the way back from it is to the apps and not to the games. */
static bool shown_tool;
bool ui_detail_tool(void) { return shown_tool; }
bool ui_played_tool(void)
{
    for (int i = 0; i < foil_game_count; i++) if (!strcmp(foil_games[i].file, foil_settings.last)) return foil_games[i].tool;
    return false;
}

static void back(void)
{
    if (ui_wide() && now == S_MENU && ui_tab_back()) return;
    if (now == S_APP && ui_app_back()) return;
    if (now == S_APPS && ui_apps_back()) return;
#ifdef FOIL_TABLET
    if (now == S_BLUE && ui_pad_back()) return ui_again();
#endif
    if (arrange.on) return arrange_press(UI_ARRANGED);
    stop_setup();
    if (now == S_SEND) {
        /* Back among the lock screens, where it was asked for. */
        choosing = true;
        lock_back = S_GROUP;
        wanted = S_CLOCK;
        return;
    }
    /* The way back never leads to where one already is. */
    while (depth && trail[depth - 1] == now) depth--;
    const screen_t to = behind(now);
    backing = now != S_HOME && to != now;
    leaving = to != now;
    go(to);
}

void ui_back(void) { back(); }

bool ui_item_get(int index)
{
    const foil_store_item_t *item = foil_store_item(index);
    if (item && item->have && foil_play_state() == FOIL_PLAY_PAUSED && picked < foil_game_count && !strcasecmp(foil_games[picked].file, item->file)) foil_play_drop();
    if (foil_carry_percent() >= 0) return ui_fail("Wait for the app\nto be moved first"), true;
    return foil_store_get_to(index, item && item->kind != FOIL_KIND_SONG ? put_at : 0);
}
int ui_item_place(void) { return put_at ? put_at : foil_store_to_card() ? 2 : 1; }

bool ui_game_drop(int index, bool saves)
{
    char file[sizeof foil_games[0].file];
    snprintf(file, sizeof file, "%s", foil_games[index].file);
    /* A game that waits, paused, is let go before its file is. */
    if (foil_play_state() == FOIL_PLAY_PAUSED && picked == index) foil_play_drop();
    if (!foil_library_remove(index, saves)) return false;
    foil_store_gone(file);
    picked = 0;
    return true;
}

static void go(screen_t to)
{
    if (to == now) return;
    if (to == S_CLOCK) lock_back = S_NONE; /* asked for by hand: it is the clock, and leads home */
    wanted = to;
}

/*
 * A finger dragged across the glass. Home turns the games sideways, opens the menu from
 * below and the clock from above. The menu throws you toward the thing you swipe at. On
 * every other screen a drag to the right is the way back.
 */
static void on_swipe(lv_event_t *e)
{
    (void) e;
    const lv_dir_t dir = lv_indev_get_gesture_dir(lv_indev_active());
    /* The tablet moves about by its menu; a drag to the right is still the way back. */
    if (ui_wide() && now != S_CLOCK) {
        /* The page stays, so what the finger started on must not take the drag for a press. */
        lv_indev_wait_release(lv_indev_active());
        if (dir == LV_DIR_RIGHT && now != S_MENU && now != S_PLAY && now != S_PAUSE && now != S_TOUCH) back();
        return;
    }
    /* The finger is still down when the next screen comes: lifting it there must not press what is under it. */
    lv_indev_wait_release(lv_indev_active());
    if (arrange.on) return;
    switch (now) {
    case S_HOME:
        if (dir == LV_DIR_LEFT) step_game(1);
        else if (dir == LV_DIR_RIGHT) step_game(-1);
        else go(dir == LV_DIR_TOP ? S_MENU : S_CLOCK);
        break;
    case S_MENU:
        /* From below nothing comes: that is how a person reaches for the menu, and this is it. */
        if (dir == LV_DIR_TOP) break;
        /* To what lies on that side: the second, the fourth and the fifth place. */
        ui_do(menu_action(dir == LV_DIR_RIGHT ? 1 : dir == LV_DIR_BOTTOM ? 3 : 4));
        break;
    case S_CLOCK:
        if (choosing) next_face(dir == LV_DIR_LEFT || dir == LV_DIR_TOP ? 1 : -1);
        else if (dir == LV_DIR_TOP) {
            unlocked();
            go(lock_back != S_NONE ? lock_back : S_MENU);
        }
        break;
    case S_PLAY: case S_PAUSE: case S_TOUCH: case S_NONE: break;
    case S_SHOP:
        if (dir == LV_DIR_RIGHT) back();
        else if (dir == LV_DIR_TOP) ui_shop_page(1);
        else if (dir == LV_DIR_BOTTOM) ui_shop_page(-1);
        break;
    case S_STORE:
        if (foil_hub_state() == FOIL_HUB_READY && dir != LV_DIR_TOP && dir != LV_DIR_BOTTOM) ui_store_shelf(dir == LV_DIR_LEFT ? 1 : -1);
        else if (dir == LV_DIR_RIGHT) back();
        break;
    case S_APP:
        if ((dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) && ui_app_swipe(dir == LV_DIR_LEFT ? 1 : -1)) break;
        if (dir == LV_DIR_RIGHT) back();
        break;
    default:
        if (dir == LV_DIR_RIGHT) back();
        break;
    }
}

/*
 * The rim is a dial. A finger that lands on the edge of the glass and goes round it turns
 * the games on the home screen and rolls any list, the way a crown would. While it is
 * held, LVGL is told to let go of the finger so nothing under it gets pressed.
 */
#define DIAL_FROM 80       /* the rim starts at this share of the radius, in percent */
#define DIAL_WAKE 10       /* degrees before a touch on the rim counts as a turn */
#define DIAL_WAKE_TAB 20   /* and before one that began on the keys at the sides does: a thumb slips there */
#define DIAL_GAME 38       /* degrees per game */
#define DIAL_ROLL 5        /* list pixels per degree */

static int clamp(int v, int low, int high) { return v < low ? low : v > high ? high : v; }

static struct {
    bool down, on, turning, tab;
    float x, y, turned;
} dial;

static void dial_tick(void)
{
    port_point_t p;
    const bool down = port_touch(&p, 1) > 0;
    const float half = (float) ui.stage / 2, x = (float) p.x - ((float) ui.x + half), y = (float) p.y - ((float) ui.y + half);
    if (!down || now == S_PLAY || now == S_TOUCH || ui_wide()) {
        dial.down = dial.on = dial.turning = false;
        return;
    }
    const float far = sqrtf(x * x + y * y);
    if (!dial.down) {
        dial.down = true;
        dial.on = far * 100 >= half * DIAL_FROM;
        dial.tab = fabsf(y) < half / 4;
        dial.x = x, dial.y = y, dial.turned = 0;
        return;
    }
    if (!dial.on || far < half / 3) return;
    const float by = atan2f(dial.x * y - dial.y * x, dial.x * x + dial.y * y) * 57.2958f;
    dial.x = x, dial.y = y;
    dial.turned += by;
    if (!dial.turning) {
        if (fabsf(dial.turned) < (dial.tab ? DIAL_WAKE_TAB : DIAL_WAKE)) return;
        for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) lv_indev_wait_release(in);
        dial.turning = true;
        dial.turned = 0;
    }
    lv_display_trigger_activity(NULL);
    if (now == S_HOME) {
        if (fabsf(dial.turned) >= DIAL_GAME) {
            step_game(dial.turned > 0 ? 1 : -1);
            dial.turned = 0;
        }
    } else if (now == S_CLOCK && choosing) {
        if (fabsf(dial.turned) >= 30) {
            next_face(dial.turned > 0 ? 1 : -1);
            dial.turned = 0;
        }
    } else if (now == S_STORE && foil_hub_state() == FOIL_HUB_READY) {
        if (fabsf(dial.turned) >= 30) {
            const int by = dial.turned > 0 ? 1 : -1;
            dial.turned = 0;
            ui_store_step(by);
        }
    } else if (now == S_SHOP) {
        if (fabsf(dial.turned) >= 30) {
            const int by = dial.turned > 0 ? 1 : -1;
            dial.turned = 0;
            ui_shop_page(by);
        }
    } else if (now == S_APPS) {
        if (fabsf(dial.turned) >= 30) {
            const int by = dial.turned > 0 ? 1 : -1;
            dial.turned = 0;
            ui_apps_step(by);
        }
    } else if (now == S_APP && ui_app_turn(0)) {
        if (fabsf(dial.turned) >= 30) {
            const int by = dial.turned > 0 ? 1 : -1;
            dial.turned = 0;
            ui_app_turn(by);
        }
    } else if (now != S_MENU && now != S_CLOCK && ui.root && lv_obj_get_child_count(ui.root) > 0) {
        const int roll = (int) (dial.turned * DIAL_ROLL);
        if (roll) {
            lv_obj_t *list = lv_obj_get_child(ui.root, 0);
            const int room = roll > 0 ? lv_obj_get_scroll_bottom(list) : lv_obj_get_scroll_top(list);
            if (room > 0) lv_obj_scroll_by(list, 0, roll > 0 ? -(roll < room ? roll : room) : (-roll < room ? -roll : room), LV_ANIM_OFF);
            dial.turned -= (float) roll / DIAL_ROLL;
        }
    }
}

static lv_obj_t *game_chips(const foil_game_t *g, int y, bool size)
{
    lv_obj_t *chips = ui_group(ui.root, 6);
    ui_chip(chips, ui_system_words(g), ui.T->card, ui.T->ink);
    if (size) {
        char words[24];
        ui_size_words(g->size, words, sizeof words);
        ui_chip(chips, words, ui.T->card, ui.T->quiet);
    }
    if (foil_game_has_save(g)) ui_chip(chips, "Saves", ui.T->card, ui.T->good);
    lv_obj_align(chips, LV_ALIGN_TOP_MID, 0, ui.y + P(y));
    return chips;
}

static const foil_game_t *library_game(int i) { return &foil_games[i]; }

/*
 * One thing in the middle with its neighbours either side. The cover takes the press, and
 * the mark in its corner says what the press does. The games and the store both stand on it.
 */
void ui_shelf(int count, int at, const foil_game_t *(*game)(int), const lv_image_dsc_t *mark, uint32_t mark_color, void *press)
{
    const int reach = ui_wide() ? 3 : 1;
    for (int d = -reach; d <= reach; d++) {
        const int i = at + d;
        if (d == 0 || i < 0 || i >= count) continue;
        const foil_game_t *n = game(i);
        lv_obj_t *side = ui_tile(ui.root, n, 170 + d * 204, 130, 126, 52);
        ui_tile_art(side, n->file);
        ui_press(side, ui_tile_color(n->name), ACT(A_PICK, i));
    }
    const foil_game_t *g = game(at);
    lv_obj_t *ring = ui_box(ui.root, 135, 94, 196, 196, BUTTER, 38);
    ui_box(ring, 7, 7, 182, 182, ui.T->paper, 32);
    lv_obj_t *cover = ui_tile(ui.root, g, 145, 104, 176, 80);
    ui_tile_art(cover, g->file);
    if (press) ui_press(cover, ui_shade(ui_tile_color(g->name), 85), press);
    lv_obj_t *go = ui_box(cover, 0, 0, 54, 54, mark_color, R_PILL);
    lv_obj_align(go, LV_ALIGN_BOTTOM_RIGHT, -P(10), -P(10));
    lv_obj_center(ui_icon(go, mark, INK));
    UI_AS_IS(ui_line(300, 300, g->name, ui_font(31), ui.T->ink));
    if (!ui_wide()) {
        for (int d = -1; d <= 1; d += 2) {
            if (at + d < 0 || at + d >= count) continue;
            lv_obj_t *turn = ui_box(ui.root, d < 0 ? 93 : 331, 172, 42, 42, ui.T->card, R_PILL);
            ui_press(turn, ui_shade(ui.T->card, 88), ACT(A_PICK, at + d));
            lv_obj_set_ext_click_area(turn, P(10));
            lv_obj_center(ui_icon(turn, d < 0 ? &foil_icon_back : &foil_icon_next, ui.T->ink));
        }
    }
}

static void home(void)
{
    status(24);
    wordmark(56);
    if (foil_plays() == 0) {
        lv_obj_align(ui_icon(ui.root, &foil_icon_down, ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(132));
        ui_line(172, 340, "No games yet", &foil_bold_25, ui.T->ink);
        ui_words(214, 300, "Get one from the store\nor copy it over USB", ui.T->quiet);
        ui_lead(&foil_icon_store);
        ui_button(128, 300, 210, 60, "Open store", ACT(A_GO, S_STORE));
        return;
    }
    /* An app that waits is still the one picked: the shelf shows the last game without letting go of it. */
    if (picked >= foil_plays() && foil_play_state() == FOIL_PLAY_IDLE) picked = foil_plays() - 1;
    const int at = LV_MIN(picked, foil_plays() - 1);
    const foil_game_t *g = &foil_games[at];
    /* The cover is the way in, as it is on the game's own page; what else there is to know sits behind the link. */
    ui_shelf(foil_plays(), at, library_game, &foil_icon_play, BUTTER, ACT(A_PLAY, at));
    game_chips(g, 346, false);
    ui_lead(&foil_icon_info);
    ui_link(392, "Info", ACT(A_DETAIL, at));
}

/* The order of the menu and of the apps is changed in place, by pressing two. */

bool ui_arranging(int *lifted)
{
    if (lifted) *lifted = arrange.on ? arrange.lifted : -1;
    return arrange.on;
}

static void arrange_begin(lv_event_t *e)
{
    lv_indev_wait_release(lv_indev_active()); /* letting go is not a press */
    arrange.on = arrange.at_once = true;
    arrange.lifted = (int) (intptr_t) lv_event_get_user_data(e);
    foil_chime(CHIME_ON);
    ui_again();
}

void ui_arrange_disc(lv_obj_t *disc, int place)
{
    if (!arrange.on) {
        lv_obj_add_event_cb(disc, arrange_begin, LV_EVENT_LONG_PRESSED, (void *) (intptr_t) place);
        return;
    }
    /* All that can be moved wears the accent, so that nobody takes it for the menu itself. */
    lv_obj_set_style_outline_color(disc, C(BUTTER), 0);
    lv_obj_set_style_outline_width(disc, P(3), 0);
    lv_obj_set_style_outline_pad(disc, P(2), 0);
}

static void arrange_press(int place)
{
    const bool apps = now == S_APPS;
    uint8_t *order = apps ? foil_settings.apps : foil_settings.menu;
    if (place == UI_ARRANGED) arrange.on = false;
    else if (place < 0 || place >= (apps ? FOIL_APPS : FOIL_MENU)) return;
    else if (arrange.lifted < 0) arrange.lifted = place;
    else {
        if (place != arrange.lifted) {
            const uint8_t was = order[place];
            order[place] = order[arrange.lifted];
            order[arrange.lifted] = was;
            foil_settings_save();
        }
        arrange.lifted = -1;
    }
    ui_again();
}

/* The middle of the hub, told apart so that the time and the network change in place the moment they do. */
static struct {
    lv_obj_t *time, *state;
    int minute, wifi, charge;
} hub;

static void hub_update(void)
{
    if (!hub.time) return;
    const struct tm tm = ui_time();
    const bool set = tm.tm_year > 124;
    const int minute = set ? tm.tm_hour * 60 + tm.tm_min : 1440, wifi = (int) foil_wifi_state();
    bool charging = false;
    const int battery = ui_battery_now(&charging), charge = charging ? battery + 1000 * (int) ui_charge() : -1;
    if (minute == hub.minute && wifi == hub.wifi && charge == hub.charge) return;
    hub.charge = charge;
    hub.minute = minute;
    hub.wifi = wifi;
    char words[16];
    time_words(words, sizeof words);
    lv_label_set_text(hub.time, words[0] ? words : "--:--");
    /* Quiet while it sleeps and would come when asked. Green once joined; a butter dot while joining, and while the time has yet to come; struck out without a network. */
    const bool up = wifi == FOIL_WIFI_UP, wait = wifi == FOIL_WIFI_JOINING || (up && !set);
    lv_obj_clean(hub.state);
    ui_icon(hub.state, up || wait || wifi == FOIL_WIFI_ASLEEP ? &foil_icon_net : &foil_icon_cut, up && !wait ? ui.T->good : ui.T->quiet);
    if (wait) lv_obj_center(ui_icon(lv_obj_get_child(hub.state, 0), &foil_spot_net, BUTTER));
    if (charge >= 0) ui_battery_told(hub.state, battery, true, ui.T->quiet); /* only with the cable in; the menu stays bare otherwise */
}

/* What the menu leads to, in the order it comes with. */
enum { M_TALK, M_STORE, M_GAMES, M_SET, M_APPS };
static void *menu_action(int place)
{
    static const uint8_t TO[FOIL_MENU] = {[M_STORE] = S_STORE, [M_GAMES] = S_HOME, [M_SET] = S_SET, [M_APPS] = S_APPS};
    const int which = foil_settings.menu[place];
    return which == M_TALK ? ACT(A_SHOW, 0) : ACT(A_GO, TO[which]); /* the talk is an app */
}

static void menu(void)
{
    static const struct {
        const lv_image_dsc_t *image;
        const char *name;
    } items[FOIL_MENU] = {[M_TALK] = {&foil_icon_chat, "Talk"}, [M_STORE] = {&foil_icon_grid, "Store"}, [M_GAMES] = {&foil_icon_games, "Games"},
                          [M_SET] = {&foil_icon_slide, "Settings"}, [M_APPS] = {&foil_icon_apps, "Apps"}};
    static const ui_tiles_t SIX = {.across = 2, .top = 20, .high = 134, .gap = 12};
    static const int16_t PLACES[FOIL_MENU][2] = {{172, 22}, {315, 126}, {260, 293}, {84, 293}, {29, 126}}; /* round the clock, a fifth of a turn apart */
    int lifted;
    const bool arranging = ui_arranging(&lifted);
    for (int i = 0; i < FOIL_MENU; i++) {
        /* All five are the same button in the same two tones; solid butter is what a press looks like. */
        const int which = foil_settings.menu[i];
        const bool up = i == lifted;
        void *const act = arranging ? ACT(A_ARRANGE, i) : menu_action(i);
        if (ui_square()) { /* the first place is the clock's */
            ui_arrange_disc(ui_row_tile(&SIX, i + 1, up, items[which].image, items[which].name, act), i);
            continue;
        }
        lv_obj_t *b = ui_box(ui.root, PLACES[i][0], PLACES[i][1], 122, 122, up ? BUTTER : ui.T->card, R_PILL);
        ui_press(b, up ? BUTTER_DOWN : BUTTER, act);
        lv_obj_align(up ? ui_icon(b, items[which].image, INK) : ui_icon_duo(b, items[which].image), LV_ALIGN_CENTER, 0, -P(16));
        lv_obj_align(ui_text(b, items[which].name, &foil_text_20, up ? INK : ui.T->ink), LV_ALIGN_CENTER, 0, P(26));
        ui_arrange_disc(b, i);
    }
    if (arranging) {
        hub.time = NULL;
        if (ui_square()) lv_obj_center(ui_text(ui_row_tile(&SIX, 0, false, NULL, NULL, NULL), lifted < 0 ? "Press the one\nto move" : "Press the place\nit should go to", &foil_text_20, ui.T->ink));
        else ui_words(178, 150, lifted < 0 ? "Press the one\nto move" : "Press the place\nit should go to", ui.T->ink);
        lv_obj_t *done = ui_square() ? ui_box(ui.root, 73, 98, 100, 44, BUTTER, R_PILL) : ui_box(ui.root, 183, 240, 100, 44, BUTTER, R_PILL);
        ui_press(done, BUTTER_DOWN, ACT(A_ARRANGE, UI_ARRANGED));
        lv_obj_set_ext_click_area(done, P(8));
        lv_obj_center(ui_text(done, "Done", &foil_text_20, INK));
        return;
    }
    /* The middle is the clock, and a press there puts the clock on the whole screen. */
    lv_obj_t *mid = ui_square() ? ui_row_tile(&SIX, 0, false, NULL, NULL, ACT(A_GO, S_CLOCK)) : ui_box(ui.root, 158, 158, 150, 150, ui.T->paper, R_PILL);
    if (!ui_square()) ui_press(mid, ui.T->line, ACT(A_GO, S_CLOCK));
    hub.time = ui_text(mid, "", &foil_digits_46, ui.T->ink);
    lv_obj_align(hub.time, LV_ALIGN_CENTER, 0, -P(14));
    hub.state = ui_group(mid, 4);
    lv_obj_align(hub.state, LV_ALIGN_CENTER, 0, P(32));
    hub.minute = hub.wifi = -1;
    hub.charge = -2;
    hub_update();
}

/* The way back is always in the same place: a dark tab on the left rim, where the thumb already is. */
/* A tab on the rim: the one way back that sits in the same place on every screen. On
   light paper it is dark; on dark paper it is a card, so it does not glare. */
static bool installing;
/* A page of the settings, or what was opened from one: on the wide screen those have a key back in their head, as
 * the dock leads to none of them. */
/* Every page that is not one of the dock's places has a key back in its head, at the same spot. */
bool ui_head_back(void)
{
    const screen_t s = ui_building();
    const bool deeper = s == S_APP && ((ui_app_talking() && ui_chat_inside()) || (ui_app_playing() && ui_radio_find_open()));
    return ui_wide() && (!ui.top || deeper) && !installing && s != S_NONE && s != S_MENU && s != S_PLAY && s != S_PAUSE && s != S_CLOCK && s != S_TOUCH &&
           s != S_MESSAGE && s != S_KEYS;
}

static void back_tab(screen_t s)
{
    ui_rim_tab(true, &foil_icon_back, ACT(A_BACK, 0));
    /* And its twin on the right rim goes straight to the menu, when that is more than one step away. The ring of the
     * apps has one of its own places there. */
    if (!ui_wide() && !(s == S_APPS && ui_apps_ring()) && s != S_SET && behind(s) != S_MENU) ui_rim_tab(false, &foil_icon_ring, ACT(A_GO, S_MENU));
}

static void empty(const lv_image_dsc_t *image, const char *title, const char *words)
{
    lv_obj_align(ui_icon(ui.root, image, ui.T->quiet), LV_ALIGN_TOP_MID, 0, ui.y + P(160));
    ui_line(212, 320, title, &foil_bold_25, ui.T->ink);
    ui_words(252, 300, words, ui.T->quiet);
}

static void saves(void)
{
    lv_obj_t *l = ui_list("Saves");
    int any = 0;
    for (int i = 0; i < foil_game_count; i++) {
        if (!foil_game_has_save(&foil_games[i])) continue;
        ui_lead_game(&foil_games[i]);
        UI_AS_IS(ui_row(l, foil_games[i].name, ui_word("Here"), ACT(A_DETAIL, i)));
        any++;
    }
    if (!any) empty(&foil_icon_save, "No saves yet", "Leave a game and\nyour place is kept here");
}

static int volume_level(void) { return foil_settings.volume >= 100 ? 3 : foil_settings.volume >= 70 ? 2 : foil_settings.volume ? 1 : 0; }

/*
 * Settings on the round glass: five discs, and the way back stands where the sixth would be. Each leads to a page
 * that is seen whole, so nothing has to be looked for along a rim.
 */
enum { G_GLASS, G_SOUND, G_NET };
static int group;

bool ui_newer(void)
{
    foil_update_t u;
    foil_update_state(&u);
    return u.available;
}
static bool ver_checking, ver_broken;
static int ver_progress = -1; /* what the screen that stands shows */
static lv_obj_t *ver_words, *ver_rim; /* on the round glass: the number and the ring round it, if there is one. They move without the page being built anew */
static void update_tick(void);
static void format_tick(void);

static void settings_ring(void)
{
    static const struct {
        const lv_image_dsc_t *image;
        const char *name;
        int16_t x, y;
    } DISCS[] = {{&foil_icon_sun, "Screen", 88, 29}, {&foil_icon_sound, "Sound", 252, 29}, {&foil_icon_net, "Network", 334, 170},
                 {&foil_icon_box, "Storage", 252, 311}, {&foil_icon_info, "Device", 88, 311}};
    void *const to[] = {ACT(A_RING, G_GLASS), ACT(A_RING, G_SOUND), ACT(A_RING, G_NET), ACT(A_GO, S_STORAGE), ACT(A_GO, S_VERSION)};
    foil_update_t upd;
    foil_update_state(&upd);
    ver_checking = upd.checking;
    ver_progress = upd.progress;
    static const ui_tiles_t SIX = {.across = 2, .top = 20, .high = 110, .gap = 12};
    for (int i = 0; i < 5; i++) {
        if (ui_square()) {
            ui_row_tile(&SIX, i, false, DISCS[i].image, DISCS[i].name, to[i]);
            continue;
        }
        lv_obj_t *b = ui_box(ui.root, DISCS[i].x, DISCS[i].y, 126, 126, ui.T->card, R_PILL);
        ui_press(b, BUTTER, to[i]);
        lv_obj_align(ui_icon_duo(b, DISCS[i].image), LV_ALIGN_CENTER, 0, -P(16));
        lv_obj_align(ui_text(b, DISCS[i].name, &foil_text_20, ui.T->ink), LV_ALIGN_CENTER, 0, P(22));
    }
    lv_obj_t *mid = ui_square() ? ui_row_tile(&SIX, 5, false, NULL, NULL, ACT(A_GO, S_VERSION)) : ui_box(ui.root, 158, 158, 150, 150, ui.T->paper, R_PILL);
    if (!ui_square()) ui_press(mid, ui.T->line, ACT(A_GO, S_VERSION));
    lv_obj_align(ui_text(mid, "Settings", &foil_bold_25, ui.T->ink), LV_ALIGN_CENTER, 0, -P(14));
    const bool newer = upd.available || upd.progress >= 0;
    char far[16];
    if (upd.progress >= 0) snprintf(far, sizeof far, "%d%%", upd.progress);
    ver_rim = NULL;
    ver_words = ui_text(mid, upd.progress >= 0 ? far : upd.available ? "New version" : FOIL_VERSION, &foil_text_20, newer ? BUTTER : ui.T->quiet);
    lv_obj_align(ver_words, LV_ALIGN_CENTER, 0, P(18));
}

/* A level in a row: less, how much it is now, more. A press on the rest of it does `action`. */
static void row_step(lv_obj_t *l, const char *title, const char *value, void *less, void *more, void *action)
{
    lv_obj_t *r = ui_row(l, title, "", action), *g = ui_group(r, 2);
    for (int side = 0; side < 2; side++) {
        if (side) {
            lv_obj_t *v = ui_text(g, value, &foil_text_20, ui.T->ink);
            lv_obj_set_width(v, P(50));
            lv_obj_set_style_text_align(v, LV_TEXT_ALIGN_CENTER, 0);
        }
        lv_obj_t *key = ui_box(g, 0, 0, 42, 42, ui.T->paper, R_PILL);
        ui_press(key, ui.T->line, side ? more : less);
        lv_obj_set_ext_click_area(key, P(6));
        lv_obj_center(ui_box(key, 0, 0, 18, 4, ui.T->ink, 2));
        if (side) lv_obj_center(ui_box(key, 0, 0, 4, 18, ui.T->ink, 2));
    }
}

static void group_screen(void)
{
    static const char *const NAMES[] = {"Screen", "Sound", "Network"};
    lv_obj_t *l = ui_list(NAMES[group]);
    char percent[8];
    if (group == G_GLASS) {
        static const char *const WAYS[4] = {"0°", "90°", "180°", "270°"};
        ui_lead(&foil_icon_paint);
        ui_row(l, "Theme", THEME_NAMES[foil_settings.theme], ACT(A_THEME, 0));
        snprintf(percent, sizeof percent, "%d%%", foil_settings.brightness);
        ui_lead(&foil_icon_sun);
        row_step(l, "Brightness", foil_settings.brightness ? percent : "Auto", ACT(A_BRIGHT, -1), ACT(A_BRIGHT, 1), ACT(A_BRIGHT, 2));
        ui_lead(&foil_icon_clock);
        ui_row(l, "Lock screen", ui_face_name(foil_settings.rest_clock ? foil_settings.lock : -1), ACT(A_REST, 0));
        if (foil_settings.stay < 60) snprintf(percent, sizeof percent, ui_word("%d s"), foil_settings.stay);
        else snprintf(percent, sizeof percent, ui_word("%d min"), foil_settings.stay / 60);
        ui_lead(&foil_icon_watch);
        ui_row(l, "Lock screen time", percent, ACT(A_STAY, 0));
        ui_lead(&foil_icon_spin);
        ui_row(l, "Rotate screen", WAYS[foil_settings.turn & 3], ACT(A_TURN, 1));
    } else if (group == G_SOUND) {
        snprintf(percent, sizeof percent, "%d%%", foil_settings.volume);
        ui_lead(&foil_icon_sound);
        row_step(l, "Volume", percent, ACT(A_VOLUME, -1), ACT(A_VOLUME, 1), NULL);
        ui_lead(&foil_icon_music);
        ui_row(l, "Sound effects", foil_settings.effects ? (const char *const[FOIL_TONES]) {"Bell", "Wood", "Water drop", "Game console", "Music box"}[foil_settings.tone] : "Off",
               ACT(A_EFFECTS, !foil_settings.effects ? 2 : foil_settings.tone + 1 < FOIL_TONES ? foil_settings.tone + 3 : 1)); /* the next, and none after the last */
    } else {
        const foil_wifi_state_t wifi = foil_wifi_state();
        ui_lead(&foil_icon_net);
        ui_as_is(wifi == FOIL_WIFI_UP);
        ui_row(l, "Wi-Fi", wifi == FOIL_WIFI_UP ? foil_wifi_name() : wifi == FOIL_WIFI_JOINING ? "Connecting" : wifi == FOIL_WIFI_ASLEEP ? "Asleep" : "Off", ACT(A_GO, S_WIFI));
        ui_as_is(-(wifi == FOIL_WIFI_UP));
        ui_lead(&foil_icon_blue);
        ui_row(l, "Bluetooth", ui_blue_word(), ACT(A_GO, S_BLUE));
        ui_lead(&foil_icon_link);
        ui_row(l, "Hub", foil_hub_state() == FOIL_HUB_READY ? "Connected" : "Not connected", ACT(A_GO, S_HUB));
        ui_lead(&foil_icon_house);
        ui_row(l, "Home Assistant", foil_ha_has_token() ? "Connected" : "Off", ACT(A_HOUSE, 0));
    }
}

#ifdef FOIL_TABLET
/* What there is to say about updating, and the key under it: none while it is asked or coming in. */
static const char *version_about(const foil_update_t *u)
{
    return u->progress >= 0 ? "It restarts by itself when it is done"
         : u->error         ? u->error
         : u->available     ? "A new version is out"
         : u->checking      ? "Asking the hub for a new version"
         : u->ready         ? "Already up to date"
                            : foil_hub_state() == FOIL_HUB_READY ? "See if there is a new version" : "Check the connection to the hub";
}
static const char *version_key(const foil_update_t *u) { return u->progress >= 0 || u->checking ? NULL : u->available ? "Update" : "Check for updates"; }
static void *version_act(const foil_update_t *u) { return ACT(u->available ? A_OTA_GO : A_OTA_CHECK, 0); }
#endif

static int power_wanted(void);
static void settings(void)
{
    if (!ui_wide()) {
        settings_ring();
        return;
    }
    char words[64], left[24];
    uint64_t all = 0, free_bytes = 0;
#ifdef FOIL_TABLET
    foil_update_t upd;
    foil_update_state(&upd);
    ver_checking = upd.checking;
    ver_progress = upd.progress;
    ui_storage_now(&all, &free_bytes);
    ui_size_words(free_bytes, left, sizeof left);
    snprintf(words, sizeof words, ui_word("%s free"), left);
    const foil_wifi_state_t net = foil_wifi_state();
    const ui_set_t s = {
        .theme = foil_settings.theme,
        .turned = foil_settings.turn,
        .wifi = net == FOIL_WIFI_UP ? foil_wifi_name() : net == FOIL_WIFI_JOINING ? "Connecting" : net == FOIL_WIFI_ASLEEP ? "Asleep" : "Off",
        .blue = ui_pad_word(),
        .hub = foil_hub_state() == FOIL_HUB_READY ? "Connected" : "Not connected",
        .room = words, .full = all ? (int) ((all - free_bytes) * 100 / all) : 0,
        .version = FOIL_VERSION, .newer = upd.available ? upd.version : "", .about = version_about(&upd), .key = version_key(&upd), .action = version_act(&upd), .progress = upd.progress,
        .light = lit(), .volume = foil_settings.volume, .light_by_itself = !foil_settings.brightness,
        .power = power_wanted(),
        .place = foil_settings.place ? foil_settings.place : foil_store_to_card() ? 2 : 1,
    };
    ui_set_t with = s;
    for (int i = 0; i < FOIL_THEMES; i++) with.paper[i] = THEMES[i].card, with.mark[i] = ACCENTS[i];
    if (ui_wide()) return ui_tab_settings(&with);
#endif
    lv_obj_t *l = ui_list("Settings");
    ui_lead(&foil_icon_paint);
    ui_row(l, "Theme", THEME_NAMES[foil_settings.theme], ACT(A_THEME, 0));
    ui_lead(&foil_icon_sun);
    if (foil_settings.brightness) ui_row_level(l, "Brightness", foil_settings.brightness / 25, 4, ACT(A_BRIGHT, 0));
    else ui_row(l, "Brightness", "Auto", ACT(A_BRIGHT, 0));
    ui_lead(&foil_icon_globe);
    ui_row(l, "Language", foil_settings.lang ? "English" : "한국어", ACT(A_LANG, 0));
#ifdef FOIL_TABLET
    ui_lead(&foil_icon_watch);
    ui_row(l, "Date and time", "", ACT(A_CLOCK, 0));
#endif
    ui_lead(ui_wide() ? &foil_icon_moon : &foil_icon_clock);
    if (ui_wide()) {
        char after[32];
        snprintf(after, sizeof after, ui_word("After %d min"), foil_settings.dark);
        ui_row(l, "Clock screen", foil_settings.dark ? after : "Never", ACT(A_REST, 0));
    } else ui_row(l, "Lock screen", ui_face_name(foil_settings.rest_clock ? foil_settings.lock : -1), ACT(A_REST, 0));
    ui_section(l, "Sound");
    ui_lead(&foil_icon_sound);
    ui_row_level(l, "Sound", volume_level(), 3, ACT(A_VOLUME, 0));
    ui_lead(&foil_icon_bolt);
    ui_row_switch(l, "Sound effects", foil_settings.effects, ACT(A_EFFECTS, 0));
    ui_section(l, "Network");
    const foil_wifi_state_t wifi = foil_wifi_state();
    ui_lead(&foil_icon_net);
    ui_row(l, "Wi-Fi", wifi == FOIL_WIFI_UP ? foil_wifi_name() : wifi == FOIL_WIFI_JOINING ? "Connecting" : wifi == FOIL_WIFI_ASLEEP ? "Asleep" : "Off",
           ACT(A_GO, S_WIFI));
    if (foil_blue_state() != FOIL_BLUE_NONE) {
        ui_lead(&foil_icon_blue);
        ui_row(l, "Bluetooth", ui_blue_word(), ACT(A_GO, S_BLUE));
    }
    ui_lead(&foil_icon_link);
    ui_row(l, "Hub", foil_hub_state() == FOIL_HUB_READY ? "Connected" : "Not connected", ACT(A_GO, S_HUB));
    ui_section(l, "Device");
    ui_storage_now(&all, &free_bytes);
    ui_size_words(free_bytes, left, sizeof left);
    snprintf(words, sizeof words, ui_word("%s free"), left);
    ui_lead(&foil_icon_box);
    ui_row(l, "Storage", words, ACT(A_GO, S_STORAGE));
    ui_lead(&foil_icon_aim);
    ui_row(l, "Touch calibration", "", ACT(A_GO, S_TOUCH));
    ui_lead(&foil_icon_info);
    ui_row(l, "Version", FOIL_VERSION_WORDS, ACT(A_GO, S_VERSION));
}

/* Starting anew and going off ask for a second press. What the first one asked for, for as long as it waits. */
enum { POWER_ANEW = 1, POWER_OFF, POWER_WAITS_MS = 4000 };
static int power_asked;
static uint32_t power_at;

static int power_wanted(void) { return power_asked; }
static void power_rows(lv_obj_t *l)
{
    ui_lead(&foil_icon_again);
    ui_row(l, "Restart", power_asked == POWER_ANEW ? "Press again" : "", ACT(A_POWER, POWER_ANEW));
    ui_lead(&foil_icon_power);
    ui_row(l, "Power off", power_asked == POWER_OFF ? "Press again" : "", ACT(A_POWER, POWER_OFF));
}

static void power_press(int n)
{
    if (power_asked != n) {
        power_asked = n;
        power_at = lv_tick_get();
        return ui_again();
    }
    power_asked = 0;
    /* Whatever plays or waits is put down first. */
    foil_radio_quiet();
    foil_music_quiet();
    foil_chime_hush();
    foil_play_stop();
    foil_settings_save();
    n == POWER_ANEW ? port_restart() : port_power_off();
    ui_again(); /* a board that only sleeps is back here */
}

static void version_screen(void)
{
    foil_update_t u;
    foil_update_state(&u);
    ver_checking = u.checking;
    ver_progress = u.progress;
    ver_broken = u.broken;
#ifdef FOIL_TABLET
    if (ui_wide()) {
        return ui_tab_version(FOIL_VERSION_WORDS, u.available ? u.version : "", version_about(&u), version_key(&u), version_act(&u), u.progress);
    }
#endif
    lv_obj_t *l = ui_list("Device");
    if (u.progress >= 0) {
        ui_lead(&foil_icon_down);
        ver_words = lv_obj_get_child(ui_row(l, u.broken ? "Connecting again" : "Downloading", "100%", NULL), -1); /* room for the widest it gets */
        lv_obj_set_width(ver_words, lv_pct(100));
        lv_obj_set_style_text_align(ver_words, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_text_fmt(ver_words, "%d%%", u.progress);
        ver_rim = ui_rim(u.progress);
    } else if (u.available) {
        char sub[48];
        snprintf(sub, sizeof sub, "v%s", u.version);
        ui_lead(&foil_icon_down);
        ui_news_key(ui_row(l, "Update", sub, ACT(A_OTA_GO, 0)));
    } else {
        const char *st = u.checking ? "Checking" : u.ready ? "Up to date" : u.failed ? "Check failed" : FOIL_VERSION;
        ui_lead(&foil_icon_again);
        ui_news_key(ui_row(l, "Updates", st, u.checking ? NULL : ACT(A_OTA_CHECK, 0)));
    }
    const char *why = u.progress >= 0 || u.checking ? NULL : u.error ? u.error : u.failed ? u.why : NULL;
    if (why) {
        /* As wide as the rows: only as wide as its words it would stand at their left edge. */
        lv_obj_t *t = ui_text(l, why, &foil_text_20, ui.T->quiet);
        lv_obj_set_width(t, lv_pct(100));
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_pad_ver(t, P(6), 0);
    }
    power_rows(l);
    ui_lead(&foil_icon_globe);
    ui_row(l, "Language", foil_settings.lang ? "English" : "한국어", ACT(A_LANG, 0));
    ui_lead(&foil_icon_bolt);
    ui_row(l, "Battery number", (const char *const[]) {"20% or less", "Always", "Hidden"}[foil_settings.charge], ACT(A_CHARGE, 0));
    ui_lead(&foil_icon_aim);
    ui_row(l, "Touch calibration", "", ACT(A_GO, S_TOUCH));
    ui_lead(&foil_icon_clock);
    ui_row(l, "Speed log", "", ACT(A_GO, S_SLOW));
}

/* What was slow since the device was started, for whoever is asked why: the worst first. */
static void slow_screen(void)
{
    lv_obj_t *l = ui_list("Speed log");
    foil_slow_t list[12];
    const int n = foil_slow_list(list, 12);
    for (int i = 0; i < n; i++) {
        const foil_slow_t *p = &list[i];
        char words[160];
        snprintf(words, sizeof words, "%d ms", p->worst_ms);
        ui_row(l, p->name, words, NULL);
        size_t at = 0;
        if (p->open_ms) at = (size_t) snprintf(words, sizeof words, ui_word("Opens in %d ms"), p->open_ms);
        if (p->holes) at += (size_t) snprintf(words + at, sizeof words - at, "%s", at ? "\n" : ""), at += (size_t) snprintf(words + at, sizeof words - at, ui_word("Sound gaps: %d, up to %d ms"), p->holes, p->hole_ms);
        if (!at) continue;
        lv_obj_t *t = ui_text(l, words, &foil_text_20, ui.T->quiet);
        lv_obj_set_width(t, lv_pct(100));
        lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    }
    if (!n) ui_row(l, "Nothing yet", "", NULL);
}

static void on_picture(lv_event_t *e)
{
    static int64_t began;
    if (lv_event_get_code(e) == LV_EVENT_RENDER_START) began = port_us();
    else if (now != S_PLAY && now != S_NONE) foil_slow_frame(SCREEN_NAMES[now], (int) (port_us() - began), true);
}

static uint32_t passing_until; /* a message that goes by itself: when, or 0 */
static const char *formatting; /* the card is about to be emptied: what is said meanwhile */
static bool installing; /* the updater is about to take over, and the glass keeps this picture until it is done */

static void message_screen(void)
{
    if (installing || formatting) {
        /* Nothing here moves or asks to be pressed: it stands still for a minute and must not look stuck. */
        lv_obj_t *mark = ui_box(ui.root, BASE / 2 - 44, 96, 88, 88, BUTTER, R_PILL);
        lv_obj_center(ui_icon(mark, formatting ? &foil_icon_box : &foil_icon_down, INK));
        ui_line(206, 340, formatting ? formatting : "Updating", ui_font(29), ui.T->ink);
        ui_words(256, 320, message, ui.T->quiet);
        return;
    }
    if (passing_until) {
        /* Good news goes by itself. */
        lv_obj_t *mark = ui_box(ui.root, BASE / 2 - 44, 118, 88, 88, BUTTER, R_PILL);
        lv_obj_center(ui_icon(mark, &foil_icon_check, INK));
        ui_line(228, 340, message, &foil_bold_25, ui.T->ink);
        ui_words(272, 300, FOIL_VERSION, ui.T->quiet);
        return;
    }
    ui_words(150, 310, message, ui.T->ink);
    ui_lead(&foil_icon_check);
    ui_button(138, 300, 190, 60, "OK", ACT(A_GO, S_HOME));
}

/* -------------------------------------------------------------------- moving around */

#ifdef FOIL_TABLET
void ui_turn(void)
{
    turning = true;
    ui_again();
}
#endif

/* The screens that show what the hub sends. The apps say for themselves. */
static bool needs_network(screen_t s) { return s == S_STORE || s == S_SHOP || s == S_ITEM || s == S_HUB || s == S_SEND; }

#ifdef FOIL_TABLET
/* One screen grows over the other out of what was pressed; the step back takes it there again. */
static void open_over(screen_t s, bool had, int was_x, bool turned)
{
    enum { DOCK = 99, STAGE = 104 };
    const int w = (int) lv_display_get_horizontal_resolution(NULL), h = (int) lv_display_get_vertical_resolution(NULL);
    const bool home = s == S_MENU && turning;
    const int side = leaving ? was_x : ui.page_x;
    const port_box_t to = {.x1 = !had || turned ? 0 : home ? STAGE : side ? DOCK : 0, .y1 = 0, .x2 = w, .y2 = !turned && h > w && ui.page_h < h ? ui.page_h : h};
    lv_area_t from = pressed.box;
    if (!pressed.any || lv_tick_elaps(pressed.at) > 700) {
        lv_point_t at = {.x = w / 2, .y = h / 2};
        lv_indev_t *finger = lv_indev_get_next(NULL);
        if (finger) lv_indev_get_point(finger, &at);
        from = (lv_area_t) {.x1 = at.x - 30, .y1 = at.y - 30, .x2 = at.x + 30, .y2 = at.y + 30};
    }
    if (leaving && came_from[now].x2) from = came_from[now];
    else if (!turning) came_from[s] = from;
    /* The other way up all of it is new, from the middle. */
    if (turned) from = (lv_area_t) {.x1 = w / 2 - 30, .y1 = h / 2 - 30, .x2 = w / 2 + 30, .y2 = h / 2 + 30};
    port_reveal(&(port_box_t) {from.x1, from.y1, from.x2, from.y2}, &to, leaving && !turned);
}
#endif

/* The square in the middle that every screen of the round device is drawn in. */
static void measure(void)
{
    const int w = (int) lv_display_get_horizontal_resolution(NULL), h = (int) lv_display_get_vertical_resolution(NULL);
    ui.stage = w < h ? w : h;
    ui.x = (w - ui.stage) / 2;
    ui.y = (h - ui.stage) / 2;
}

#ifdef FOIL_TABLET
/* Turns the glass if it does not stand that way already. */
static bool stand(int turn)
{
    static int standing;
    if (!ui_wide() || turn == standing) return false;
    standing = turn;
    port_turn(turn);
    measure();
    memset(came_from, 0, sizeof came_from); /* places on a glass that lay otherwise */
    pressed.any = false;
    return true;
}

/* To one of the four ways, or without one between lying and standing. */
static void hold(int way)
{
    foil_play_layout_t l;
    if (!ui_wide()) return;
    foil_settings.turn = way >= 0 ? way & 3 : foil_settings.turn ^ 1;
    foil_settings_save();
    if (now == S_PLAY && foil_play_engine()) {
        stand(foil_settings.turn);
        ui_play_layout(foil_play_engine(), &l);
        foil_play_move(&l);
    }
    ui_again();
}
void foil_ui_turn(void) { hold(-1); }
#endif

static screen_t building;
screen_t ui_building(void) { return building; }

static void build(screen_t s)
{
    if (s != now) ui_news_shut();
    building = s;
#ifdef FOIL_TABLET
    const int was_x = ui.page_x;
    /* Fingers are matched to the glass as it was built. */
    const bool turned = stand(s == S_TOUCH ? 0 : foil_settings.turn);
#endif
    /* Round, nothing has to be laid out anew. */
    static int way;
    const bool other_way = !ui_wide() && way != (s == S_TOUCH ? 0 : foil_settings.turn);
    if (other_way) port_turn(way = s == S_TOUCH ? 0 : foil_settings.turn);
    ui.T = &THEMES[foil_settings.theme];
    ui_accent = ACCENTS[foil_settings.theme];
    ui_accent_down = ui_shade(ui_accent, 87);
    /* The tablet has its own two, those of its first design. */
    static const theme_t WIDE_DARK = {0x121216, 0x222228, 0xececf0, 0xa0a0aa, 0x383840, 0xececf0, 0x121216, 0x5ccc94};
    static const theme_t WIDE_LIGHT = {0xf2f1ee, 0xffffff, 0x16161a, 0x55555e, 0xe2e0da, 0x16161a, 0xffffff, 0x14633f};
    if (ui_wide() && foil_settings.theme < 2) ui.T = foil_settings.theme ? &WIDE_DARK : &WIDE_LIGHT;
    if (s != S_CLOCK && s != S_NONE) chosen();
    if (now == S_CLOCK && s != S_CLOCK && resting) {
        resting = false;
        port_brightness(lit());
    }
    else if (!resting && !quiet && !foil_settings.brightness) port_brightness(lit());
    if (s != S_DETAIL && s != S_ITEM) armed = -1;
    if ((s != S_MENU && s != S_APPS) || (now != S_NONE && now != s)) arrange.on = false;
    if (now == S_TOUCH && s != S_TOUCH) ui_touch_leave();
    if (needs_network(s)) foil_net_use();
#ifdef FOIL_TABLET
    const bool had = ui.root != NULL;
#endif
    ui.root = lv_obj_create(NULL);
    lv_obj_remove_style_all(ui.root);
    lv_obj_remove_flag(ui.root, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(ui.root, C(s == S_CLOCK || s == S_NONE ? NIGHT : ui.T->paper), 0);
    lv_obj_set_style_bg_opa(ui.root, LV_OPA_COVER, 0);
    clock_label = NULL;
    lv_display_enable_invalidation(NULL, false); /* all of it is drawn once it is there */
    if (ui_wide()) ui_tab_frame(s);
    ui_rim_front(true);
    switch (s) {
    case S_NONE: break;
    case S_HOME: ui_wide() ? ui_tab_games() : home(); break;
    case S_MENU: ui_wide() ? ui_tab_home() : menu(); break;
    case S_STORE: ui_wide() ? ui_tab_store() : ui_store_screen(); break;
    case S_SHOP: ui_shop_screen(); ui_rim_tab(true, &foil_icon_back, ACT(A_BACK, 0)); break;
    case S_KEYS: ui_keys_screen(); ui_rim_tab(true, &foil_icon_back, ACT(A_BACK, 0)); break;
    case S_ITEM: ui_item_screen(armed); ui_rim_tab(true, &foil_icon_back, ACT(A_BACK, 0)); break;
    case S_APPS: ui_apps_screen(); break;
    case S_APP:
        ui_app_screen();
        ui_rim_tab(true, &foil_icon_back, ACT(A_BACK, 0));
        break;
    case S_DETAIL: ui_detail_screen(shown, armed); back_tab(s); break;
    case S_PLAY: ui_play_screen(); break;
    case S_PAUSE:
        ui_pause_screen();
        /* Back from here is back into the game. */
        ui_rim_tab(true, &foil_icon_back, ACT(A_GO, S_PLAY));
        break;
    case S_SAVES: saves(); break;
    case S_SET: settings(); break;
    case S_GROUP: group_screen(); break;
    case S_SEND: ui_send_screen(); break;
    case S_CLOCK: ui_face_screen(resting, choosing, choosing ? ACT(A_GO, ui_wide() ? S_SET : S_GROUP) : ACT(A_LOCK, 0)); break;
    case S_STORAGE: ui_storage_screen(); break;
    case S_PLACE: ui_place_screen(); break;
    case S_PICKS: ui_picks_screen(); break;
    case S_CLEAN: ui_clean_screen(); break;
    case S_WIFI: ui_wifi_screen("Wi-Fi"); break;
    case S_SPOTS: ui_spots_screen(); break;
    case S_SPOT: ui_spot_screen(); break;
    case S_HUB: ui_hub_screen(); break;
#ifdef FOIL_TABLET
    case S_BLUE: ui_tab_pad(); break;
#else
    case S_BLUE: ui_blue_screen(); break;
#endif
    case S_VERSION: version_screen(); break;
    case S_SLOW: slow_screen(); break;
    case S_TOUCH: ui_touch_screen(); break;
    default: message_screen(); break;
    }
    switch (s) {
    case S_HOME: case S_STORE: case S_SAVES: case S_SET: case S_GROUP: case S_SEND: case S_STORAGE: case S_PLACE: case S_PICKS: case S_CLEAN: case S_WIFI: case S_SPOTS: case S_SPOT: case S_HUB: case S_BLUE: case S_VERSION: case S_SLOW: case S_MESSAGE: case S_APPS: {
        if (!(s == S_MESSAGE && (installing || passing_until))) back_tab(s);
        break;
    }
    default: break;
    }
    ui_rim_front(false);
    ui.T = ui_page_theme();
    if (ui_head_back()) ui_wide_back();
    if (ui_wide()) ui_tab_shell(s);
    lv_obj_add_event_cb(ui.root, on_swipe, LV_EVENT_GESTURE, NULL);
#ifdef FOIL_TABLET
    if (ui_wide() && !frozen.on && s != S_NONE && (now != S_NONE || turning) && (s != S_PLAY || now != S_PLAY)) {
        open_over(s, had, was_x, turned);
    }
    turning = false;
#endif
    leaving = false;
    /* Before it is on the glass: there every part that finds its place asks for a redraw of its own. */
    lv_obj_update_layout(ui.root);
    lv_display_enable_invalidation(NULL, true);
    /* The round glass shows the next screen at once. Drawing one takes it 150 to 200 ms: whatever moves on top of that
     * stutters, and what comes late is not beautiful. */
    lv_screen_load_anim(ui.root, LV_SCREEN_LOAD_ANIM_NONE, 0, 0, true);
    lv_obj_update_layout(ui.root); /* a finger may be read before the first picture is drawn, and has to find the keys in place */
    now = s;
}

/* The radio is off while a game is on the glass, and while it waits under its own menu. Whoever goes elsewhere with
   the game still waiting has the network again. */
static bool hushed;
static void hush(void)
{
    hushed = foil_store_getting() < 0;
    foil_net_rest(hushed);
}

static void carry(int index)
{
    if (index < 0 || index >= foil_game_count) return;
    if (foil_store_getting() >= 0) return ui_fail("Wait for the download\nto finish first");
    /* It lies open while it stands still. */
    if (foil_play_state() != FOIL_PLAY_IDLE && picked == index) {
        foil_play_stop();
        foil_net_rest(false);
    }
    const char *why = foil_carry_start(&foil_games[index]);
    if (why) return ui_fail(why);
    ui_again();
}

static void start_game(int index)
{
    const foil_game_t *g = &foil_games[index];
    char path[260];
    if (foil_carry_is(g->file)) return ui_fail("Wait for the app\nto be moved first");
    foil_game_path(g, path, sizeof path);
    const foil_engine_t *e = foil_engine_of(path);
    foil_play_layout_t l;
    if (!e) return ui_fail("This file cannot run");
    if (foil_app_is_foreign(path)) return ui_fail("This app works\nonly on the tablet");
    ui_play_layout(e, &l);
    shown = picked = index;
#ifdef FOIL_TABLET
    foil_widget_opens(g->file);
#endif
    if (!foil_play_start(g, &l, true)) return ui_fail(foil_engine_error());
    hush();
    snprintf(foil_settings.last, sizeof foil_settings.last, "%s", g->file);
    foil_settings_save();
    wanted = S_PLAY;
}

/* Fit with keys, large with keys, the whole glass with none. */
static void next_view(void)
{
    if (foil_settings.pad) foil_settings.pad = foil_settings.big = false;
    else if (foil_settings.big) foil_settings.pad = true, foil_settings.big = false;
    else foil_settings.big = true;
}

void ui_play_next_view(void)
{
    foil_play_layout_t l;
    if (now != S_PLAY || !foil_play_engine()) return;
    next_view();
    foil_settings_save();
    ui_play_layout(foil_play_engine(), &l);
    foil_play_move(&l);
    ui_again();
}

#ifdef FOIL_TABLET
void ui_play_game(int index, bool waits)
{
    if (!waits) return start_game(index);
    foil_play_layout_t l;
    ui_play_layout(foil_play_engine(), &l);
    foil_play_continue(&l);
    hush();
    ui_go(S_PLAY);
}

void ui_show_game(int index)
{
    shown = index;
    ui_go(S_DETAIL);
}
#else
void ui_play_game(int index, bool waits) { (void) waits, start_game(index); }
#endif

#ifdef FOIL_TABLET
/* The lit place of the dock: a step up inside it, whatever way one came by. */
static void up(void)
{
    if (now == S_APP && ui_app_back()) return;
    if (now == S_KEYS || now == S_PICKS || now == S_CLEAN || now == S_PLACE || (now == S_APP && ui_app_loose())) return back();
    stop_setup();
    leaving = true;
    go(now == S_APP ? S_APPS : now == S_ITEM || now == S_SHOP ? S_STORE : (now == S_DETAIL && shown_tool) || (now == S_PAUSE && ui_played_tool()) ? S_APPS : now == S_DETAIL || now == S_SAVES || now == S_PAUSE ? S_HOME : S_SET);
}
#endif

/* What a press sounds like. What starts a game is silent: the game takes the speaker that moment. */
static void press_sound(int act, int n)
{
    static int taps;
    switch (act) {
    case A_VOLUME: case A_EFFECTS: case A_PLAY: break; /* the first two have their own */
    case A_LISTEN: break; /* the radio has the speaker */
    case A_LOCK: break; /* it only lights up; what is heard is the lock giving way */
    case A_BACK: foil_chime(CHIME_BACK); break;
    case A_GO:
        if (n != S_PLAY) foil_chime_step(CHIME_OPEN, n); /* every place has a note of its own */
        break;
    case A_APP: case A_DETAIL: case A_ITEM: case A_SHOP: case A_SHOW: case A_SPOT: foil_chime(CHIME_OPEN); break;
    case A_KEY: ui_keys_sound(n); break;
    case A_TICK: foil_chime(CHIME_ON); break;
#ifdef FOIL_TABLET
    case A_DASH: ui_tab_sound(n); break;
#endif
    case A_THEME: foil_chime_step(CHIME_TAP, n); break;
    default: foil_chime_step(CHIME_TAP, taps++); break;
    }
}

/* Where the finger came down. */
static lv_point_t came;
static void on_came(lv_event_t *e) { lv_indev_get_point(lv_event_get_current_target(e), &came); }
/* At its end a list does not move with the finger any more, and LVGL takes the push for a press on what is under it. */
static bool was_push(lv_event_t *e)
{
    enum { PUSH = 48 };
    lv_indev_t *in = lv_indev_active();
    lv_point_t at;
    if (!ui_wide() || !in || lv_event_get_code(e) != LV_EVENT_CLICKED) return false;
    lv_indev_get_point(in, &at);
    if (LV_ABS(at.y - came.y) < PUSH) return false;
    for (lv_obj_t *o = lv_event_get_target_obj(e); o; o = lv_obj_get_parent(o))
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_SCROLLABLE) && lv_obj_get_scroll_dir(o) & LV_DIR_VER && (lv_obj_get_scroll_top(o) > 0 || lv_obj_get_scroll_bottom(o) > 0)) return true;
    return false;
}

void ui_on_action(lv_event_t *e)
{
    if (was_push(e)) return;
    lv_obj_get_coords(lv_event_get_target_obj(e), &pressed.box);
    pressed.at = lv_tick_get();
    pressed.any = true;
    /* A key without an action does what its owner listens for. Taken for a number, NULL would lead to S_NONE, a black glass. */
    void *action = lv_event_get_user_data(e);
    if (action) ui_do(action);
}

void ui_do(void *action)
{
    const intptr_t code = (intptr_t) action;
    const int n = (int) (code >> 8);
    press_sound((int) (code & 0xff), n);
    switch (code & 0xff) {
    case A_GO:
        if (n == S_PLAY) {
            foil_play_layout_t l;
            ui_play_layout(foil_play_engine(), &l);
            foil_play_continue(&l);
            hush();
        }
        /* The menu key on the game screen: the game has to stop drawing before the menu does. */
        if (n == S_PAUSE && now == S_PLAY) foil_play_pause();
        if (n == S_PICKS) ui_picks_none();
        stop_setup();
        if (n == S_TOUCH) {
            ui_touch_begin();
            ui_again();
        }
        wanted = (screen_t) n;
        break;
    case A_BACK: back(); break;
    case A_ARRANGE: arrange_press(n); break;
#ifdef FOIL_TABLET
    case A_UP: up(); break;
#endif
    case A_APP:
        if (ui_apps_choose(n)) break;
        ui_apps_pick(n);
#ifdef FOIL_TABLET
        if (ui_wide() && now == S_APP) {
            ui_turn();
            break;
        }
#endif
        go(S_APP);
        break;
    case A_TOOL: ui_app_key(n); break;
    case A_OWN:
        if (n == 1) {
            ui_send_open();
            go(S_SEND);
            break;
        }
        if (n) ui_send_drop();
        else ui_send_next();
        goto changed;
#ifdef FOIL_TABLET
    case A_CLOCK: ui_clock_ask(); break;
#endif
    case A_HOUSE: ui_house_link(); break;
    case A_SHOW:
        /* From inside a conversation the tablet's menu leads to the list of them. */
        if (ui_wide() && now == S_APP && ui_app_talking()) ui_app_back();
        else ui_app_show(&ui_app_chat);
        break;
    case A_TRIM: ui_touch_press(); ui_again(); break;
    case A_PICK:
        picked = n;
        wanted = S_HOME;
        anew = true;
        break;
    case A_DETAIL: shown = n; shown_tool = n >= 0 && n < foil_game_count && foil_games[n].tool; wanted = S_DETAIL; break;
    case A_PLAY: start_game(n); break;
    case A_DELETE:
        armed = armed == n ? -1 : n;
        ui_again();
        break;
    case A_ERASE: {
        /* The low bit says whether the saves go with it. */
        if (n / 2 >= foil_game_count) break;
        if (foil_carry_is(foil_games[n / 2].file)) {
            ui_fail("Wait for the app\nto be moved first");
            break;
        }
        if (!ui_game_drop(n / 2, n & 1)) {
            ui_fail("Could not delete it");
            break;
        }
        armed = -1;
        if (now == S_ITEM) ui_again();
        else back();
        break;
    }
    case A_SONG:
        armed = -1;
        ui_item_song(n);
        break;
    case A_SHELF: ui_store_kind(n); break;
    case A_TICK: ui_picks_tick(n); ui_again(); break;
    case A_CLEAN: ui_clean_ask(n); go(S_CLEAN); break;
    case A_SWEEP:
        if (ui_clean_do(n)) back();
        else ui_again();
        break;
    case A_CORES:
        ui_cores_take();
        ui_again();
        break;
    case A_OTA_CHECK:
        foil_update_check();
        ui_again();
        break;
    case A_POWER: power_press(n); break;
    case A_OTA_GO:
        foil_update_start();
        ui_again();
        break;
    case A_QUIT:
        if (n) foil_play_drop();
        else foil_play_stop();
        foil_net_rest(false);
        wanted = ui_played_tool() ? S_APPS : S_HOME;
        break;
    case A_DASH: if (ui_wide()) ui_tab_act(n); break;
#ifdef FOIL_TABLET
    case A_BLUE: ui_pad_act(n); ui_again(); break;
#else
    case A_BLUE: ui_blue_act(n); ui_again(); break;
#endif
    case A_WIFI_SETUP: case A_WIFI_FORGET:
        if (foil_settings.wifi == FOIL_WIFI_NEVER) {
            foil_settings.wifi = FOIL_WIFI_SAVES;
            foil_settings_save();
        }
        /* It is chosen on the glass itself; the one it has stays until another is chosen. */
        ui_wifi_ask();
        break;
    case A_SPOT: ui_spot_pick(n); go(S_SPOT); break;
    case A_SPOT_USE:
        if (foil_settings.wifi == FOIL_WIFI_NEVER) {
            foil_settings.wifi = FOIL_WIFI_SAVES;
            foil_settings_save();
        }
        ui_spot_act(true);
        leaving = true;
        go(S_WIFI);
        break;
    case A_SPOT_DROP: ui_spot_act(false); leaving = true; go(foil_wifi_spots() && !ui_wide() ? S_SPOTS : S_WIFI); break;
    case A_PAIR:
        if (n) foil_hub_forget(); /* what the hub knows this device as is told only when it is paired anew */
        foil_hub_pair_begin();
        if (n) go(S_HUB);
        else ui_again();
        break;
    case A_HUB_ADDRESS: ui_hub_type(); break;
    case A_HUB_FORGET: foil_hub_forget(); ui_again(); break;
    case A_REFRESH: foil_store_refresh(); ui_again(); break;
    case A_SHOP:
        /* A press on another hour picks it; the lens, or the hour already picked, goes in. */
        if (ui_store_choose(n)) break;
        ui_shop_pick(n);
        go(S_SHOP);
        break;
    case A_FIND:
        if (n == 2) ui_store_find();
        else ui_shop_find(n);
        break;
    case A_PAGE: ui_shop_page(n); break;
    case A_CARRY: carry(n); break;
    case A_PUT: put_at = n; ui_again(); break;
    case A_ITEM: put_at = 0; ui_item_pick(n); go(S_ITEM); break;
    case A_KEY: ui_keys_key(n); break;
    case A_CANCEL: ui_upgrade_stop(); foil_store_cancel(); ui_again(); break;
    case A_UPGRADE: ui_upgrade(n); break;
    case A_RADIO:
        foil_settings.wifi = n;
        foil_settings_save();
        if (n != FOIL_WIFI_NEVER) foil_net_use(); /* shows at once that it works */
        ui_again();
        break;
    case A_CARD:
        /* A game that is being written or read holds the card. */
        if (foil_store_getting() < 0 && foil_carry_percent() < 0 && foil_play_state() == FOIL_PLAY_IDLE && port_card() != PORT_CARD_LOOKING) port_card_look();
        ui_again();
        break;
    case A_PLACE:
        foil_settings.place = n;
        foil_settings_save();
        if (now != S_PLACE) {
            ui_again();
            break;
        }
        back();
        if (!ui_item_get(place_for)) ui_fail(foil_hub_error()[0] ? foil_hub_error() : "Cannot get it right now");
        break;
    case A_GET:
#ifndef FOIL_TABLET /* which has the choice on the page itself */
        if (!foil_settings.place && port_card() == PORT_CARD_IN && !(foil_store_item(n) && foil_store_item(n)->newer)) {
            place_for = n;
            go(S_PLACE);
            break;
        }
#endif
        if (!ui_item_get(n)) ui_fail(foil_hub_error()[0] ? foil_hub_error() : "Cannot get it right now");
        else ui_again();
        break;
    case A_RING:
        group = n;
        go(S_GROUP);
        break;
    case A_THEME: foil_settings.theme = n ? (n - 1) % FOIL_THEMES : (foil_settings.theme + 1) % FOIL_THEMES; goto changed;
    case A_PAD:
        if (now == S_PLAY) {
            ui_play_next_view();
            break;
        }
        next_view();
        goto changed;
    case A_STAY: {
        static const int16_t STAYS[] = {20, 60, 120, 300};
        int i = 0;
        while (i < 4 && STAYS[i] <= foil_settings.stay) i++;
        foil_settings.stay = STAYS[i % 4];
        goto changed;
    }
    case A_NEWS: ui_news_open(); break;
    case A_TURN:
        if (!ui_wide()) {
            foil_settings.turn = (foil_settings.turn + n) & 3;
            goto changed;
        }
#ifdef FOIL_TABLET
        hold(n - 1);
#endif
        break;
    case A_CHARGE: foil_settings.charge = n ? n - 1 : (foil_settings.charge + 1) % FOIL_CHARGE_MODES; goto changed;
    case A_LANG: foil_settings.lang = n ? n - 1 : !foil_settings.lang; goto changed;
    case A_REST:
#ifdef FOIL_TABLET
        if (n == 3) {
            ui_app_show(&ui_app_weather);
            ui_app_key(0); /* the cities */
            break;
        }
        if (n) {
            *(n < 200 ? &foil_settings.dark : &foil_settings.off) = n % 100; /* 100 and so many minutes for the clock, 200 for the dark */
            goto changed;
        }
#endif
        /* Chosen by looking: the lock screens themselves, one after another. */
        choosing = true;
        lock_back = ui_wide() ? S_SET : S_GROUP;
        wanted = S_CLOCK;
        break;
    case A_FACE:
#ifdef FOIL_TABLET
        if (ui_wide()) {
            ui_tab_lock_key(n);
            break;
        }
#endif
        next_face(n);
        break;
    case A_MARK:
        if (n == 2) foil_settings.sky = !foil_settings.sky;
        else if (n) foil_settings.date = !foil_settings.date;
        else foil_settings.ampm = !foil_settings.ampm;
        foil_settings_save();
        ui_again();
        break;
    case A_LISTEN: ui_heard_do(n); break;
    case A_LOCK:
        if (ui_wide()) {
            unlock();
            break;
        }
        /* A touch only lights it up and shows which way it opens. */
        if (resting) {
            port_brightness(lit());
            rest_lit = true;
            rest_since = lv_tick_get();
        }
        ui_face_nudge();
        break;
    case A_PALETTE: foil_settings.palette = n; foil_gb_palette(n); goto changed;
    case A_BRIGHT:
        /* The lens: a step down, a step up, or (2) hand it back to the hour of day. The row
           on the tablet still walks through the levels. */
        if (n == 2) foil_settings.brightness = foil_settings.brightness ? 0 : lit();
        else if (n < 0 && !ui_wide() && foil_settings.brightness == 10) foil_settings.brightness = 0; /* automatic is the step under the last */
        else if (n) foil_settings.brightness = clamp(lit() / 10 * 10 + n * 10, 10, 100);
        else foil_settings.brightness = foil_settings.brightness >= 100 ? 0 : foil_settings.brightness + 25;
        port_brightness(lit());
        goto changed;
    case A_VOLUME:
        if (n) foil_settings.volume = clamp(foil_settings.volume / 10 * 10 + n * 10, 0, 100);
        else foil_settings.volume = foil_settings.volume >= 100 ? 0 : foil_settings.volume < 40 ? 40 : foil_settings.volume + 30;
        foil_chime(CHIME_LEVEL); /* how loud that is can only be heard */
        goto changed;
    case A_NOTICE: ui_app_show(n == 0 ? &ui_app_note : n == 1 ? &ui_app_todo : &ui_app_alarm); break;
    case A_EFFECTS:
        if (n) { /* 1 is none, and one more for each of them */
            foil_settings.effects = n > 1;
            if (n > 1) foil_settings.tone = n - 2;
            foil_chime(CHIME_ADD);
            goto changed;
        }
        if (foil_settings.effects) foil_chime(CHIME_OFF);
        foil_settings.effects = !foil_settings.effects;
        if (foil_settings.effects) foil_chime(CHIME_ON);
        goto changed;
    changed:
        foil_settings_save();
        ui_again();
        break;
    }
}

/* The tablet is lit from behind, so a dark clock would save nothing: there the light goes out, and a touch
 * leads back to what was on the glass. */
static bool has_lock(void) { return foil_settings.rest_clock && !ui_wide(); }

/* The screen goes dark over an empty picture, so nothing old shows for a moment when it
 * comes back, and the touch that woke it does not press whatever is under the finger. */
static void quiet_path(char *out, size_t size) { snprintf(out, size, "%s/config/quiet", port_data_dir()); }

bool foil_asleep_tick(void)
{
    static bool refused;
    foil_update_t u;
    foil_update_state(&u);
    if (u.progress >= 0 || foil_store_getting() >= 0) return true; /* what is on its way comes whole */
    /* A game that stands still is not thrown out for it: that one waits until it is left. */
    if (!u.staged || refused || foil_play_state() != FOIL_PLAY_IDLE) return false;
#ifdef FOIL_TABLET
    /* Nor a song: it goes on with the light out. */
    foil_music_now_t song;
    foil_music_now(&song);
    if (song.playing) return false;
    foil_radio_now_t radio;
    foil_radio_now(&radio);
    if (radio.playing) return false;
#endif
    char path[200];
    quiet_path(path, sizeof path);
    foil_write_file(path, "1", 1);
    if (foil_update_go()) return true;
    remove(path);
    refused = true;
    return false;
}

static void nap(void)
{
    quiet = false;
    screen_t back = now;
    if (ui_wide() && now == S_CLOCK && lock_back != S_NONE) back = lock_back; /* the clock only stood before it */
    if (foil_play_state() == FOIL_PLAY_RUNNING) {
        foil_play_pause();
        back = S_PAUSE;
    }
    /* Waking comes up on the lock screen, and a touch there goes on to where one was. */
    if (has_lock()) {
        if (back != S_CLOCK) lock_back = back;
        chosen();
        back = S_CLOCK;
    } else if (back == S_CLOCK && resting) {
        back = S_MENU;
    }
    if (ui_wide()) resting = false; /* or it would light up once more on its way out */
    build(S_NONE);
    ui_apps_tick(false); /* whatever only runs under the eye stops before the chip does */
    lv_refr_now(NULL);
    port_wake_at(ui_apps_due());
    /* The radio goes off with the glass: port_sleep lets it finish what it is at first. */
    if (foil_wifi_state() == FOIL_WIFI_SETUP) foil_wifi_setup_end();
    /* On a cable the network stays, for the song that plays and for what is being fetched. */
    const bool rested = ui_wide() || foil_net_rest(true);
    foil_play_keep();
    foil_chime_hush();
    if (!ui_wide()) foil_radio_quiet(), foil_music_quiet(); /* the chip stops, and what is heard with it */
    port_sleep();
    if (!ui_wide()) foil_net_rest(rested);
    rest_lit = true;
    rest_since = lv_tick_get();
    port_brightness(lit());
    build(back);
    lv_refr_now(NULL);
    for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) lv_indev_wait_release(in);
    lv_display_trigger_activity(NULL);
    wanted = now;
}

void ui_sleep(void) { nap(); }

/* Where each screen was come from, so that going back retraces the way in. */

static void remember(screen_t from, screen_t to)
{
    /* A look at the menu and back again leaves the way in as it was. */
    if (peeking) {
        peeking = false;
        return;
    }
    if (from == S_MENU) {
        depth = 0;
        under = S_NONE;
    }
    /* A screen stands once on the way: coming to it again, from a game, a message or the keys, goes back to it. */
    int met = 0;
    while (met < depth && trail[met] != to) met++;
    if (backing) {
        if (depth) depth--;
    } else if (to == (ui_wide() ? S_MENU : S_HOME)) {
        depth = 0;
    } else if (met < depth) {
        depth = met;
    } else if (from != S_NONE && from != S_CLOCK && from != S_PLAY && from != S_PAUSE && from != S_MESSAGE && from != to) {
        if (depth == 8) memmove(trail, trail + 1, sizeof trail[0] * (size_t) --depth);
        trail[depth++] = from;
    }
    backing = false;
}

static screen_t behind(screen_t s)
{
    /* A step back leads to what was seen last, from every place alike. */
    if (ui_wide() && ui.top && s == now) return depth ? trail[depth - 1] : S_MENU;
    if (depth && s != S_HOME && s != S_PLAY && s != S_PAUSE && s != S_CLOCK) return trail[depth - 1];
    switch (s) {
    case S_HOME: return S_MENU;
    case S_STORE: case S_SAVES: case S_SET: return S_MENU;
    case S_SLOW: return S_VERSION;
    case S_STORAGE: case S_WIFI: case S_HUB: case S_BLUE: case S_VERSION: case S_TOUCH: case S_GROUP: return S_SET;
    case S_PICKS: case S_CLEAN: return S_STORAGE;
    case S_SPOTS: return S_WIFI;
    case S_SPOT: return ui_wide() ? S_WIFI : S_SPOTS; /* the tablet has them on the one page */
    case S_DETAIL: return shown_tool ? S_APPS : S_HOME;
    case S_APP: return S_APPS;
    case S_SHOP: return S_STORE;
    case S_KEYS: return keys_from;
    case S_ITEM: return S_SHOP;
    /* The hub, with the clock in its middle, is where everything starts and ends. */
    default: return S_MENU;
    }
}

void foil_ui_key(foil_key_t key, bool long_press)
{
    /* A long press of the home key is kept for talking to the assistant. */
    if (key == FOIL_KEY_HOME && long_press) return;
    if (key == FOIL_KEY_POWER && long_press) {
        foil_play_stop();
        foil_settings_save();
        port_power_off();
        return;
    }
    if (key == FOIL_KEY_POWER) {
        /* One press and the glass is out. The lock screen is what it wakes to. */
        return nap();
    }
    lv_display_trigger_activity(NULL);
    if (ui_news_shut()) return;
    if (key == FOIL_KEY_BACK && now != S_PLAY && now != S_PAUSE) {
        if (now == S_MENU || now == S_CLOCK) key = FOIL_KEY_HOME; /* nothing lies further out than these */
        else return foil_chime(CHIME_BACK), back();
    }
    if (now == S_PLAY) {
        foil_play_pause();
        wanted = S_PAUSE;
    } else if (now == S_PAUSE) {
        /* In a game the key's menu is the pause screen, and the same key goes back in. */
        foil_play_layout_t l;
        ui_play_layout(foil_play_engine(), &l);
        foil_play_continue(&l);
        hush();
        wanted = S_PLAY;
    } else if (now == S_MENU) {
        if (under != S_NONE) {
            peeking = leaving = true;
            go(under);
            under = S_NONE;
        } else if (!ui_wide()) {
            go(S_CLOCK);
        }
    } else {
        unlocked();
        stop_setup();
        peeking = now != S_CLOCK && now != S_MESSAGE && now != S_TOUCH;
        under = peeking ? now : S_NONE;
        go(S_MENU);
    }
}

/* A clock opened by hand on a device that hangs on its cable stays, dimmed. Everything else goes dark at once.
 * The tablet, which stands on a table, always shows it when it is left alone; a touch leads back. */
static void rest(void)
{
    if (ui_wide() && now != S_CLOCK) lock_back = now == S_NONE ? S_MENU : now;
    resting = true;
    build(S_CLOCK);
    wanted = now;
    rest_since = lv_tick_get();
    rest_lit = false;
    port_brightness(ui_wide() ? LV_CLAMP(REST_BRIGHTNESS, lit() / 2, 30) : REST_BRIGHTNESS);
}

#ifdef FOIL_TABLET
/* Left alone the tablet shows the time for as long as it has a cable, and goes dark only when it lives on a battery. */
static void rest_wide(uint32_t after_ms)
{
    static uint32_t looked;
    const uint32_t still = lv_display_get_inactive_time(NULL);
    if (foil_settings.off && still > (uint32_t) foil_settings.off * 60000) return nap();
    if (!resting) {
        if (after_ms && still > after_ms) rest();
        return;
    }
    if (port_pad_held()) {
        lv_display_trigger_activity(NULL);
        return unlock();
    }
    bool charging = false;
    if (after_ms && still > 2 * after_ms && port_battery(&charging) >= 0 && !charging) return nap();
    if (lv_tick_elaps(looked) < 1000) return;
    looked = lv_tick_get();
    foil_asleep_tick(); /* a new version is put in while nobody looks */
}
#endif

/* When the game under the screen that was just drawn may begin. */
static bool play_due;
static uint32_t play_at;

void foil_ui_rescan(void)
{
    char at[2][sizeof foil_games[0].file] = {"", ""};
    if (picked < foil_game_count) snprintf(at[0], sizeof at[0], "%s", foil_games[picked].file);
    if (shown < foil_game_count) snprintf(at[1], sizeof at[1], "%s", foil_games[shown].file);
    const int before = foil_game_count, plays = foil_plays();
    foil_library_scan();
    if (foil_game_count > before) {
        const bool apps = foil_plays() <= plays; /* and no game among them */
        char many[48];
        snprintf(many, sizeof many, ui_word("%d new"), foil_game_count - before);
        ui_notice(apps ? &foil_icon_grid : &foil_icon_games, apps ? "App added" : "Game added", many, ACT(A_GO, apps ? S_APPS : S_HOME), CHIME_DONE, false);
    }
    picked = shown = 0;
    bool there = false;
    for (int i = 0; i < foil_game_count; i++) {
        if (!strcmp(foil_games[i].file, at[0])) picked = i;
        if (!strcmp(foil_games[i].file, at[1])) shown = i, there = true;
    }
    armed = -1;
    if (now == S_DETAIL && !there) wanted = shown_tool ? S_APPS : S_HOME;
    else if (now == S_HOME || now == S_DETAIL || now == S_STORAGE || now == S_SAVES || now == S_PICKS) ui_again();
}

/* An app that was moved is where it went, and the list says so. */
static void carry_tick(void)
{
    const foil_carry_end_t end = foil_carry_end();
    if (end == FOIL_CARRY_NONE) return;
    foil_ui_rescan();
    if (end == FOIL_CARRY_FAILED) ui_fail("The app could not be moved.\nIt is where it was");
    else ui_again();
}

/* A card came, went or could not be read. */
static void card_tick(void)
{
    static port_card_t seen = PORT_CARD_NO_SLOT;
    char at[2][sizeof foil_games[0].file] = {"", ""};
    const port_card_t slot = port_card();
    if (slot == seen) return;
    const bool came = slot == PORT_CARD_IN, went = seen == PORT_CARD_IN;
    seen = slot;
    if (came || went) {
        const bool lost = went && foil_play_state() != FOIL_PLAY_IDLE && shown < foil_game_count && foil_games[shown].card;
        if (picked < foil_game_count) snprintf(at[0], sizeof at[0], "%s", foil_games[picked].file);
        if (shown < foil_game_count) snprintf(at[1], sizeof at[1], "%s", foil_games[shown].file);
        if (lost) {
            foil_play_stop(); /* its save is inside the device */
            foil_net_rest(false);
        }
        if (came) foil_games_halves(true);
        foil_library_scan();
        picked = shown = 0;
        for (int i = 0; i < foil_game_count; i++) {
            if (!strcmp(foil_games[i].file, at[0])) picked = i;
            if (!strcmp(foil_games[i].file, at[1])) shown = i;
        }
        armed = -1;
        if (lost || (went && now == S_DETAIL)) {
            ui_fail("The SD card was removed");
            return;
        }
    }
    if (now == S_HOME || now == S_STORAGE || now == S_SET || now == S_SAVES || now == S_PICKS) ui_again();
}

/* Drawing a screen anew takes the key from under the finger, and the press with it: it waits
 * for the finger to go, though not for long. A turn of the rim is meant to be seen as it is made. */
#define FINGER_MS 800
static bool finger_first(void)
{
    static uint32_t since;
    static bool waiting;
    bool down = false;
    for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) down |= lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED;
    if (arrange.at_once) return arrange.at_once = waiting = false;
    if (!anew || !down || dial.turning || now == S_PLAY || now == S_TOUCH || frozen.on) return waiting = false;
    if (!waiting) since = lv_tick_get();
    waiting = true;
    return lv_tick_elaps(since) < FINGER_MS;
}

void foil_ui_tick(void)
{
    if (!ui_wide()) ui_push_tick();
    card_tick();
    carry_tick();
    if (needs_network(now)) foil_net_use();
    if (now == S_PLAY && foil_play_state() == FOIL_PLAY_FAILED) {
        foil_net_rest(false);
        ui_fail(foil_engine_error());
    }
    if (hushed && wanted != S_PLAY && now != S_PLAY && now != S_PAUSE && now != S_CLOCK && now != S_NONE) {
        hushed = false;
        foil_net_rest(false);
    }
    /* A game draws straight onto the glass, so it may only run under its own screen. */
    if (now != S_PLAY && wanted != S_PLAY && foil_play_state() == FOIL_PLAY_RUNNING) {
        foil_play_pause();
        if (ui.root) lv_obj_invalidate(ui.root);
    }
    if (wanted != now || (anew && !finger_first())) {
        int scroll = 0;
        if (wanted == now) now = S_NONE;
        anew = false;
        /* A setting that redraws its own list keeps the list where it was. */
        if (now == S_NONE && ui.root && lv_obj_get_child_count(ui.root) > 0) scroll = lv_obj_get_scroll_y(lv_obj_get_child(ui.root, 0));
        if (now != S_NONE) remember(now, wanted);
        if (wanted == S_KEYS && now != S_KEYS && now != S_NONE) keys_from = now;
        /* From another screen the handheld comes together first and then its picture lights up.
         * Only drawn anew, as for another view, it goes on at once. */
        const bool arrives = ui_wide() && now != S_NONE;
        ui_play_arrive(arrives);
        build(wanted);
        wanted = now;
        play_due = now == S_PLAY;
        if (play_due) {
            lv_refr_now(NULL);
            play_at = lv_tick_get() + (arrives ? UI_PLAY_ARRIVES : 0);
        }
        if (scroll && lv_obj_get_child_count(ui.root) > 0) lv_obj_scroll_to_y(lv_obj_get_child(ui.root, 0), scroll, LV_ANIM_OFF);
    }
    if (clock_label && ui_time().tm_min != clock_minute) ui_again();
    if (now == S_CLOCK) ui_face_tick();
    static uint32_t charge_at;
    if (!ui_wide() && (now == S_HOME || now == S_CLOCK) && lv_tick_elaps(charge_at) > 1000) {
        charge_at = lv_tick_get();
        if (ui_battery_stale()) ui_again();
    }
    static uint32_t cable_at;
    static int cable = -1;
    if (lv_tick_elaps(cable_at) > 700) {
        cable_at = lv_tick_get();
        const int in = port_external_power();
        if (cable == 0 && in) foil_chime(CHIME_PLUG);
        cable = in;
    }
    if (ui_game_stale()) ui_again();
    if (power_asked && lv_tick_elaps(power_at) > POWER_WAITS_MS) power_asked = 0, ui_again();
    if (ui_wide()) {
#ifdef FOIL_TABLET
        ui_hand_tick(now);
        ui_pad_tick(now);
#endif
        ui_tab_tick(now);
    }
    else if (now == S_MENU) hub_update();
    if (now == S_VERSION || now == S_SET) {
        foil_update_t u;
        foil_update_state(&u);
        /* A version that came by the cable: what was kept before it does not tell of it, so the hub is asked, once. */
        static bool told;
        if (!told && foil_hub_state() == FOIL_HUB_READY && !u.checking && u.progress < 0) {
            told = true;
            if (!ui_news_has(FOIL_VERSION)) foil_update_check();
        }
        if (!ui_wide() && u.progress >= 0 && ver_progress >= 0 && (now == S_SET || u.broken == ver_broken)) {
            if (u.progress != ver_progress) {
                ver_progress = u.progress;
                lv_label_set_text_fmt(ver_words, "%d%%", u.progress);
                ui_rim_set(ver_rim, u.progress);
            }
        } else if (u.checking != ver_checking || u.progress != ver_progress || (!ui_wide() && u.broken != ver_broken)) ui_again();
    }
    /* The mark on the way to the settings comes as soon as it is known, but not while something is written. */
    static bool newer;
    if (ui_wide() && ui.page_x + (now == S_MENU) && now != S_KEYS && newer != ui_newer()) newer = !newer, ui_again();
    update_tick();
    format_tick();
    if (now == S_PLAY || now == S_CLOCK || now == S_NONE || frozen.on || foil_store_getting() < 0) {
        ui_rim_busy(false, -1);
    } else {
        ui_rim_busy(true, foil_store_progress());
    }
    if (play_due && (int32_t) (lv_tick_get() - play_at) >= 0) {
        play_due = false;
        if (now == S_PLAY) foil_play_show();
    }
    if (now == S_PLAY) ui_play_tick();
    ui_apps_tick(now == S_APP);
    dial_tick();
    ui_net_tick();
    ui_send_tick();
    if (!ui_wide()) ui_art_tick(); /* the tablet's pages do it in their own turn */
    charge_tick();
    ui_notice_tick();
    if (now == S_PLAY || frozen.on) return;
    if (ui_net_busy() || (ui_wide() && now == S_TOUCH)) lv_display_trigger_activity(NULL);
    const bool plugged = port_external_power();
    /* Opened by hand it leads home; the lock screen leads back to where one was. */
    const bool desk = now == S_CLOCK && !choosing && lock_back == S_NONE;
    const bool locked = now == S_CLOCK && !choosing && !desk;
    uint32_t after_ms = ui_wide() ? (uint32_t) foil_settings.dark * 60000 : locked ? (uint32_t) foil_settings.stay * 1000 : plugged ? REST_AFTER_MS : REST_AFTER_BAT_MS;
    if (!ui_wide() && !locked && after_ms < (uint32_t) foil_settings.stay * 1000) after_ms = (uint32_t) foil_settings.stay * 1000;
    if (after_ms && after_ms < REST_READING_MS && ui_news_is_open()) after_ms = REST_READING_MS;
    foil_radio_now_t radio;
    foil_radio_now(&radio);
    /* While a song or the radio plays the chip stays up and only the glass goes dark. */
    static bool unlit;
    if (radio.playing || ui_disc_plays()) ui_heard_music = !radio.playing;
    if (!ui_wide() && (ui_disc_plays() || radio.playing)) {
        const bool late = after_ms && lv_display_get_inactive_time(NULL) > after_ms;
        if (late && !unlit) port_brightness(0);
        if (!late && unlit) {
            port_brightness(lit());
            for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) lv_indev_wait_release(in);
        }
        ui_dark = unlit = late;
        return;
    }
    if (unlit) ui_dark = unlit = false, lv_display_get_inactive_time(NULL) > after_ms ? (void) 0 : port_brightness(lit());
#ifdef FOIL_TABLET
    if (ui_wide()) return rest_wide(after_ms);
#endif
    if (resting) {
        if (!plugged) return nap();
        if (rest_lit && lv_tick_elaps(rest_since) > (uint32_t) foil_settings.stay * 1000) {
            port_brightness(REST_BRIGHTNESS);
            rest_lit = false;
        }
    } else if (after_ms && lv_display_get_inactive_time(NULL) > after_ms) {
        nap();
    }
}

const char *foil_ui_screen(void) { return SCREEN_NAMES[now]; }
int foil_ui_picked(void) { return picked; }

/* The new version is started once nothing is played, after the words that say so have been seen;
 * and a version that has run for a while says that it works. */
#define SETTLE_MS 8000
#define FAREWELL_MS 2500
#define PASSING_MS 3000
/* The page that says so has to stand on the glass first; from then on nothing else is drawn until it is over. */
void ui_card_empty(void)
{
    formatting = "Formatting";
    snprintf(message, sizeof message, "%s", ui_word("Leave the card in.\nIt starts again by itself."));
    wanted = S_MESSAGE;
}
static void format_tick(void)
{
    static uint32_t since;
    if (!formatting || now != S_MESSAGE) return;
    if (!since) since = lv_tick_get() | 1;
    if (lv_tick_elaps(since) < 700) return;
    since = 0;
    lv_refr_now(NULL);
    port_card_format(); /* comes back only when it did not work */
    formatting = NULL;
    ui_fail("The card could not\nbe formatted");
    ui_again();
}

static void update_tick(void)
{
    static bool settled;
    static screen_t passing_to;
    static uint32_t leaving;
    if (quiet && lv_tick_get() > 1000 && lv_display_get_inactive_time(NULL) < 300) {
        quiet = false; /* somebody is there after all */
        port_brightness(lit());
    }
    if (!settled && lv_tick_get() > SETTLE_MS) {
        settled = true;
        const char *words = foil_update_settle();
        if (quiet && ui_wide()) quiet = false, rest();
        else if (quiet) nap(); /* what became of it is said to the one who wakes it */
        if (words && !strcmp(words, "The update is in") && ui_news_any()) ui_notice(&foil_icon_check, "The update is in", ui_word("See what's new"), ACT(A_NEWS, 0), CHIME_DONE, false);
        else if (words && now != S_PLAY) {
            snprintf(message, sizeof message, "%s", ui_word(words));
            if (!strcmp(words, "The update is in")) {
                passing_until = (lv_tick_get() + PASSING_MS) | 1;
                passing_to = now == S_MESSAGE ? S_MENU : now;
            }
            wanted = S_MESSAGE;
        }
    }
    if (passing_until && (int32_t) (lv_tick_get() - passing_until) >= 0) {
        if (now == S_MESSAGE) wanted = passing_to;
        passing_until = 0;
    }
    foil_update_t u;
    foil_update_state(&u);
    if (!u.staged || now == S_PLAY || now == S_PAUSE) return;
    if (!leaving) {
        leaving = lv_tick_get() | 1;
        snprintf(message, sizeof message, "%s", ui_word("It starts again by itself\nin about a minute.\nKeep it switched on"));
        installing = true;
        wanted = S_MESSAGE;
        lv_display_trigger_activity(NULL);
    } else if (lv_tick_elaps(leaving) > FAREWELL_MS && leaving != UINT32_MAX) {
        leaving = UINT32_MAX;
        /* The glass keeps this picture, dimmed, while the updater works. */
        lv_refr_now(NULL);
        port_brightness(30);
        foil_play_keep();
        if (!foil_update_go()) {
            installing = false;
            port_brightness(lit());
            snprintf(message, sizeof message, "%s", ui_word("The installation\ndid not start"));
            ui_again();
        }
    }
}

/* How far a finger travels, on the 466 stage, before it counts as a swipe. */
#define SWIPE_DISTANCE 56
#define TAP_SLACK 22

/* Posters of games on the device are kept; of the rest, the newest that fit in this much. */
#define ART_KEEP (512 * 1024)

void foil_ui_start(void)
{
    measure();
    ui.wide = lv_display_get_horizontal_resolution(NULL) * 10 >= lv_display_get_vertical_resolution(NULL) * 13;
    ui.square = !ui.wide && lv_display_get_horizontal_resolution(NULL) == lv_display_get_vertical_resolution(NULL) && lv_display_get_horizontal_resolution(NULL) != BASE;
    foil_app_has_corners(ui.wide);
    foil_gb_palette(foil_settings.palette);
    setenv("TZ", "KST-9", 1);
    tzset();
    /* A touch chip reports less often than the screen asks, and a reading that repeats
     * the last one must not cancel a swipe halfway. Distance alone decides. */
    for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) {
        /* The glass is small and dense: a finger that only rolls a little is still a press, not a drag. */
        lv_indev_set_scroll_limit(in, (uint8_t) P(TAP_SLACK));
        lv_indev_add_event_cb(in, on_came, LV_EVENT_PRESSED, NULL);
        lv_indev_set_gesture_min_velocity(in, 0);
        lv_indev_set_gesture_min_distance(in, (uint8_t) P(SWIPE_DISTANCE));
    }
    ui_kit_start();
    lv_display_add_event_cb(lv_display_get_default(), on_picture, LV_EVENT_RENDER_START, NULL);
    lv_display_add_event_cb(lv_display_get_default(), on_picture, LV_EVENT_RENDER_READY, NULL);
    /* Before anything is read, the arrangement of the tablet's home among it. */
    const int mended = foil_clean_mend();
    if (mended) printf("MENDED %d\n", mended);
    if (ui_wide()) {
        ui_tab_start();
        foil_art_cut_budget(2560 * 1024);
    }
    foil_settings_load();
    foil_library_scan();
    foil_art_trim(ART_KEEP, foil_art_of_game);
    foil_net_start();
    char dark[200];
    quiet_path(dark, sizeof dark);
    quiet = remove(dark) == 0;
    port_brightness(quiet ? 0 : lit());
    for (int i = 0; i < foil_game_count; i++) {
        if (strcmp(foil_games[i].file, foil_settings.last) == 0) picked = i;
    }
    wanted = S_MENU;
    build(S_MENU);
    char how[100];
    if (port_fell(how, sizeof how)) {
        snprintf(message, sizeof message, "%s\n%s", ui_word("It went down by itself"), how);
        wanted = S_MESSAGE;
    }
#if defined(FOIL_TABLET) && FOIL_TABLET == 2
    /* Until the glass has been fitted a press may land anywhere, so that comes before everything else. */
    if (ui_touch_unfitted()) {
        ui_touch_begin();
        wanted = S_TOUCH;
    }
#endif
}
