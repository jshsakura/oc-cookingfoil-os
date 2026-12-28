/* Fetches the feeds and their pictures, on the network thread of hub.c. The reading is rust/tablet/src/feed.rs. */
#ifdef FOIL_TABLET

#include "feed.h"

#include <strings.h>
#include <time.h>

#include "art.h"
#include "engine.h"
#include "hub_internal.h"

#define EVERY_US 1800000000LL
#define AGAIN_US 60000000LL
#define PICTURE_MAX (400 * 1024)

enum {
    BODY = 768 * 1024,      /* as much of a feed as is read */
    SCRATCH = 256 * 1024,   /* and of one part of a story */
    POOL = FOIL_FEED_STORIES * 10 * 1024,
    HOPS = 5,               /* moved elsewhere, or named by a page */
    WISHES = 8, MISSING = 32, KEY = 24, URL = 300,
};

/* As in feed.rs. */
typedef struct {
    char title[160], link[URL], image[URL];
    int64_t when;
    uint32_t text;
} story_t;
int foil_feed_read(const uint8_t *text, size_t size, story_t *out, size_t most, uint8_t *pool, size_t room, uint8_t *name, uint8_t *scratch, size_t scratch_size);
bool foil_feed_named(const uint8_t *html, size_t size, char *out, size_t room);

typedef struct {
    int count;
    story_t story[FOIL_FEED_STORIES];
    char pool[POOL];
} batch_t;

typedef struct {
    char url[URL], key[KEY];
} wish_t;

/* Shared with the network's thread, under the lock. */
static struct {
    pthread_mutex_t lock;
    foil_feed_t feed[FOIL_FEEDS];
    int64_t due[FOIL_FEEDS];
    batch_t *came[FOIL_FEEDS];
    int count;
    bool read, changed;
    wish_t wish[WISHES];
    int wishes, pictures;
    char flying[KEY]; /* the picture that is being fetched */
    uint32_t missing[MISSING];
    int missing_next;
} at = {.lock = PTHREAD_MUTEX_INITIALIZER};

/* The interface's own. */
static struct {
    foil_feed_t feed[FOIL_FEEDS];
    batch_t *batch[FOIL_FEEDS];
    int count, seen, stories;
    struct { uint8_t feed, story; } order[FOIL_FEEDS * FOIL_FEED_STORIES];
    char key[KEY];
} own;

static void hold(void) { pthread_mutex_lock(&at.lock); }
static void let(void) { pthread_mutex_unlock(&at.lock); }

/* ------------------------------------------------------------------ the network's side */

typedef struct {
    char *text;
    size_t length, room;
    int ends;      /* stories that are whole */
    size_t looked;
    bool enough;
} body_t;

static bool take(void *ctx, const uint8_t *data, size_t size)
{
    body_t *b = ctx;
    if (size > b->room - b->length) size = b->room - b->length, b->enough = true;
    memcpy(b->text + b->length, data, size);
    b->length += size;
    /* The older ones need not come. "</item>" and "</entry>" may arrive in two pieces. */
    for (; b->looked + 8 <= b->length; b->looked++) {
        const char *p = b->text + b->looked;
        if (p[0] == '<' && p[1] == '/' && (!strncasecmp(p + 2, "item>", 5) || !strncasecmp(p + 2, "entry>", 6))) b->ends++;
    }
    if (b->ends >= FOIL_FEED_STORIES) b->enough = true;
    return !b->enough;
}

static bool resting(void *ctx)
{
    (void) ctx;
    lock();
    const bool yes = net.resting || net.rest_wanted;
    unlock();
    return yes;
}

/* One GET. The status; 0 when nobody answered. */
static int get(const char *url, body_t *body, port_http_response_t *answer)
{
    *answer = (port_http_response_t) {0};
    body->length = body->looked = 0, body->ends = 0, body->enough = false;
    const port_http_request_t request = {.method = "GET", .url = url,
        .headers = (const char *const[]) {"Accept: application/rss+xml, application/atom+xml, text/html;q=0.5, */*;q=0.1", "User-Agent: CookingFoil", NULL},
        .sink = take, .stop = resting, .ctx = body};
    const bool whole = port_http(&request, answer);
    return whole || body->enough ? answer->status : 0;
}

/* Where `to` leads, read on the page `from`. False when it is no address or too long. */
static bool lead(const char *from, const char *to, char out[URL])
{
    const char *host = strstr(from, "://");
    int n;
    if (!host) return false;
    const int root = (int) (host + 3 - from + (long) strcspn(host + 3, "/?#"));
    if (!strncasecmp(to, "https://", 8) || !strncasecmp(to, "http://", 7)) n = snprintf(out, URL, "%s", to);
    else if (!strncmp(to, "//", 2)) n = snprintf(out, URL, "%.*s%s", (int) (host + 1 - from), from, to);
    else if (to[0] == '/') n = snprintf(out, URL, "%.*s%s", root, from, to);
    else if (strstr(to, ":")) return false;
    else {
        const char *last = strrchr(host + 3, '/');
        n = snprintf(out, URL, "%.*s/%s", last ? (int) (last - from) : root, from, to);
    }
    return n > 0 && n < URL && !strpbrk(out, " \"<>\r\n\t");
}

/* Follows it to the feed. What it is after that; `url` becomes where it was found. */
static foil_feed_state_t follow(char url[URL], char name[64], batch_t *out)
{
    body_t body = {.text = foil_big_alloc(BODY), .room = BODY};
    uint8_t *scratch = foil_big_alloc(SCRATCH);
    foil_feed_state_t state = FOIL_FEED_AWAY;
    bool named = false;
    for (int hop = 0; body.text && scratch && hop < HOPS; hop++) {
        port_http_response_t answer;
        char next[URL], there[URL];
        const int status = get(url, &body, &answer);
        if (status >= 301 && status <= 308 && lead(url, answer.location, next)) {
            memcpy(url, next, URL);
            continue;
        }
        if (status != 200) {
            if (status >= 400 && status < 500 && status != 429) state = FOIL_FEED_NOT_ONE;
            break;
        }
        out->count = foil_feed_read((uint8_t *) body.text, body.length, out->story, FOIL_FEED_STORIES, (uint8_t *) out->pool, POOL, (uint8_t *) name, scratch, SCRATCH);
        if (out->count >= 0) {
            state = FOIL_FEED_READY;
            break;
        }
        state = FOIL_FEED_NOT_ONE;
        if (named || !foil_feed_named((uint8_t *) body.text, body.length, there, sizeof there) || !lead(url, there, next)) break;
        named = true;
        memcpy(url, next, URL);
    }
    foil_big_free(body.text);
    foil_big_free(scratch);
    return state;
}

static bool step_one(void)
{
    char asked[URL], url[URL], name[64] = "";
    int which = -1;
    hold();
    for (int i = 0; i < at.count && which < 0; i++) {
        if (port_us() >= at.due[i]) which = i;
    }
    if (which >= 0) memcpy(asked, at.feed[which].url, URL);
    let();
    if (which < 0) return false;
    batch_t *batch = foil_big_alloc(sizeof *batch);
    if (!batch) return false;
    memcpy(url, asked, URL);
    const foil_feed_state_t state = follow(url, name, batch);
    hold();
    /* They may have been moved about meanwhile. */
    for (which = 0; which < at.count && strcmp(at.feed[which].url, asked); which++) {}
    if (which < at.count) {
        foil_feed_t *f = &at.feed[which];
        at.due[which] = port_us() + (state == FOIL_FEED_AWAY ? AGAIN_US : EVERY_US);
        /* One that was read before stays as it was while its server is away. */
        if (state == FOIL_FEED_READY || f->state != FOIL_FEED_READY) f->state = state;
        if (state == FOIL_FEED_READY) {
            memcpy(f->url, url, URL);
            if (name[0]) memcpy(f->name, name, sizeof f->name);
            batch_t *before = at.came[which];
            at.came[which] = batch;
            batch = before;
        }
        at.changed = true;
    }
    let();
    foil_big_free(batch);
    return true;
}

static uint32_t number(const char *text)
{
    uint32_t h = 2166136261u;
    for (; *text; text++) h = (h ^ (uint8_t) *text) * 16777619u;
    return h;
}

/* A Ghost site cuts its own pictures to size; the whole one is larger than this device unpacks. */
static void smaller(const char *url, char out[URL])
{
    static const char FOLDER[] = "/content/images/";
    const char *in = strstr(url, FOLDER);
    if (!in || strstr(url, "/size/") || strlen(url) + 10 >= URL) snprintf(out, URL, "%s", url);
    else snprintf(out, URL, "%.*ssize/w300/%s", (int) (in - url + (long) sizeof FOLDER - 1), url, in + sizeof FOLDER - 1);
}

static bool step_picture(void)
{
    wish_t wish;
    hold();
    const bool any = at.wishes > 0;
    if (any) wish = at.wish[--at.wishes], memcpy(at.flying, wish.key, KEY);
    let();
    if (!any) return false;
    char url[URL], next[URL];
    smaller(wish.url, url);
    body_t body = {.text = foil_big_alloc(PICTURE_MAX), .room = PICTURE_MAX};
    port_http_response_t answer = {0};
    int status = 0;
    for (int hop = 0; body.text && hop < 3; hop++) {
        status = get(url, &body, &answer);
        if (status < 301 || status > 308 || !lead(url, answer.location, next)) break;
        memcpy(url, next, URL);
    }
    const bool good = status == 200 && !body.enough && foil_art_store(wish.key, (const uint8_t *) body.text, body.length);
    foil_big_free(body.text);
    hold();
    if (!good) at.missing[at.missing_next++ % MISSING] = number(wish.url);
    at.pictures++;
    at.flying[0] = 0;
    let();
    return true;
}

void step_feed(void)
{
    if (foil_wifi_state() != FOIL_WIFI_UP || resting(NULL)) return;
    if (!step_one()) step_picture();
}

/* ------------------------------------------------------------------ the interface's side */

static void path_of(char *out, size_t size) { snprintf(out, size, "%s/config/feeds.txt", port_home_dir()); }

/* The name goes along, for a start without a network. */
static void save(void)
{
    char path[200], *all = malloc(FOIL_FEEDS * (URL + 70));
    size_t n = 0;
    if (!all) return;
    all[0] = 0;
    for (int i = 0; i < own.count; i++) n += (size_t) sprintf(all + n, "%s\t%s\n", own.feed[i].url, own.feed[i].name);
    path_of(path, sizeof path);
    foil_write_file(path, all, n);
    free(all);
}

/* A name or number with a dot in it, and perhaps a port. */
static bool is_host(const char *host)
{
    const size_t n = strcspn(host, "/?#");
    size_t i = 0, dots = 0;
    for (; i < n && host[i] != ':'; i++) {
        const unsigned char c = (unsigned char) host[i];
        dots += c == '.';
        if (!isalnum(c) && c != '-' && c != '.' && c < 0x80) return false;
    }
    if (!i || host[0] == '.' || !dots) return false;
    return i == n || (n - i > 1 && strspn(host + i + 1, "0123456789") == n - i - 1);
}

static bool put(const char *address, const char *name)
{
    char url[URL];
    while (*address == ' ') address++;
    size_t n = strcspn(address, "\t\r\n");
    while (n > 0 && address[n - 1] == ' ') n--;
    const bool full = !strncasecmp(address, "http://", 7) || !strncasecmp(address, "https://", 8);
    const int size = snprintf(url, sizeof url, "%s%.*s", full ? "" : "https://", (int) n, address);
    if (size < 0 || size >= URL || strpbrk(url, " \"<>\\") || !is_host(strstr(url, "://") + 3)) return false;
    hold();
    bool good = at.count < FOIL_FEEDS;
    for (int i = 0; i < at.count; i++) good = good && strcmp(at.feed[i].url, url);
    if (good) {
        foil_feed_t *f = &at.feed[at.count];
        *f = (foil_feed_t) {.state = FOIL_FEED_WAITING};
        snprintf(f->url, sizeof f->url, "%s", url);
        snprintf(f->name, sizeof f->name, "%.*s", (int) strcspn(name, "\r\n"), name);
        at.due[at.count] = 0;
        at.came[at.count++] = NULL;
        at.changed = true;
    }
    let();
    return good;
}

void foil_feed_open(void)
{
    if (at.read) return;
    at.read = true;
    char path[200], line[URL + 70];
    path_of(path, sizeof path);
    FILE *f = fopen(path, "r");
    while (f && fgets(line, sizeof line, f)) {
        char *name = strchr(line, '\t');
        if (name) *name++ = 0;
        put(line, name ? name : "");
    }
    if (f) fclose(f);
    foil_feed_tick();
}

bool foil_feed_add(const char *address)
{
    foil_feed_open();
    if (!put(address, "")) return false;
    foil_feed_tick();
    save();
    return true;
}

static void arrange(void)
{
    own.stories = 0;
    for (int f = 0; f < own.count; f++) {
        for (int s = 0; own.batch[f] && s < own.batch[f]->count; s++) {
            const int64_t when = own.batch[f]->story[s].when;
            int to = own.stories++;
            for (; to > 0 && own.batch[own.order[to - 1].feed]->story[own.order[to - 1].story].when < when; to--) own.order[to] = own.order[to - 1];
            own.order[to].feed = (uint8_t) f;
            own.order[to].story = (uint8_t) s;
        }
    }
}

void foil_feed_remove(int index)
{
    if (index < 0 || index >= own.count) return;
    foil_feed_tick();
    foil_big_free(own.batch[index]);
    hold();
    foil_big_free(at.came[index]);
    at.count--;
    for (int i = index; i < at.count; i++) {
        at.feed[i] = at.feed[i + 1], at.due[i] = at.due[i + 1], at.came[i] = at.came[i + 1];
        own.batch[i] = own.batch[i + 1];
    }
    at.came[at.count] = NULL;
    own.batch[at.count] = NULL;
    at.changed = true;
    let();
    foil_feed_tick();
    save();
}

void foil_feed_refresh(void)
{
    hold();
    for (int i = 0; i < at.count; i++) at.due[i] = 0;
    let();
}

bool foil_feed_tick(void)
{
    static int pictures;
    hold();
    const bool changed = at.changed, drawn = pictures != at.pictures;
    pictures = at.pictures;
    at.changed = false;
    if (changed) {
        memcpy(own.feed, at.feed, sizeof own.feed);
        own.count = at.count;
        for (int i = 0; i < own.count; i++) {
            if (!at.came[i]) continue;
            foil_big_free(own.batch[i]);
            own.batch[i] = at.came[i];
            at.came[i] = NULL;
        }
    }
    let();
    if (changed) arrange();
    own.seen += changed || drawn;
    return changed || drawn;
}

int foil_feed_seen(void) { return own.seen; }
int foil_feed_count(void) { return own.count; }
const foil_feed_t *foil_feed(int index) { return index >= 0 && index < own.count ? &own.feed[index] : NULL; }
int foil_story_count(void) { return own.stories; }

static const story_t *story_at(int index)
{
    if (index < 0 || index >= own.stories) return NULL;
    return &own.batch[own.order[index].feed]->story[own.order[index].story];
}

static void key_of(const story_t *s, char out[KEY]) { snprintf(out, KEY, "news-%08x", (unsigned) number(s->image)); }

bool foil_story(int index, foil_story_t *out)
{
    const story_t *s = story_at(index);
    if (!s) return false;
    own.key[0] = 0;
    if (s->image[0]) key_of(s, own.key);
    *out = (foil_story_t) {.title = s->title, .text = own.batch[own.order[index].feed]->pool + s->text, .link = s->link, .art = own.key,
        .when = s->when, .feed = own.order[index].feed};
    return true;
}

bool foil_story_art_waiting(const char *art)
{
    hold();
    bool waiting = !strcmp(at.flying, art);
    for (int i = 0; i < at.wishes && !waiting; i++) waiting = !strcmp(at.wish[i].key, art);
    let();
    return waiting;
}

void foil_story_art_want(int index)
{
    const story_t *s = story_at(index);
    wish_t wish;
    if (!s || !s->image[0]) return;
    key_of(s, wish.key);
    if (foil_art_has(wish.key)) return;
    memcpy(wish.url, s->image, URL);
    const uint32_t n = number(wish.url);
    hold();
    bool known = false;
    for (int i = 0; i < MISSING; i++) known |= at.missing[i] == n;
    for (int i = 0; i < at.wishes; i++) known |= !strcmp(at.wish[i].key, wish.key);
    if (!known) {
        if (at.wishes == WISHES) memmove(&at.wish[0], &at.wish[1], sizeof wish * (size_t) --at.wishes);
        at.wish[at.wishes++] = wish;
    }
    let();
}

#endif
