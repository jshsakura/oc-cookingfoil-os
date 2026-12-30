/*
 * Sound from the network for the program on the glass: a radio station. One at a time. What it sends is taken in by one
 * thread and unpacked by another, and the game's own thread adds it to its sound. Nothing here waits for the network.
 *
 * MP3 and AAC-LC as they are, or in the pieces of HLS (MPEG-TS, fragmented MP4, bare). Not locked ones (EXT-X-KEY).
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* That it may be asked for is decided by then; where it may lead is decided here, see foil_app.h. */
bool foil_stream_start(const char *url, const char *hosts);
void foil_stream_stop(void);
int foil_stream_state(void); /* FOIL_STREAM_* */
/* Nobody asks for its sound for some seconds, as while the game is paused: then it is let go of too. */
void foil_stream_mix(int16_t *stereo, int frames);
