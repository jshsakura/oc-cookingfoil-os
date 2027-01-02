/*
 * Only files whose kind is known are ever touched. Settings, notes, alarms and the to-do
 * list are no kind here, so nothing in this file can take them.
 */
#include "clean.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "art.h"
#include "card.h"
#include "engine.h"
#include "port.h"

enum { BATCH = 24, NAME = 256, OLD_S = 10 * 60 };

typedef struct {
    foil_clean_t kind;
    bool playing, fetching;
} asked_t;

static bool there(const char *folder, const char *name, size_t length)
{
    char path[520];
    struct stat st;
    if (!strcmp(folder, "games")) return foil_games_have(name, length);
    snprintf(path, sizeof path, "%s/%s/%.*s", port_data_dir(), folder, (int) length, name);
    return stat(path, &st) == 0;
}

/* The length of `name` without `tail`, or 0 when it does not end so. */
static size_t without(const char *name, const char *tail)
{
    const size_t n = strlen(name), t = strlen(tail);
    return n > t && !strcmp(name + n - t, tail) ? n - t : 0;
}

static bool half_written(const char *folder, const char *name, const struct stat *st)
{
    /* FAT cannot rename over a file: a cut in power may leave the new copy as the only one. That one stays. */
    const size_t base = without(name, ".new");
    if (!base || !there(folder, name, base)) return false;
    /* And someone may be writing it this moment. */
    const time_t age = time(NULL) - st->st_mtime;
    return age > OLD_S;
}

static bool lost_save(const char *name)
{
    static const char *const TAILS[] = {".spot.was", ".sav", ".spot", ".disk"};
    char base[NAME];
    const size_t whole = without(name, ".new");
    snprintf(base, sizeof base, "%.*s", (int) (whole ? whole : strlen(name)), name);
    for (size_t i = 0; i < sizeof TAILS / sizeof *TAILS; i++) {
        const size_t game = without(base, TAILS[i]);
        if (game) return !there("games", base, game);
    }
    return false; /* not a save this system made */
}

static bool goes(const asked_t *a, const char *folder, const char *name, const struct stat *st)
{
    switch (a->kind) {
    case FOIL_CLEAN_TEMP: {
        if (half_written(folder, name, st)) return true;
        if (!strcmp(folder, "games")) {
            const size_t game = without(name, ".name");
            return !a->fetching && (without(name, ".part") || (game && !there("games", name, game)));
        }
        if (!strcmp(folder, "music")) return !a->fetching && without(name, ".part");
        if (!strcmp(folder, "saves")) {
            /* Without the spot it was set aside for, it is the only one (sitting.h). */
            const size_t was = without(name, ".was");
            return !a->playing && without(name, ".spot.was") && there(folder, name, was);
        }
        return !strcmp(folder, "config") && !strncmp(name, "shop-", 5) && without(name, ".bin");
    }
    case FOIL_CLEAN_LOST: return !foil_card_missed() && lost_save(name);
    case FOIL_CLEAN_SAVES: return !a->playing;
    case FOIL_CLEAN_ART: {
        char key[FOIL_ART_NAME];
        return strcmp(folder, "art") || !foil_art_of_game(foil_art_file_key(name, key, sizeof key) ? key : name);
    }
    case FOIL_CLEAN_VOICE: return true;
    default: return false;
    }
}

/* A folder is not changed while it is being read, so names are gathered first, some at a time. */
static uint64_t sweep(const asked_t *a, const char *folder, bool now)
{
    char dir[200], path[520];
    char (*names)[NAME] = now ? foil_big_alloc(BATCH * NAME) : NULL;
    uint64_t sum = 0;
    snprintf(dir, sizeof dir, "%s/%s", !strcmp(folder, "config") ? port_home_dir() : !strcmp(folder, "voice") ? port_bulk_dir() : port_data_dir(), folder);
    if (now && !names) return 0;
    for (bool more = true; more;) {
        int count = 0, gone = 0;
        DIR *d = opendir(dir);
        for (struct dirent *e; d && (e = readdir(d)) != NULL && count < BATCH;) {
            struct stat st;
            if (strlen(e->d_name) >= NAME) continue;
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || !goes(a, folder, e->d_name, &st)) continue;
            if (now) snprintf(names[count++], NAME, "%s", e->d_name);
            else sum += (uint64_t) st.st_size;
        }
        if (d) closedir(d);
        for (int i = 0; i < count; i++) {
            struct stat st;
            snprintf(path, sizeof path, "%s/%s", dir, names[i]);
            const bool known = stat(path, &st) == 0;
            if (!known || remove(path) != 0) continue;
            sum += (uint64_t) st.st_size;
            gone++;
        }
        more = count == BATCH && gone;
    }
    foil_big_free(names);
    return sum;
}

uint64_t foil_clean(foil_clean_t kind, bool now, bool playing, bool fetching)
{
    const asked_t a = {kind, playing, fetching};
    static const char *const FOLDERS[] = {"games", "saves", "config", "art", "info", "notes", "voice", "music"};
    uint64_t sum = 0;
    switch (kind) {
    case FOIL_CLEAN_TEMP:
        for (size_t i = 0; i < sizeof FOLDERS / sizeof *FOLDERS; i++) sum += sweep(&a, FOLDERS[i], now);
        return sum;
    case FOIL_CLEAN_ART:
        sum = sweep(&a, "art", false);
        /* The posters' own code lets them go: it knows which are on a screen. Halves are left for the sweep. */
        if (now) foil_art_trim(0, foil_art_of_game), sweep(&a, "art", true);
        return sum + sweep(&a, "info", now);
    case FOIL_CLEAN_LOST: case FOIL_CLEAN_SAVES: return sweep(&a, "saves", now);
    case FOIL_CLEAN_VOICE: return sweep(&a, "voice", now);
    default: return 0;
    }
}

/* foil_write_file() and those like it close "x.new", remove "x" and rename. FAT writes the size of a file into its folder
 * when it is closed and not before, so one that was cut while it was written says 0 there. Nobody writes this early:
 * a newer one beside its older one is left from a cut as well, and would come up again once the older one is deleted. */
int foil_clean_mend(void)
{
    static const char *const FOLDERS[] = {"games", "saves", "config", "info", "notes", "rec", ""};
    char dir[200], path[520], to[520];
    char (*names)[NAME] = foil_big_alloc(BATCH * NAME);
    int mended = 0;
    for (size_t i = 0; names && i < sizeof FOLDERS / sizeof *FOLDERS; i++) {
        int count = 0;
        snprintf(dir, sizeof dir, "%s%s%s", !strcmp(FOLDERS[i], "config") ? port_home_dir() : port_data_dir(), *FOLDERS[i] ? "/" : "", FOLDERS[i]);
        DIR *d = opendir(dir);
        for (struct dirent *e; d && count < BATCH && (e = readdir(d)) != NULL;) {
            struct stat st;
            if (strlen(e->d_name) >= NAME || !without(e->d_name, ".new")) continue;
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            if (stat(path, &st) == 0 && S_ISREG(st.st_mode)) snprintf(names[count++], NAME, "%s", e->d_name);
        }
        if (d) closedir(d);
        for (int n = 0; n < count; n++) {
            struct stat st;
            snprintf(path, sizeof path, "%s/%s", dir, names[n]);
            snprintf(to, sizeof to, "%s/%.*s", dir, (int) without(names[n], ".new"), names[n]);
            if (stat(path, &st) != 0) continue;
            struct stat older;
            if (!st.st_size || stat(to, &older) == 0) remove(path);
            else if (rename(path, to) == 0) mended++;
        }
    }
    foil_big_free(names);
    return mended;
}
