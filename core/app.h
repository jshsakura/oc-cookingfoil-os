/* The parts of the system that are the same on every board. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include <string.h>

#include "engine.h"

#define FOIL_VERSION "0.2.86" /* every release moves the last number by one; the others move only when the owner says so */
/* What a person is shown: a build of one's own also says when it was made, or two of them look the same. */
#ifdef FOIL_BUILD
#define FOIL_VERSION_WORDS FOIL_VERSION " (" FOIL_BUILD ")"
#else
#define FOIL_VERSION_WORDS FOIL_VERSION
#endif
#ifndef FOIL_BOARD
#define FOIL_BOARD "ws-amoled-175c"
#define FOIL_CHIP "esp32s3"
#endif
#define FOIL_MAX_GAMES 96
#define FOIL_THEMES 8
#define FOIL_LOCKS 25
enum { FOIL_MENU = 5, FOIL_APPS = 10 }; /* the places on the round menu and on the ring of the apps */

/* What an app is for: "category" in the hub's list and in app.json. A word from before there were these five (play, tool)
 * is on none of them, and then the app is only called an app. */
typedef enum { FOIL_SHELF_LEARN, FOIL_SHELF_PET, FOIL_SHELF_EXPLORE, FOIL_SHELF_MEDIA, FOIL_SHELF_LIFE, FOIL_SHELVES } foil_shelf_t;
static inline int foil_shelf_of(const char *word)
{
    static const char *const WORDS[FOIL_SHELVES] = {"learn", "pet", "explore", "media", "life"};
    int i = 0;
    while (i < FOIL_SHELVES && strcmp(word, WORDS[i])) i++;
    return i;
}
static inline const char *foil_shelf_name(int shelf)
{
    static const char *const NAMES[FOIL_SHELVES + 1] = {"Education", "Pets", "Explore", "Media", "Daily life", "App"};
    return NAMES[shelf >= 0 && shelf < FOIL_SHELVES ? shelf : FOIL_SHELVES];
}

typedef struct {
    char name[72];   /* shown to the person */
    char file[112];  /* inside <data>/games */
    char system[8];  /* engine id */
    uint32_t size;
    bool card;       /* on the memory card */
    bool tool;       /* an app, which is every .foil: it stands with the apps and not with the games */
    uint8_t shelf;   /* of an app: foil_shelf_t, as the hub says of it or it says itself */
} foil_game_t;

enum { FOIL_LOOK = 10 };
typedef struct {
    int theme;       /* 0..FOIL_THEMES-1 */
    bool pad;        /* no keys on the glass: the picture fills it */
    bool big;        /* keys on the glass, and the picture as large as they allow */
    int brightness;  /* 10..100, or 0 to follow the hour */
    int volume;      /* 0..100 */
    bool effects;    /* the system's own sounds: see chime.h */
    int tone;        /* what those are struck on, FOIL_TONE_* */
    bool rest_clock; /* left alone, the device shows its lock screen instead of going dark */
    int dark;        /* on the tablet: minutes until it shows its clock, 0 for never */
    int stay;        /* on the round one: seconds the lock screen stays lit */
    int off;         /* and until the light goes out over the clock there, 0 for not while it has a cable */
    int lock;        /* which lock screen, 0..FOIL_LOCKS-1; see ui_face.c */
    int face;        /* and which on the tablet once was; now it is how it is put together, see locks.rs */
    uint8_t look[FOIL_LOOK]; /* the parts of it; the first is 0 until one was picked */
    char gif[64];    /* the moving picture behind it */
    bool ampm, date; /* on every lock screen: hours to twelve with AM or PM on a label, and the date */
    bool sky;        /* the weather, on the lock screens that are not about it */
    int palette;     /* the colours of a game made without any: see engine_gb.c */
    int city;        /* whose weather is shown: see weather.c */
    int lang;        /* 0 Korean, 1 English */
    long ahead;      /* seconds the person has the clock before (or behind) what the networks say */
    int touch[4];    /* a finger is at x * [0] / 1000 + [1] and y * [2] / 1000 + [3] of what the chip says */
    int wifi;        /* FOIL_WIFI_SAVES, _STAYS or _NEVER: see foil_net_use() */
    int turn;        /* how the tablet is held, in quarter turns to the right: 1 and 3 stand on a short side */
    int charge;      /* FOIL_CHARGE_*: the battery's mark on the tablet, where only a guess tells whether one is in; its number on the
                        round one, which on AUTO comes at 20 percent */
    bool blue;       /* the tablet listens for its game pad */
    int place;       /* where games go: 0 not asked yet, 1 inside the device, 2 the memory card */
    uint8_t menu[FOIL_MENU], apps[FOIL_APPS]; /* round: which one is at each place */
    char last[112];  /* file of the game played last */
} foil_settings_t;

enum { FOIL_CHARGE_AUTO, FOIL_CHARGE_SHOWN, FOIL_CHARGE_HIDDEN, FOIL_CHARGE_MODES };
enum { FOIL_WIFI_SAVES, FOIL_WIFI_STAYS, FOIL_WIFI_NEVER, FOIL_WIFI_MODES };
extern foil_settings_t foil_settings;
void foil_settings_load(void);
void foil_settings_save(void);

/* ---- games on this device */
extern foil_game_t foil_games[FOIL_MAX_GAMES];
extern int foil_game_count;
/* Another number each time the list was read. */
extern int foil_library_turn;
/* The apps among foil_games are its last ones, so the games are the first foil_game_count - foil_tool_count. */
extern int foil_tool_count;
static inline int foil_plays(void) { return foil_game_count - foil_tool_count; }
void foil_library_scan(void);
/* What was fetched along with it goes too; its saves only when asked. */
bool foil_library_remove(int index, bool saves);
/* What fills the device, in bytes. */
typedef struct {
    uint64_t gb, nes, more, brew, saves, art; /* more: the systems of core/engines */
} foil_usage_t;
void foil_library_usage(foil_usage_t *out);
void foil_game_path(const foil_game_t *game, char *out, int size);
void foil_save_path(const foil_game_t *game, char *out, int size);
bool foil_game_has_save(const foil_game_t *game);

/* ---- the running game (its own thread; see play.c) */
typedef enum { FOIL_PLAY_IDLE, FOIL_PLAY_RUNNING, FOIL_PLAY_PAUSED, FOIL_PLAY_FAILED } foil_play_state_t;

typedef struct {
    int16_t x, y, w, h;
} foil_rect_t;

/* Where the picture and the touch controls sit on the screen. A zero-sized control is absent. */
typedef struct {
    foil_rect_t picture;
    int zoom; /* in FOIL_ZOOM ths */
    foil_rect_t dpad, a, b, start, select;
    foil_rect_t l, r, x, y; /* only on the tablet, for the systems that have them */
    bool bare;  /* the picture is all there is on the glass, so the battery goes on it */
    bool glass; /* the picture itself is the cross, and its middle the A key; see glass.h */
    foil_rect_t view; /* changes how the picture is shown; the interface reads it, not the game */
} foil_play_layout_t;

bool foil_play_start(const foil_game_t *game, const foil_play_layout_t *layout, bool resume);
/* Returns at once; the save and the spot are written right after. */
void foil_play_pause(void);
/* Waits until they are, before the chip sleeps or starts anew. */
void foil_play_keep(void);
void foil_play_continue(const foil_play_layout_t *layout);
/* Stores the save and the exact spot, then closes the game. */
void foil_play_stop(void);
/* Closes the game and puts its spot back to where this sitting began. */
void foil_play_drop(void);
foil_play_state_t foil_play_state(void);
/* What the game that waits showed last, and its size; NULL when none does. It is the game's own: look, and keep nothing. */
const uint16_t *foil_play_picture(int *w, int *h);
const foil_engine_t *foil_play_engine(void);
/* Buttons from keys or a controller, added to what the fingers press. */
void foil_play_keys(uint32_t pad);
/* What is pressed right now, by whatever means. */
uint32_t foil_play_pressed(void);
/* The keys that press themselves by now (core/turbo.h). */
uint32_t foil_play_turbo(void);
/* The picture and the keys are somewhere else from now on; the game goes on. */
void foil_play_move(const foil_play_layout_t *where);
/* After any of start, continue and move: the screen round the game is drawn, so it may run. */
void foil_play_show(void);
/* Frames shown per second and the share of frames drawn, measured over the last second. */
void foil_play_stats(int *fps, int *drawn_percent, int *frame_us);
/* The part of a frame spent inside the engine alone, in microseconds. */
int foil_play_engine_us(void);

/* ---- the interface */
typedef enum { FOIL_KEY_HOME, FOIL_KEY_POWER, FOIL_KEY_BACK /* one step back; in a game its menu */ } foil_key_t;
/* The tablet on its short side, or back on its long one. */
void foil_ui_turn(void);
void foil_ui_start(void);
/* Call from the thread that runs LVGL. */
void foil_ui_key(foil_key_t key, bool long_press);
void foil_ui_tick(void);
const char *foil_ui_screen(void);
/* Which game the home screen has in focus, counted from 0. */
int foil_ui_picked(void);
/* Holds the clock, battery and storage figures still, so a check can compare pictures. */
/* Files came or went from outside: the list is read again, and what was picked stays picked. */
void foil_ui_rescan(void);
void foil_ui_freeze(int hour, int minute, int battery, bool charging);
