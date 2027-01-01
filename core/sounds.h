/* Sound for programs: a few plain tones, and two recordings at once (a voice over music). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "source.h"

enum { FOIL_SOUND_VOICE, FOIL_SOUND_MUSIC, FOIL_SOUNDS };
enum { FOIL_TONE_SQUARE, FOIL_TONE_SOFT, FOIL_TONE_NOISE };

/* All but foil_sounds_mix() is for the thread of the game. */
void foil_sounds_reset(void);
void foil_sounds_tone(int hertz, int ms, int volume, int shape);
/* A mono IMA ADPCM wave (RIFF) of at most 32 kHz, `size` bytes from `at` in a file that stays
   open. It is read piece by piece. False when it is some other kind of file. */
bool foil_sounds_play(int which, foil_source_t *f, uint32_t at, uint32_t size, int volume, bool again);
void foil_sounds_stop(int which);
/* Reads what plays in the next two seconds, so that the file can be left alone while something else is written. */
void foil_sounds_ahead(void);
/* Brings in a little more of what plays. Once a frame: then a quarter of a second without it makes no hole. */
void foil_sounds_feed(void);
bool foil_sounds_playing(int which);
/* Writes `frames` stereo frames at 32 kHz. From any thread, and without waiting for the storage. */
void foil_sounds_mix(int16_t *stereo, int frames);
