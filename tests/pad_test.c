/* Game pads as they describe themselves, and what they then send. The descriptors are written here from what the HID
 * specification says, in the manner of pads that exist. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "pad.h"

static int failures;
static void check(bool good, const char *what)
{
    if (!good) failures++, printf("FAIL %s\n", what);
}

/* Two sticks of 16 bits, two triggers of 10, a hat, 15 buttons in Android's order and one key of a remote. */
static const uint8_t WIDE[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01,
    0x09, 0x01, 0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x95, 0x02, 0x75, 0x10, 0x81, 0x02, 0xc0,
    0x09, 0x01, 0xa1, 0x00, 0x09, 0x32, 0x09, 0x35, 0x95, 0x02, 0x75, 0x10, 0x81, 0x02, 0xc0,
    0x05, 0x02, 0x09, 0xc5, 0x15, 0x00, 0x26, 0xff, 0x03, 0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x75, 0x06, 0x81, 0x03,
    0x05, 0x02, 0x09, 0xc4, 0x75, 0x0a, 0x81, 0x02, 0x75, 0x06, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42, 0x75, 0x04, 0x15, 0x00, 0x25, 0x00, 0x81, 0x03,
    0x05, 0x09, 0x19, 0x01, 0x29, 0x0f, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x75, 0x01, 0x95, 0x01, 0x81, 0x03,
    0x05, 0x0c, 0x0a, 0x24, 0x02, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, 0x75, 0x07, 0x81, 0x03,
    0x05, 0x0f, 0x09, 0x21, 0x85, 0x03, 0xa1, 0x02, 0x09, 0x97, 0x75, 0x04, 0x95, 0x01, 0x91, 0x02, 0xc0, 0xc0};
static void wide(void)
{
    foil_pad_t p = {0};
    uint8_t r[16] = {0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80};
    check(foil_pad_learn(&p, 0, WIDE, sizeof WIDE), "wide: there is something to press");
    check(foil_pad_hear(&p, 0, 1, r, sizeof r) == 0, "wide: at rest nothing is held");
    static const struct { int byte, value; uint32_t held; const char *what; } SAID[] = {
        {13, 0x01, FOIL_HOLD_SOUTH, "button 1"}, {13, 0x02, FOIL_HOLD_EAST, "button 2"}, {13, 0x08, FOIL_HOLD_WEST, "button 4"}, {13, 0x10, FOIL_HOLD_NORTH, "button 5"},
        {13, 0x40, FOIL_HOLD_L, "button 7"}, {13, 0x80, FOIL_HOLD_R, "button 8"}, {14, 0x04, FOIL_HOLD_SELECT, "button 11"}, {14, 0x08, FOIL_HOLD_START, "button 12"},
        {14, 0x10, FOIL_HOLD_HOME, "button 13"}, {13, 0x04, 0, "a button there is not"}, {15, 0x01, FOIL_HOLD_SELECT, "back of a remote"},
        {12, 1, FOIL_HOLD_UP, "hat 1"}, {12, 2, FOIL_HOLD_UP | FOIL_HOLD_RIGHT, "hat 2"}, {12, 3, FOIL_HOLD_RIGHT, "hat 3"}, {12, 5, FOIL_HOLD_DOWN, "hat 5"},
        {12, 6, FOIL_HOLD_DOWN | FOIL_HOLD_LEFT, "hat 6"}, {12, 7, FOIL_HOLD_LEFT, "hat 7"}, {12, 8, FOIL_HOLD_UP | FOIL_HOLD_LEFT, "hat 8"}, {12, 15, 0, "a hat beyond its end"},
        {1, 0x00, FOIL_HOLD_LEFT, "stick left"}, {1, 0xff, FOIL_HOLD_RIGHT, "stick right"}, {3, 0x00, FOIL_HOLD_UP, "stick up"}, {3, 0xff, FOIL_HOLD_DOWN, "stick down"},
        {5, 0xff, 0, "the other stick"}, {9, 0x03, FOIL_HOLD_L2, "left trigger"}, {11, 0x03, FOIL_HOLD_R2, "right trigger"},
    };
    for (size_t i = 0; i < sizeof SAID / sizeof *SAID; i++) {
        uint8_t now[16];
        memcpy(now, r, sizeof r);
        now[SAID[i].byte] = (uint8_t) SAID[i].value;
        if (foil_pad_hear(&p, 0, 1, now, sizeof now) != SAID[i].held) check(false, SAID[i].what);
        if (foil_pad_hear(&p, 0, 1, r, sizeof r)) check(false, "and it is let go");
    }
    /* A stick that trembles where it begins to count does not chatter. */
    r[1] = 0x35;
    check(foil_pad_hear(&p, 0, 1, r, sizeof r) == FOIL_HOLD_LEFT, "half way out");
    r[1] = 0x48;
    check(foil_pad_hear(&p, 0, 1, r, sizeof r) == FOIL_HOLD_LEFT, "a little back and it is still held");
    r[1] = 0x60;
    check(foil_pad_hear(&p, 0, 1, r, sizeof r) == 0, "further back and it is not");
    r[1] = 0x48;
    check(foil_pad_hear(&p, 0, 1, r, sizeof r) == 0, "nor on the way out again");
    check(foil_pad_hear(&p, 0, 2, r, sizeof r) == 0 && foil_pad_hear(&p, 1, 1, r, sizeof r) == 0, "other reports are not its own");
    r[13] = 1;
    check(foil_pad_hear(&p, 0, 1, r, 10) == 0, "a report cut short says nothing of what is missing");
}

/* Ten buttons one after the other, sticks from -127, a hat from 0, and the remote's keys in a report of their own. */
static const uint8_t CLOSE[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x04, 0x05, 0x09, 0x19, 0x01, 0x29, 0x0a, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0a, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03,
    0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x02, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x08, 0x95, 0x01, 0x81, 0x42, 0xc0,
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x85, 0x05, 0x19, 0x00, 0x2a, 0x3c, 0x02, 0x15, 0x00, 0x26, 0x3c, 0x02, 0x75, 0x10, 0x95, 0x01, 0x81, 0x00, 0xc0};
static void close_ones(void)
{
    foil_pad_t p = {0};
    uint8_t r[5] = {0, 0, 0, 0, 8}, key[2] = {0};
    check(foil_pad_learn(&p, 0, CLOSE, sizeof CLOSE), "close: there is something to press");
    check(foil_pad_hear(&p, 0, 4, r, 5) == 0, "close: at rest nothing is held");
    r[0] = 0x04;
    check(foil_pad_hear(&p, 0, 4, r, 5) == FOIL_HOLD_WEST, "its third button is the left one");
    r[0] = 0x80;
    check(foil_pad_hear(&p, 0, 4, r, 5) == FOIL_HOLD_START, "and its eighth begins");
    r[0] = 0, r[2] = 0x81;
    check(foil_pad_hear(&p, 0, 4, r, 5) == FOIL_HOLD_LEFT, "a stick below zero");
    r[2] = 0, r[4] = 0;
    check(foil_pad_hear(&p, 0, 4, r, 5) == FOIL_HOLD_UP, "a hat that counts from nothing");
    key[0] = 0xb5;
    check(foil_pad_hear(&p, 0, 5, key, 2) == (FOIL_HOLD_UP | FOIL_HOLD_NEXT), "a key of the remote, while the hat is held");
    key[0] = 0x23, key[1] = 2;
    r[4] = 8;
    foil_pad_hear(&p, 0, 4, r, 5);
    check(foil_pad_hear(&p, 0, 5, key, 2) == FOIL_HOLD_HOME, "home by its number");
    key[0] = key[1] = 0;
    check(foil_pad_hear(&p, 0, 5, key, 2) == 0, "and nothing");
}

static void others(void)
{
    static const uint8_t MOUSE[] = {0x05, 0x01, 0x09, 0x02, 0xa1, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x05, 0x09, 0x19, 0x01, 0x29, 0x03, 0x15, 0x00, 0x25, 0x01, 0x95, 0x03, 0x75, 0x01, 0x81, 0x02,
                                    0x95, 0x01, 0x75, 0x05, 0x81, 0x03, 0x05, 0x01, 0x09, 0x30, 0x09, 0x31, 0x15, 0x81, 0x25, 0x7f, 0x75, 0x08, 0x95, 0x02, 0x81, 0x06, 0xc0, 0xc0};
    static const uint8_t KEYS[] = {0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x05, 0x07, 0x19, 0xe0, 0x29, 0xe7, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, 0x95, 0x01, 0x75, 0x08, 0x81, 0x01,
                                   0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x65, 0x05, 0x07, 0x19, 0x00, 0x29, 0x65, 0x81, 0x00, 0xc0};
    foil_pad_t p = {0};
    check(!foil_pad_learn(&p, 0, MOUSE, sizeof MOUSE) && !p.count, "a mouse is no pad");
    check(foil_pad_learn(&p, 0, KEYS, sizeof KEYS), "a keyboard has arrows");
    const uint8_t r[8] = {0, 0, 0x52, 0x28};
    check(foil_pad_hear(&p, 0, 0, r, 8) == (FOIL_HOLD_UP | FOIL_HOLD_SOUTH), "two of its keys at once");
    check(foil_pad_game(FOIL_HOLD_EAST | FOIL_HOLD_L2 | FOIL_HOLD_START | FOIL_HOLD_HOME) == (FOIL_PAD_A | FOIL_PAD_L | FOIL_PAD_START), "for a game: the right one is A");
    check(foil_pad_game(FOIL_HOLD_SOUTH | FOIL_HOLD_NORTH | FOIL_HOLD_WEST | FOIL_HOLD_LEFT) == (FOIL_PAD_B | FOIL_PAD_X | FOIL_PAD_Y | FOIL_PAD_LEFT), "and the lower one B");
}

/* Whatever comes over the air: nothing is read or written past an end (built with the sanitizers). */
static void noise(void)
{
    srand(7);
    for (int i = 0; i < 60000; i++) {
        foil_pad_t *p = calloc(1, sizeof *p);
        const size_t n = (size_t) (rand() % 200), base = i % 3 ? sizeof WIDE : 0, size = base ? base : n;
        uint8_t *d = malloc(size + 1);
        for (size_t k = 0; k < size; k++) d[k] = base ? WIDE[k] : (uint8_t) rand();
        for (int k = 0; base && k < 6; k++) d[(size_t) rand() % size] = (uint8_t) rand();
        uint8_t *exact = malloc(size ? size : 1);
        memcpy(exact, d, size);
        foil_pad_learn(p, 0, exact, size);
        const size_t long_is = (size_t) (rand() % 40);
        uint8_t *r = malloc(long_is ? long_is : 1);
        for (size_t k = 0; k < long_is; k++) r[k] = (uint8_t) rand();
        for (int id = 0; id < 4; id++) foil_pad_hear(p, 0, (uint8_t) id, r, long_is);
        free(r), free(exact), free(d), free(p);
    }
}

int main(void)
{
    wide();
    close_ones();
    others();
    noise();
    printf("pad: %d failures\n", failures);
    return failures != 0;
}
