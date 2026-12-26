/*
 * Posters from the hub. Runs on the network thread of hub.c like the store does, but
 * keeps its own small state under its own lock: the two locks are never held together.
 */
#include "hub_art.h"

#include "art.h"
#include "hub_internal.h"


#define WAITING 16
#define MISSING 256
/* The hub's small posters are 160 pixels and a few KB; anything near this is not one. */
#define BODY_MAX (64 * 1024)
/* Room that is never taken from games and saves. */
#define SPARE_BYTES (512 * 1024)
#define PAUSE_US (10 * 1000000LL)
#define PAUSE_REFUSED_US (60 * 1000000LL)

typedef struct {
    char key[FOIL_ART_KEY];
    char id[48];
    int epoch; /* of the hub it was asked of */
} wish_t;

static struct {
    pthread_mutex_t lock;
    wish_t waiting[WAITING]; /* the newest is last */
    int count;
    /* Keys the hub has no picture for, by their number. Forgotten at the next start, or
       when the hub is another one. */
    uint32_t missing[MISSING];
    int missing_count, missing_next, missing_epoch;
    int arrivals;
    char flying[FOIL_ART_KEY]; /* the one being fetched right now */
    int64_t pause_until; /* the hub did not answer well; posters can wait */
} art = {.lock = PTHREAD_MUTEX_INITIALIZER};

static uint32_t number(const char *key)
{
    uint32_t h = 2166136261u;
    for (const uint8_t *p = (const uint8_t *) key; *p; p++) h = (h ^ *p) * 16777619u;
    return h;
}

/* Lock held. */
static bool is_missing(const char *key)
{
    const uint32_t n = number(key);
    for (int i = 0; i < art.missing_count; i++) {
        if (art.missing[i] == n) return true;
    }
    return false;
}

static void set_missing(const char *key, int epoch)
{
    pthread_mutex_lock(&art.lock);
    if (epoch == art.missing_epoch && !is_missing(key)) {
        art.missing[art.missing_next] = number(key);
        art.missing_next = (art.missing_next + 1) % MISSING;
        if (art.missing_count < MISSING) art.missing_count++;
    }
    pthread_mutex_unlock(&art.lock);
}

/* The id goes into an address. */
static bool safe_id(const char *id)
{
    if (!id || !id[0] || strlen(id) >= sizeof ((wish_t *) 0)->id) return false;
    for (const char *p = id; *p; p++) {
        if (!isalnum((unsigned char) *p) && *p != '-' && *p != '_') return false;
    }
    return true;
}

/* To the front of the line; the one that waited longest falls out when it is full. */
static void put(const wish_t *wish)
{
    pthread_mutex_lock(&art.lock);
    if (art.count == WAITING) memmove(&art.waiting[0], &art.waiting[1], (size_t) --art.count * sizeof *wish);
    art.waiting[art.count++] = *wish;
    pthread_mutex_unlock(&art.lock);
}

void foil_art_want(const char *key, const char *game_id)
{
    if (!key || !key[0] || strlen(key) >= FOIL_ART_KEY || !safe_id(game_id)) return;
    pthread_mutex_lock(&art.lock);
    bool known = is_missing(key);
    for (int i = 0; i < art.count && !known; i++) {
        if (strcmp(art.waiting[i].key, key)) continue;
        /* Asked again: it is what the person looks at now, so it goes to the front. */
        const wish_t again = art.waiting[i];
        memmove(&art.waiting[i], &art.waiting[i + 1], (size_t) (art.count - i - 1) * sizeof again);
        art.waiting[art.count - 1] = again;
        known = true;
    }
    pthread_mutex_unlock(&art.lock);
    if (known || foil_art_has(key)) return;

    wish_t wish = {0};
    snprintf(wish.key, sizeof wish.key, "%s", key);
    snprintf(wish.id, sizeof wish.id, "%s", game_id);
    lock();
    wish.epoch = net.epoch;
    unlock();
    put(&wish);
}

bool foil_art_waiting(const char *key)
{
    pthread_mutex_lock(&art.lock);
    bool waiting = !strcmp(art.flying, key);
    for (int i = 0; i < art.count && !waiting; i++) waiting = !strcmp(art.waiting[i].key, key);
    pthread_mutex_unlock(&art.lock);
    return waiting;
}

int foil_art_arrivals(void)
{
    pthread_mutex_lock(&art.lock);
    const int arrivals = art.arrivals;
    pthread_mutex_unlock(&art.lock);
    return arrivals;
}

/* The newest wish that still belongs to this hub. */
static bool next_wish(int epoch, int64_t now, wish_t *out)
{
    bool found = false;
    pthread_mutex_lock(&art.lock);
    if (epoch != art.missing_epoch) {
        /* Another hub, or this one paired anew: what was missing there may be here. */
        art.missing_epoch = epoch;
        art.missing_count = art.missing_next = 0;
        art.pause_until = 0;
    }
    if (now >= art.pause_until) {
        while (art.count && !found) {
            *out = art.waiting[--art.count];
            found = out->epoch == epoch;
        }
    }
    pthread_mutex_unlock(&art.lock);
    return found;
}

typedef struct {
    answer_t a; /* first, so stop_stale() can read the epoch */
    bool too_big;
} body_t;

static bool take(void *ctx, const uint8_t *data, size_t size)
{
    body_t *b = ctx;
    if (b->a.length + size > b->a.room) {
        b->too_big = true;
        return false;
    }
    memcpy(b->a.text + b->a.length, data, size);
    b->a.length += size;
    return true;
}

bool step_art(void)
{
    /* As in step_store(): nothing may touch the network before there is one. */
    if (foil_wifi_state() != FOIL_WIFI_UP) return false;
    lock();
    const int epoch = net.epoch;
    const bool ready = net.saved.token[0] && net.hub == FOIL_HUB_READY && !net.resting && !net.rest_wanted;
    unlock();
    if (!ready) return false;

    wish_t wish;
    const int64_t now = port_us();
    do {
        if (!next_wish(epoch, now, &wish)) return false;
    } while (foil_art_has(wish.key)); /* it came some other way while it waited */

    uint64_t total = 0, free_bytes = 0;
    port_storage_usage(&total, &free_bytes);
    if (free_bytes < SPARE_BYTES) return false; /* the wish is dropped; games come first */

    pthread_mutex_lock(&art.lock);
    snprintf(art.flying, sizeof art.flying, "%s", wish.key);
    pthread_mutex_unlock(&art.lock);
    const call_t c = call_now();
    body_t b = {.a = {.epoch = c.epoch, .room = BODY_MAX}};
    /* 64 KB at once comes from the PSRAM on the device, like every large request there. */
    b.a.text = c.epoch == epoch ? malloc(BODY_MAX) : NULL;
    if (!b.a.text) {
        pthread_mutex_lock(&art.lock);
        art.flying[0] = 0;
        pthread_mutex_unlock(&art.lock);
        return false;
    }
    char path[120];
    snprintf(path, sizeof path, is_homebrew(wish.id) ? "/api/homebrew/%s/icon?size=sm" : "/api/retro/games/%s/icon?size=sm", wish.id);
    const int status = hub_call(&c, "GET", path, NULL, take, stop_stale, &b);

    lock();
    const bool current = c.epoch == net.epoch;
    unlock();
    if (current && status == 200) {
        /* A picture that cannot be read or kept is not asked for again and again. */
        if (!foil_art_store(wish.key, (const uint8_t *) b.a.text, b.a.length)) set_missing(wish.key, c.epoch);
    } else if (current && (status == 404 || b.too_big)) {
        set_missing(wish.key, c.epoch);
    } else if (current) {
        /* No answer or a refusal. Whether the hub is gone or the pairing ended is for
           hub.c to find out and say; a poster only stops asking for a while. */
        pthread_mutex_lock(&art.lock);
        art.pause_until = port_us() + (status == 401 || status == 403 || status == 429 ? PAUSE_REFUSED_US : PAUSE_US);
        pthread_mutex_unlock(&art.lock);
        put(&wish); /* it is tried again after the pause */
    }
    /* Whatever the answer, the interface looks again: the ring over the letter has to stop. */
    pthread_mutex_lock(&art.lock);
    art.flying[0] = 0;
    art.arrivals++;
    pthread_mutex_unlock(&art.lock);
    free(b.a.text);
    return true;
}
