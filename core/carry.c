#include "carry.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "card.h"
#include "engine.h"
#include "port.h"
#include "rom.h"
#include "sha256.h"

#define PIECE (32 * 1024)
#define BITE (4 * 1024)
/* What a move leaves free, as a download does. */
#define SPARE (256 * 1024)
#define STACK 6144

static FOIL_FAR struct {
    char file[112], from[340], to[340], half[350];
    uint32_t size;
} job; /* written only while nothing runs */
static _Atomic int percent = -1;
static _Atomic int ended = FOIL_CARRY_NONE;

int foil_carry_percent(void) { return percent; }
bool foil_carry_is(const char *file) { return percent >= 0 && !strcasecmp(job.file, file); }
foil_carry_end_t foil_carry_end(void) { return (foil_carry_end_t) atomic_exchange(&ended, FOIL_CARRY_NONE); }

/* Reads all of `in`, and writes it to `out` unless that is NULL. */
static bool go_through(FILE *in, FILE *out, uint8_t *piece, uint8_t sum[32], int from, int share)
{
    foil_sha256_t s;
    uint32_t done = 0;
    foil_sha256_begin(&s);
    for (size_t n; (n = fread(piece, 1, PIECE, in)) > 0;) {
        /* In small bites: whoever looks for a file meanwhile waits for one of them, and the flash takes half a second
         * for a whole piece. */
        for (size_t at = 0; out && at < n; at += BITE) {
            const size_t bite = n - at < BITE ? n - at : BITE;
            if (fwrite(piece + at, 1, bite, out) != bite) return false;
        }
        foil_sha256_add(&s, piece, n);
        done += (uint32_t) n;
        usleep(1000); /* a game that is played meanwhile gets its turn */
        percent = from + (int) ((uint64_t) done * (unsigned) share / job.size);
    }
    foil_sha256_end(&s, sum);
    return !ferror(in) && done == job.size;
}

static bool copy(uint8_t *piece)
{
    uint8_t was[32], is[32];
    FILE *in = fopen(job.from, "rb"), *out = in ? fopen(job.half, "wb") : NULL;
    bool good = out && go_through(in, out, piece, was, 0, 70);
    if (out) good = fclose(out) == 0 && good;
    if (in) fclose(in);
    if (!good) return false;
    in = fopen(job.half, "rb");
    good = in && go_through(in, NULL, piece, is, 70, 29) && !memcmp(was, is, sizeof is);
    if (in) fclose(in);
    return good;
}

/* The name the hub gave it lies beside it, and goes first: a scan must never see the game without it. */
static bool copy_name(void)
{
    char side[360], name[160];
    snprintf(side, sizeof side, "%s.name", job.from);
    FILE *f = fopen(side, "rb");
    if (!f) return true;
    const size_t n = fread(name, 1, sizeof name, f);
    fclose(f);
    snprintf(side, sizeof side, "%s.name", job.to);
    return foil_write_file(side, name, n);
}

static void *work(void *unused)
{
    (void) unused;
    char side[360];
    struct stat st;
    uint8_t *piece = foil_big_alloc(PIECE);
    bool good = piece && copy(piece) && copy_name();
    if (good) {
        remove(job.to); /* FAT cannot rename over a file */
        good = rename(job.half, job.to) == 0;
    }
    if (good) {
        remove(job.from);
        snprintf(side, sizeof side, "%s.name", job.from);
        remove(side);
    } else {
        remove(job.half);
        if (stat(job.to, &st) != 0) snprintf(side, sizeof side, "%s.name", job.to), remove(side);
    }
    foil_big_free(piece);
    foil_shrink_hold(false);
    percent = -1;
    ended = good ? FOIL_CARRY_DONE : FOIL_CARRY_FAILED;
    return NULL;
}

const char *foil_carry_start(const foil_game_t *game)
{
    const char *from = foil_games_home(game->card), *to = foil_games_home(!game->card);
    uint64_t all = 0, left = 0;
    struct stat st;
    if (percent >= 0 || ended != FOIL_CARRY_NONE) return "Another app is being moved";
    if (!from || !to) return "The SD card is not in";
    snprintf(job.file, sizeof job.file, "%s", game->file);
    snprintf(job.from, sizeof job.from, "%s/games/%s", from, game->file);
    snprintf(job.to, sizeof job.to, "%s/games/%s", to, game->file);
    snprintf(job.half, sizeof job.half, "%s.part", job.to);
    if (stat(job.from, &st) != 0 || st.st_size <= 0) return "This app cannot be read";
    job.size = (uint32_t) st.st_size;
    if (game->card) port_storage_usage(&all, &left);
    else port_card_usage(&all, &left);
    if (left < (uint64_t) job.size + SPARE) return "Not enough room there";
    if (!game->card) foil_card_used();

    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
#ifdef ESP_PLATFORM
    pthread_attr_setstacksize(&attr, STACK);
#endif
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    foil_shrink_hold(true);
    percent = 0;
    const bool up = pthread_create(&thread, &attr, work, NULL) == 0;
    pthread_attr_destroy(&attr);
    if (up) return NULL;
    percent = -1;
    foil_shrink_hold(false);
    return "It could not be moved";
}
