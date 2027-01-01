/*
 * Runs the cores that are plugged in (foil_core.h) as engines: it reads the game, gives the memory, and keeps the
 * battery and the exact spot. Which cores there are is said by the build: FOIL_PLUGGED, from ports/rust.cmake.
 */
#include "core_engine.h"

#include <ctype.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "keep.h"
#include "rom.h"
#include "port.h"

#define ROOM 16             /* what the memory of a core stands on */
#define QUICK_MOST (256u << 10)
#define BIG_MOST (16u << 20)
#define KINDS 16

static FOIL_FAR foil_engine_t engines[KINDS];
static const foil_core_t *cores[KINDS];
static int count;

static struct {
    foil_core_run_t run;
    const foil_core_t *core; /* NULL: none is open */
    foil_rom_t *rom;         /* read by pieces */
    uint8_t *whole, *quick, *big;
    char extension[8], save[260];
    foil_battery_t battery;
    void *kept;
    uint32_t kept_size;
    bool said, drew;
} now;

static uint32_t read_piece(const foil_core_run_t *run, uint32_t at, void *out, uint32_t bytes)
{
    if (at >= run->rom_size) return 0;
    if (bytes > run->rom_size - at) bytes = run->rom_size - at;
    if (now.whole) return memcpy(out, now.whole + at, bytes), bytes;
    return now.rom ? (uint32_t) foil_rom_read(now.rom, at, out, bytes) : 0;
}

static void say(const foil_core_run_t *run, const char *words)
{
    (void) run;
    foil_engine_fail("%s", words);
    now.said = true;
}

static bool stopped(const char *words)
{
    if (!now.said) foil_engine_fail("%s", words);
    return false;
}

static void close_game(void)
{
    if (now.core && now.core->stop) now.core->stop(&now.run);
    foil_rom_close(now.rom);
    foil_big_free(now.whole);
    free(now.quick);
    foil_big_free(now.big);
    memset(&now, 0, sizeof now);
}

static void *on_even(uint8_t *p) { return (void *) (((uintptr_t) p + ROOM - 1) & ~(uintptr_t) (ROOM - 1)); }

static bool open_with(const foil_core_t *core, const char *path, const char *save)
{
    close_game();
    const char *dot = strrchr(path, '.');
    for (size_t i = 0; dot[1 + i] && i + 1 < sizeof now.extension; i++) now.extension[i] = (char) tolower((unsigned char) dot[1 + i]);
    snprintf(now.save, sizeof now.save, "%s", save);

    size_t size = 0;
    if (core->flags & FOIL_CORE_WHOLE) now.whole = foil_rom_whole(path, core->rom_most, &size);
    else if ((now.rom = foil_rom_open(path))) size = foil_rom_size(now.rom);
    if ((!now.whole && !now.rom) || size > core->rom_most) {
        close_game();
        return stopped("The game file could not be read");
    }
    now.quick = foil_quick_alloc(core->quick + ROOM);
    now.big = foil_big_alloc(core->big + ROOM);
    if (!now.quick || !now.big) {
        close_game();
        return stopped("Out of memory");
    }
    now.run = (foil_core_run_t) {.size = sizeof now.run, .rom_size = (uint32_t) size, .rom = now.whole, .extension = now.extension,
                                 .quick = on_even(now.quick), .big = on_even(now.big), .read = read_piece, .fail = say};
    if (!core->start(&now.run)) {
        const bool said = now.said;
        close_game();
        now.said = said;
        return stopped("The game file could not be read");
    }
    now.core = core;
    now.kept = core->battery(&now.run, &now.kept_size);
    if (!now.kept) now.kept_size = 0;
    foil_battery_load(&now.battery, now.save, now.kept, now.kept_size);
    return true;
}

static bool open_game(const char *path, const char *save)
{
    const foil_engine_t *mine = foil_core_engine_for(path);
    return mine ? open_with(cores[mine - engines], path, save) : stopped("This file cannot run");
}

static const foil_core_t *guest;
static bool open_guest(const char *path, const char *save) { return open_with(guest, path, save); }

static int run_frame(const foil_input_t *in, uint16_t *fb, int16_t *audio)
{
    if (!now.core) return -1;
    bool is_new = false;
    const int32_t made = now.core->frame(&now.run, in->pad, fb, audio, &is_new);
    if (made < 0 || made > FOIL_MAX_AUDIO) return stopped("The game stopped"), -1;
    now.drew = fb && is_new;
    return made;
}

static bool is_new(void) { return now.drew; }

/* The spot is what the core says it is, with the number of its shape before it. */
static bool store_game(bool spot)
{
    if (!now.core) return false;
    const bool kept = foil_battery_store(&now.battery, now.kept, now.kept_size, now.kept_size);
    if (!spot) return kept;
    const uint32_t bytes = now.core->save(&now.run, NULL);
    uint8_t *all = bytes < BIG_MOST ? foil_big_alloc((bytes + 7u) & ~3u) : NULL;
    if (!all) return false;
    memcpy(all, &now.core->spot, 4);
    const bool good = now.core->save(&now.run, all + 4) == bytes && foil_spot_store(now.save, now.core->id, all, (bytes + 7u) & ~3u);
    foil_big_free(all);
    return good && kept;
}

static bool resume_game(void)
{
    size_t size = 0;
    uint8_t *all = now.core ? foil_spot_fetch(now.save, now.core->id, &size) : NULL;
    if (!all) return false;
    const uint32_t bytes = now.core->save(&now.run, NULL);
    const bool good = size == ((bytes + 7u) & ~3u) && !memcmp(all, &now.core->spot, 4) && now.core->load(&now.run, all + 4, bytes);
    foil_big_free(all);
    return good;
}

static bool is_good(const foil_core_t *c)
{
    return c->abi == FOIL_CORE_ABI && c->size >= sizeof *c && c->id && c->id[0] && strlen(c->id) <= 7 && c->label && c->extensions
        && c->width && c->width <= FOIL_MAX_W && c->height && c->height <= FOIL_MAX_H && c->frame_us
        && c->quick <= QUICK_MOST && c->big <= BIG_MOST && c->start && c->frame && c->battery && c->save && c->load;
}

static foil_engine_t as_engine(const foil_core_t *c, bool (*open)(const char *, const char *))
{
    return (foil_engine_t) {.id = c->id, .label = c->label, .extensions = c->extensions, .width = c->width, .height = c->height,
        .frame_us = (int) c->frame_us, .keys = c->keys, .open = open, .frame = run_frame, .changed = is_new, .store = store_game,
        .resume = resume_game, .close = close_game};
}

bool foil_core_plug(const foil_core_t *c)
{
    if (count == KINDS || !is_good(c)) return false;
    cores[count] = c;
    engines[count++] = as_engine(c, open_game);
    return true;
}

const foil_engine_t *foil_core_engine(const foil_core_t *c)
{
    static foil_engine_t engine;
    if (!c || !is_good(c)) return NULL;
    guest = c;
    engine = as_engine(c, open_guest);
    return &engine;
}

#ifdef FOIL_PLUGGED
#define X(core) extern const foil_core_t core;
FOIL_PLUGGED
#undef X
#endif

static void plug_all(void)
{
#ifdef FOIL_PLUGGED
#define X(core) if (!foil_core_plug(&core)) printf("CORE refused " #core "\n");
    FOIL_PLUGGED
#undef X
#endif
}

const foil_engine_t *foil_core_engine_for(const char *path)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, plug_all);
    for (int i = 0; i < count; i++) if (foil_engine_reads(&engines[i], path)) return &engines[i];
    return NULL;
}
