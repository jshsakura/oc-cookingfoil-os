/*
 * An answer read out loud. The hub turns the words into sound and sends it while it is still being said; it is
 * played from the first half second on, and kept nowhere. All of this is for the interface's thread but step_speak().
 */
#pragma once

#include <stdbool.h>

typedef enum {
    FOIL_SPEAK_IDLE,
    FOIL_SPEAK_WAITING, /* the hub is making the first words */
    FOIL_SPEAK_TALKING,
    FOIL_SPEAK_FAILED,
} foil_speak_state_t;

/* Reads this out, in place of whatever is being read. Returns at once. */
void foil_speak(const char *text, bool korean);
/* Silent once it returns, and the speaker is free. Also takes back a failure. Cheap when nothing is read. */
void foil_speak_stop(void);
foil_speak_state_t foil_speak_state(void);
/* Why it FAILED, for ui_word(). */
const char *foil_speak_why(void);
/* For the network thread of hub.c. */
void step_speak(void);
