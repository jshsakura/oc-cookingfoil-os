#include "source.h"

#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "engine.h"

enum {
    SPARE = 3 * 1024 * 1024, /* what a program may still ask for */
#ifdef FOIL_TABLET
    SPARE_WHOLE = 6 * 1024 * 1024, /* a stage as large as that glass takes more than four */
#else
    SPARE_WHOLE = SPARE,
#endif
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

static void forget(foil_source_t *s)
{
    foil_big_free(s->memory), foil_big_free(s->parts);
    s->memory = NULL, s->parts = NULL, s->count = 0;
}

#ifndef __EMSCRIPTEN__
static void *bring(void *ctx)
{
    foil_source_t *s = ctx;
    FILE *f = fopen(s->path, "rb"); /* its own: the other one is in use */
    if (f) setvbuf(f, NULL, _IONBF, 0);
    bool good = f != NULL;
    for (int i = 0; good && i < s->count; i++) {
        const foil_part_t *p = &s->parts[i];
        good = !fseek(f, (long) p->at, SEEK_SET);
        for (uint32_t done = 0; good && done < p->size;) {
            const uint32_t n = p->size - done < BITE ? p->size - done : BITE;
            good = !atomic_load(&s->give_up) && fread(s->memory + p->to + done, 1, n, f) == n;
            done += n;
            usleep(BREATH_US);
        }
    }
    if (f) fclose(f);
    if (good) atomic_store(&s->is_in, true);
    return NULL;
}

static int by_place(const void *a, const void *b)
{
    const foil_part_t *p = a, *q = b;
    if (p->at != q->at) return p->at < q->at ? -1 : 1;
    return p->size > q->size ? -1 : p->size < q->size;
}

/* Lays them one behind the other. How much memory they take, or 0 when there is no room. */
static uint32_t lay(foil_source_t *s, const foil_part_t *parts, int count, uint32_t spare)
{
    if (count <= 0 || !(s->parts = foil_big_alloc((size_t) count * sizeof *parts))) return 0;
    memcpy(s->parts, parts, (size_t) count * sizeof *parts);
    qsort(s->parts, (size_t) count, sizeof *parts, by_place);
    uint32_t all = 0;
    s->count = 0;
    for (int i = 0; i < count; i++) {
        foil_part_t p = s->parts[i];
        if (s->count && s->parts[s->count - 1].at == p.at) continue;
        if (p.at > s->size || p.size > s->size - p.at || p.size > s->size - all) return 0;
        p.to = all, all += p.size;
        s->parts[s->count++] = p;
    }
    return foil_big_left() < (size_t) all + spare ? 0 : all;
}

#endif

void foil_source_load(foil_source_t *s, const foil_part_t *parts, int count)
{
#ifndef __EMSCRIPTEN__
    if (!s->file || s->up || s->memory || !s->size) return;
    const foil_part_t whole = {.size = s->size};
    uint32_t room = lay(s, &whole, 1, SPARE_WHOLE);
    if (!room) forget(s), room = lay(s, parts, count, SPARE);
    if (!room || !(s->memory = foil_big_alloc(room))) return forget(s);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, STACK);
#endif
    s->up = pthread_create(&s->thread, &attr, bring, s) == 0;
    pthread_attr_destroy(&attr);
    if (!s->up) forget(s);
#else
    (void) s, (void) parts, (void) count;
#endif
}

bool foil_source_drop(foil_source_t *s)
{
    if (s->up) atomic_store(&s->give_up, true), pthread_join(s->thread, NULL);
    const bool had = s->memory != NULL;
    forget(s);
    s->up = false;
    atomic_store(&s->is_in, false);
    atomic_store(&s->give_up, false);
    return had;
}

void foil_source_close(foil_source_t *s)
{
    foil_source_drop(s);
    if (s->file) fclose(s->file);
    s->file = NULL;
}

/* Where that stretch lies in the memory, or NULL. */
static const uint8_t *held(const foil_source_t *s, uint32_t at, uint32_t size)
{
    if (!atomic_load(&s->is_in)) return NULL;
    int low = 0, high = s->count; /* the last part that begins at or before it is below `high` */
    while (low < high) {
        const int mid = (low + high) / 2;
        if (s->parts[mid].at <= at) low = mid + 1; else high = mid;
    }
    if (!low) return NULL;
    const foil_part_t *p = &s->parts[low - 1];
    const uint32_t in = at - p->at;
    return in <= p->size && size <= p->size - in ? s->memory + p->to + in : NULL;
}

bool foil_source_read(foil_source_t *s, uint32_t at, void *out, uint32_t size)
{
    if (!s->file || at > s->size || size > s->size - at) return false;
    const uint8_t *in = held(s, at, size);
    if (in) return memcpy(out, in, size), true;
    return !fseek(s->file, (long) at, SEEK_SET) && fread(out, 1, size, s->file) == size;
}
