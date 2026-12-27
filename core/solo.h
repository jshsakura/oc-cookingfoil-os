/*
 * SOLO, the music server of one's own: its songs, playing them as they arrive, and having new ones made.
 * Only the tablet has it (FOIL_TABLET); elsewhere foil_solo_quiet() is all there is, and it is nothing.
 *
 * Threads. One asks the server, one takes the sound in, one plays it. Everything here is for the
 * interface's thread, except foil_solo_quiet(). What the server answered is taken over in
 * foil_solo_tick(), so a pointer from here holds until the next one.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef FOIL_TABLET

#include "lvgl.h"

typedef enum {
    FOIL_SOLO_NONE,    /* no server yet */
    FOIL_SOLO_PAIRING,
    FOIL_SOLO_LOADING, /* connected, and no list so far */
    FOIL_SOLO_READY,
    FOIL_SOLO_FAILED,  /* foil_solo_error() says why; foil_solo_refresh() tries again */
} foil_solo_state_t;

typedef struct {
    char id[72], title[120], artist[80];
    int seconds;
    bool liked, cover;
} foil_song_t;

typedef enum { FOIL_MAKE_WAITING, FOIL_MAKE_RUNNING, FOIL_MAKE_DONE, FOIL_MAKE_FAILED } foil_make_state_t;
typedef struct {
    char id[16], title[120], detail[160], track[72];
    foil_make_state_t state;
    int progress; /* 0 to 100 */
    bool heard;   /* its beginning can be listened to already */
} foil_make_t;

typedef struct {
    char id[24], name[48];
} foil_theme_t;

typedef struct {
    foil_song_t song; /* an empty id when nothing was chosen */
    bool playing, waiting, failed;
    int ms, at, count;
    bool held;   /* a hand is on the record */
    float speed; /* of the record: 1 is the song's own, less than nothing goes back */
} foil_solo_now_t;

/* Reads who the server is and starts asking it, the first time. Cheap after that. */
void foil_solo_open(void);
/* `secret` is the server's password or the code its page shows. Only the token it is traded for is kept. */
void foil_solo_pair(const char *server, const char *secret);
void foil_solo_leave(void);
/* Takes in what has arrived. NEWS: a page drawn before is out of date. ART: only a cover came. */
enum { FOIL_SOLO_NEWS = 1, FOIL_SOLO_ART = 2 };
int foil_solo_tick(void);

foil_solo_state_t foil_solo_state(void);
const char *foil_solo_error(void);
const char *foil_solo_server(void);
void foil_solo_refresh(void);
int foil_solo_count(void);
const foil_song_t *foil_solo_song(int index);
void foil_solo_like(int index);

/* The cover, `side` by `side` with round corners, or NULL when it is not here: it is then fetched.
 * Good until the next tick. */
enum { FOIL_SLEEVE = 141, FOIL_LABEL = 116 };
const lv_image_dsc_t *foil_solo_cover(const char *id);
/* Its colours with square corners, FOIL_ART_SIDE a side (core/art.h). NULL until it is here. */
const uint16_t *foil_solo_whole(const char *id);
/* The same, round, for the middle of a record. One at a time. */
const lv_image_dsc_t *foil_solo_label(const char *id);

/* Plays the list from here on. */
void foil_solo_play(int index);
void foil_solo_hear(const foil_make_t *made);
void foil_solo_toggle(void);
void foil_solo_step(int by);
void foil_solo_seek(int ms);
void foil_solo_now(foil_solo_now_t *out);
/* A hand on the record: the song goes only where it is turned, and is heard going there. `seconds` is how far
 * since the last word, `speed` how fast. Let go, it runs on from that speed and the motor takes it up again. */
bool foil_solo_grab(void);
void foil_solo_turn(float seconds, float speed);
void foil_solo_let_go(float speed);

int foil_solo_theme_count(void);
const foil_theme_t *foil_solo_theme(int index);
/* `theme` may be "" when there is an idea. `seconds` 0 leaves the length to the server. */
void foil_solo_make(const char *theme, const char *idea, int count, bool instrumental, int seconds);
int foil_solo_made_count(void);
const foil_make_t *foil_solo_made(int index);
void foil_solo_cancel(int index);
/* While a page about making is open the server is asked how far it is. */
void foil_solo_watch(bool on);

/* Songs kept on the device play without the server. One heard as a whole is kept by itself, when there is room. */
typedef struct {
    int kept, of; /* of the songs in the list */
    bool busy, roomy, any;
} foil_keeping_t;
bool foil_solo_is_kept(const char *id);
void foil_solo_keep_all(void);
void foil_solo_keep_stop(void);
/* Removes the songs kept, but not the one that is playing. */
void foil_solo_keep_drop(void);
/* Asks for the room left: for a page being drawn, not for every tick. */
void foil_solo_keeping(foil_keeping_t *out);

/* Pauses and gives the speaker back before it returns, for a game or a recording. Safe from any thread. */
void foil_solo_quiet(void);

#else
static inline void foil_solo_quiet(void) {}
#endif
