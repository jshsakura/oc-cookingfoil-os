/*
 * Writing that nobody waits for. A flash chip takes about as long to erase as the network takes to bring the next
 * piece, and one after the other both stand still half of the time. Here a thread of its own writes what was put
 * down, out of a stretch of the large memory, while the caller goes on fetching.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct foil_behind foil_behind_t;

/* Writes to `file`, which stays the caller's to close, after foil_behind_end(). NULL when there is no room for it:
   then the caller writes by itself. */
foil_behind_t *foil_behind_begin(FILE *file);
/* Waits only while the stretch is full. False once something could not be written. */
bool foil_behind_put(foil_behind_t *behind, const void *data, size_t size);
/* Waits until everything is written and is over with. `disk_us` gets the time that went into writing. */
bool foil_behind_end(foil_behind_t *behind, int64_t *disk_us);
