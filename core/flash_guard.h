/* A FAT volume on flash, kept whole when the power goes.
 *
 * Flash is written by erasing 4 KB and filling them again. Cut short between the two, a piece of a folder is left empty
 * and every file named in it is lost. So a piece of a folder or of the file table is first written to a log beside the
 * volume, and a start finishes what was begun. What files hold is written straight, as it always was.
 *
 * foil_guard_mend() cleans up a volume that was cut before there was a log: entries that name nothing are taken
 * out, a file that lost its end says how much of it is left, and room that belongs to no file is given back. It runs before the volume is mounted. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { FOIL_GUARD_SECTOR = 4096, FOIL_GUARD_HEADS = 2, FOIL_GUARD_COPIES = 12, FOIL_GUARD_PAGES = FOIL_GUARD_HEADS + FOIL_GUARD_COPIES };

typedef struct {
    /* the volume, one sector at a time; `write` erases first */
    bool (*read)(uint32_t sector, void *to);
    bool (*write)(uint32_t sector, const void *from);
    /* the log, FOIL_GUARD_PAGES pages of raw flash; `at` counts bytes */
    bool (*log_read)(uint32_t at, void *to, size_t size);
    bool (*log_write)(uint32_t at, const void *from, size_t size);
    bool (*log_erase)(uint32_t page);
} foil_guard_flash_t;

typedef struct {
    const foil_guard_flash_t *flash;
    uint8_t *old;       /* one sector to compare with */
    uint32_t seq;       /* the last entry written */
    uint32_t page, row; /* where the next entry goes */
    uint32_t fat_from, fat_size, fats, root_from, data_from, clusters;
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
