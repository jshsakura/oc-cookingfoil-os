#include "radio_find.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "engine.h"
#include "guard.h"
#include "hub.h"
#include "hub_json.h"
#include "port.h"
#include "port_net.h"

/* Anybody's list of stations. It asks those who use it to say who they are. */
#define LIST "https://all.api.radio-browser.info/json/stations/search"
#define LIST_ASKS "&hidebroken=true&order=clickcount&reverse=true&limit=40"
static const char *const WHO[] = {"User-Agent: CookingFoilOS", NULL};
/* A station may be heard over a line that anybody can listen to, as long as it is out in the world. */
#define FROM_THE_WORLD "http://all.api.radio-browser.info/"

#ifndef FIND_PAUSE_MS
#define FIND_PAUSE_MS 1500
#endif
enum {
    WAIT_MS = 12000,
    TRIES = 3,   /* the network may only just be waking */
    TYPED = 60,  /* bytes of what was typed */
    ASK = 256,
};

/* One forbids in its terms that another program plays it (somafm); the other refuses whoever found it here. */
static const char *const REFUSING[] = {"somafm.com", "radioho.st"};
/* An address with one of these has a pass in it that is good for a short while only. */
static const char *const PASSES[] = {"policy", "signature", "token", "_lsu_sa_", "zt"};

static const struct {
    const char *name, *ask;
} PICKS[FOIL_FIND_PICKS] = {
    {"Korea", "countrycode=KR"}, {"Lofi", "tag=lofi"}, {"Jazz", "tag=jazz"}, {"Classical", "tag=classical"}, {"Ambient", "tag=ambient"},
};

const char *foil_radio_find_pick_name(int pick) { return pick >= 0 && pick < FOIL_FIND_PICKS ? PICKS[pick].name : NULL; }

/* ------------------------------------------------------------------ which of them can be played */

static bool is_refusing(const char *url)
{
    const char *host = strstr(url, "://");
    if (!host) return true;
    host += 3;
    const size_t size = strcspn(host, "/?#:");
    for (size_t i = 0; i < sizeof REFUSING / sizeof *REFUSING; i++) {
        const size_t n = strlen(REFUSING[i]);
        if (size < n || strncasecmp(host + size - n, REFUSING[i], n)) continue;
        if (size == n || host[size - n - 1] == '.') return true;
    }
    return false;
}

static bool has_pass(const char *url)
{
    const char *at = strchr(url, '?');
    while (at && *at && *at != '#') {
        at++;
        const size_t name = strcspn(at, "=&#");
        for (size_t i = 0; i < sizeof PASSES / sizeof *PASSES; i++)
            if (strlen(PASSES[i]) == name && !strncasecmp(at, PASSES[i], name)) return true;
        at += strcspn(at, "&#");
    }
    return false;
}

static bool is_playable(const char *url)
{
    return foil_guard_url(url) && foil_guard_goes_on(FROM_THE_WORLD, url) && !is_refusing(url) && !has_pass(url);
}

/* MP3 and AAC-LC are unpacked here: core/stream.h. "AAC+" is another one. */
static bool is_heard(const char *codec) { return !strcasecmp(codec, "MP3") || !strcasecmp(codec, "AAC"); }

/* Without what stands before and behind it, and without signs that are no letters; cut between two letters. */
static void name_of(const char *raw, char out[64])
{
    while (*raw && (unsigned char) *raw <= ' ') raw++;
    size_t n = 0;
    for (; *raw && n < 63; raw++) out[n++] = (unsigned char) *raw < ' ' ? ' ' : *raw;
    if (*raw) while (n && ((unsigned char) out[n] & 0xc0) == 0x80) n--; /* out[n] is the byte that did not fit */
    while (n && out[n - 1] == ' ') n--;
    out[n] = 0;
}

static bool is_number(const char *id)
{
    if (strlen(id) != 36) return false;
    for (int i = 0; i < 36; i++) {
        const bool dash = i == 8 || i == 13 || i == 18 || i == 23;
        if (dash ? id[i] != '-' : !isxdigit((unsigned char) id[i])) return false;
    }
    return true;
}

/* The station that stands in r->one, when it is one for us. */
static void take(foil_find_read_t *r)
{
    if (r->count >= r->most) return;
    foil_found_t *s = &r->out[r->count];
    memset(s, 0, sizeof *s);
    char raw[200];
    foil_json_string(foil_json_member(r->one, "name"), raw, sizeof raw);
    name_of(raw, s->name);
    foil_json_string(foil_json_member(r->one, "codec"), raw, sizeof raw);
    if (!s->name[0] || !is_heard(raw)) return;
    const char *broken = foil_json_member(r->one, "lastcheckok");
    if (broken && !foil_json_number(broken)) return;
    const char *url = foil_json_member(r->one, "url_resolved");
    if (!url || foil_json_size(url) <= 2) url = foil_json_member(r->one, "url");
    if (!url || foil_json_size(url) > sizeof s->url || !foil_json_string(url, s->url, sizeof s->url) || !is_playable(s->url)) return;
    for (int i = 0; i < r->count; i++) if (!strcmp(r->out[i].url, s->url)) return;
    s->hls = foil_json_number(foil_json_member(r->one, "hls")) == 1;
    foil_json_string(foil_json_member(r->one, "countrycode"), raw, sizeof raw);
    if (strlen(raw) == 2 && isupper((unsigned char) raw[0]) && isupper((unsigned char) raw[1])) memcpy(s->country, raw, 3);
    foil_json_string(foil_json_member(r->one, "stationuuid"), raw, sizeof raw);
    if (is_number(raw)) memcpy(s->id, raw, 37);
    r->count++;
}

void foil_find_read_begin(foil_find_read_t *r, foil_found_t *out, int most, int count)
{
    r->out = out, r->most = most, r->count = count;
    r->depth = 0, r->size = 0;
    r->text = r->escape = r->bad = r->ended = r->long_one = false;
}

/* The answer is a list of things in braces. One at a time is kept, so its length does not matter; a station that is
 * longer than the room for one is passed over. */
bool foil_find_read(foil_find_read_t *r, const uint8_t *data, size_t size)
{
    for (size_t i = 0; i < size && !r->bad && !r->ended; i++) {
        const char c = (char) data[i];
        if (!r->depth) {
            if (c == '[') r->depth = 1;
            else if (!isspace((unsigned char) c)) r->bad = true;
            continue;
        }
        if (r->depth == 1 && !r->text && (c == '{' || c == '[')) r->size = 0, r->long_one = c == '[';
        if (r->depth >= 2 || (r->depth == 1 && c == '{')) {
            if (r->size < sizeof r->one - 1) r->one[r->size++] = c;
            else r->long_one = true;
        }
        if (r->text) {
            if (r->escape) r->escape = false;
            else if (c == '\\') r->escape = true;
            else if (c == '"') r->text = false;
        } else if (c == '"') r->text = true;
        else if (c == '{' || c == '[') r->depth++;
        else if (c == '}' || c == ']') {
            if (!--r->depth) r->ended = true;
            else if (r->depth == 1 && !r->long_one) r->one[r->size] = 0, take(r);
        }
    }
    return !r->bad;
}

static int rank(const foil_found_t *all, int count, int at)
{
    if (!strcmp(all[at].country, "KR")) return -1000;
    if (!all[at].country[0]) return 1000;
    int many = 0;
    for (int i = 0; i < count; i++) many += !strcmp(all[i].country, all[at].country);
    return -many;
}

void foil_find_group(foil_found_t *all, int count)
{
    enum { MOST = 64 };
    if (count > MOST) count = MOST;
    int key[MOST];
    /* Of two countries with as many, the one that came first; within one, as they came. */
    for (int i = 0; i < count; i++) {
        int first = i;
        for (int k = i - 1; k >= 0; k--) if (!strcmp(all[k].country, all[i].country)) first = k;
        key[i] = rank(all, count, i) * MOST + first;
    }
    for (int i = 1; i < count; i++) {
        const foil_found_t one = all[i];
        const int its = key[i];
        int k = i;
        for (; k > 0 && key[k - 1] > its; k--) all[k] = all[k - 1], key[k] = key[k - 1];
        all[k] = one, key[k] = its;
    }
}

/* ------------------------------------------------------------------ asking */

static struct {
    pthread_mutex_t lock;
    pthread_cond_t moved;
    bool up, loaded;
    int epoch, answered; /* the wish that is the newest, and the one that has its answer */
    char ask[2][ASK];
    int asks;
    foil_find_state_t state;
    foil_found_t *found; /* FOIL_FIND_MOST of them, then as many the thread fills */
    int count;
    foil_found_t star[FOIL_FIND_STARS];
    int stars;
    foil_found_t past[FOIL_FIND_PASTS]; /* those that were listened to, the last one first */
    int pasts;
    bool top;      /* what is asked is the first kind, which is kept in a file */
    long top_day;  /* the day it was last answered, 0 for not since the device started */
    int blocked; /* one after the other */
} f = {.lock = PTHREAD_MUTEX_INITIALIZER, .moved = PTHREAD_COND_INITIALIZER};

static void hold(void) { pthread_mutex_lock(&f.lock); }
static void let(void) { pthread_mutex_unlock(&f.lock); }

/* What is kept, a file for each: those with a star, those that were listened to, and the first kind as it was last. */
#define STARS_FILE "radio_found"
#define PASTS_FILE "radio_heard"
#define TOP_FILE "radio_top"
static int read_list(const char *name, foil_found_t *out, int most);
static bool write_list(const char *name, const foil_found_t *list, int count);
static long today(void) { return (long) (time(NULL) / 86400) + 1; }

typedef struct {
    int epoch;
    foil_find_read_t read;
} job_t;

static bool gone(void *ctx)
{
    const job_t *j = ctx;
    hold();
    const bool is = j->epoch != f.epoch;
    let();
    return is;
}

static bool on_answer(void *ctx, const uint8_t *data, size_t size)
{
    job_t *j = ctx;
    return foil_find_read(&j->read, data, size);
}

/* True when the list answered, also with a part of it that has whole stations. */
static bool ask(job_t *j, const char *what)
{
    char url[sizeof LIST + ASK + sizeof LIST_ASKS];
    snprintf(url, sizeof url, LIST "?%.*s" LIST_ASKS, ASK - 1, what);
    const int had = j->read.count;
    foil_find_read_begin(&j->read, j->read.out, j->read.most, had);
    const port_http_request_t request = {.method = "GET", .url = url, .headers = WHO, .wait_ms = WAIT_MS, .sink = on_answer, .stop = gone, .ctx = j};
    port_http_response_t response = {0};
    const bool whole = port_http(&request, &response) && response.status == 200 && (j->read.depth || j->read.ended);
    return !j->read.bad && (whole || j->read.count > had);
}

static void *work(void *unused)
{
    (void) unused;
    static job_t j;
    for (;;) {
        hold();
        while (f.answered == f.epoch) pthread_cond_wait(&f.moved, &f.lock);
        j.epoch = f.epoch;
        char asks[2][ASK];
        const int count = f.asks;
        memcpy(asks, f.ask, sizeof asks);
        foil_found_t *fresh = f.found + FOIL_FIND_MOST;
        const bool top = f.top;
        let();
        int answers = 0;
        for (int try = 0; try < TRIES && !answers && !gone(&j); try++) {
            if (try) for (int ms = 0; ms < FIND_PAUSE_MS && !gone(&j); ms += 50) usleep(50000);
            foil_net_use();
            j.read.out = fresh, j.read.most = FOIL_FIND_MOST, j.read.count = 0;
            for (int i = 0; i < count && !gone(&j); i++) answers += ask(&j, asks[i]);
        }
        foil_find_group(fresh, j.read.count);
        /* The first kind is there at once the next time, also without the list. */
        if (top && j.read.count && !gone(&j)) write_list(TOP_FILE, fresh, j.read.count);
        hold();
        if (j.epoch == f.epoch) {
            f.answered = j.epoch;
            /* What was kept of it stays on the glass when the list does not answer. */
            if (!(top && !answers && f.count)) {
                f.count = j.read.count;
                memcpy(f.found, fresh, sizeof *fresh * (size_t) f.count);
            }
            f.state = f.count ? FOIL_FIND_DONE : answers ? FOIL_FIND_NONE : FOIL_FIND_FAILED;
            if (top && answers) f.top_day = today();
        }
        let();
    }
    return NULL;
}

/* Under the lock. The first kind is shown as it was kept, and asked for anew once a day. */
static void begin(bool top)
{
    if (!f.found) f.found = foil_big_alloc(sizeof *f.found * FOIL_FIND_MOST * 2);
    if (f.found && !f.up) f.up = port_net_spawn(work);
    f.epoch++;
    f.top = top;
    f.count = top && f.found ? read_list(TOP_FILE, f.found, FOIL_FIND_MOST) : 0;
    const bool asks = f.up && !(f.count && f.top_day == today());
    f.state = f.count ? FOIL_FIND_DONE : asks ? FOIL_FIND_ASKING : FOIL_FIND_FAILED;
    if (!asks) f.answered = f.epoch;
    pthread_cond_broadcast(&f.moved);
}

void foil_radio_find_pick(int pick)
{
    if (pick < 0 || pick >= FOIL_FIND_PICKS) pick = 0;
    hold();
    snprintf(f.ask[0], ASK, "%s", PICKS[pick].ask);
    f.asks = 1;
    begin(pick == 0);
    let();
}

/* As it may stand in an address. */
static void written(const char *name, const char *typed, size_t size, bool small, char out[ASK])
{
    size_t n = (size_t) snprintf(out, ASK, "%s=", name);
    for (size_t i = 0; i < size && n < ASK - 4; i++) {
        const unsigned char c = (unsigned char) typed[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') out[n++] = (char) (small ? tolower(c) : c);
        else n += (size_t) snprintf(out + n, 4, "%%%02X", c);
    }
    out[n] = 0;
}

void foil_radio_find_text(const char *typed)
{
    typed = typed ? typed : "";
    while (*typed && (unsigned char) *typed <= ' ') typed++;
    size_t size = strlen(typed);
    if (size > TYPED) for (size = TYPED; size && ((unsigned char) typed[size] & 0xc0) == 0x80;) size--;
    while (size && (unsigned char) typed[size - 1] <= ' ') size--;
    if (!size) {
        foil_radio_find_pick(0);
        return;
    }
    hold();
    written("name", typed, size, false, f.ask[0]);
    written("tag", typed, size, true, f.ask[1]);
    f.asks = 2;
    begin(false);
    let();
}

foil_find_state_t foil_radio_find_state(void)
{
    hold();
    const foil_find_state_t state = f.state;
    let();
    return state;
}

int foil_radio_find_count(void)
{
    hold();
    const int count = f.count;
    let();
    return count;
}

bool foil_radio_find_at(int index, foil_found_t *out)
{
    hold();
    const bool is = index >= 0 && index < f.count;
    if (is) *out = f.found[index];
    let();
    return is;
}

/* ------------------------------------------------------------------ what is kept */

static const char HEAD[] = "found 1\n";
enum { LINE = sizeof(foil_found_t) + 8 };

/* Stations out of a file of the device, a line for each. One that is not whole, or names what cannot be played any
 * more, is left out. */
static int read_list(const char *name, foil_found_t *out, int most)
{
    char path[200];
    snprintf(path, sizeof path, "%s/%s", port_data_dir(), name);
    size_t size = 0;
    char *text = (char *) foil_read_file(path, (size_t) most * LINE + sizeof HEAD, &size);
    if (!text) return 0;
    int count = 0;
    if (size >= sizeof HEAD - 1 && !memcmp(text, HEAD, sizeof HEAD - 1)) {
        const char *at = text + sizeof HEAD - 1, *end = text + size;
        while (at < end && count < most) {
            const char *stop = memchr(at, '\n', (size_t) (end - at));
            if (!stop) break;
            char line[LINE], *part[5];
            const size_t n = (size_t) (stop - at);
            if (n < sizeof line) {
                memcpy(line, at, n);
                line[n] = 0;
                int parts = 0;
                for (char *p = line; p && parts < 5; parts++) {
                    part[parts] = p;
                    p = parts < 4 ? strchr(p, '\t') : NULL;
                    if (p) *p++ = 0;
                }
                foil_found_t *s = &out[count];
                memset(s, 0, sizeof *s);
                if (parts == 5 && strlen(part[3]) < sizeof s->url && is_playable(part[3]) && part[4][0]) {
                    if (is_number(part[0])) memcpy(s->id, part[0], 37);
                    if (strlen(part[1]) == 2) memcpy(s->country, part[1], 3);
                    s->hls = part[2][0] == '1';
                    strcpy(s->url, part[3]);
                    name_of(part[4], s->name);
                    count++;
                }
            }
            at = stop + 1;
        }
    }
    foil_big_free(text);
    return count;
}

static bool write_list(const char *name, const foil_found_t *list, int count)
{
    const size_t room = (size_t) (count ? count : 1) * LINE + sizeof HEAD;
    char *text = foil_big_alloc(room);
    if (!text) return false;
    size_t n = (size_t) snprintf(text, room, "%s", HEAD);
    for (int i = 0; i < count; i++) {
        const foil_found_t *s = &list[i];
        n += (size_t) snprintf(text + n, room - n, "%s\t%s\t%d\t%s\t%s\n", s->id[0] ? s->id : "-", s->country[0] ? s->country : "-", s->hls, s->url, s->name);
    }
    char path[200];
    snprintf(path, sizeof path, "%s/%s", port_data_dir(), name);
    const bool good = foil_write_file(path, text, n);
    foil_big_free(text);
    return good;
}

/* Under the lock. Once. */
static void load(void)
{
    if (f.loaded) return;
    f.loaded = true;
    f.stars = read_list(STARS_FILE, f.star, FOIL_FIND_STARS);
    f.pasts = read_list(PASTS_FILE, f.past, FOIL_FIND_PASTS);
}

/* Under the lock. */
static bool save(void) { return write_list(STARS_FILE, f.star, f.stars); }

/* Under the lock. */
static int star_of(const foil_found_t *station)
{
    load();
    for (int i = 0; i < f.stars; i++) if (!strcmp(f.star[i].url, station->url)) return i;
    return -1;
}

int foil_radio_find_stars(void)
{
    hold();
    load();
    const int count = f.stars;
    let();
    return count;
}

bool foil_radio_find_star_at(int index, foil_found_t *out)
{
    hold();
    load();
    const bool is = index >= 0 && index < f.stars;
    if (is) *out = f.star[index];
    let();
    return is;
}

bool foil_radio_find_starred(const foil_found_t *station)
{
    hold();
    const bool is = star_of(station) >= 0;
    let();
    return is;
}

bool foil_radio_find_star(const foil_found_t *station)
{
    hold();
    const int at = star_of(station);
    bool done = true;
    if (at >= 0) {
        memmove(&f.star[at], &f.star[at + 1], sizeof *f.star * (size_t) (f.stars - at - 1));
        f.stars--;
    } else if (f.stars < FOIL_FIND_STARS && station->name[0] && is_playable(station->url)) {
        f.star[f.stars] = *station;
        /* The file has a line for each: nothing in a name may end one. */
        name_of(station->name, f.star[f.stars].name);
        f.stars++;
    } else done = false;
    if (done) save();
    let();
    return done;
}

/* ------------------------------------------------------------------ one that cannot be had */

enum { BLOCKED_MOST = 4 };

bool foil_radio_find_blocked(const char *url, bool starred, foil_found_t *next)
{
    hold();
    load();
    const foil_found_t *list = starred ? f.star : f.found;
    const int count = starred ? f.stars : f.count;
    int at = -1;
    for (int i = 0; i < count && at < 0; i++) if (!strcmp(list[i].url, url)) at = i;
    const bool goes = at >= 0 && count > 1 && ++f.blocked < BLOCKED_MOST;
    if (goes) *next = list[(at + 1) % count];
    else f.blocked = 0;
    let();
    return goes;
}

void foil_radio_find_heard(void)
{
    hold();
    f.blocked = 0;
    let();
}

/* ------------------------------------------------------------------ those that were listened to */

int foil_radio_find_pasts(void)
{
    hold();
    load();
    const int count = f.pasts;
    let();
    return count;
}

bool foil_radio_find_past_at(int index, foil_found_t *out)
{
    hold();
    load();
    const bool is = index >= 0 && index < f.pasts;
    if (is) *out = f.past[index];
    let();
    return is;
}

void foil_radio_find_listened(const foil_found_t *station)
{
    if (!station->name[0] || !is_playable(station->url)) return;
    hold();
    load();
    int at = 0;
    while (at < f.pasts && strcmp(f.past[at].url, station->url)) at++;
    if (at || !f.pasts) {
        /* It comes to the front; the one that was listened to longest ago makes room. */
        if (at == FOIL_FIND_PASTS) at--;
        else if (at == f.pasts) f.pasts++;
        memmove(&f.past[1], &f.past[0], sizeof *f.past * (size_t) at);
        f.past[0] = *station;
        name_of(station->name, f.past[0].name);
        write_list(PASTS_FILE, f.past, f.pasts);
    }
    let();
}

/* ------------------------------------------------------------------ an address somebody knows */

bool foil_radio_find_address(const char *typed, foil_found_t *out)
{
    memset(out, 0, sizeof *out);
    typed = typed ? typed : "";
    while (*typed && (unsigned char) *typed <= ' ') typed++;
    size_t size = strlen(typed);
    while (size && (unsigned char) typed[size - 1] <= ' ') size--;
    /* Without saying how, it is meant the safe way. */
    const char *how = strstr(typed, "://") ? "" : "https://";
    if (!size || strlen(how) + size >= sizeof out->url) return false;
    snprintf(out->url, sizeof out->url, "%s%.*s", how, (int) size, typed);
    if (!is_playable(out->url)) return false;
    /* It is called as the place it comes from. */
    const char *host = strstr(out->url, "://") + 3;
    snprintf(out->name, sizeof out->name, "%.*s", (int) strcspn(host, "/?#:"), host);
    const char *end = out->url + strcspn(out->url, "?#");
    out->hls = end - out->url > 5 && !strncasecmp(end - 5, ".m3u8", 5);
    return out->name[0] != 0;
}
