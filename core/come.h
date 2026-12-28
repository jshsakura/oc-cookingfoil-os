/*
 * How the next screen of the round device comes in. It is drawn unseen first; the panel remembers what it shows, so
 * after that only what comes into sight is sent, and each place once. That is why it moves at the full pace on a
 * processor that could never draw both screens again and again.
 *
 * This holds only the shapes. A port hands over how to send a piece.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    FOIL_COME_OPEN,  /* a circle grows out of a place */
    FOIL_COME_CLOSE, /* the old screen draws together into it */
    FOIL_COME_LEFT, FOIL_COME_RIGHT, FOIL_COME_UP, FOIL_COME_DOWN, /* the new one moves this way, over the old */
} foil_come_how_t;

typedef struct {
    foil_come_how_t how;
    int side, x, y; /* of the glass; the place */
    int far;        /* the way there is to go */
    int at;         /* and how much of it was gone */
    int edge;       /* the circle that parts the two screens now; -1 for none, and then nothing is bright */
} foil_come_t;

/* What was at from_x, from_y of the new screen goes to x, y; then foil_come_bright() tells what to paint over. */
typedef void foil_come_piece_t(void *ctx, int x, int y, int w, int h, int from_x, int from_y);

enum { FOIL_COME_BAND = 4, FOIL_COME_SHEET = 24, FOIL_COME_RIM = 3 };
#define FOIL_COME_MS 320
#define FOIL_COME_BRIGHT 0xfe07 /* the rim, the butter of the interface */

static inline int foil_come_root(int v)
{
    if (v <= 0) return 0;
    int r = 1 << ((32 - __builtin_clz((unsigned) v) + 1) / 2);
    for (int next = (r + v / r) / 2; next < r; next = (r + v / r) / 2) r = next;
    return r;
}

/* Where a circle meets the rows y to y + h, at the widest of them or the narrowest, kept within the glass and on even
 * pixels. */
static inline void foil_come_chord(const foil_come_t *c, int r, int y, int h, bool widest, int *x1, int *x2)
{
    const int half = c->side / 2, last = y + h - 1;
    /* The glass itself, where it is widest in these rows. */
    const int off = y >= half ? y - half : last < half ? half - last : 0;
    const int glass = foil_come_root(half * half - off * off) + 2;
    const int above = c->y - y, below = last - c->y;
    const int near = above < 0 ? -above : below < 0 ? -below : 0, away = above > below ? above : below, dy = widest ? near : away;
    const int reach = r > 0 && dy < r ? foil_come_root(r * r - dy * dy) : -1;
    int a = c->x - reach, b = c->x + reach;
    if (a < half - glass) a = half - glass;
    if (b > half + glass) b = half + glass;
    if (a < 0) a = 0;
    if (b > c->side) b = c->side;
    if (widest) a &= ~1, b = (b + 1) & ~1;
    else a = (a + 1) & ~1, b &= ~1;
    if (reach < 0 || a >= b) a = b = c->x & ~1;
    *x1 = a, *x2 = b;
}

/* Half of what row y has of a circle, -1 for nothing. */
static inline int foil_come_reach(const foil_come_t *c, int r, int y)
{
    const int dy = y - c->y;
    return r > 0 && dy * dy < r * r ? foil_come_root(r * r - dy * dy) : -1;
}

/* The part of row y, from x on and w wide, that is the bright rim: one piece on the left and one on the right, either
 * may be empty. As places in the row, from x1 to x2 and from x3 to x4. What a piece holds past the rim, for it is cut in
 * steps, is the new screen, whose ground is that of the old one. */
static inline void foil_come_bright(const foil_come_t *c, int y, int x, int w, int bright[4])
{
    bright[0] = bright[1] = bright[2] = bright[3] = 0;
    if (c->edge < 0) return;
    const int inner = foil_come_reach(c, c->how == FOIL_COME_OPEN ? c->edge : c->edge - FOIL_COME_RIM, y);
    const int outer = foil_come_reach(c, c->how == FOIL_COME_OPEN ? c->edge + FOIL_COME_RIM : c->edge, y);
    if (outer < 0) return;
    const int at[4] = {c->x - outer, inner < 0 ? c->x : c->x - inner, inner < 0 ? c->x : c->x + inner, c->x + outer};
    for (int i = 0; i < 4; i++) bright[i] = at[i] - x < 0 ? 0 : at[i] - x > w ? w : at[i] - x;
}

static inline void foil_come_begin(foil_come_t *c, foil_come_how_t how, int side, int x, int y)
{
    *c = (foil_come_t) {.how = how, .side = side, .x = x < 0 ? 0 : x >= side ? side - 1 : x, .y = y < 0 ? 0 : y >= side ? side - 1 : y};
    const int dx = c->x - side / 2, dy = c->y - side / 2;
    c->far = how <= FOIL_COME_CLOSE ? side / 2 + foil_come_root(dx * dx + dy * dy) + 6 : side;
}

/* All between two circles, rows by rows, on the left and on the right. */
static inline void foil_come_ring(const foil_come_t *c, int small, int big, foil_come_piece_t *piece, void *ctx)
{
    for (int y = 0; y < c->side; y += FOIL_COME_BAND) {
        const int h = c->side - y < FOIL_COME_BAND ? c->side - y : FOIL_COME_BAND;
        int a, b, in_a, in_b;
        foil_come_chord(c, big, y, h, true, &a, &b);
        if (a >= b) continue;
        foil_come_chord(c, small, y, h, false, &in_a, &in_b);
        if (in_a >= in_b) in_a = in_b = b;
        if (a < in_a) piece(ctx, a, y, in_a - a, h, a, y);
        if (in_b < b) piece(ctx, in_b, y, b - in_b, h, in_b, y);
    }
}

/* Shows it as far as `part` of a thousand; the last call says 1000. It starts fast and settles. */
static inline void foil_come_step(foil_come_t *c, int part, foil_come_piece_t *piece, void *ctx)
{
    if (part > 1000) part = 1000;
    const int64_t left = 1000 - part;
    int to = part >= 1000 ? c->far : (int) (c->far - c->far * left * left * left / 1000000000);
    if (c->how > FOIL_COME_CLOSE) to &= ~1;
    if (to <= c->at) return;
    const int s = c->side;
    c->edge = -1;
    if (c->how == FOIL_COME_OPEN) {
        if (to < c->far) c->edge = to;
        foil_come_ring(c, c->at, to < c->far ? to + FOIL_COME_RIM : to, piece, ctx);
    } else if (c->how == FOIL_COME_CLOSE) {
        const int was = c->far - c->at, is = c->far - to;
        if (is > 0) c->edge = is;
        foil_come_ring(c, is > FOIL_COME_RIM ? is - FOIL_COME_RIM : 0, was, piece, ctx);
    } else {
        /* All of the new sheet that is in sight, for it has moved. */
        const int hidden = s - to;
        const bool across = c->how == FOIL_COME_LEFT || c->how == FOIL_COME_RIGHT;
        const int x = c->how == FOIL_COME_LEFT ? hidden : 0, y = c->how == FOIL_COME_UP ? hidden : 0;
        const int from_x = c->how == FOIL_COME_RIGHT ? hidden : 0, from_y = c->how == FOIL_COME_DOWN ? hidden : 0;
        const int w = across ? to : s, h = across ? s : to;
        for (int row = 0; row < h; row += FOIL_COME_SHEET) {
            const int rows = h - row < FOIL_COME_SHEET ? h - row : FOIL_COME_SHEET;
            piece(ctx, x, y + row, w, rows, from_x, from_y + row);
        }
    }
    c->at = to;
}
