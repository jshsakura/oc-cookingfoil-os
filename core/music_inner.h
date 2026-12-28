/* What music.c (the list and the covers), music_files.c and music_play.c (the sound) share. */
#pragma once

#include <stdio.h>

#include "music.h"

#ifdef FOIL_MUSIC
/* A thread of ours. */
bool music_thread(void *(*run)(void *));

/* What one step makes of a stream. Bytes used without frames were a tag or a damaged place; nothing of either means that
 * more has to arrive. */
typedef struct {
    size_t used, frames;
    uint32_t rate;
} tune_t;
enum { MUSIC_MOST = 5760 * 2 }; /* samples of both sides; MOST in rust/sound */

/* rust/sound: MP3, WAV and FLAC. */
size_t foil_tune_size(void);
void foil_tune_start(void *at, uint8_t kind);
void foil_tune_jump(void *at); /* the stream goes on at another place of the same song */
tune_t foil_tune_next(void *at, const uint8_t *data, size_t size, bool ended, int16_t *out);
/* music_opus.c, the same */
size_t foil_opus_size(void);
void foil_opus_start(void *at);
void foil_opus_jump(void *at);
tune_t foil_opus_next(void *at, const uint8_t *data, size_t size, bool ended, int16_t *out);

/* music_files.c. Safe from any thread; all of it is slow. */
foil_song_t *music_scan(int *count);
FILE *music_file(const char *id);
bool music_named(const char *file, char id[24]);
uint8_t *music_cover(const char *id, size_t *size);
#endif
