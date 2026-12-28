#ifdef FOIL_TABLET
#include "own.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "foil_app.h"
#include "hub_json.h"
#include "port.h"
#include "widget_net.h"

enum { ROOM = 64 * 1024, DEEP = 6, URL = 300, PATH = 96, NAME = 40, UNIT = 16, TOKEN = 400, VALUE = 80 };
#define FRESH_US (5 * 60 * 1000000ll)
#define AGAIN_US (60 * 1000000ll)
#define WANTED_US (3 * 1000000ll)

typedef struct {
    char url[URL], path[PATH], name[NAME], unit[UNIT], token[TOKEN];
    char value[VALUE];
    foil_own_state_t state;
    int64_t wanted_at, next_at;
    float past[FOIL_OWN_PAST];
    int past_count;
} own_t;
static struct {
    own_t *all; /* far away: most of it is addresses */
    int seen;
    foil_fetch_t *fetch;
    int asks; /* whose */
    char *answer;
    int answer_of; /* -1: nobody's */
} own = {.answer_of = -1};

/* ------------------------------------------------------------------ reading an answer */

static bool is_open(char c) { return c == '{' || c == '['; }
static const char *past_blank(const char *s)
{
    while (*s && strchr(" \t\r\n", *s)) s++;
    return s;
}

/* A value as it is shown. False for one that holds others. */
static bool plain(const char *v, char *out, size_t size)
{
    out[0] = 0;
    if (!v || is_open(*v)) return false;
    if (*v == '"') {
        foil_json_string(v, out, size);
        return true;
    }
    const size_t n = foil_json_size(v);
    if (!n) return false;
    if (!strncmp(v, "true", 4) || !strncmp(v, "false", 5)) {
        snprintf(out, size, "%s", *v == 't' ? "On" : "Off");
        return true;
    }
    if (*v != '-' && (*v < '0' || *v > '9')) return false; /* null, or no JSON at all */
    snprintf(out, size, "%.*s", (int) n, v);
    char *dot = strchr(out, '.');
    if (strpbrk(out, "eE")) snprintf(out, size, "%g", strtod(out, NULL));
    else if (dot && strlen(dot) > 3) snprintf(out, size, "%.2f", strtod(out, NULL));
    return true;
}

static const char *child(const char *v, const char *name, size_t n)
{
    char key[PATH];
    if (!v || !n || n >= sizeof key) return NULL;
    memcpy(key, name, n);
    key[n] = 0;
    if (*v == '{') return foil_json_member(v, key);
    if (*v != '[') return NULL;
    char *end;
    long at = strtol(key, &end, 10);
    const char *e = *end || at < 0 ? NULL : foil_json_first(v);
    while (e && at--) e = foil_json_next(e);
    return e;
}

bool foil_own_find(const char *text, const char *path, char *out, size_t size)
{
    const char *v = past_blank(text);
    out[0] = 0;
    /* A page made for people is no value. */
    if (!*v || *v == '<') return false;
    if (!is_open(*v) && *v != '"') {
        /* A line of text. */
        size_t n = strcspn(v, "\r\n");
        while (n && (v[n - 1] == ' ' || v[n - 1] == '\t')) n--;
        if (n >= size) n = size - 1;
        while (n && (v[n] & 0xc0) == 0x80) n--;
        memcpy(out, v, n);
        out[n] = 0;
        return n > 0;
    }
    while (v && *path) {
        const size_t n = strcspn(path, "/");
        v = child(v, path, n);
        path += n + (path[n] == '/');
    }
    return plain(v, out, size);
}

typedef struct {
    int left;
    char *path, *value;
    size_t path_size, value_size;
} walk_t;

/* A member of an object at its name: gives that and goes on to its value. */
static const char *member(const char *p, const char **name, size_t *n)
{
    const size_t all = p && *p == '"' ? foil_json_size(p) : 0;
    if (all < 2) return NULL;
    *name = p + 1, *n = all - 2;
    p = past_blank(p + all);
    return *p == ':' ? past_blank(p + 1) : NULL;
}

static bool walk(const char *v, size_t used, int deep, walk_t *w)
{
    if (!v || deep > DEEP) return false;
    if (!is_open(*v)) return plain(v, w->value, w->value_size) && w->value[0] && w->left-- == 0;
    int i = 0;
    for (const char *at = *v == '[' ? foil_json_first(v) : past_blank(v + 1), *e; at; at = foil_json_next(e), i++) {
        char number[12];
        const char *name = number;
        size_t n = (size_t) snprintf(number, sizeof number, "%d", i);
        e = *v == '[' ? at : member(at, &name, &n);
        if (!e) break;
        /* One that could not be found again is not offered. */
        if (!n || memchr(name, '/', n) || memchr(name, '\\', n) || used + n + 2 > w->path_size) continue;
        const size_t gap = used ? 1 : 0;
        if (gap) w->path[used] = '/';
        memcpy(w->path + used + gap, name, n);
        w->path[used + gap + n] = 0;
        if (walk(e, used + gap + n, deep + 1, w)) return true;
        w->path[used] = 0;
    }
    return false;
}

bool foil_own_nth(const char *text, int n, char *path, size_t path_size, char *value, size_t value_size)
{
    const char *v = past_blank(text);
    path[0] = value[0] = 0;
    walk_t w = {n, path, value, path_size, value_size};
    return is_open(*v) && walk(v, 0, 0, &w);
}

/* ------------------------------------------------------------------ what was typed */

static void file_name(char *out, size_t size) { snprintf(out, size, "%s/config/own.conf", port_home_dir()); }

static char *room_of(own_t *o, foil_own_field_t field, size_t *size)
{
    switch (field) {
    case FOIL_OWN_URL: return *size = sizeof o->url, o->url;
    case FOIL_OWN_PATH: return *size = sizeof o->path, o->path;
    case FOIL_OWN_NAME: return *size = sizeof o->name, o->name;
    case FOIL_OWN_UNIT: return *size = sizeof o->unit, o->unit;
    default: return *size = sizeof o->token, o->token;
    }
}

static own_t *of(int index)
{
    if (!own.all) {
        own.all = foil_big_alloc(sizeof(own_t) * FOIL_OWNS);
        if (!own.all) return NULL;
        memset(own.all, 0, sizeof(own_t) * FOIL_OWNS);
        char path[200];
        size_t size = 0;
        file_name(path, sizeof path);
        /* A line for each: number, field, what was typed. */
        char *text = (char *) foil_read_file(path, 8192, &size);
        for (char *line = text, *end; line && line < text + size; line = end + 1) {
            end = memchr(line, '\n', (size_t) (text + size - line));
            if (!end) break;
            *end = 0;
            const int i = line[0] - '0', f = line[0] ? line[1] - 'a' : -1;
            if (i < 0 || i >= FOIL_OWNS || f < 0 || f >= FOIL_OWN_FIELDS || line[2] != ' ') continue;
            size_t room;
            char *to = room_of(&own.all[i], (foil_own_field_t) f, &room);
            snprintf(to, room, "%s", line + 3);
        }
        foil_big_free(text);
    }
    return index >= 0 && index < FOIL_OWNS ? &own.all[index] : NULL;
}

static void save(void)
{
    char path[200];
    size_t n = 0, room = 8192;
    char *text = foil_big_alloc(room);
    if (!text) return;
    for (int i = 0; i < FOIL_OWNS; i++) {
        for (int f = 0; f < FOIL_OWN_FIELDS; f++) {
            size_t unused;
            const char *v = room_of(&own.all[i], (foil_own_field_t) f, &unused);
            if (v[0]) n += (size_t) snprintf(text + n, room - n, "%d%c %s\n", i, 'a' + f, v);
        }
    }
    file_name(path, sizeof path);
    foil_write_file(path, text, n);
    memset(text, 0, room);
    foil_big_free(text);
}

const char *foil_own_get(int index, foil_own_field_t field)
{
    size_t room;
    own_t *o = of(index);
    if (!o) return "";
    const char *v = room_of(o, field, &room);
    return field == FOIL_OWN_TOKEN ? v[0] ? "1" : "" : v;
}

/* As far as the server's name goes. */
static size_t server_size(const char *url)
{
    const char *at = strstr(url, "://");
    return at ? (size_t) (at + 3 - url) + strcspn(at + 3, "/?#") : 0;
}

static void drop_fetch(void)
{
    if (own.fetch) foil_widget_net()->end(own.fetch);
    own.fetch = NULL;
}

static void forget_answer(own_t *o)
{
    const int i = (int) (o - own.all);
    if (own.fetch && own.asks == i) drop_fetch();
    if (own.answer_of == i) own.answer_of = -1;
    o->value[0] = 0;
    o->past_count = 0;
    o->state = o->url[0] ? FOIL_OWN_WAITING : FOIL_OWN_UNSET;
    o->next_at = 0;
    own.seen++;
}

bool foil_own_set(int index, foil_own_field_t field, const char *text)
{
    char typed[TOKEN];
    size_t room;
    own_t *o = of(index);
    if (!o) return false;
    char *to = room_of(o, field, &room);
    text = past_blank(text);
    /* An address in the home network has no certificate. */
    const bool bare = field == FOIL_OWN_URL && text[0] && !strstr(text, "://");
    const bool near = bare && ((text[0] >= '0' && text[0] <= '9') || strstr(text, ".local") || !strncmp(text, "localhost", 9));
    const int n = snprintf(typed, sizeof typed, "%s%s", !bare ? "" : near ? "http://" : "https://", text);
    if (n < 0 || (size_t) n >= room) return false;
    for (char *c = typed; *c; c++) if ((unsigned char) *c < ' ' || (*c == ' ' && field == FOIL_OWN_URL)) return false;
    if (field == FOIL_OWN_URL && typed[0]) {
        if (strncmp(typed, "http://", 7) && strncmp(typed, "https://", 8)) return false;
        const size_t was = server_size(o->url), is = server_size(typed);
        if (is < 9 || strchr(typed, '@')) return false;
        if (was != is || memcmp(o->url, typed, is)) memset(o->token, 0, sizeof o->token);
        if (strcmp(o->url, typed)) o->path[0] = 0;
    }
    snprintf(to, room, "%s", typed);
    memset(typed, 0, sizeof typed);
    save();
    if (field == FOIL_OWN_PATH && own.answer_of == index) {
        /* The answer is still here. */
        o->past_count = 0;
        o->state = foil_own_find(own.answer, o->path, o->value, sizeof o->value) ? FOIL_OWN_READY : FOIL_OWN_NO_VALUE;
        own.seen++;
    } else if (field == FOIL_OWN_URL || field == FOIL_OWN_PATH || field == FOIL_OWN_TOKEN) {
        forget_answer(o);
    } else {
        own.seen++;
    }
    return true;
}

void foil_own_clear(int index)
{
    own_t *o = of(index);
    if (!o) return;
    o->url[0] = 0;
    forget_answer(o);
    memset(o, 0, sizeof *o);
    save();
}

/* ------------------------------------------------------------------ asking */

/* A page in a browser has no network of its own. */
__attribute__((weak)) const foil_app_net_t *foil_widget_net(void) { return NULL; }

static void ask(int index)
{
    own_t *o = of(index);
    if (!o || !o->url[0] || own.fetch || !foil_widget_net()) return;
    char line[TOKEN + 32] = "";
    /* "Name: value" is a header line of its own, anything else the usual kind. */
    if (o->token[0]) snprintf(line, sizeof line, "%s%s", strstr(o->token, ": ") ? "" : "Authorization: Bearer ", o->token);
    own.fetch = foil_widget_net()->start("GET", o->url, "Accept: application/json, text/plain, */*", line, NULL, 0);
    memset(line, 0, sizeof line);
    own.asks = index;
    o->next_at = port_us() + AGAIN_US;
}

void foil_own_want(int index)
{
    own_t *o = of(index);
    if (o) o->wanted_at = port_us();
}

void foil_own_ask(int index)
{
    own_t *o = of(index);
    if (!o || !o->url[0]) return;
    if (own.fetch && own.asks != index) drop_fetch();
    ask(index);
}

static void take(own_t *o, const foil_http_res_t *r)
{
    const int i = (int) (o - own.all);
    if (r->state != FOIL_HTTP_DONE) {
        o->state = FOIL_OWN_AWAY; /* an old value stays to be seen */
        return;
    }
    if (r->status != 200) {
        o->state = FOIL_OWN_REFUSED;
        return;
    }
    own.answer[r->copied_len] = 0;
    own.answer_of = i;
    const bool good = foil_own_find(own.answer, o->path, o->value, sizeof o->value);
    o->state = good ? FOIL_OWN_READY : FOIL_OWN_NO_VALUE;
    o->next_at = port_us() + (good ? FRESH_US : AGAIN_US);
    char *end;
    const float number = strtof(o->value, &end);
    if (!good || end == o->value) return;
    if (o->past_count == FOIL_OWN_PAST) memmove(o->past, o->past + 1, sizeof o->past[0] * --o->past_count);
    o->past[o->past_count++] = number;
}

void foil_own_tick(void)
{
    const int64_t now = port_us();
    if (own.fetch) {
        foil_http_res_t r;
        if (!own.answer && !(own.answer = foil_big_alloc(ROOM))) return;
        foil_widget_net()->look(own.fetch, &r, NULL, 0);
        if (r.state == FOIL_HTTP_PENDING) return;
        foil_widget_net()->look(own.fetch, &r, own.answer, ROOM - 1);
        drop_fetch();
        own.answer_of = -1;
        take(&own.all[own.asks], &r);
        own.seen++;
        return;
    }
    for (int i = 0; own.all && i < FOIL_OWNS; i++) {
        own_t *o = &own.all[i];
        if (o->url[0] && o->wanted_at && now - o->wanted_at < WANTED_US && now >= o->next_at) return ask(i);
    }
}

foil_own_state_t foil_own_state(int index)
{
    own_t *o = of(index);
    return !o || !o->url[0] ? FOIL_OWN_UNSET : o->state == FOIL_OWN_UNSET ? FOIL_OWN_WAITING : o->state;
}
const char *foil_own_value(int index)
{
    own_t *o = of(index);
    return o ? o->value : "";
}
int foil_own_past(int index, float *out, int most)
{
    own_t *o = of(index);
    const int n = !o ? 0 : o->past_count < most ? o->past_count : most;
    if (n) memcpy(out, o->past + o->past_count - n, sizeof *out * (size_t) n);
    return n;
}
bool foil_own_choice(int index, int n, char *path, size_t path_size, char *value, size_t value_size)
{
    return own.answer_of == index && own.answer && foil_own_nth(own.answer, n, path, path_size, value, value_size);
}
int foil_own_seen(void) { return own.seen; }
#endif
