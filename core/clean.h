/* Making room: what can go, how much it is, and letting it go. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FOIL_CLEAN_TEMP,  /* halves of downloads and of writes that never ended, and lists that are fetched again */
    FOIL_CLEAN_ART,   /* posters of games that are not here, and what is told of a game: the hub has them */
    FOIL_CLEAN_LOST,  /* saves of games that are no longer here */
    FOIL_CLEAN_VOICE, /* every recording */
    FOIL_CLEAN_SAVES, /* every save */
    FOIL_CLEAN_KINDS,
} foil_clean_t;

/* Bytes of that kind; with `now` they are let go, and only what really went is counted.
   `playing`: a game is open, also a paused one. `fetching`: a game is on its way. What those two
   are using is left alone. */
uint64_t foil_clean(foil_clean_t kind, bool now, bool playing, bool fetching);
