/*
 * SOLO without its server: songs, covers and the list of songs, kept in <data>/solo/<server>/.
 * A song is the server's own file byte for byte, so a place in it is the same place in either.
 * Songs and covers are kept only where there is plenty of room, which means on a card.
 */
#ifdef FOIL_TABLET

#include "solo_inner.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "art.h"
#include "engine.h"
#include "hub.h"
#include "port.h"

enum {
    KEPT_MAX = 6000, /* files; three kinds of them */
    NAME = 40,
    LIST_MAX = 2 * 1024 * 1024,
    LIST_SMALL = 256 * 1024, /* the longest list that is kept where there is little room */
    LATER_S = 5,             /* until a server that did not answer is asked again */
    TRIES = 5,
    PATIENCE = 100,          /* times 50 ms: how long a song that is playing is let go first */
};
#define SPARE (512ull << 20) /* what is always left free for games */

typedef uint64_t mark_t; /* which song, and in the lowest two bits which kind of file */

static struct {
    pthread_mutex_t lock;
    char folder[200];
    mark_t *kept; /* in order */
    int count;
    int songs;    /* how many of them are sound */
    mark_t in_use; /* being read by the player: not to be removed */
} keep = {.lock = PTHREAD_MUTEX_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&keep.lock); }
static void let(void) { pthread_mutex_unlock(&keep.lock); }

static uint64_t hash(const char *text)
{
    uint64_t h = 0xcbf29ce484222325u;
    for (; *text; text++) h = (h ^ (uint8_t) *text) * 0x100000001b3u;
    return h;
}
static mark_t mark(solo_kind_t kind, const char *id) { return (hash(id) & ~(mark_t) 3) | kind; }

/* ------------------------------------------------------------------ what is there */

static const char *const ENDS[] = {"mp3", "pcm", "art"};

static void file_of(mark_t m, char *out, size_t size)
{
    hold();
    snprintf(out, size, "%s/%016llx.%s", keep.folder, (unsigned long long) m, ENDS[m & 3]);
    let();
}

/* With the lock held: where it is, or where it would have to go. */
static int place(mark_t m, bool *there)
{
    int low = 0, high = keep.count;
    while (low < high) {
        const int middle = (low + high) / 2;
        if (keep.kept[middle] < m) low = middle + 1;
        else high = middle;
    }
    *there = low < keep.count && keep.kept[low] == m;
    return low;
}

static void note(mark_t m)
{
    bool there;
    const int at = place(m, &there);
    if (there || !keep.kept || keep.count == KEPT_MAX) return;
    memmove(keep.kept + at + 1, keep.kept + at, (size_t) (keep.count - at) * sizeof *keep.kept);
    keep.kept[at] = m;
    keep.count++;
    keep.songs += (m & 3) != SOLO_COVER;
}

static void strike(mark_t m)
{
    bool there;
    const int at = place(m, &there);
    if (!there) return;
    keep.count--;
    memmove(keep.kept + at, keep.kept + at + 1, (size_t) (keep.count - at) * sizeof *keep.kept);
    keep.songs -= (m & 3) != SOLO_COVER;
}

static bool has(mark_t m)
{
    bool there = false;
    hold();
    if (keep.kept) place(m, &there);
    let();
    return there;
}

bool solo_kept(solo_kind_t kind, const char *id) { return has(mark(kind, id)); }
bool foil_solo_is_kept(const char *id) { return solo_is_local(id) || solo_kept(SOLO_SOUND, id) || solo_kept(SOLO_PLAIN, id); }

static int in_order(const void *a, const void *b)
{
    const mark_t x = *(const mark_t *) a, y = *(const mark_t *) b;
    return x < y ? -1 : x > y;
}

void solo_keep_open(const char *server)
{
    char folder[sizeof keep.folder], path[sizeof folder + 300];
    /* Only what a start finds half done is left over; later such a file may be one that is being written. */
    static bool is_swept;
    enum { HALVES = 16 };
    mark_t *found = foil_big_alloc(KEPT_MAX * sizeof *found), half[HALVES];
    int count = 0, songs = 0, halves = 0;
    snprintf(folder, sizeof folder, "%s/solo", port_data_dir());
    mkdir(folder, 0777);
    snprintf(folder, sizeof folder, "%s/solo/%08lx", port_data_dir(), (unsigned long) (hash(server) & 0xffffffffu));
    mkdir(folder, 0777);
    DIR *d = found ? opendir(folder) : NULL;
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        char *end;
        const mark_t m = strtoull(e->d_name, &end, 16);
        if (end != e->d_name + 16 || *end != '.' || (m & 3) > SOLO_COVER) continue;
        if (!strcmp(end + 1, ENDS[m & 3])) {
            if (count < KEPT_MAX) found[count++] = m;
        } else if (strstr(end, ".half") && halves < HALVES) {
            half[halves++] = m;
        }
    }
    if (d) closedir(d);
    /* The power went while these were written or renamed. In the second case both names may lead to the same
     * place on the card, so the whole one is not to be trusted either. */
    for (int i = 0; i < halves && !is_swept; i++) {
        const int stem = snprintf(path, sizeof path, "%s/%016llx.%s", folder, (unsigned long long) half[i], ENDS[half[i] & 3]);
        remove(path);
        for (char writer = 'a'; writer <= 'b'; writer++) {
            snprintf(path + stem, sizeof path - (size_t) stem, ".half%c", writer);
            remove(path);
        }
        for (int k = 0; k < count; k++) {
            if (found[k] == half[i]) found[k--] = found[--count];
        }
    }
    is_swept = true;
    for (int i = 0; i < count; i++) songs += (found[i] & 3) != SOLO_COVER;
    if (found) qsort(found, (size_t) count, sizeof *found, in_order);
    hold();
    memcpy(keep.folder, folder, sizeof folder);
    mark_t *before = keep.kept;
    keep.kept = found;
    keep.count = count;
    keep.songs = songs;
    let();
    foil_big_free(before);
}

static bool is_roomy(void)
{
    uint64_t total, left;
    port_storage_usage(&total, &left);
    return left > SPARE;
}

/* ------------------------------------------------------------------ the list and the covers */

char *solo_list_read(size_t *size)
{
    char path[240];
    hold();
    snprintf(path, sizeof path, "%s/list.json", keep.folder);
    let();
    char *text = (char *) foil_read_file(path, LIST_MAX, size);
    if (text) return text;
    /* The power went between taking the old one away and naming the new one. */
    strcat(path, ".new");
    return (char *) foil_read_file(path, LIST_MAX, size);
}

void solo_list_write(const char *text, size_t size)
{
    char path[240];
    size_t had = 0;
    if (size > LIST_SMALL && !is_roomy()) return;
    char *before = solo_list_read(&had);
    const bool same = before && had == size && !memcmp(before, text, size);
    foil_big_free(before);
    if (same) return; /* it is asked for often, and flash wears */
    hold();
    snprintf(path, sizeof path, "%s/list.json", keep.folder);
    let();
    if (!foil_write_file(path, text, size)) printf("SOLO could not keep its list\n");
}

uint16_t *solo_cover_read(const char *id)
{
    char path[240];
    size_t size = 0;
    const mark_t m = mark(SOLO_COVER, id);
    if (!has(m)) return NULL;
    file_of(m, path, sizeof path);
    uint16_t *pixels = (uint16_t *) foil_read_file(path, FOIL_ART_BYTES, &size);
    if (pixels && size == FOIL_ART_BYTES) return pixels;
    foil_big_free(pixels);
    hold();
    strike(m);
    let();
    return NULL;
}

void solo_cover_write(const char *id, const uint16_t *pixels)
{
    char path[240];
    const mark_t m = mark(SOLO_COVER, id);
    if (has(m) || !is_roomy()) return;
    file_of(m, path, sizeof path);
    if (!foil_write_file(path, pixels, FOIL_ART_BYTES)) return;
    hold();
    note(m);
    let();
}

/* ------------------------------------------------------------------ one song */

FILE *solo_sound_open(solo_kind_t kind, const char *id)
{
    char path[240];
    const mark_t m = mark(kind, id);
    bool there = false;
    hold();
    if (keep.kept) place(m, &there);
    if (there) keep.in_use = m;
    let();
    if (!there) return NULL;
    file_of(m, path, sizeof path);
    FILE *f = fopen(path, "rb");
    if (f) return f;
    const bool is_gone = errno == ENOENT;
    hold();
    keep.in_use = 0;
    if (is_gone) strike(m);
    let();
    return NULL;
}

void solo_sound_close(FILE *f)
{
    fclose(f);
    hold();
    keep.in_use = 0;
    let();
}

void solo_sound_bad(solo_kind_t kind, const char *id)
{
    hold();
    strike(mark(kind, id));
    let();
}

bool solo_save_begin(solo_save_t *s, solo_kind_t kind, const char *id, char writer)
{
    *s = (solo_save_t) {.mark = mark(kind, id)};
    if (foil_solo_is_kept(id) || !is_roomy()) return false;
    file_of(s->mark, s->path, sizeof s->path);
    snprintf(s->half, sizeof s->half, "%s.half%c", s->path, writer);
    return (s->file = fopen(s->half, "wb")) != NULL;
}

void solo_save_add(solo_save_t *s, size_t at, const uint8_t *data, size_t size)
{
    if (!s->file || at + size <= s->size) return;
    const size_t known = at < s->size ? s->size - at : 0;
    if (at > s->size || fwrite(data + known, 1, size - known, s->file) != size - known) {
        solo_save_end(s, false);
        return;
    }
    s->size += size - known;
}

bool solo_save_end(solo_save_t *s, bool whole)
{
    if (!s->file) return false;
    bool good = fclose(s->file) == 0 && whole && s->size && !has(s->mark);
    s->file = NULL;
    if (good) good = foil_replace_file(s->half, s->path);
    if (!good) {
        remove(s->half);
        return false;
    }
    /* Another server may have been chosen meanwhile, with a shelf of its own. */
    char now[sizeof s->path];
    file_of(s->mark, now, sizeof now);
    if (strcmp(now, s->path)) return true;
    hold();
    note(s->mark);
    let();
    solo_news();
    return true;
}

/* ------------------------------------------------------------------ all of them */

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    bool up, wanted, drop;
    int epoch; /* goes up with every wish, so that work on the one before ends */
    char (*ids)[72];
    int count;
} all = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

typedef struct {
    solo_save_t save;
    int epoch;
    size_t base, at; /* base: where the piece begins that is under way */
    bool first, packed, full;
    port_http_response_t answer;
} get_t;

static bool given_up(void *ctx)
{
    pthread_mutex_lock(&all.lock);
    const bool yes = all.epoch != ((get_t *) ctx)->epoch;
    pthread_mutex_unlock(&all.lock);
    return yes;
}

static bool on_bytes(void *ctx, const uint8_t *data, size_t size)
{
    get_t *g = ctx;
    if (g->first) {
        g->first = false;
        if (g->answer.status == 200) g->at = g->base;
        if (!g->at && (g->save.mark & 3) == SOLO_SOUND && solo_is_packed(data, size)) return g->packed = true, false;
    }
    for (int i = 0; i < PATIENCE && solo_is_hungry() && !given_up(g); i++) usleep(50 * 1000);
    solo_save_add(&g->save, g->at, data, size);
    g->at += size;
    if (!g->save.file) g->full = true;
    return g->save.file && !given_up(g);
}

typedef enum { GOT, REFUSED, NO_ANSWER, NO_ROOM } got_t;

/* One file, or one piece of the unpacked kind. */
static got_t get_part(const solo_who_t *who, get_t *g, const char *path)
{
    char range[48];
    for (int i = 0; i < TRIES && !given_up(g); i++) {
        const size_t before = g->save.size;
        bool whole = false;
        g->first = true;
        g->at = g->base ? g->base : g->save.size;
        snprintf(range, sizeof range, "Range: bytes=%zu-", g->at);
        const int status = solo_ask(who, &(solo_ask_t) {.method = "GET", .path = path, .more = g->at && !g->base ? range : NULL,
            .sink = on_bytes, .stop = given_up, .ctx = g, .answer = &g->answer}, &whole);
        if (g->packed) return REFUSED;
        if (g->full) return NO_ROOM;
        if (whole && (status == 200 || status == 206)) return GOT;
        if (status == 416 && g->save.size) return GOT;
        if (status >= 300 && status < 500) return REFUSED;
        if (g->save.size > before) i = 0;
        if (!status && foil_wifi_state() != FOIL_WIFI_UP) break;
        usleep(300 * 1000);
    }
    /* A server that is there and cannot give this one is not waited for. */
    return g->answer.status >= 500 ? REFUSED : NO_ANSWER;
}

static got_t get_song(const solo_who_t *who, const char *id, int epoch)
{
    static FOIL_FAR get_t g; /* only the one thread */
    char path[280], end[16];
    g = (get_t) {.epoch = epoch};
    if (foil_solo_is_kept(id)) return GOT;
    if (!solo_save_begin(&g.save, SOLO_SOUND, id, 'a')) return foil_solo_is_kept(id) ? GOT : NO_ROOM;
    solo_path(path, sizeof path, "/api/audio/", id, "");
    got_t got = get_part(who, &g, path);
    solo_save_end(&g.save, got == GOT);
    if (!g.packed) return got;
    g = (get_t) {.epoch = epoch};
    if (!solo_save_begin(&g.save, SOLO_PLAIN, id, 'a')) return NO_ROOM;
    for (int piece = 0;; piece++) {
        snprintf(end, sizeof end, "/%d", piece);
        solo_path(path, sizeof path, "/api/pcm/", id, end);
        g.base = g.save.size;
        got = get_part(who, &g, path);
        if (got != GOT || g.save.size == g.base) break;
    }
    /* The piece after the last one is not there. */
    const bool whole = got == GOT || (got == REFUSED && g.answer.status == 404 && g.save.size);
    solo_save_end(&g.save, whole);
    return whole ? GOT : got;
}

static void drop_all(void)
{
    char path[240], playing[72], folder[sizeof keep.folder];
    solo_playing(playing);
    hold();
    memcpy(folder, keep.folder, sizeof folder);
    let();
    for (int i = 0;;) {
        hold();
        /* Another server chosen meanwhile keeps what it has. */
        const mark_t m = i < keep.count && !strcmp(folder, keep.folder) ? keep.kept[i] : 0;
        const bool stays = m == keep.in_use || (m & 3) == SOLO_COVER || m == mark(SOLO_SOUND, playing) || m == mark(SOLO_PLAIN, playing);
        if (m && !stays) strike(m);
        let();
        if (!m) return;
        if (stays) {
            i++;
            continue;
        }
        snprintf(path, sizeof path, "%s/%016llx.%s", folder, (unsigned long long) m, ENDS[m & 3]);
        remove(path);
    }
}

static void *gather(void *ctx)
{
    (void) ctx;
    pthread_mutex_lock(&all.lock);
    for (;;) {
        while (!all.wanted && !all.drop) pthread_cond_wait(&all.wake, &all.lock);
        const int epoch = all.epoch;
        const bool drop = all.drop;
        all.drop = false;
        got_t got = GOT;
        bool missed = false;
        for (int i = 0; !drop && i < all.count && all.epoch == epoch; i++) {
            char id[72];
            memcpy(id, all.ids[i], sizeof id);
            pthread_mutex_unlock(&all.lock);
            solo_who_t who;
            const bool is_up = foil_wifi_state() == FOIL_WIFI_UP;
            got = !is_up ? NO_ANSWER : solo_who(&who) ? get_song(&who, id, epoch) : REFUSED;
            pthread_mutex_lock(&all.lock);
            missed |= got == NO_ANSWER;
            if (!is_up || got == NO_ROOM) break;
        }
        if (drop) {
            pthread_mutex_unlock(&all.lock);
            drop_all();
            pthread_mutex_lock(&all.lock);
        } else if (all.epoch == epoch && missed && got != NO_ROOM) {
            /* The wish stands: it goes on when the server is there again. */
            struct timespec until;
            clock_gettime(CLOCK_REALTIME, &until);
            until.tv_sec += LATER_S;
            pthread_cond_timedwait(&all.wake, &all.lock, &until);
            continue;
        } else if (all.epoch == epoch) {
            all.wanted = false;
        }
        pthread_mutex_unlock(&all.lock);
        solo_news();
        pthread_mutex_lock(&all.lock);
    }
    return NULL;
}

static void wish(char (*ids)[72], int count, bool drop)
{
    pthread_mutex_lock(&all.lock);
    char (*before)[72] = all.ids;
    all.epoch++;
    all.ids = ids;
    all.count = count;
    all.wanted = count > 0;
    all.drop = drop;
    if (!all.up && (all.wanted || all.drop)) all.up = solo_thread(gather);
    if (!all.up) all.wanted = false;
    pthread_cond_signal(&all.wake);
    pthread_mutex_unlock(&all.lock);
    foil_big_free(before);
}

void foil_solo_keep_all(void)
{
    const int count = foil_solo_count();
    char (*ids)[72] = count ? foil_big_alloc((size_t) count * sizeof *ids) : NULL;
    if (!ids) return;
    for (int i = 0; i < count; i++) memcpy(ids[i], foil_solo_song(i)->id, sizeof *ids);
    wish(ids, count, false);
}
void foil_solo_keep_stop(void) { wish(NULL, 0, false); }
void foil_solo_keep_drop(void) { wish(NULL, 0, true); }

void foil_solo_keeping(foil_keeping_t *out)
{
    *out = (foil_keeping_t) {.of = foil_solo_count()};
    for (int i = 0; i < out->of; i++) out->kept += foil_solo_is_kept(foil_solo_song(i)->id);
    hold();
    out->any = keep.songs > 0;
    let();
    pthread_mutex_lock(&all.lock);
    out->busy = all.wanted;
    pthread_mutex_unlock(&all.lock);
    out->roomy = is_roomy();
}

#endif
