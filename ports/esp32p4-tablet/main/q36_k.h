#pragma once
#include <string.h>
#include "pad.h"

/* Only this model's KM report 2 bit 0 represents the physical X key.
 * Teach the normal key learner one button, leaving motion bytes unused. */
static inline bool q36_add_x(foil_pad_t *pad, const char *name, uint8_t map, uint8_t id)
{
    if (id != 2 || strcmp(name, "Q36 Pro for KM") || pad->buttons) return false;
    const uint8_t x[] = {
        5, 1, 9, 5, 0xa1, 1, 0x85, 2, 5, 9, 9, 4,
        0x15, 0, 0x25, 1, 0x75, 1, 0x95, 1, 0x81, 2, 0xc0
    };
    return foil_pad_learn(pad, map, x, sizeof x);
}
