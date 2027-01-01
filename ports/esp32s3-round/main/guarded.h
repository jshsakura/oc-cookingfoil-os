/* The storage on the flash chip, mounted at `place` with the guard of core/flash_guard.h in front of it. Both devices use it. */
#pragma once
#include "wear_levelling.h"

/* One that cannot be read is made anew. */
void guarded_mount(const char *place, wl_handle_t *handle);

/* Free room is erased ahead while nobody reads or writes, so that what is saved next does not wait for it.
 * Between hold and go nothing is, and no write is under way: for the chip going to sleep. */
void guarded_hold(void);
void guarded_go(void);
/* A game runs or something is heard: nothing is erased ahead. */
void guarded_busy(bool on);

/* Tells on the console how fast files under `folder` are read and written. Its own files, which it takes away again. */
void guarded_speed(const char *folder);
