/*
 * Games on disk, as they came or packed (rust/inkpress/src/game.rs). A packed game keeps its
 * name; only what is inside tells. It is packed in blocks, so one part of it can be read
 * without the rest.
 *
 *   "FOILPAK1", u32 size of the game, u32 size of a block, then u32 where each block begins
 *   and one more, the end; then the blocks. Little endian.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FOIL_PACK_MAGIC "FOILPAK1"
#define FOIL_PACK_HEAD 16

typedef struct foil_rom foil_rom_t;

/* NULL when there is no such file, no memory, or it is packed and broken. */
foil_rom_t *foil_rom_open(const char *path);
/* The size of the game, not of the file. */
size_t foil_rom_size(const foil_rom_t *rom);
/* How many bytes were read; fewer at the end of the game or when the disk failed. */
size_t foil_rom_read(foil_rom_t *rom, size_t at, void *out, size_t n);
void foil_rom_close(foil_rom_t *rom);
/* The whole game in large memory. Free with foil_big_free(). */
uint8_t *foil_rom_whole(const char *path, size_t max, size_t *size);

/* ---- packing what is on the device (core/shrink.c), done on the network thread */

/* Packs one block of one game, or does nothing when all are packed. True when it worked. */
bool foil_shrink_step(void);
/* There may be new games. Safe from any thread. */
void foil_shrink_look(void);
/* No game's file is touched between hold(true) and as many hold(false). Safe from any thread. */
void foil_shrink_hold(bool hold);
/* Counts up with each game packed and each picture taken from inside one. */
int foil_shrink_done(void);
