/* A file that is read here and there while it is played. With memory to spare all of it is brought in behind the
 * scenes, and from then on nobody waits for the storage: a save keeps that busy for almost a second. */
#pragma once

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    FILE *file;
    uint32_t size;
    uint8_t *memory;       /* being filled, or all of it */
    pthread_t thread;
    bool up;
    _Atomic bool is_whole; /* the memory has all of it */
    _Atomic bool give_up;
    char path[280];
} foil_source_t;

bool foil_source_open(foil_source_t *s, const char *path);
/* Begins to bring it in. Without the room for it nothing changes. */
void foil_source_load(foil_source_t *s);
/* Gives that memory back. Reading goes on from the file. True when there was any. */
bool foil_source_drop(foil_source_t *s);
void foil_source_close(foil_source_t *s);
bool foil_source_read(foil_source_t *s, uint32_t at, void *out, uint32_t size);
