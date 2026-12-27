#include "hub_about.h"

#include <strings.h>
#include <sys/stat.h>

#include "card.h"
#include "hub_internal.h"

static FOIL_FAR struct {
    char file[112], id[48], name[72];
    bool wanted, waiting;
    int seen;
    foil_about_t about;
} page; /* under the lock of hub_internal.h */

static void info_path(const char *file, char *out, size_t size) { snprintf(out, size, "%s/info/%s.json", port_data_dir(), file); }

/* Korean letters are three bytes that start 0xEA to 0xED. */
static bool korean(const char *text)
{
    for (const unsigned char *p = (const unsigned char *) text; *p; p++) {
        if (*p >= 0xea && *p <= 0xed) return true;
    }
    return false;
}

/* The hub puts what is only told in English into Korean by itself, so such a text is asked for again. */
static bool foreign(const char *text) { return foil_settings.lang == 0 && text[0] && !korean(text); }

static void parse(const char *json, foil_about_t *out)
{
    memset(out, 0, sizeof *out);
    foil_json_string(foil_json_member(json, "description"), out->text, sizeof out->text);
    foil_json_string(foil_json_member(json, "developer"), out->developer, sizeof out->developer);
    if (!out->developer[0]) foil_json_string(foil_json_member(json, "publisher"), out->developer, sizeof out->developer);
    if (!out->developer[0]) foil_json_string(foil_json_member(json, "author"), out->developer, sizeof out->developer);
    foil_json_string(foil_json_member(json, "version"), out->version, sizeof out->version);
    foil_json_string(foil_json_member(json, "chip"), out->chip, sizeof out->chip);
    char day[24];
    int y = 0, m = 0, d = 0;
    if (foil_json_string(foil_json_member(json, "released_at"), day, sizeof day)) sscanf(day, "%4d-%2d-%2d", &y, &m, &d);
    out->released = (int) foil_json_number(foil_json_member(json, "releaseDate"));
    if (!out->released) out->released = y * 10000 + m * 100 + d;
    if (!out->released) out->released = (int) foil_json_number(foil_json_member(json, "year")) * 10000;
    out->players = (int) foil_json_number(foil_json_member(json, "numberOfPlayers"));
    if (!out->players) out->players = (int) foil_json_number(foil_json_member(json, "players"));
    out->rating = (int) foil_json_number(foil_json_member(json, "rating"));
    size_t n = 0;
    for (const char *g = foil_json_first(foil_json_member(json, "genres")); g; g = foil_json_next(g)) {
        char one[32];
        if (!foil_json_string(g, one, sizeof one) || n + strlen(one) + 3 > sizeof out->genres) continue;
        n += (size_t) snprintf(out->genres + n, sizeof out->genres - n, "%s%s", n ? ", " : "", one);
    }
}

static bool load(const char *file, foil_about_t *out)
{
    char path[260];
    size_t size = 0;
    info_path(file, path, sizeof path);
    uint8_t *data = foil_read_file(path, 16384, &size);
    char *text = data ? malloc(size + 1) : NULL;
    if (text) {
        memcpy(text, data, size);
        text[size] = 0;
        parse(text, out);
    }
    foil_big_free(data);
    free(text);
    return text != NULL;
}

/* All there is to say about homebrew came with its list. */
static bool from_list(const char *id, foil_about_t *out)
{
    char path[200], one[48];
    size_t size = 0;
    homebrew_path(path, sizeof path);
    uint8_t *data = foil_read_file(path, 1 << 20, &size);
    char *text = data ? malloc(size + 1) : NULL;
    bool found = false;
    if (text) {
        memcpy(text, data, size);
        text[size] = 0;
        for (const char *g = foil_json_first(foil_json_member(text, "homebrew")); g && !found; g = foil_json_next(g)) {
            foil_json_string(foil_json_member(g, "id"), one, sizeof one);
            if ((found = !strcmp(one, id))) parse(g, out);
        }
    }
    foil_big_free(data);
    free(text);
    return found;
}

static void save(const char *file, const foil_about_t *a)
{
    enum { ROOM = sizeof a->text * 2 + 800 };
    char path[260], *out = malloc(ROOM), *words = malloc(sizeof a->text * 2);
    if (out && words) {
        char developer[100], genres[150], version[70];
        json_quote(a->version, version, sizeof version);
        json_quote(a->text, words, sizeof a->text * 2);
        json_quote(a->developer, developer, sizeof developer);
        json_quote(a->genres, genres, sizeof genres);
        const int n = snprintf(out, ROOM, "{\"developer\":\"%s\",\"version\":\"%s\",\"genres\":[\"%s\"],\"releaseDate\":%d,\"players\":%d,\"rating\":%d,\"description\":\"%s\"}\n",
                               developer, version, genres, a->released, a->players, a->rating, words);
        snprintf(path, sizeof path, "%s/info", port_data_dir());
        mkdir(path, 0777);
        info_path(file, path, sizeof path);
        if (n > 0 && n < ROOM) foil_write_file(path, out, (size_t) n);
    }
    free(out);
    free(words);
}

static bool on_device(const char *file)
{
    return foil_games_have(file, strlen(file));
}

void foil_about_open(const char *file, const char *id, const char *name)
{
    lock();
    const bool same = !strcmp(page.file, file);
    unlock();
    if (same) return;
    foil_about_t *kept = calloc(1, sizeof *kept);
    const char *dot = strrchr(file, '.');
    const bool app = is_homebrew(id) || (dot && (!strcasecmp(dot, ".wasm") || !strcasecmp(dot, ".foil")));
    const bool known = kept && ((app && from_list(id, kept)) || load(file, kept));
    lock();
    keep(page.file, sizeof page.file, file);
    keep(page.id, sizeof page.id, id);
    keep(page.name, sizeof page.name, name);
    if (kept) page.about = *kept;
    page.wanted = page.waiting = !app && (!known || foreign(page.about.text)) && net.hub == FOIL_HUB_READY;
    /* Without the hub this page is asked for again the next time it opens. */
    if (!known && !page.wanted) page.file[0] = 0;
    unlock();
    free(kept);
}

bool foil_about_read(foil_about_t *out)
{
    lock();
    *out = page.about;
    const bool waiting = page.waiting;
    unlock();
    return waiting;
}

int foil_about_seen(void)
{
    lock();
    const int seen = page.seen;
    unlock();
    return seen;
}

void foil_about_keep(const char *file)
{
    foil_about_t *a = NULL;
    lock();
    if (!strcmp(page.file, file) && !page.waiting && (a = malloc(sizeof *a))) *a = page.about;
    unlock();
    if (a) save(file, a);
    free(a);
}

/* A game that came by cable has no id: the hub is asked for its name, and the one with the same file is it. */
static bool find(const call_t *c, const char *name, const char *file, char *id, size_t size)
{
    char words[220], path[300], found[112];
    answer_t a = {.epoch = c->epoch};
    url_words(name, words, sizeof words);
    snprintf(path, sizeof path, "/api/retro/games?q=%s&pageSize=20", words);
    if (hub_call(c, "GET", path, NULL, collect, stop_stale, &a) == 200 && a.length) {
        for (const char *g = foil_json_first(foil_json_member(a.text, "games")); g && !id[0]; g = foil_json_next(g)) {
            foil_json_string(foil_json_member(g, "file"), found, sizeof found);
            if (!strcasecmp(found, file)) foil_json_string(foil_json_member(g, "id"), id, size);
        }
    }
    free(a.text);
    return id[0] && strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == strlen(id);
}

void step_about(void)
{
    char file[sizeof page.file], id[sizeof page.id], name[sizeof page.name], path[96];
    lock();
    const bool wanted = page.wanted;
    page.wanted = false;
    keep(file, sizeof file, page.file);
    keep(id, sizeof id, page.id);
    keep(name, sizeof name, page.name);
    unlock();
    if (!wanted) return;
    foil_net_use();
    if (foil_wifi_state() == FOIL_WIFI_JOINING) {
        lock();
        page.wanted = true;
        unlock();
        return;
    }
    foil_about_t *about = calloc(1, sizeof *about);
    bool got = false;
    if (about && foil_wifi_state() == FOIL_WIFI_UP) {
        const call_t c = call_now();
        if (id[0] || find(&c, name, file, id, sizeof id)) {
            answer_t a = {.epoch = c.epoch};
            snprintf(path, sizeof path, "/api/retro/games/%s", id);
            got = hub_call(&c, "GET", path, NULL, collect, stop_stale, &a) == 200 && a.length;
            if (got) parse(a.text, about);
            free(a.text);
        }
    }
    if (got && on_device(file)) save(file, about);
    lock();
    /* Another page may have opened meanwhile: its own answer is on the way. */
    if (!strcmp(file, page.file)) {
        if (got) page.about = *about;
        else page.file[0] = 0;
        page.waiting = false;
        page.seen++;
    }
    unlock();
    free(about);
}
