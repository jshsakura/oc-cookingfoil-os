#include "behind.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "port.h"

enum { ROOM = 256 * 1024, AT_ONCE = 16 * 1024, STACK = 6 * 1024 };

struct foil_behind {
    FILE *file;
    uint8_t *ring;
    size_t from, held; /* where what is not written yet begins, and how much it is */
    bool over, failed;
    int64_t disk;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;
};

static void *work(void *given)
{
    foil_behind_t *b = given;
    pthread_mutex_lock(&b->lock);
    for (;;) {
        while (!b->held && !b->over) pthread_cond_wait(&b->changed, &b->lock);
        if (!b->held) break;
        size_t n = b->held < AT_ONCE ? b->held : AT_ONCE;
        if (n > ROOM - b->from) n = ROOM - b->from;
        const uint8_t *data = b->ring + b->from;
        const bool lost = b->failed; /* what comes after a hole is of no use */
        pthread_mutex_unlock(&b->lock);
        const int64_t began = port_us();
        const bool good = !lost && fwrite(data, 1, n, b->file) == n;
        const int64_t took = port_us() - began;
        pthread_mutex_lock(&b->lock);
        b->disk += took;
        b->failed |= !good;
        b->from = (b->from + n) % ROOM;
        b->held -= n;
        pthread_cond_broadcast(&b->changed);
    }
    pthread_mutex_unlock(&b->lock);
    return NULL;
}

foil_behind_t *foil_behind_begin(FILE *file)
{
    foil_behind_t *b = calloc(1, sizeof *b);
    if (!b) return NULL;
    b->file = file;
    b->ring = foil_big_alloc(ROOM);
    pthread_mutex_init(&b->lock, NULL);
    pthread_cond_init(&b->changed, NULL);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, STACK);
#endif
    const bool up = b->ring && pthread_create(&b->thread, &attr, work, b) == 0;
    pthread_attr_destroy(&attr);
    if (up) return b;
    pthread_cond_destroy(&b->changed);
    pthread_mutex_destroy(&b->lock);
    foil_big_free(b->ring);
    free(b);
    return NULL;
}

bool foil_behind_put(foil_behind_t *b, const void *data, size_t size)
{
    const uint8_t *from = data;
    pthread_mutex_lock(&b->lock);
    while (size && !b->failed) {
        const size_t room = ROOM - b->held, to = (b->from + b->held) % ROOM;
        if (!room) {
            pthread_cond_wait(&b->changed, &b->lock);
            continue;
        }
        size_t n = size < room ? size : room;
        if (n > ROOM - to) n = ROOM - to;
        /* The thread reads only what is counted in `held`, so this may be copied before it is. */
        memcpy(b->ring + to, from, n);
        b->held += n;
        from += n;
        size -= n;
        pthread_cond_broadcast(&b->changed);
    }
    const bool good = !b->failed;
    pthread_mutex_unlock(&b->lock);
    return good;
}

bool foil_behind_end(foil_behind_t *b, int64_t *disk_us)
{
    pthread_mutex_lock(&b->lock);
    b->over = true;
    pthread_cond_broadcast(&b->changed);
    pthread_mutex_unlock(&b->lock);
    pthread_join(b->thread, NULL);
    const bool good = !b->failed;
    if (disk_us) *disk_us += b->disk;
    pthread_cond_destroy(&b->changed);
    pthread_mutex_destroy(&b->lock);
    foil_big_free(b->ring);
    free(b);
    return good;
}
