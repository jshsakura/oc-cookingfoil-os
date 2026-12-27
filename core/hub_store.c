/*
 * The store: the hub's games this device can run, and fetching one into the library. The
 * slow parts run on the network thread of hub.c.
 */
#include <strings.h>
#include <time.h>

#include "hub_about.h"
#include "hub_internal.h"
#include "sha256.h"

#ifdef ESP_PLATFORM
#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#endif

#define STORE_MAX 256
#define PAGE_SIZE 200 /* the most the hub gives at once: each call is a handshake of its own */
/* The games a shelf holds. */
#ifdef FOIL_TABLET
#define SHELF 24 /* two pages of its store */
#else
#define SHELF 9
#endif
#define SPARE_BYTES (256 * 1024)
#define APP_MAX (256 * 1024) /* what the hub takes a cartridge up to */

/* A list entry is what the interface sees plus the file it becomes. */
struct foil_entry {
    foil_store_item_t item;
    int likes, day; /* homebrew only, to put it in order */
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

static foil_update_t upd;
static bool upd_wanted;

static void scan_firmware(const char *json)
{
    foil_update_t found = {.ready = true};
    for (const char *g = foil_json_first(foil_json_member(json, "homebrew")); g; g = foil_json_next(g)) {
        char text[64], board[64], chip[32];
        foil_json_string(foil_json_member(g, "platform"), text, sizeof text);
        if (strcmp(text, PLATFORM)) continue;
        foil_json_string(foil_json_member(g, "kind"), text, sizeof text);
        if (strcmp(text, "firmware")) continue;
        foil_json_string(foil_json_member(g, "board"), board, sizeof board);
        foil_json_string(foil_json_member(g, "chip"), chip, sizeof chip);
        if (board[0] ? strcmp(board, FOIL_BOARD) != 0 : strcmp(chip, "esp32s3") != 0) continue;
        foil_json_string(foil_json_member(g, "id"), found.id, sizeof found.id);
        foil_json_string(foil_json_member(g, "version"), found.version, sizeof found.version);
        foil_json_string(foil_json_member(g, "hash"), found.sha, sizeof found.sha);
        found.size = (uint32_t) foil_json_number(foil_json_member(g, "size"));
        found.available = found.id[0] && found.version[0] && strcmp(found.version, FOIL_VERSION) != 0;
        break;
    }
    lock();
    upd = found;
    unlock();
}

/* The hub's apps for this kind of device. */
static void add_apps(const char *json, struct foil_entry *entries, int *count)
{
    for (const char *g = foil_json_first(foil_json_member(json, "homebrew")); g && *count < STORE_MAX; g = foil_json_next(g)) {
        struct foil_entry e = {0};
        char text[140], hash[70];
        foil_json_string(foil_json_member(g, "platform"), text, sizeof text);
        if (strcmp(text, PLATFORM)) continue;
        foil_json_string(foil_json_member(g, "id"), e.item.id, sizeof e.item.id);
        if (!is_homebrew(e.item.id) || !safe_id(e.item.id)) continue;
        foil_json_string(foil_json_member(g, "kind"), text, sizeof text);
        const bool cart = !strcmp(text, "wasm");
        if (!cart && strcmp(text, "firmware")) continue;
        e.item.kind = cart ? FOIL_KIND_HOMEBREW : FOIL_KIND_FIRMWARE;
        const long long size = foil_json_number(foil_json_member(g, "size"));
        if (size <= 0 || size > (cart ? APP_MAX : UINT32_MAX)) continue;
        foil_json_string(foil_json_member(g, "hash"), hash, sizeof hash);
        if (!hash_bytes(hash, e.item.sha) && cart) continue;
        foil_json_string(foil_json_member(g, "file_name"), text, sizeof text);
        const char *dot = strrchr(text, '.');
        if (!dot || !safe_name(text) || strcasecmp(dot, cart ? ".wasm" : ".bin")) continue;
        /* Half of all cartridges are called cart.wasm; the id keeps them apart. */
        snprintf(e.item.file, sizeof e.item.file, "%.*s-%.6s%s", dot - text > 80 ? 80 : (int) (dot - text), text, strchr(e.item.id, '-') + 1, cart ? ".wasm" : ".bin");
        foil_json_string(foil_json_member(g, "name"), e.item.name, sizeof e.item.name);
        if (!e.item.name[0]) snprintf(e.item.name, sizeof e.item.name, "%.*s", (int) sizeof e.item.name - 1, text);
        snprintf(e.item.system, sizeof e.item.system, HOMEBREW);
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

#define KEPT_MAGIC 0x324c5346u /* "FSL2" */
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
    uint8_t kind, sha[32];
} kept_game_t;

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
        kept_game_t numbers = {.size = g->size, .year = g->year, .players = g->players, .rating = g->rating, .kind = g->kind};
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
        g->size = numbers.size, g->year = numbers.year, g->players = numbers.players, g->rating = numbers.rating, g->kind = numbers.kind;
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
    static const char *const ALL[] = {"gb", "gbc", "nes", "w4", "*"};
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
            x->players != y->players || x->rating != y->rating || x->kind != y->kind || memcmp(x->sha, y->sha, sizeof x->sha)) return false;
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

/* Asks for every app there is. One answer is all three of the lists, so all three are kept from it. */
static int ask_apps(const call_t *c, char etag[ETAG_MAX], struct foil_entry *entries, int *count, bool *understood, int lang)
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
        add_apps(a.text, entries, count);
        scan_firmware(a.text);
        homebrew_path(path, sizeof path);
        foil_write_file(path, a.text, a.length);
        for (int order = FOIL_BY_AGE; order >= FOIL_BY_NAME; order--) {
            qsort(entries, (size_t) *count, sizeof *entries, ORDER[order]);
            keep_list(HOMEBREW, (foil_order_t) order, entries, order == FOIL_BY_NAME || *count < SHELF ? *count : SHELF, *count, lang, etag);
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
        ask_apps(c, etag, apps, &n, &understood, foil_settings.lang);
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
    const bool shown = net.count > 0, apps = !strcmp(system, HOMEBREW), known = !strcmp(net.saved.platform, PLATFORM);
    if (apps && !known) {
        /* The hub would answer with the apps of what it takes this device for. */
        net.store = FOIL_STORE_FAILED;
        say("홈브류를 받으려면 허브에 다시 연결해야 합니다.");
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
        status = ask_apps(&c, etag, entries, &count, &understood, lang);
        if (order != FOIL_BY_NAME) qsort(entries, (size_t) count, sizeof *entries, order == FOIL_BY_AGE ? by_day : by_likes);
        count = only(entries, count, words);
        total = count;
        if (order != FOIL_BY_NAME && count > SHELF) count = SHELF;
    }
    for (int page = 1; !apps && status == 200 && count < STORE_MAX; page++) {
        char path[360];
        /* A shelf is the head of one answer, in the hub's own order. */
        if (order != FOIL_BY_NAME) snprintf(path, sizeof path, "/api/retro/games?system=%s&sort=%s&pageSize=%d", system, order == FOIL_BY_RATING ? "rating" : "added", SHELF * 2);
        /* "*" is every system; only games this device has an engine for are kept either way. */
        else if (!strcmp(system, "*")) snprintf(path, sizeof path, "/api/retro/games?q=%s&sort=name&page=%d&pageSize=%d", query, page, PAGE_SIZE);
        else snprintf(path, sizeof path, "/api/retro/games?system=%s&q=%s&sort=name&page=%d&pageSize=%d", system, query, page, PAGE_SIZE);
        a.length = 0;
        status = hub_get_newer(&c, path, page == 1 ? etag : next, collect, stop_stale, &a);
        next[0] = 0;
        if (status != 200) break;
        understood = a.length && foil_json_member(a.text, "games");
        if (!understood) break;
        add_games(a.text, entries, &count);
        total = (int) foil_json_number(foil_json_member(a.text, "total"));
        if (order != FOIL_BY_NAME) {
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
        if (status == 404 && apps) say("허브에 홈브류가 준비되어 있지 않습니다.");
        else if (status == 404) say("허브에 레트로 게임이 준비되어 있지 않습니다.");
        else if (status == 200) say(SAY_BROKEN);
        else refused(status);
    }
    unlock();
}

typedef struct {
    call_t call;
    FILE *file;
    uint32_t size, received;
    foil_sha256_t sum;
    bool disk_full;
} fetch_t;

static bool store_piece(void *ctx, const uint8_t *data, size_t size)
{
    fetch_t *f = ctx;
    if (size > f->size - f->received) return false;
    if (fwrite(data, 1, size, f->file) != size) {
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

static bool stop_fetch(void *ctx)
{
    fetch_t *f = ctx;
    lock();
    const bool stop = net.cancel || f->call.epoch != net.epoch;
    unlock();
    return stop;
}

static void fetch(void)
{
    struct foil_entry e;
    lock();
    e = net.entries[net.getting];
    unlock();

    char path[120], game[340], part[350], side[350];
    const bool app = e.item.kind == FOIL_KIND_HOMEBREW;
    snprintf(path, sizeof path, app ? "/api/homebrew/%s/download" : "/api/retro/games/%s/rom", e.item.id);
    snprintf(game, sizeof game, "%s/games/%s", port_data_dir(), e.item.file);
    snprintf(part, sizeof part, "%s.part", game);
    snprintf(side, sizeof side, "%s.name", game);

    fetch_t f = {.call = call_now(), .size = e.item.size};
    foil_sha256_begin(&f.sum);
    f.file = stop_fetch(&f) ? NULL : fopen(part, "wb");
    int status = 0;
    bool done = false, other = false;
    if (f.file) {
        status = hub_call(&f.call, "GET", path, NULL, store_piece, stop_fetch, &f);
        const bool closed = fclose(f.file) == 0;
        done = closed && status == 200 && f.received == f.size;
        if (!closed) f.disk_full = true;
        if (done && app) {
            uint8_t sum[32];
            foil_sha256_end(&f.sum, sum);
            other = memcmp(sum, e.item.sha, sizeof sum) != 0;
            done = !other;
        }
    } else {
        f.disk_full = true; /* or given up before it began, which is checked first below */
    }
    const bool cancelled = stop_fetch(&f);
    if (done && !cancelled) {
        /* The name goes first: a scan must never see the game without it. FAT cannot rename over a file. */
        foil_write_file(side, e.item.name, strlen(e.item.name));
        remove(game);
        done = rename(part, game) == 0;
        if (!done) remove(side);
    }
    if (!done || cancelled) remove(part);

    bool kept = false;
    lock();
    if (done && !cancelled) {
        kept = true;
        net.arrivals++;
        net.progress = 100;
    } else if (!cancelled) {
        if (f.disk_full) say("게임을 저장하지 못했습니다. 저장 공간을 확인해 주세요.");
        else if (status == 401 || status == 403) hub_fails(FOIL_HUB_DENIED, SAY_DENIED);
        else if (other) say("파일이 손상되어 삭제했습니다. 다시 받아 주세요.");
        else if (status == 404) say("허브에서 이 게임을 찾지 못했습니다. 목록을 새로 고쳐 주세요.");
        else say("다운로드를 완료하지 못했습니다. 다시 시도해 주세요.");
    }
    net.getting = -1;
    net.cancel = false;
    unlock();
    if (kept) foil_about_keep(e.item.file);
}

void step_store(void)
{
    /* Nothing may touch the network before there is one: the board's stack is not even up. */
    const foil_wifi_state_t wifi = foil_wifi_state();
    lock();
    const bool list = net.list_wanted && wifi != FOIL_WIFI_JOINING;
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
    const bool get = net.getting >= 0;
    unlock();
    if (get) return fetch();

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
    const bool apps = !strcmp(system, HOMEBREW);
    struct foil_entry *kept = free_now && (apps || !words[0]) ? kept_list(system, order, &head) : NULL;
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

const foil_store_item_t *foil_store_item(int index)
{
    static foil_store_item_t out;
    char file[112];
    lock();
    const bool there = index >= 0 && index < net.count;
    if (there) {
        out = net.entries[index].item;
        memcpy(file, net.entries[index].item.file, sizeof file);
    }
    unlock();
    if (!there) return NULL;
    /* The library belongs to the interface's thread, which is the one calling. FAT ignores case. */
    out.have = false;
    for (int i = 0; i < foil_game_count; i++) {
        if (!strcasecmp(foil_games[i].file, file)) out.have = true;
    }
    return &out;
}

bool foil_store_get(int index)
{
    uint64_t total = 0, free_bytes = 0;
    port_storage_usage(&total, &free_bytes);
    const bool online = foil_wifi_state() == FOIL_WIFI_UP;
    bool started = false;
    lock();
    /* Not while a list is on its way: the index would then name another game. */
    if (net.getting >= 0 || net.store != FOIL_STORE_READY || net.hub == FOIL_HUB_DENIED || index < 0 || index >= net.count ||
        net.entries[index].item.kind == FOIL_KIND_FIRMWARE) {
        /* nothing to say: one is already running, or there is nothing there */
    } else if (!online) {
        say(SAY_OFFLINE);
    } else if (free_bytes < (uint64_t) net.entries[index].item.size + SPARE_BYTES) {
        say("저장 공간이 부족합니다. 게임을 삭제한 뒤 다시 시도해 주세요.");
    } else {
        net.getting = index;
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
    lock();
    upd.checking = true;
    upd.failed = false;
    upd_wanted = true;
    unlock();
}

void foil_update_state(foil_update_t *out)
{
    lock();
    *out = upd;
    unlock();
}

void step_update(void)
{
    lock();
    const bool want = upd_wanted;
    upd_wanted = false;
    unlock();
    if (!want) return;

    if (foil_wifi_state() != FOIL_WIFI_UP || foil_hub_state() != FOIL_HUB_READY) {
        lock();
        upd.checking = false;
        upd.failed = true;
        unlock();
        return;
    }
    const call_t c = call_now();
    answer_t a = {.epoch = c.epoch};
    char etag[ETAG_MAX] = "";
    const int status = hub_get_newer(&c, "/api/homebrew", etag, collect, stop_stale, &a);
    if (status == 200 && a.length && foil_json_member(a.text, "homebrew")) {
        scan_firmware(a.text);
    } else {
        lock();
        upd.checking = false;
        upd.failed = true;
        unlock();
    }
    free(a.text);
}

bool foil_update_start(void)
{
    char hub[128], token[96], id[48], sha[65];
    lock();
    const bool ok = upd.available && upd.id[0] && net.saved.hub[0] && net.saved.token[0];
    snprintf(hub, sizeof hub, "%s", net.saved.hub);
    snprintf(token, sizeof token, "%s", net.saved.token);
    snprintf(id, sizeof id, "%s", upd.id);
    snprintf(sha, sizeof sha, "%s", upd.sha);
    unlock();
    if (!ok) return false;

    size_t hlen = strlen(hub);
    while (hlen > 0 && hub[hlen - 1] == '/') hub[--hlen] = 0;

    char path[200], body[512];
    snprintf(path, sizeof path, "%s/config/update.conf", port_home_dir());
    const int n = snprintf(body, sizeof body, "url=%s/api/homebrew/%s/download\ntoken=%s\nsha256=%s\n", hub, id, token, sha);
    if (n <= 0 || (size_t) n >= sizeof body || !foil_write_file(path, body, (size_t) n)) return false;

#ifdef ESP_PLATFORM
    const esp_partition_t *ota1 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    if (!ota1) {
        remove(path);
        return false;
    }
    const esp_partition_pos_t pos = {.offset = ota1->address, .size = ota1->size};
    esp_image_metadata_t meta;
    if (esp_image_verify(ESP_IMAGE_VERIFY, &pos, &meta) != ESP_OK || esp_ota_set_boot_partition(ota1) != ESP_OK) {
        remove(path);
        return false;
    }
    esp_restart();
#endif
    return true;
}
