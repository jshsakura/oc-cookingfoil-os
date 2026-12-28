/*
 * A game pad's own words made into held keys. A pad describes its reports once (the HID report descriptor) and from
 * then on sends only those; this reads the first to understand the second. It knows nothing of the radio.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* By where a key lies and not by its letter: the lower one of the four is A on one maker's pads and B on another's. */
enum {
    FOIL_HOLD_UP = 1 << 0,
    FOIL_HOLD_DOWN = 1 << 1,
    FOIL_HOLD_LEFT = 1 << 2,
    FOIL_HOLD_RIGHT = 1 << 3,
    FOIL_HOLD_SOUTH = 1 << 4,
    FOIL_HOLD_EAST = 1 << 5,
    FOIL_HOLD_WEST = 1 << 6,
    FOIL_HOLD_NORTH = 1 << 7,
    FOIL_HOLD_L = 1 << 8,
    FOIL_HOLD_R = 1 << 9,
    FOIL_HOLD_L2 = 1 << 10,
    FOIL_HOLD_R2 = 1 << 11,
    FOIL_HOLD_SELECT = 1 << 12,
    FOIL_HOLD_START = 1 << 13,
    FOIL_HOLD_HOME = 1 << 14,
    FOIL_HOLD_PLAY = 1 << 15, /* the keys of a remote control */
    FOIL_HOLD_NEXT = 1 << 16,
    FOIL_HOLD_PREV = 1 << 17,
    FOIL_HOLD_ARROWS = 0xf,
};

enum { FOIL_PAD_FIELDS = 64 };

typedef struct {
    uint8_t map, id, size, kind;
    uint16_t bit, first; /* where it is in the report, and the button or usage it begins with */
    int32_t low, high;
    uint32_t held;       /* what it holds down now */
} foil_pad_field_t;

typedef struct {
    int count, buttons;
    foil_pad_field_t field[FOIL_PAD_FIELDS];
} foil_pad_t;

void foil_pad_forget(foil_pad_t *pad);
/* One descriptor; a pad may have several, told apart by `map`. False when there is nothing in it to press. */
bool foil_pad_learn(foil_pad_t *pad, uint8_t map, const uint8_t *words, size_t size);
/* One report without its number, and everything held after it. */
uint32_t foil_pad_hear(foil_pad_t *pad, uint8_t map, uint8_t id, const uint8_t *report, size_t size);
/* The same for a game, as FOIL_PAD_*. */
uint32_t foil_pad_game(uint32_t held);
