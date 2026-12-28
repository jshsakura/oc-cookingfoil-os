/*
 * A square glass that is held another way round. `quarters` is how often the device was turned to the right, so the
 * picture goes as often to the left. Pieces of the picture are turned on their way to the panel, and what touches it
 * on its way back.
 */
#pragma once

#include <stdint.h>

/* Where a piece `w` by `h` at x, y lies on the panel, and how to walk through it there: its first pixel, and the way
 * from one to the next along a row and from one row to the next. */
typedef struct {
    int x, y, w, h;
    int first, along, down;
} foil_turned_t;

static inline foil_turned_t foil_turned(int quarters, int side, int x, int y, int w, int h)
{
    switch (quarters & 3) {
    case 1: return (foil_turned_t){y, side - x - w, h, w, (w - 1) * h, -h, 1};
    case 2: return (foil_turned_t){side - x - w, side - y - h, w, h, w * h - 1, -1, -w};
    case 3: return (foil_turned_t){side - y - h, x, h, w, h - 1, h, -1};
    default: return (foil_turned_t){x, y, w, h, 0, 1, w};
    }
}

/* A place on the panel as the picture counts it. */
static inline void foil_turn_back(int quarters, int side, int16_t *x, int16_t *y)
{
    const int px = *x, py = *y, last = side - 1;
    switch (quarters & 3) {
    case 1: *x = (int16_t) (last - py), *y = (int16_t) px; break;
    case 2: *x = (int16_t) (last - px), *y = (int16_t) (last - py); break;
    case 3: *x = (int16_t) py, *y = (int16_t) (last - px); break;
    default: break;
    }
}
