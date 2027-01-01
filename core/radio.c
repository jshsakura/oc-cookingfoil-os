#include "radio.h"
#include "slow.h"
#include "radio_find.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app.h"
#include "chime.h"
#include "engine.h"
#include "foil_app.h"
#include "guard.h"
#include "hub.h"
#include "music.h"
#include "music_thread.h"
#include "port.h"
#include "port_net.h"
#include "stream.h"

/* How the address of the sound is found: it is the one below; it is all that the answer there says; the answer is KBS's. */
typedef enum { PLAIN, TOLD, KBS } way_t;
typedef struct {
    foil_station_t is;
    way_t way;
    const char *url;
} known_t;

#define KBS_AT "https://cfpwwwapi.kbs.co.kr/api/v1/landing/live/channel_code/"
#define MBC_AT "https://sminiplay.imbc.com/aacplay.ashx?agent=webapp&channel="
#define SBS_AT "https://apis.sbs.co.kr/play-api/1.0/livestream/"
#define SBS_AS "?protocol=hls&ssl=Y"
#define CBS_AT "https://m-aac.cbs.co.kr/mweb_"
#define EBS_AT "https://ebsonair.ebs.co.kr/"
static const known_t KNOWN[] = {
    {{"kbs1", "KBS", "KBS Radio 1", 973}, KBS, KBS_AT "21"},
    {{"kbs2", "KBS", "KBS Radio 2", 1061}, KBS, KBS_AT "22"},
    {{"kbs3", "KBS", "KBS Radio 3", 1049}, KBS, KBS_AT "23"},
    {{"kbs1fm", "KBS", "KBS Classic FM", 931}, KBS, KBS_AT "24"},
    {{"kbs2fm", "KBS", "KBS Cool FM", 891}, KBS, KBS_AT "25"},
    {{"kbshan", "KBS", "KBS Hanminjok", 0}, KBS, KBS_AT "26"},
    {{"mbcfm", "MBC", "MBC Standard FM", 959}, TOLD, MBC_AT "sfm"},
    {{"mbc4u", "MBC", "MBC FM4U", 919}, TOLD, MBC_AT "mfm"},
    {{"mbcmusic", "MBC", "MBC All That Music", 0}, TOLD, MBC_AT "chm"},
    {{"sbslove", "SBS", "SBS Love FM", 1035}, TOLD, SBS_AT "lovepc/lovefm" SBS_AS},
    {{"sbspower", "SBS", "SBS Power FM", 1077}, TOLD, SBS_AT "powerpc/powerfm" SBS_AS},
    {{"sbsgorilla", "SBS", "SBS GorilladioM", 0}, TOLD, SBS_AT "sbsdmbpc/sbsdmb" SBS_AS},
    {{"cbsfm", "CBS", "CBS Standard FM", 981}, PLAIN, CBS_AT "cbs981/_definst_/cbs981.stream/playlist.m3u8"},
    {{"cbsmusic", "CBS", "CBS Music FM", 939}, PLAIN, CBS_AT "cbs939/_definst_/cbs939.stream/playlist.m3u8"},
    {{"cbsjoy", "CBS", "CBS JOY4U", 0}, PLAIN, CBS_AT "cbscmc/_definst_/cbscmc.stream/playlist.m3u8"},
    {{"ebsfm", "EBS", "EBS FM", 1045}, PLAIN, EBS_AT "fmradiofamilypc/familypc1m/playlist.m3u8"},
    {{"ebsbandi", "EBS", "EBS Bandi", 0}, PLAIN, EBS_AT "cloud1/iradio/playlist.m3u8"},
};
enum { COUNT = sizeof KNOWN / sizeof *KNOWN };
_Static_assert(COUNT <= 32, "a bit for each");

enum {
    BLOCK = 256,         /* frames at once: eight milliseconds */
    ANSWER = 16 * 1024,
    URL = 1536,          /* as long as core/stream.c takes one */
    TRIES = 3,           /* one after the other without a sound */
    HEARD = 32000 * 10,  /* frames after which one that broke off is simply asked for again */
    LOOK_MS = 100,
    KEEP_NET_US = 5000000,
    GIVE_UP_US = 40000000, /* without a sound of it */
    AIR_MS = 15000,      /* for the Wi-Fi to come up */
    ROOM = 2 << 20,      /* with less than this left the player gives back what it holds */
    HISS_US = 4000000,   /* so long an empty place is heard while a station is on its way */
};

static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up, loaded, known;
    bool unsaved;  /* the thread that brings the stations writes it down: the flash takes up to a second */
    int at;
    uint32_t stars;
    bool want, heard, failed;
    int epoch;     /* goes up with every wish */
    int64_t since; /* when that was */
    bool busy;     /* the stream is ours */
    bool open;     /* so is the speaker */
    int on;        /* the epoch whose station the stream brings, or -1 */
    int frames;    /* heard of it */
    int off;       /* how far beside it the needle is, 0 to 100 */
    bool knock;
    int level;
} r = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER, .on = -1};

static void hold(void) { pthread_mutex_lock(&r.lock); }
static void let(void) { pthread_mutex_unlock(&r.lock); }

/* The one that was found elsewhere. Changed by the interface's thread, under the lock. */
static FOIL_FAR struct {
    char name[96], maker[8], url[URL];
} guest;
static const foil_station_t GUEST = {"found", guest.maker, guest.name, 0};

int foil_station_count(void) { return COUNT + (guest.url[0] != 0); }
const foil_station_t *foil_station(int index)
{
    if (index == COUNT && guest.url[0]) return &GUEST;
    return index >= 0 && index < COUNT ? &KNOWN[index].is : NULL;
}

/* ------------------------------------------------------------------ where the sound is */

typedef struct {
    int epoch;
    known_t to;
    size_t size;
    char text[ANSWER];
    char url[URL];
} job_t;

static bool gone(void *ctx)
{
    const job_t *j = ctx;
    hold();
    const bool is = j->epoch != r.epoch || !r.want;
    let();
    return is;
}

static bool on_answer(void *ctx, const uint8_t *data, size_t size)
{
    job_t *j = ctx;
    if (j->size + size >= sizeof j->text) return false;
    memcpy(j->text + j->size, data, size);
    j->size += size;
    j->text[j->size] = 0;
    return true;
}

/* A string of JSON that begins behind its quote, into `out`. An address has no letters that are written otherwise. */
static bool unquote(const char *from, char out[URL])
{
    size_t n = 0;
    while (*from && *from != '"' && n < URL - 1) {
        if (from[0] == '\\' && from[1] == '/') from++;
        if (!strncmp(from, "\\u0026", 6)) out[n++] = '&', from += 6;
        else if (*from == '\\') return false;
        else out[n++] = *from++;
    }
    out[n] = 0;
    return *from == '"' && n;
}

static void rest(job_t *j, int ms)
{
    for (const int64_t until = port_us() + ms * 1000LL; port_us() < until && !gone(j);) {
        const struct timespec nap = {.tv_nsec = 20000000};
        nanosleep(&nap, NULL);
    }
}

/* The wish was not fulfilled for so long that it will not be. */
static bool in_vain(const job_t *j)
{
    hold();
    const bool is = j->epoch == r.epoch && !r.frames && port_us() - r.since > GIVE_UP_US;
    let();
    return is;
}

/* The Wi-Fi sleeps while songs of the device play: whoever asks at once has no answer. */
static void wake_net(job_t *j)
{
    for (const int64_t until = port_us() + AIR_MS * 1000LL; port_us() < until && !gone(j);) {
        foil_net_use();
        const foil_wifi_state_t is = foil_wifi_state();
        if (is == FOIL_WIFI_UP || is == FOIL_WIFI_OFF || is == FOIL_WIFI_NONE) return;
        rest(j, LOOK_MS);
    }
}

/* Into j->url. An address that a station hands out may be good for some minutes only, so it is asked for each time. */
static bool find(job_t *j)
{
    const known_t *k = &j->to;
    if (k->way == PLAIN) {
        if (k->url) snprintf(j->url, sizeof j->url, "%s", k->url);
        return true;
    }
    j->size = 0;
    j->text[0] = 0;
    const port_http_request_t request = {.method = "GET", .url = k->url, .sink = on_answer, .stop = gone, .ctx = j};
    port_http_response_t response = {0};
    if (!port_http(&request, &response) || response.status != 200) return false;
    if (k->way == KBS) {
        const char *at = strstr(j->text, "\"service_url\"");
        if (at) at = strchr(at + 13, '"');
        if (!at || !unquote(at + 1, j->url)) return false;
    } else {
        const char *from = j->text + strspn(j->text, " \r\n\t");
        const size_t size = strcspn(from, " \r\n\t");
        if (!size || size >= sizeof j->url) return false;
        memcpy(j->url, from, size);
        j->url[size] = 0;
    }
    return foil_guard_url(j->url) && foil_guard_goes_on(k->url, j->url);
}

static void save(void);
/* Until it breaks off or something else is wished for. */
static void stay(const job_t *j)
{
    int64_t net_at = 0;
    for (;;) {
        if (port_us() > net_at) foil_net_use(), net_at = port_us() + KEEP_NET_US; /* the glass may be dark for hours */
        const int state = foil_stream_state();
        if (state != FOIL_STREAM_WAITS && state != FOIL_STREAM_PLAYS) return;
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += LOOK_MS * 1000000L;
        if (until.tv_nsec >= 1000000000L) until.tv_sec++, until.tv_nsec -= 1000000000L;
        hold();
        if (j->epoch == r.epoch && r.want) pthread_cond_timedwait(&r.moved, &r.lock, &until);
        const bool goes = j->epoch == r.epoch && r.want, writes = goes && r.unsaved && r.heard;
        let();
        if (!goes || in_vain(j)) return;
        if (writes) save(); /* once it is heard, so as not to keep anyone waiting for it */
    }
}

static void play(job_t *j)
{
    for (int tries = 0; tries < TRIES && !gone(j) && !in_vain(j); tries++) {
        if (tries) rest(j, 1000 * tries);
        wake_net(j);
        const bool found = find(j);
        hold();
        const bool goes = found && r.want && r.epoch == j->epoch;
        if (goes) r.busy = true, r.frames = 0;
        let();
        if (!goes) continue;
        if (foil_stream_start(j->url, NULL)) {
            hold();
            r.on = j->epoch;
            let();
            stay(j);
        }
        hold();
        r.on = -1;
        r.heard = false;
        const bool was_heard = r.frames >= HEARD;
        let();
        foil_stream_stop();
        hold();
        r.busy = false;
        pthread_cond_broadcast(&r.moved);
        let();
        if (was_heard) tries = 0;
    }
}

static void *work(void *unused)
{
    (void) unused;
    for (;;) {
        hold();
        while (!r.want && !r.unsaved) pthread_cond_wait(&r.moved, &r.lock);
        if (!r.want) {
            let();
            save();
            continue;
        }
        const int at = r.at, epoch = r.epoch;
        let();
        job_t *j = foil_big_alloc(sizeof *j);
        if (j) {
            hold();
            j->epoch = epoch;
            if (at < COUNT) j->to = KNOWN[at];
            else memcpy(j->url, guest.url, sizeof j->url);
            let();
            play(j);
            memset(j, 0, sizeof *j); /* it holds an address with a token */
        }
        foil_big_free(j);
        hold();
        if (r.epoch == epoch && r.want) r.want = false, r.failed = true;
        let();
    }
    return NULL;
}

/* ------------------------------------------------------------------ to the speaker */

static int loudness(const int16_t *block)
{
    int most = 0;
    for (int i = 0; i < BLOCK * 2; i += 4) most = abs(block[i]) > most ? abs(block[i]) : most;
    return most * 100 / 32768;
}

/* An empty place on the dial: noise without its sharpest part, and `much` of it instead of the station. */
typedef struct {
    uint32_t seed;
    float air, last, knock;
} air_t;
static void hiss(air_t *a, float to, bool knock, int16_t *block)
{
    if (knock) a->knock = 5000;
    for (int i = 0; i < BLOCK; i++) {
        a->air += (to - a->air) * .0008f; /* a seventh of a second or so */
        a->seed = a->seed * 1664525 + 1013904223;
        a->last += ((float) (int16_t) (a->seed >> 16) * .16f - a->last) * .45f;
        a->knock *= .985f;
        const float more = a->last * a->air + (i & 8 ? a->knock : -a->knock);
        for (int side = 0; side < 2; side++) {
            const float v = (float) block[i * 2 + side] * (1 - a->air) + more;
            block[i * 2 + side] = (int16_t) (v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
}

static void give_back(bool failed)
{
    foil_speaker_close();
    hold();
    r.open = false;
    r.level = 0;
    if (failed) r.want = false, r.failed = true, r.epoch++;
    pthread_cond_broadcast(&r.moved);
    let();
}

/* Brings the station to the speaker, and what is heard where there is none. */
static void *sound(void *unused)
{
    (void) unused;
    static int16_t block[BLOCK * 2];
    air_t air = {.seed = 1};
    for (;;) {
        hold();
        while (!r.want && !r.open) {
            air.air = 0;
            pthread_cond_wait(&r.moved, &r.lock);
        }
        const bool want = r.want, open = r.open, on = r.on >= 0 && r.on == r.epoch, knock = r.knock;
        const int off = r.off;
        const bool is_new = port_us() - r.since < HISS_US;
        r.knock = false;
        let();
        if (!want) {
            give_back(false);
            continue;
        }
        memset(block, 0, sizeof block);
        if (on) foil_stream_mix(block, BLOCK);
        const bool plays = on && foil_stream_state() == FOIL_STREAM_PLAYS;
        const float to = off ? (float) off / 100 : plays || !is_new ? 0 : .35f;
        if (!open) {
            if (!plays && to < .01f) {
                const struct timespec nap = {.tv_nsec = 8000000};
                nanosleep(&nap, NULL);
                continue;
            }
            hold();
            const bool goes = r.open = r.want; /* from here on whoever wants it waits for us */
            let();
            if (!goes) continue;
            if (!foil_speaker_open()) {
                hold();
                r.open = r.want = false, r.failed = true, r.epoch++;
                pthread_cond_broadcast(&r.moved);
                let();
                continue;
            }
            foil_slow_voice("radio");
        }
        hiss(&air, to, knock, block);
        hold();
        if (on) r.heard = plays;
        if (plays && r.frames < HEARD) r.frames += BLOCK;
        /* It falls slowly, so that the eye can follow. */
        const int level = loudness(block);
        r.level = level > r.level ? level : r.level - (r.level + 15) / 16;
        let();
        for (int i = 0; i < BLOCK * 2; i++) block[i] = (int16_t) (block[i] * foil_settings.volume / 100);
        foil_slow_sound(BLOCK);
        port_audio_write(block, BLOCK);
        foil_slow_sounded();
    }
    return NULL;
}

/* ------------------------------------------------------------------ what is kept */

static const char HEAD[] = "radio 1\n";
enum { KEPT = 2304 }; /* the file: the stars, and the address of one that was found */

static void path_of(char path[200]) { snprintf(path, 200, "%s/radio", port_data_dir()); }

static int called(const char *key)
{
    for (int i = 0; i < COUNT; i++) if (!strcmp(KNOWN[i].is.key, key)) return i;
    return -1;
}

/* Under the lock. Once, before anything is asked or changed. */
static void load(void)
{
    if (r.loaded) return;
    r.loaded = true;
    char path[200];
    path_of(path);
    size_t size = 0;
    char *text = (char *) foil_read_file(path, KEPT, &size);
    if (!text) return;
    static FOIL_FAR char lines[KEPT + 1];
    size = size < sizeof lines - 1 ? size : sizeof lines - 1;
    memcpy(lines, text, size);
    lines[size] = 0;
    foil_big_free(text);
    if (strncmp(lines, HEAD, sizeof HEAD - 1)) return;
    r.known = true;
    char *more = NULL;
    bool on_guest = false;
    for (char *line = strtok_r(lines + sizeof HEAD - 1, "\n", &more); line; line = strtok_r(NULL, "\n", &more)) {
        char *key = strchr(line, ' ');
        if (!key) continue;
        *key++ = 0;
        /* The one that was found elsewhere, and whether it was the last one heard. */
        if (!strcmp(line, "found")) { if (strlen(key) < sizeof guest.url && foil_guard_url(key)) snprintf(guest.url, sizeof guest.url, "%s", key); continue; }
        if (!strcmp(line, "found_name")) { snprintf(guest.name, sizeof guest.name, "%s", key); continue; }
        if (!strcmp(line, "found_of")) { snprintf(guest.maker, sizeof guest.maker, "%s", key); continue; }
        if (!strcmp(line, "at") && !strcmp(key, "found")) { on_guest = true; continue; }
        const int at = called(key);
        if (at < 0) continue; /* a station that is no more */
        if (!strcmp(line, "at")) r.at = at;
        else if (!strcmp(line, "star")) r.stars |= 1u << at;
    }
    if (!guest.name[0]) guest.url[0] = 0;
    if (on_guest && guest.url[0]) r.at = COUNT;
}

static void save(void)
{
    char path[200];
    static FOIL_FAR char text[KEPT]; /* from the thread that writes it down, or without one from the interface's */
    hold();
    const int at = r.at;
    const uint32_t stars = r.stars;
    r.known = true;
    r.unsaved = false;
    /* The one that was found is kept with it, so that it is there again, and is the one tuned to when it was the last. */
    const bool has = guest.url[0] && strlen(guest.url) < KEPT - 600 && !strpbrk(guest.name, "\r\n");
    int n = snprintf(text, sizeof text, "%s", HEAD);
    if (has) n += snprintf(text + n, sizeof text - (size_t) n, "found %s\nfound_name %s\nfound_of %s\n", guest.url, guest.name, guest.maker);
    let();
    n += snprintf(text + n, sizeof text - (size_t) n, "at %s\n", at < COUNT ? KNOWN[at].is.key : has ? "found" : KNOWN[0].is.key);
    for (int i = 0; i < COUNT; i++) if (stars >> i & 1) n += snprintf(text + n, sizeof text - (size_t) n, "star %s\n", KNOWN[i].is.key);
    path_of(path);
    foil_write_file(path, text, (size_t) n);
}

/* Under the lock. */
static bool rise(void)
{
    if (!r.up) r.up = port_net_spawn(work) && music_thread(sound, SOUND_SPEAKS);
    return r.up;
}
static void save_soon(void)
{
    hold();
    const bool by_itself = rise();
    r.unsaved = by_itself;
    pthread_cond_broadcast(&r.moved);
    let();
    if (!by_itself) save();
}

/* ------------------------------------------------------------------ from the interface */

/* The one that was found, as the list of those with a star knows it. */
static bool guest_as_found(foil_found_t *out)
{
    memset(out, 0, sizeof *out);
    if (!guest.url[0] || strlen(guest.url) >= sizeof out->url) return false;
    snprintf(out->name, sizeof out->name, "%.63s", guest.name);
    if (strlen(guest.maker) == 2) memcpy(out->country, guest.maker, 3);
    memcpy(out->url, guest.url, strlen(guest.url));
    return true;
}

void foil_radio_now(foil_radio_now_t *out)
{
    hold();
    load();
    *out = (foil_radio_now_t) {.at = r.at, .playing = r.want, .waiting = r.want && !r.heard, .failed = r.failed, .level = r.level, .stars = r.stars};
    let();
    foil_found_t found;
    if (guest_as_found(&found) && foil_radio_find_starred(&found)) out->stars |= 1u << COUNT;
}

bool foil_radio_known(void)
{
    hold();
    load();
    const bool known = r.known;
    let();
    return known;
}

void foil_radio_quiet(void)
{
    hold();
    r.want = r.failed = r.heard = false;
    r.off = 0;
    r.epoch++;
    pthread_cond_broadcast(&r.moved);
    while (r.busy || r.open) pthread_cond_wait(&r.moved, &r.lock);
    let();
}

void foil_radio_play(int index)
{
    if (!foil_station(index)) return;
    hold();
    load();
    const bool goes_on = r.want;
    let();
#ifdef FOIL_MUSIC
    foil_music_comes = foil_radio_quiet;
#endif
    /* From one station to the next the speaker stays ours. A song keeps over a megabyte for the hand on its record. */
    if (!goes_on) foil_big_left() < ROOM ? foil_music_drop() : foil_music_quiet();
    hold();
    const bool other = r.at != index;
    r.at = index;
    r.want = rise();
    r.failed = !r.up;
    r.heard = false;
    r.off = 0;
    r.epoch++;
    r.since = port_us();
    r.known = true;
    pthread_cond_broadcast(&r.moved);
    let();
    if (other) save_soon();
}

bool foil_radio_play_found(const char *name, const char *maker, const char *url)
{
    if (strlen(url) >= sizeof guest.url || !foil_guard_url(url)) return false;
    hold();
    load(); /* or what was kept would come over it */
    snprintf(guest.name, sizeof guest.name, "%s", name);
    snprintf(guest.maker, sizeof guest.maker, "%s", maker);
    snprintf(guest.url, sizeof guest.url, "%s", url);
    const bool again = r.at == COUNT; /* then nothing would be kept: the place is the same, the station another */
    let();
    foil_radio_play(COUNT);
    if (again) save_soon();
    return true;
}

bool foil_radio_found(char *url, size_t size)
{
    hold();
    load();
    const bool has = guest.url[0] && strlen(guest.url) < size;
    if (has) snprintf(url, size, "%s", guest.url);
    let();
    return has;
}

void foil_radio_toggle(void)
{
    foil_radio_now_t now;
    foil_radio_now(&now);
    if (now.playing) foil_radio_quiet();
    else foil_radio_play(now.at);
}

void foil_radio_tune(int index)
{
    if (!foil_station(index)) return;
    foil_radio_now_t now;
    foil_radio_now(&now);
    if (index == now.at) return foil_radio_between(0);
    if (now.playing) return foil_radio_play(index);
    hold();
    r.at = index;
    r.failed = false;
    let();
    save_soon();
}

void foil_radio_step(int by)
{
    foil_radio_now_t now;
    foil_radio_now(&now);
    const bool starred = now.stars >> now.at & 1 && now.stars & ~(1u << now.at);
    const int count = foil_station_count();
    int to = now.at;
    do to = (to + (by < 0 ? count - 1 : 1)) % count;
    while (starred && !(now.stars >> to & 1));
    foil_radio_tune(to);
}

void foil_radio_between(int off)
{
    hold();
    r.off = off < 0 ? 0 : off > 100 ? 100 : off;
    let();
}

void foil_radio_notch(void)
{
    hold();
    const bool ours = r.open;
    r.knock = ours;
    let();
    if (!ours) foil_chime(CHIME_KEY);
}

void foil_radio_star(int index)
{
    foil_found_t found;
    if (index == COUNT && guest_as_found(&found)) foil_radio_find_star(&found);
    if (index < 0 || index >= COUNT) return;
    hold();
    load();
    r.stars ^= 1u << index;
    let();
    save_soon();
}
