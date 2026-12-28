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
    FOIL_COME_OPEN,  /* what was pressed grows until it is the glass */
    FOIL_COME_CLOSE, /* the old screen draws together into it */
    FOIL_COME_LEFT, FOIL_COME_RIGHT, FOIL_COME_UP, FOIL_COME_DOWN, /* the new one moves this way, over the old */
} foil_come_how_t;

typedef struct {
    foil_come_how_t how;
    int side;       /* of the glass */
    int x1, x2, y, r; /* what was pressed, as a bar with round ends: from the middle of one end to that of the other */
    int far;        /* the way there is to go */
    int at;         /* and how much of it was gone */
} foil_come_t;

/* What was at from_x, from_y of the new screen goes to x, y. */
typedef void foil_come_piece_t(void *ctx, int x, int y, int w, int h, int from_x, int from_y);

enum { FOIL_COME_BAND = 4, FOIL_COME_SHEET = 24 };
/* Going back is quicker than going in. */
static inline int foil_come_ms(foil_come_how_t how) { return how == FOIL_COME_CLOSE ? 200 : 260; }

static inline int foil_come_root(int v)
{
    if (v <= 0) return 0;
    int r = 1 << ((32 - __builtin_clz((unsigned) v) + 1) / 2);
    for (int next = (r + v / r) / 2; next < r; next = (r + v / r) / 2) r = next;
    return r;
}

/* Where the bar, grown so far, meets the rows y to y + h, at the widest of them or the narrowest, kept within the glass
 * and on even pixels. Nothing of it at 0; at `far` it is all of the glass. */
static inline void foil_come_chord(const foil_come_t *c, int grown, int y, int h, bool widest, int *x1, int *x2)
{
    const int half = c->side / 2, last = y + h - 1;
    /* The glass itself, where it is widest in these rows. */
    const int off = y >= half ? y - half : last < half ? half - last : 0;
    const int glass = foil_come_root(half * half - off * off) + 2;
    const int r = c->r + (half + 6 - c->r) * grown / c->far, middle = c->y + (half - c->y) * grown / c->far;
    const int above = middle - y, below = last - middle;
    const int near = above < 0 ? -above : below < 0 ? -below : 0, away = above > below ? above : below, dy = widest ? near : away;
    *x1 = *x2 = half & ~1;
    if (grown <= 0 || dy >= r) return;
    const int reach = foil_come_root(r * r - dy * dy);
    int a = c->x1 + (half - c->x1) * grown / c->far - reach, b = c->x2 + (half - c->x2) * grown / c->far + reach;
    if (a < half - glass) a = half - glass;
    if (b > half + glass) b = half + glass;
    if (a < 0) a = 0;
    if (b > c->side) b = c->side;
    if (widest) a &= ~1, b = (b + 1) & ~1;
    else a = (a + 1) & ~1, b &= ~1;
    if (a < b) *x1 = a, *x2 = b;
}

/* The box is what was pressed; the four directions do not ask for it. */
static inline void foil_come_begin(foil_come_t *c, foil_come_how_t how, int side, int x1, int y1, int x2, int y2)
{
    const int half = side / 2, w = x2 - x1, h = y2 - y1;
    int r = (w < h ? w : h) / 2;
    r = r < 12 ? 12 : r > half ? half : r;
    /* It has to lie within the glass, for it only grows. */
    const int room = half + 4 - r;
    int y = (y1 + y2) / 2 - half;
    y = y < -room ? -room : y > room ? room : y;
    const int wide = foil_come_root(room * room - y * y);
    int a = x1 + r - half, b = x2 - r - half;
    if (a > b) a = b = (a + b) / 2;
    a = a < -wide ? -wide : a > wide ? wide : a;
    b = b < -wide ? -wide : b > wide ? wide : b;
    *c = (foil_come_t) {.how = how, .side = side, .x1 = half + a, .x2 = half + b, .y = half + y, .r = r, .far = side};
}

/* All between two sizes of it, rows by rows, on the left and on the right. */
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
    if (c->how == FOIL_COME_OPEN) {
        foil_come_ring(c, c->at, to, piece, ctx);
    } else if (c->how == FOIL_COME_CLOSE) {
        foil_come_ring(c, c->far - to, c->far - c->at, piece, ctx);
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
