/* Which finger is which. The glass tells only where fingers are; here each keeps its number for as long as it stays down. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "port.h"

enum { FOIL_FINGERS = 5 };

typedef struct {
    int16_t x, y, was_x, was_y;
    uint8_t id; /* 0..4, the lowest that was free */
    bool is_new;
} foil_finger_t;

typedef struct {
    foil_finger_t at[FOIL_FINGERS];
    int count;
} foil_hand_t;

/* Takes over where the fingers are now. */
void foil_hand_see(foil_hand_t *hand, const port_point_t *points, int count);
