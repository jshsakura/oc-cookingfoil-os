#include "slow.h"

#include <pthread.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "engine.h"
#include "port.h"

enum {
    PLACES = 16,
    STEPS = 64,            /* of 4 ms: a picture that takes longer than all of them counts as the last */
    STEP_US = 4000,
    SPEAKER_US = 30000,    /* what the speaker of the boards holds */
    HOLE_US = 2000,        /* shorter than this nobody hears */
};

typedef struct {
    foil_slow_t is;
    uint16_t steps[STEPS];
    uint32_t used;
} place_t;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static FOIL_FAR place_t places[PLACES];
static uint32_t uses;
static char opening[20]; /* and since when */
static int64_t opened_at, dry_at; /* when the speaker has nothing left; 0: it did not begin */
static int writing;
static int64_t spoken; /* frames since the last clear, so that no holes means something */
static place_t *playing; /* the sound belongs to it */

static void name_of(const char *path, char out[20])
{
    const char *name = strrchr(path, '/');
    snprintf(out, 20, "%s", name ? name + 1 : path);
    char *dot = strrchr(out, '.');
    if (dot && dot != out) *dot = 0;
}

/* With the lock held. The one that was seen least lately makes room. */
static place_t *place(const char *name)
{
    place_t *old = places;
    for (int i = 0; i < PLACES; i++) {
        if (places[i].used && !strcmp(places[i].is.name, name)) return places[i].used = ++uses, &places[i];
        if (places[i].used < old->used) old = &places[i];
    }
    if (playing == old) playing = NULL;
    memset(old, 0, sizeof *old);
    snprintf(old->is.name, sizeof old->is.name, "%s", name);
    old->used = ++uses;
    return old;
}

void foil_slow_open(const char *name)
{
    pthread_mutex_lock(&lock);
    name_of(name, opening);
    opened_at = port_us();
    pthread_mutex_unlock(&lock);
}

void foil_slow_frame(const char *name, int us, bool drew)
{
    char is[20];
    name_of(name, is);
    pthread_mutex_lock(&lock);
    place_t *p = place(is);
    if (drew) {
        const int step = us / STEP_US < STEPS ? us / STEP_US : STEPS - 1;
        /* Half of everything is forgotten when one of them is full: the shares stay. */
        if (p->steps[step] == UINT16_MAX) for (int i = 0; i < STEPS; i++) p->steps[i] /= 2;
        p->steps[step]++;
        p->is.drawn++;
    }
    if (us / 1000 > p->is.worst_ms) p->is.worst_ms = us / 1000;
    if (opened_at && drew && !strcmp(opening, is)) {
        const int ms = (int) ((port_us() - opened_at) / 1000);
        if (ms > p->is.open_ms) p->is.open_ms = ms;
        opened_at = 0;
    }
    if (name[0] == '/') playing = p; /* a file: it is the one that is heard */
    pthread_mutex_unlock(&lock);
}

void foil_slow_voice(const char *name)
{
    pthread_mutex_lock(&lock);
    playing = place(name);
    dry_at = 0;
    pthread_mutex_unlock(&lock);
}

void foil_slow_sound(int frames)
{
    const int64_t now = port_us();
    pthread_mutex_lock(&lock);
    writing = frames;
    spoken += frames;
    if (!frames) dry_at = 0;
    else if (dry_at && now - dry_at > HOLE_US && playing) {
        const int ms = (int) ((now - dry_at) / 1000);
        playing->is.holes++;
        if (ms > playing->is.hole_ms) playing->is.hole_ms = ms;
    }
    if (frames && dry_at < now) dry_at = now;
    pthread_mutex_unlock(&lock);
}

void foil_slow_sounded(void)
{
    const int64_t now = port_us();
    pthread_mutex_lock(&lock);
    dry_at += writing * 1000000LL / FOIL_RATE;
    /* It came back from waiting for room, so no more than that lies there. */
    if (dry_at > now + SPEAKER_US) dry_at = now + SPEAKER_US;
    pthread_mutex_unlock(&lock);
}

void foil_slow_ran_out(int ms)
{
    pthread_mutex_lock(&lock);
    if (playing) {
        playing->is.holes++;
        if (ms > playing->is.hole_ms) playing->is.hole_ms = ms;
    }
    pthread_mutex_unlock(&lock);
}

static int late(const place_t *p)
{
    long all = 0, over = 0;
    for (int i = 0; i < STEPS; i++) all += p->steps[i];
    for (int i = STEPS - 1; i >= 0; i--) {
        over += p->steps[i];
        if (over * 100 >= all && over) return i == STEPS - 1 ? p->is.worst_ms : (i + 1) * STEP_US / 1000;
    }
    return 0;
}

int foil_slow_list(foil_slow_t *out, int max)
{
    int n = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < PLACES; i++) {
        if (!places[i].used || (!places[i].is.drawn && !places[i].is.holes)) continue;
        foil_slow_t one = places[i].is;
        one.late_ms = late(&places[i]);
        if (one.late_ms > one.worst_ms) one.late_ms = one.worst_ms;
        int at = n < max ? n++ : max;
        for (; at > 0 && out[at - 1].worst_ms < one.worst_ms; at--) if (at < max) out[at] = out[at - 1];
        if (at < max) out[at] = one;
    }
    pthread_mutex_unlock(&lock);
    return n;
}

void foil_slow_words(char *out, size_t size)
{
    foil_slow_t list[PLACES];
    const int n = foil_slow_list(list, PLACES);
    size_t at = 0;
    if (size) out[0] = 0;
    for (int i = 0; i < n && at < size; i++) {
        const foil_slow_t *p = &list[i];
        char one[96], name[20];
        /* It goes into the head of a request. */
        for (int k = 0; k < 20; k++) {
            const char c = p->name[k];
            name[k] = !c || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.' ? c : '_';
        }
        const int wide = snprintf(one, sizeof one, "%s%s %d %d %d %d %d %d", i ? ";" : "", name, p->drawn, p->late_ms, p->worst_ms, p->open_ms, p->holes, p->hole_ms);
        if (at + (size_t) wide >= size) return;
        memcpy(out + at, one, (size_t) wide + 1);
        at += (size_t) wide;
    }
}

void foil_slow_clear(void)
{
    pthread_mutex_lock(&lock);
    /* Whoever speaks goes on speaking. */
    char who[20] = "";
    if (playing) snprintf(who, sizeof who, "%s", playing->is.name);
    memset(places, 0, sizeof places);
    playing = NULL;
    spoken = 0;
    if (who[0]) playing = place(who);
    pthread_mutex_unlock(&lock);
}

void foil_slow_say(bool anew)
{
    foil_slow_t list[PLACES];
    const int n = foil_slow_list(list, PLACES);
    for (int i = 0; i < n; i++) {
        const foil_slow_t *p = &list[i];
        printf("PACE %s drawn=%d late_ms=%d worst_ms=%d open_ms=%d holes=%d hole_ms=%d\n", p->name, p->drawn, p->late_ms, p->worst_ms, p->open_ms, p->holes, p->hole_ms);
    }
    pthread_mutex_lock(&lock);
    if (spoken) printf("HEARD %s ms=%d holes=%d\n", playing ? playing->is.name : "-", (int) (spoken * 1000 / FOIL_RATE), playing ? playing->is.holes : 0);
    pthread_mutex_unlock(&lock);
    if (anew) foil_slow_clear();
}
