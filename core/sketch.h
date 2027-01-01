/*
 * What a program draws is written down first and then drawn strip by strip, all that lies in a strip before the next:
 * so it is painted over where the chip is quick, and not in the far memory, and both cores take strips at the same
 * time. What comes out is to the dot what drawing at once would give.
 *
 * Of one thread, for one canvas at a time.
 */
#pragma once

#include "canvas.h"

/* From here on all goes to `px`, `w` by `h`. */
void foil_sketch_begin(uint16_t *px, int w, int h);
/* Everything is there. */
void foil_sketch_end(void);
/* All so far is there: before something goes that it was drawn with. */
void foil_sketch_settle(void);

void foil_sketch_clip(int x, int y, int w, int h);
void foil_sketch_box(int x, int y, int w, int h, int r, uint16_t color, int alpha);
void foil_sketch_frame(int x, int y, int w, int h, int r, int t, uint16_t color);
void foil_sketch_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color);
void foil_sketch_arc(const foil_arc_t *arc, uint16_t color);
void foil_sketch_line(int x0, int y0, int x1, int y1, int t, uint16_t color);
void foil_sketch_picture(const foil_picture_t *p, int frame, int x, int y, int scale, bool flip, int tint);
void foil_sketch_text(const foil_letters_t *f, const char *text, int x, int y, int scale, uint16_t color);

/* Called before the first dot changes, every time; NULL: nobody has to know. */
extern void (*foil_sketch_before)(void);
/* Runs it on both cores and returns when both are done; NULL: on this one alone. */
extern void (*foil_sketch_both)(void (*work)(void *), void *ctx);
