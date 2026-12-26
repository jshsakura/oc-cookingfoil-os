/*
 * A question asked out loud. The microphone is heard on the network's own thread, which has
 * nothing better to do meanwhile; the sound goes to the hub once, comes back as words, and is
 * kept nowhere. The hub writes it down because this chip cannot: its own speech models know a
 * list of commands in Chinese or English, not free Korean.
 */
#pragma once

#include <stdbool.h>

typedef enum {
    FOIL_VOICE_IDLE,
    FOIL_VOICE_STARTING,  /* the microphone is not open yet: do not speak */
    FOIL_VOICE_LISTENING,
    FOIL_VOICE_WRITING,   /* the hub is putting it into words */
    FOIL_VOICE_DONE,
    FOIL_VOICE_FAILED,
} foil_voice_state_t;

enum { FOIL_VOICE_SECONDS = 15 };

/* Starts listening and returns at once. False while an earlier one is still out. */
bool foil_voice_begin(bool korean);
/* Enough heard: what there is goes to the hub. A pause after some words does the same. */
void foil_voice_end(void);
/* Throws it away. */
void foil_voice_cancel(void);
foil_voice_state_t foil_voice_state(void);
/* How loud it is right now, 0 to 100, and how much of the time is used, 0 to 100. */
int foil_voice_level(void);
int foil_voice_used(void);
/* The quietest and loudest there has been, as sample size: a dead microphone is 0 and 0. */
void foil_voice_range(int *low, int *high);
/* The words when DONE; when FAILED, a sentence that says why, for ui_word(). */
const char *foil_voice_words(void);
/* Back to IDLE once the screen has taken them. */
void foil_voice_taken(void);
/* For the network thread of hub.c. */
void step_voice(void);
