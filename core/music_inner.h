/* What music.c (the list and the covers), music_files.c and music_play.c (the sound) share. */
#pragma once

#include <stdio.h>

#include "music.h"

/* A thread of ours. */
bool music_thread(void *(*run)(void *));

/* music_files.c. Safe from any thread; all of it is slow. */
foil_song_t *music_scan(int *count);
FILE *music_file(const char *id);
uint8_t *music_cover(const char *id, size_t *size);
