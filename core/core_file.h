/*
 * Consoles that come as files, cores/<name>.core on the device's own storage or behind the firmware itself. The system knows from its head what a
 * file plays, and holds its program in memory only while one of its games is open.
 *
 * The file, little endian (tools/core_file.py makes it):
 *   "FOILCORE", u16 version 1, u16 chip, u32 FOIL_HOST, u32 image, u32 room, u32 fixes, u32 slots, u32 slots at,
 *   u32 list at, u32 crc of what is unpacked, u32 packed, u16 kind, u16 engines; 52 bytes. Then per engine 88:
 *   id 8, label 24, extensions 32, u16 width, height, keys, 0, u32 frame_us, 12 of 0. Then the packed rest:
 *   the image (code, constants, data), and `fixes` words, each how many bytes further the next 16 bits of the image
 *   are that have the upper half of its address added; it begins at 64 KB, so the lower half is as it was. `room` is the image and the zeros it wants behind it.
 */
#pragma once

#include "engine.h"

/* Looks at the folder again. Nothing may be playing. */
void foil_core_files_look(void);
/* NULL when no file plays it. */
const foil_engine_t *foil_core_file_for(const char *path);
int foil_core_file_count(void);
/* Consoles in the folder cores/ of the card that are not inside the device, and all of those taken in. A console is part of the
 * system once it runs, so one is only ever taken from the device itself, where nobody but its owner put it. */
int foil_core_files_new(void);
int foil_core_files_take(void);

/* The port's, on a device. Where the files lie: never on a card, which anybody could fill. */
#ifdef ESP_PLATFORM
const char *port_core_dir(void);
#endif
/* Makes `size` bytes at `at`, both of 64 KB, a program that runs. It is reached at what comes back, also
 * to write. NULL: this device cannot. port_code_drop() before the memory is given back. */
void *port_code_place(void *at, size_t size);
/* After the last word was written through it. */
void port_code_ready(void *run, size_t size);
void port_code_drop(void *run, size_t size);
