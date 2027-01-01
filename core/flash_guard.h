/* A FAT volume on flash, kept whole when the power goes.
 *
 * Flash is written by erasing 4 KB and filling them again. Cut short between the two, a piece of a folder is left empty
 * and every file named in it is lost. So a piece of a folder or of the file table is first written to a log beside the
 * volume, and a start finishes what was begun. What files hold is written straight, as it always was.
 *
 * Erasing takes ten times as long as writing. foil_guard_prepare() lets it be done ahead: each foil_guard_step(), called
 * while nobody waits for the storage, erases one piece that holds nothing, and a write that finds its place blank only
 * writes. The second file table, which nothing reads, is brought up to the first in the same way.
 *
 * A file that is written from one end to the other takes free pieces one behind the other: those are erased a block at a
 * time when the writing comes to them, which needs no step() at all.
 *
 * foil_guard_mend() cleans up a volume that was cut before there was a log: entries that name nothing are taken
 * out, a file that lost its end says how much of it is left, and room that belongs to no file is given back. It runs before the volume is mounted. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { FOIL_GUARD_BLOCK = 16 }; /* sectors that flash erases together in a quarter of the time they take one by one */
enum { FOIL_GUARD_SECTOR = 4096, FOIL_GUARD_HEADS = 2, FOIL_GUARD_COPIES = 12, FOIL_GUARD_PAGES = FOIL_GUARD_HEADS + FOIL_GUARD_COPIES };

typedef struct {
    /* the volume, one sector at a time; `write` erases first */
    bool (*read)(uint32_t sector, void *to);
    bool (*write)(uint32_t sector, const void *from);
    /* the log, FOIL_GUARD_PAGES pages of raw flash; `at` counts bytes */
    bool (*log_read)(uint32_t at, void *to, size_t size);
    bool (*log_write)(uint32_t at, const void *from, size_t size);
    bool (*log_erase)(uint32_t page);
    /* the two halves of `write`, for what is erased ahead */
    bool (*erase)(uint32_t sector);
    bool (*fill)(uint32_t sector, const void *from);
    /* All of FOIL_GUARD_BLOCK from this one on, at once. False, and nothing is erased, when they do not lie so. May be NULL. */
    bool (*erase_block)(uint32_t sector);
} foil_guard_flash_t;

typedef struct {
    const foil_guard_flash_t *flash;
    uint8_t *old;       /* one sector to compare with */
    uint32_t seq;       /* the last entry written */
    uint32_t page, row; /* where the next entry goes */
    uint32_t fat_from, fat_size, fats, root_from, data_from, clusters;
    /* From foil_guard_prepare(): the file table as it was last written, then a bit for each cluster. `held`: written
     * since the table last spoke of it, so it is somebody's whatever the table says. `blank`: known to be erased. */
    uint8_t *table, *held, *blank;
    uint32_t next, late; /* the cluster to look at next, and the sector of the second table */
    bool is_late;        /* the second table is behind the first */
    uint32_t last, run;  /* the cluster written last, and how many came one behind the other until then */
    bool has_log, is_fat, is_small; /* small: FAT12, whose table has twelve bits for each */
} foil_guard_t;

typedef struct {
    int finished; /* writes that were cut and are done now */
    int entries;  /* taken out of folders */
    int cut;      /* files that had lost their end and say so now */
    int freed;    /* clusters given back */
} foil_guard_mended_t;

/* `old` is a sector of memory flash can be read into. False: the log cannot be used, and writes go straight. */
bool foil_guard_start(foil_guard_t *g, const foil_guard_flash_t *flash, void *old, foil_guard_mended_t *mended);
bool foil_guard_mend(foil_guard_t *g, foil_guard_mended_t *mended);
bool foil_guard_write(foil_guard_t *g, uint32_t sector, const void *from);

/* Takes the memory for erasing ahead: the file table and two bits for each 4 KB. Without it all is as it was. */
bool foil_guard_prepare(foil_guard_t *g);
/* One erase at most. False when all that is free is ready. Never at the same time as foil_guard_write(). */
bool foil_guard_step(foil_guard_t *g);
