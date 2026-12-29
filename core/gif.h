/* The moving pictures a person put into the photos folder; rust/paint/src/gif.rs reads what is in one. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* How many there are, by name; looked up anew when `look` is set. */
int foil_gif_count(bool look);
const char *foil_gif_name(int i);
/* Brings one in on a thread of its own. The same again costs nothing; NULL gives the room back. */
void foil_gif_want(const char *name);
/* What was asked for, or NULL while it comes. foil_gif_failed(): it will not. */
const uint8_t *foil_gif(size_t *size);
bool foil_gif_failed(void);
/* Deletes the i-th for good and counts again. False while one is being read, or when it could not be. */
bool foil_gif_drop(int i);
