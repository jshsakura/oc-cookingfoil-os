/* The fonts and icons are carried packed (rust/inkpress/src/lzma.rs) and unpacked when they are wanted. */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The dots of every icon, one behind the other; ui/assets/icons.c points into it. */
#include "port.h"
#define FOIL_ICON_ROOM __attribute__((aligned(4))) FOIL_FAR
extern uint8_t foil_icon_px[];
extern const size_t foil_icon_px_size;
#ifdef FOIL_TABLET
extern uint8_t foil_sys_px[]; /* ui/assets/icons_sys.c: the systems only the tablet runs */
extern const size_t foil_sys_px_size;
#endif

/* Fills foil_icon_px. Before the first screen. */
void foil_icons_start(void);
/* A file the firmware carries, whole; it stays in memory from then on. NULL when it is not there. */
const uint8_t *foil_asset(const char *name, size_t *size);
