/*
 * How the next screen of the round device comes in: it spreads out of what was pressed, with a wide soft edge in which
 * the one before goes over into it. Both pictures are kept for that long; each step sends only where they mix, or have
 * mixed since the last one.
 *
 * This holds only the shapes and the mixing. A port hands over how to send a piece.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int side;         /* of the glass */
    int x1, x2, y, r; /* what was pressed, as a bar with round ends: from the middle of one end to that of the other */
    int at;           /* how far it has grown, of a thousand */
    bool let_go;      /* the finger that asked for it has gone */
} foil_come_t;

/* A piece of the glass is to be mixed, row by row with foil_come_row(), and sent. */
typedef void foil_come_piece_t(void *ctx, int x, int y, int w, int h);

enum { FOIL_COME_BAND = 16, FOIL_COME_SOFT = 64, FOIL_COME_MS = 260 };

static inline int foil_come_root(int v)
{
    if (v <= 0) return 0;
    int r = 1 << ((32 - __builtin_clz((unsigned) v) + 1) / 2);
    for (int next = (r + v / r) / 2; next < r; next = (r + v / r) / 2) r = next;
    return r;
}

/* The bar as large as it is then. Within `core` all is new, beyond `r` nothing is. */
typedef struct { int x1, x2, y, core, r; } foil_come_bar_t;
static inline foil_come_bar_t foil_come_bar(const foil_come_t *c, int grown)
{
    const int half = c->side / 2, r = c->r + (half + 6 + FOIL_COME_SOFT - c->r) * grown / 1000;
    return (foil_come_bar_t) {c->x1 + (half - c->x1) * grown / 1000, c->x2 + (half - c->x2) * grown / 1000, c->y + (half - c->y) * grown / 1000,
                              r > FOIL_COME_SOFT ? r - FOIL_COME_SOFT : 0, r};
}

/* Where a bar of this radius meets the rows y to y + h, at the widest of them or the narrowest, kept within the glass and
 * on even pixels. */
static inline void foil_come_chord(const foil_come_t *c, const foil_come_bar_t *bar, int r, int y, int h, bool widest, int *x1, int *x2)
{
    const int half = c->side / 2, last = y + h - 1;
    /* The glass itself, where it is widest in these rows. */
    const int off = y >= half ? y - half : last < half ? half - last : 0;
    const int glass = foil_come_root(half * half - off * off) + 2;
    const int above = bar->y - y, below = last - bar->y;
    const int near = above < 0 ? -above : below < 0 ? -below : 0, away = above > below ? above : below, dy = widest ? near : away;
    *x1 = *x2 = half & ~1;
    if (dy >= r) return;
    const int reach = foil_come_root(r * r - dy * dy);
    int a = bar->x1 - reach, b = bar->x2 + reach;
    if (a < half - glass) a = half - glass;
    if (b > half + glass) b = half + glass;
    if (a < 0) a = 0;
    if (b > c->side) b = c->side;
    if (widest) a &= ~1, b = (b + 1) & ~1;
    else a = (a + 1) & ~1, b &= ~1;
    if (a < b) *x1 = a, *x2 = b;
}

/* The columns of a piece `w` by `h` in which the two pictures differ, kept even: the rest is on the glass already. As
 * foil_come_row() has them, `down` leads to the next row. False when it is all the same. */
static inline bool foil_come_trim(const uint16_t *before, const uint16_t *next, int step, int down, int w, int h, int *first, int *count)
{
    int a = w, b = 0;
    for (int y = 0; y < h; y++, before += down, next += down) {
        int x = 0;
        while (x < a && before[x * step] == next[x * step]) x++;
        if (x < a) a = x;
        for (x = w; x > b && before[(x - 1) * step] == next[(x - 1) * step]; x--) {}
        if (x > b) b = x;
    }
    a &= ~1, b = (b + 1) & ~1;
    *first = a, *count = b - a;
    return a < b;
}

/* `w` pixels of row y from x on, out of the picture before and the next one, whose pixels lie `step` apart; those of `to`
 * lie `along` apart. `swapped`: all with their bytes the way a panel has them. */
static inline void foil_come_row(const foil_come_t *c, int x, int y, int w, uint16_t *to, int along, const uint16_t *before, const uint16_t *next, int step, bool swapped)
{
    const foil_come_bar_t bar = foil_come_bar(c, c->at);
    const int dy = (y - bar.y) * (y - bar.y), out = bar.r * bar.r, in = bar.core * bar.core;
    const uint32_t both = 0x07e0f81f, part = (32u << 16) / (uint32_t) (out > in ? out - in : 1);
    for (int i = 0; i < w; i++, x++, to += along, before += step, next += step) {
        const int dx = x < bar.x1 ? bar.x1 - x : x > bar.x2 ? x - bar.x2 : 0, d = dx * dx + dy;
        if (d <= in || *before == *next) {
            *to = *next;
            continue;
        }
        const uint32_t mix = d >= out ? 0 : ((uint32_t) (out - d) * part + 0x8000) >> 16;
        const uint16_t a = swapped ? __builtin_bswap16(*before) : *before, b = swapped ? __builtin_bswap16(*next) : *next;
        const uint32_t v = ((((a | (uint32_t) a << 16) & both) * (32 - mix) + ((b | (uint32_t) b << 16) & both) * mix + 0x02008010) >> 5) & both;
        const uint16_t is = (uint16_t) (v | v >> 16);
        *to = swapped ? __builtin_bswap16(is) : is;
    }
}

/* The box is what was pressed. */
static inline void foil_come_begin(foil_come_t *c, int side, int x1, int y1, int x2, int y2)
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
    *c = (foil_come_t) {.side = side, .x1 = half + a, .x2 = half + b, .y = half + y, .r = r};
}

/* How far to show it now, of a thousand, `us` after it began. A finger that comes down meanwhile is not kept waiting: it
 * ends it, and presses what it is on. */
static inline int foil_come_part(foil_come_t *c, int64_t us, bool finger)
{
    if (!finger) c->let_go = true;
    const int64_t part = us / FOIL_COME_MS;
    return part > 1000 || (finger && c->let_go) ? 1000 : (int) part;
}

/* Shows it as far as `part` of a thousand; the last call says 1000. It starts and ends gently. */
static inline void foil_come_step(foil_come_t *c, int part, foil_come_piece_t *piece, void *ctx)
{
    if (part > 1000) part = 1000;
    const int to = (int) ((int64_t) part * part * (3000 - 2 * part) / 1000000);
    if (to <= c->at) return;
    /* What was all new already is on the glass. */
    const foil_come_bar_t was = foil_come_bar(c, c->at), is = foil_come_bar(c, to);
    const int done = c->at ? was.core : 0;
    c->at = to;
    for (int y = 0; y < c->side; y += FOIL_COME_BAND) {
        const int h = c->side - y < FOIL_COME_BAND ? c->side - y : FOIL_COME_BAND;
        int a, b, in_a, in_b;
        foil_come_chord(c, &is, is.r, y, h, true, &a, &b);
        if (a >= b) continue;
        foil_come_chord(c, &was, done, y, h, false, &in_a, &in_b);
        if (in_a >= in_b) in_a = in_b = b;
        if (a < in_a) piece(ctx, a, y, in_a - a, h);
        if (in_b < b) piece(ctx, in_b, y, b - in_b, h);
    }
}
