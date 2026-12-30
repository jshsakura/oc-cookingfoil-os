/*
 * The radio: the stations it knows, the one it is tuned to and those with a star. The sound is taken in by core/stream.c;
 * a thread here asks the station where it is to be had, and brings it to the speaker.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *key;   /* what it is called in the file */
    const char *maker; /* whose it is, as it writes itself */
    const char *name;
    int mhz;           /* tenths of a megahertz in Seoul, 0 for one that is only on the net */
} foil_station_t;

/* The dial goes from here to there, in the same tenths. */
enum { FOIL_DIAL_FROM = 880, FOIL_DIAL_TO = 1080 };

/* Behind those it knows comes the one that was found elsewhere, once there is one: see foil_radio_play_found(). */
int foil_station_count(void);
const foil_station_t *foil_station(int index); /* NULL for none */

typedef struct {
    int at;         /* the station it is tuned to; there is always one */
    bool playing;   /* somebody pressed play */
    bool waiting;   /* and it is not heard yet */
    bool failed;    /* it could not be had: it stopped by itself */
    int level;      /* how loud it is right now, 0 to 100 */
    uint32_t stars; /* a bit for each */
} foil_radio_now_t;
void foil_radio_now(foil_radio_now_t *out);

/* Somebody has tuned it before: only then is it offered away from its own page. */
bool foil_radio_known(void);

/* Tunes to it and plays. Whatever else was heard is silent from then on. */
void foil_radio_play(int index);
/* One that is not in the list: it takes the place behind the last, instead of the one that was there, until the device
 * starts again. `maker` is a few letters for its tile. False when the address is none that may be asked. From the
 * interface's thread alone. */
bool foil_radio_play_found(const char *name, const char *maker, const char *url);
/* The address of the one that was found, kept over a restart; false when there is none or it is longer than that. */
bool foil_radio_found(char *url, size_t size);
void foil_radio_toggle(void);
/* To the next one or the one before. From one with a star it goes round those with a star, when there are several. While
 * it is silent it stays so. */
void foil_radio_step(int by);
void foil_radio_star(int index); /* the one that was found gathers with those of the whole world: radio_find.h */
/* The needle was put on it: played when the radio plays, else only kept. */
void foil_radio_tune(int index);
/* A hand has the needle beside the station it is tuned to, this far, 0 to 100: so much of the sound is the hiss of an
 * empty place. */
void foil_radio_between(int off);
/* The needle passes a station: a small knock. */
void foil_radio_notch(void);

/* Stops, and gives the speaker and the stream back before it returns. Safe from any thread. */
void foil_radio_quiet(void);
