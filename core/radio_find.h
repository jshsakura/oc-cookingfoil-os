/*
 * Stations of the whole world: a public list (radio-browser) is asked by kind or by name, and what this machine can
 * play of the answer is kept, the stations of one country together. Those with a star stay in a file.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    FOIL_FIND_MOST = 30,  /* stations of one answer */
    FOIL_FIND_STARS = 16,
    FOIL_FIND_URL = 512,  /* a longer address is one with a pass in it */
};

typedef struct foil_found {
    char id[40];      /* the list's own number for it, or "" for one it has no number for */
    char name[64];
    char country[3];  /* two capitals, or "" when the list does not know */
    bool hls;
    char url[FOIL_FIND_URL];
} foil_found_t;

/* The kinds that can be picked before anything is typed: Korea, lofi, jazz, classical, ambient. */
enum { FOIL_FIND_PICKS = 5 };
const char *foil_radio_find_pick_name(int pick); /* in English, a key for the words of the interface; NULL for none */

typedef enum {
    FOIL_FIND_IDLE,
    FOIL_FIND_ASKING,
    FOIL_FIND_DONE,   /* there are some */
    FOIL_FIND_NONE,   /* the list answered, and has nothing this machine plays */
    FOIL_FIND_FAILED, /* the list did not answer, or not with a list */
} foil_find_state_t;

/* Both begin anew and return at once; what was asked before is given up. Nothing typed is the first kind. The first
 * kind is kept in a file: it is there at once, also without the list, and is asked for anew once a day. */
void foil_radio_find_pick(int pick);
/* Those whose name it is come first, those whose kind it is after them. */
void foil_radio_find_text(const char *typed);

foil_find_state_t foil_radio_find_state(void);
/* What was found, Korea first, then the country with the most, those of no country last; within one, the most
 * listened to first. While it is asking there are none. */
int foil_radio_find_count(void);
bool foil_radio_find_at(int index, foil_found_t *out);

/* Those with a star, the newest last. */
int foil_radio_find_stars(void);
bool foil_radio_find_star_at(int index, foil_found_t *out);
bool foil_radio_find_starred(const foil_found_t *station);
/* Gives it a star or takes it away. False when all the stars are given. */
bool foil_radio_find_star(const foil_found_t *station);

/* Those that were listened to, the last one first. foil_radio_find_listened() puts one in front of them. */
enum { FOIL_FIND_PASTS = 6 };
int foil_radio_find_pasts(void);
bool foil_radio_find_past_at(int index, foil_found_t *out);
void foil_radio_find_listened(const foil_found_t *station);

/* A station from the address somebody typed, called as the place it comes from; without "http" in front it is meant
 * over https. False when it is none that may be asked. */
bool foil_radio_find_address(const char *typed, foil_found_t *out);

/* The station that was asked for cannot be had: the one behind it in what was found, or among those with a star, is
 * to be tried instead. False after four in a row, and when there is no other. */
bool foil_radio_find_blocked(const char *url, bool starred, foil_found_t *next);
/* One of them is heard: the four are counted anew. */
void foil_radio_find_heard(void);

/* One piece of the list's answer after the other; used by the thread here, and by the tests. */
typedef struct {
    foil_found_t *out;
    int most, count;
    int depth;      /* of brackets and braces */
    bool text, escape, bad, ended, long_one;
    size_t size;
    char one[6144]; /* a station as the list writes it */
} foil_find_read_t;
void foil_find_read_begin(foil_find_read_t *r, foil_found_t *out, int most, int count);
/* False when it is no list: nothing more is to be read. */
bool foil_find_read(foil_find_read_t *r, const uint8_t *data, size_t size);
/* Puts the countries together, in place. */
void foil_find_group(foil_found_t *all, int count);
