/* What of a picture the glass does not show yet, without keeping a second picture to compare with: for every
 * FOIL_SEEN_DOTS dots of a row one number made out of them is kept. Reading and writing a copy took the round board
 * longer than sending the dots. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

enum { FOIL_SEEN_DOTS = 16 };
static inline int foil_seen_marks(int w) { return (w + FOIL_SEEN_DOTS - 1) / FOIL_SEEN_DOTS; }

/* Looks at the dots *from..*to of a row `w` wide, whose numbers are `marks`, and keeps the new ones. False: nothing
 * there is new. Otherwise *from..*to becomes what has to be sent; with `all` that is everything looked at. */
bool foil_seen_row(uint32_t *marks, const uint16_t *row, int w, bool all, int *from, int *to);

/* Dots as the panel takes them, the high byte first. */
void foil_seen_turn(uint16_t *to, const uint16_t *from, int n);
