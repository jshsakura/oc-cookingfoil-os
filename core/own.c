#ifdef FOIL_TABLET
#include "own.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "app.h"
#include "foil_app.h"
#include "hub_json.h"
#include "own_ready.h"
#include "port.h"
#include "weather.h"
#include "widget_net.h"

enum { ROOM = 64 * 1024, DEEP = 6, URL = 300, PATH = 96, NAME = 40, UNIT = 16, TOKEN = 400, VALUE = 640, KEPT = 16 * 1024 };
_Static_assert((URL + PATH + NAME + UNIT + TOKEN + 20) * FOIL_OWNS < KEPT, "all that can be typed is kept");
#define MINUTE_US (60 * 1000000ll)
#define AGAIN_US MINUTE_US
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
    const char *e = *end ? NULL : foil_json_first(v);
    if (at < 0) {
        for (const char *more = e; more; more = foil_json_next(more)) at++;
        if (at < 0) return NULL;
    }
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
    const char *all = v;
    for (size_t used = 0;;) {
        v = all;
        while (v && *path && *path != ',') {
            const size_t n = strcspn(path, "/,");
            v = child(v, path, n);
            path += n + (path[n] == '/');
        }
        if (!plain(v, out + used, size - used)) return out[0] = 0, false;
        if (*path++ != ',') return true;
        used += strlen(out + used);
        if (size - used < 4) return true;
        out[used++] = '\n', out[used] = 0;
    }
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
        if (!n || memchr(name, '/', n) || memchr(name, ',', n) || memchr(name, '\\', n) || used + n + 2 > w->path_size) continue;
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

static void write_well(char *v, size_t size);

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
        char *text = (char *) foil_read_file(path, KEPT, &size);
        for (char *line = text, *end; line && line < text + size; line = end + 1) {
            end = memchr(line, '\n', (size_t) (text + size - line));
            if (!end) break;
            *end = 0;
            const int i = line[0] - '0', f = line[0] ? line[1] - 'a' : -1; /* the tenth is ':' */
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
    size_t n = 0, room = KEPT;
    char *text = foil_big_alloc(room);
    if (!text) return;
    for (int i = 0; i < FOIL_OWNS; i++) {
        for (int f = 0; f < FOIL_OWN_FIELDS; f++) {
            size_t unused;
            const char *v = room_of(&own.all[i], (foil_own_field_t) f, &unused);
            if (v[0]) n += (size_t) snprintf(text + n, room - n, "%c%c %s\n", '0' + i, 'a' + f, v);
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
        write_well(o->value, sizeof o->value);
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

/* ------------------------------------------------------------------ what needs no typing */

/* {names} become what they stand for here. False when it does not fit. */
static bool stand_in(const char *from, char *out, size_t size, bool of_place)
{
    const bool is_korean = foil_settings.lang == 0;
    const foil_city_t *city = &foil_cities[foil_settings.city];
    char lat[12], lon[12];
    snprintf(lat, sizeof lat, "%.2f", city->lat / 100.0);
    snprintf(lon, sizeof lon, "%.2f", city->lon / 100.0);
    const struct { const char *name, *is; bool of_place; } names[] = {
        {"{lat}", lat, true}, {"{lon}", lon, true}, {"{lang}", is_korean ? "ko" : "en", false},
        {"{land}", is_korean ? "KR" : "US", false}, {"{money}", is_korean ? "KRW" : "USD", false},
    };
    size_t n = 0;
    while (*from) {
        const char *put = from;
        size_t size_of = 1, skip = 1;
        for (size_t i = 0; *from == '{' && i < sizeof names / sizeof *names; i++) {
            if (names[i].of_place != of_place || strncmp(from, names[i].name, strlen(names[i].name))) continue;
            put = names[i].is, size_of = strlen(put), skip = strlen(names[i].name);
            break;
        }
        if (n + size_of >= size) return out[0] = 0, false;
        memcpy(out + n, put, size_of);
        n += size_of, from += skip;
    }
    out[n] = 0;
    return true;
}

const char *foil_own_ready(int n, const char **group, char *from, size_t from_size)
{
    if (n < 0 || n >= (int) (sizeof READY / sizeof *READY)) return NULL;
    char url[URL];
    if (!stand_in(READY[n].url, url, sizeof url, false)) return NULL;
    const char *host = strstr(url, "://") + 3, *dot;
    size_t left = strcspn(host, "/");
    /* Of a long one the end tells whose it is. */
    while (left > 20 && (dot = memchr(host, '.', left)) && memchr(dot + 1, '.', left - (size_t) (dot + 1 - host))) left -= (size_t) (dot + 1 - host), host = dot + 1;
    snprintf(from, from_size, "%.*s", (int) left, host);
    *group = READY[n].group;
    return READY[n].name;
}

void foil_own_take_ready(int index, int n, const char *name)
{
    own_t *o = of(index);
    if (!o || n < 0 || n >= (int) (sizeof READY / sizeof *READY)) return;
    memset(o->token, 0, sizeof o->token);
    stand_in(READY[n].url, o->url, sizeof o->url, false);
    stand_in(READY[n].path, o->path, sizeof o->path, false);
    stand_in(READY[n].unit, o->unit, sizeof o->unit, false);
    snprintf(o->name, sizeof o->name, "%s", name);
    save();
    forget_answer(o);
}

bool foil_own_take_share(int index, const char *code)
{
    own_t *o = of(index);
    char is[16];
    size_t n = 0;
    while (*code == ' ') code++;
    for (; code[n] && code[n] != ' '; n++) {
        const char c = code[n] >= 'a' && code[n] <= 'z' ? (char) (code[n] - 32) : code[n];
        if (n + 1 >= sizeof is || !((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '=')) return false;
        is[n] = c;
    }
    is[n] = 0;
    if (!o || !n) return false;
    const bool korean = n == 6 && strspn(is, "0123456789") == 6;
    memset(o->token, 0, sizeof o->token);
    snprintf(o->url, sizeof o->url, korean ? KOREAN_SHARE("%s") : SHARE("%s"), is);
    snprintf(o->path, sizeof o->path, "%s", korean ? "closePrice" : SHARE_PATH);
    snprintf(o->unit, sizeof o->unit, "%s", korean ? " KRW" : "");
    snprintf(o->name, sizeof o->name, "%s", is);
    save();
    forget_answer(o);
    return true;
}

static int64_t fresh_us(const own_t *o)
{
    char url[URL];
    for (size_t i = 0; i < sizeof READY / sizeof *READY; i++) {
        if (stand_in(READY[i].url, url, sizeof url, false) && !strcmp(url, o->url)) return READY[i].every * MINUTE_US;
    }
    return 5 * MINUTE_US;
}

/* 66367000.00 is read as 66,367,000, and a moment of today by its time. */
static void write_well(char *v, size_t size)
{
    int y, mo, d, h, m, end = 0;
    if (sscanf(v, "%4d-%2d-%2dT%2d:%2d%n", &y, &mo, &d, &h, &m, &end) == 5 && !v[end]) {
        memmove(v, v + end - 5, 6);
        return;
    }
    size_t whole = strspn(v + (*v == '-'), "0123456789");
    const char *rest = v + (*v == '-') + whole;
    if (rest[0] && (rest[0] != '.' || rest[1 + strspn(rest + 1, "0123456789")])) return;
    if (!strcmp(rest, ".00")) v[rest - v] = 0;
    if (whole < 5) return;
    for (size_t at = whole; at > 3;) {
        at -= 3;
        const size_t n = strlen(v), put = at + (*v == '-');
        if (n + 2 > size) return;
        memmove(v + put + 1, v + put, n - put + 1);
        v[put] = ',';
    }
}

/* ------------------------------------------------------------------ asking */

/* A page in a browser has no network of its own. */
__attribute__((weak)) const foil_app_net_t *foil_widget_net(void) { return NULL; }

static void ask(int index)
{
    own_t *o = of(index);
    if (!o || !o->url[0] || own.fetch || !foil_widget_net()) return;
    char line[TOKEN + 32] = "", url[URL];
    if (!stand_in(o->url, url, sizeof url, true)) return;
    /* "Name: value" is a header line of its own, anything else the usual kind. */
    if (o->token[0]) snprintf(line, sizeof line, "%s%s", strstr(o->token, ": ") ? "" : "Authorization: Bearer ", o->token);
    own.fetch = foil_widget_net()->start("GET", url, "Accept: application/json, text/plain, */*", line, NULL, 0, false);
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
    o->next_at = port_us() + (good ? fresh_us(o) : AGAIN_US);
    char *end;
    const float number = strtof(o->value, &end);
    const bool is_number = good && end != o->value && !strchr(o->path, ',');
    write_well(o->value, sizeof o->value);
    if (!is_number) return;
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
