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

/* Two real pads by their own words, as they were heard (Xbox Wireless Controller 1914; ShanWan Q36 in its D mode). Both give their hat
 * its angle in degrees, between its name and the field. */
static const uint8_t XBOX[] = {
    0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x01, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x95,
    0x02, 0x75, 0x10, 0x81, 0x02, 0xc0, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x32, 0x09, 0x35, 0x15, 0x00, 0x27, 0xff, 0xff, 0x00, 0x00, 0x95, 0x02, 0x75,
    0x10, 0x81, 0x02, 0xc0, 0x05, 0x02, 0x09, 0xc5, 0x15, 0x00, 0x26, 0xff, 0x03, 0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x15, 0x00, 0x25, 0x00, 0x75,
    0x06, 0x95, 0x01, 0x81, 0x03, 0x05, 0x02, 0x09, 0xc4, 0x15, 0x00, 0x26, 0xff, 0x03, 0x95, 0x01, 0x75, 0x0a, 0x81, 0x02, 0x15, 0x00, 0x25, 0x00,
    0x75, 0x06, 0x95, 0x01, 0x81, 0x03, 0x05, 0x01, 0x09, 0x39, 0x15, 0x01, 0x25, 0x08, 0x35, 0x00, 0x46, 0x3b, 0x01, 0x66, 0x14, 0x00, 0x75, 0x04,
    0x95, 0x01, 0x81, 0x42, 0x75, 0x04, 0x95, 0x01, 0x15, 0x00, 0x25, 0x00, 0x35, 0x00, 0x45, 0x00, 0x65, 0x00, 0x81, 0x03, 0x05, 0x09, 0x19, 0x01,
    0x29, 0x0f, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x0f, 0x81, 0x02, 0x15, 0x00, 0x25, 0x00, 0x75, 0x01, 0x95, 0x01, 0x81, 0x03, 0x05, 0x0c,
    0x0a, 0xb2, 0x00, 0x15, 0x00, 0x25, 0x01, 0x95, 0x01, 0x75, 0x01, 0x81, 0x02, 0x15, 0x00, 0x25, 0x00, 0x75, 0x07, 0x95, 0x01, 0x81, 0x03, 0x05,
    0x0f, 0x09, 0x21, 0x85, 0x03, 0xa1, 0x02, 0x09, 0x97, 0x15, 0x00, 0x25, 0x01, 0x75, 0x04, 0x95, 0x01, 0x91, 0x02, 0x15, 0x00, 0x25, 0x00, 0x75,
    0x04, 0x95, 0x01, 0x91, 0x03, 0x09, 0x70, 0x15, 0x00, 0x25, 0x64, 0x75, 0x08, 0x95, 0x04, 0x91, 0x02, 0x09, 0x50, 0x66, 0x01, 0x10, 0x55, 0x0e,
    0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91, 0x02, 0x09, 0xa7, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91, 0x02,
    0x65, 0x00, 0x55, 0x00, 0x09, 0x7c, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75, 0x08, 0x95, 0x01, 0x91, 0x02, 0xc0, 0xc0};
static const uint8_t Q36_D[] = {
    0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x85, 0x03, 0x75, 0x10, 0x95, 0x01, 0x15, 0x01, 0x26, 0x9c, 0x02, 0x19, 0x01, 0x2a, 0x9c, 0x02, 0x81, 0x00,
    0xc0, 0x05, 0x01, 0x09, 0x05, 0xa1, 0x01, 0x85, 0x04, 0x09, 0x01, 0xa1, 0x00, 0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x15, 0x00, 0x26,
    0xff, 0x00, 0x75, 0x08, 0x95, 0x04, 0x81, 0x02, 0xc0, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x35, 0x00, 0x46, 0x3b, 0x01, 0x65, 0x14, 0x75, 0x04,
    0x95, 0x01, 0x81, 0x42, 0x75, 0x04, 0x95, 0x01, 0x81, 0x01, 0x05, 0x09, 0x19, 0x01, 0x29, 0x10, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x10,
    0x81, 0x02, 0x05, 0x02, 0x15, 0x00, 0x26, 0xff, 0x00, 0x09, 0xc4, 0x09, 0xc5, 0x95, 0x02, 0x75, 0x08, 0x81, 0x02, 0x75, 0x08, 0x95, 0x01, 0x81,
    0x01, 0xc0};
static void degrees(void)
{
    static const uint32_t ROUND[] = {FOIL_HOLD_UP, FOIL_HOLD_UP | FOIL_HOLD_RIGHT, FOIL_HOLD_RIGHT, FOIL_HOLD_DOWN | FOIL_HOLD_RIGHT,
                                     FOIL_HOLD_DOWN, FOIL_HOLD_DOWN | FOIL_HOLD_LEFT, FOIL_HOLD_LEFT, FOIL_HOLD_UP | FOIL_HOLD_LEFT};
    foil_pad_t xbox = {0}, q36 = {0};
    uint8_t x[16] = {0xd3, 0x82, 0x0a, 0x7d, 0xcb, 0x7e, 0xc0, 0x7b}, q[10] = {0x80, 0x80, 0x80, 0x80, 0xff};
    check(foil_pad_learn(&xbox, 0, XBOX, sizeof XBOX) && foil_pad_learn(&q36, 0, Q36_D, sizeof Q36_D), "degrees: there is something to press");
    check(!foil_pad_hear(&xbox, 0, 1, x, sizeof x) && !foil_pad_hear(&q36, 0, 4, q, sizeof q), "degrees: at rest nothing is held");
    for (int i = 0; i < 8; i++) {
        x[12] = (uint8_t) (i + 1), q[4] = (uint8_t) i;
        check(foil_pad_hear(&xbox, 0, 1, x, sizeof x) == ROUND[i], "the hat of an Xbox pad");
        check(foil_pad_hear(&q36, 0, 4, q, sizeof q) == ROUND[i], "the hat of a Q36");
    }
    x[12] = 0;
    x[14] = 0x60;
    foil_pad_hear(&xbox, 0, 1, x, sizeof x);
    check(foil_pad_sources(&xbox) == (3u << 15), "both stick clicks without stick drift");
    x[14] = 0;
    x[12] = 8;
    x[13] = 0x08, q[5] = 0x08;
    check(foil_pad_hear(&xbox, 0, 1, x, sizeof x) == (ROUND[7] | FOIL_HOLD_WEST) && foil_pad_hear(&q36, 0, 4, q, sizeof q) == (ROUND[7] | FOIL_HOLD_WEST), "and a button with it");
    foil_pad_assign(xbox.key, &xbox.keys, FOIL_KEY_BUTTON | 4, FOIL_HOLD_NORTH);
    check(foil_pad_hear(&xbox, 0, 1, x, sizeof x) == (ROUND[7] | FOIL_HOLD_NORTH), "existing key assignment");
    check(foil_pad_sources(&xbox) == (ROUND[7] | FOIL_HOLD_WEST), "profile input precedes existing assignment");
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
    p.deadzone = 60;
    r[2] = 48;
    check(!foil_pad_hear(&p,0,4,r,5), "wide deadzone ignores small movement");
    p.deadzone = 30;
    check(foil_pad_hear(&p,0,4,r,5) == FOIL_HOLD_RIGHT, "narrow deadzone");
    p.deadzone = 0;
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

/* A pad that speaks as a keyboard with a bit for each key, and as a remote with its volume. */
static void given(void)
{
    static const uint8_t ROW[] = {0x05, 0x01, 0x09, 0x06, 0xa1, 0x01, 0x85, 0x01, 0x05, 0x07, 0x19, 0x04, 0x29, 0x73, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x70, 0x81, 0x02, 0xc0,
                                  0x05, 0x0c, 0x09, 0x01, 0xa1, 0x01, 0x85, 0x02, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x02, 0x09, 0xe9, 0x09, 0xea, 0x81, 0x02, 0x95, 0x06, 0x81, 0x03, 0xc0};
    foil_pad_t p = {0};
    uint8_t keys[14] = {0}, remote[1] = {0};
    char name[24];
    check(foil_pad_learn(&p, 0, ROW, sizeof ROW) && p.count <= 3, "a hundred keys are one field");
    keys[(0x06 - 4) / 8] = 1 << (0x06 - 4) % 8; /* C */
    check(foil_pad_hear(&p, 0, 1, keys, 14) == 0 && p.said == (FOIL_KEY_BOARD | 0x06) && p.says == 1, "a key that means nothing is told by its number");
    foil_pad_hear(&p, 0, 1, keys, 14);
    check(p.says == 1, "and once, however often it is reported");
    remote[0] = 1;
    check(foil_pad_hear(&p, 0, 2, remote, 1) == 0 && p.said == (FOIL_KEY_REMOTE | 0xe9) && p.says == 2 && p.downs == 2, "another key while it is held");
    check(foil_pad_assign(p.key, &p.keys, FOIL_KEY_BOARD | 0x06, FOIL_HOLD_EAST) && foil_pad_assign(p.key, &p.keys, FOIL_KEY_REMOTE | 0xe9, FOIL_HOLD_NORTH), "both are given a meaning");
    foil_pad_hear(&p, 0, 1, keys, 14);
    check(foil_pad_hear(&p, 0, 2, remote, 1) == (FOIL_HOLD_EAST | FOIL_HOLD_NORTH), "and have it");
    memset(keys, 0, sizeof keys);
    check(foil_pad_hear(&p, 0, 1, keys, 14) == FOIL_HOLD_NORTH && p.downs == 1, "one is let go");
    remote[0] = 0;
    check(foil_pad_hear(&p, 0, 2, remote, 1) == 0 && p.downs == 0, "and the other");
    keys[(0x52 - 4) / 8] = 1 << (0x52 - 4) % 8;
    check(foil_pad_hear(&p, 0, 1, keys, 14) == FOIL_HOLD_UP, "the arrows mean what they did");
    foil_pad_assign(p.key, &p.keys, FOIL_KEY_BOARD | 0x52, FOIL_HOLD_EAST);
    check(foil_pad_hear(&p, 0, 1, keys, 14) == FOIL_HOLD_EAST && p.keys == 2 && foil_pad_assigned(p.key, p.keys, FOIL_HOLD_EAST) == (FOIL_KEY_BOARD | 0x52), "until one is given another meaning, which its last key loses");
    foil_pad_assign(p.key, &p.keys, 0, FOIL_HOLD_EAST);
    check(foil_pad_hear(&p, 0, 1, keys, 14) == FOIL_HOLD_UP && p.keys == 1, "taken back, it is as it came");
    foil_pad_key_name(FOIL_KEY_REMOTE | 0xe9, name, sizeof name);
    check(!strcmp(name, "Volume up"), "its name");
    foil_pad_key_name(FOIL_KEY_BOARD | 0x06, name, sizeof name);
    check(!strcmp(name, "C"), "a letter");
    foil_pad_key_name(FOIL_KEY_BUTTON | 3, name, sizeof name);
    check(!strcmp(name, "Button 3"), "a button");

    /* A button of a real pad can be moved as well. */
    foil_pad_forget(&p);
    uint8_t r[16] = {0, 0x80, 0, 0x80, 0, 0x80, 0, 0x80};
    foil_pad_learn(&p, 0, WIDE, sizeof WIDE);
    r[13] = 0x04;
    check(foil_pad_hear(&p, 0, 1, r, 16) == 0 && p.said == (FOIL_KEY_BUTTON | 3), "a button nobody knows");
    foil_pad_assign(p.key, &p.keys, FOIL_KEY_BUTTON | 3, FOIL_HOLD_L2);
    check(foil_pad_hear(&p, 0, 1, r, 16) == FOIL_HOLD_L2, "is now known");
    for (int i = 0; i < 40; i++) foil_pad_assign(p.key, &p.keys, (uint16_t) (FOIL_KEY_BUTTON | (i + 1)), 1u << (i % 32) | (uint32_t) i << 20);
    check(p.keys <= FOIL_PAD_KEYS, "there is an end to it");
}

/* What a ShanWan Q36 Pro says of itself, as it was heard: three zeros behind it. */
static void air(void)
{
    static const uint8_t Q36[31] = {0x02, 0x01, 0x06, 0x03, 0x02, 0x12, 0x18, 0x03, 0x19, 0xc3, 0x03, 0x10, 0x09, 'S', 'h', 'a', 'n', 'W', 'a', 'n', ' ', 'Q', '3', '6', ' ', 'P', 'r', 'o'};
    uint8_t other[31];
    check(foil_pad_air(Q36, 31) == 28, "zeros at the end are left out");
    check(foil_pad_air(Q36, 28) == 28, "without them it is whole");
    check(foil_pad_air(Q36, 27) == 0, "a part cut short");
    memcpy(other, Q36, 31), other[30] = 7;
    check(foil_pad_air(other, 31) == 0, "zeros with something behind them");
    memcpy(other, Q36, 31), other[4] = 0;
    check(foil_pad_air(other, 31) == 28, "a zero inside a part stays");
    memset(other, 0, 31);
    check(foil_pad_air(other, 31) == 0 && foil_pad_air(other, 0) == 0, "nothing at all");
    memset(other, 0xff, 31);
    check(foil_pad_air(other, 31) == 0, "a part longer than all of it");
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
    degrees();
    close_ones();
    others();
    given();
    air();
    noise();
    printf("pad: %d failures\n", failures);
    return failures != 0;
}
