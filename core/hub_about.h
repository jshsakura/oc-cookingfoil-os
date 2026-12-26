/*
 * What the hub knows about one game: who made it, when, what kind it is, and a few words.
 * For a game on this device the answer is kept as JSON in <data>/info, so its page reads
 * the same without a network.
 */
#pragma once

#include <stdbool.h>

typedef struct {
    char developer[48], genres[72], text[1400];
    char version[33], chip[26]; /* homebrew; the chip of firmware */
    int released; /* YYYYMMDD, YYYY0000 for a year alone, 0 when nobody knows */
    int players, rating; /* rating out of 100; 0 for neither known */
} foil_about_t;

/* Asks for one game. `id` is the hub's, or "" to find the game by its name and file. */
void foil_about_open(const char *file, const char *id, const char *name);
/* Copies out what is known; true while the rest is still on its way. */
bool foil_about_read(foil_about_t *out);
/* Goes up each time an answer lands. */
int foil_about_seen(void);
/* The game has arrived on the device: what was read about it stays with it. */
void foil_about_keep(const char *file);
/* For the network thread of hub.c. */
void step_about(void);
