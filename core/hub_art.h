/*
 * Fetching posters from the hub, one at a time and only when the network thread has
 * nothing better to do. The interface says what it would like to show; core/art.h keeps
 * what arrives.
 */
#pragma once

#include <stdbool.h>

/* A key longer than this is not fetched; the game files of the store are shorter. */
#define FOIL_ART_KEY 112

/*
 * The interface would show this poster if it had it. `key` is what foil_art() is asked
 * with, `game_id` the hub's id of the game. Nothing happens when the poster is on disk,
 * already asked for, or known since this start to be missing on the hub. The newest
 * wish is fetched first and asking again moves a wish to the front; of more than
 * sixteen waiting, the oldest is dropped (the screen asks again when it is next built).
 * Call from the interface's thread; it never waits for the network.
 */
void foil_art_want(const char *key, const char *game_id);

/*
 * For the network thread's loop, when nothing else is wanted and with the hub's lock NOT
 * held: fetches at most one poster and stores it. True when it used the network. Does
 * nothing unless Wi-Fi is up and the hub is paired and answering.
 */
bool step_art(void);

/* Counts up each time a new poster has landed on disk, so the interface can redraw. */
int foil_art_arrivals(void);

/* True while the poster is asked for and not yet answered, so the interface can show it is coming. */
bool foil_art_waiting(const char *key);
