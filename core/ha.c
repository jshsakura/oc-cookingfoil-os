#include "ha.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "engine.h"
#include "foil_app.h"
#include "port.h"
#include "widget_net.h"

enum { ROOM = 64 * 1024, URL = 200, TOKEN = 400, NAME = 48, WAITING = 8 };
#define SECOND_US 1000000ll
#define WANTED_US (3 * SECOND_US)
#define FRESH_US (5 * SECOND_US)
#define AGAIN_US (15 * SECOND_US)
#define SOON_US (2 * SECOND_US)
#define KEPT_US (12 * SECOND_US) /* what was pressed while it did not answer still counts for so long */
enum { MISSES = 2 }; /* one answer that does not come is not worth a word */
#define SETTLES_US (3 * SECOND_US / 2)

static FOIL_FAR struct {
    char url[URL], token[TOKEN];
    bool read;
    foil_ha_thing_t *all;
    int count, rooms, seen;
    char room[FOIL_HA_ROOMS][NAME];
    foil_ha_state_t state;
    int64_t wanted_at, next_at;
    foil_fetch_t *asks, *tells;
    /* What is still to be told, the first at the front. */
    struct told { char path[64], body[160]; int64_t since; } line[WAITING], out; /* out: the one on its way */
    int waiting, misses;
    char *answer;
} ha;

__attribute__((weak)) const foil_app_net_t *foil_widget_net(void) { return NULL; }

/* ------------------------------------------------------------------ what was typed */

static void file_name(char *out, size_t size) { snprintf(out, size, "%s/config/ha.conf", port_home_dir()); }

static void load(void)
{
    if (ha.read) return;
    ha.read = true;
    char path[200];
    size_t size = 0;
    file_name(path, sizeof path);
    char *text = (char *) foil_read_file(path, URL + TOKEN, &size);
    if (!text) return;
    /* The address, and under it the token. */
    char *end = memchr(text, '\n', size);
    if (end && end - text < URL) {
        memcpy(ha.url, text, (size_t) (end - text));
        const size_t left = size - (size_t) (end + 1 - text);
        char *last = memchr(end + 1, '\n', left);
        if (last && last - end - 1 < TOKEN) memcpy(ha.token, end + 1, (size_t) (last - end - 1));
    }
    memset(text, 0, size);
    foil_big_free(text);
}

static void keep(void)
{
    char path[200], text[URL + TOKEN + 4];
    file_name(path, sizeof path);
    const int n = snprintf(text, sizeof text, "%s\n%s\n", ha.url, ha.token);
    foil_write_file(path, text, (size_t) n);
    memset(text, 0, sizeof text);
}

static void drop(foil_fetch_t **f)
{
    if (*f) foil_widget_net()->end(*f);
    *f = NULL;
}

/* The home that was read is not the one that is meant now. */
static void begin_again(void)
{
    drop(&ha.asks), drop(&ha.tells);
    ha.count = ha.rooms = 0;
    ha.waiting = ha.misses = 0;
    ha.next_at = 0;
    ha.state = FOIL_HA_UNSET;
    ha.seen++;
}

const char *foil_ha_address(void) { return load(), ha.url; }
bool foil_ha_has_token(void) { return load(), ha.token[0] != 0; }

static bool is_plain(const char *s)
{
    for (; *s; s++) if (*s <= ' ' || *s > '~' || *s == '"' || *s == '\\') return false;
    return true;
}

bool foil_ha_set_address(const char *text)
{
    load();
    char url[URL];
    while (*text == ' ') text++;
    const char *host = strstr(text, "://");
    const bool is_safe = !strncmp(text, "https://", 8);
    if (host && !is_safe && strncmp(text, "http://", 7)) return false;
    host = host ? host + 3 : text;
    /* Of a page's address only the server is meant. */
    size_t n = strcspn(host, "/?# ");
    if (!n || n > 150 || memchr(host, '@', n)) return false;
    const bool has_port = memchr(host, ':', n) != NULL;
    snprintf(url, sizeof url, "%s%.*s%s", is_safe ? "https://" : "http://", (int) n, host, has_port || is_safe ? "" : ":8123");
    if (!is_plain(url)) return false;
    if (!strcmp(url, ha.url)) return true;
    snprintf(ha.url, sizeof ha.url, "%s", url);
    memset(ha.token, 0, sizeof ha.token);
    keep(), begin_again();
    return true;
}

bool foil_ha_set_token(const char *text)
{
    load();
    char token[TOKEN];
    while (*text == ' ') text++;
    const size_t n = strcspn(text, " \r\n");
    if (n < 20 || n >= sizeof token) return false;
    memcpy(token, text, n), token[n] = 0;
    if (!is_plain(token)) return false;
    memcpy(ha.token, token, n + 1);
    memset(token, 0, sizeof token);
    keep(), begin_again();
    return true;
}

void foil_ha_forget(void)
{
    load();
    memset(ha.url, 0, sizeof ha.url), memset(ha.token, 0, sizeof ha.token);
    keep(), begin_again();
}

/* ------------------------------------------------------------------ reading the home */

/*
 * One question gives all of it: a line for each thing, its words parted by tabs. What is hidden there is not asked for,
 * and of the sensors only what one looks at, not batteries and radio.
 */
static const char ASK[] =
    "{\"template\":\"{% set d = ['light','climate','cover','fan','switch','media_player','lock','vacuum','scene'] %}"
    "{% set s = ['temperature','humidity','carbon_dioxide','pm25','pm10','power'] %}"
    "{% set b = ['door','window','garage_door','opening','motion','occupancy','presence','moisture','smoke','gas'] %}"
    "{% for e in states if (e.domain in d or (e.domain == 'sensor' and e.attributes.device_class in s) or "
    "(e.domain == 'binary_sensor' and e.attributes.device_class in b)) and not is_hidden_entity(e.entity_id) %}"
    "{% set a = e.attributes %}"
    "{{ [e.entity_id, area_name(e.entity_id) or '', e.name, e.state, a.device_class or '', a.unit_of_measurement or '', "
    "a.brightness, a.supported_color_modes | default([], true) | join(' '), a.current_position, a.percentage, a.volume_level, "
    "a.temperature, a.current_temperature, a.min_temp, a.max_temp, a.target_temp_step] "
    "| map('string') | map('replace', '\\t', ' ') | map('replace', '\\n', ' ') | join('\\t') }}\\n{% endfor %}\"}";
enum { C_ID, C_ROOM, C_NAME, C_STATE, C_TYPE, C_UNIT, C_BRIGHT, C_MODES, C_PLACE, C_SPEED, C_VOLUME, C_WANT, C_NOW, C_LEAST, C_MOST, C_STEP, COLUMNS };

static const struct { const char *domain; foil_ha_kind_t kind; } DOMAINS[] = {
    {"light", FOIL_HA_LIGHT}, {"climate", FOIL_HA_CLIMATE}, {"cover", FOIL_HA_COVER}, {"fan", FOIL_HA_FAN}, {"switch", FOIL_HA_SWITCH},
    {"media_player", FOIL_HA_MEDIA}, {"lock", FOIL_HA_LOCK}, {"vacuum", FOIL_HA_VACUUM}, {"scene", FOIL_HA_SCENE},
    {"sensor", FOIL_HA_SENSOR}, {"binary_sensor", FOIL_HA_CONTACT},
};

static float number(const char *s, float otherwise)
{
    char *end;
    const float v = strtof(s, &end);
    return end != s && isfinite(v) ? v : otherwise;
}
static int percent(float v) { return v < 0 ? 0 : v > 100 ? 100 : (int) (v + .5f); }

/* Cut between characters. */
static void copy(char *out, size_t size, const char *in)
{
    size_t n = strlen(in);
    if (n >= size) for (n = size - 1; n && ((unsigned char) in[n] & 0xc0) == 0x80;) n--;
    memcpy(out, in, n);
    out[n] = 0;
}

static int room_of(const char *name)
{
    for (int i = 0; i < ha.rooms; i++) if (!strcmp(ha.room[i], name)) return i;
    /* The last place is for what is in none, or in one too many. */
    if (!name[0] || ha.rooms == FOIL_HA_ROOMS - 1) return FOIL_HA_ROOMS - 1;
    copy(ha.room[ha.rooms], NAME, name);
    return ha.rooms++;
}

static bool is_any(const char *s, const char *const *of)
{
    for (; *of; of++) if (!strcmp(s, *of)) return true;
    return false;
}

static bool read_line(char *line, foil_ha_thing_t *t)
{
    char *col[COLUMNS];
    for (int i = 0; i < COLUMNS; i++) {
        col[i] = line;
        char *tab = strchr(line, '\t');
        if (!tab && i < COLUMNS - 1) return false;
        if (tab) *tab = 0, line = tab + 1;
    }
    const char *dot = strchr(col[C_ID], '.');
    /* It goes back into an address and JSON. */
    if (!dot || strlen(col[C_ID]) >= sizeof t->id || !is_plain(col[C_ID]) || strpbrk(col[C_ID], "/?#&%")) return false;
    int d = 0;
    while (d < (int) (sizeof DOMAINS / sizeof *DOMAINS) && (strlen(DOMAINS[d].domain) != (size_t) (dot - col[C_ID]) || strncmp(DOMAINS[d].domain, col[C_ID], (size_t) (dot - col[C_ID])))) d++;
    if (d == (int) (sizeof DOMAINS / sizeof *DOMAINS)) return false;
    memset(t, 0, sizeof *t);
    t->kind = DOMAINS[d].kind;
    copy(t->id, sizeof t->id, col[C_ID]), copy(t->name, sizeof t->name, col[C_NAME]), copy(t->state, sizeof t->state, col[C_STATE]);
    copy(t->unit, sizeof t->unit, col[C_UNIT]), copy(t->type, sizeof t->type, col[C_TYPE]);
    char room[NAME];
    copy(room, sizeof room, col[C_ROOM]);
    /* "Living room lamp" in the living room is the lamp. */
    const size_t n = strlen(room);
    if (n && !strncmp(t->name, room, n) && t->name[n] == ' ' && t->name[n + 1]) memmove(t->name, t->name + n + 1, strlen(t->name + n + 1) + 1);
    t->room = room_of(room);
    t->there = strcmp(t->state, "unavailable") != 0;
    static const char *const IS_ON[] = {"on", "open", "opening", "playing", "unlocked", "cleaning", NULL};
    static const char *const IS_REST[] = {"off", "unavailable", "unknown", NULL};
    t->on = t->kind == FOIL_HA_CLIMATE ? !is_any(t->state, IS_REST) : is_any(t->state, IS_ON);
    t->want = number(col[C_WANT], NAN), t->now = number(col[C_NOW], NAN);
    t->least = number(col[C_LEAST], 7), t->most = number(col[C_MOST], 35), t->step = number(col[C_STEP], .5f);
    if (t->step <= 0) t->step = .5f;
    if (t->most < t->least) t->most = t->least;
    if (t->kind == FOIL_HA_LIGHT) {
        t->has_level = col[C_MODES][0] && strcmp(col[C_MODES], "onoff") && strcmp(col[C_MODES], "None");
        t->level = t->on ? percent(number(col[C_BRIGHT], 255) * 100 / 255) : 0;
    } else {
        const int from = t->kind == FOIL_HA_COVER ? C_PLACE : t->kind == FOIL_HA_FAN ? C_SPEED : t->kind == FOIL_HA_MEDIA ? C_VOLUME : -1;
        const float v = from < 0 ? NAN : number(col[from], NAN);
        t->has_level = !isnan(v);
        if (t->has_level) t->level = percent(t->kind == FOIL_HA_MEDIA ? v * 100 : v);
    }
    return true;
}

static int by_place(const void *a, const void *b)
{
    const foil_ha_thing_t *x = a, *y = b;
    if (x->room != y->room) return x->room - y->room;
    if (x->kind != y->kind) return (int) x->kind - (int) y->kind;
    const int by_name = strcmp(x->name, y->name);
    return by_name ? by_name : strcmp(x->id, y->id);
}

int foil_ha_read(char *text)
{
    if (!ha.all && !(ha.all = foil_big_alloc(sizeof *ha.all * FOIL_HA_THINGS))) return 0;
    ha.count = ha.rooms = 0;
    memset(ha.room, 0, sizeof ha.room);
    for (char *line = text, *end; line && *line && ha.count < FOIL_HA_THINGS; line = end) {
        end = strchr(line, '\n');
        /* One without its end was cut off with the answer. */
        if (end) *end++ = 0; else break;
        ha.count += read_line(line, &ha.all[ha.count]);
    }
    /* Those that are nowhere come right after the rooms there are. */
    bool is_any_loose = false;
    for (int i = 0; i < ha.count; i++) if (ha.all[i].room == FOIL_HA_ROOMS - 1) ha.all[i].room = ha.rooms, is_any_loose = true;
    ha.rooms += is_any_loose;
    qsort(ha.all, (size_t) ha.count, sizeof *ha.all, by_place);
    ha.seen++;
    return ha.count;
}

/* ------------------------------------------------------------------ asking and telling */

static foil_fetch_t *post(const char *path, const char *body)
{
    char url[URL + 80], line[TOKEN + 32];
    if (!foil_widget_net()) return NULL;
    snprintf(url, sizeof url, "%s%s", ha.url, path);
    snprintf(line, sizeof line, "Authorization: Bearer %s", ha.token);
    foil_fetch_t *f = foil_widget_net()->start("POST", url, "Content-Type: application/json", line, body, strlen(body), false);
    memset(line, 0, sizeof line);
    return f;
}

void foil_ha_want(void) { load(), ha.wanted_at = port_us(); }

/* A little longer each time, and never long. */
static int64_t pause(void)
{
    const int64_t us = SOON_US << (ha.misses < 4 ? ha.misses : 4);
    return us < AGAIN_US ? us : AGAIN_US;
}

/* The place in the line of what is said to the same one in the same way, or -1. */
static int same_as(const char *path, const char *name)
{
    int at = ha.waiting - 1;
    while (at >= 0 && (strcmp(ha.line[at].path, path) || strncmp(ha.line[at].body, name, strlen(name)))) at--;
    return at;
}

/* It did not get there: it is said again when the home is back, unless something newer was said meanwhile, or it would
 * undo itself said twice. */
static void keep_telling(void)
{
    char name[96];
    snprintf(name, sizeof name, "%.*s", (int) strcspn(ha.out.body, ",}"), ha.out.body);
    if (port_us() - ha.out.since > KEPT_US || strstr(ha.out.path, "play_pause") || ha.waiting == WAITING || same_as(ha.out.path, name) >= 0) return;
    memmove(ha.line + 1, ha.line, sizeof *ha.line * (size_t) ha.waiting++);
    ha.line[0] = ha.out;
}

static bool told(void)
{
    if (ha.tells) {
        foil_http_res_t r;
        foil_widget_net()->look(ha.tells, &r, NULL, 0);
        if (r.state == FOIL_HTTP_PENDING) return false;
        drop(&ha.tells);
        if (r.state != FOIL_HTTP_DONE || r.status >= 500) {
            keep_telling();
            ha.misses++;
            ha.next_at = port_us() + pause();
            return true;
        }
        ha.misses = 0;
        /* What came of it, once it had time to. */
        ha.next_at = port_us() + SETTLES_US;
    }
    if (!ha.waiting) return true;
    if (ha.misses && port_us() < ha.next_at) return true;
    /* An answer that is on its way is from before. */
    drop(&ha.asks);
    ha.out = ha.line[0];
    memmove(ha.line, ha.line + 1, sizeof *ha.line * (size_t) --ha.waiting);
    ha.tells = post(ha.out.path, ha.out.body);
    return false;
}

/* What was read stays to be seen, and it is asked again and again until it answers. */
static void missed(void)
{
    ha.next_at = port_us() + pause();
    if (++ha.misses >= MISSES) ha.state = FOIL_HA_AWAY;
}

void foil_ha_tick(void)
{
    if (!ha.url[0] || !ha.token[0] || !foil_widget_net() || !told()) return;
    const int64_t now = port_us();
    if (!ha.asks) {
        if (!ha.wanted_at || now - ha.wanted_at > WANTED_US || now < ha.next_at) return;
        ha.asks = post("/api/template", ASK);
        if (!ha.asks) missed();
        return;
    }
    foil_http_res_t r;
    if (!ha.answer && !(ha.answer = foil_big_alloc(ROOM))) return;
    foil_widget_net()->look(ha.asks, &r, NULL, 0);
    if (r.state == FOIL_HTTP_PENDING) return;
    foil_widget_net()->look(ha.asks, &r, ha.answer, ROOM - 1);
    drop(&ha.asks);
    const foil_ha_state_t was = ha.state;
    if (r.state == FOIL_HTTP_DONE && (r.status == 401 || r.status == 403)) {
        ha.state = FOIL_HA_REFUSED;
        ha.next_at = now + AGAIN_US;
    } else if (r.state != FOIL_HTTP_DONE || r.status != 200) {
        missed();
    } else {
        ha.answer[r.copied_len] = 0;
        foil_ha_read(ha.answer);
        ha.state = FOIL_HA_READY;
        ha.misses = 0;
        ha.next_at = now + FRESH_US;
    }
    ha.seen += ha.state != was;
}

foil_ha_state_t foil_ha_state(void)
{
    load();
    return !ha.url[0] || !ha.token[0] ? FOIL_HA_UNSET : ha.state == FOIL_HA_UNSET ? FOIL_HA_WAITING : ha.state;
}
int foil_ha_seen(void) { return ha.seen; }
int foil_ha_rooms(void) { return ha.rooms; }
const char *foil_ha_room(int room) { return room >= 0 && room < ha.rooms ? ha.room[room] : ""; }
int foil_ha_count(void) { return ha.count; }
const foil_ha_thing_t *foil_ha_thing(int i) { return i >= 0 && i < ha.count ? &ha.all[i] : NULL; }

/* `more` is what goes beside the name, ",\"brightness_pct\":40" or "". A finger that still moves says the same thing of
 * the same one again and again: only the last of it counts. */
static void tell(const foil_ha_thing_t *t, const char *service, const char *more)
{
    char path[sizeof ha.line->path], name[96];
    snprintf(path, sizeof path, "/api/services/%.*s/%s", (int) strcspn(t->id, "."), t->id, service);
    snprintf(name, sizeof name, "{\"entity_id\":\"%s\"", t->id);
    int at = more[0] ? same_as(path, name) : -1;
    if (at < 0 && ha.waiting == WAITING) return;
    if (at < 0) at = ha.waiting++;
    snprintf(ha.line[at].path, sizeof ha.line[at].path, "%s", path);
    snprintf(ha.line[at].body, sizeof ha.line[at].body, "%s%s}", name, more);
    ha.line[at].since = port_us();
    ha.seen++;
}

void foil_ha_press(int i)
{
    foil_ha_thing_t *t = i >= 0 && i < ha.count ? &ha.all[i] : NULL;
    if (!t || !t->there) return;
    const char *service;
    switch (t->kind) {
    case FOIL_HA_SCENE: tell(t, "turn_on", ""); return;
    case FOIL_HA_COVER: service = t->on ? "close_cover" : "open_cover"; break;
    case FOIL_HA_LOCK: service = t->on ? "lock" : "unlock"; break;
    case FOIL_HA_MEDIA: service = "media_play_pause"; break;
    case FOIL_HA_VACUUM: service = t->on ? "return_to_base" : "start"; break;
    case FOIL_HA_SENSOR: case FOIL_HA_CONTACT: return;
    default: service = t->on ? "turn_off" : "turn_on";
    }
    t->on = !t->on;
    tell(t, service, "");
}

void foil_ha_level(int i, int to)
{
    foil_ha_thing_t *t = i >= 0 && i < ha.count ? &ha.all[i] : NULL;
    if (!t || !t->there || !t->has_level) return;
    to = to < 0 ? 0 : to > 100 ? 100 : to;
    char more[48];
    const char *service = "turn_on";
    if (t->kind == FOIL_HA_LIGHT) snprintf(more, sizeof more, ",\"brightness_pct\":%d", to);
    else if (t->kind == FOIL_HA_COVER) service = "set_cover_position", snprintf(more, sizeof more, ",\"position\":%d", to);
    else if (t->kind == FOIL_HA_FAN) service = "set_percentage", snprintf(more, sizeof more, ",\"percentage\":%d", to);
    else if (t->kind == FOIL_HA_MEDIA) service = "volume_set", snprintf(more, sizeof more, ",\"volume_level\":%d.%02d", to / 100, to % 100);
    else return;
    t->level = to;
    if (t->kind != FOIL_HA_MEDIA) t->on = to > 0;
    tell(t, service, more);
}

void foil_ha_warmth(int i, float degrees)
{
    foil_ha_thing_t *t = i >= 0 && i < ha.count ? &ha.all[i] : NULL;
    if (!t || !t->there || t->kind != FOIL_HA_CLIMATE || isnan(t->want) || isnan(degrees)) return;
    degrees = roundf(degrees / t->step) * t->step;
    t->want = degrees < t->least ? t->least : degrees > t->most ? t->most : degrees;
    char more[40];
    snprintf(more, sizeof more, ",\"temperature\":%.1f", (double) t->want);
    tell(t, "set_temperature", more);
}
