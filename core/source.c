#include "source.h"

#include <string.h>
#include <unistd.h>

#include "engine.h"

enum {
    SPARE = 3 * 1024 * 1024, /* what a program may still ask for */
    BITE = 8 * 1024,
    BREATH_US = 4000,        /* between two, for the game and its own reading */
    STACK = 4 * 1024,
};

bool foil_source_open(foil_source_t *s, const char *path)
{
    memset(s, 0, sizeof *s);
    if (strlen(path) >= sizeof s->path || !(s->file = fopen(path, "rb"))) return false;
    strcpy(s->path, path);
    const long size = fseek(s->file, 0, SEEK_END) ? -1 : ftell(s->file);
    if (size >= 0 && (unsigned long) size <= UINT32_MAX) return s->size = (uint32_t) size, true;
    foil_source_close(s);
    return false;
}

static void *bring(void *ctx)
{
    foil_source_t *s = ctx;
    FILE *f = fopen(s->path, "rb"); /* its own: the other one is in use */
    if (f) setvbuf(f, NULL, _IONBF, 0);
    uint32_t at = 0;
    while (f && at < s->size && !atomic_load(&s->give_up)) {
        const uint32_t n = s->size - at < BITE ? s->size - at : BITE;
        if (fread(s->memory + at, 1, n, f) != n) break;
        at += n;
        usleep(BREATH_US);
    }
    if (f) fclose(f);
    if (at == s->size) atomic_store(&s->is_whole, true);
    return NULL;
}

void foil_source_load(foil_source_t *s)
{
#ifndef __EMSCRIPTEN__
    if (!s->file || s->up || s->memory || !s->size || foil_big_left() < (size_t) s->size + SPARE || !(s->memory = foil_big_alloc(s->size))) return;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, STACK);
#endif
    s->up = pthread_create(&s->thread, &attr, bring, s) == 0;
    pthread_attr_destroy(&attr);
    if (!s->up) foil_source_drop(s);
#endif
}

bool foil_source_drop(foil_source_t *s)
{
    if (s->up) atomic_store(&s->give_up, true), pthread_join(s->thread, NULL);
    const bool had = s->memory != NULL;
    foil_big_free(s->memory);
    s->memory = NULL;
    s->up = false;
    atomic_store(&s->is_whole, false);
    atomic_store(&s->give_up, false);
    return had;
}

void foil_source_close(foil_source_t *s)
{
    foil_source_drop(s);
    if (s->file) fclose(s->file);
    s->file = NULL;
}

bool foil_source_read(foil_source_t *s, uint32_t at, void *out, uint32_t size)
{
    if (!s->file || at > s->size || size > s->size - at) return false;
    if (atomic_load(&s->is_whole)) return memcpy(out, s->memory + at, size), true;
    return !fseek(s->file, (long) at, SEEK_SET) && fread(out, 1, size, s->file) == size;
}
