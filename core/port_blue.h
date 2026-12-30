/*
 * The part of Bluetooth that differs per board. core/hub_blue.c holds every decision, and calls
 * all of this from the network thread. Where port_blue_shares() is false Wi-Fi is off while Bluetooth is
 * on: the small memory does not hold both.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* False when the board has no Bluetooth; nothing else is called then. */
bool port_blue_has(void);
/* Wi-Fi and Bluetooth may be on together. */
bool port_blue_shares(void);
const char *port_blue_name(void);
/* Looked up without starting the radio. */
bool port_blue_paired(void);
/* Forgets every phone. The radio is off. */
void port_blue_forget(void);
/* Shows the device to phones. Only with `pairing` may one that is not known yet pair;
 * any other link that is not already paired is dropped. */
bool port_blue_begin(bool pairing);
void port_blue_end(void);
/* What is on goes on, but only for the phone that is known: it keeps its link, or is let back in. Only where the
 * two share. */
void port_blue_stay(void);
bool port_blue_here(void); /* a paired phone is connected */
bool port_blue_on(void);
/* True once a paired phone, over a link that is encrypted, answered what time it is. */
typedef struct {
    uint8_t now[10], zone[2];
    size_t now_size, zone_size;
} port_blue_time_t;
bool port_blue_time(port_blue_time_t *out);
