#include "widget_conf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "guard.h"
#include "hub_json.h"
#include "port.h"
#include "sha256.h"

#define VALUES 64
#define KEY_MAX 56
#define VALUE_MAX 512 /* a long-lived token of Home Assistant is about 190 */
#define FILE_MAX (VALUES * (KEY_MAX + VALUE_MAX))
#define ROWS_MAX 32
#define MARK 64

struct foil_conf {
    char path[300];
    char *about;
    char mark[MARK + 1];
    int count;
    struct { char key[KEY_MAX], *value; } said[VALUES];
};

/* ------------------------------------------------------------------ the questions */

static bool is(const char *value, const char *word)
{
    char text[KEY_MAX];
    return foil_json_string(value, text, sizeof text) && !strcmp(text, word);
}

static bool lists(const char *array, const char *word)
{
    for (const char *v = foil_json_first(array); v; v = foil_json_next(v)) if (is(v, word)) return true;
    return false;
}

static const char *questions(const foil_conf_t *c) { return foil_json_first(foil_json_member(c->about, "config_schema")); }

/* The question a key belongs to: "targets.0.name" belongs to "targets". */
static const char *question(const foil_conf_t *c, const char *key)
{
    char name[KEY_MAX];
    const size_t n = strcspn(key, ".");
    if (!n || n >= sizeof name || strlen(key) >= sizeof name || strchr(key, '=')) return NULL;
    memcpy(name, key, n);
    name[n] = 0;
    for (const char *q = questions(c); q; q = foil_json_next(q)) {
        if (!is(foil_json_member(q, "key"), name)) continue;
        const bool list = is(foil_json_member(q, "type"), "list");
        if (list != (key[n] == '.')) return NULL;
        if (!list || !strcmp(key + n, ".#")) return q;
        /* .0.name */
        char *end;
        const char *row = key + n + 1;
        const long at = *row >= '0' && *row <= '9' && !(row[0] == '0' && row[1] >= '0' && row[1] <= '9') ? strtol(row, &end, 10) : -1;
        long most = (long) foil_json_number(foil_json_member(q, "max_items"));
        if (most < 1 || most > ROWS_MAX) most = ROWS_MAX;
        return at >= 0 && at < most && *end == '.' && lists(foil_json_member(q, "item_fields"), end + 1) ? q : NULL;
    }
    return NULL;
}

static bool of_type(const char *q, const char *type) { return q && is(foil_json_member(q, "type"), type); }

static const char *said(const foil_conf_t *c, const char *key)
{
    for (int i = 0; i < c->count; i++) if (!strcmp(c->said[i].key, key)) return c->said[i].value;
    return NULL;
}

bool foil_conf_permits(const foil_conf_t *c, const char *what) { return lists(foil_json_member(c->about, "permissions"), what); }

/* What decides where a token may go. A file that says something else here is another one, whatever its name:
 * it starts without tokens. */
static void mark_of(const foil_conf_t *c, char out[MARK + 1])
{
    static const char *const WHOLE[] = {"id", "permissions", "allowed_hosts"}, *const TOKEN[] = {"key", "bind_url", "header", "header_by_provider"};
    foil_sha256_t sha;
    uint8_t sum[32];
    foil_sha256_begin(&sha);
#define PUT(object, name) do { \
        const char *v = foil_json_member(object, name); \
        foil_sha256_add(&sha, (const uint8_t *) (name), strlen(name) + 1); \
        foil_sha256_add(&sha, (const uint8_t *) (v ? v : ""), foil_json_size(v)); \
        foil_sha256_add(&sha, (const uint8_t *) "", 1); \
    } while (0)
    for (size_t i = 0; i < sizeof WHOLE / sizeof *WHOLE; i++) PUT(c->about, WHOLE[i]);
    for (const char *q = questions(c); q; q = foil_json_next(q)) {
        if (!of_type(q, "secret")) continue;
        for (size_t i = 0; i < sizeof TOKEN / sizeof *TOKEN; i++) PUT(q, TOKEN[i]);
    }
#undef PUT
    foil_sha256_end(&sha, sum);
    for (int i = 0; i < 32; i++) snprintf(out + i * 2, 3, "%02x", sum[i]);
}

/* -------------------------------------------------------------------- the answers */

static void path_of(const char *file, char *out, size_t size) { snprintf(out, size, "%s/config/w-%s.conf", port_home_dir(), file); }

static void drop(foil_conf_t *c, int i)
{
    /* It may be a token: nothing of it stays in memory. */
    memset(c->said[i].value, 0, strlen(c->said[i].value));
    foil_big_free(c->said[i].value);
    c->said[i] = c->said[--c->count];
}

static bool take(foil_conf_t *c, const char *key, const char *value)
{
    for (int i = 0; i < c->count; i++) if (!strcmp(c->said[i].key, key)) { drop(c, i); break; }
    if (!value[0]) return true;
    char *copy = c->count < VALUES ? foil_big_alloc(strlen(value) + 1) : NULL;
    if (!copy) return false;
    strcpy(copy, value);
    snprintf(c->said[c->count].key, KEY_MAX, "%s", key);
    c->said[c->count++].value = copy;
    return true;
}

static void load(foil_conf_t *c)
{
    size_t size = 0;
    char *text = (char *) foil_read_file(c->path, FILE_MAX, &size), *whole = text ? foil_big_alloc(size + 1) : NULL;
    if (whole) {
        memcpy(whole, text, size);
        whole[size] = 0;
        char *rest = NULL, *line = strtok_r(whole, "\n", &rest);
        const bool known = line && line[0] == '#' && !strcmp(line + 1, c->mark);
        while (line && (line = strtok_r(NULL, "\n", &rest))) {
            char *value = strchr(line, '=');
            if (!value) continue;
            *value++ = 0;
            const char *q = question(c, line);
            if (q && (known || !of_type(q, "secret"))) take(c, line, value);
        }
        memset(whole, 0, size);
    }
    if (text) memset(text, 0, size);
    foil_big_free(whole);
    foil_big_free(text);
}

static bool save(const foil_conf_t *c)
{
    size_t size = MARK + 3, n = 0;
    for (int i = 0; i < c->count; i++) size += strlen(c->said[i].key) + strlen(c->said[i].value) + 2;
    char *text = foil_big_alloc(size);
    if (!text) return false;
    n += (size_t) snprintf(text, size, "#%s\n", c->mark);
    for (int i = 0; i < c->count; i++) n += (size_t) snprintf(text + n, size - n, "%s=%s\n", c->said[i].key, c->said[i].value);
    const bool good = foil_write_file(c->path, text, n);
    memset(text, 0, size);
    foil_big_free(text);
    return good;
}

foil_conf_t *foil_conf_open(const char *file, const char *about)
{
    foil_conf_t *c = foil_big_alloc(sizeof *c);
    char *copy = foil_big_alloc(strlen(about) + 1);
    if (!c || !copy) {
        foil_big_free(c);
        foil_big_free(copy);
        return NULL;
    }
    memset(c, 0, sizeof *c);
    c->about = strcpy(copy, about);
    path_of(file, c->path, sizeof c->path);
    mark_of(c, c->mark);
    load(c);
    return c;
}

void foil_conf_close(foil_conf_t *c)
{
    if (!c) return;
    while (c->count) drop(c, 0);
    foil_big_free(c->about);
    foil_big_free(c);
}

void foil_conf_forget(const char *file)
{
    char path[300];
    path_of(file, path, sizeof path);
    remove(path);
}

int foil_conf_get(const foil_conf_t *c, const char *key, char *out, size_t size)
{
    const char *q = question(c, key), *value;
    char text[VALUE_MAX];
    if (!q || of_type(q, "secret") || !size) return -1;
    const char *dot = strchr(key, '.');
    if (dot && !strcmp(dot, ".#")) {
        /* Rows are counted up to the first that has nothing in it. */
        int rows = 0;
        for (bool any = true; any && rows < ROWS_MAX; rows += any) {
            char row[KEY_MAX + 16];
            const int n = snprintf(row, sizeof row, "%.*s.%d.", (int) (dot - key), key, rows);
            any = false;
            for (int i = 0; i < c->count; i++) any |= !strncmp(c->said[i].key, row, (size_t) n);
        }
        snprintf(text, sizeof text, "%d", rows);
        value = text;
    } else {
        value = said(c, key);
        /* A proposed address is only shown to the owner: until it is accepted it is none. */
        if (!value) value = !of_type(q, "url") && foil_json_string(foil_json_member(q, "default"), text, sizeof text) && text[0] ? text : NULL;
    }
    if (!value || strlen(value) >= size) return -1;
    strcpy(out, value);
    return (int) strlen(value);
}

bool foil_conf_has_auth(const foil_conf_t *c, const char *key) { return of_type(question(c, key), "secret") && said(c, key); }

bool foil_conf_set(foil_conf_t *c, const char *key, const char *value)
{
    const char *q = question(c, key);
    const char *dot = strchr(key, '.');
    if (!q || (dot && !strcmp(dot, ".#")) || strlen(value) >= VALUE_MAX) return false;
    const bool secret = of_type(q, "secret"), url = of_type(q, "url");
    for (const char *p = value; *p; p++) if ((unsigned char) *p < 0x20 || *p == 0x7f || (secret && ((unsigned char) *p > 0x7e || *p == ' '))) return false;
    if (value[0] && url && !foil_guard_url(value)) return false;
    if (value[0] && of_type(q, "select")) {
        bool found = false;
        for (const char *o = foil_json_first(foil_json_member(q, "options")); o && !found; o = foil_json_next(o)) {
            char text[VALUE_MAX];
            found = foil_json_string(foil_json_member(o, "value"), text, sizeof text) && !strcmp(text, value);
        }
        if (!found) return false;
    }
    if (value[0] && secret) {
        char bound[KEY_MAX];
        if (!foil_json_string(foil_json_member(q, "bind_url"), bound, sizeof bound) || !of_type(question(c, bound), "url") || !said(c, bound)) return false;
    }
    if (url) {
        /* The tokens were given for the old place. */
        const char *old = said(c, key);
        if (old && !foil_guard_same(old, value)) {
            for (const char *t = questions(c); t; t = foil_json_next(t)) {
                char name[KEY_MAX];
                if (of_type(t, "secret") && is(foil_json_member(t, "bind_url"), key) && foil_json_string(foil_json_member(t, "key"), name, sizeof name)) take(c, name, "");
            }
        }
    }
    return take(c, key, value) && save(c);
}

/* It says so, or it does for the kind of service that was picked. */
static bool needed(const foil_conf_t *c, const char *q)
{
    if (foil_json_true(foil_json_member(q, "required"))) return true;
    char provider[KEY_MAX];
    const char *when = foil_json_member(foil_json_member(q, "required_when"), "provider");
    return when && foil_conf_get(c, "provider", provider, sizeof provider) > 0 && lists(when, provider);
}

bool foil_conf_missing(const foil_conf_t *c, char *key, size_t size)
{
    for (const char *q = questions(c); q; q = foil_json_next(q)) {
        char name[KEY_MAX], other[KEY_MAX], text[VALUE_MAX];
        if (!foil_json_string(foil_json_member(q, "key"), name, sizeof name)) continue;
        bool need = needed(c, q);
        /* A token that is needed needs its address. */
        for (const char *t = of_type(q, "url") ? questions(c) : NULL; t && !need; t = foil_json_next(t))
            need = of_type(t, "secret") && foil_json_string(foil_json_member(t, "bind_url"), other, sizeof other) && !strcmp(other, name) && needed(c, t);
        if (!need) continue;
        if (of_type(q, "list")) strncat(name, ".#", sizeof name - strlen(name) - 1);
        const int n = of_type(q, "secret") ? (foil_conf_has_auth(c, name) ? 1 : -1) : foil_conf_get(c, name, text, sizeof text);
        if (n > 0 && !(of_type(q, "list") && !strcmp(text, "0"))) continue;
        foil_json_string(foil_json_member(q, "key"), key, size);
        return true;
    }
    return false;
}

/* ------------------------------------------------------------------ what may go out */

/* "Name: ... {{value}} ..." of the token, for the service that was picked. */
static bool header_of(const foil_conf_t *c, const char *q, const char *value, char *name, size_t name_size, char *line, size_t size)
{
    static const char HOLE[] = "{{value}}";
    char form[200], provider[KEY_MAX];
    const char *text = foil_json_member(q, "header");
    if (!text && foil_conf_get(c, "provider", provider, sizeof provider) > 0) text = foil_json_member(foil_json_member(q, "header_by_provider"), provider);
    if (!foil_json_string(text, form, sizeof form)) return false;
    for (const char *p = form; *p; p++) if ((unsigned char) *p < 0x20 || (unsigned char) *p > 0x7e) return false;
    const char *colon = strstr(form, ": "), *hole = strstr(form, HOLE);
    if (!colon || !hole || hole < colon || colon == form || (size_t) (colon - form) >= name_size) return false;
    snprintf(name, name_size, "%.*s", (int) (colon - form), form);
    return snprintf(line, size, "%.*s%s%s", (int) (hole - form), form, value, hole + sizeof HOLE - 1) < (int) size;
}

bool foil_conf_owns(const foil_conf_t *c, const char *url)
{
    if (!foil_conf_permits(c, "net.local")) return false;
    for (int i = 0; i < c->count; i++) if (of_type(question(c, c->said[i].key), "url") && foil_guard_same(url, c->said[i].value)) return true;
    return false;
}

char *foil_conf_hosts(const foil_conf_t *c)
{
    const char *all = foil_json_member(c->about, "allowed_hosts");
    char *out = foil_big_alloc(foil_json_size(all) + 2), *at = out;
    if (!out) return NULL;
    for (const char *h = foil_json_first(all); h; h = foil_json_next(h)) {
        char host[254];
        if (foil_json_string(h, host, sizeof host) && host[0]) at += sprintf(at, "%s", host) + 1;
    }
    *at = 0;
    return out;
}

bool foil_conf_may(const foil_conf_t *c, const char *url, const char *auth, const char *headers, char *line, size_t size)
{
    char name[48] = "", bound[KEY_MAX];
    line[0] = 0;
    if (!foil_guard_url(url)) return false;
    if (auth[0]) {
        const char *q = question(c, auth), *value = said(c, auth);
        if (!of_type(q, "secret") || !value || !foil_conf_permits(c, "net.local")) return false;
        if (!foil_json_string(foil_json_member(q, "bind_url"), bound, sizeof bound) || !of_type(question(c, bound), "url")) return false;
        const char *place = said(c, bound);
        if (!place || !foil_guard_same(url, place)) return false;
        if (header_of(c, q, value, name, sizeof name, line, size) && foil_guard_headers(headers, name, false)) return true;
        memset(line, 0, size);
        return false;
    }
    /* A cookie may leave only for a named public host. The certificate is what makes that not a device at home. */
    bool outside = false;
    for (const char *h = foil_json_first(foil_json_member(c->about, "allowed_hosts")); h; h = foil_json_next(h)) {
        char host[254];
        if (foil_json_string(h, host, sizeof host) && foil_guard_public(url, host)) outside = true;
    }
    /* The names the tokens travel under are not the program's to use, with or without one. */
    if (!foil_guard_headers(headers, "", outside)) return false;
    for (const char *q = questions(c); q; q = foil_json_next(q)) {
        char spare[256];
        if (of_type(q, "secret") && header_of(c, q, "", name, sizeof name, spare, sizeof spare) && !foil_guard_headers(headers, name, outside)) return false;
    }
    return foil_conf_owns(c, url) || outside;
}
