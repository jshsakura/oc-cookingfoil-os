/* Bluetooth: the phone the device is paired with tells it the time, with no Wi-Fi at all. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FOIL_BLUE_NONE,    /* this board has no Bluetooth */
    FOIL_BLUE_NEW,     /* no phone is paired */
    FOIL_BLUE_IDLE,    /* a phone is paired; the radio is off */
    FOIL_BLUE_PAIRING, /* waiting for a new phone */
    FOIL_BLUE_ASKING,  /* looking for the paired phone, to ask it the time */
    FOIL_BLUE_LOST,    /* the last time it was wanted, no phone gave the time */
} foil_blue_state_t;

/* All safe from the interface's thread; none of them waits. */
foil_blue_state_t foil_blue_state(void);
void foil_blue_pair(void);
void foil_blue_ask(void);
void foil_blue_stop(void);
void foil_blue_forget(void);
/* Whether a phone is paired, also while the state says something else. */
bool foil_blue_known(void);
bool foil_blue_here(void); /* a phone is connected right now */
/* Wi-Fi is off while a phone is asked. */
bool foil_blue_alone(void);
/* The name a phone lists the device under. */
const char *foil_blue_name(void);
/* When a phone last set the clock, in seconds since 1970; 0 for not since the start. */
int64_t foil_blue_told(void);

/* The Current Time (0x2A2B) and Local Time Information (0x2A0F) a phone answers with, as seconds
 * since 1970. Without the second the phone is taken to be in the device's own time zone. */
bool foil_blue_time(const uint8_t *now, size_t now_size, const uint8_t *zone, size_t zone_size, int64_t *seconds);
