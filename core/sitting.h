#pragma once
#include <stdbool.h>

/*
 * Leaving a game without saving goes back to where the sitting began. So the spot as it was stays beside the new one
 * ("x.spot.was") until the game is closed. It is set aside by its name when the first new one is written, and never
 * copied: a copy made every opening wait for seconds on a slow storage.
 */
void foil_sitting_begin(const char *save); /* also brings back what a cut in power left aside */
void foil_sitting_store(void);             /* just before a spot is written */
void foil_sitting_stored(void);            /* after it, whether it went well or not */
void foil_sitting_end(bool keep);
