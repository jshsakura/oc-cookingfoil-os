/* SOLO's server: who it is, its songs, their covers, and the songs being made. The sound is in solo_play.c. */
#ifdef FOIL_TABLET

#include "solo_inner.h"

#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#endif

#include "app.h"
#include "art.h"
#include "engine.h"
#include "hub.h"
#include "hub_json.h"
#include "port.h"
#include "src/libs/tjpgd/tjpgd.h"
#include "src/misc/cache/instance/lv_image_cache.h"

enum {
    STACK = 12 * 1024,
    ANSWER_MAX = 2 * 1024 * 1024,
    SONGS_MAX = 2000,
    MADE_MAX = 12,
    THEMES_MAX = 24,
    SHELF = 48,          /* covers kept, 60 KB each */
    WISHES = 16,         /* covers a page may be waiting for */
    PICTURE_MAX = 1600,  /* pixels a side; unpacking takes four bytes for each */
    JPEG_ROOM = 16 * 1024,
    MAKE_COUNT_MAX = 8,
    WATCH_S = 2,         /* between two looks at the songs being made */
};

#define SAY_NO_WIFI "와이파이에 연결되지 않았습니다."
#define SAY_NO_SERVER "SOLO 서버에 연결하지 못했습니다. 주소와 네트워크를 확인해 주세요."
#define SAY_WRONG "비밀번호나 연결 코드가 맞지 않습니다."
#define SAY_DROPPED "SOLO가 이 기기를 거절했습니다. 다시 연결해 주세요."
#define SAY_ODD "SOLO의 응답이 올바르지 않습니다. 주소를 확인해 주세요."

typedef struct {
    char id[72];
    uint16_t *pixels; /* FOIL_ART_SIDE squared, or NULL when the server has none that can be shown */
} arrival_t;

typedef struct {
    char theme[24], idea[1600];
    int count, seconds;
    bool instrumental;
} order_t;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    bool up, read;
    solo_who_t who;
    int epoch; /* goes up with every other server: answers from before are void */
    foil_solo_state_t state;
    char error[200];

    /* wished for */
    bool local_wanted, list_wanted, themes_wanted, made_wanted, watching, order_wanted;
    char pair_base[160], pair_secret[96];
    char like[72], cancel[16];
    order_t order;
    char wish[WISHES][72];

    /* arrived, until the interface takes it */
    foil_song_t *songs;
    int song_count;
    foil_theme_t *themes;
    int theme_count;
    foil_make_t *made;
    int made_count;
    arrival_t cover;
    bool changed;
} net = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

/* The interface's own; no lock. */
static struct {
    foil_song_t *songs;
    int song_count;
    foil_theme_t *themes;
    int theme_count;
    foil_make_t *made;
    int made_count;
    foil_solo_state_t state;
    char error[200], server[160];
} own;

static void hold(void) { pthread_mutex_lock(&net.lock); }
static void let(void) { pthread_mutex_unlock(&net.lock); }

/* ------------------------------------------------------------------ threads and requests */

bool solo_thread(void *(*run)(void *))
{
    pthread_t thread;
    pthread_attr_t attr;
#ifdef ESP_PLATFORM
    esp_pthread_cfg_t before;
    if (esp_pthread_get_cfg(&before) != ESP_OK) before = esp_pthread_get_default_config();
    esp_pthread_cfg_t mine = esp_pthread_get_default_config();
    mine.stack_size = STACK;
#if CONFIG_SPIRAM_XIP_FROM_PSRAM /* only then is the far memory there while the flash is written */
    mine.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
#endif
    mine.thread_name = "solo";
    esp_pthread_set_cfg(&mine);
#endif
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, STACK);
#endif
    const bool made = pthread_create(&thread, &attr, run, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (made) pthread_detach(thread);
#ifdef ESP_PLATFORM
    esp_pthread_set_cfg(&before);
#endif
    return made;
}

bool solo_who(solo_who_t *out)
{
    hold();
    *out = net.who;
    let();
    return out->base[0] != 0;
}

static size_t escape(const char *in, char *out, size_t size)
{
    size_t n = 0;
    for (; *in && n + 4 < size; in++) {
        if (isalnum((unsigned char) *in) || strchr("-_.", *in)) out[n++] = *in;
        else n += (size_t) snprintf(out + n, 4, "%%%02X", (unsigned char) *in);
    }
    out[n] = 0;
    return n;
}

void solo_path(char *out, size_t size, const char *before, const char *id, const char *after)
{
    size_t n = (size_t) snprintf(out, size, "%s", before);
    n += escape(id, out + n, size - n);
    snprintf(out + n, size - n, "%s", after);
}

static int ask_as(const char *base, const char *proof, const solo_ask_t *a, int wait_ms, bool *whole)
{
    char url[460];
    port_http_response_t none = {0}, *answer = a->answer ? a->answer : &none;
    answer->status = 0;
    *whole = false;
    if (foil_wifi_state() != FOIL_WIFI_UP || snprintf(url, sizeof url, "%s%s", base, a->path) >= (int) sizeof url) return 0;
    const char *headers[6];
    int n = 0;
    if (proof[0]) headers[n++] = proof;
    if (a->more) headers[n++] = a->more;
    if (a->body) headers[n++] = "Content-Type: application/json";
    headers[n++] = foil_settings.lang ? "Accept-Language: en" : "Accept-Language: ko";
    headers[n] = NULL;
    const port_http_request_t request = {.method = a->method, .url = url, .headers = headers, .body = a->body,
        .wait_ms = wait_ms, .sink = a->sink, .stop = a->stop, .ctx = a->ctx};
    *whole = port_http(&request, answer);
    return answer->status;
}

int solo_ask(const solo_who_t *who, const solo_ask_t *ask, bool *whole)
{
    char proof[140] = "";
    if (who->token[0]) snprintf(proof, sizeof proof, "Authorization: Bearer %s", who->token);
    return ask_as(who->base, proof, ask, 0, whole);
}

typedef struct {
    int epoch;
    char *text;
    size_t length, room;
} answer_t;

static bool collect(void *ctx, const uint8_t *data, size_t size)
{
    answer_t *a = ctx;
    if (a->length + size + 1 > a->room) {
        size_t room = a->room ? a->room * 2 : 16 * 1024;
        while (room < a->length + size + 1) room *= 2;
        char *grown = room <= ANSWER_MAX ? foil_big_alloc(room) : NULL;
        if (!grown) return false;
        if (a->text) memcpy(grown, a->text, a->length);
        foil_big_free(a->text);
        a->text = grown;
        a->room = room;
    }
    memcpy(a->text + a->length, data, size);
    a->length += size;
    a->text[a->length] = 0;
    return true;
}

static bool stale(void *ctx)
{
    hold();
    const bool yes = net.epoch != ((answer_t *) ctx)->epoch;
    let();
    return yes;
}

/* One call read as a whole. The caller frees a->text. The status, or 0. */
static int call(answer_t *a, const char *method, const char *path, const char *body)
{
    solo_who_t who;
    if (!solo_who(&who)) return 0;
    bool whole;
    const int status = solo_ask(&who, &(solo_ask_t) {.method = method, .path = path, .body = body,
        .sink = collect, .stop = stale, .ctx = a}, &whole);
    /* What is said beside a refusal is not read, so a refusal need not be whole. */
    return whole || status >= 400 ? status : 0;
}

static void fail(int epoch, const char *why, bool only_if_empty)
{
    hold();
    if (net.epoch == epoch && !(only_if_empty && net.state == FOIL_SOLO_READY)) {
        net.state = FOIL_SOLO_FAILED;
        snprintf(net.error, sizeof net.error, "%s", why);
        net.changed = true;
    }
    let();
}

static const char *reason(int status)
{
    if (foil_wifi_state() != FOIL_WIFI_UP) return SAY_NO_WIFI;
    return status == 401 || status == 403 ? SAY_DROPPED : status ? SAY_ODD : SAY_NO_SERVER;
}

static void quote(const char *in, char *out, size_t size)
{
    size_t n = 0;
    for (const unsigned char *p = (const unsigned char *) in; *p && n + 7 < size; p++) {
        if (*p == '"' || *p == '\\') out[n++] = '\\', out[n++] = (char) *p;
        else if (*p < 0x20) n += (size_t) snprintf(out + n, size - n, "\\u%04x", *p);
        else out[n++] = (char) *p;
    }
    out[n] = 0;
}

/* ------------------------------------------------------------------ who the server is */

static void who_path(char *out, size_t size) { snprintf(out, size, "%s/config/solo.conf", port_home_dir()); }

/* Two lines: the address and the token. */
static void who_read(void)
{
    char path[200];
    size_t size = 0;
    who_path(path, sizeof path);
    char *text = (char *) foil_read_file(path, 1024, &size);
    if (!text) return;
    char line[2][160] = {"", ""};
    for (size_t i = 0, row = 0, n = 0; i < size && row < 2; i++) {
        if (text[i] == '\n') row++, n = 0;
        else if (n + 1 < sizeof line[0]) line[row][n++] = text[i];
    }
    foil_big_free(text);
    if (strncmp(line[0], "http", 4)) return;
    snprintf(net.who.base, sizeof net.who.base, "%s", line[0]);
    snprintf(net.who.token, sizeof net.who.token, "%.95s", line[1]);
}

static bool who_write(const solo_who_t *who)
{
    char path[200], text[300];
    who_path(path, sizeof path);
    const int n = snprintf(text, sizeof text, "%s\n%s\n", who->base, who->token);
    return foil_write_file(path, text, (size_t) n);
}

/* "music.example.com" becomes an address; one with its own http:// or https:// stays. */
static void address(const char *typed, char *out, size_t size)
{
    while (*typed == ' ') typed++;
    const bool named = !strncmp(typed, "http://", 7) || !strncmp(typed, "https://", 8);
    /* At home a server is a number or a bare name with a port; anything else is out on the web. */
    const bool home = isdigit((unsigned char) *typed) || strchr(typed, ':') || !strchr(typed, '.');
    snprintf(out, size, "%s%s", named ? "" : home ? "http://" : "https://", typed);
    size_t n = strlen(out);
    while (n && (out[n - 1] == '/' || out[n - 1] == ' ')) out[--n] = 0;
}

static void basic(const char *secret, char *out, size_t size)
{
    static const char LETTERS[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char plain[120];
    const size_t length = (size_t) snprintf(plain, sizeof plain, "solo:%s", secret);
    size_t n = (size_t) snprintf(out, size, "Authorization: Basic ");
    for (size_t i = 0; i < length && n + 5 < size; i += 3) {
        const uint32_t v = (uint32_t) (uint8_t) plain[i] << 16 | (i + 1 < length ? (uint32_t) (uint8_t) plain[i + 1] << 8 : 0) |
            (i + 2 < length ? (uint8_t) plain[i + 2] : 0);
        out[n++] = LETTERS[v >> 18];
        out[n++] = LETTERS[v >> 12 & 63];
        out[n++] = i + 1 < length ? LETTERS[v >> 6 & 63] : '=';
        out[n++] = i + 2 < length ? LETTERS[v & 63] : '=';
    }
    out[n] = 0;
}

/* Trades a code for a token of this device's own. */
static int claim(const char *base, const char *code, answer_t *a, char *token, size_t size)
{
    char said[200], body[300];
    bool whole;
    quote(code, said, sizeof said);
    snprintf(body, sizeof body, "{\"code\":\"%s\",\"name\":\"CookingFoil OS\",\"platform\":\"esp32\"}", said);
    a->length = 0;
    const int status = ask_as(base, "", &(solo_ask_t) {.method = "POST", .path = "/api/pair/claim", .body = body,
        .sink = collect, .stop = stale, .ctx = a}, 0, &whole);
    if (status == 200 && whole && a->text) foil_json_string(foil_json_member(a->text, "token"), token, size);
    return status;
}

static const char *pair(const char *base, const char *secret, answer_t *a, solo_who_t *who)
{
    char proof[220], code[96] = "";
    bool whole;
    snprintf(who->base, sizeof who->base, "%s", base);
    if (secret[0]) {
        const int status = claim(base, secret, a, who->token, sizeof who->token);
        if (who->token[0]) return NULL;
        if (!status) return reason(0);
        if (status == 404 || status == 405) return SAY_ODD;
    }
    /* Not a code, so the password: it opens the door once, for a code of our own. */
    if (secret[0]) basic(secret, proof, sizeof proof);
    else proof[0] = 0;
    a->length = 0;
    const int status = ask_as(base, proof, &(solo_ask_t) {.method = "POST", .path = "/api/pair", .body = "{}",
        .sink = collect, .stop = stale, .ctx = a}, 0, &whole);
    memset(proof, 0, sizeof proof);
    if (status == 401 || status == 403) return SAY_WRONG;
    if (status != 200) return status ? SAY_ODD : reason(0);
    if (!a->text || !foil_json_string(foil_json_member(a->text, "code"), code, sizeof code)) return SAY_ODD;
    claim(base, code, a, who->token, sizeof who->token);
    return who->token[0] ? NULL : SAY_ODD;
}

static void step_pair(void)
{
    char base[160], secret[96];
    hold();
    memcpy(base, net.pair_base, sizeof base);
    memcpy(secret, net.pair_secret, sizeof secret);
    net.pair_base[0] = 0;
    memset(net.pair_secret, 0, sizeof net.pair_secret);
    answer_t a = {.epoch = net.epoch};
    let();
    if (!base[0]) return;
    solo_who_t who = {0};
    const char *why = pair(base, secret, &a, &who);
    memset(secret, 0, sizeof secret);
    foil_big_free(a.text);
    if (why) return fail(a.epoch, why, false);
    hold();
    const bool still = net.epoch == a.epoch;
    if (still) {
        net.who = who;
        net.state = FOIL_SOLO_LOADING;
        net.list_wanted = net.themes_wanted = net.made_wanted = net.changed = true;
    }
    let();
    if (still && !who_write(&who)) printf("SOLO could not keep the server\n");
}

/* ------------------------------------------------------------------ lists */

static int elements(const char *array)
{
    int n = 0;
    for (const char *e = foil_json_first(array); e; e = foil_json_next(e)) n++;
    return n;
}

/* Takes the list over. False when there is no memory for it. */
static bool take_list(int epoch, const char *text)
{
    int count = elements(text), n = 0;
    if (count > SONGS_MAX) count = SONGS_MAX;
    foil_song_t *songs = foil_big_alloc((size_t) (count + 1) * sizeof *songs);
    for (const char *e = foil_json_first(text); songs && e && n < count; e = foil_json_next(e)) {
        foil_song_t *s = &songs[n];
        char id[sizeof s->id + 8];
        /* An id that had to be cut would name another song, or none. */
        if (!foil_json_string(foil_json_member(e, "id"), id, sizeof id) || strlen(id) >= sizeof s->id) continue;
        memcpy(s->id, id, strlen(id) + 1);
        foil_json_string(foil_json_member(e, "title"), s->title, sizeof s->title);
        foil_json_string(foil_json_member(e, "artist"), s->artist, sizeof s->artist);
        const char *length = foil_json_member(e, "duration");
        s->seconds = length ? (int) foil_json_number(length) : 0;
        const char *liked = foil_json_member(e, "liked"), *cover = foil_json_member(e, "cover");
        s->liked = liked && foil_json_true(liked);
        s->cover = cover && foil_json_true(cover);
        n++;
    }
    if (!songs) return false;
    hold();
    if (net.epoch == epoch) {
        foil_song_t *before = net.songs;
        net.songs = songs;
        net.song_count = n;
        songs = before;
        net.state = FOIL_SOLO_READY;
        net.changed = true;
    }
    let();
    foil_big_free(songs);
    return true;
}

/* Without a server the songs are the ones on the device. */
static void step_local(void)
{
    hold();
    const bool wanted = net.local_wanted && !net.who.base[0];
    const int epoch = net.epoch;
    net.local_wanted = false;
    let();
    if (!wanted) return;
    int count;
    foil_song_t *songs = solo_local_scan(&count);
    hold();
    if (net.epoch == epoch && songs) {
        foil_song_t *before = net.songs;
        net.songs = songs;
        net.song_count = count;
        net.state = FOIL_SOLO_READY;
        net.changed = true;
        songs = before;
    }
    let();
    foil_big_free(songs);
}

/* The list as the server last told it. */
static void show_kept(int epoch)
{
    size_t size;
    char *text = solo_list_read(&size);
    if (text && size && text[size - 1] == 0 && text[0] == '[') take_list(epoch, text);
    foil_big_free(text);
}

/* What the device holds of a server is there before the server has answered. */
static void step_kept(void)
{
    static int shown = -1;
    solo_who_t who;
    hold();
    const int epoch = net.epoch;
    who = net.who;
    let();
    if (epoch == shown || !who.base[0]) return;
    shown = epoch;
    solo_keep_open(who.base);
    show_kept(epoch);
}

/* False when nobody answered. */
static bool step_list(void)
{
    answer_t a = {.epoch = net.epoch};
    const int status = call(&a, "GET", "/api/tracks", NULL);
    if (status != 200 || !a.text || a.text[0] != '[') {
        fail(a.epoch, status == 200 ? SAY_ODD : reason(status), status != 401 && status != 403);
    } else if (!take_list(a.epoch, a.text)) {
        fail(a.epoch, SAY_ODD, true);
    } else if (!stale(&a)) {
        solo_list_write(a.text, a.length + 1); /* with its NUL, to be read as text again */
    }
    foil_big_free(a.text);
    return status != 0;
}

static void step_themes(void)
{
    answer_t a = {.epoch = net.epoch};
    if (call(&a, "GET", "/api/themes", NULL) == 200 && a.text) {
        foil_theme_t *themes = foil_big_alloc(THEMES_MAX * sizeof *themes);
        int n = 0;
        for (const char *e = foil_json_first(a.text); themes && e && n < THEMES_MAX; e = foil_json_next(e)) {
            if (!foil_json_string(foil_json_member(e, "id"), themes[n].id, sizeof themes[n].id)) continue;
            foil_json_string(foil_json_member(e, "name"), themes[n].name, sizeof themes[n].name);
            n++;
        }
        hold();
        if (net.epoch == a.epoch && themes) {
            foil_theme_t *before = net.themes;
            net.themes = themes;
            net.theme_count = n;
            net.changed = true;
            themes = before;
        }
        let();
        foil_big_free(themes);
    }
    foil_big_free(a.text);
}

static foil_make_state_t make_state(const char *status)
{
    if (!strcmp(status, "done")) return FOIL_MAKE_DONE;
    if (!strcmp(status, "failed") || !strcmp(status, "canceled")) return FOIL_MAKE_FAILED;
    return strcmp(status, "queued") ? FOIL_MAKE_RUNNING : FOIL_MAKE_WAITING;
}

/* True while one of them is not finished. */
static bool step_made(void)
{
    static int done_before; /* one more than last time means that the library has a new song */
    answer_t a = {.epoch = net.epoch};
    bool busy = false;
    if (call(&a, "GET", "/api/jobs", NULL) == 200 && a.text) {
        foil_make_t *made = foil_big_alloc(MADE_MAX * sizeof *made);
        int n = 0, done = 0;
        for (const char *e = foil_json_first(a.text); made && e; e = foil_json_next(e)) {
            char kind[12], status[16];
            foil_json_string(foil_json_member(e, "kind"), kind, sizeof kind);
            if (strcmp(kind, "make")) continue;
            foil_json_string(foil_json_member(e, "status"), status, sizeof status);
            const foil_make_state_t state = make_state(status);
            done += state == FOIL_MAKE_DONE;
            busy |= state < FOIL_MAKE_DONE;
            foil_make_t *m = &made[n];
            if (n >= MADE_MAX || !foil_json_string(foil_json_member(e, "id"), m->id, sizeof m->id)) continue;
            foil_json_string(foil_json_member(e, "title"), m->title, sizeof m->title);
            foil_json_string(foil_json_member(e, "detail"), m->detail, sizeof m->detail);
            foil_json_string(foil_json_member(e, "track"), m->track, sizeof m->track);
            const char *progress = foil_json_member(e, "progress"), *heard = foil_json_member(e, "heard");
            m->state = state;
            m->progress = progress ? (int) (strtod(progress, NULL) * 100) : 0;
            /* Said as true, or as how many seconds there are. */
            m->heard = heard && (foil_json_true(heard) || strtod(heard, NULL) > 0);
            n++;
        }
        hold();
        if (net.epoch == a.epoch && made) {
            foil_make_t *before = net.made;
            net.made = made;
            net.made_count = n;
            net.changed = true;
            net.list_wanted |= done > done_before;
            made = before;
            done_before = done;
        }
        let();
        foil_big_free(made);
    }
    foil_big_free(a.text);
    return busy;
}

/* ------------------------------------------------------------------ what the person asked for */

static void step_order(void)
{
    static FOIL_FAR order_t o;
    static FOIL_FAR char idea[sizeof o.idea * 2], body[sizeof idea + 200];
    hold();
    const bool wanted = net.order_wanted;
    net.order_wanted = false;
    o = net.order;
    answer_t a = {.epoch = net.epoch};
    let();
    if (!wanted) return;
    quote(o.idea, idea, sizeof idea);
    int n = snprintf(body, sizeof body, "{\"theme\":\"%s\",\"idea\":\"%s\",\"count\":%d", o.theme, idea, o.count);
    if (o.instrumental) n += snprintf(body + n, sizeof body - (size_t) n, ",\"instrumental\":true");
    if (o.seconds) n += snprintf(body + n, sizeof body - (size_t) n, ",\"duration\":%d", o.seconds);
    snprintf(body + n, sizeof body - (size_t) n, "}");
    const int status = call(&a, "POST", "/api/make", body);
    foil_big_free(a.text);
    hold();
    if (net.epoch == a.epoch) {
        net.made_wanted = net.changed = true;
        snprintf(net.error, sizeof net.error, "%s", status == 200 ? "" : status == 503 ? "이 SOLO에는 곡 만들기가 설정되지 않았습니다." :
            status == 400 ? "SOLO가 주문을 받지 않았습니다. 내용을 바꿔 다시 시도해 주세요." : reason(status));
    }
    let();
}

static void step_small(void)
{
    char like[72], cancel[16], path[260];
    hold();
    memcpy(like, net.like, sizeof like);
    memcpy(cancel, net.cancel, sizeof cancel);
    net.like[0] = net.cancel[0] = 0;
    answer_t a = {.epoch = net.epoch};
    let();
    if (like[0]) {
        solo_path(path, sizeof path, "/api/like/", like, "");
        /* The heart was turned over at once; when the server did not agree, its own list puts it back. */
        const int status = call(&a, "POST", path, "{}");
        if (!status) show_kept(a.epoch);
        hold();
        net.list_wanted |= status != 200;
        let();
    }
    if (cancel[0]) {
        a.length = 0;
        solo_path(path, sizeof path, "/api/jobs/", cancel, "/cancel");
        call(&a, "POST", path, "{}");
        hold();
        net.made_wanted = true;
        let();
    }
    foil_big_free(a.text);
}

/* ------------------------------------------------------------------ covers */

typedef struct {
    const uint8_t *data;
    size_t size, at;
    uint8_t *rgba;
    unsigned wide;
} jpeg_t;

static size_t jpeg_in(JDEC *jd, uint8_t *to, size_t size)
{
    jpeg_t *j = jd->device;
    if (size > j->size - j->at) size = j->size - j->at;
    if (to) memcpy(to, j->data + j->at, size);
    j->at += size;
    return size;
}

static int jpeg_out(JDEC *jd, void *pixels, JRECT *r)
{
    jpeg_t *j = jd->device;
    const uint8_t *from = pixels;
    for (unsigned y = r->top; y <= r->bottom; y++) {
        uint8_t *to = j->rgba + ((size_t) y * j->wide + r->left) * 4;
        for (unsigned x = r->left; x <= r->right; x++, from += 3, to += 4) {
            to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = 255; /* LVGL's copy writes blue first */
        }
    }
    return 1;
}

static uint16_t *unpack(const answer_t *a)
{
    JDEC jd;
    jpeg_t j = {.data = (const uint8_t *) a->text, .size = a->length};
    void *room = foil_big_alloc(JPEG_ROOM);
    uint16_t *out = NULL;
    if (room && jd_prepare(&jd, jpeg_in, room, JPEG_ROOM, &j) == JDR_OK && jd.width <= PICTURE_MAX && jd.height <= PICTURE_MAX) {
        j.wide = jd.width;
        j.rgba = foil_big_alloc((size_t) jd.width * jd.height * 4);
        if (j.rgba && jd_decomp(&jd, jpeg_out, 0) == JDR_OK) {
            out = foil_big_alloc(FOIL_ART_BYTES);
            if (out) foil_art_scale(j.rgba, jd.width, jd.height, out);
        }
        foil_big_free(j.rgba);
    }
    foil_big_free(room);
    return out;
}

/* Fetched is also one the server turned out not to have. */
typedef enum { NO_WISH, FETCHED, OUT_OF_REACH } wish_t;
static wish_t step_cover(void)
{
    char id[72] = "", path[260];
    hold();
    if (!net.cover.id[0]) {
        /* One that is here first: it need not wait for a server that may be away. */
        int i = 0;
        while (i < WISHES && !(net.wish[i][0] && solo_kept(SOLO_COVER, net.wish[i]))) i++;
        memcpy(id, net.wish[i < WISHES ? i : 0], sizeof id);
    }
    answer_t a = {.epoch = net.epoch};
    let();
    if (!id[0]) return NO_WISH;
    const bool is_local = solo_is_local(id);
    uint16_t *pixels = is_local ? NULL : solo_cover_read(id);
    int status = 200;
    if (is_local) {
        a.text = (char *) solo_local_cover(id, &a.length);
        pixels = a.text ? unpack(&a) : NULL;
        foil_big_free(a.text);
    } else if (!pixels) {
        solo_path(path, sizeof path, "/api/cover/", id, "");
        status = call(&a, "GET", path, NULL);
        pixels = status == 200 && a.text ? unpack(&a) : NULL;
        foil_big_free(a.text);
        if (pixels && !stale(&a)) solo_cover_write(id, pixels);
    }
    hold();
    if (net.epoch == a.epoch) {
        for (int i = 0; i < WISHES; i++) {
            if (strcmp(net.wish[i], id)) continue;
            memmove(net.wish[i], net.wish[i + 1 < WISHES ? i + 1 : i], sizeof net.wish[0] * (size_t) (WISHES - 1 - i));
            net.wish[WISHES - 1][0] = 0;
            break;
        }
        if (status) {
            memcpy(net.cover.id, id, sizeof id);
            net.cover.pixels = pixels;
            pixels = NULL;
        }
    }
    let();
    foil_big_free(pixels);
    return status ? FETCHED : OUT_OF_REACH;
}

/* ------------------------------------------------------------------ the thread */

static void nap(int seconds)
{
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += seconds;
    pthread_cond_timedwait(&net.wake, &net.lock, &until);
}

static bool taken(bool *wish)
{
    hold();
    const bool yes = *wish && net.who.base[0];
    if (yes) *wish = false;
    let();
    return yes;
}

static void *run(void *ctx)
{
    (void) ctx;
    bool busy = false, unheard = false, was_up = false;
    for (;;) {
        step_pair();
        step_kept();
        step_local();
        const bool is_up = foil_wifi_state() == FOIL_WIFI_UP;
        if (is_up && !was_up && unheard) {
            hold();
            net.list_wanted = net.themes_wanted = net.made_wanted = true;
            let();
        }
        was_up = is_up;
        step_small();
        step_order();
        if (taken(&net.list_wanted)) unheard = !step_list();
        if (taken(&net.themes_wanted)) step_themes();
        if (taken(&net.made_wanted)) busy = step_made();
        const wish_t wish = step_cover();
        hold();
        const bool work = net.pair_base[0] || net.like[0] || net.cancel[0] || net.order_wanted || net.list_wanted || net.made_wanted;
        const bool more = wish == FETCHED || (wish == NO_WISH && net.wish[0][0] && !net.cover.id[0]);
        if (!more && !(work && net.who.base[0])) nap(net.watching && busy ? WATCH_S : 5);
        net.made_wanted |= net.watching && busy;
        let();
    }
    return NULL;
}

/* ------------------------------------------------------------------ from the interface */

static void wake(void) { pthread_cond_signal(&net.wake); }

void solo_news(void)
{
    hold();
    net.changed = true;
    let();
}

void foil_solo_open(void)
{
    hold();
    if (!net.read) {
        net.read = true;
        who_read();
        net.state = FOIL_SOLO_LOADING;
        net.local_wanted = net.list_wanted = net.themes_wanted = net.made_wanted = net.changed = true;
    }
    if (!net.up) net.up = solo_thread(run);
    let();
}

/* With the lock held: nothing of the server before is left. */
static void forget(void)
{
    net.epoch++;
    memset(&net.who, 0, sizeof net.who);
    memset(net.wish, 0, sizeof net.wish);
    foil_big_free(net.songs);
    foil_big_free(net.themes);
    foil_big_free(net.made);
    foil_big_free(net.cover.pixels);
    net.songs = NULL, net.themes = NULL, net.made = NULL;
    net.cover = (arrival_t) {0};
    net.error[0] = 0;
    net.changed = true;
}

static void close_shelf(void);
static void forget_own(void)
{
    close_shelf();
    foil_big_free(own.songs);
    foil_big_free(own.themes);
    foil_big_free(own.made);
    own.songs = NULL, own.themes = NULL, own.made = NULL;
    own.song_count = own.theme_count = own.made_count = 0;
}

void foil_solo_pair(const char *server, const char *secret)
{
    foil_solo_open();
    solo_empty();
    foil_solo_quiet();
    foil_solo_keep_stop();
    hold();
    forget();
    address(server, net.pair_base, sizeof net.pair_base);
    snprintf(net.pair_secret, sizeof net.pair_secret, "%s", secret);
    net.state = FOIL_SOLO_PAIRING;
    wake();
    let();
    forget_own();
}

void foil_solo_leave(void)
{
    char path[200];
    solo_empty();
    foil_solo_quiet();
    foil_solo_keep_stop();
    who_path(path, sizeof path);
    remove(path);
    hold();
    forget();
    net.state = FOIL_SOLO_LOADING;
    net.local_wanted = true;
    wake();
    let();
    forget_own();
}

void foil_solo_refresh(void)
{
    hold();
    if (net.who.base[0]) {
        if (net.state == FOIL_SOLO_FAILED) net.state = FOIL_SOLO_LOADING;
        net.list_wanted = net.made_wanted = net.changed = true;
        net.themes_wanted |= !own.theme_count;
        wake();
    } else {
        net.state = FOIL_SOLO_LOADING;
        net.local_wanted = net.changed = true;
        wake();
    }
    let();
}

/* ---- covers kept in memory, cut to the size they are shown in */

static struct sleeve {
    char id[72];
    bool none; /* the server has none */
    unsigned seen;
    uint16_t *whole;
    uint8_t *cut;
    lv_image_dsc_t image;
} shelf[SHELF];
static unsigned clock_seen;

/* The pictures stay, as a screen may show them still; only nobody finds them any more. */
static void close_shelf(void)
{
    for (int i = 0; i < SHELF; i++) shelf[i].id[0] = 0, shelf[i].seen = 0;
}

static void dress(lv_image_dsc_t *image, const uint8_t *data, int side)
{
    *image = (lv_image_dsc_t) {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8, .w = (uint32_t) side,
        .h = (uint32_t) side, .stride = (uint32_t) side * 2}, .data_size = (uint32_t) (side * side * 3), .data = data};
}

static struct sleeve *find(const char *id)
{
    for (int i = 0; i < SHELF; i++) {
        if (shelf[i].id[0] && !strcmp(shelf[i].id, id)) return shelf[i].seen = ++clock_seen, &shelf[i];
    }
    return NULL;
}

static void shelve(arrival_t *a)
{
    struct sleeve *s = find(a->id);
    if (!s) {
        s = shelf;
        for (int i = 1; i < SHELF; i++) {
            if (shelf[i].seen < s->seen) s = &shelf[i];
        }
    }
    foil_big_free(s->whole);
    if (!s->cut) s->cut = foil_big_alloc(FOIL_SLEEVE * FOIL_SLEEVE * 3);
    s->whole = a->pixels;
    s->none = !a->pixels || !s->cut;
    s->seen = ++clock_seen;
    memcpy(s->id, a->id, sizeof s->id);
    if (s->none) return;
    foil_art_cut_pixels(s->whole, FOIL_SLEEVE, 28, s->cut);
    lv_image_cache_drop(&s->image);
    dress(&s->image, s->cut, FOIL_SLEEVE);
}

static struct sleeve *wanted(const char *id)
{
    if (!id[0]) return NULL;
    struct sleeve *s = find(id);
    if (s) return s->none ? NULL : s;
    hold();
    int i = 0;
    while (i < WISHES && net.wish[i][0] && strcmp(net.wish[i], id)) i++;
    if (i == WISHES) {
        /* What was asked for longest ago is no longer on the glass. */
        memmove(net.wish[0], net.wish[1], sizeof net.wish[0] * (WISHES - 1));
        i = WISHES - 1;
        net.wish[i][0] = 0;
    }
    if (!net.wish[i][0]) {
        snprintf(net.wish[i], sizeof net.wish[i], "%s", id);
        wake();
    }
    let();
    return NULL;
}

const lv_image_dsc_t *foil_solo_cover(const char *id)
{
    const struct sleeve *s = wanted(id);
    return s ? &s->image : NULL;
}

const uint16_t *foil_solo_whole(const char *id)
{
    const struct sleeve *s = wanted(id);
    return s ? (const uint16_t *) s->whole : NULL;
}

const lv_image_dsc_t *foil_solo_label(const char *id)
{
    static uint8_t *cut;
    static lv_image_dsc_t image;
    static char of[72];
    const struct sleeve *s = wanted(id);
    if (!s || (!cut && !(cut = foil_big_alloc(FOIL_LABEL * FOIL_LABEL * 3)))) return NULL;
    if (strcmp(of, id)) {
        snprintf(of, sizeof of, "%s", id);
        foil_art_cut_pixels(s->whole, FOIL_LABEL, FOIL_LABEL / 2, cut);
        lv_image_cache_drop(&image);
        dress(&image, cut, FOIL_LABEL);
    }
    return &image;
}

/* ---- */

#define TAKE(what, count) do { \
        if (net.what) { \
            foil_big_free(own.what); \
            own.what = net.what; \
            own.count = net.count; \
            net.what = NULL; \
        } \
    } while (0)

int foil_solo_tick(void)
{
    arrival_t cover = {0};
    if (!net.up) return 0;
    hold();
    bool changed = net.changed;
    net.changed = false;
    if (changed) {
        TAKE(songs, song_count);
        TAKE(themes, theme_count);
        TAKE(made, made_count);
        own.state = net.state;
        memcpy(own.error, net.error, sizeof own.error);
        memcpy(own.server, net.who.base, sizeof own.server);
    }
    if (net.cover.id[0]) {
        cover = net.cover;
        net.cover = (arrival_t) {0};
        wake();
    }
    let();
    if (cover.id[0]) shelve(&cover);
    return (changed ? FOIL_SOLO_NEWS : 0) | (cover.id[0] ? FOIL_SOLO_ART : 0);
}

foil_solo_state_t foil_solo_state(void) { return own.state; }
const char *foil_solo_error(void) { return own.error; }
const char *foil_solo_server(void) { return own.server; }
int foil_solo_count(void) { return own.song_count; }
const foil_song_t *foil_solo_song(int index) { return index >= 0 && index < own.song_count ? &own.songs[index] : NULL; }
int foil_solo_theme_count(void) { return own.theme_count; }
const foil_theme_t *foil_solo_theme(int index) { return index >= 0 && index < own.theme_count ? &own.themes[index] : NULL; }
int foil_solo_made_count(void) { return own.made_count; }
const foil_make_t *foil_solo_made(int index) { return index >= 0 && index < own.made_count ? &own.made[index] : NULL; }

void foil_solo_like(int index)
{
    if (index < 0 || index >= own.song_count) return;
    own.songs[index].liked = !own.songs[index].liked;
    hold();
    memcpy(net.like, own.songs[index].id, sizeof net.like);
    wake();
    let();
}

void foil_solo_make(const char *theme, const char *idea, int count, bool instrumental, int seconds)
{
    hold();
    snprintf(net.order.theme, sizeof net.order.theme, "%s", theme);
    snprintf(net.order.idea, sizeof net.order.idea, "%s", idea);
    net.order.count = count < 1 ? 1 : count > MAKE_COUNT_MAX ? MAKE_COUNT_MAX : count;
    net.order.instrumental = instrumental;
    net.order.seconds = seconds;
    net.order_wanted = true;
    wake();
    let();
}

void foil_solo_cancel(int index)
{
    if (index < 0 || index >= own.made_count) return;
    hold();
    memcpy(net.cancel, own.made[index].id, sizeof net.cancel);
    wake();
    let();
}

void foil_solo_watch(bool on)
{
    hold();
    if (on && !net.watching) {
        net.made_wanted = true;
        wake();
    }
    net.watching = on;
    let();
}

#endif
