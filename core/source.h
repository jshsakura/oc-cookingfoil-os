/* A file that is read here and there while it is played. With memory to spare all of it is brought in behind the
 * scenes, and from then on nobody waits for the storage: a save keeps that busy for almost a second. A file that is
 * too large for that brings in the parts that are wanted without a warning, as the sounds are. */
#pragma once

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint32_t at, size;
    uint32_t to; /* its place in the memory: set while loading */
} foil_part_t;

typedef struct {
    FILE *file;
    uint32_t size;
    uint8_t *memory;       /* being filled, or all of the parts */
    foil_part_t *parts;    /* by their place in the file; the whole file is one */
    int count;
    pthread_t thread;
    bool up;
    _Atomic bool is_in;    /* the memory has all of them */
    _Atomic bool give_up;
    char path[280];
} foil_source_t;

bool foil_source_open(foil_source_t *s, const char *path);
/* Begins to bring in all of it, or only `parts` when there is no room for that. Without the room for these either
 * nothing changes. The list is copied, and may have the same part twice. */
void foil_source_load(foil_source_t *s, const foil_part_t *parts, int count);
/* Gives that memory back. Reading goes on from the file. True when there was any. */
bool foil_source_drop(foil_source_t *s);
void foil_source_close(foil_source_t *s);
bool foil_source_read(foil_source_t *s, uint32_t at, void *out, uint32_t size);
