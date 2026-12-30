/*
 * The music on the device: MP3, Opus, FLAC and WAV files in the folder `music`, beside the games and on the card. Its
 * owner puts them there, or the store does. A board without a player (FOIL_MUSIC) has foil_music_quiet() alone, and it
 * does nothing.
 *
 * Threads. One looks for songs and unpacks covers, one takes the sound in, one plays it. Everything here is for the
 * interface's thread, except foil_music_quiet(). What was found is taken over in foil_music_tick(), so a pointer
 * from here holds until the next one.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#if defined FOIL_TABLET && !defined FOIL_MUSIC
#define FOIL_MUSIC 1
#endif
#ifdef FOIL_MUSIC

#include "lvgl.h"

typedef struct {
    char id[24], title[120], artist[80];
    int seconds;
    bool cover;
    uint8_t kind;      /* foil_tune_kind_t */
    uint8_t grain;     /* a place in the file may only be so many bytes from `head`, 0 for any */
    uint32_t head;     /* where the sound begins in the file, as far as it is known */
    uint32_t a_second; /* bytes of it, 0 when that is only learnt by playing */
} foil_song_t;
typedef enum { FOIL_TUNE_MP3, FOIL_TUNE_WAV, FOIL_TUNE_FLAC, FOIL_TUNE_OPUS, FOIL_TUNE_AAC } foil_tune_kind_t;

typedef struct {
    foil_song_t song; /* an empty id when nothing was chosen */
    bool playing, waiting, failed;
    int ms, at, count;
    bool held;   /* a hand is on the record */
    float speed; /* of the record: 1 is the song's own, less than nothing goes back */
    float pitch; /* what the motor is set to */
} foil_music_now_t;

/* Starts looking for songs, the first time. Cheap after that. */
void foil_music_open(void);
/* Looks again: a card was put in, or files were added. */
void foil_music_refresh(void);
/* True when it has looked, whatever it found. */
bool foil_music_ready(void);
/* Takes in what has arrived. NEWS: a page drawn before is out of date. ART: only a cover came. */
enum { FOIL_MUSIC_NEWS = 1, FOIL_MUSIC_ART = 2 };
int foil_music_tick(void);
int foil_music_count(void);
const foil_song_t *foil_music_song(int index);
/* The place in the list of the file of this name, or -1. */
int foil_music_find(const char *file);

/* The cover, `side` by `side` with round corners, or NULL when it is not here: it is then unpacked.
 * Good until the next tick. */
enum { FOIL_SLEEVE = 141, FOIL_LABEL = 116 };
const lv_image_dsc_t *foil_music_cover(const char *id);
/* Its colours with square corners, FOIL_ART_SIDE a side (core/art.h). NULL until it is here. */
const uint16_t *foil_music_whole(const char *id);
/* The same, round, for the middle of a record. One at a time. */
const lv_image_dsc_t *foil_music_label(const char *id);

#if !defined FOIL_TABLET || FOIL_TABLET != 2
/* The same large and square, FOIL_DISC a side, for the record that fills the round glass. One at a time; NULL when there
 * is none or it is not here yet. */
enum { FOIL_DISC = 224 };
const uint16_t *foil_music_disc(const char *id);
#endif
/* Is it known that this song has no cover that can be shown? */
bool foil_music_bare(const char *id);

/* Plays the list from here on. */
void foil_music_play(int index);
void foil_music_toggle(void);
void foil_music_step(int by);
void foil_music_seek(int ms);
void foil_music_now(foil_music_now_t *out);
/* A hand on the record: the song goes only where it is turned, and is heard going there. `seconds` is how far
 * since the last word, `speed` how fast. Let go, it runs on from that speed and the motor takes it up again. */
bool foil_music_grab(void);
void foil_music_turn(float seconds, float speed);
void foil_music_let_go(float speed);

/* How fast the motor turns: 1 is the song's own, FOIL_PITCH to either side of it. */
#define FOIL_PITCH 0.08f
void foil_music_pitch(float pitch);
/* The needle is off the record while it is changed: the song that is to play waits until it is told `false`. */
void foil_music_lift(bool lifted);

/* Called before a song is heard, and with foil_music_quiet(): whoever else plays by itself goes silent then (core/radio.c).
 * NULL while there is nobody. */
extern void (*foil_music_comes)(void);
/* Pauses and gives the speaker back before it returns, for a game or a recording. Safe from any thread. */
void foil_music_quiet(void);
/* The same, and what the player holds in memory is given back too: a game needs it. It is taken anew for the next song,
 * which then begins from its start. */
void foil_music_drop(void);

#else
static inline void foil_music_quiet(void) {}
static inline void foil_music_drop(void) {}
#endif
