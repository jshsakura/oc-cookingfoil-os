/*
 * News: feeds (RSS, Atom) of the person's own choosing, read by the device itself. Only the tablet has it.
 *
 * A feed is given as an address, or as the address of a site that names one. They are kept in
 * <data>/config/feeds.txt, a line each, and asked for again every half hour. All of this is for the
 * interface's thread; what arrived is taken over in foil_feed_tick(), and a pointer holds until the next one.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef FOIL_TABLET

enum { FOIL_FEEDS = 8, FOIL_FEED_STORIES = 10 };

typedef enum { FOIL_FEED_WAITING, FOIL_FEED_READY, FOIL_FEED_NOT_ONE, FOIL_FEED_AWAY } foil_feed_state_t;
typedef struct {
    char url[300], name[64];
    foil_feed_state_t state;
} foil_feed_t;

typedef struct {
    const char *title, *text, *link;
    const char *art; /* what its picture is filed under, for foil_art(); "" when it has none */
    int64_t when;    /* seconds since 1970, 0 when it does not say */
    int feed;
} foil_story_t;

/* Reads which ones there are, the first time. */
void foil_feed_open(void);
int foil_feed_count(void);
const foil_feed_t *foil_feed(int index);
/* False when there are as many as there can be, or it is no address. "https://" may be left out. */
bool foil_feed_add(const char *address);
void foil_feed_remove(int index);
/* Asks all of them again now. */
void foil_feed_refresh(void);
/* The stories of all feeds, the newest first. */
int foil_story_count(void);
bool foil_story(int index, foil_story_t *out);
/* The picture of this one is wanted. Nothing happens when it is here or known to be missing. */
void foil_story_art_want(int index);
/* It is asked for or on its way. `art` is that of the story. */
bool foil_story_art_waiting(const char *art);
/* True when something changed. */
bool foil_feed_tick(void);
/* Goes up with every change and every picture. */
int foil_feed_seen(void);

/* The hub's games in two short rows, whatever is open in the store: the newest there, and the best rated. */
#include "hub.h"
typedef enum { FOIL_ROW_NEW, FOIL_ROW_BEST, FOIL_ROWS } foil_row_t;
enum { FOIL_ROW_GAMES = 9 };
/* Says it is on the glass, which keeps it fresh. */
void foil_row_want(foil_row_t row);
int foil_row_count(foil_row_t row);
const foil_store_item_t *foil_row_item(foil_row_t row, int index);
/* Goes up when a row changed. */
int foil_row_seen(void);
/* Makes the row the store's own list, so that one of its games can be opened. False while a game is on its way. */
bool foil_row_lay(foil_row_t row);

#endif
