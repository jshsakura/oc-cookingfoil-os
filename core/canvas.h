/*
 * Drawing for programs that own the whole glass: shapes with soft edges, pictures kept as
 * runs of colour, and baked letters, all into one RGB565 picture (native byte order).
 * Everything is cut to the canvas, whatever the numbers.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t *px; /* NULL: drawing does nothing */
    int w, h;
    int x0, y0, x1, y1; /* where drawing may land */
} foil_canvas_t;

void foil_canvas_clip(foil_canvas_t *c, int x, int y, int w, int h);
/* A filled box with corners of radius r; a disc is one whose radius is half its side. */
void foil_canvas_box(const foil_canvas_t *c, int x, int y, int w, int h, int r, uint16_t color, int alpha);
/* The edge of such a box, t thick, drawn inwards. */
void foil_canvas_frame(const foil_canvas_t *c, int x, int y, int w, int h, int r, int t, uint16_t color);
void foil_canvas_triangle(const foil_canvas_t *c, int x0, int y0, int x1, int y1, int x2, int y2, uint16_t color);
/* A part of a ring, clockwise; r0 = 0 is a slice. Kept as what its rows are reckoned from. */
typedef struct {
    float x, y, r0, r1;
    float from_s, from_c, to_s, to_c; /* the sines of the two ends */
    bool is_whole, is_over;           /* no ends; more than half of it */
} foil_arc_t;
/* The middle and the radii in 16ths of a dot, the ends in 64ths of a degree from the top. False: nothing to draw. */
bool foil_arc(foil_arc_t *a, int x, int y, int r0, int r1, int from, int to);
void foil_canvas_arc(const foil_canvas_t *c, const foil_arc_t *a, uint16_t color);
void foil_canvas_line(const foil_canvas_t *c, int x0, int y0, int x1, int y1, int t, uint16_t color);

/* A sheet of pictures (tools/foil/pictures.py writes them; the layout is described there). */
typedef struct foil_picture foil_picture_t;
/* Takes `data`, made by foil_big_alloc(), and frees it, also when it is no good (NULL). */
foil_picture_t *foil_picture_open(uint8_t *data, size_t size);
void foil_picture_close(foil_picture_t *p);
int foil_picture_frames(const foil_picture_t *p);
void foil_picture_size(const foil_picture_t *p, int *w, int *h);
/* `scale` is whole. `tint` is a colour for all of it, or -1 for its own. */
void foil_canvas_picture(const foil_canvas_t *c, const foil_picture_t *p, int frame, int x, int y, int scale, bool flip, int tint);

/* Letters of one size (tools/foil/letters.py). */
typedef struct foil_letters foil_letters_t;
foil_letters_t *foil_letters_open(uint8_t *data, size_t size);
void foil_letters_close(foil_letters_t *f);
int foil_letters_height(const foil_letters_t *f);
/* From the top of a line: where the highest of them begins, and the row below the lowest. */
void foil_letters_reach(const foil_letters_t *f, int *over, int *under);
/* The width of the first line of `text`. */
int foil_letters_width(const foil_letters_t *f, const char *text, int scale);
/* A line break starts a new line below. */
void foil_canvas_text(const foil_canvas_t *c, const foil_letters_t *f, const char *text, int x, int y, int scale, uint16_t color);
