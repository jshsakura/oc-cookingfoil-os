/*
 * What every screen is built from. The look is CookingFoil's: warm paper, white cards,
 * ink text, and one butter ring that marks what is in focus and fills the rim while
 * something is on its way. Sizes follow one short scale so screens agree with each other.
 *
 * Positions are written for the 466-pixel round screen and scaled to a square stage in
 * the middle of whatever display the board has, so a wide tablet reuses every screen.
 */
#pragma once

#include <time.h>
#include <stdint.h>

#include "app.h"
#include "hub.h"
#include "lvgl.h"
#include "port.h"

#define BASE 466
/* What marks the thing in focus. It is butter in the plain theme, and every other theme has a tone of its own for
   it; ink is always readable on it. */
extern uint32_t ui_accent, ui_accent_down;
#define BUTTER ui_accent
#define BUTTER_DOWN ui_accent_down
#define GOLD 0xffc23d /* stars and the sun, which are this colour in every theme */
#define INK 0x16161a
#define NIGHT 0x000000
#define ALERT 0xd9534f
#define COMING 0x43c46f /* the battery while it charges */
#define LOW 0xff7a1a /* the battery from 30 percent down; ALERT from 15 */
/* Corners come from this scale only. */
#define R_TILE 10
#define R_SMALL 12
#define R_MID 16
#define R_LARGE 24
#define R_CARD 28
#define R_PILL 1000
/* A key: a pill on the round glass, a square with soft corners on the wide one. */
#define KEY_ROUND (ui_wide() ? 12 : R_PILL)
#define WIDE_KEY_ROUND 14 /* KEY_ROUND in rust/tablet/src/lv.rs */

typedef struct {
    uint32_t paper, card, ink, quiet, line, pill, pill_text, good;
} theme_t;
/* On the wide screen what is not a list of cards lies on one large card. From there to the end of the page the
   colours are those of things on a card; ui_page_theme() still gives the page's own. */
void ui_page_card(void);
void ui_on_card(void); /* the colours alone, for a page that has laid its own cards */
int ui_list_width(void); /* of a list on the wide screen */
/* Is it one of the places the dock leads to, and not something further in? There a press on its key asks for A_UP. */
bool ui_at_place(void);
bool ui_newer(void); /* the hub has a newer version than this one */
bool ui_chat_inside(void);
bool ui_app_loose(void); /* the app that is shown is not one of the ring's */
const theme_t *ui_page_theme(void);
/* The key ui_rim_tab() put in the head of the page on the wide screen, or NULL. */
lv_obj_t *ui_wide_key(void);
void ui_wide_head_till(const lv_obj_t *key); /* its words end before this key; NULL before a page is drawn */

/* Two themes that change more than colours. */
enum { THEME_RADAR = 6, THEME_CAT };

typedef enum {
    S_NONE, S_HOME, S_MENU, S_STORE, S_DETAIL, S_PLAY, S_PAUSE, S_SAVES, S_SET, S_MESSAGE, S_CLOCK, S_STORAGE,
    S_WIFI, S_HUB, S_TOUCH, S_APPS, S_APP, S_SHOP, S_KEYS, S_ITEM, S_PICKS, S_CLEAN, S_BLUE, S_VERSION, S_PLACE,
    S_SPOTS, S_SPOT, S_GROUP, S_SEND, S_SLOW,
} screen_t;
enum { SCREENS = S_SLOW + 1 }; /* how many there are: goes by the last one */

/* What a press asks for, packed with a number into the pointer LVGL hands back. */
enum {
    A_GO, A_PICK, A_DETAIL, A_PLAY, A_DELETE, A_THEME, A_PAD, A_BRIGHT, A_VOLUME, A_QUIT, A_REST, A_LANG, A_RING, A_WIFI_SETUP,
    A_WIFI_FORGET, A_PAIR, A_HUB_FORGET, A_HUB_ADDRESS, A_GET, A_CANCEL, A_REFRESH, A_TRIM, A_BACK, A_APP, A_TOOL, A_SHOP, A_FIND, A_KEY, A_PAGE, A_SHOW, A_ITEM, A_ERASE, A_SHELF, A_PALETTE, A_LOCK, A_FACE, A_CLOCK, A_MARK,
    A_TICK, A_CLEAN, A_SWEEP, A_BLUE, A_OTA_CHECK, A_OTA_GO, A_PLACE, A_CARD, A_RADIO, A_DASH, A_UP, A_TURN,
    A_SPOT, A_SPOT_USE, A_SPOT_DROP, A_EFFECTS, A_NOTICE, A_CHARGE, A_CORES, A_SONG, A_ARRANGE,
    A_OWN, /* the picture of the own lock screen: 0 the next one, 1 the page that takes them from a phone, 2 it goes */
    A_NEWS, A_STAY,
    A_HOUSE, /* Home Assistant is connected, or let go */
    A_LISTEN, /* the radio or the song is played or stopped from the lock screen */
    A_CARRY, /* an app of the library to the card, or back */
    A_PUT, /* where the one in the store goes: 1 inside, 2 on the card */
    A_UPGRADE, /* an app of the library to the newest there is, or UI_ALL_APPS */
    A_POWER, /* 1 starts the device again, 2 turns it off: at the second press */
};
enum { UI_ALL_APPS = 9999 };
/* The place of the app of the store that is looked at: 1 inside, 2 on the card. */
int ui_item_place(void);
#define ACT(a, n) ((void *) (intptr_t) ((a) + (n) * 256))

typedef struct {
    const theme_t *T;
    int stage, x, y; /* the square all screens are drawn in */
    bool wide, square;
    /* The tablet (rust/tablet): the page above the menu, and whether the screen is one of the menu's. */
    int page_x, page_w, page_h; /* page_x: where it begins on the glass. What is put on `root` counts from there */
    bool top;
    lv_obj_t *root;
} ui_t;
extern ui_t ui;

static inline int P(int v) { return (v * ui.stage + BASE / 2) / BASE; }
static inline lv_color_t C(uint32_t rgb) { return lv_color_hex(rgb); }

LV_FONT_DECLARE(foil_text_20);
extern lv_font_t foil_bold_25; /* drawn from the typeface itself: ui_kit_start() */
LV_FONT_DECLARE(foil_digits_46);
LV_FONT_DECLARE(foil_word_28);
LV_FONT_DECLARE(foil_word_20);
LV_IMAGE_DECLARE(foil_mark);
LV_IMAGE_DECLARE(foil_icon_home);
LV_IMAGE_DECLARE(foil_icon_games);
LV_IMAGE_DECLARE(foil_icon_media);
LV_IMAGE_DECLARE(foil_icon_music);
LV_IMAGE_DECLARE(foil_icon_large);
LV_IMAGE_DECLARE(foil_icon_move);
LV_IMAGE_DECLARE(foil_icon_size);
LV_IMAGE_DECLARE(foil_icon_apps);
LV_IMAGE_DECLARE(foil_icon_search);
LV_IMAGE_DECLARE(foil_icon_calc);
LV_IMAGE_DECLARE(foil_icon_watch);
LV_IMAGE_DECLARE(foil_icon_timer);
LV_IMAGE_DECLARE(foil_icon_tomato);
LV_IMAGE_DECLARE(foil_icon_count);
LV_IMAGE_DECLARE(foil_icon_light);
LV_IMAGE_DECLARE(foil_icon_term);
LV_IMAGE_DECLARE(foil_icon_talk);
LV_IMAGE_DECLARE(foil_icon_chat);
LV_IMAGE_DECLARE(foil_icon_mic);
LV_IMAGE_DECLARE(foil_icon_keys);
lv_obj_t *ui_rim_tab(bool left, const lv_image_dsc_t *icon, void *action);
void ui_rim_busy(bool on, int percent);
LV_IMAGE_DECLARE(foil_icon_grid);
LV_IMAGE_DECLARE(foil_icon_save);
LV_IMAGE_DECLARE(foil_icon_slide);
LV_IMAGE_DECLARE(foil_icon_back);
LV_IMAGE_DECLARE(foil_icon_next);
LV_IMAGE_DECLARE(foil_icon_check);
LV_IMAGE_DECLARE(foil_icon_down);
LV_IMAGE_DECLARE(foil_icon_wifi);
LV_IMAGE_DECLARE(foil_icon_cut);
LV_IMAGE_DECLARE(foil_icon_signal);
LV_IMAGE_DECLARE(foil_icon_bolt);
LV_IMAGE_DECLARE(foil_icon_power);
LV_IMAGE_DECLARE(foil_icon_up);
LV_IMAGE_DECLARE(foil_icon_low);
LV_IMAGE_DECLARE(foil_icon_store);
LV_IMAGE_DECLARE(foil_icon_net);
LV_IMAGE_DECLARE(foil_icon_paint);
LV_IMAGE_DECLARE(foil_icon_sun);
LV_IMAGE_DECLARE(foil_icon_clock);
LV_IMAGE_DECLARE(foil_icon_pad);
LV_IMAGE_DECLARE(foil_icon_sound);
LV_IMAGE_DECLARE(foil_icon_link);
LV_IMAGE_DECLARE(foil_icon_box);
LV_IMAGE_DECLARE(foil_icon_aim);
LV_IMAGE_DECLARE(foil_icon_spin);
LV_IMAGE_DECLARE(foil_icon_info);
LV_IMAGE_DECLARE(foil_icon_blue);
LV_IMAGE_DECLARE(foil_icon_play);
LV_IMAGE_DECLARE(foil_icon_trash);
LV_IMAGE_DECLARE(foil_icon_leave);
LV_IMAGE_DECLARE(foil_icon_phone);
LV_IMAGE_DECLARE(foil_icon_again);
LV_IMAGE_DECLARE(foil_icon_stop);
LV_IMAGE_DECLARE(foil_icon_tap);
LV_IMAGE_DECLARE(foil_icon_bars);
LV_IMAGE_DECLARE(foil_icon_ring); /* the menu, whose five buttons stand round the clock */
LV_IMAGE_DECLARE(foil_icon_begin);
LV_IMAGE_DECLARE(foil_icon_pick);
LV_IMAGE_DECLARE(foil_icon_view);
LV_IMAGE_DECLARE(foil_icon_globe);
LV_IMAGE_DECLARE(foil_icon_weave);
LV_IMAGE_DECLARE(foil_spot_home);
LV_IMAGE_DECLARE(foil_spot_chat);
LV_IMAGE_DECLARE(foil_tail_left);
LV_IMAGE_DECLARE(foil_tail_right);
LV_IMAGE_DECLARE(foil_spot_grid);
LV_IMAGE_DECLARE(foil_spot_games);
LV_IMAGE_DECLARE(foil_spot_media);
LV_IMAGE_DECLARE(foil_spot_music);
LV_IMAGE_DECLARE(foil_spot_slide);
LV_IMAGE_DECLARE(foil_spot_apps);
LV_IMAGE_DECLARE(foil_spot_timer);
LV_IMAGE_DECLARE(foil_spot_tomato);
LV_IMAGE_DECLARE(foil_spot_count);
LV_IMAGE_DECLARE(foil_spot_watch);
LV_IMAGE_DECLARE(foil_spot_light);
LV_IMAGE_DECLARE(foil_spot_term);
LV_IMAGE_DECLARE(foil_spot_calc);
LV_IMAGE_DECLARE(foil_icon_cat_chat);
LV_IMAGE_DECLARE(foil_spot_cat_chat);
LV_IMAGE_DECLARE(foil_icon_cat_grid);
LV_IMAGE_DECLARE(foil_spot_cat_grid);
LV_IMAGE_DECLARE(foil_icon_cat_games);
LV_IMAGE_DECLARE(foil_spot_cat_games);
LV_IMAGE_DECLARE(foil_icon_cat_slide);
LV_IMAGE_DECLARE(foil_spot_cat_slide);
LV_IMAGE_DECLARE(foil_icon_cat_apps);
LV_IMAGE_DECLARE(foil_spot_cat_apps);
LV_IMAGE_DECLARE(foil_icon_radar_chat);
LV_IMAGE_DECLARE(foil_spot_radar_chat);
LV_IMAGE_DECLARE(foil_icon_radar_grid);
LV_IMAGE_DECLARE(foil_spot_radar_grid);
LV_IMAGE_DECLARE(foil_icon_radar_games);
LV_IMAGE_DECLARE(foil_spot_radar_games);
LV_IMAGE_DECLARE(foil_icon_radar_slide);
LV_IMAGE_DECLARE(foil_spot_radar_slide);
LV_IMAGE_DECLARE(foil_icon_radar_apps);
LV_IMAGE_DECLARE(foil_spot_radar_apps);
LV_IMAGE_DECLARE(foil_sys_gb);
LV_IMAGE_DECLARE(foil_sys_gbc);
LV_IMAGE_DECLARE(foil_sys_nes);
LV_IMAGE_DECLARE(foil_sys_w4);
LV_IMAGE_DECLARE(foil_sys_music);
LV_IMAGE_DECLARE(foil_sys_apps);
/* On the tablet alone. */
LV_IMAGE_DECLARE(foil_sys_gba);
LV_IMAGE_DECLARE(foil_sys_snes);
LV_IMAGE_DECLARE(foil_sys_sms);
LV_IMAGE_DECLARE(foil_sys_gg);
LV_IMAGE_DECLARE(foil_sys_pce);
LV_IMAGE_DECLARE(foil_sys_lynx);
LV_IMAGE_DECLARE(foil_icon_sky);
LV_IMAGE_DECLARE(foil_spot_sky);
LV_IMAGE_DECLARE(foil_icon_star);
LV_IMAGE_DECLARE(foil_icon_note);
LV_IMAGE_DECLARE(foil_spot_note);
LV_IMAGE_DECLARE(foil_icon_wave);
LV_IMAGE_DECLARE(foil_icon_radio);
LV_IMAGE_DECLARE(foil_spot_wave);
LV_IMAGE_DECLARE(foil_icon_todo);
LV_IMAGE_DECLARE(foil_spot_todo);
LV_IMAGE_DECLARE(foil_icon_cal);
LV_IMAGE_DECLARE(foil_spot_cal);
LV_IMAGE_DECLARE(foil_icon_alarm);
LV_IMAGE_DECLARE(foil_spot_alarm);
LV_IMAGE_DECLARE(foil_icon_world);
LV_IMAGE_DECLARE(foil_spot_world);
LV_IMAGE_DECLARE(foil_icon_dice);
LV_IMAGE_DECLARE(foil_icon_disk);
LV_IMAGE_DECLARE(foil_spot_dice);
LV_IMAGE_DECLARE(foil_spot_disk);
LV_IMAGE_DECLARE(foil_icon_plus);
LV_IMAGE_DECLARE(foil_icon_moon);
LV_IMAGE_DECLARE(foil_icon_shop);
LV_IMAGE_DECLARE(foil_icon_open);
LV_IMAGE_DECLARE(foil_icon_warm);
LV_IMAGE_DECLARE(foil_icon_rain);
LV_IMAGE_DECLARE(foil_icon_drop);
LV_IMAGE_DECLARE(foil_icon_wind);
LV_IMAGE_DECLARE(foil_spot_paint);
LV_IMAGE_DECLARE(foil_spot_sun);
LV_IMAGE_DECLARE(foil_spot_globe);
LV_IMAGE_DECLARE(foil_spot_clock);
LV_IMAGE_DECLARE(foil_spot_pad);
LV_IMAGE_DECLARE(foil_spot_sound);
LV_IMAGE_DECLARE(foil_spot_net);
LV_IMAGE_DECLARE(foil_spot_link);
LV_IMAGE_DECLARE(foil_spot_blue);
LV_IMAGE_DECLARE(foil_spot_box);
LV_IMAGE_DECLARE(foil_spot_aim);
LV_IMAGE_DECLARE(foil_spot_spin);
LV_IMAGE_DECLARE(foil_spot_info);
LV_IMAGE_DECLARE(foil_icon_house);
LV_IMAGE_DECLARE(foil_icon_lamp);
LV_IMAGE_DECLARE(foil_icon_cool);
LV_IMAGE_DECLARE(foil_icon_blind);
LV_IMAGE_DECLARE(foil_icon_plug);
LV_IMAGE_DECLARE(foil_icon_tv);
LV_IMAGE_DECLARE(foil_icon_lock);
LV_IMAGE_DECLARE(foil_icon_fan);
LV_IMAGE_DECLARE(foil_icon_robot);
LV_IMAGE_DECLARE(foil_icon_scene);
LV_IMAGE_DECLARE(foil_spot_house);
LV_IMAGE_DECLARE(foil_ear_left);
LV_IMAGE_DECLARE(foil_ear_right);

void ui_kit_start(void);
lv_font_t *ui_font(int size);
lv_obj_t *ui_box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius);
/* A box that sizes itself around what is put in it, laid out in a row. */
lv_obj_t *ui_group(lv_obj_t *parent, int gap);
lv_obj_t *ui_text(lv_obj_t *parent, const char *words, const lv_font_t *font, uint32_t color);
/* One centred line. A name too long for its place slides past instead of being cut. */
lv_obj_t *ui_line(int y, int width, const char *words, const lv_font_t *font, uint32_t color);
/* A centred paragraph that wraps. */
lv_obj_t *ui_words(int y, int width, const char *words, uint32_t color);
lv_obj_t *ui_icon(lv_obj_t *parent, const lv_image_dsc_t *image, uint32_t color);
/* The same picture in two tones, ink with its butter part, for a badge on a card. */
void ui_shrink(lv_obj_t *image, uint32_t scale);
lv_obj_t *ui_icon_duo(lv_obj_t *parent, const lv_image_dsc_t *image);
/* Makes anything answer a finger: it sinks a little while held and springs back. */
void ui_press(lv_obj_t *o, uint32_t pressed_color, void *action);
/* The same sinking look, for keys that are read apart from LVGL. */
void ui_key_look(lv_obj_t *o, uint32_t pressed_color);
/* A key with thickness: the cap sinks onto a darker base drawn CAP_LIFT below it. */
#define CAP_LIFT 5
void ui_cap_look(lv_obj_t *o, uint32_t pressed_color);
uint32_t ui_shade(uint32_t color, int keep);
/* The picture the next button, link or row starts with. */
void ui_lead(const lv_image_dsc_t *image);
/* The next row starts with this game's tile. */
void ui_lead_game(const foil_game_t *game);
/* A box that is placed and sized in the pixels of the tablet's glass. */
lv_obj_t *ui_slab(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color, int radius);
lv_obj_t *ui_button(int x, int y, int w, int h, const char *words, void *action);
/* A small quiet button under the main one. */
lv_obj_t *ui_link(int y, const char *words, void *action);
/* A short label on a tinted pill. */
/* The same words in the language the device is set to. */
/* The phrase in the language the device is set to; written in English where it is used. */
const char *ui_word(const char *en);
/* Words in here are a person's or a stranger's (a name, a title, a message): the interface shows them
 * as they are and never looks them up. A phrase of our own that stands among them asks ui_word() itself. */
void ui_as_is(int step);
#define UI_AS_IS(...) do { ui_as_is(1); __VA_ARGS__; ui_as_is(-1); } while (0)
lv_obj_t *ui_chip(lv_obj_t *parent, const char *words, uint32_t ground, uint32_t color);
lv_obj_t *ui_tile(lv_obj_t *parent, const foil_game_t *game, int x, int y, int size, int letter);
/* The page of choices, the same for the settings and the apps: a disc on every hour but nine,
 * and in the middle a lens on the one that is picked. More than RING_PLACES do not go on a
 * second page; what belongs together becomes one of them. */
enum { RING_PLACES = 11 };
typedef struct {
    const lv_image_dsc_t *image;
    const char *name, *value, *hint;
    const char *about; /* what it is for, in two short lines */
    int level, most; /* most == 0: there is no level, only words */
    void *action, *less, *more;
    int full; /* how much of it is taken, 1 to 100: a bar in the lens. 0 when there is nothing to fill */
    bool busy; /* what was asked for is being done: the foot keeps its words, with a ring turning beside them */
} ui_ring_item_t;
lv_obj_t *ui_ring_disc(int i, bool on, const lv_image_dsc_t *image, void *action);
/* `own`: the value is a person's or a stranger's words (UI_AS_IS). */
void ui_ring_lens(const ui_ring_item_t *it, bool own);
#define LENS_FOOT 48 /* a fifth of the lens */
#define LENS_GAP 6   /* between the lens and its foot */
lv_obj_t *ui_lens(const char *hint, void *action);
/* A picture that keeps its own colours. */
lv_obj_t *ui_picture(lv_obj_t *parent, const lv_image_dsc_t *image);
/* Lays the poster kept under `key` over a tile's letter. False when the device has none. */
bool ui_tile_art(lv_obj_t *tile, const char *key);
uint32_t ui_tile_color(const char *name);
/* True when the cable came or went, the charger paused or the number changed, since the battery was last drawn. */
bool ui_battery_stale(void);
lv_obj_t *ui_battery(lv_obj_t *parent, int percent, bool charging, uint32_t color);
/* The same with the number beside it, where there is room. */
void ui_battery_told(lv_obj_t *row, int percent, bool charging, uint32_t color);
/* The ring on the rim. `percent` from 0 to 100, or -1 for one that keeps turning. */
lv_obj_t *ui_rim(int percent);
lv_obj_t *ui_spinner(int x, int y, int size);
void ui_rim_set(lv_obj_t *rim, int percent);
/* A scrolling column of cards under a fixed heading. */
lv_obj_t *ui_list(const char *heading);
void ui_head(const char *heading);
void ui_foot(int top);
void ui_weave(lv_obj_t *box, uint32_t tint);
uint32_t ui_band_color(const char *name);
lv_obj_t *ui_button_in(lv_obj_t *parent, int x, int y, int w, int h, const char *words, void *action);
/* A small grey heading between groups of rows. */
void ui_section(lv_obj_t *list, const char *words);
/* A card with a title, and on its right a value, a switch (`on` 0 or 1) or a level in steps. */
lv_obj_t *ui_row(lv_obj_t *list, const char *title, const char *value, void *action);
lv_obj_t *ui_row_mark(lv_obj_t *list, const char *title, const lv_image_dsc_t *image, uint32_t color);
lv_obj_t *ui_row_switch(lv_obj_t *list, const char *title, bool on, void *action);
lv_obj_t *ui_row_level(lv_obj_t *list, const char *title, int level, int steps, void *action);
void ui_size_words(uint64_t bytes, char *out, int size);
const char *ui_system_words(const foil_game_t *game);
/* Is there an engine for a file of this name? */
bool ui_plays(const char *file);
bool ui_is_like(const foil_game_t *game, const char *file); /* is it for the system that such a file is for? */

/* ---- moving around (ui.c) */
void ui_go(screen_t s);
void ui_do(void *action); /* as if a key with it had been pressed */
void ui_sleep(void); /* the light goes out until the next touch */
/* Draws the screen that is showing again, keeping a list where it was. */
void ui_again(void);
void ui_fail(const char *why);
void ui_on_action(lv_event_t *e);
screen_t ui_now(void);
screen_t ui_building(void); /* the screen that is being drawn; ui_now() is the one before it until then */
struct tm ui_time(void);
time_t ui_clock(void); /* seconds since 1970 as the person has the clock: use it for whatever is told or rung */
/* The same for the Rust screens: struct tm differs from one C library to the next. */
typedef struct {
    bool set; /* false until the clock has been set */
    uint8_t month, day, weekday, hour, minute;
} ui_moment_t;
void ui_moment(ui_moment_t *out);
int ui_battery_now(bool *charging);
port_charge_t ui_charge(void); /* what the charger does, as the battery is drawn */
bool ui_frozen(void);
/* How long after the beginning of a picture that moves the next one may begin: `least`, or longer on a chip that is slow
 * at it, which needs a third of the time for the finger and the sound. `painted`: what it took besides what LVGL does. */
uint32_t ui_frame_ms(uint32_t least, uint32_t painted);
extern bool ui_dark; /* the light is out while a song plays: nothing has to move */

/* ---- screens kept in their own files */
void ui_play_layout(const foil_engine_t *e, foil_play_layout_t *out);
void ui_play_screen(void);
/* Whether the next one comes from another screen; and how long the game then waits, ms: the keys take 430, 500 with the small ones. */
void ui_play_arrive(bool yes);
#define UI_PLAY_ARRIVES 620
void ui_play_tick(void);
void ui_pause_screen(void);
void ui_tab_pause(const char *picture, const char *colors, int next_color); /* rust/tablet/src/pause.rs */
void ui_store_screen(void);
void ui_shelf(int count, int at, const foil_game_t *(*game)(int), const lv_image_dsc_t *mark, uint32_t mark_color, void *press);
/* The store: S_STORE picks a system, S_SHOP is that system's games. */
void ui_shop_screen(void);
void ui_shop_pick(int system);
void ui_store_step(int by);
bool ui_store_choose(int system);
/* The ground and the ink of what frames a screen, told apart from its page. */
uint32_t ui_frame_tone(void);
uint32_t ui_frame_mark(void);
void ui_net_rim(void);
void ui_store_shelf(int by);
void ui_store_kind(int newest);
/* A band across a list, and a second thing to do in it: the same cap as the main one, in the colour of a card. */
lv_obj_t *ui_band(lv_obj_t *list, int tall);
void ui_quiet_button(lv_obj_t *in, int x, int w, const lv_image_dsc_t *image, const char *words, uint32_t ink, void *action);

/* Making room (ui_storage.c): games picked by hand, and the page that says what goes before it does. */
void ui_picks_screen(void);
void ui_picks_tick(int index);
void ui_picks_none(void);
void ui_clean_screen(void);
void ui_clean_ask(int what);
/* Does what the page asked. False when it has to be asked once more. */
bool ui_clean_do(bool saves);
void ui_card_empty(void); /* formats the card, with a page that says so */
void ui_cores_take(void);
/* One game goes, with whatever waits on it. */
bool ui_game_drop(int index, bool saves);

/* The page of one game (ui_game.c): of the library, or of the store. `armed` is the one about to be deleted. */
void ui_detail_screen(int index, int armed);
void ui_item_pick(int index);
/* Starts to get an item of the store. A game that waits, paused, is let go before its file is another. */
bool ui_item_get(int index);
/* One after another, from ui_net_tick() on, until none is left or one does not come. */
void ui_upgrade(int game);
void ui_upgrade_stop(void);
void ui_item_screen(int armed);
/* True when something the page shows has changed. */
bool ui_game_stale(void);
/* What fills the device (ui_storage.c). */
void ui_storage_screen(void);
/* Where a game goes, asked the first time one is fetched with a card in. */
void ui_place_screen(void);
void ui_card_words(char *out, int size);
void ui_storage_now(uint64_t *all, uint64_t *left);
/* The same of the card. False without one. */
bool ui_card_now(uint64_t *all, uint64_t *left);
/* The lock screens (ui_face.c). Resting, one keeps still as much as it can and drifts a little. */
/* The speaker of the radio, its middle at (x, y) on `on`, and what moves it with the sound. One at a time. */
lv_obj_t *ui_speaker(lv_obj_t *on, int x, int y, int r);
void ui_speaker_tick(void);
void ui_face_screen(bool resting, bool choosing, void *action);
void ui_face_tick(void);
void ui_face_nudge(void);
/* Pictures for it from a phone (ui_send.c). */
void ui_qr(const char *data, int y, int size); /* on a white card in the middle of the round glass */
void ui_send_open(void);
void ui_send_screen(void);
void ui_send_tick(void);
bool ui_send_busy(void);
void ui_send_next(void);
void ui_send_drop(void); /* the first time it only asks */
const char *ui_face_name(int which);
/* The name of a paused game, or NULL. */
const char *ui_waiting_game(void);
/* The pictures and words of the weather, for a face or a page. */
const lv_image_dsc_t *ui_sky(int sky, bool small);
const char *ui_sky_words(int sky);
void ui_shop_find(int clear);
void ui_shop_page(int by);
void ui_store_find(void);
/* The next of the three ways a game is shown, while it runs. */
void ui_play_next_view(void);
/* Brings the rim ring of the screen just built in front of everything else on it. */
void ui_rim_front(bool begin);
void ui_back(void);
/* The keyboard (ui_keys.c). Call begin, then go to S_KEYS; done gets the text. */
void ui_keys_begin(const char *title, const char *initial, void (*done)(const char *text));
/* The same with room for a note instead of a line. */
/* For an address, which is in Latin letters whatever the device speaks. */
void ui_keys_begin_latin(const char *title, const char *initial, void (*done)(const char *text));
void ui_keys_begin_long(const char *title, const char *initial, void (*done)(const char *text));
/* After either: what is typed is an address or a password. */
void ui_keys_english(void);
void ui_keys_screen(void);
/* On a tablet, the keys at the foot of a page that goes on above them: from `top` down, `tall` each and `gap` apart.
 * What is typed stands in `field`, `hint` while there is nothing; a key with the action ui_keys_done() hands it over. */
void ui_keys_dock(lv_obj_t *field, const char *hint, int top, int tall, int gap);
void *ui_keys_done(void);
void ui_keys_key(int n);
void ui_keys_sound(int n);
/* The heading says which page asked: the store shows this when it has no network to use. */
void ui_wifi_screen(const char *head);
/* The networks that are kept, and the page of one of them. */
void ui_spots_screen(void);
void ui_spot_screen(void);
void ui_spot_pick(int index);
void ui_spot_act(bool use);
void ui_hub_screen(void);
void ui_hub_type(void); /* asks for the address of the hub on the keyboard */
void ui_blue_screen(void);
/* The tablet's Bluetooth is for a game pad: ui_pad.c, and its page in rust/tablet/src/pad.rs. */
enum { UI_PAD_POWER, UI_PAD_SEARCH, UI_PAD_FORGET, UI_PAD_KEYS, UI_PAD_KEYS_BACK, UI_PAD_PICK, UI_PAD_KEY = 64 };
/* The page where a key of the pad is given another meaning: which one waits for its key, or -1. */
bool ui_pad_on_keys(void);
int ui_pad_waits(void);
/* The n-th thing a key can be, NULL after the last, and what is that now; "" when it is as the pad has it. */
const char *ui_pad_key(int n);
const char *ui_pad_key_now(int n);
bool ui_pad_back(void); /* there was a page in front of the page */
void ui_tab_pad(void);
/* What is marked so takes the arrows to its sides for itself, through ui_tab_turn(); a bar is taken by its last child. */
#define UI_TURNS LV_OBJ_FLAG_USER_3
#define UI_BAR LV_OBJ_FLAG_USER_4
bool ui_tab_turn(int by);
void ui_pad_tick(screen_t now);
void ui_pad_act(int n);
int ui_pad_stamp(void);
const char *ui_pad_word(void);
/* What an A_BLUE press asks for. */
enum { BLUE_PAIR, BLUE_ASK, BLUE_STOP, BLUE_FORGET };
void ui_blue_act(int which);
const char *ui_blue_word(void);
void ui_touch_screen(void);
/* The apps that come with the system (ui_apps.c). */
/* The tablet's screens (rust/tablet). A board without them is built with no trace of them. */
#if defined FOIL_TABLET && FOIL_TABLET == 2 /* a tablet and nothing else: what only round glass needs is left out */
#define ui_wide() true
#elif defined FOIL_TABLET
#define ui_wide() (ui.wide)
#else
#define ui_wide() false
#endif
/* A small glass that is square to its corners. What goes round in a ring on the round one stands in rows here. */
#ifdef FOIL_SQUARE
#define ui_square() true
#elif defined FOIL_TABLET && FOIL_TABLET != 2
#define ui_square() (ui.square)
#else
#define ui_square() false
#endif
/* One of `across` columns; the first row begins at `top`. Coordinates of 466. */
typedef struct {
    int across, top, high, gap;
} ui_tiles_t;
lv_obj_t *ui_row_tile(const ui_tiles_t *rows, int i, bool on, const lv_image_dsc_t *image, const char *name, void *action);
/* The wide one on its short side: what stood side by side stands one over the other. */
#define ui_tall() (ui_wide() && ui.page_h > ui.page_w)
void ui_tab_start(void);
void ui_tab_frame(screen_t s); /* before a screen is drawn: the stage it stands on */
/* Moves something up or down to where it belongs, softly. */
void ui_slide(lv_obj_t *o, int from, int to, int ms);
void ui_slide_x(lv_obj_t *o, int from, int to, int ms);
/* The first letter of a name, large, on a square of colour. */
void ui_letter(uint16_t *pixels, int side, const char *name, uint32_t color, uint32_t ink);
int ui_text_width(const char *text, const lv_font_t *font);
int ui_dot_shape(void); /* how much wider than high a dot of the glass is as it was built, in thousandths; 1000 is square */
/* Starts a game, or goes on with the one that waits; and opens its page. */
void ui_play_game(int index, bool waits);
void ui_show_game(int index);
/* Pixels the caller goes on drawing in, as an object. They must outlive it. */
/* The tail of a speech bubble, `w` wide where it meets the bubble, its tip up. */
lv_obj_t *ui_tail(lv_obj_t *parent, int x, int y, int w, int h, uint32_t color);
lv_obj_t *ui_canvas(lv_obj_t *parent, const uint16_t *pixels, int w, int h);
/* The colours of a picture that has them in memory; NULL for none. */
const uint16_t *ui_image_pixels(const lv_image_dsc_t *image);
bool ui_head_back(void); /* the page being built has a key back in its head: its heading begins UI_HEAD_BACK further in */
void ui_wide_back(void);
#define UI_HEAD_BACK 52
/* What a thing without a shadow looks like, w * h pixels of 0xAARRGGBB; to be given back with foil_big_free(). */
uint32_t *ui_look(lv_obj_t *o, int w, int h);
/* The same, so many of its rows at a time from the top on, into pixels that are the caller's. */
void ui_look_rows(lv_obj_t *o, uint32_t *pixels, int w, int h, int from, int rows);
/* What draws itself straight into the strip LVGL is at: `part` of what is w * h now, to `to`, whose rows lie `stride` pixels apart. */
typedef void ui_rows_t(const void *ctx, uint16_t *to, int stride, const lv_area_t *part, int w, int h);
lv_obj_t *ui_rows(lv_obj_t *parent, int w, int h, ui_rows_t *draw, const void *ctx);
void ui_rows_cover(lv_obj_t *rows); /* it leaves nothing to be seen of what lies under it, which then is not drawn */
void ui_spin(lv_obj_t *image); /* it goes round until it is gone: something is awaited */
void ui_art_now(bool now); /* covers are waited for from here on, or no longer */
void ui_art_here(bool only); /* only those on the device are waited for */
bool ui_art_comes(const lv_obj_t *in); /* is one of them still to come in this? */
void ui_art_tick(void);
void ui_net_seen(void); /* a network screen is being drawn from what is known now */
void ui_steady(lv_obj_t *key); /* it keeps its size while it is held */
/* A square code a phone reads, `size` pixels across with its white edge. */
lv_obj_t *ui_code(lv_obj_t *parent, const char *data, int size);
/* What the tablet's home shows of the apps. The first line and the rest of the newest note, "" when there is none. */
const char *ui_note_latest(void);
/* The things to do: how many there are and are done, one of them, and a tick set or taken away. */
int ui_todo_count(int *done);
/* The voice notes for the widget on the home. `open`: the one that plays, or -1. */
typedef struct { int state, ms, level, count, open; } ui_rec_now_t;
enum { UI_REC_HEAR = -1, UI_REC_DROP = -2 }; /* records, or ends and keeps it; ends and throws it away. From 0 on: plays that one */
void ui_rec_now(ui_rec_now_t *now);
/* Its sound in `count` steps (foil_rec_shape), remembered for the last one that was asked about. */
bool ui_rec_shape(int i, uint8_t *levels, int count);
bool ui_rec_note(int i, char *words, int size, int *ms);
void ui_rec_press(int what);
const char *ui_todo_item(int index, bool *done);
void ui_todo_tick(int index);
/* What is left on the timer in milliseconds, and out of how much. */
int ui_timer_left(int *whole, bool *running);
void ui_timer_toggle(void);
/* What time it is there: minutes since midnight. */
int ui_world_minute(int zone, const char **name);
/* The day of the week the month begins on, 0 for Sunday, and how many days it has. */
int ui_month(int *days);
/* "3시간 전", or the date when it is longer ago. */
void ui_since(int64_t when, char *out, size_t size);
void ui_turn(void); /* the same screen again, showing something else: it opens like another one */
void ui_tab_shell(screen_t s); /* after it: the rail */
void ui_tab_home(void);
/* `page` is pushed up and down in the rows `top` to `foot`, and nothing but it is seen there: from now on this
 * moves what is on the glass (ui_push.c). */
void ui_push_watch(lv_obj_t *page, int top, int foot);
void ui_push_tick(void);
/* The same for a list of the round glass, `top` rows of which lie under its heading. */
void ui_push_list(lv_obj_t *list, int top);
void ui_sinks(lv_obj_t *key); /* a clear key: its ground shows while it is held */
bool ui_app_playing(void); /* the media is on the glass */
void ui_tab_games(void);
void ui_tab_store(void);
void ui_tab_game(int index, int item, int armed);
bool ui_tab_game_stale(void);
void ui_tab_act(int n);
bool ui_tab_back(void);
/* A picture of w x h to draw on, put in *pixels. It is freed with its object. NULL when there is no room. */
lv_obj_t *ui_sheet(lv_obj_t *parent, int w, int h, uint16_t **pixels);
const char *ui_home_dir(void);
int ui_year(void);
int ui_second(void);
void ui_tab_tick(screen_t now);
void ui_tab_sky(void);
void ui_tab_sky_key(int n);
bool ui_tab_sky_back(void);
enum { UI_WIDE_TOP = 92 }; /* where what stands under the head of a wide page begins */
void ui_tab_nothing(const lv_image_dsc_t *image, const char *head, const char *words);
lv_obj_t *ui_tab_menu(const lv_image_dsc_t *const *images, const char *const *names, const int *keys, int count, int on, const char *name, int held);
lv_obj_t *ui_tab_modes(const lv_image_dsc_t *const *images, const char *const *names, int count, int on, int first_key);
/* What the page of the storage shows; ui_storage.c counts it, rust/tablet draws it. */
enum { UI_DISK_KINDS = 6, UI_DISK_WHATS = 8 };
typedef struct {
    const char *name;
    uint64_t size;
    uint32_t color;
} ui_disk_part_t;
typedef struct {
    uint64_t all, left, card_all, card_left, freed;
    port_card_t card;
    bool on_card, formats; /* on_card: where games go; formats: the card can be made new here */
    int games, cores; /* cores: consoles that lie on the card and were not let in */
    ui_disk_part_t kind[UI_DISK_KINDS], clean[UI_DISK_WHATS]; /* a kind to clean with nothing in it is not shown */
} ui_disk_t;
void ui_tab_disk(const ui_disk_t *disk);
/* The settings, all of them on one page. Words are ours in English, or a name as it is. */
typedef struct {
    const char *wifi, *blue, *hub, *room, *version, *newer;
    const char *about, *key; /* what there is to say about updating, and to press: NULL while it is under way */
    void *action; /* of that key */
    int progress; /* of an update that is coming in, or -1 */
    int place; /* where new apps go: 1 inside, 2 on the card */
    int light, volume, full; /* percent; full: of the storage */
    int theme, turned; /* turned: quarters to the right */
    uint32_t paper[FOIL_THEMES], mark[FOIL_THEMES]; /* what each looks like */
    bool light_by_itself;
    int power; /* what A_POWER waits for a second press of, or 0 */
} ui_set_t;
void ui_tab_settings(const ui_set_t *s);
/* The time over the whole glass, in one of so many ways. While one is chosen the keys for it stand under it. */
void ui_tab_lock(bool choosing, void *action);
void ui_tab_lock_tick(void);
void ui_tab_lock_step(int by); /* the next of those that are ready made */
void ui_tab_lock_key(int n);   /* A_FACE while one is put together */
/* The digits in another typeface, 1 to 9 (ui/assets/faces.bin); 0 is the one of the system. In pixels. */
lv_font_t *ui_face_font(int which, int size);
/* Where a digit is in a line of it: how far below its head, and how high. */
void ui_digit_box(const lv_font_t *font, int *top, int *tall);
bool ui_app_setting(void); /* the page of the date and time is shown */
/* The page of the date and the time: ui_app_set.c knows, the tablet draws. */
typedef enum { UI_CLOCK_QUIET, UI_CLOCK_ASKING, UI_CLOCK_BY_NET, UI_CLOCK_NO_ANSWER, UI_CLOCK_NO_NET,
    UI_CLOCK_PAIRING, UI_CLOCK_CALLING, UI_CLOCK_BY_PHONE, UI_CLOCK_NO_PHONE, UI_CLOCK_NO_BLUE } ui_clock_said_t;
enum { UI_CLOCK_NET, UI_CLOCK_PHONE, UI_CLOCK_FORGET, UI_CLOCK_STOP, UI_CLOCK_HOURS }; /* its keys */
typedef struct {
    ui_clock_said_t said;
    bool is_known, is_by_hand, has_phone;
    const char *phone_finds; /* what a phone lists the device as */
} ui_clock_t;
void ui_tab_clock(const ui_clock_t *c);
void ui_tab_clock_face(void); /* only what the time says */
void ui_clock_wheel(lv_obj_t *on, int which, int x, int y, int w, int h); /* the year, month, day, hour, minute */
void ui_tab_sound(int n); /* of an A_DASH press */
/* The file server: its address while it is on, and what to say under it. */
void ui_tab_server(const char *address, const char *head, const char *words, const char *count, const char *key, void *action, bool on);
void ui_tab_piece(lv_obj_t *on, int ring, int thick, int from, int to, uint32_t color); /* of that ring */
/* The version page: what runs, what is said about updating, how far it is (-1: not under way) and what the key does. */
void ui_tab_version(const char *version, const char *newer, const char *about, const char *key, void *action, int progress);
/* The record that fills the round glass (ui_app_disc.c). */
void ui_disc_screen(void);
void ui_disc_key(int n);
void ui_disc_tick(bool showing);
bool ui_disc_back(void);
void ui_disc_turn(int by);
/* A song plays: the device stays up, with its glass dark after a while. */
bool ui_disc_plays(void);
extern bool ui_heard_music; /* what was heard last was a song, and not the radio */
enum { UI_HEARD_TOGGLE, UI_HEARD_BACK, UI_HEARD_NEXT, UI_HEARD_AWAY, UI_HEARD_OPEN }; /* away: silent, and no longer on the lock screen */
void ui_heard_do(int what); /* whichever it was */
/* Looks for this file in the music folder and plays it. */
void ui_disc_open(const char *file);
/* And the radio, whose dial is the glass (ui_app_dial.c). */
void ui_dial_screen(void);
void ui_dial_key(int n);
void ui_dial_tick(bool showing);
void ui_dial_turn(int by);
void ui_item_song(int what); /* a press on the page of a song: 1 plays it, 0 deletes it; 2 opens the player */
/* The home of Home Assistant (ui_app_house.c). */
void ui_tab_house(void);
void ui_tab_house_key(int n);
void ui_tab_house_link(void); /* how it is connected, from the settings */
void ui_tab_house_tick(bool showing);
bool ui_tab_house_back(void);
bool ui_tab_house_swipe(int by);
bool ui_tab_house_asks(void); /* it waits for what a phone sends */
void ui_tab_music(void);
void ui_tab_music_key(int n);
void ui_tab_song(const char *file); /* the player opens and plays this one of the folder `music` */
void ui_tab_music_tick(bool showing);
bool ui_tab_music_back(void);
void ui_tab_news(void);
void ui_tab_news_key(int n);
void ui_tab_news_tick(bool showing);
bool ui_tab_news_back(void);
void ui_tab_radio(void);
void ui_tab_radio_key(int n);
void ui_tab_radio_tick(bool showing);
void ui_tab_voice(bool is_new); /* the page of the voice notes (voice.rs); new when it was just opened */
void ui_tab_voice_tick(void);
/* The radio's page for the stations of the whole world (ui_app_radio_find.c). While it is open the radio's keys are its. */
enum { UI_RADIO_FIND = 1900 }; /* the radio's key that opens it: above its own, below those that change the app */
enum { UI_WAY = 2000 }; /* A_TOOL from here on: another way of using the same app, by its place among them */
void ui_radio_find_show(void);
bool ui_radio_find_open(void);
bool ui_radio_find_back(void);
void ui_radio_find_screen(void);
void ui_radio_find_key(int n);
void ui_radio_find_turn(int by);
void ui_radio_find_tick(bool showing);
/* The found station the radio is tuned to; false when it is tuned to one of its own. For its star: foil_radio_find_star(). */
struct foil_found;
bool ui_radio_find_now(struct foil_found *out);
/* Is the app that is open the talk? It has a row of its own in the tablet's menu. */
bool ui_app_talking(void);
bool ui_app_housing(void); /* or the home of Home Assistant? */
/* Is one conversation on the glass, rather than the list of them? */
bool ui_chat_open(void);
/* The conversation that was open, or a new one: not the list of them. */
void ui_chat_begin(void);
/* Putting the round menu or the ring of the apps in another order: a button that is held begins it, and then two that are
   pressed change places. `lifted` is the place of the first of them, or -1. */
enum { UI_ARRANGED = 99 }; /* A_ARRANGE with this ends it, with less it presses a place */
bool ui_arranging(int *lifted);
void ui_arrange_disc(lv_obj_t *disc, int place);
void ui_chat_speak(void); /* opens it and listens at once */
void ui_apps_screen(void);
bool ui_apps_ring(void); /* the round page shows the ring, not the list behind it */
void ui_app_screen(void);
void ui_apps_pick(int which);
void ui_apps_step(int by);
bool ui_apps_choose(int which);
bool ui_apps_back(void);
bool ui_detail_tool(void); /* the page of one that is here shows an app */
bool ui_played_tool(void); /* what is played, or was last, is an app */
/* The shelf of the store that has the apps is the one that is open: on the round glass, and on the tablet. */
void ui_shop_tools(void);
void ui_store_tools(void);
/* One of them. Its keys come back through A_TOOL with a number of its own choosing. */
typedef struct ui_app {
    const lv_image_dsc_t *image;
    const char *name;
    void (*screen)(void);
    void (*key)(int n);
    /* Called all the time, whatever is on the glass. `showing` is true while this app is. */
    void (*tick)(bool showing);
    /* When it next needs the device awake, on port_us's clock, or 0 for never. */
    int64_t (*due)(void);
    /* A step back inside the app. False when it is at its own beginning. */
    bool (*back)(void);
    /* The rim was turned a notch. Without it the rim rolls the list on the screen. */
    void (*turn)(int by);
} ui_app_t;
/* On every app's screen the left tab is the way back and the right one the thing to do there:
 * add on a list, delete on one item, start over on a tool. This one deletes, on the second press. */
void ui_app_trash(int key);
bool ui_app_armed(void); /* it was pressed once */
/* True on the second press; the first asks. */
bool ui_app_sure(void);
/* On the foot, the ways an app of several can be used, this one lit. An app that is one of several
 * calls it on the pages where changing over makes sense. */
void ui_app_modes(void);
/* What an empty list says. */
void ui_app_empty(const lv_image_dsc_t *image, const char *head, const char *words); /* either may be NULL */
/* The sound of an alarm, once. */
void ui_app_call(void);
bool ui_app_back(void);
bool ui_app_turn(int by);
bool ui_app_swipe(int by);
bool ui_house_swipe(int by);
void ui_house_link(void);
bool ui_house_asks(void); /* the page for a phone is open, waiting for the token */
extern const ui_app_t ui_app_remind, ui_app_calc, ui_app_watch, ui_app_timer, ui_app_pomo, ui_app_count, ui_app_light, ui_app_term, ui_app_chat, ui_app_weather, ui_app_note, ui_app_rec, ui_app_todo, ui_app_days, ui_app_alarm, ui_app_world, ui_app_dice, ui_app_ftp, ui_app_utils, ui_app_music, ui_app_news, ui_app_paint, ui_app_piano, ui_app_radio, ui_app_own, ui_app_house;
#ifdef FOIL_TABLET
/* What several fingers do at once; the app that is open wants them for itself; the next place of the menu, or the one before. */
void ui_hand_tick(screen_t now);
bool ui_app_hands(void);
void ui_own_show(int index); /* sets up one of the owner's own widgets */
void ui_tab_dock_step(int by);
/* Opens the clock to be set by hand. */
void ui_clock_ask(void);
const ui_app_t *ui_app_set_page(void);
/* Types the hub's address on the device itself. */
void ui_hub_ask(void);
#endif
/* Picks a network on the device itself, or types its name. */
void ui_wifi_ask(void);
void ui_apps_tick(bool showing);
void ui_app_key(int n);
/* The earliest moment any app needs the device awake, or 0. */
int64_t ui_apps_due(void);
/* Time is up: wakes the glass, brings the app forward and sounds a short call. */
void ui_app_ring(const ui_app_t *app);
/* A wheel of two digits, `at` picked. */
lv_obj_t *ui_wheel(lv_obj_t *card, int x, int count, int at, lv_event_cb_t turned);
/* A card from the top (ui_notice.c). `action` is what a press on it does, `sound` a foil_chime_t. One that `stays`
 * waits for somebody to see it, and stops a game; the others go by themselves and wait for a game to end. */
/* ui_news.c: the small window that says what each version brought. Shut says whether it was open. The key is the
 * round one with the i that opens it, NULL while the hub has said nothing. */
void ui_news_open(void);
bool ui_news_shut(void);
bool ui_news_any(void);
bool ui_news_is_open(void);
/* Whether what is kept tells of this version. */
bool ui_news_has(const char *version);
lv_obj_t *ui_news_key(lv_obj_t *on);

void ui_notice(const lv_image_dsc_t *image, const char *title, const char *words, void *action, int sound, bool stays);
void ui_notice_tick(void);
/* A reminder of a note ('n') or a thing to do ('t'), told by its first line. */
void ui_remind_ask(char kind, const char *words);
void ui_remind_drop(char kind, const char *words);
/* When it comes, in words; "" when there is none. */
const char *ui_remind_when(char kind, const char *words);
/* Opens an app from somewhere other than the list of apps. */
void ui_app_show(const ui_app_t *app);
/* Minutes and seconds of a span given in microseconds, rounded up to the second. */
void ui_span_words(int64_t us, char *out, int size);
/* How bright the glass should be now. */
int ui_lit(void);
void ui_touch_begin(void);
bool ui_touch_unfitted(void);   /* nobody has matched fingers to this glass yet */
void ui_touch_leave(void);
void ui_touch_press(void);
void ui_net_tick(void);
/* True while something on a network screen must not be put to sleep. */
bool ui_net_busy(void);
