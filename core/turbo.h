/*
 * A key of the game that presses itself. Held for a second with no direction, it goes on by itself, ten times a second,
 * with the finger gone; the next tap on it ends that. With a direction held it never begins: that is how one runs.
 */
#pragma once

#include <stdint.h>

#include "engine.h"

#define TURBO_KEYS (FOIL_PAD_A | FOIL_PAD_B | FOIL_PAD_X | FOIL_PAD_Y)
enum { TURBO_AFTER_US = 1000000, TURBO_HALF_US = 50000 /* down for so long, then up for so long */ };

typedef struct {
    uint32_t on;   /* the keys that press themselves */
    uint32_t left; /* of these, those the finger has left since */
    uint32_t over; /* the tap that ended it is no press of the game's */
    uint32_t held_us[32], beat_us;
} foil_turbo_t;

/* What the game is told of `pad`, once for every frame. `plain` are keys that were pressed in another place than on the
 * key itself: they neither begin it nor end it. */
static inline uint32_t foil_turbo(foil_turbo_t *t, uint32_t pad, uint32_t plain, uint32_t frame_us)
{
    const uint32_t ways = FOIL_PAD_LEFT | FOIL_PAD_RIGHT | FOIL_PAD_UP | FOIL_PAD_DOWN;
    t->beat_us = t->on ? (t->beat_us + frame_us) % (2 * TURBO_HALF_US) : 0;
    uint32_t out = pad;
    for (int i = 0; i < 32; i++) {
        const uint32_t key = 1u << i;
        if (!(key & TURBO_KEYS)) continue;
        const uint32_t down = pad & key & ~plain;
        if (t->on & key) {
            if (!down) t->left |= key;
            else if (t->left & key) t->on &= ~key, t->left &= ~key, t->over |= key;
        } else if (!down) {
            t->over &= ~key;
        }
        if (!down || (pad & ways) || ((t->on | t->over) & key)) t->held_us[i] = 0;
        else if ((t->held_us[i] += frame_us) >= TURBO_AFTER_US) t->on |= key, t->held_us[i] = 0;
        if (t->over & key & ~plain) out &= ~key;
        else if (t->on & key) out = t->beat_us < TURBO_HALF_US ? out | key : out & ~key;
    }
    return out;
}
