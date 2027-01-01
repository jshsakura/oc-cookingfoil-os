#include "stream.h"

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "guard.h"
#include "hub.h"
#include "music.h"
#include "music_thread.h"
#include "port.h"
#include "port_net.h"
#include "slow.h"


/* rust/sound */
size_t foil_tune_size(void);
void foil_tune_start(void *at, uint8_t kind);
typedef struct { size_t used, frames; uint32_t rate; } tune_t;
tune_t foil_tune_next(void *at, const uint8_t *data, size_t size, bool ended, int16_t *out);
size_t foil_level_size(void);
typedef struct { size_t used, made; } moved_t;
moved_t foil_level_next(void *at, uint32_t rate, const int16_t *from, size_t frames, int16_t *out, size_t room);
typedef bool (*put_t)(void *ctx, const uint8_t *data, size_t size, uint8_t kind);
size_t foil_unwrap_size(void);
void foil_unwrap_file(void *at); /* another file of the same stream begins */
bool foil_unwrap_next(void *at, const uint8_t *data, size_t size, put_t put, void *ctx);
bool foil_unwrap_end(void *at, put_t put, void *ctx);
bool foil_unwrap_strange(const void *at);
typedef struct { uint32_t at, size; } text_t;
typedef struct {
    int32_t kind;
    text_t next, first;
    uint64_t number, last;
    uint32_t ms, again_ms;
    bool ended, is_locked, is_break;
} list_t;
enum { LIST_NONE, LIST_PLAIN, LIST_CHOICE, LIST_PIECES };
bool foil_list_is(const uint8_t *text, size_t size);
void foil_list_read(const uint8_t *text, size_t size, const uint64_t *before, list_t *out);
size_t foil_list_join(const uint8_t *from, size_t from_size, const uint8_t *to, size_t to_size, uint8_t *out, size_t room);

enum {
    RING = 128 * 1024,     /* packed: seven seconds of 146 kbps */
    WORK = 32 * 1024,
    BITE = 4 * 1024,
    SOUND_MOST = 5760 * 2, /* MOST in rust/sound */
    READY = 32 * 1024,     /* frames unpacked, a second */
    BEGIN = 12 * 1024,     /* so much of it is there before the first is heard, and after a drought */
    AHEAD = 16 * 1024,     /* and this much packed behind it, unless nothing more comes */
    LEVELLED = 1024,
    RAMP = 512,
    URL = 1536,
    LIST_MOST = 256 * 1024,
    TELLS = 512,           /* of an answer, before it is looked at */
    WAIT_MS = 8000,
    LONELY_US = 3000000,
    LEADS = 6,             /* from one address to the next */
    MISSES = 6,            /* one after the other */
    FRESH = 1500,          /* never asked for a list more often, ms */
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up;
    int epoch;             /* goes up with every start and stop */
    int state;
    char *url, *hosts;     /* what is wanted, taken by the thread */
    size_t hosts_size;
    int64_t asked_at;      /* when its sound was last asked for */
    /* Between the two threads; NULL while nothing runs. */
    uint8_t *ring;
    size_t in, out;        /* count up for ever */
    uint8_t kind;
    bool over;             /* nothing more comes */
    size_t holds;          /* packed bytes that the unpacking has taken, or 1 while it works */
    int run;               /* the epoch the memory is for */
    int16_t *ready;
    size_t made, played;   /* frames, for ever */
    int ramp;              /* so far up it is */
    size_t lowest;         /* frames: the least that was ready while it played */
    int dry, dry_ms;       /* how often nothing was there, and the longest */
    int64_t dry_at;
    int asks, slow_ask_ms; /* questions to the station, and the longest until the first of an answer */
} s = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&s.lock); }
static void let(void) { pthread_mutex_unlock(&s.lock); }
static void tell(void) { pthread_cond_broadcast(&s.moved); }

/* With the lock held; no longer than this. */
static void rest(int ms)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += ms % 1000 * 1000000L;
    until.tv_sec += ms / 1000 + until.tv_nsec / 1000000000L;
    until.tv_nsec %= 1000000000L;
    pthread_cond_timedwait(&s.moved, &s.lock, &until);
}

/* It holds an address, and that a token. */
static void burn(char *text, size_t size)
{
    if (text) memset(text, 0, size);
    foil_big_free(text);
}

/* ------------------------------------------------------------------ taking it in */

/* All of it is the net thread's alone. */
typedef struct {
    int epoch;
    char *hosts;
    size_t hosts_size;
    void *unwrap;
    char url[URL], to[URL], piece[URL], first[URL]; /* where it is; where next; of a list: its piece, and what comes before any */
    uint8_t *text;       /* a list */
    size_t have, room;
    bool is_list, told;  /* what comes; it was looked at */
    uint64_t heard;      /* bytes of sound since the last look */
    bool full;
    int64_t asked_at;    /* 0 once the first of the answer came */
} job_t;

static void answered(job_t *j)
{
    if (!j->asked_at) return;
    const int ms = (int) ((port_us() - j->asked_at) / 1000);
    j->asked_at = 0;
    hold();
    s.asks++;
    if (ms > s.slow_ask_ms) s.slow_ask_ms = ms;
    let();
}

/* With the lock held. */
static bool gone_now(int epoch)
{
    if (epoch == s.epoch && port_us() - s.asked_at > LONELY_US) {
        s.epoch++;
        s.state = FOIL_STREAM_OFF;
        tell();
    }
    return epoch != s.epoch;
}
static bool gone(void *ctx)
{
    static int64_t used;
    hold();
    const bool is = gone_now(((job_t *) ctx)->epoch);
    let();
    if (!is && port_us() - used > 1000000) foil_net_use(), used = port_us();
    return is;
}

/* Of the unwrapped. Waits for room: so the station is not read faster than it is heard. */
static bool on_sound(void *ctx, const uint8_t *data, size_t size, uint8_t kind)
{
    job_t *j = ctx;
    j->heard += size;
    hold();
    s.kind = kind;
    while (size && !gone_now(j->epoch)) {
        const size_t room = RING - (s.in - s.out), at = s.in % RING;
        size_t n = size < room ? size : room;
        if (n > RING - at) n = RING - at;
        if (!n) {
            rest(500);
            continue;
        }
        memcpy(s.ring + at, data, n);
        s.in += n, data += n, size -= n;
        tell();
    }
    const bool good = j->epoch == s.epoch;
    let();
    return good;
}

static bool keep_text(job_t *j, const uint8_t *data, size_t size)
{
    if (j->have + size > LIST_MOST) return j->full = true, false;
    if (j->have + size > j->room) {
        size_t room = j->room ? j->room : 8 * 1024;
        while (room < j->have + size) room *= 2;
        uint8_t *bigger = foil_big_alloc(room);
        if (!bigger) return false;
        if (j->have) memcpy(bigger, j->text, j->have);
        burn((char *) j->text, j->have);
        j->text = bigger, j->room = room;
    }
    memcpy(j->text + j->have, data, size);
    j->have += size;
    return true;
}

/* An answer that may be the list or the sound. Its beginning tells. */
static bool on_any(void *ctx, const uint8_t *data, size_t size)
{
    job_t *j = ctx;
    answered(j);
    if (j->told && !j->is_list) return foil_unwrap_next(j->unwrap, data, size, on_sound, j);
    if (!keep_text(j, data, size)) return false;
    if (j->told || j->have < TELLS) return true;
    j->told = true;
    j->is_list = foil_list_is(j->text, j->have);
    if (j->is_list) return true;
    const size_t n = j->have;
    j->have = 0;
    return foil_unwrap_next(j->unwrap, j->text, n, on_sound, j);
}
static bool on_text(void *ctx, const uint8_t *data, size_t size) { answered(ctx); return keep_text(ctx, data, size); }
static bool on_piece(void *ctx, const uint8_t *data, size_t size) { answered(ctx); return foil_unwrap_next(((job_t *) ctx)->unwrap, data, size, on_sound, ctx); }

static bool may(const job_t *j, const char *from, const char *to)
{
    if (!j->hosts) return foil_guard_goes_on(from, to);
    if (foil_guard_same(from, to)) return true;
    for (const char *h = j->hosts; *h; h += strlen(h) + 1) if (foil_guard_public(to, h)) return true;
    return false;
}

/* `to` as it stands in a list or an answer from `from`, whole. False when it may not go there. */
static bool lead(const job_t *j, const char *from, const char *to, size_t size, char out[URL])
{
    const size_t n = foil_list_join((const uint8_t *) from, strlen(from), (const uint8_t *) to, size, (uint8_t *) out, URL - 1);
    out[n] = 0;
    return n && may(j, from, out);
}

enum { WENT, BROKEN, REFUSED, ENDED }; /* it was all there; it was not; nobody should ask again; all, and it said how much */

/* Asks for `url`, which becomes the address it was led to. */
static int fetch(job_t *j, char url[URL], bool (*sink)(void *, const uint8_t *, size_t))
{
    j->asked_at = port_us();
    for (int i = 0; i < LEADS; i++) {
        port_http_response_t r = {.moved = j->to, .moved_size = sizeof j->to};
        j->to[0] = 0;
        j->have = 0, j->told = j->is_list = j->full = false;
        const port_http_request_t request = {.method = "GET", .url = url, .wait_ms = WAIT_MS, .sink = sink, .stop = gone, .ctx = j};
        const bool whole = port_http(&request, &r);
        if (gone(j)) return BROKEN;
        if (r.status >= 301 && r.status <= 308 && r.status != 304 && j->to[0]) {
            static FOIL_FAR char next[URL];
            const bool good = lead(j, url, j->to, strlen(j->to), next);
            if (good) memcpy(url, next, sizeof next);
            memset(next, 0, sizeof next);
            if (good) continue;
            return REFUSED;
        }
        if (j->full || foil_unwrap_strange(j->unwrap)) return REFUSED;
        if (r.status == 200 || r.status == 206) return !whole ? BROKEN : r.size > 0 ? ENDED : WENT;
        return r.status >= 400 && r.status < 500 && r.status != 408 && r.status != 429 ? REFUSED : BROKEN;
    }
    return REFUSED;
}

static bool nap(job_t *j, int ms)
{
    const int64_t until = port_us() + ms * 1000LL;
    hold();
    while (!gone_now(j->epoch) && port_us() < until) rest(200);
    const bool good = j->epoch == s.epoch;
    let();
    return good;
}

/* The list in j->text, from j->url, and those that follow it. */
static int pieces(job_t *j)
{
    uint64_t before = 0;
    bool has = false;
    int misses = 0;
    int64_t read_at = port_us();
    j->first[0] = 0;
    for (;;) {
        list_t l;
        foil_list_read(j->text, j->have, has ? &before : NULL, &l);
        if (l.kind == LIST_PIECES && l.next.size) {
            if (l.is_locked) return REFUSED;
            const char *text = (const char *) j->text;
            if (!lead(j, j->url, text + l.next.at, l.next.size, j->piece)) return REFUSED;
            bool good = true;
            if (l.first.size) {
                static FOIL_FAR char first[URL];
                if (!lead(j, j->url, text + l.first.at, l.first.size, first)) return REFUSED;
                if (strcmp(first, j->first)) {
                    memcpy(j->first, first, sizeof first);
                    /* The list is read again behind these: what is fetched here does not touch it. */
                    foil_unwrap_file(j->unwrap);
                    const size_t have = j->have;
                    good = fetch(j, first, on_piece) != BROKEN;
                    j->have = have;
                    if (!good) j->first[0] = 0;
                }
            }
            const size_t have = j->have;
            const uint64_t heard = j->heard;
            foil_unwrap_file(j->unwrap);
            const int went = good ? fetch(j, j->piece, on_piece) : BROKEN;
            j->have = have;
            if (gone(j)) return BROKEN;
            if (foil_unwrap_strange(j->unwrap)) return REFUSED;
            if (went != BROKEN) foil_unwrap_end(j->unwrap, on_sound, j);
            /* What was heard in part is not begun again, and one that cannot be had is not waited for. */
            if (went == WENT || went == ENDED || went == REFUSED || j->heard != heard) before = l.number, has = true;
            if (j->heard != heard) misses = 0;
            else if (++misses > MISSES) return BROKEN;
            else if (went != WENT && went != ENDED && !nap(j, 500)) return BROKEN;
            continue;
        }
        if (l.kind == LIST_PIECES && l.ended) return ENDED;
        /* Nothing new: half of what a piece lasts, and once more. */
        int wait = (int) (l.kind == LIST_PIECES ? l.again_ms / 2 : 2000) - (int) ((port_us() - read_at) / 1000);
        if (wait < FRESH) wait = FRESH;
        if (wait > 6000) wait = 6000;
        if (!nap(j, wait)) return BROKEN;
        read_at = port_us();
        const int went = fetch(j, j->url, on_text);
        if (went == REFUSED) return BROKEN; /* the token may be too old: from the beginning again */
        if (went == BROKEN) {
            if (++misses > MISSES || gone(j)) return BROKEN;
            j->have = 0;
        }
    }
}

/* From the address that was asked for to where the sound is. */
static int listen(job_t *j)
{
    for (int i = 0; i < LEADS; i++) {
        foil_unwrap_file(j->unwrap);
        const int went = fetch(j, j->url, on_any);
        if (gone(j)) return BROKEN;
        /* A short one was not looked at yet. */
        if (!j->told && j->have) j->told = true, j->is_list = foil_list_is(j->text, j->have);
        if (went == REFUSED) return REFUSED;
        if (!j->is_list) {
            if (j->told && j->have && !foil_unwrap_next(j->unwrap, j->text, j->have, on_sound, j)) return REFUSED;
            if (went != BROKEN) foil_unwrap_end(j->unwrap, on_sound, j);
            return went;
        }
        if (went == BROKEN) return BROKEN;
        list_t l;
        foil_list_read(j->text, j->have, NULL, &l);
        if (l.kind == LIST_PIECES) return pieces(j);
        if (l.kind == LIST_NONE || !lead(j, j->url, (const char *) j->text + l.next.at, l.next.size, j->piece)) return REFUSED;
        memcpy(j->url, j->piece, sizeof j->url);
    }
    return REFUSED;
}

static bool on_the_air(job_t *j)
{
    for (int i = 0; i < 100 && !gone(j); i++) {
        const foil_wifi_state_t is = foil_wifi_state();
        if (is == FOIL_WIFI_UP) return true;
        if (is != FOIL_WIFI_JOINING && is != FOIL_WIFI_ASLEEP && i > 15) return false;
        nap(j, 200);
    }
    return false;
}

static int stay(job_t *j, const char *url)
{
    int misses = 0;
    for (;;) {
        snprintf(j->url, sizeof j->url, "%s", url);
        const uint64_t heard = j->heard;
        const int went = on_the_air(j) ? listen(j) : BROKEN;
        if (gone(j)) return BROKEN;
        /* A file has an end. What says no size is a station that hung up. */
        if (went == ENDED && j->heard != heard) return ENDED;
        misses = j->heard - heard < 32 * 1024 ? misses + 1 : 1;
        if (misses >= MISSES || (went == REFUSED && misses > 1)) return REFUSED;
        if (!nap(j, misses < 5 ? 500 << misses : 8000)) return BROKEN;
    }
}

static void *take_in(void *unused)
{
    (void) unused;
    for (;;) {
        hold();
        while (!s.url) pthread_cond_wait(&s.moved, &s.lock);
        char *url = s.url, *hosts = s.hosts;
        const size_t hosts_size = s.hosts_size;
        const int epoch = s.epoch;
        s.url = s.hosts = NULL;
        let();
        job_t *j = foil_big_alloc(sizeof *j);
        void *unwrap = foil_big_alloc(foil_unwrap_size());
        uint8_t *ring = foil_big_alloc(RING);
        int16_t *ready = foil_big_alloc(READY * 2 * sizeof *ready);
        int end = REFUSED;
        if (j && unwrap && ring && ready) {
            memset(j, 0, sizeof *j);
            memset(unwrap, 0, foil_unwrap_size());
            j->epoch = epoch, j->unwrap = unwrap, j->hosts = hosts;
            hold();
            s.ring = ring, s.ready = ready;
            s.in = s.out = s.made = s.played = 0;
            s.over = false, s.ramp = 0;
            s.lowest = READY, s.dry = s.dry_ms = s.asks = s.slow_ask_ms = 0, s.dry_at = 0;
            s.run = epoch;
            tell();
            let();
            end = stay(j, url);
            burn((char *) j->text, j->room);
        }
        hold();
        /* What there is of a file is played to its end. */
        s.over = true;
        tell();
        while (end == ENDED && !gone_now(epoch) && (s.holds || s.made != s.played || s.in != s.out)) rest(200);
        if (epoch == s.epoch) s.state = end == ENDED ? FOIL_STREAM_OFF : FOIL_STREAM_ERROR, s.epoch++;
        s.ring = NULL;
        s.ready = NULL;
        tell();
        let();
        foil_big_free(ring);
        foil_big_free(ready);
        foil_big_free(unwrap);
        burn((char *) j, j ? sizeof *j : 0);
        burn(url, strlen(url));
        burn(hosts, hosts_size);
    }
    return NULL;
}

/* ------------------------------------------------------------------ unpacking it */

typedef struct {
    uint8_t work[WORK];
    size_t from, have; /* what is still to be unpacked lies from `from` on */
    int16_t sound[SOUND_MOST], out[LEVELLED * 2];
    int run;
    uint8_t kind;
    bool is_known;
} unpack_t;

/* With the lock held: as much of the ring as there is room for. */
static void fill(unpack_t *u)
{
    /* Moved to the front only when little is left: after every piece of sound it took longer than some of the unpacking. */
    if (u->have < WORK / 2) memmove(u->work, u->work + u->from, u->have), u->from = 0;
    size_t n = s.in - s.out;
    if (n > WORK - u->from - u->have) n = WORK - u->from - u->have;
    while (n) {
        const size_t at = s.out % RING, part = n < RING - at ? n : RING - at;
        memcpy(u->work + u->from + u->have, s.ring + at, part);
        u->have += part, s.out += part, n -= part;
    }
    tell();
}

/* With the lock held. False when it is another one's turn by then. */
static bool give(const int16_t *from, size_t frames, int run)
{
    while (frames) {
        if (!s.ring || s.run != run || s.epoch != run) return false;
        const size_t room = READY - (s.made - s.played), at = s.made % READY;
        size_t n = frames < room ? frames : room;
        if (n > READY - at) n = READY - at;
        if (!n) {
            pthread_cond_wait(&s.moved, &s.lock);
            continue;
        }
        memcpy(s.ready + at * 2, from, n * 2 * sizeof *from);
        s.made += n, from += n * 2, frames -= n;
    }
    return true;
}

static void *unpack(void *unused)
{
    (void) unused;
    unpack_t *u = NULL;
    void *decoder = NULL, *level = NULL;
    hold();
    for (;;) {
        if (!s.ring || s.run != s.epoch) {
            /* Nothing runs: the memory goes back. */
            foil_big_free(u), foil_big_free(decoder), foil_big_free(level);
            u = NULL, decoder = level = NULL;
            s.holds = 0;
            pthread_cond_wait(&s.moved, &s.lock);
            continue;
        }
        if (!u || u->run != s.run) {
            if (!u) u = foil_big_alloc(sizeof *u);
            if (!decoder) decoder = foil_big_alloc(foil_tune_size());
            if (!level) level = foil_big_alloc(foil_level_size());
            if (!u || !decoder || !level) {
                s.epoch++, s.state = FOIL_STREAM_ERROR;
                tell();
                continue;
            }
            u->from = u->have = 0, u->run = s.run, u->is_known = false;
            memset(level, 0, foil_level_size());
        }
        fill(u);
        s.holds = u->have;
        if (u->have && (!u->is_known || u->kind != s.kind)) {
            u->is_known = true, u->kind = s.kind;
            foil_tune_start(decoder, u->kind);
        }
        const bool ended = s.over && s.in == s.out;
        if (!u->have) {
            pthread_cond_wait(&s.moved, &s.lock);
            continue;
        }
        const size_t seen = s.in;
        let();
        const tune_t t = foil_tune_next(decoder, u->work + u->from, u->have, ended, u->sound);
        u->from += t.used;
        u->have -= t.used;
        moved_t m = {0};
        bool good = true;
        for (size_t at = 0; good && at < t.frames; at += m.used) {
            m = foil_level_next(level, t.rate, u->sound + at * 2, t.frames - at, u->out, LEVELLED);
            hold();
            good = give(u->out, m.made, u->run);
            let();
        }
        hold();
        if (!t.used && !t.frames && u->from) {
            /* There may be more that only found no room behind this. */
            memmove(u->work, u->work + u->from, u->have), u->from = 0;
            tell();
            continue;
        }
        /* More has to come first. */
        if (!t.used && !t.frames && !ended && s.ring && s.in == seen && !s.over && s.epoch == u->run) pthread_cond_wait(&s.moved, &s.lock);
        if (!t.used && !t.frames && (ended || u->have == WORK)) u->have = 0; /* no more can come behind it */
        s.holds = u->have;
        tell();
    }
    return NULL;
}

/* ------------------------------------------------------------------ from the game's thread */

static char *copy(const char *from, size_t size)
{
    char *to = foil_big_alloc(size);
    if (to) memcpy(to, from, size);
    return to;
}

static void drop_wish(void)
{
    if (s.url) burn(s.url, strlen(s.url));
    burn(s.hosts, s.hosts_size);
    s.url = s.hosts = NULL;
}

bool foil_stream_start(const char *url, const char *hosts)
{
    if (strlen(url) >= URL || foil_settings.wifi == FOIL_WIFI_NEVER) return false;
    size_t size = 1;
    for (const char *h = hosts; h && *h; h += strlen(h) + 1) size += strlen(h) + 1;
    char *mine = copy(url, strlen(url) + 1), *names = hosts ? copy(hosts, size) : NULL;
    if (mine && !names && hosts) burn(mine, strlen(mine)), mine = NULL;
    if (!mine) return burn(names, size), false;
    foil_net_rest(false); /* a game lets the radio rest */
    foil_net_use();
    hold();
    if (!s.up) s.up = port_net_spawn(take_in) && music_thread(unpack, SOUND_UNPACKS);
    const bool up = s.up;
    drop_wish();
    s.epoch++;
    s.state = up ? FOIL_STREAM_WAITS : FOIL_STREAM_ERROR;
    s.asked_at = port_us();
    if (up) s.url = mine, s.hosts = names, s.hosts_size = size;
    tell();
    let();
    if (!up) burn(mine, strlen(mine)), burn(names, size);
    return up;
}

void foil_stream_stop(void)
{
    hold();
    drop_wish();
    if (s.state != FOIL_STREAM_OFF) s.epoch++;
    s.state = FOIL_STREAM_OFF;
    tell();
    let();
}

int foil_stream_state(void)
{
    hold();
    const int state = s.state;
    let();
    return state;
}

void foil_stream_mix(int16_t *stereo, int frames)
{
    hold();
    s.asked_at = port_us();
    if (s.ready && s.run == s.epoch && (s.state == FOIL_STREAM_WAITS || s.state == FOIL_STREAM_PLAYS)) {
        const size_t there = s.made - s.played;
        if (s.state == FOIL_STREAM_WAITS && ((there >= BEGIN && s.in - s.out >= AHEAD) || (s.over && there))) {
            s.state = FOIL_STREAM_PLAYS, s.ramp = 0;
            if (s.dry_at) {
                const int ms = (int) ((port_us() - s.dry_at) / 1000);
                if (ms > s.dry_ms) s.dry_ms = ms;
                s.dry_at = 0;
                foil_slow_ran_out(ms);
            }
        }
        if (s.state == FOIL_STREAM_PLAYS) {
            const size_t n = there < (size_t) frames ? there : (size_t) frames;
            for (size_t i = 0; i < n; i++, s.played++) {
                const int16_t *from = s.ready + s.played % READY * 2;
                for (int side = 0; side < 2; side++) {
                    const int v = stereo[i * 2 + (size_t) side] + from[side] * s.ramp / RAMP;
                    stereo[i * 2 + (size_t) side] = (int16_t) (v > 32767 ? 32767 : v < -32768 ? -32768 : v);
                }
                if (s.ramp < RAMP) s.ramp++;
            }
            if (there < s.lowest) s.lowest = there;
            if (n < (size_t) frames && !s.over) s.state = FOIL_STREAM_WAITS, s.dry++, s.dry_at = port_us();
            tell();
        }
    }
    let();
}

void foil_stream_told(foil_stream_told_t *out)
{
    hold();
    *out = (foil_stream_told_t) {.dry = s.dry, .dry_ms = s.dry_ms, .asks = s.asks, .slow_ask_ms = s.slow_ask_ms,
                                 .ready_ms = (int) ((s.made - s.played) / 32), .lowest_ms = (int) (s.lowest / 32)};
    /* So much came in for so much that was heard. */
    if (s.out && s.made) out->packed_ms = (int) ((uint64_t) (s.in - s.out) * s.made / 32 / s.out);
    let();
}
