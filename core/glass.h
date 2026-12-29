/*
 * Playing on the picture itself: its four sides are the cross and its middle is the A key.
 * Nothing stands on the picture but faint marks, which show the way when a game comes up
 * and answer the finger that steers.
 */
#pragma once

#include "app.h"
#include "port.h"

/* A game comes up: the marks show for a moment, and fingers already on the glass do not count. */
void foil_glass_begin(void);
/* What the fingers press. `l` says where the picture and the keys are. */
uint32_t foil_glass_read(const foil_play_layout_t *l, const port_point_t *points, int n);
/* Of what was read last, the A that came from the middle of the picture and not from its key. */
uint32_t foil_glass_middle(void);
/* Puts the marks on a picture about to be shown, and takes them off again after. */
void foil_glass_stamp(uint16_t *fb, int w, int h, uint32_t pad, uint32_t hidden);
void foil_glass_lift(uint16_t *fb, int w);

/* The battery on a game that takes the whole glass, so that no game has to draw its own.
 * The interface tells it now and then; below zero there is none. */
void foil_glass_charge(int percent, bool charging, bool paused);
void foil_glass_battery(uint16_t *fb, int w, int h, bool corner);
void foil_glass_battery_lift(uint16_t *fb, int w);

/* The key in the corner of the tablet's glass, the way out of whatever is played. The interface draws and
 * presses it; a picture that lies over all of the glass is given the same one, so that it is seen. */
enum { FOIL_KEY_AT = 14, FOIL_KEY_SIDE = 52, FOIL_KEY_ROOM = FOIL_KEY_AT * 2 + FOIL_KEY_SIDE, FOIL_KEY_ROUND = 14 };
void foil_glass_key_look(uint32_t card, uint32_t line, uint32_t ink);
void foil_glass_key(uint16_t *fb, int w);
void foil_glass_key_lift(uint16_t *fb, int w);
