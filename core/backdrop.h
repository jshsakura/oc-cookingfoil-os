/*
 * A person's own picture behind the clock: a photo or a moving GIF out of the photos folder, cut to a square.
 * A thread of its own unpacks it, so the finger never waits for it. For the interface's thread.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* How many there are, by name; looked up anew when `look` is set. */
int foil_backdrop_count(bool look);
const char *foil_backdrop_name(int i);
int foil_backdrop_find(const char *name); /* -1 when it is not there */

/* Shows one, `side` dots square. The same again goes on where it was; still, only its first picture is made. */
void foil_backdrop_open(const char *name, int side, bool still);
void foil_backdrop_close(void);
/* The newest picture, or NULL when there is none since the last time. It holds until the next one is handed out. */
const uint16_t *foil_backdrop_new(void);
/* The one handed out last, or NULL. */
const uint16_t *foil_backdrop_now(void);
bool foil_backdrop_failed(void);
