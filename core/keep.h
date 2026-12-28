/* What the larger consoles' engines share: battery saves and exact spots on disk. */
#pragma once

#include "engine.h"

typedef struct {
    char path[280];
    uint32_t mark; /* of what was last written, so an unchanged one is not written again */
} foil_battery_t;

/* Fills `data` from the save, if there is one; what a shorter file lacks is left as it was. */
void foil_battery_load(foil_battery_t *b, const char *save, void *data, size_t room);
/* Writes the first `size` bytes when anything in `room` has changed. */
bool foil_battery_store(foil_battery_t *b, const void *data, size_t room, size_t size);

/* The state of a machine as one piece of memory. It is written with its runs of zeros left out
 * and with a mark, so half a file or another engine's is never taken for one. */
bool foil_spot_store(const char *save, const char *id, const void *data, size_t size);
/* NULL when there is none that is whole. Free with foil_big_free(). */
uint8_t *foil_spot_fetch(const char *save, const char *id, size_t *size);

/* The chip's own memory when there is plenty left, large memory otherwise. Zeroed; free(). */
void *foil_quick_alloc(size_t size);

/* The CRC-32 by which the cores know a cartridge. */
uint32_t foil_crc32(const void *data, size_t size);

/* A machine of 50 pictures a second in a player that asks for more: some calls run no frame, and
 * the sound of the others is spread over all of them. Zeroed when a game starts. */
typedef struct {
    int32_t credit_us;
    int have;
    int16_t kept[FOIL_MAX_AUDIO * 2];
} foil_pace_t;

/* Whether this call, one of every `call_us`, runs a frame of `own_us`. */
bool foil_pace_due(foil_pace_t *p, int call_us, int own_us);
/* Puts away the `made` frames in `audio` and gives back what this call plays. */
int foil_pace_sound(foil_pace_t *p, int16_t *audio, int made, int call_us);
