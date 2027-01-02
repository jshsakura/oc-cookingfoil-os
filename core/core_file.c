#include "core_file.h"

#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#include "port.h"
#include "core_engine.h"
#include "core_host.h"
#include "keep.h"
#include "rom.h"
#include "squeeze.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

size_t foil_lzma_size(const uint8_t *data, size_t size);
size_t foil_lzma_work(void);
bool foil_lzma_unpack(const uint8_t *data, size_t size, uint8_t *out, size_t room, uint16_t *work);

#if defined(CONFIG_IDF_TARGET_ESP32P4)
#define CHIP 18
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
#define CHIP 9
#else
#define CHIP 0 /* looks at them, and runs none */
#endif

#define PAGE 65536u
#define ROOM_MOST (4u << 20)
#define FILES 12
/* Those that come with the firmware, behind its image (port_asset()): FOIL_CORES_WITHIN, as "a.core", "b.core", from the
 * build. A file in the folder that plays the same goes before them. */
#ifdef FOIL_CORES_WITHIN
static const char *const WITHIN[] = {FOIL_CORES_WITHIN};
#endif
#define KINDS 16
enum { KIND_ENGINE, KIND_CORE };

typedef struct {
    char magic[8];
    uint16_t version, chip;
    uint32_t host, image, room, fixes, slots, slots_at, list_at, crc, packed;
    uint16_t kind, engines;
} head_t;
typedef struct {
    char id[8], label[24], extensions[32];
    uint16_t width, height, keys, zero;
    uint32_t frame_us, more[3];
} about_t;
_Static_assert(sizeof(head_t) == 52 && sizeof(about_t) == 88, "the file says how they lie");

static FOIL_FAR struct {
    char name[FILES][32];
    bool within[FILES];
    about_t about[KINDS];
    foil_engine_t engine[KINDS];
    uint8_t file[KINDS], place[KINDS]; /* which file, and which in its list */
    int count;
} have;

static struct {
    const foil_engine_t *engine;
    uint8_t *memory, *run;
    size_t room;
} now;

/* ---- what is there */

#ifndef ESP_PLATFORM
static const char *port_core_dir(void)
{
    static char dir[300];
    snprintf(dir, sizeof dir, "%s/cores", port_data_dir());
    return dir;
}
#endif

static bool is_text(const char *s, size_t room) { return s[0] && memchr(s, 0, room); }

static bool head_is_good(const head_t *h)
{
    return !memcmp(h->magic, "FOILCORE", 8) && h->version == 1 && (h->chip == CHIP || !CHIP) && h->host == FOIL_HOST
        && h->image && h->image <= h->room && h->room <= ROOM_MOST && !(h->image & 3) && h->fixes <= h->image / 2 && h->slots
        && !(h->slots_at & 3) && h->slots_at < h->image && h->slots <= (h->image - h->slots_at) / 4 && h->engines && h->engines <= 4
        && !(h->list_at & 3) && h->list_at < h->image && h->engines <= (h->image - h->list_at) / 4 && h->packed && h->packed <= ROOM_MOST
        && h->kind <= KIND_CORE;
}

static bool read_head(FILE *f, head_t *h) { return f && fread(h, sizeof *h, 1, f) == 1 && head_is_good(h); }

/* One of them, wherever it lies: in the folder, or in the flash beside the firmware. */
typedef struct {
    FILE *f;
    const uint8_t *whole, *at;
    size_t left;
} from_t;

static from_t open_file(int file)
{
    from_t from = {0};
#ifdef FOIL_CORES_WITHIN
    if (have.within[file]) return from.at = from.whole = port_asset(have.name[file], &from.left), from;
#endif
    char path[340];
    snprintf(path, sizeof path, "%s/%s", port_core_dir(), have.name[file]);
    from.f = fopen(path, "rb");
    return from;
}

static bool next(from_t *from, void *to, size_t size)
{
    if (from->f) return fread(to, 1, size, from->f) == size;
    if (!from->at || size > from->left) return false;
    memcpy(to, from->at, size);
    from->at += size, from->left -= size;
    return true;
}

static bool next_head(from_t *from, head_t *h) { return next(from, h, sizeof *h) && head_is_good(h); }
static void close_from(from_t *from)
{
    if (from->f) fclose(from->f);
#ifdef FOIL_CORES_WITHIN
    port_asset_done(from->whole);
#endif
}

/* ---- one that plays */

static void drop(void)
{
#if CHIP
    if (now.run) port_code_drop(now.run, now.room);
#endif
    free(now.memory);
    memset(&now, 0, sizeof now);
}

#if CHIP
#define X(name) (void *) name,
static void *const HOST[] = {FOIL_HOST_LIST};
#undef X

static uint8_t *unpack(from_t *from, const head_t *h, size_t *room)
{
    const size_t whole = h->image + h->fixes * 4u, more = whole > h->room ? whole : h->room;
    *room = (more + PAGE - 1) & ~(size_t) (PAGE - 1);
    uint8_t *packed = foil_big_alloc(h->packed), *to = heap_caps_aligned_calloc(PAGE, 1, *room, MALLOC_CAP_SPIRAM);
    uint16_t *work = malloc(foil_lzma_work());
    const bool good = packed && to && work && next(from, packed, h->packed) && foil_lzma_size(packed, h->packed) == whole
        && foil_lzma_unpack(packed, h->packed, to, whole, work) && foil_crc32(to, whole) == h->crc;
    free(work);
    foil_big_free(packed);
    if (good) return to;
    free(to);
    return NULL;
}

static const foil_engine_t *load(int which)
{
    head_t h;
    if (foil_big_left() < (2u << 20)) return NULL;
    from_t from = open_file(have.file[which]);
    bool good = next_head(&from, &h) && have.place[which] < h.engines && h.slots <= sizeof HOST / sizeof *HOST;
    about_t passed;
    for (int i = 0; good && i < h.engines; i++) good = next(&from, &passed, sizeof passed);
    if (good) now.memory = unpack(&from, &h, &now.room);
    close_from(&from);
    if (!now.memory) return NULL;
    now.run = port_code_place(now.memory, now.room);
    if (!now.run || (uintptr_t) now.run & (PAGE - 1)) return NULL;

    const uint16_t base = (uint16_t) ((uintptr_t) now.run >> 16);
    const uint32_t *fix = (const uint32_t *) (now.run + h.image);
    for (uint32_t i = 0, at = 0; i < h.fixes; i++) {
        at += fix[i];
        if ((at & 1) || at >= h.image) return NULL;
        *(uint16_t *) (now.run + at) += base;
    }
    memcpy(now.run + h.slots_at, HOST, h.slots * sizeof *HOST);
    memset(now.run + h.image, 0, now.room - h.image);
    port_code_ready(now.run, now.room);
    const void *one = ((const void *const *) (now.run + h.list_at))[have.place[which]];
    return h.kind == KIND_CORE ? foil_core_engine(one) : one;
}
#else
static const foil_engine_t *load(int which) { return (void) which, NULL; }
#endif

static void close_file(void)
{
    if (now.engine) now.engine->close();
    drop();
}

static bool open_file_game(const char *path, const char *save)
{
    close_file();
    const foil_engine_t *mine = foil_core_file_for(path);
    now.engine = mine ? load((int) (mine - have.engine)) : NULL;
    if (!now.engine) {
        drop();
        foil_engine_fail("The console could not be started");
        return false;
    }
    if (now.engine->open(path, save)) return true;
    now.engine = NULL; /* what fails to open is closed */
    drop();
    return false;
}

static int frame(const foil_input_t *in, uint16_t *fb, int16_t *audio) { return now.engine ? now.engine->frame(in, fb, audio) : -1; }
static bool changed(void) { return !now.engine || !now.engine->changed || now.engine->changed(); }
static bool store(bool spot) { return now.engine && now.engine->store(spot); }
static bool resume(void) { return now.engine && now.engine->resume(); }

/* Other threads ask while this goes on, so what stays the same is written over with the same, and only the new count tells. */
static int take(int file, int count)
{
    const char *name = have.name[file];
    head_t h;
    from_t from = open_file(file);
    const bool good = next_head(&from, &h);
    if (!good) printf("CORE refused %s\n", name);
    for (int i = 0; good && i < h.engines && count < KINDS; i++) {
        about_t *a = &have.about[count];
        if (!next(&from, a, sizeof *a)) break;
        if (!is_text(a->id, sizeof a->id) || !is_text(a->label, sizeof a->label) || !is_text(a->extensions, sizeof a->extensions)
            || !a->width || a->width > FOIL_MAX_W || !a->height || a->height > FOIL_MAX_H || a->frame_us < 1000 || a->frame_us > 100000) {
            printf("CORE refused %s\n", name);
            break;
        }
        have.file[count] = (uint8_t) file;
        have.place[count] = (uint8_t) i;
        have.engine[count++] = (foil_engine_t) {.id = a->id, .label = a->label, .extensions = a->extensions, .width = a->width,
            .height = a->height, .keys = a->keys, .frame_us = (int) a->frame_us, .open = open_file_game, .frame = frame, .changed = changed,
            .store = store, .resume = resume, .close = close_file};
    }
    close_from(&from);
    return count;
}

void foil_core_files_look(void)
{
    int files = 0, count = 0;
    if (now.engine) return;
    DIR *d = opendir(port_core_dir());
    for (struct dirent *e; d && files < FILES && (e = readdir(d)) != NULL;) {
        const size_t n = strlen(e->d_name);
        if (n <= 5 || n >= sizeof have.name[0] || strcasecmp(e->d_name + n - 5, ".core") || !strncmp(e->d_name, "._", 2)) continue;
        strcpy(have.name[files], e->d_name);
        have.within[files] = false;
        count = take(files, count);
        files++;
    }
    if (d) closedir(d);
#ifdef FOIL_CORES_WITHIN
    for (size_t i = 0; i < sizeof WITHIN / sizeof *WITHIN && files < FILES; i++) {
        snprintf(have.name[files], sizeof have.name[files], "%s", WITHIN[i]);
        have.within[files] = true;
        count = take(files, count);
        files++;
    }
#endif
    have.count = count;
}

const foil_engine_t *foil_core_file_for(const char *path)
{
    for (int i = 0; i < have.count; i++) if (foil_engine_reads(&have.engine[i], path)) return &have.engine[i];
    return NULL;
}

int foil_core_file_count(void) { return have.count; }

/* Goes through what the card offers; `takes` brings it in. How many there were, or were brought. */
static int offered(bool takes)
{
    char from[340], to[340], half[346];
    int count = 0;
    if (!port_card_dir()) return 0;
    snprintf(from, sizeof from, "%s/cores", port_card_dir());
    DIR *d = opendir(from);
    for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
        const size_t n = strlen(e->d_name);
        struct stat st;
        head_t h;
        if (n <= 5 || n >= sizeof have.name[0] || strcasecmp(e->d_name + n - 5, ".core") || !strncmp(e->d_name, "._", 2)) continue;
        snprintf(from, sizeof from, "%s/cores/%s", port_card_dir(), e->d_name);
        snprintf(to, sizeof to, "%s/%s", port_core_dir(), e->d_name);
        if (stat(to, &st) == 0) continue;
        FILE *in = fopen(from, "rb");
        const bool is_ours = read_head(in, &h);
        if (is_ours && takes) {
            mkdir(port_core_dir(), 0775);
            snprintf(half, sizeof half, "%s.part", to);
            FILE *out = fopen(half, "wb");
            char *piece = malloc(4096);
            bool good = out && piece && fseek(in, 0, SEEK_SET) == 0;
            for (size_t got; good && (got = fread(piece, 1, 4096, in)) > 0;) good = fwrite(piece, 1, got, out) == got;
            good = good && !ferror(in);
            if (out) good = fclose(out) == 0 && good;
            free(piece);
            good = good && rename(half, to) == 0;
            if (!good) remove(half);
            count += good;
        } else {
            count += is_ours;
        }
        if (in) fclose(in);
    }
    if (d) closedir(d);
    return count;
}
int foil_core_files_new(void) { return offered(false); }
int foil_core_files_take(void) { return offered(true); }
