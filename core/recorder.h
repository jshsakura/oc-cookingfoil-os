/*
 * Sound notes, kept on the device: the microphone into a file and a file to the speaker, no
 * network anywhere. The files are WAV in IMA ADPCM, a quarter of plain samples (8 KB a
 * second), and any computer plays them. One thing at a time, on a thread of its own.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FOIL_REC_IDLE,
    FOIL_REC_STARTING, /* the microphone is waking up: do not speak yet */
    FOIL_REC_HEARING,
    FOIL_REC_PLAYING,
    FOIL_REC_DONE,     /* it ended by itself: played to the end, or out of time or room */
    FOIL_REC_FAILED,
} foil_rec_state_t;

enum { FOIL_REC_MOST_MS = 10 * 60 * 1000 };

bool foil_rec_begin(const char *path);
bool foil_rec_play(const char *path);
/* Ends either and returns once the file is closed. What was heard is kept, unless `drop`. */
void foil_rec_stop(bool drop);
foil_rec_state_t foil_rec_state(void);
int foil_rec_ms(void);    /* how far it is */
int foil_rec_level(void); /* how loud it is, 0 to 100 */
/* How long a file plays, or 0 when it is not one of these. */
int foil_rec_length(const char *path);
/* How loud it is from its beginning to its end in so many steps, 0 to 100 with its loudest at 100. A moment of each step
 * is listened to, so it takes as long for ten minutes as for one. False when it cannot be read. */
bool foil_rec_shape(const char *path, uint8_t *levels, int count);

/* The code itself, one block at a time; apart so a test can reach it. */
enum { FOIL_REC_BLOCK = 256, FOIL_REC_SAMPLES = 505 };
void foil_rec_pack(const int16_t *samples, uint8_t *block, int *index);
void foil_rec_unpack(const uint8_t *block, int16_t *samples);
