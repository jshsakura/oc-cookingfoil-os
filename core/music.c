/* The songs there are and their covers. They are found in music_files.c, the sound is in music_play.c. */
#include "music.h"
#ifdef FOIL_MUSIC

#include "music_inner.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#endif

#include "app.h"
#include "art.h"
#include "engine.h"
#include "src/libs/tjpgd/tjpgd.h"
#include "src/misc/cache/instance/lv_image_cache.h"

enum {
    STACK = 32 * 1024, /* unpacking a song takes up to 20 of it at once: Opus */
#if CONFIG_IDF_TARGET_ESP32S3
    SHELF = 2,           /* covers kept, 60 KB each */
    PICTURE = 480,       /* one with more pixels a side is unpacked with some left out */
#else
    SHELF = 48,
    PICTURE = 1600,
#endif
    WISHES = 16,         /* covers a page may be waiting for */
    PICTURE_MAX = 3200,  /* pixels a side; unpacking takes four bytes for each that is kept */
    JPEG_ROOM = 16 * 1024,
};

typedef struct {
    char id[24];
    uint16_t *disc;   /* FOIL_DISC squared, for the round glass */
    uint16_t *pixels; /* FOIL_ART_SIDE squared, or NULL when the file has none that can be shown */
} arrival_t;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    bool up, look, looked;
    char wish[WISHES][24];
    /* arrived, until the interface takes it */
    foil_song_t *songs;
    int count;
    arrival_t cover;
} files = {.lock = PTHREAD_MUTEX_INITIALIZER, .wake = PTHREAD_COND_INITIALIZER};

/* The interface's own; no lock. */
static struct {
    foil_song_t *songs;
    int count;
    bool ready;
} own;

static void hold(void) { pthread_mutex_lock(&files.lock); }
static void let(void) { pthread_mutex_unlock(&files.lock); }
static void wake(void) { pthread_cond_signal(&files.wake); }

bool music_thread(void *(*run)(void *))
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
    mine.thread_name = "music";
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

/* ------------------------------------------------------------------ covers */

typedef struct {
    const uint8_t *data;
    size_t size, at;
    uint8_t *rgba;
    unsigned wide, each; /* of so many pixels one is kept */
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
        for (unsigned x = r->left; x <= r->right; x++, from += 3) {
            if (y % j->each || x % j->each || x / j->each >= j->wide) continue;
            uint8_t *to = j->rgba + ((size_t) (y / j->each) * j->wide + x / j->each) * 4;
            to[0] = from[2], to[1] = from[1], to[2] = from[0], to[3] = 255; /* LVGL's copy writes blue first */
        }
    }
    return 1;
}

#if !defined FOIL_TABLET || FOIL_TABLET != 2
/* The middle of it, to a square of FOIL_DISC, between the pixels. */
static uint16_t *enlarge(const uint8_t *rgba, int w, int h)
{
    uint16_t *out = foil_big_alloc(FOIL_DISC * FOIL_DISC * sizeof *out);
    const int side = w < h ? w : h, left = (w - side) / 2, top = (h - side) / 2;
    for (int y = 0; out && y < FOIL_DISC; y++) {
        const int fy = (int) ((int64_t) y * (side - 1) * 256 / (FOIL_DISC - 1)), y0 = fy >> 8, y1 = y0 + 1 < side ? y0 + 1 : y0;
        for (int x = 0; x < FOIL_DISC; x++) {
            const int fx = (int) ((int64_t) x * (side - 1) * 256 / (FOIL_DISC - 1)), x0 = fx >> 8, x1 = x0 + 1 < side ? x0 + 1 : x0;
            const uint8_t *a = rgba + ((top + y0) * w + left + x0) * 4, *b = rgba + ((top + y0) * w + left + x1) * 4;
            const uint8_t *c = rgba + ((top + y1) * w + left + x0) * 4, *d = rgba + ((top + y1) * w + left + x1) * 4;
            int v[3];
            for (int i = 0; i < 3; i++) {
                const int up = a[i] * (256 - (fx & 255)) + b[i] * (fx & 255), down = c[i] * (256 - (fx & 255)) + d[i] * (fx & 255);
                v[i] = (up * (256 - (fy & 255)) + down * (fy & 255)) >> 16;
            }
            out[y * FOIL_DISC + x] = (uint16_t) ((v[0] >> 3) << 11 | (v[1] >> 2) << 5 | v[2] >> 3);
        }
    }
    return out;
}
#endif

static uint16_t *unpack(const uint8_t *data, size_t size, uint16_t **disc)
{
    JDEC jd;
    jpeg_t j = {.data = data, .size = size};
    void *room = foil_big_alloc(JPEG_ROOM);
    uint16_t *out = NULL;
    if (room && jd_prepare(&jd, jpeg_in, room, JPEG_ROOM, &j) == JDR_OK && jd.width <= PICTURE_MAX && jd.height <= PICTURE_MAX) {
        const unsigned larger = jd.width > jd.height ? jd.width : jd.height;
        j.each = (larger + PICTURE - 1) / PICTURE;
        j.wide = jd.width / j.each;
        const unsigned high = (jd.height + j.each - 1) / j.each;
        j.rgba = foil_big_alloc((size_t) j.wide * high * 4);
        if (j.rgba && jd_decomp(&jd, jpeg_out, 0) == JDR_OK) {
            out = foil_big_alloc(FOIL_ART_BYTES);
            if (out) foil_art_scale(j.rgba, (int) j.wide, (int) high, out);
#if !defined FOIL_TABLET || FOIL_TABLET != 2
            if (disc) *disc = enlarge(j.rgba, (int) j.wide, (int) high);
#else
            (void) disc;
#endif
        }
        foil_big_free(j.rgba);
    }
    foil_big_free(room);
    return out;
}

static void fetch(const char *id)
{
    size_t size = 0;
    uint8_t *packed = music_cover(id, &size);
    uint16_t *disc = NULL, *pixels = packed ? unpack(packed, size, &disc) : NULL;
    foil_big_free(packed);
    hold();
    for (int i = 0; i < WISHES; i++) {
        if (strcmp(files.wish[i], id)) continue;
        memmove(files.wish[i], files.wish[i + 1 < WISHES ? i + 1 : i], sizeof files.wish[0] * (size_t) (WISHES - 1 - i));
        files.wish[WISHES - 1][0] = 0;
        break;
    }
    memcpy(files.cover.id, id, sizeof files.cover.id);
    files.cover.pixels = pixels;
    files.cover.disc = disc;
    let();
}

/* ------------------------------------------------------------------ the thread */

static void look(void)
{
    int count;
    foil_song_t *songs = music_scan(&count);
    hold();
    foil_song_t *before = files.songs;
    files.songs = songs;
    files.count = songs ? count : 0;
    files.looked = true;
    let();
    foil_big_free(before);
}

static void *run(void *ctx)
{
    (void) ctx;
    for (;;) {
        char id[24] = "";
        hold();
        /* The next cover waits until the one before was taken. */
        while (!files.look && (files.cover.id[0] || !files.wish[0][0])) pthread_cond_wait(&files.wake, &files.lock);
        const bool wanted = files.look;
        files.look = false;
        if (!wanted) memcpy(id, files.wish[0], sizeof id);
        let();
        if (wanted) look();
        else fetch(id);
    }
    return NULL;
}

/* ------------------------------------------------------------------ from the interface */

void foil_music_open(void)
{
    if (files.up) return;
    files.look = true;
    files.up = music_thread(run);
}

void foil_music_refresh(void)
{
    own.ready = false;
    hold();
    files.look = true;
    wake();
    let();
}

/* ---- covers kept in memory, cut to the size they are shown in */

static struct sleeve {
    char id[24];
    bool none; /* there is none */
    unsigned seen;
    uint16_t *whole;
    uint8_t *cut;
    lv_image_dsc_t image;
} shelf[SHELF];
static unsigned clock_seen;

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
    while (i < WISHES && files.wish[i][0] && strcmp(files.wish[i], id)) i++;
    if (i == WISHES) {
        /* What was asked for longest ago is no longer on the glass. */
        memmove(files.wish[0], files.wish[1], sizeof files.wish[0] * (WISHES - 1));
        i = WISHES - 1;
        files.wish[i][0] = 0;
    }
    if (!files.wish[i][0]) {
        snprintf(files.wish[i], sizeof files.wish[i], "%s", id);
        wake();
    }
    let();
    return NULL;
}

const lv_image_dsc_t *foil_music_cover(const char *id)
{
    const struct sleeve *s = wanted(id);
    return s ? &s->image : NULL;
}

const uint16_t *foil_music_whole(const char *id)
{
    const struct sleeve *s = wanted(id);
    return s ? (const uint16_t *) s->whole : NULL;
}

const lv_image_dsc_t *foil_music_label(const char *id)
{
    static uint8_t *cut;
    static lv_image_dsc_t image;
    static char of[24];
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

bool foil_music_bare(const char *id)
{
    const struct sleeve *s = id[0] ? find(id) : NULL;
    return s && s->none;
}

#if !defined FOIL_TABLET || FOIL_TABLET != 2
static struct { char id[24]; uint16_t *pixels; } large;

const uint16_t *foil_music_disc(const char *id)
{
    if (!id[0]) return NULL;
    if (large.pixels && !strcmp(large.id, id)) return large.pixels;
    struct sleeve *s = find(id);
    if (s && s->none) return NULL;
    if (s) s->id[0] = 0; /* unpacked before, but its large one is gone: once more */
    wanted(id);
    return NULL;
}
#endif

/* ---- */

int foil_music_tick(void)
{
    arrival_t cover = {0};
    foil_song_t *before = NULL;
    if (!files.up) return 0;
    hold();
    const bool looked = files.looked;
    if (looked) {
        before = own.songs;
        own.songs = files.songs;
        own.count = files.count;
        own.ready = true;
        files.songs = NULL;
        files.looked = false;
    }
    if (files.cover.id[0]) {
        cover = files.cover;
        files.cover = (arrival_t) {0};
        wake();
    }
    let();
    foil_big_free(before);
    if (cover.id[0]) shelve(&cover);
#if !defined FOIL_TABLET || FOIL_TABLET != 2
    if (cover.disc) {
        foil_big_free(large.pixels);
        large.pixels = cover.disc;
        memcpy(large.id, cover.id, sizeof large.id);
    }
#endif
    return (looked ? FOIL_MUSIC_NEWS : 0) | (cover.id[0] ? FOIL_MUSIC_ART : 0);
}

bool foil_music_ready(void) { return own.ready; }
int foil_music_count(void) { return own.count; }
const foil_song_t *foil_music_song(int index) { return index >= 0 && index < own.count ? &own.songs[index] : NULL; }

int foil_music_find(const char *file)
{
    char id[24];
    if (!music_named(file, id)) return -1;
    for (int i = 0; i < own.count; i++) {
        if (!strcmp(own.songs[i].id, id)) return i;
    }
    return -1;
}

#endif
