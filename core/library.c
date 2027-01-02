#include "core_file.h"
#include "app.h"
#include "chime.h"

#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "card.h"
#include "foil_app.h"
#include "hangul.h"
#include "port.h"
#include "rom.h"
#include "weather.h"
#include "widget_conf.h"

/* A new device speaks English; Korean is one press away in the settings. */
foil_settings_t foil_settings = {.theme = 1, .brightness = 0, .volume = 70, .effects = true, .rest_clock = true, .dark = 5, .stay = 60, .date = true, .sky = true, .lang = 1,
                                .touch = {1000, 0, 1000, 0}, .menu = {0, 1, 2, 3, 4}, .apps = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9}};
/* The list is read a few times a second at most, so on the device it lives in the far
 * memory and leaves the near memory, which is short, to the radio and the picture. */
FOIL_FAR foil_game_t foil_games[FOIL_MAX_GAMES];
int foil_game_count, foil_library_turn, foil_tool_count;

static void conf_path(char *out, int size) { snprintf(out, (size_t) size, "%s/config/foil.conf", port_home_dir()); }

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* A stretch below zero counts from the other edge, so its shift is about the size of the glass. */
static bool is_trim(int stretch, int shift)
{
    if (stretch >= 800 && stretch <= 1250) return shift > -100 && shift < 100;
    return stretch >= -1250 && stretch <= -800 && shift > 300 && shift < 1500;
}

/* An order is kept as letters, "bacde". Whatever is wrong in it is passed over, and what is missing, as something that is
 * new since then, comes at the end. */
static void read_order(const char *letters, uint8_t *order, int count)
{
    uint32_t there = 0;
    int n = 0;
    for (; *letters; letters++) {
        const int which = *letters - 'a';
        if (which < 0 || which >= count || there >> which & 1) continue;
        there |= 1u << which;
        order[n++] = (uint8_t) which;
    }
    for (int i = 0; i < count; i++) if (!(there >> i & 1)) order[n++] = (uint8_t) i;
}

static const char *order_letters(const uint8_t *order, int count, char *out)
{
    for (int i = 0; i < count; i++) out[i] = (char) ('a' + order[i]);
    out[count] = 0;
    return out;
}

void foil_settings_load(void)
{
    char path[200], line[200];
    conf_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = 0;
        eq[strcspn(eq, "\r\n")] = 0;
        if (!strcmp(line, "theme")) foil_settings.theme = clamp(atoi(eq), 0, FOIL_THEMES - 1);
        else if (!strcmp(line, "pad")) foil_settings.pad = atoi(eq) != 0;
        else if (!strcmp(line, "big")) foil_settings.big = atoi(eq) != 0;
        else if (!strcmp(line, "brightness")) foil_settings.brightness = atoi(eq) ? clamp(atoi(eq), 10, 100) : 0;
        else if (!strcmp(line, "volume")) foil_settings.volume = clamp(atoi(eq), 0, 100);
        else if (!strcmp(line, "effects")) foil_settings.effects = atoi(eq) != 0;
        else if (!strcmp(line, "clock")) foil_settings.rest_clock = atoi(eq) != 0;
        else if (!strcmp(line, "tall")) foil_settings.turn = atoi(eq) & 3; /* named so when it was only yes or no */
        else if (!strcmp(line, "dark")) foil_settings.dark = clamp(atoi(eq), 0, 60);
        else if (!strcmp(line, "off")) foil_settings.off = clamp(atoi(eq), 0, 60);
        else if (!strcmp(line, "look")) {
            char *at = eq;
            for (int i = 0; i < FOIL_LOOK && *at; i++, at += *at == '.') foil_settings.look[i] = (uint8_t) strtol(at, &at, 10);
        }
        else if (!strcmp(line, "gif")) snprintf(foil_settings.gif, sizeof foil_settings.gif, "%s", eq);
        else if (!strcmp(line, "face")) foil_settings.face = clamp(atoi(eq), 0, 99);
        else if (!strcmp(line, "lock")) {
            /* For a while two clocks came a second time, as 8 and 9, with AM or PM on them: those numbers stay theirs. */
            const int lock = atoi(eq);
            if (lock == 8 || lock == 9) foil_settings.ampm = true;
            foil_settings.lock = lock == 8 ? 1 : lock == 9 ? 0 : clamp(lock > 9 ? lock - 2 : lock, 0, FOIL_LOCKS - 1);
        }
        else if (!strcmp(line, "ampm")) foil_settings.ampm = atoi(eq) != 0;
        else if (!strcmp(line, "ahead")) foil_settings.ahead = atol(eq);
        else if (!strcmp(line, "date")) foil_settings.date = atoi(eq) != 0;
        else if (!strcmp(line, "sky")) foil_settings.sky = atoi(eq) != 0;
        else if (!strcmp(line, "palette")) foil_settings.palette = clamp(atoi(eq), 0, FOIL_GB_PALETTES - 1);
        else if (!strcmp(line, "city")) foil_settings.city = clamp(atoi(eq), 0, FOIL_CITIES - 1);
        else if (!strcmp(line, "lang")) foil_settings.lang = clamp(atoi(eq), 0, 1);
        else if (!strcmp(line, "radio")) foil_settings.wifi = clamp(atoi(eq), 0, FOIL_WIFI_MODES - 1);
        else if (!strcmp(line, "lit")) foil_settings.stay = clamp(atoi(eq), 5, 300);
        /* Up to 0.2.85. Twenty seconds was what everybody had without choosing, and it was too short. */
        else if (!strcmp(line, "stay") && atoi(eq) != 20) foil_settings.stay = clamp(atoi(eq), 5, 300);
        else if (!strcmp(line, "tone")) foil_settings.tone = clamp(atoi(eq), 0, FOIL_TONES - 1);
        else if (!strcmp(line, "charge")) foil_settings.charge = clamp(atoi(eq), 0, FOIL_CHARGE_MODES - 1);
        else if (!strcmp(line, "blue")) foil_settings.blue = atoi(eq) != 0;
        else if (!strcmp(line, "menu")) read_order(eq, foil_settings.menu, FOIL_MENU);
        else if (!strcmp(line, "apps")) read_order(eq, foil_settings.apps, FOIL_APPS);
        else if (!strcmp(line, "place")) foil_settings.place = clamp(atoi(eq), 0, 2);
        else if (!strcmp(line, "touch")) {
            int t[4];
            if (sscanf(eq, "%d,%d,%d,%d", &t[0], &t[1], &t[2], &t[3]) == 4 && is_trim(t[0], t[1]) && is_trim(t[2], t[3]))
                memcpy(foil_settings.touch, t, sizeof t);
        }
        else if (!strcmp(line, "last")) snprintf(foil_settings.last, sizeof foil_settings.last, "%s", eq);
    }
    fclose(f);
    port_touch_trim(foil_settings.touch);
}

void foil_settings_save(void)
{
    char path[200], text[760], look[FOIL_LOOK * 4 + 1] = "", menu[FOIL_MENU + 1], apps[FOIL_APPS + 1];
    conf_path(path, sizeof path);
    for (int i = 0; i < FOIL_LOOK; i++) snprintf(look + strlen(look), sizeof look - strlen(look), i ? ".%d" : "%d", foil_settings.look[i]);
    const int n = snprintf(text, sizeof text, "theme=%d\npad=%d\nbig=%d\nbrightness=%d\nvolume=%d\neffects=%d\nclock=%d\ndark=%d\noff=%d\nlock=%d\nface=%d\nlook=%s\ngif=%s\nampm=%d\nahead=%ld\ndate=%d\nsky=%d\nlang=%d\npalette=%d\ncity=%d\nradio=%d\ntall=%d\nplace=%d\ncharge=%d\ntone=%d\nlit=%d\nblue=%d\nmenu=%s\napps=%s\ntouch=%d,%d,%d,%d\nlast=%s\n",
                           foil_settings.theme, foil_settings.pad, foil_settings.big, foil_settings.brightness,
                           foil_settings.volume, foil_settings.effects, foil_settings.rest_clock, foil_settings.dark, foil_settings.off, foil_settings.lock > 7 ? foil_settings.lock + 2 : foil_settings.lock, foil_settings.face, look, foil_settings.gif, foil_settings.ampm, foil_settings.ahead, foil_settings.date, foil_settings.sky, foil_settings.lang, foil_settings.palette, foil_settings.city, foil_settings.wifi, foil_settings.turn, foil_settings.place, foil_settings.charge, foil_settings.tone, foil_settings.stay, foil_settings.blue,
                           order_letters(foil_settings.menu, FOIL_MENU, menu), order_letters(foil_settings.apps, FOIL_APPS, apps), foil_settings.touch[0], foil_settings.touch[1],
                           foil_settings.touch[2], foil_settings.touch[3], foil_settings.last);
    foil_write_file(path, text, (size_t) n);
}

void foil_game_path(const foil_game_t *game, char *out, int size)
{
    /* A card that has gone leaves a path where there is nothing. */
    const char *home = foil_games_home(game->card);
    snprintf(out, (size_t) size, "%s/games/%s", home ? home : "/gone", game->file);
}

void foil_save_path(const foil_game_t *game, char *out, int size)
{
    snprintf(out, (size_t) size, "%s/saves/%s", port_data_dir(), game->file);
}

bool foil_game_has_save(const foil_game_t *game)
{
    static const char *const kinds[] = {".sav", ".spot", ".spot.was", ".disk"};
    char base[240], path[250];
    struct stat st;
    foil_save_path(game, base, sizeof base);
    for (int i = 0; i < 4; i++) {
        snprintf(path, sizeof path, "%s%s", base, kinds[i]);
        if (stat(path, &st) == 0) return true;
    }
    return false;
}

static int by_name(const void *a, const void *b)
{
    const foil_game_t *x = a, *y = b;
    /* The games, then the apps: a list of games is the head of it. */
    return x->tool != y->tool ? x->tool - y->tool : x->shelf != y->shelf ? x->shelf - y->shelf : strcmp(x->name, y->name);
}

static bool listed(const char *file)
{
    for (int i = 0; i < foil_game_count; i++) {
        if (!strcasecmp(foil_games[i].file, file)) return true;
    }
    return false;
}

/* What each app is for, as core/hub_store.c wrote it down: a file name, a tab and its shelf a line. -1: not in it. */
static uint8_t *shelves;
static size_t shelves_size;
static int shelf_of(const char *file)
{
    const size_t size = strlen(file);
    for (size_t at = 0; shelves && at < shelves_size;) {
        const uint8_t *end = memchr(shelves + at, '\n', shelves_size - at);
        const size_t line = end ? (size_t) (end - shelves) - at : shelves_size - at;
        if (line == size + 2 && shelves[at + size] == '\t' && !strncasecmp((const char *) shelves + at, file, size)) {
            const int shelf = shelves[at + size + 1] - '0';
            return shelf >= 0 && shelf < FOIL_SHELVES ? shelf : FOIL_SHELVES;
        }
        at += line + 1;
    }
    return -1;
}

/* What a game is called, with dots where there is no room for all of it. */
static void call_it(foil_game_t *g, const char *name)
{
    if ((size_t) snprintf(g->name, sizeof g->name, "%s", name) < sizeof g->name) return;
    g->name[sizeof g->name - 4] = 0;
    foil_whole_letters(g->name);
    strcat(g->name, "...");
}

static void scan(bool card)
{
    char dir[200], path[330];
    const char *home = foil_games_home(card);
    if (!home) return;
    snprintf(dir, sizeof dir, "%s/games", home);
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d)) != NULL && foil_game_count < FOIL_MAX_GAMES) {
        const foil_engine_t *engine = foil_engine_for(e->d_name);
        if (!engine || strlen(e->d_name) >= sizeof foil_games[0].file || (card && listed(e->d_name))) continue;
        /* What a Mac leaves beside every file it copies onto a card. */
        if (!strncmp(e->d_name, "._", 2)) continue;
        foil_game_t *g = &foil_games[foil_game_count];
        memset(g, 0, sizeof *g);
        snprintf(g->file, sizeof g->file, "%s", e->d_name);
        snprintf(g->system, sizeof g->system, "%s", engine->id);
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(path, &st) != 0 || st.st_size <= 0) continue;
        g->size = (uint32_t) st.st_size;
        g->card = card;

        /* The name the hub gave it, when it came from there; else the file name. */
        snprintf(path, sizeof path, "%s/%s.name", dir, e->d_name);
        FILE *f = fopen(path, "r");
        if (f) {
            if (fgets(path, sizeof path, f)) path[strcspn(path, "\r\n")] = 0, call_it(g, path);
            fclose(f);
        }
        /* One that was put here by hand says itself what it is called. */
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        const char *tail = strrchr(e->d_name, '.');
        foil_about_app_t about;
        const bool foil = tail && !strcasecmp(tail, ".foil");
        g->tool = foil || !strcmp(g->system, "w4");
        const int listed = g->tool ? shelf_of(e->d_name) : -1;
        g->shelf = (uint8_t) (listed < 0 ? FOIL_SHELVES : listed);
        /* It is asked itself when it has no name, or when the hub's list does not have it. */
        if (foil && (!g->name[0] || listed < 0) && foil_app_about(path, &about)) {
            if (!g->name[0]) snprintf(g->name, sizeof g->name, "%s", about.name[foil_settings.lang != 0]);
            if (listed < 0) g->shelf = (uint8_t) about.shelf;
        }
        if (!g->name[0]) {
            snprintf(path, sizeof path, "%s", e->d_name);
            char *dot = strrchr(path, '.');
            if (dot) *dot = 0;
            for (char *p = path; *p; p++) {
                if (*p == '_' || (*p == '-' && !(p > path && p[-1] == ' ' && p[1] == ' '))) *p = ' '; /* a dash between spaces is one */
            }
            call_it(g, path);
        }
        foil_game_count++;
    }
    closedir(d);
}

void foil_library_scan(void)
{
    foil_core_files_look();
    char path[200];
    snprintf(path, sizeof path, "%s/config/apps.txt", port_home_dir());
    shelves = foil_read_file(path, 64 * 1024, &shelves_size);
    foil_game_count = 0;
    scan(false);
    scan(true);
    foil_big_free(shelves);
    shelves = NULL;
    qsort(foil_games, (size_t) foil_game_count, sizeof *foil_games, by_name);
    foil_tool_count = 0;
    for (int i = 0; i < foil_game_count; i++) foil_tool_count += foil_games[i].tool;
    foil_library_turn++;
    foil_shrink_look();
}

bool foil_library_remove(int index, bool saves)
{
    static const char *const kept[] = {".sav", ".spot", ".spot.was", ".disk"}; /* .was: left when the power went in a game */
    if (index < 0 || index >= foil_game_count) return false;
    char path[260], side[280];
    foil_shrink_hold(true);
    foil_game_path(&foil_games[index], path, sizeof path);
    snprintf(side, sizeof side, "%s.name", path);
    remove(side);
    snprintf(side, sizeof side, "%s/info/%s.json", port_data_dir(), foil_games[index].file);
    remove(side);
    snprintf(side, sizeof side, "%s/info/%s.sum", port_data_dir(), foil_games[index].file);
    remove(side);
    const bool ok = remove(path) == 0;
    if (ok) foil_conf_forget(foil_games[index].file);
    foil_save_path(&foil_games[index], path, sizeof path);
    for (int i = 0; i < 4 && saves; i++) {
        snprintf(side, sizeof side, "%s%s", path, kept[i]);
        remove(side);
    }
    foil_shrink_hold(false);
    foil_library_scan();
    return ok;
}

static uint64_t folder_size(const char *name)
{
    char dir[200], path[480];
    struct stat st;
    uint64_t sum = 0;
    snprintf(dir, sizeof dir, "%s/%s", port_data_dir(), name);
    DIR *d = opendir(dir);
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) sum += (uint64_t) st.st_size;
    }
    if (d) closedir(d);
    return sum;
}

void foil_library_usage(foil_usage_t *out)
{
    memset(out, 0, sizeof *out);
    for (int i = 0; i < foil_game_count; i++) {
        const foil_game_t *g = &foil_games[i];
        if (g->card) continue; /* this is about the device */
        const bool brew = !strcmp(g->system, "w4") || !strcmp(g->system, "app");
        *(!strcmp(g->system, "gb") ? &out->gb : !strcmp(g->system, "nes") ? &out->nes : brew ? &out->brew : &out->more) += g->size;
    }
    out->saves = folder_size("saves");
    out->art = folder_size("art") + folder_size("info");
}
