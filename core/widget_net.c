#include "widget_net.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "hub.h"
#include "port_net.h"
#include "stream.h"

#define ANSWER_MAX (64 * 1024)
#define FIRST_ROOM (4 * 1024)
#define LINES 16
#define WAIT_MS 8000
#define RADIO_TRIES 60 /* of 200 ms: a radio that slept has to join first */

struct foil_fetch {
    foil_fetch_t *next;
    _Atomic int state;   /* FOIL_HTTP_*; what is below is the worker's until it is no longer pending */
    _Atomic bool dropped;
    bool working;        /* under the lock */
    int status, total;
    uint8_t *answer;
    size_t have, room;
    const char *method, *url, *body;
    size_t size;
    const char *lines[LINES + 2];
    char text[];         /* what the pointers above point into */
};

static pthread_mutex_t guard = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t more = PTHREAD_COND_INITIALIZER;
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

static bool on_answer(void *ctx, const uint8_t *data, size_t size)
{
    foil_fetch_t *f = ctx;
    if (given_up(f)) return false;
    f->total += (int) size;
    if (size > ANSWER_MAX - f->have) size = ANSWER_MAX - f->have;
    if (f->have + size > f->room) {
        size_t room = f->room ? f->room : FIRST_ROOM;
        while (room < f->have + size) room *= 2;
        uint8_t *bigger = foil_big_alloc(room);
        if (!bigger) return false;
        if (f->have) memcpy(bigger, f->answer, f->have);
        foil_big_free(f->answer);
        f->answer = bigger;
        f->room = room;
    }
    memcpy(f->answer + f->have, data, size);
    f->have += size;
    /* The rest is only counted, and not without end. */
    return f->total < ANSWER_MAX * 16;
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
        *response = (port_http_response_t) {0};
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

        port_http_response_t response = {0};
        const port_http_request_t request = {
            .method = f->method, .url = f->url, .headers = f->lines, .body = f->size ? f->body : NULL, .size = f->size,
            .wait_ms = WAIT_MS, .sink = on_answer, .stop = given_up, .ctx = f,
        };
        const bool good = on_the_air(f) && ask(f, request, &response);
        f->status = response.status;

        pthread_mutex_lock(&guard);
        f->working = false;
        const bool alone = atomic_load(&f->dropped);
        atomic_store(&f->state, good ? FOIL_HTTP_DONE : FOIL_HTTP_ERROR);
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

static foil_fetch_t *start(const char *method, const char *url, const char *lines, const char *auth, const void *body, size_t size)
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
    out->status = f->status;
    if (out->state != FOIL_HTTP_DONE) return;
    if (max > f->have) max = f->have;
    if (max) memcpy(body, f->answer, max);
    out->copied_len = (int) max;
    out->total_len = f->total;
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
