/*
 * The store: the hub's games this device can run, and fetching one into the library. The
 * slow parts run on the network thread of hub.c.
 */
#include <sys/stat.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "hub_about.h"
#include "behind.h"
#include "card.h"
#include "changes.h"
#include "hub_internal.h"
#include "sha256.h"
#include "port.h"


#define STORE_MAX 256
#define PAGE_SIZE 200 /* the most the hub gives at once: each call is a handshake of its own */
/* The games a shelf holds. */
#ifdef FOIL_TABLET
#define SHELF 24 /* two pages of its store */
#else
#define SHELF 9
#endif
#define APP_SHELF 36 /* apps and songs all come in one answer, so their shelves hold more: nobody is to think some are gone */
#define SPARE_BYTES (256 * 1024)
#define APP_MAX (256 * 1024) /* what the hub takes a cartridge up to */
#define SONG_MAX (64 * 1024 * 1024)

/* A list entry is what the interface sees plus the file it becomes. */
struct foil_entry {
    foil_store_item_t item;
    int likes, day; /* homebrew only, to put it in order */
    int turn;       /* of the library, at which `newer` was found out */
    bool newer;
};

/* ------------------------------------------------------------------ the store */

/* A name from the network becomes a file name: no folders, nothing FAT refuses. */
static bool safe_name(char *name)
{
    if (!name[0] || name[0] == '.') return false;
    for (char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\') return false;
        if ((unsigned char) *p < 32 || strchr("\"*:<>?|", *p)) *p = '_';
    }
    return true;
}

static bool safe_id(const char *id)
{
    if (!id[0]) return false;
    for (const char *p = id; *p; p++) {
        if (!isalnum((unsigned char) *p) && *p != '-' && *p != '_') return false;
    }
    return true;
}

static void add_games(const char *json, struct foil_entry *entries, int *count)
{
    for (const char *g = foil_json_first(foil_json_member(json, "games")); g && *count < STORE_MAX; g = foil_json_next(g)) {
        struct foil_entry e = {0};
        char file[200];
        foil_json_string(foil_json_member(g, "file"), file, sizeof file);
        const foil_engine_t *engine = foil_engine_for(file);
        const long long size = foil_json_number(foil_json_member(g, "size"));
        if (!engine || strlen(file) >= sizeof e.item.file || !safe_name(file)) continue;
        if (size <= 0 || size > UINT32_MAX || foil_json_true(foil_json_member(g, "coreOff"))) continue;
        foil_json_string(foil_json_member(g, "id"), e.item.id, sizeof e.item.id);
        if (!safe_id(e.item.id)) continue;
        foil_json_string(foil_json_member(g, "name"), e.item.name, sizeof e.item.name);
        snprintf(e.item.system, sizeof e.item.system, "%s", engine->id);
        snprintf(e.item.file, sizeof e.item.file, "%s", file);
        if (!e.item.name[0]) snprintf(e.item.name, sizeof e.item.name, "%.*s", (int) sizeof e.item.name - 1, file);
        e.item.size = (uint32_t) size;
        e.item.year = (uint16_t) foil_json_number(foil_json_member(g, "year"));
        e.item.players = (uint8_t) foil_json_number(foil_json_member(g, "players"));
        e.item.rating = (uint8_t) foil_json_number(foil_json_member(g, "rating"));
        entries[(*count)++] = e;
    }
}

static int by_name(const void *a, const void *b)
{
    return strcmp(((const struct foil_entry *) a)->item.name, ((const struct foil_entry *) b)->item.name);
}

static bool hash_bytes(const char *hex, uint8_t out[32])
{
    if (strlen(hex) != 64 || strspn(hex, "0123456789abcdefABCDEF") != 64) return false;
    for (int i = 0; i < 32; i++) {
        const char two[3] = {hex[i * 2], hex[i * 2 + 1], 0};
        out[i] = (uint8_t) strtoul(two, NULL, 16);
    }
    return true;
}

static foil_update_t upd = {.progress = -1};
static bool upd_wanted, upd_get;
static int64_t upd_asked_at;
#ifndef UPDATE_LATE_MS
#define UPDATE_LATE_MS 20000 /* nobody watches a check for longer than this */
#endif

/* Whether `a` comes after `b`, number by number: 0.2.9 is before 0.2.10. */
static bool is_later(const char *a, const char *b)
{
    for (;;) {
        char *a_end, *b_end;
        const unsigned long x = strtoul(a, &a_end, 10), y = strtoul(b, &b_end, 10);
        if (x != y) return x > y;
        if (*a_end != '.' || *b_end != '.') return *a_end == '.' && *b_end != '.';
        a = a_end + 1;
        b = b_end + 1;
    }
}

/* `fetching`: asked again right before or between downloads, which go on. */
static void scan_firmware(const char *json, bool fetching)
{
    foil_update_t found = {.ready = true, .progress = fetching ? 0 : -1};
    for (const char *g = foil_json_first(foil_json_member(json, "homebrew")); g; g = foil_json_next(g)) {
        char text[64], board[64], chip[32];
        foil_json_string(foil_json_member(g, "platform"), text, sizeof text);
        if (strcmp(text, PLATFORM)) continue;
        foil_json_string(foil_json_member(g, "kind"), text, sizeof text);
        if (strcmp(text, "firmware")) continue;
        foil_json_string(foil_json_member(g, "board"), board, sizeof board);
        foil_json_string(foil_json_member(g, "chip"), chip, sizeof chip);
        if (board[0] ? strcmp(board, FOIL_BOARD) != 0 : strcmp(chip, FOIL_CHIP) != 0) continue;
        foil_json_string(foil_json_member(g, "id"), found.id, sizeof found.id);
        foil_json_string(foil_json_member(g, "version"), found.version, sizeof found.version);
        foil_json_string(foil_json_member(g, "hash"), found.sha, sizeof found.sha);
        found.size = (uint32_t) foil_json_number(foil_json_member(g, "size"));
        foil_changes_take(foil_json_member(g, "changes"));
        found.available = found.id[0] && is_later(found.version, FOIL_VERSION);
        break;
    }
    lock();
    if (fetching || (upd.progress < 0 && !upd.staged)) upd = found;
    else upd.checking = false; /* what is here already stays, and the question is answered all the same */
    unlock();
}

static bool sounds(const char *ending)
{
    static const char *const ENDS[] = {".opus", ".mp3", ".flac", ".wav"};
    for (size_t i = 0; i < sizeof ENDS / sizeof *ENDS; i++) {
        if (!strcasecmp(ending, ENDS[i])) return true;
    }
    return false;
}

/* The hub's games for this kind of device, or its apps, or its songs, as `system` says: all are in the one answer. The system itself is in it too,
 * and none of them: it is got in the settings. */
static void add_apps(const char *json, const char *system, struct foil_entry *entries, int *count)
{
    const bool songs = !strcmp(system, SONGS), plays = !strcmp(system, PLAYS), apps = !strcmp(system, APPS);
    for (const char *g = foil_json_first(foil_json_member(json, "homebrew")); g && *count < STORE_MAX; g = foil_json_next(g)) {
        struct foil_entry e = {0};
        char text[140], hash[70];
        foil_json_string(foil_json_member(g, "platform"), text, sizeof text);
        if (strcmp(text, PLATFORM)) continue;
        foil_json_string(foil_json_member(g, "id"), e.item.id, sizeof e.item.id);
        if (!is_homebrew(e.item.id) || !safe_id(e.item.id)) continue;
        foil_json_string(foil_json_member(g, "kind"), text, sizeof text);
        const bool foil = !strcmp(text, "foil"), song = !strcmp(text, "music");
        const char *ending = foil ? ".foil" : ".wasm";
        if (song != songs || (!foil && !song && strcmp(text, "wasm"))) continue;
        /* One that says which chip it is for is for no other: the tablet's games do not fit on a round glass. */
        char chip[32] = "";
        foil_json_string(foil_json_member(g, "chip"), chip, sizeof chip);
        if (chip[0] && strcmp(chip, FOIL_CHIP)) continue;
        /* A cartridge is a game; a .foil is an app, and says what it is for. */
        foil_json_string(foil_json_member(g, "category"), text, sizeof text);
        if (!song && (foil ? plays : apps)) continue;
        e.item.shelf = (uint8_t) (foil ? foil_shelf_of(text) : FOIL_SHELVES);
        e.item.kind = song ? FOIL_KIND_SONG : FOIL_KIND_HOMEBREW;
        const long long size = foil_json_number(foil_json_member(g, "size"));
        if (size <= 0 || size > (foil ? INT32_MAX : song ? SONG_MAX : APP_MAX)) continue; /* a file here is read with a long; whether it fits is asked when it is fetched */
        foil_json_string(foil_json_member(g, "hash"), hash, sizeof hash);
        if (!hash_bytes(hash, e.item.sha)) continue;
        foil_json_string(foil_json_member(g, "file_name"), text, sizeof text);
        const char *dot = strrchr(text, '.');
        if (dot && song && sounds(dot)) ending = dot;
        if (!dot || !safe_name(text) || strcasecmp(dot, ending)) continue;
        /* Half of all cartridges are called cart.wasm; the id keeps them apart. */
        snprintf(e.item.file, sizeof e.item.file, "%.*s-%.6s%s", dot - text > 80 ? 80 : (int) (dot - text), text, strchr(e.item.id, '-') + 1, ending);
        foil_json_string(foil_json_member(g, "name"), e.item.name, sizeof e.item.name);
        if (!e.item.name[0]) snprintf(e.item.name, sizeof e.item.name, "%.*s", (int) sizeof e.item.name - 1, text);
        snprintf(e.item.system, sizeof e.item.system, song ? SONGS : HOMEBREW);
        e.item.size = (uint32_t) size;
        foil_json_string(foil_json_member(g, "released_at"), text, sizeof text);
        int y = 0, m = 0, d = 0;
        if (sscanf(text, "%4d-%2d-%2d", &y, &m, &d) == 3) e.day = y * 10000 + m * 100 + d, e.item.year = (uint16_t) y;
        const char *votes = foil_json_member(g, "votes");
        e.likes = (int) (foil_json_number(foil_json_member(votes, "up")) - foil_json_number(foil_json_member(votes, "down")));
        entries[(*count)++] = e;
    }
}

static int by_likes(const void *a, const void *b)
{
    const int more = ((const struct foil_entry *) b)->likes - ((const struct foil_entry *) a)->likes;
    return more ? more : by_name(a, b);
}

static int by_day(const void *a, const void *b)
{
    const int newer = ((const struct foil_entry *) b)->day - ((const struct foil_entry *) a)->day;
    return newer ? newer : by_name(a, b);
}

/* A query as part of a URL: whatever is not a plain letter or digit goes as %XX. */
void url_words(const char *in, char *out, size_t size)
{
    size_t n = 0;
    for (; *in && n + 4 < size; in++) {
        if (isalnum((unsigned char) *in)) out[n++] = *in;
        else n += (size_t) snprintf(out + n, 4, "%%%02X", (unsigned char) *in);
    }
    out[n] = 0;
}

/* ------------------------------------------------------------------ kept lists */

#define KEPT_MAGIC 0x344c5346u /* "FSL4" */
#define KEPT_FOR_S (30 * 60)
#define CLOCK_SET 1735689600 /* 2025: before that the clock was never set and no age is known */

/* Then each game: its numbers as in kept_game_t and four words, each with its end. */
typedef struct {
    uint32_t magic;
    int32_t total, count;
    int32_t lang; /* the hub's words come in the language asked for */
    int64_t at;
    char etag[ETAG_MAX]; /* of the first page, which also says how many there are in all */
} kept_head_t;
typedef struct {
    uint32_t size;
    uint16_t year;
    uint8_t players, rating;
    uint8_t kind, shelf, sha[32];
} kept_game_t;

/* Is it a list of everything, page after page, or only the head of one? The tablet has the pages to look through. */
static bool is_shelf(foil_order_t order)
{
#ifdef FOIL_TABLET
    return order == FOIL_BY_RATING;
#else
    return order != FOIL_BY_NAME;
#endif
}

static void kept_path(char *out, size_t size, const char *system, foil_order_t order)
{
    snprintf(out, size, "%s/config/shop-%s-%d.bin", port_home_dir(), strcmp(system, "*") ? system : "all", (int) order);
}

static int64_t clock_now(void) { return time(NULL) >= CLOCK_SET ? time(NULL) : 0; }

static void keep_list(const char *system, foil_order_t order, const struct foil_entry *entries, int count, int total, int lang, const char *etag)
{
    enum { WORDS = sizeof entries->item.id + sizeof entries->item.name + sizeof entries->item.system + sizeof entries->item.file };
    uint8_t *out = malloc(sizeof(kept_head_t) + (size_t) count * (sizeof(kept_game_t) + WORDS)), *p = out;
    if (!out) return;
    kept_head_t head = {.magic = KEPT_MAGIC, .total = total, .count = count, .lang = lang, .at = clock_now()};
    snprintf(head.etag, sizeof head.etag, "%s", etag);
    memcpy(p, &head, sizeof head);
    p += sizeof head;
    for (int i = 0; i < count; i++) {
        const foil_store_item_t *g = &entries[i].item;
        kept_game_t numbers = {.size = g->size, .year = g->year, .players = g->players, .rating = g->rating, .kind = g->kind, .shelf = g->shelf};
        memcpy(numbers.sha, g->sha, sizeof numbers.sha);
        memcpy(p, &numbers, sizeof numbers);
        p += sizeof numbers;
        const char *const words[4] = {g->id, g->name, g->system, g->file};
        for (int w = 0; w < 4; w++) {
            const size_t n = strlen(words[w]) + 1;
            memcpy(p, words[w], n);
            p += n;
        }
    }
    char path[200];
    kept_path(path, sizeof path, system, order);
    foil_write_file(path, out, (size_t) (p - out));
    free(out);
}

/* The hub says the kept list still holds: it is as good as new. */
static void keep_on(const char *system, foil_order_t order)
{
    char path[200];
    kept_head_t head;
    kept_path(path, sizeof path, system, order);
    FILE *f = fopen(path, "r+b");
    if (!f) return;
    if (fread(&head, sizeof head, 1, f) == 1 && head.magic == KEPT_MAGIC && fseek(f, 0, SEEK_SET) == 0) {
        head.at = clock_now();
        fwrite(&head, sizeof head, 1, f);
    }
    fclose(f);
}

static void kept_etag(const char *system, foil_order_t order, char etag[ETAG_MAX])
{
    char path[200];
    kept_head_t head;
    kept_path(path, sizeof path, system, order);
    FILE *f = fopen(path, "rb");
    if (!f) return;
    if (fread(&head, sizeof head, 1, f) == 1 && head.magic == KEPT_MAGIC && head.lang == foil_settings.lang)
        snprintf(etag, ETAG_MAX, "%.*s", ETAG_MAX - 1, head.etag);
    fclose(f);
}

/* One word out of a kept list. False when it does not end before the file does, or is too long. */
static bool word(const uint8_t **p, const uint8_t *end, char *out, size_t size)
{
    const uint8_t *stop = memchr(*p, 0, (size_t) (end - *p));
    const size_t n = stop ? (size_t) (stop - *p) + 1 : 0;
    if (!n || n > size) return false;
    memcpy(out, *p, n);
    *p = stop + 1;
    return true;
}

/* NULL when none is kept or the file is not whole. */
static struct foil_entry *kept_list(const char *system, foil_order_t order, kept_head_t *head)
{
    char path[200];
    kept_path(path, sizeof path, system, order);
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    struct foil_entry *entries = NULL;
    uint8_t *text = NULL;
    fseek(f, 0, SEEK_END);
    const long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    bool good = size >= (long) sizeof *head && size < 256 * 1024 && (text = malloc((size_t) size)) && fread(text, 1, (size_t) size, f) == (size_t) size;
    fclose(f);
    if (good) memcpy(head, text, sizeof *head);
    good = good && head->magic == KEPT_MAGIC && head->count >= 0 && head->count <= STORE_MAX &&
           (entries = calloc((size_t) head->count + 1, sizeof *entries));
    const uint8_t *p = text + sizeof *head, *end = text + size;
    for (int i = 0; good && i < head->count; i++) {
        foil_store_item_t *g = &entries[i].item;
        kept_game_t numbers;
        good = end - p > (long) sizeof numbers;
        if (!good) break;
        memcpy(&numbers, p, sizeof numbers);
        p += sizeof numbers;
        g->size = numbers.size, g->year = numbers.year, g->players = numbers.players, g->rating = numbers.rating, g->kind = numbers.kind, g->shelf = numbers.shelf;
        memcpy(g->sha, numbers.sha, sizeof g->sha);
        good = word(&p, end, g->id, sizeof g->id) && word(&p, end, g->name, sizeof g->name) &&
               word(&p, end, g->system, sizeof g->system) && word(&p, end, g->file, sizeof g->file) && safe_id(g->id) && safe_name(g->file);
    }
    free(text);
    if (!good) {
        free(entries);
        return NULL;
    }
    return entries;
}

static bool grown_old(int64_t at)
{
    const int64_t now = time(NULL);
    return now >= CLOCK_SET && (now - at > KEPT_FOR_S || at > now);
}

/* Lock held. */
static void drop_newer(void)
{
    free(net.newer);
    net.newer = NULL;
}

void forget_lists(void)
{
    static const char *const ALL[] = {"gb", "gbc", "nes", "gba", "snes", "sms", "gg", "pce", "lynx", HOMEBREW, PLAYS, APPS, SONGS, "*"};
    char path[200];
    drop_newer();
    net.look_wanted = false;
    homebrew_path(path, sizeof path);
    remove(path);
    for (size_t i = 0; i < sizeof ALL / sizeof *ALL; i++) {
        for (int order = FOIL_BY_NAME; order <= FOIL_BY_AGE; order++) {
            kept_path(path, sizeof path, ALL[i], (foil_order_t) order);
            remove(path);
        }
    }
}

static bool same_games(const struct foil_entry *a, int a_count, const struct foil_entry *b, int b_count)
{
    if (a_count != b_count) return false;
    for (int i = 0; i < a_count; i++) {
        const foil_store_item_t *x = &a[i].item, *y = &b[i].item;
        if (strcmp(x->id, y->id) || strcmp(x->name, y->name) || strcmp(x->file, y->file) || x->size != y->size || x->year != y->year ||
            x->players != y->players || x->rating != y->rating || x->kind != y->kind || x->shelf != y->shelf || memcmp(x->sha, y->sha, sizeof x->sha)) return false;
    }
    return true;
}

/* The names holding `words`, small and capital Latin letters alike. */
static int only(struct foil_entry *entries, int count, const char *words)
{
    int left = 0;
    for (int i = 0; i < count; i++) {
        bool found = !words[0];
        for (const char *at = entries[i].item.name; *at && !found; at++) found = !strncasecmp(at, words, strlen(words));
        if (found) entries[left++] = entries[i];
    }
    return left;
}

/* What each app is for, a file name and its shelf a line: those that are here are told by it what they are. */
static void keep_shelves(const char *json)
{
    struct foil_entry *apps = calloc(STORE_MAX, sizeof *apps);
    char path[200], *text = apps ? malloc(STORE_MAX * (sizeof apps->item.file + 3) + 1) : NULL;
    size_t n = 0;
    int count = 0;
    if (text) add_apps(json, APPS, apps, &count);
    for (int i = 0; i < count; i++) if (apps[i].item.shelf < FOIL_SHELVES) n += (size_t) sprintf(text + n, "%s\t%d\n", apps[i].item.file, apps[i].item.shelf);
    if (text) {
        snprintf(path, sizeof path, "%s/config/apps.txt", port_home_dir());
        foil_write_file(path, text, n);
    }
    free(text);
    free(apps);
    /* Until 0.2.65 each of those had a list of its own. */
    static const char *const GONE[] = {"aplay", "alearn", "atool", "apet", "aseek", "amedia", "alife"};
    for (size_t i = 0; i < sizeof GONE / sizeof *GONE; i++)
        for (int order = FOIL_BY_NAME; order <= FOIL_BY_AGE; order++) kept_path(path, sizeof path, GONE[i], (foil_order_t) order), remove(path);
}

/* Asks for every app there is, or every song. One answer is all three of the lists, so all three are kept from it. */
static int ask_apps(const call_t *c, const char *system, char etag[ETAG_MAX], struct foil_entry *entries, int *count, bool *understood, int lang)
{
    answer_t a = {.epoch = c->epoch};
    const int status = hub_get_newer(c, "/api/homebrew", etag, collect, stop_stale, &a);
    *understood = status != 200 || (a.length && foil_json_member(a.text, "homebrew"));
    lock();
    const bool ours = c->epoch == net.epoch;
    unlock();
    if (status == 200 && *understood && ours) {
        static int (*const ORDER[])(const void *, const void *) = {by_name, by_likes, by_day};
        char path[200];
        add_apps(a.text, system, entries, count);
        keep_shelves(a.text);
        scan_firmware(a.text, false);
        homebrew_path(path, sizeof path);
        foil_write_file(path, a.text, a.length);
        for (int order = FOIL_BY_AGE; order >= FOIL_BY_NAME; order--) {
            qsort(entries, (size_t) *count, sizeof *entries, ORDER[order]);
            keep_list(system, (foil_order_t) order, entries, !is_shelf((foil_order_t) order) || *count < APP_SHELF ? *count : APP_SHELF, *count, lang, etag);
        }
    }
    free(a.text);
    return status;
}

/* Homebrew among the games of a search through everything: from the kept list, or asked for when there is none. */
static void find_apps(const call_t *c, const char *words, struct foil_entry *entries, int *count)
{
    kept_head_t head;
    struct foil_entry *apps = kept_list(HOMEBREW, FOIL_BY_NAME, &head);
    int n = apps ? head.count : 0;
    if (!apps && (apps = calloc(STORE_MAX, sizeof *apps))) {
        char etag[ETAG_MAX] = "";
        bool understood;
        ask_apps(c, HOMEBREW, etag, apps, &n, &understood, foil_settings.lang);
    }
    n = apps ? only(apps, n, words) : 0;
    for (int i = 0; i < n && *count < STORE_MAX; i++) entries[(*count)++] = apps[i];
    free(apps);
}

/* `behind`: a kept list is on the screen. It stays whatever comes of this. */
static void load_list(bool behind)
{
    const call_t c = call_now();
    char system[8], words[64], query[200];
    lock();
    const foil_order_t order = net.shop_order;
    snprintf(system, sizeof system, "%s", net.shop_system);
    snprintf(words, sizeof words, "%s", net.shop_query);
    const bool shown = net.count > 0, apps = of_apps(system), known = !strcmp(net.saved.platform, PLATFORM);
    if (apps && !known) {
        /* The hub would answer with the apps of what it takes this device for. */
        net.store = FOIL_STORE_FAILED;
        say("Pair with the hub again to get homebrew.");
        unlock();
        return;
    }
    unlock();
    const int lang = foil_settings.lang;
    char etag[ETAG_MAX] = "", next[ETAG_MAX] = "";
    if (shown && !words[0]) kept_etag(system, order, etag);
    if (!system[0]) {
        /* Nothing is picked yet: the store opens on its systems and asks when one is chosen. */
        lock();
        if (c.epoch == net.epoch && !behind) net.store = FOIL_STORE_IDLE;
        unlock();
        return;
    }
    url_words(words, query, sizeof query);
    struct foil_entry *entries = calloc(STORE_MAX, sizeof *entries);
    answer_t a = {.epoch = c.epoch};
    int count = 0, status = entries ? 200 : 0, total = 0;
    bool understood = true;
    if (apps && entries) {
        status = ask_apps(&c, system, etag, entries, &count, &understood, lang);
        if (order != FOIL_BY_NAME) qsort(entries, (size_t) count, sizeof *entries, order == FOIL_BY_AGE ? by_day : by_likes);
        count = only(entries, count, words);
        total = count;
        if (is_shelf(order) && count > APP_SHELF) count = APP_SHELF;
    }
    for (int page = 1; !apps && status == 200 && count < STORE_MAX; page++) {
        char path[360];
        /* A shelf is the head of one answer, in the hub's own order. */
        if (is_shelf(order)) snprintf(path, sizeof path, "/api/retro/games?system=%s&sort=%s&pageSize=%d", system, order == FOIL_BY_RATING ? "rating" : "added", SHELF * 2);
        /* "*" is every system; only games this device has an engine for are kept either way. */
        else if (!strcmp(system, "*")) snprintf(path, sizeof path, "/api/retro/games?q=%s&sort=name&page=%d&pageSize=%d", query, page, PAGE_SIZE);
        else snprintf(path, sizeof path, "/api/retro/games?system=%s&q=%s&sort=%s&page=%d&pageSize=%d", system, query, order == FOIL_BY_AGE ? "added" : "name", page, PAGE_SIZE);
        a.length = 0;
        status = hub_get_newer(&c, path, page == 1 ? etag : next, collect, stop_stale, &a);
        next[0] = 0;
        if (status != 200) break;
        understood = a.length && foil_json_member(a.text, "games");
        if (!understood) break;
        add_games(a.text, entries, &count);
        total = (int) foil_json_number(foil_json_member(a.text, "total"));
        if (is_shelf(order)) {
            if (count > SHELF) count = SHELF;
            break;
        }
        if (page * PAGE_SIZE >= total) break;
    }
    free(a.text);
    if (words[0] && !strcmp(system, "*") && status == 200 && understood && known) find_apps(&c, words, entries, &count);
    if (entries && order == FOIL_BY_NAME) qsort(entries, (size_t) count, sizeof *entries, by_name);

    lock();
    const bool good = status == 200 && understood, same = status == 304, ours = c.epoch == net.epoch;
    net.lists_sent += good;
    net.lists_same += same;
    unlock();
    for (int each = FOIL_BY_NAME; same && ours && each <= FOIL_BY_AGE; each++) {
        if (apps || each == (int) order) keep_on(system, (foil_order_t) each);
    }
    if (good && ours && !words[0] && !apps) {
        keep_list(system, order, entries, count, total, lang, etag);
        /* Asked for by hand, the shelves of the same games are to be new too. */
        for (int shelf = FOIL_BY_RATING; shown && !behind && order == FOIL_BY_NAME && shelf <= FOIL_BY_AGE; shelf++) {
            char path[200];
            kept_path(path, sizeof path, system, (foil_order_t) shelf);
            remove(path);
        }
    }

    lock();
    if (c.epoch != net.epoch) {
        free(entries);
        if (good) forget_lists(); /* the hub was dropped while its list was being written */
    } else if (strcmp(system, net.shop_system) || strcmp(words, net.shop_query) || order != net.shop_order) {
        free(entries); /* another list was opened meanwhile */
    } else if (behind) {
        if (good && net.store == FOIL_STORE_READY && (net.total != total || !same_games(entries, count, net.entries, net.count))) {
            drop_newer();
            net.newer = entries;
            net.newer_count = count;
            net.newer_total = total;
        } else {
            free(entries);
            if (status == 401 || status == 403) refused(status);
        }
    } else if (same) {
        free(entries);
        net.store = FOIL_STORE_READY;
        net.error[0] = 0;
    } else if (good) {
        drop_newer();
        free(net.entries);
        net.entries = entries;
        net.count = count;
        net.total = total;
        net.store = FOIL_STORE_READY;
        net.hub = FOIL_HUB_READY;
        net.error[0] = 0;
    } else {
        free(entries);
        net.store = FOIL_STORE_FAILED;
        /* A hub without a retro folder answers 404: paired all the same. */
        if (status == 404 && apps) say("The hub has no homebrew ready.");
        else if (status == 404) say("The hub has no retro games ready.");
        else if (status == 200) say(SAY_BROKEN);
        else refused(status);
    }
    unlock();
}

typedef struct {
    call_t call;
    FILE *file;
    foil_behind_t *behind;
    uint32_t size, received;
    int64_t disk; /* time spent writing */
    foil_sha256_t sum;
    bool disk_full;
} fetch_t;

/* Behind the caller's back where there is room for that. Both count their own time. */
static bool put_down(foil_behind_t *behind, FILE *file, const uint8_t *data, size_t size, int64_t *disk)
{
    if (behind) return foil_behind_put(behind, data, size);
    const int64_t began = port_us();
    const bool good = fwrite(data, 1, size, file) == size;
    *disk += port_us() - began;
    return good;
}

static bool store_piece(void *ctx, const uint8_t *data, size_t size)
{
    fetch_t *f = ctx;
    if (size > f->size - f->received) return false;
    if (!put_down(f->behind, f->file, data, size, &f->disk)) {
        f->disk_full = true;
        return false;
    }
    f->received += (uint32_t) size;
    foil_sha256_add(&f->sum, data, size);
    lock();
    net.progress = (int) ((uint64_t) f->received * 100 / f->size);
    unlock();
    return true;
}

/* Where a slow download was slow, kept on the device: the whole time, and how much of it went into writing. */
static void note_speed(const char *what, uint32_t size, int64_t all_us, int64_t disk_us)
{
    char path[200];
    struct stat st;
    snprintf(path, sizeof path, "%s/config/speed.log", port_data_dir());
    FILE *f = fopen(path, stat(path, &st) == 0 && st.st_size > 4096 ? "w" : "a");
    printf("SPEED %s bytes=%u ms=%lld disk_ms=%lld\n", what, (unsigned) size, (long long) all_us / 1000, (long long) disk_us / 1000);
    if (!f) return;
    fprintf(f, "%s %s bytes=%u ms=%lld disk_ms=%lld\n", FOIL_VERSION, what, (unsigned) size, (long long) all_us / 1000, (long long) disk_us / 1000);
    fclose(f);
}

/* An app that is here is brought up to date where it is; anything else goes where the owner wants it. */
static bool on_card(const foil_store_item_t *item, int place)
{
    char path[340];
    struct stat st;
    for (int card = 0; card < 2 && item->kind == FOIL_KIND_HOMEBREW; card++) {
        const char *home = foil_games_home(card);
        snprintf(path, sizeof path, "%s/games/%s", home ? home : "/gone", item->file);
        if (stat(path, &st) == 0) return card != 0;
    }
    return place ? place == 2 : foil_store_to_card();
}

bool foil_store_to_card(void)
{
#ifdef FOIL_TABLET
    /* A card that is in is where things go until someone says otherwise, and without one the device takes them. */
    return foil_settings.place != 1 && port_card_dir();
#else
    return foil_settings.place == 2;
#endif
}

/* The sum of an app as it came, so that a newer one is known by it. */
static void sum_path(const char *file, char *out, size_t size) { snprintf(out, size, "%s/info/%s.sum", port_data_dir(), file); }

static bool stop_fetch(void *ctx)
{
    fetch_t *f = ctx;
    lock();
    const bool stop = net.cancel || f->call.epoch != net.epoch;
    unlock();
    return stop;
}

/* A way that broke off is taken again behind what has come. Between two tries the thread goes round, or a network
 * that was lost would never be joined again. */
#define FETCH_TRIES 4 /* that bring nothing new */
#define FETCH_MOST 60
#ifndef FETCH_PAUSE_MS
#define FETCH_PAUSE_MS 3000
#endif
/* Without a network for this long it is given up. */
#define FETCH_LATE_MS (40 * FETCH_PAUSE_MS)
static FOIL_FAR struct {
    bool on, card;
    struct foil_entry e;
    fetch_t f;
    char etag[ETAG_MAX];
    int vain, all;
    int64_t next_at, late_at;
} way;

static bool fetch_waits(const fetch_t *f, int said, bool broken)
{
    const int64_t now = port_us();
    if (f->disk_full || broken || (said >= 400 && said < 500 && said != 408 && said != 416 && said != 429)) return false;
    /* Without a network from the start there is nothing to wait for. */
    if (!f->received && !said && foil_wifi_state() != FOIL_WIFI_UP) return false;
    if (way.vain >= FETCH_TRIES || way.all >= FETCH_MOST) return false;
    way.next_at = now + FETCH_PAUSE_MS * 1000LL;
    way.late_at = now + FETCH_LATE_MS * 1000LL;
    return true;
}

/* Whether a try is due. One that waits for the network too long is tried once more, and that ends it. */
static bool fetch_due(void)
{
    const int64_t now = port_us();
    if (!way.on || stop_fetch(&way.f)) return true;
    lock();
    const bool resting = net.resting;
    unlock();
    if (resting) way.late_at = now + FETCH_LATE_MS * 1000LL; /* a game has the memory; it goes on after that */
    if (now < way.next_at) return false;
    if (foil_wifi_state() == FOIL_WIFI_UP) return true;
    if (now < way.late_at) return false;
    way.vain = FETCH_TRIES;
    return true;
}

static void fetch(void)
{
    if (!way.on) {
        memset(&way, 0, sizeof way);
        lock();
        way.e = net.entries[net.getting];
        way.card = net.to_card;
        unlock();
        way.f = (fetch_t) {.call = call_now(), .size = way.e.item.size};
        foil_sha256_begin(&way.f.sum);
        way.on = true;
    }
    const struct foil_entry e = way.e;

    char path[120], game[340], part[350], side[350];
    const bool song = e.item.kind == FOIL_KIND_SONG, app = song || e.item.kind == FOIL_KIND_HOMEBREW;
    const char *const folder = song ? "music" : "games";
    snprintf(path, sizeof path, app ? "/api/homebrew/%s/download" : "/api/retro/games/%s/rom", e.item.id);
    const bool card = way.card;
    const char *home = foil_games_home(card);
    snprintf(game, sizeof game, "%s/%s", home ? home : "/gone", folder);
    if (song && home) mkdir(game, 0777);
    snprintf(game, sizeof game, "%s/%s/%s", home ? home : "/gone", folder, e.item.file);
    snprintf(part, sizeof part, "%s.part", game);
    snprintf(side, sizeof side, "%s.name", game);

    fetch_t *const f = &way.f;
    const uint32_t from = f->received;
    f->file = stop_fetch(f) ? NULL : fopen(part, from ? "ab" : "wb");
    int status = 0;
    bool done = false, other = false, lost = false;
    if (f->file && from && (fseek(f->file, 0, SEEK_END) != 0 || ftell(f->file) != (long) from)) {
        /* What is here is not what was counted, on a card that was changed for instance: all of it again. */
        fclose(f->file);
        f->file = NULL;
        lost = true;
    } else if (f->file) {
        const int64_t began = port_us();
        f->disk = 0;
        f->behind = foil_behind_begin(f->file);
        hub_get_from(&f->call, path, from, way.etag, &status, store_piece, stop_fetch, f);
        const bool written = !f->behind || foil_behind_end(f->behind, &f->disk);
        f->behind = NULL;
        const bool closed = fclose(f->file) == 0 && written;
        f->file = NULL;
        note_speed(e.item.file, f->received - from, port_us() - began, f->disk);
        if (!closed) f->disk_full = true;
        /* Anything but the rest of this very file, and it begins anew. */
        lost = from && (status == 200 || status == 416);
        done = closed && status == (from ? 206 : 200) && f->received == f->size;
        if (done && app) {
            uint8_t sum[32];
            foil_sha256_end(&f->sum, sum);
            other = memcmp(sum, e.item.sha, sizeof sum) != 0;
            done = !other;
        }
    } else {
        f->disk_full = true; /* or given up before it began, which is checked first below */
    }
    /* A game has no sum to tell two halves of different files by: without a mark of its own it comes in one go. */
    if (lost || !f->received || (!done && !app && !way.etag[0])) {
        f->received = 0;
        way.etag[0] = 0;
        foil_sha256_begin(&f->sum);
        lock();
        net.progress = 0;
        unlock();
    }
    way.vain = f->received > from ? 0 : way.vain + 1;
    way.all++;
    if (!done && !stop_fetch(f) && fetch_waits(f, status, other)) return;
    way.on = false;
    const bool cancelled = stop_fetch(f);
    if (done && !cancelled) {
        /* The name goes first: a scan must never see the game without it. FAT cannot rename over a file. A song has its
           own inside. */
        if (!song) foil_write_file(side, e.item.name, strlen(e.item.name));
        remove(game);
        done = rename(part, game) == 0;
        struct stat st;
        if (!done && stat(game, &st) != 0) remove(side);
        if (done && e.item.kind == FOIL_KIND_HOMEBREW) {
            char kept[260];
            snprintf(kept, sizeof kept, "%s/info", port_data_dir());
            mkdir(kept, 0777); /* the first time there is none */
            sum_path(e.item.file, kept, sizeof kept);
            foil_write_file(kept, e.item.sha, sizeof e.item.sha);
        }
    }
    if (!done || cancelled) remove(part);
    else {
        /* One game, one place: fetched anew, it has moved. */
        const char *before = foil_games_home(!card);
        if (card) foil_card_used();
        if (before) {
            snprintf(game, sizeof game, "%s/%s/%s", before, folder, e.item.file);
            snprintf(side, sizeof side, "%s.name", game);
            remove(game);
            remove(side);
        }
    }

    bool kept = false;
    lock();
    if (done && !cancelled) {
        kept = true;
        net.arrivals++;
        keep(net.arrived, sizeof net.arrived, e.item.file);
        net.progress = 100;
    } else if (!cancelled) {
        if (f->disk_full) say("It could not be saved. Please check the storage.");
        else if (status == 401 || status == 403) hub_fails(FOIL_HUB_DENIED, SAY_DENIED);
        else if (other) say("The file was damaged and removed. Please get it again.");
        else if (status == 404) say("The hub no longer has this game. Please refresh the list.");
        else say("The download did not finish. Please try again.");
    }
    net.getting = -1;
    net.cancel = false;
    unlock();
    if (kept && !song) foil_about_keep(e.item.file);
}

void step_store(void)
{
    /* Nothing may touch the network before there is one: the board's stack is not even up. */
    const foil_wifi_state_t wifi = foil_wifi_state();
    lock();
    const bool list = net.list_wanted && wifi != FOIL_WIFI_JOINING && !way.on; /* the one being fetched is in the old list */
    if (list) {
        net.list_wanted = false;
        if (wifi != FOIL_WIFI_UP) {
            net.store = FOIL_STORE_FAILED;
            say(SAY_OFFLINE);
        }
    }
    unlock();
    if (list && wifi == FOIL_WIFI_UP) load_list(false);

    lock();
    const bool get = net.getting >= 0, given_up = net.cancel;
    unlock();
    if (get) {
        foil_net_use();
        if (foil_wifi_state() == FOIL_WIFI_JOINING && !given_up) return;
        if (fetch_due()) fetch();
        return;
    }

    lock();
    const bool look = net.look_wanted && !net.list_wanted && wifi == FOIL_WIFI_UP && net.hub == FOIL_HUB_READY;
    if (look) net.look_wanted = false;
    unlock();
    if (look) load_list(true);
}

/* Lock held. Whatever is running for the old state gives up. */
void interrupt(void)
{
    if (net.getting >= 0) net.cancel = true;
}

static void open_list(const char *system, const char *query, foil_order_t order)
{
    kept_head_t head = {0};
    lock();
    const bool free_now = net.getting < 0 && net.saved.token[0];
    unlock();
    /* All of the homebrew is in its list, so that is searched right here. */
    const char *words = query ? query : "";
    const bool apps = of_apps(system);
    struct foil_entry *kept = free_now && (apps || !words[0]) ? kept_list(system, order, &head) : NULL;
    /* That there was nothing is not kept to: what was put in the hub since would stay unseen for as long. */
    if (kept && !head.count) free(kept), kept = NULL;
    if (kept && words[0]) head.total = head.count = only(kept, head.count, words);
    /* A shelf that is not here waits for the network with nothing changed. */
    if (!kept && order != FOIL_BY_NAME && foil_wifi_state() != FOIL_WIFI_UP) return;
    lock();
    if (net.getting < 0) {
        drop_newer();
        net.look_wanted = false;
        keep(net.shop_system, sizeof net.shop_system, system);
        keep(net.shop_query, sizeof net.shop_query, query ? query : "");
        net.shop_order = order;
        net.count = net.total = 0;
        if (kept) {
            free(net.entries);
            net.entries = kept;
            net.count = head.count;
            net.total = head.total;
            net.store = FOIL_STORE_READY;
            net.list_wanted = false;
            net.look_wanted = (grown_old(head.at) || head.lang != foil_settings.lang) && !words[0];
            net.error[0] = 0;
            kept = NULL;
        } else if (net.saved.token[0]) {
            net.list_wanted = true;
            net.store = FOIL_STORE_LOADING;
            net.error[0] = 0;
        }
    }
    unlock();
    free(kept);
}

#ifdef FOIL_TABLET
int hub_games(const char *json, foil_store_item_t *out, int most)
{
    struct foil_entry *entries = calloc(STORE_MAX, sizeof *entries);
    int count = 0;
    if (!entries) return 0;
    add_games(json, entries, &count);
    if (count > most) count = most;
    for (int i = 0; i < count; i++) out[i] = entries[i].item;
    free(entries);
    return count;
}

bool hub_store_lay(const foil_store_item_t *items, int count)
{
    struct foil_entry *entries = calloc((size_t) count, sizeof *entries);
    if (!entries) return false;
    for (int i = 0; i < count; i++) entries[i].item = items[i];
    lock();
    const bool good = net.getting < 0;
    if (good) {
        drop_newer();
        free(net.entries);
        net.entries = entries;
        net.count = net.total = count;
        net.store = FOIL_STORE_READY;
        net.list_wanted = net.look_wanted = false;
        net.error[0] = 0;
        entries = NULL;
        /* No system is chosen by it, so the store itself starts from its first page again. */
        net.shop_system[0] = net.shop_query[0] = 0;
        net.shop_order = FOIL_BY_NAME;
    }
    unlock();
    free(entries);
    return good;
}
#endif

bool foil_store_repair(void)
{
    lock();
    const bool repair = net.saved.token[0] && strcmp(net.saved.platform, PLATFORM);
    unlock();
    return repair;
}

void foil_store_asked(int *sent, int *same)
{
    lock();
    *sent = net.lists_sent;
    *same = net.lists_same;
    unlock();
}

bool foil_store_settle(void)
{
    lock();
    const bool settle = net.newer && net.getting < 0 && net.store == FOIL_STORE_READY;
    if (settle) {
        free(net.entries);
        net.entries = net.newer;
        net.count = net.newer_count;
        net.total = net.newer_total;
        net.newer = NULL;
    }
    unlock();
    return settle;
}

void foil_store_open(const char *system, const char *query) { open_list(system, query, FOIL_BY_NAME); }
void foil_store_shelf(const char *system, foil_order_t order) { open_list(system, "", order); }

/* Read on the interface thread, as the two below. */
foil_order_t foil_store_order(void) { return net.shop_order; }

int foil_store_total(void)
{
    lock();
    const int total = net.total;
    unlock();
    return total;
}


/* Read on the interface thread, which is also the only one that sets them. */
const char *foil_store_system(void) { return net.shop_system; }
const char *foil_store_query(void) { return net.shop_query; }

void foil_store_refresh(void)
{
    lock();
    /* A new list while fetching would move the item under the fetch. */
    if (net.getting < 0 && net.saved.token[0]) {
        net.list_wanted = true;
        net.store = FOIL_STORE_LOADING;
        net.error[0] = 0;
    }
    unlock();
}

foil_store_state_t foil_store_state(void)
{
    lock();
    const foil_store_state_t state = net.store;
    unlock();
    return state;
}

int foil_store_count(void)
{
    lock();
    const int count = net.count;
    unlock();
    return count;
}

bool foil_song_path(const char *file, char *out, size_t size)
{
    char path[340];
    struct stat st;
    for (int card = 0; card < 2; card++) {
        const char *home = foil_games_home(card);
        if (!home) continue;
        snprintf(path, sizeof path, "%s/music/%s", home, file);
        if (stat(path, &st) != 0) continue;
        if (out) snprintf(out, size, "%s", path);
        return true;
    }
    return false;
}

/* Another size says it at once. The same size and no sum kept, as for one that was put in by hand, passes for the same. */
static bool is_newer(const foil_store_item_t *item, uint32_t size)
{
    if (item->kind != FOIL_KIND_HOMEBREW) return false;
    if (size != item->size) return true;
    char path[260];
    uint8_t sum[32];
    sum_path(item->file, path, sizeof path);
    FILE *f = fopen(path, "rb");
    const bool known = f && fread(sum, sizeof sum, 1, f) == 1;
    if (f) fclose(f);
    return known && memcmp(sum, item->sha, sizeof sum) != 0;
}

int foil_store_find(const char *file)
{
    int at = -1;
    lock();
    for (int i = 0; i < net.count && at < 0; i++) if (!strcasecmp(net.entries[i].item.file, file)) at = i;
    unlock();
    return at;
}

int foil_store_next_newer(int from)
{
    const int count = foil_store_count();
    for (int i = from; i < count; i++) {
        const foil_store_item_t *item = foil_store_item(i);
        if (item && item->newer) return i;
    }
    return -1;
}

bool foil_store_app_newer(const char *file)
{
    kept_head_t head;
    bool newer = false;
    struct foil_entry *apps = kept_list(HOMEBREW, FOIL_BY_NAME, &head);
    for (int i = 0; apps && i < head.count; i++) {
        if (strcasecmp(apps[i].item.file, file)) continue;
        for (int k = 0; k < foil_game_count; k++) if (!strcasecmp(foil_games[k].file, file)) newer = is_newer(&apps[i].item, foil_games[k].size);
    }
    free(apps);
    return newer;
}

const foil_store_item_t *foil_store_item(int index)
{
    static foil_store_item_t out;
    char file[112];
    int turn = 0;
    bool newer = false;
    lock();
    const bool there = index >= 0 && index < net.count;
    if (there) {
        out = net.entries[index].item;
        memcpy(file, net.entries[index].item.file, sizeof file);
        turn = net.entries[index].turn;
        newer = net.entries[index].newer;
    }
    unlock();
    if (!there) return NULL;
    /* The library belongs to the interface's thread, which is the one calling. FAT ignores case. */
    out.have = out.newer = false;
    for (int i = 0; i < foil_game_count; i++) {
        if (strcasecmp(foil_games[i].file, file)) continue;
        out.have = true;
        /* A page asks many times over, and the answer lies in a file: it stands until the library is looked through again. */
        if (turn != foil_library_turn) {
            newer = is_newer(&out, foil_games[i].size);
            lock();
            if (index < net.count && !strcmp(net.entries[index].item.file, file)) net.entries[index].turn = foil_library_turn, net.entries[index].newer = newer;
            unlock();
        }
        out.newer = newer;
    }
    if (out.kind == FOIL_KIND_SONG) out.have = foil_song_path(file, NULL, 0);
    return &out;
}

bool foil_store_get(int index) { return foil_store_get_to(index, 0); }
bool foil_store_get_to(int index, int place)
{
    uint64_t total = 0, free_bytes = 0;
    const foil_store_item_t *item = foil_store_item(index);
    const bool card = item && on_card(item, place), there = !card || port_card_dir();
    if (card) port_card_usage(&total, &free_bytes);
    else port_storage_usage(&total, &free_bytes);
    foil_net_use();
    const foil_wifi_state_t wifi = foil_wifi_state();
    const bool online = wifi == FOIL_WIFI_UP || wifi == FOIL_WIFI_JOINING;
    bool started = false;
    lock();
    /* Not while a list is on its way: the index would then name another game. */
    if (net.getting >= 0 || net.store != FOIL_STORE_READY || net.hub == FOIL_HUB_DENIED || index < 0 || index >= net.count) {
        /* nothing to say: one is already running, or there is nothing there */
    } else if (!online) {
        say(SAY_OFFLINE);
    } else if (!there) {
        say("No SD card. Change where games go in Storage.");
    } else if (free_bytes < (uint64_t) net.entries[index].item.size + SPARE_BYTES) {
        say("Not enough storage. Delete something and try again.");
    } else {
        net.getting = index;
        net.to_card = card;
        net.cancel = false;
        net.progress = 0;
        net.error[0] = 0;
        started = true;
    }
    unlock();
    return started;
}

int foil_store_getting(void)
{
    lock();
    const int index = net.getting;
    unlock();
    return index;
}

int foil_store_progress(void)
{
    lock();
    const int progress = net.progress;
    unlock();
    return progress;
}

void foil_store_cancel(void)
{
    lock();
    interrupt();
    unlock();
}

int foil_store_arrivals(void)
{
    lock();
    const int arrivals = net.arrivals;
    unlock();
    return arrivals;
}

void foil_store_arrived(char file[112])
{
    lock();
    keep(file, 112, net.arrived);
    unlock();
}

void foil_store_gone(const char *file)
{
    lock();
    for (int i = 0; i < net.count; i++) {
        if (!strcasecmp(net.entries[i].item.file, file)) net.entries[i].item.have = false;
    }
    unlock();
}

void foil_update_check(void)
{
    foil_net_use();
    lock();
    upd.checking = true;
    upd_asked_at = port_us();
    upd.failed = upd.ready = false; /* what an earlier check found says nothing about this one */
    upd.error = upd.why = NULL;
    upd_wanted = true;
    /* Asked for by hand, the networks are tried now and not when their turn comes. */
    if ((net.join_failed || port_wifi_state() == PORT_WIFI_FAILED) && !net.dozing) net.join_failed = false, net.rejoin = true;
    unlock();
}

void foil_update_state(foil_update_t *out)
{
    const foil_wifi_state_t wifi = foil_wifi_state();
    lock();
    /* However it hangs, the network or the hub, the wait ends here. An answer that still comes is shown then. */
    if (upd.checking && port_us() - upd_asked_at > UPDATE_LATE_MS * 1000LL) {
        upd.checking = upd_wanted = false;
        upd.failed = true;
        upd.why = wifi == FOIL_WIFI_UP ? "It took too long.\nTry again" : "Please check the Wi-Fi\nconnection";
    }
    *out = upd;
    unlock();
    /* Without a network nobody can say that this is the newest. */
    if (wifi != FOIL_WIFI_UP && wifi != FOIL_WIFI_ASLEEP) out->ready = false;
}

#define UPDATE_SPARE (512u * 1024)

static void update_path(const char *name, char *out, size_t size) { snprintf(out, size, "%s/update%s%s", port_home_dir(), name[0] ? "/" : "", name); }

static void drop_update(void)
{
    static const char *const files[] = {"new.bin", "old.bin"};
    char path[200];
    for (int i = 0; i < 2; i++) update_path(files[i], path, sizeof path), remove(path);
}

static void hex(const uint8_t sum[32], char out[65])
{
    for (int i = 0; i < 32; i++) snprintf(out + i * 2, 3, "%02x", sum[i]);
}

typedef struct {
    answer_t a; /* first, so stop_stale() can read the epoch */
    FILE *file;
    foil_behind_t *behind;
    int share; /* how much of the whole wait this is, in percent */
    int64_t disk;
    uint32_t size, received;
    foil_sha256_t sum;
    char want[65]; /* the file this is a part of, by its sum */
} image_t;

static bool image_piece(void *ctx, const uint8_t *data, size_t size)
{
    image_t *i = ctx;
    if (size > i->size - i->received || !put_down(i->behind, i->file, data, size, &i->disk)) return false;
    foil_sha256_add(&i->sum, data, size);
    i->received += (uint32_t) size;
    lock();
    upd.progress = (int) ((uint64_t) i->received * (unsigned) i->share / i->size);
    upd.broken = false;
    unlock();
    return true;
}

/* The copy of the running version is as much to write as the new one was, and writing is most of the wait. */
#define COPY_FROM 60
static void keep_progress(int percent)
{
    lock();
    upd.progress = COPY_FROM + percent * (100 - COPY_FROM) / 100;
    unlock();
}

/* What came of a file whose way broke off stays, and the next try goes on behind it. */
static void image_begin(image_t *i, const foil_update_t *u)
{
    if (i->received && !strcasecmp(i->want, u->sha) && i->size == u->size) return;
    drop_update();
    *i = (image_t) {.size = u->size};
    snprintf(i->want, sizeof i->want, "%s", u->sha);
    foil_sha256_begin(&i->sum);
}

/* The new version, whole and checked, and a copy of the running one: only then is the updater asked to do anything. */
static const char *fetch_update(image_t *i, bool *again)
{
    foil_update_t u;
    char path[200], call[96], hub[128], token[96], body[640], sum[65], old[65];
    *again = false;
    lock();
    u = upd;
    snprintf(hub, sizeof hub, "%s", net.saved.hub);
    snprintf(token, sizeof token, "%s", net.saved.token);
    unlock();
    image_begin(i, &u);
    const uint64_t room = port_update_room() + i->received; /* what is here already has its room */
    const uint32_t mine = port_update_size();
    if (!mine) return "This device cannot\nbe updated here";
    if (!u.size || strlen(u.sha) != 64) return "The hub's update\nis not complete";
    if (room < (uint64_t) u.size + UPDATE_SPARE) return "Not enough room.\nMake 5 MB free";
    /* A small board may not have room for both. Then a new version that does not start is mended over USB. */
    const bool both = room >= (uint64_t) u.size + mine + UPDATE_SPARE;

    update_path("", path, sizeof path);
    mkdir(path, 0777);
    update_path("new.bin", path, sizeof path);
    const call_t c = call_now();
    const uint32_t from = i->received;
    i->a.epoch = c.epoch;
    i->share = both ? COPY_FROM : 100;
    i->disk = 0;
    i->file = fopen(path, from ? "ab" : "wb");
    const int64_t began = port_us();
    if (!i->file) return "Could not write\nto the storage";
    /* A piece that was not written whole lies behind what was counted. */
    if (fseek(i->file, 0, SEEK_END) != 0 || ftell(i->file) != (long) from) {
        fclose(i->file);
        i->received = 0, *again = true;
        return "Could not write\nto the storage";
    }
    snprintf(call, sizeof call, "/api/homebrew/%s/download", u.id);
    int said = 0;
    i->behind = foil_behind_begin(i->file);
    hub_get_from(&c, call, from, NULL, &said, image_piece, stop_stale, i);
    const bool written = !i->behind || foil_behind_end(i->behind, &i->disk);
    i->behind = NULL;
    const bool closed = fclose(i->file) == 0 && written, whole = i->received == i->size;
    note_speed("update", i->received - from, port_us() - began, i->disk);
    lock();
    *again = c.epoch == net.epoch;
    unlock();
    const int right = from ? 206 : 200;
    /* Whatever is not the rest of this very file cannot be gone on from. */
    if (!closed || (said && said != right)) i->received = 0;
    if (!closed || said != right || !whole) return "The download failed.\nTry again";
    uint8_t digest[32];
    foil_sha256_end(&i->sum, digest);
    hex(digest, sum);
    i->received = 0;
    if (strcasecmp(sum, u.sha)) return "The file came\nbroken";
    *again = false;

    update_path("old.bin", path, sizeof path);
    const int64_t copying = port_us();
    if (both && !port_update_keep(path, digest, keep_progress)) return "This version could\nnot be kept aside";
    if (both) note_speed("copy", mine, port_us() - copying, port_us() - copying);
    hex(digest, old);
    if (!both) old[0] = 0;
    /* The first updater knew only an address and fetched from it; the lines for it stay. */
    const int n = snprintf(body, sizeof body, "step=install\nnew=%s\nold=%s\nurl=%s%s\ntoken=%s\nsha256=%s\n", sum, old, hub, call, token, sum);
    snprintf(path, sizeof path, "%s/config/update.conf", port_home_dir());
    if (n <= 0 || (size_t) n >= sizeof body || !foil_write_file(path, body, (size_t) n)) return "Could not write\nto the storage";
    return NULL;
}

/* What the hub has now. */
static bool look_for_update(bool fetching)
{
    const call_t c = call_now();
    answer_t a = {.epoch = c.epoch};
    char etag[ETAG_MAX] = "";
    const int status = hub_get_newer(&c, "/api/homebrew", etag, collect, stop_stale, &a);
    const bool good = status == 200 && a.length && foil_json_member(a.text, "homebrew");
    if (good) scan_firmware(a.text, fetching);
    free(a.text);
    return good;
}

#define UPDATE_TRIES 4 /* in a row that bring nothing new */
#define UPDATE_MOST 40
#ifndef UPDATE_PAUSE_MS
#define UPDATE_PAUSE_MS 15000
#endif

/* The hub may have got a newer version since it was last asked, and for a moment its list and its
 * file may belong to two versions. So it is asked anew before every try, and what did not come
 * whole goes on where it broke off, or is fetched again if it does not match, before anyone hears of it. */
static void get_update(void)
{
    const char *error = NULL;
    static image_t image; /* what an earlier press brought is gone on from: image_begin() looks whether it is the same version */
    for (int i = 0, all = 0; i < UPDATE_TRIES && all < UPDATE_MOST; i++, all++) {
        bool again = true;
        const uint32_t had = image.received;
        if (all) {
            lock();
            upd.broken = true;
            unlock();
            /* A way that brings something is soon taken again. */
            for (int ms = 0; ms < (i ? UPDATE_PAUSE_MS : UPDATE_PAUSE_MS / 5); ms += 100) {
                foil_net_use();
                usleep(100000);
            }
        }
        error = "Please check the hub\nconnection";
        if (look_for_update(true)) {
            foil_update_t u;
            foil_update_state(&u);
            if (!u.available) {
                error = NULL;
                break;
            }
            error = fetch_update(&image, &again);
        }
        if (!error || !again) break;
        if (image.received > had) i = -1;
    }
    if (error && !image.received) drop_update();
    lock();
    upd.progress = -1;
    upd.broken = false;
    upd.error = error;
    upd.staged = !error && upd.available;
    unlock();
}

void step_update(void)
{
    lock();
    const bool want = upd_wanted, get = upd_get;
    unlock();
    /* The network may have been asleep until this was asked for. */
    if (!want && !get) return;
    foil_net_use();
    if (foil_wifi_state() == FOIL_WIFI_JOINING) return;
    lock();
    upd_wanted = upd_get = false;
    unlock();
    if (get) get_update();
    if (!want) return;

    const bool up = foil_wifi_state() == FOIL_WIFI_UP;
    const foil_hub_state_t hub = foil_hub_state();
    if (up && (hub == FOIL_HUB_READY || hub == FOIL_HUB_UNREACHABLE) && look_for_update(false)) return;
    lock();
    upd.checking = false;
    upd.failed = true;
    upd.why = up ? "Please check the hub\nconnection" : "Please check the Wi-Fi\nconnection";
    unlock();
}

bool foil_update_start(void)
{
    lock();
    const bool ok = upd.available && upd.id[0] && upd.progress < 0 && !upd.staged && net.saved.hub[0] && net.saved.token[0];
    if (ok) upd.progress = 0, upd.error = NULL, upd_get = true;
    unlock();
    return ok;
}

bool foil_update_go(void) { return port_update_go(); }

/* What update.conf says of `name`, such as "step=". */
static bool conf_line(const char *name, char *out, size_t size)
{
    char path[200], line[340];
    bool found = false;
    snprintf(path, sizeof path, "%s/config/update.conf", port_home_dir());
    FILE *f = fopen(path, "r");
    while (f && !found && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        found = !strncmp(line, name, strlen(name));
        if (found) snprintf(out, size, "%.*s", (int) size - 1, line + strlen(name));
    }
    if (f) fclose(f);
    return found;
}

const char *foil_update_settle(void)
{
    char step[16] = "", version[32] = "", path[200];
    port_update_good();
    lock();
    upd.staged = false;
    unlock();
    if (!conf_line("step=", step, sizeof step)) {
        lock();
        const bool idle = upd.progress < 0 && !upd_get;
        unlock();
        if (idle) drop_update(); /* a part that a cut in power left behind only takes room */
        return NULL;
    }
    /* The boot loader went back to this one by itself: the other never got as far as saying that it works. */
    if (conf_line("version=", version, sizeof version) && strcmp(version, FOIL_VERSION)) snprintf(step, sizeof step, "restored");
    drop_update();
    snprintf(path, sizeof path, "%s/config/update.conf", port_home_dir());
    remove(path);
    if (!strcmp(step, "trying")) return "The update is in";
    if (!strcmp(step, "restored")) return "The new version did\nnot start, so the old\none is back";
    return "The update was not\ninstalled. This is\nstill the old version";
}
