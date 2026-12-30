/* The storage on the flash chip, mounted at `place` with the guard of core/flash_guard.h in front of it. Both devices use it. */
#pragma once
#include "wear_levelling.h"

/* One that cannot be read is made anew. */
void guarded_mount(const char *place, wl_handle_t *handle);
