/* A game pad over the air. Only the tablet has it; everyone else answers PORT_PAD_NONE. None of these waits. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PORT_PAD_NONE,      /* this device cannot */
    PORT_PAD_OFF,
    PORT_PAD_BROKEN,    /* the radio did not come on */
    PORT_PAD_WAITING,   /* on; a pad it knows is taken as soon as it is heard */
    PORT_PAD_SEARCHING, /* any pad nearby is listed */
    PORT_PAD_JOINING,
    PORT_PAD_FAILED,    /* the one that was picked did not come */
    PORT_PAD_ON,
} port_pad_state_t;

port_pad_state_t port_pad_state(void);
void port_pad_power(bool on);
void port_pad_search(bool on);
/* The name of the i-th pad heard while searching, or NULL. They keep their places. */
const char *port_pad_found(int i);
void port_pad_pick(int i);
/* The one that is on, or was last. Empty when none is known. */
const char *port_pad_name(void);
void port_pad_forget(void);
int port_pad_battery(void); /* percent, or -1 */
uint32_t port_pad_held(void); /* FOIL_HOLD_*, see pad.h */
/* Goes up with every key that goes down, also one that means nothing here; `code` is the last (FOIL_KEY_*). */
uint32_t port_pad_says(uint16_t *code);
/* From now on, and the next time this pad comes, that key is this one. 0 takes it back: then the pad's own is. */
void port_pad_assign(uint16_t code, uint32_t held);
uint16_t port_pad_assigned(uint32_t held); /* 0 when it is as it came */

/* Puts a finger on the glass, or takes it off again, as if it were a real one. */
void port_touch_as(int x, int y, bool down);
