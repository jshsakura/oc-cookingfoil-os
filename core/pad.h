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

enum { FOIL_PAD_FIELDS = 64, FOIL_PAD_KEYS = 24, FOIL_PAD_DOWN_MOST = 12 };

/* A key by its own number, whatever it means: the page in the upper two bits, what it is called there in the others. */
enum { FOIL_KEY_BOARD = 0x4000, FOIL_KEY_REMOTE = 0x8000, FOIL_KEY_BUTTON = 0xc000, FOIL_KEY_PAGE = 0xc000 };

/* What the owner made of a key. It holds this and nothing else then. */
typedef struct {
    uint16_t code;
    uint32_t held;
} foil_pad_key_t;

typedef struct {
    uint8_t map, id, size, kind;
    uint16_t bit, first; /* where it is in the report, and the button or usage it begins with */
    int32_t low, high;
    uint32_t held;       /* what it holds down now */
    uint16_t many;       /* of a row of single keys: how many */
} foil_pad_field_t;

typedef struct {
    int count, buttons;
    foil_pad_field_t field[FOIL_PAD_FIELDS];
    /* The keys that are down, by their numbers, and the last one that went down. */
    struct { uint16_t code; uint8_t field; } down[FOIL_PAD_DOWN_MOST];
    int downs;
    uint16_t said;
    uint8_t deadzone; /* stick engagement percent, zero preserves original thresholds */
    uint32_t says; /* goes up with each */
    foil_pad_key_t key[FOIL_PAD_KEYS];
    int keys;
} foil_pad_t;

void foil_pad_forget(foil_pad_t *pad); /* also what the owner made of its keys */
/* `held` is what this key does from now on; what else did it by the owner's word no longer does. False without room. */
bool foil_pad_assign(foil_pad_key_t *key, int *keys, uint16_t code, uint32_t held);
/* The key that was given to this, or 0. */
uint16_t foil_pad_assigned(const foil_pad_key_t *key, int keys, uint32_t held);
/* What stands on the key, as "Button 3" or "Volume up". */
void foil_pad_key_name(uint16_t code, char *out, size_t size);
/* An announcement without the zeros some pads fill it up with, which the radio's own reader takes for a fault; 0 when
 * one of its parts does not end. */
size_t foil_pad_air(const uint8_t *data, size_t size);
/* One descriptor; a pad may have several, told apart by `map`. False when there is nothing in it to press. */
bool foil_pad_learn(foil_pad_t *pad, uint8_t map, const uint8_t *words, size_t size);
/* One report without its number, and everything held after it. */
uint32_t foil_pad_hear(foil_pad_t *pad, uint8_t map, uint8_t id, const uint8_t *report, size_t size);
/* Default physical positions before the owner's assignments, with buttons 14/15 in bits 15/16. */
uint32_t foil_pad_sources(const foil_pad_t *pad);
/* The same for a game, as FOIL_PAD_*. */
uint32_t foil_pad_game(uint32_t held);
