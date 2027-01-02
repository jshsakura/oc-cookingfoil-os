#include "widget_net.h"

#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "hub.h"
#include "port_net.h"
#include "stream.h"

/* One reply kept whole, for a program that reads it once at the end. The round board's heap is what is left of 8 MB. */
#define ANSWER_MAX (2u << 20)
/* A streamed reply reuses this window: the program copies it, then the same bytes take the rest. */
#define STREAM_WINDOW (64u * 1024u)
#define FIRST_ROOM (4 * 1024)
#define LINES 16
#define WAIT_MS 8000
/* A program that stands still keeps the one thread from everybody else for no longer than this. */
#define TAKE_S 30
#define SAID 160 /* of what a refusal says, for the serial line */
#define RADIO_TRIES 60 /* of 200 ms: a radio that slept has to join first */

struct foil_fetch {
    foil_fetch_t *next;
    _Atomic int state;   /* FOIL_HTTP_*; what is below is the worker's until it is no longer pending */
    _Atomic bool dropped;
    bool working;        /* under the lock */
    int status, total;
    uint8_t *answer;
    size_t have, room;
    bool capped; /* the keep is full, so the rest of this reply was not stored */
    bool stream; /* hand each full window to the program and keep reading */
    bool hold;   /* the program has not copied this window yet */
    bool secret; /* it went out with a token: what comes back is nobody else's */
    char said[SAID + 1]; /* the beginning of a refusal, as one line */
    size_t said_len;
    char away[600]; /* where an answer says to ask instead */
    const char *method, *url, *body;
    size_t size;
    const char *lines[LINES + 2];
    char text[];         /* what the pointers above point into */
};

static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t more = PTHREAD_COND_INITIALIZER;
static pthread_cond_t room = PTHREAD_COND_INITIALIZER;
static foil_fetch_t *waiting;

static void done_with(foil_fetch_t *f, size_t all)
{
    foil_big_free(f->answer);
    /* There may be a token in it. */
    memset(f->text, 0, all);
    foil_big_free(f);
}
static size_t text_size(const foil_fetch_t *f) { return (size_t) (f->body - f->text) + f->size + 1; }

static bool given_up(void *ctx) { return atomic_load(&((foil_fetch_t *) ctx)->dropped); }

static bool grow(foil_fetch_t *f, size_t need)
{
    size_t want = f->have + need, room = f->room ? f->room : FIRST_ROOM;
    uint8_t *bigger;
    if (want <= f->room) return true;
    if (want > ANSWER_MAX) return false;
    while (room < want) {
        if (room >= ANSWER_MAX / 2) { room = ANSWER_MAX; break; }
        room *= 2;
    }
    if (room < want) return false;
    bigger = foil_big_realloc(f->answer, room);
    if (!bigger) return false;
    f->answer = bigger;
    f->room = room;
    return true;
}

/* The program copies `have` and clears `hold`. Called with `guard` held. */
static bool wait_take(foil_fetch_t *f)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += TAKE_S;
    f->hold = true;
    atomic_store(&f->state, FOIL_HTTP_MORE);
    while (f->hold && !atomic_load(&f->dropped)) if (pthread_cond_timedwait(&room, &guard, &until)) break;
    return !f->hold && !atomic_load(&f->dropped);
}

static bool on_stream(foil_fetch_t *f, const uint8_t *data, size_t size)
{
    size_t off = 0;
    if (!f->answer) return false;
    pthread_mutex_lock(&guard);
    while (off < size) {
        size_t room_n, take;
        if (atomic_load(&f->dropped)) { pthread_mutex_unlock(&guard); return false; }
        if ((size_t) f->total >= (size_t) INT_MAX) { pthread_mutex_unlock(&guard); return false; }
        while (f->have >= STREAM_WINDOW) if (!wait_take(f)) { pthread_mutex_unlock(&guard); return false; }
        room_n = STREAM_WINDOW - f->have;
        take = size - off;
        if (take > room_n) take = room_n;
        if (take > (size_t) INT_MAX - (size_t) f->total) take = (size_t) INT_MAX - (size_t) f->total;
        if (!take) { pthread_mutex_unlock(&guard); return false; }
        memcpy(f->answer + f->have, data + off, take);
        f->have += take;
        f->total += (int) take;
        off += take;
    }
    pthread_mutex_unlock(&guard);
    return true;
}

static bool on_answer(void *ctx, const uint8_t *data, size_t size)
{
    foil_fetch_t *f = ctx;
    size_t take = size;
    if (f->stream) return on_stream(f, data, size);
    if (given_up(f)) return false;
    if (size > (size_t) INT_MAX - (size_t) f->total) return false;
    f->total += (int) size;
    if (f->have >= ANSWER_MAX) { f->capped = true; return false; }
    if (take > ANSWER_MAX - f->have) take = ANSWER_MAX - f->have;
    if (!grow(f, take)) { f->capped = f->have > 0; return false; }
    memcpy(f->answer + f->have, data, take);
    f->have += take;
    return true;
}

static void on_refused(void *ctx, const uint8_t *data, size_t size)
{
    foil_fetch_t *f = ctx;
    for (size_t i = 0; i < size && f->said_len < SAID; i++) {
        const bool gap = data[i] <= ' ' || data[i] == 0x7f;
        if (gap && (!f->said_len || f->said[f->said_len - 1] == ' ')) continue;
        f->said[f->said_len++] = gap ? ' ' : (char) data[i];
    }
}

/* The program gets only the number. Why it was refused is for whoever listens on the serial line: the server and the
 * beginning of its words, and not the address, which may have a key in it. */
static void tell_refused(const foil_fetch_t *f, const port_http_response_t *r)
{
    const int error = r->error;
    const bool away = f->status >= 300 && f->status < 400 && f->status != 304;
    if (f->secret || (f->status < 400 && !away && (f->status || !error))) return;
    const char *host = strstr(f->url, "://");
    host = host ? host + 3 : f->url;
    const size_t whole = strcspn(host, "/?#");
    const char *at = memchr(host, '@', whole); /* a name and a password may stand before it */
    if (at) host = at + 1;
    const int n = (int) strcspn(host, "/?#");
    if (away) {
        /* Of what follows the "?" only the names: a key may be among it. */
        char to[SAID + 1];
        size_t at = 0;
        bool asks = false, hides = false;
        for (const char *p = f->away; *p && *p != '#' && at < SAID; p++) {
            if (*p == '?') asks = true;
            if (*p == '&') hides = false;
            if (!hides) to[at++] = *p > ' ' && *p < 0x7f ? *p : '?';
            if (asks && *p == '=') hides = true;
        }
        to[at] = 0;
        printf("NET %s %.*s %d: %s | cookie %s\n", f->method, n, host, f->status, to, r->cookies);
    } else if (f->status) printf("NET %s %.*s refused %d: %s\n", f->method, n, host, f->status, f->said);
    else printf("NET %s %.*s no answer: %s0x%04x\n", f->method, n, host, error < 0 ? "-" : "", (unsigned) abs(error));
}

static bool on_the_air(foil_fetch_t *f)
{
    for (int i = 0; i < RADIO_TRIES && !given_up(f); i++) {
        foil_net_use();
        const foil_wifi_state_t s = foil_wifi_state();
        if (s == FOIL_WIFI_UP) return true;
        if (s != FOIL_WIFI_JOINING && s != FOIL_WIFI_ASLEEP && i > 10) return false;
        usleep(200000);
    }
    return false;
}

/* A page that answers "look there" on the same server is followed: another server is not what was asked for. */
static bool ask(foil_fetch_t *f, port_http_request_t request, port_http_response_t *response)
{
#ifdef FOIL_TABLET
    char there[sizeof response->location];
    for (int i = 0; i < 4; i++) {
        f->away[0] = 0;
        *response = (port_http_response_t) {.moved = f->away, .moved_size = sizeof f->away};
        if (!port_http(&request, response)) return false;
        const char *to = response->location;
        if (response->status < 301 || response->status > 308 || strcmp(f->method, "GET") || !to[0] || f->have) return true;
        const char *host = strstr(f->url, "://");
        const size_t server = host ? (size_t) (host + 3 - f->url) + strcspn(host + 3, "/?#") : 0;
        if (to[0] == '/' && to[1] != '/') {
            if (server + strlen(to) >= sizeof there) return true;
            memcpy(there, f->url, server);
            strcpy(there + server, to);
        } else if (server && !strncmp(to, f->url, server) && (to[server] == '/' || to[server] == '?')) {
            snprintf(there, sizeof there, "%s", to);
        } else {
            return true;
        }
        request.url = there;
    }
    return true;
#else
    (void) f;
    return port_http(&request, response);
#endif
}

static void *work(void *unused)
{
    (void) unused;
    for (;;) {
        pthread_mutex_lock(&guard);
        while (!waiting) pthread_cond_wait(&more, &guard);
        foil_fetch_t *f = waiting;
        waiting = f->next;
        f->working = true;
        pthread_mutex_unlock(&guard);

        port_http_response_t response = {.moved = f->away, .moved_size = sizeof f->away};
        const port_http_request_t request = {
            .method = f->method, .url = f->url, .headers = f->lines, .body = f->size ? f->body : NULL, .size = f->size,
            .wait_ms = WAIT_MS, .sink = on_answer, .refused = on_refused, .stop = given_up, .ctx = f,
        };
        bool good = on_the_air(f) && ask(f, request, &response);
        f->status = response.status;
        if (given_up(f)) response.error = 0;
        tell_refused(f, &response);

        pthread_mutex_lock(&guard);
        if (f->stream && good && !atomic_load(&f->dropped) && f->have > 0) good = wait_take(f);
        f->working = false;
        const bool alone = atomic_load(&f->dropped);
        /* Stopping because the keep is full still delivered the part that fit. A stream has no such stop. */
        const bool kept = !f->stream && f->capped && f->have > 0 && (f->status == 200 || f->status == 206);
        atomic_store(&f->state, (good || kept) && !alone ? FOIL_HTTP_DONE : FOIL_HTTP_ERROR);
        pthread_mutex_unlock(&guard);
        if (alone) done_with(f, text_size(f));
    }
    return NULL;
}

static char *put(char **at, const char *text, size_t size)
{
    char *p = *at;
    memcpy(p, text, size);
    p[size] = 0;
    *at = p + size + 1;
    return p;
}

static foil_fetch_t *start(const char *method, const char *url, const char *lines, const char *auth, const void *body, size_t size, bool stream)
{
    static bool spawned;
    if (foil_settings.wifi == FOIL_WIFI_NEVER) return NULL;
    const size_t all = strlen(method) + strlen(url) + strlen(lines) + strlen(auth) + size + 5;
    foil_fetch_t *f = foil_big_alloc(sizeof *f + all);
    if (!f) return NULL;
    memset(f, 0, sizeof *f);
    char *at = f->text;
    f->method = put(&at, method, strlen(method));
    f->url = put(&at, url, strlen(url));
    char *line = put(&at, lines, strlen(lines));
    int n = 0;
    for (char *end; *line && n < LINES; line = end ? end + 1 : line + strlen(line)) {
        if ((end = strchr(line, '\n'))) *end = 0;
        if (*line) f->lines[n++] = line;
    }
    if (auth[0]) f->lines[n] = put(&at, auth, strlen(auth));
    f->body = put(&at, size ? body : "", size);
    f->size = size;
    f->stream = stream;
    f->secret = auth[0] != 0;
    if (stream) {
        f->answer = foil_big_alloc(STREAM_WINDOW);
        f->room = f->answer ? STREAM_WINDOW : 0;
        if (!f->answer) { done_with(f, text_size(f)); return NULL; }
    }

    /* A game lets the radio rest. One that asks for something is no such game. */
    foil_net_rest(false);
    pthread_mutex_lock(&guard);
    if (!spawned) spawned = port_net_spawn(work);
    const bool there = spawned;
    if (there) {
        foil_fetch_t **last = &waiting;
        while (*last) last = &(*last)->next;
        *last = f;
        pthread_cond_signal(&more);
    }
    pthread_mutex_unlock(&guard);
    if (there) return f;
    done_with(f, text_size(f));
    return NULL;
}

static void look(foil_fetch_t *f, foil_http_res_t *out, void *body, size_t max)
{
    *out = (foil_http_res_t) {.state = atomic_load(&f->state)};
    if (out->state == FOIL_HTTP_PENDING) return;
    if (!f->stream) {
        out->status = f->status;
        if (out->state != FOIL_HTTP_DONE) return;
        if (max > f->have) max = f->have;
        if (max && body) memcpy(body, f->answer, max);
        out->copied_len = (int) max;
        out->total_len = f->total;
        return;
    }
    pthread_mutex_lock(&guard);
    out->state = atomic_load(&f->state);
    out->status = f->status;
    out->total_len = f->total;
    if (out->state == FOIL_HTTP_MORE && f->have && max && body) {
        size_t n = max < f->have ? max : f->have;
        memcpy(body, f->answer, n);
        f->have -= n;
        if (f->have) memmove(f->answer, f->answer + n, f->have);
        out->copied_len = (int) n;
        if (!f->have && f->hold) { f->hold = false; pthread_cond_signal(&room); }
    }
    pthread_mutex_unlock(&guard);
}

static void end(foil_fetch_t *f)
{
    pthread_mutex_lock(&guard);
    /* One that has not begun is taken out of the line; one that runs is freed by the thread that runs it. */
    foil_fetch_t **p = &waiting;
    while (*p && *p != f) p = &(*p)->next;
    if (*p) *p = f->next;
    const bool busy = f->working;
    if (busy) atomic_store(&f->dropped, true);
    pthread_cond_broadcast(&room);
    pthread_mutex_unlock(&guard);
    if (!busy) done_with(f, text_size(f));
}

static bool wake(const uint8_t mac[6])
{
    foil_net_rest(false);
    foil_net_use();
    return foil_wifi_state() == FOIL_WIFI_UP && port_wake(mac);
}

static const foil_app_net_t NET = {start, look, end, wake, foil_stream_start, foil_stream_stop, foil_stream_state, foil_stream_mix};
const foil_app_net_t *foil_widget_net(void) { return &NET; }
void foil_widget_net_start(void) { foil_app_net(&NET); }
