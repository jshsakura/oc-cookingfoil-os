/*
 * The home of Home Assistant: its rooms, what is in them, and pressing it. Only the address and a token are given;
 * the rooms, names and kinds come from there, so a page can be laid out without anybody arranging it.
 *
 * What was typed is in <home>/config/ha.conf. The token goes to that address alone and is gone when the address
 * becomes another server. All of this is for the interface's thread; nothing waits.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

enum { FOIL_HA_THINGS = 160, FOIL_HA_ROOMS = 24 };
typedef enum {
    FOIL_HA_LIGHT, FOIL_HA_CLIMATE, FOIL_HA_COVER, FOIL_HA_FAN, FOIL_HA_SWITCH, FOIL_HA_MEDIA, FOIL_HA_LOCK, FOIL_HA_VACUUM,
    FOIL_HA_SCENE, FOIL_HA_SENSOR, FOIL_HA_CONTACT, FOIL_HA_KINDS
} foil_ha_kind_t;
/* AWAY: it did not answer more than once. What was read stays, and it is asked again until it does. */
typedef enum { FOIL_HA_UNSET, FOIL_HA_WAITING, FOIL_HA_READY, FOIL_HA_REFUSED, FOIL_HA_AWAY } foil_ha_state_t;

typedef struct {
    char id[72], name[48], state[24], unit[12], type[20]; /* type: "temperature", "door" and the like, or "" */
    foil_ha_kind_t kind;
    int room;           /* foil_ha_room() */
    bool on, there;     /* there: it answers; one that does not is shown pale */
    bool has_level;     /* a lamp that dims, a blind that stops half way */
    int level;          /* 0 to 100: light, opening, speed, volume */
    float want, now;    /* of the climate: what is set, what it is; NAN when it does not say */
    float least, most, step;
} foil_ha_thing_t;

const char *foil_ha_address(void);
bool foil_ha_has_token(void);
/* False when it is no address. "http://" and ":8123" may be left out. */
bool foil_ha_set_address(const char *text);
bool foil_ha_set_token(const char *text);
void foil_ha_forget(void);

/* It is on the glass: it is kept fresh. */
void foil_ha_want(void);
void foil_ha_tick(void);
foil_ha_state_t foil_ha_state(void);
int foil_ha_seen(void); /* goes up with every change */

int foil_ha_rooms(void);
const char *foil_ha_room(int room); /* "" for what is in none, which is the last */
int foil_ha_count(void); /* by room, and in a room by kind and name */
const foil_ha_thing_t *foil_ha_thing(int i);

/* On or off, open or shut, play or pause, or begin the scene. Shown at once, and corrected when it did not happen. */
void foil_ha_press(int i);
void foil_ha_level(int i, int percent);
void foil_ha_warmth(int i, float degrees);

/* ---- for the test */
int foil_ha_read(char *text);
