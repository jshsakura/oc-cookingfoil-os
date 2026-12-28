/*
 * Packs the games on the device, a block at a time, whenever nothing is played. The packed
 * copy is written beside the game, read back and compared with it, and only then takes its
 * place. A cut in power at any moment leaves the one or the other.
 */
#include <dirent.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "art.h"
#include "card.h"
#include "engine.h"
#include "port.h"
#include "rom.h"
#include "squeeze.h"

#define SUFFIX ".pack"
#define NAME 240
/* Smaller than this it would take as many blocks of the disk as before. */
#define SMALLEST (16u * 1024)
#define LARGEST (8u << 20)
/* Room that is left for saves while both copies are there. */
#define SPARE (384u * 1024)
#define SEEN 160

size_t foil_game_work(void);
size_t foil_game_pack(const uint8_t *data, size_t n, uint8_t *out, size_t room, void *work);

static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static int holds; /* under the gate */
static _Atomic bool look = true;
static _Atomic int finished;

static struct {
    char name[NAME];
    FILE *in, *out;
    size_t size, block, count, at;
    struct stat was;
    uint32_t *head; /* the two sizes and the table, as they go to the file, behind the magic */
    uint8_t *data, *packed;
    void *work;
    int64_t began;
} job;
/* What was looked at since the last look(), by its number. */
static uint32_t seen[SEEN];
static int seen_count;

void foil_shrink_look(void) { look = true; }
int foil_shrink_done(void) { return finished; }

void foil_shrink_hold(bool hold)
{
    pthread_mutex_lock(&gate);
    holds += hold ? 1 : -1;
    pthread_mutex_unlock(&gate);
}

static bool held(void)
{
    pthread_mutex_lock(&gate);
    const bool h = holds > 0;
    pthread_mutex_unlock(&gate);
    return h;
}

static void game_path(const char *name, const char *tail, char *out, size_t size)
{
    snprintf(out, size, "%s/games/%s%s", port_data_dir(), name, tail);
}

static uint32_t number(const char *name)
{
    uint32_t h = 2166136261u;
    for (const uint8_t *p = (const uint8_t *) name; *p; p++) h = (h ^ *p) * 16777619u;
    return h;
}

static bool is_seen(uint32_t n)
{
    for (int i = 0; i < seen_count; i++) if (seen[i] == n) return true;
    return false;
}

static bool is_pack(const char *path)
{
    char magic[8] = "";
    FILE *f = fopen(path, "rb");
    const bool pack = f && fread(magic, 1, 8, f) == 8 && !memcmp(magic, FOIL_PACK_MAGIC, 8);
    if (f) fclose(f);
    return pack;
}

/* ------------------------------------------------------------------ the picture inside a .foil */

static void take_icon(const char *home, const char *name)
{
    struct { char name[20]; uint32_t at, packed, size; } piece;
    char path[600];
    uint8_t head[12];
    uint16_t count = 0;
    if (foil_art_has(name)) return;
    snprintf(path, sizeof path, "%s/games/%s", home, name);
    FILE *f = fopen(path, "rb");
    if (f && fread(head, 1, 12, f) == 12 && !memcmp(head, "FOILAPP1", 8)) memcpy(&count, head + 8, 2);
    for (int i = 0; i < count && fread(&piece, sizeof piece, 1, f) == 1; i++) {
        if (strncmp(piece.name, "icon", sizeof piece.name)) continue;
        if (!piece.size || piece.size > FOIL_ART_FILE_MAX || piece.packed > piece.size) break;
        uint8_t *in = foil_big_alloc(piece.packed), *out = in;
        bool good = in && fseek(f, (long) piece.at, SEEK_SET) == 0 && fread(in, 1, piece.packed, f) == piece.packed;
        if (good && piece.packed != piece.size) {
            out = foil_big_alloc(piece.size);
            good = out && foil_inflate(in, piece.packed, out, piece.size) == piece.size;
        }
        if (good && foil_art_store(name, out, piece.size)) finished++;
        if (out != in) foil_big_free(out);
        foil_big_free(in);
        break;
    }
    if (f) fclose(f);
}

/* ------------------------------------------------------------------ one game */

static void drop(bool remove_copy)
{
    char path[600];
    if (job.in) fclose(job.in);
    if (job.out) fclose(job.out);
    if (remove_copy) {
        game_path(job.name, SUFFIX, path, sizeof path);
        remove(path);
    }
    foil_big_free(job.head);
    foil_big_free(job.data);
    foil_big_free(job.packed);
    foil_big_free(job.work);
    memset(&job, 0, sizeof job);
}

static size_t head_size(void) { return FOIL_PACK_HEAD + (job.count + 1) * 4; }

static bool begin(const char *name, const struct stat *st)
{
    char path[600];
    uint64_t total = 0, free_bytes = 0;
    port_storage_usage(&total, &free_bytes);
    if (free_bytes < SPARE + (uint64_t) st->st_size / 2) return false;
    snprintf(job.name, sizeof job.name, "%s", name);
    job.was = *st;
    job.size = (size_t) st->st_size;
    /* A Game Boy reads its cartridge in banks of this size; the others are read whole. */
    job.block = !strcmp(foil_engine_for(name)->id, "gb") ? 16 * 1024 : 32 * 1024;
    job.count = (job.size + job.block - 1) / job.block;
    job.began = port_us();
    job.head = foil_big_alloc(head_size() - 8);
    job.data = foil_big_alloc(job.block);
    job.packed = foil_big_alloc(job.block + 1);
    job.work = foil_big_alloc(foil_game_work());
    game_path(name, "", path, sizeof path);
    job.in = fopen(path, "rb");
    game_path(name, SUFFIX, path, sizeof path);
    job.out = job.in ? fopen(path, "wb") : NULL;
    bool good = job.out && job.head && job.data && job.packed && job.work;
    /* The head stays empty until the rest is there: a copy cut short is not taken for a whole one. */
    memset(job.packed, 0, good ? job.block : 0);
    for (size_t left = good ? head_size() : 0; left && good;) {
        const size_t n = left < job.block ? left : job.block;
        good = fwrite(job.packed, 1, n, job.out) == n;
        left -= n;
    }
    if (good) {
        job.head[0] = (uint32_t) job.size;
        job.head[1] = (uint32_t) job.block;
        job.head[2] = (uint32_t) head_size();
    } else {
        drop(true);
    }
    return good;
}

static size_t block_size(size_t i) { return i + 1 < job.count ? job.block : job.size - i * job.block; }

/* Whether what is on the disk now gives back the game, bit for bit. */
static bool verify(void)
{
    char path[600];
    game_path(job.name, SUFFIX, path, sizeof path);
    foil_rom_t *copy = foil_rom_open(path);
    bool same = copy && foil_rom_size(copy) == job.size && fseek(job.in, 0, SEEK_SET) == 0;
    for (size_t i = 0; i < job.count && same; i++) {
        const size_t n = block_size(i);
        same = fread(job.data, 1, n, job.in) == n && foil_rom_read(copy, i * job.block, job.packed, n) == n && !memcmp(job.data, job.packed, n);
        if (held()) same = false;
    }
    foil_rom_close(copy);
    return same;
}

static void finish(void)
{
    char path[600], copy[600];
    struct stat now;
    bool good = fseek(job.out, 0, SEEK_SET) == 0 && fwrite(FOIL_PACK_MAGIC, 1, 8, job.out) == 8
        && fwrite(job.head, 1, head_size() - 8, job.out) == head_size() - 8;
    good = fclose(job.out) == 0 && good;
    job.out = NULL;
    good = good && verify();
    fclose(job.in);
    job.in = NULL;
    game_path(job.name, "", path, sizeof path);
    game_path(job.name, SUFFIX, copy, sizeof copy);
    pthread_mutex_lock(&gate);
    /* It may have been deleted, replaced or opened meanwhile. */
    good = good && !holds && stat(path, &now) == 0 && now.st_size == job.was.st_size && now.st_mtime == job.was.st_mtime;
    if (good) {
        remove(path);
        good = rename(copy, path) == 0;
    }
    pthread_mutex_unlock(&gate);
    if (good) {
        finished++;
        printf("PACK %u -> %u in %d ms %s\n", (unsigned) job.size, (unsigned) job.head[2 + job.count],
               (int) ((port_us() - job.began) / 1000), job.name);
    }
    drop(!good);
}

static bool one_block(void)
{
    const size_t n = block_size(job.at);
    const size_t packed = fread(job.data, 1, n, job.in) == n ? foil_game_pack(job.data, n, job.packed, job.block + 1, job.work) : 0;
    if (!packed || fwrite(job.packed, 1, packed, job.out) != packed) return false;
    job.head[3 + job.at] = job.head[2 + job.at] + (uint32_t) packed;
    job.at++;
    return true;
}

/* ------------------------------------------------------------------ which one */

/* What a cut in power left. A whole copy without its game is the game. */
static void mend(const char *file)
{
    char copy[600], path[600];
    struct stat st;
    char name[NAME];
    snprintf(name, sizeof name, "%.*s", (int) (strlen(file) - strlen(SUFFIX)), file);
    game_path(name, "", path, sizeof path);
    game_path(name, SUFFIX, copy, sizeof copy);
    if (stat(path, &st) != 0 && is_pack(copy) && rename(copy, path) == 0) finished++;
    else remove(copy);
}

/* Games on a card stay as they are: there is room, and they may be someone's own files. */
static void card_icons(void)
{
    char path[300];
    const char *home = foil_games_home(true);
    if (!home) return;
    snprintf(path, sizeof path, "%s/games", home);
    DIR *d = opendir(path);
    for (struct dirent *e; d && (e = readdir(d)) != NULL && !held();) {
        const foil_engine_t *engine = strlen(e->d_name) < NAME ? foil_engine_for(e->d_name) : NULL;
        if (engine && !strcmp(engine->id, "app")) take_icon(home, e->d_name);
    }
    if (d) closedir(d);
}

/* The next game that is not packed. False when there is none. */
static bool next(char *name, struct stat *st)
{
    char path[600];
    bool found = false;
    snprintf(path, sizeof path, "%s/games", port_data_dir());
    DIR *d = opendir(path);
    for (struct dirent *e; d && !found && (e = readdir(d)) != NULL;) {
        const size_t length = strlen(e->d_name);
        const uint32_t n = number(e->d_name);
        if (length >= NAME || is_seen(n)) continue;
        if (seen_count == SEEN) break;
        if (length > strlen(SUFFIX) && !strcmp(e->d_name + length - strlen(SUFFIX), SUFFIX)) {
            if (port_on_card()) continue;
            /* The folder has changed: it is gone through again from the start. */
            mend(e->d_name);
            closedir(d);
            d = opendir(path);
            continue;
        }
        const foil_engine_t *engine = foil_engine_for(e->d_name);
        if (!engine) continue;
        seen[seen_count++] = n;
        if (!strcmp(engine->id, "app")) {
            take_icon(port_data_dir(), e->d_name); /* it is packed as it comes */
            continue;
        }
        if (port_on_card()) continue;
        snprintf(name, NAME, "%s", e->d_name);
        char game[600];
        game_path(name, "", game, sizeof game);
        found = stat(game, st) == 0 && st->st_size > SMALLEST && st->st_size <= LARGEST && !is_pack(game);
    }
    if (d) closedir(d);
    if (!found) card_icons();
    return found;
}

bool foil_shrink_step(void)
{
    static bool idle;
    if (held()) {
        /* The memory is wanted, and the file may be the one that is played. */
        if (job.name[0]) {
            drop(true);
            look = true;
        }
        return false;
    }
    if (!job.name[0]) {
        char name[NAME];
        struct stat st;
        if (atomic_exchange(&look, false)) seen_count = 0, idle = false;
        if (idle) return false;
        if (!next(name, &st)) {
            idle = true;
            return false;
        }
        begin(name, &st);
        return true;
    }
    if (!one_block()) drop(true);
    else if (job.at == job.count) finish();
    return true;
}
