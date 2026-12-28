/*
 * The short sounds of the system itself: a key, a switch, a game that has come. One thread makes them up from a few
 * notes and holds the speaker only while there is something to play and a little after, so the next one comes at once.
 *
 * The speaker and the microphone share their wires, so whoever else wants one of them takes it here: the system falls
 * silent, and nothing it would have said meanwhile is said later.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    CHIME_TAP, CHIME_OPEN, CHIME_BACK, CHIME_ON, CHIME_OFF, /* what a finger does */
    CHIME_KEY, CHIME_ERASE,                                 /* writing */
    CHIME_PAGE,                                             /* several fingers turn to the next place */
    CHIME_LIFT, CHIME_DROP, CHIME_ADD, CHIME_REMOVE,        /* a widget in the hand, and on or off the home */
    CHIME_POKE,                                             /* a widget that is played with */
    CHIME_SEND, CHIME_REPLY, CHIME_FAIL,                    /* the talk */
    CHIME_UNLOCK,                                           /* the lock screen gives way */
    CHIME_DONE, CHIME_PLUG,                                 /* what happens by itself */
    CHIME_LEVEL,                                            /* how loud it is now; also with the effects off */
    CHIME_CALL,                                             /* an alarm; also with the effects off */
    CHIMES,
} foil_chime_t;

/* What they are struck on: foil_settings.tone. */
enum { FOIL_TONE_BELL, FOIL_TONE_WOOD, FOIL_TONE_WATER, FOIL_TONE_GAME, FOIL_TONE_BOX, FOIL_TONES };

/* Never waits. */
void foil_chime(foil_chime_t which);
/* The same a few steps up or down a scale without a sour note, so that ten keys in a row are no drill. */
void foil_chime_step(foil_chime_t which, int step);
/* One note of a struck string, whatever is said of the effects. Several sound together. */
void foil_chime_note(int hertz);
/* Until the speaker is let go. Before the chip sleeps. */
void foil_chime_hush(void);
/* True while the speaker is held for them. */
bool foil_chime_busy(void);

/* For everyone else, in place of the port's own. */
bool foil_speaker_open(void);
#ifdef FOIL_TABLET
bool foil_speaker_open_at(int rate);
#endif
void foil_speaker_close(void);
bool foil_mic_open(void);
void foil_mic_close(void);

/* The next `frames` of one, from sample `at` on, added to `stereo`. False once it is over. `volume` is 0 to 100. */
bool foil_chime_mix(foil_chime_t which, int at, int16_t *stereo, int frames, int volume);
