/*
 * Posters on disk and in memory. See art.h for who may call what.
 *
 * A poster is FOIL_ART_SIDE squared pixels of RGB565, low byte first, with nothing before
 * or after them: exactly what LVGL draws from, on processors that are all little endian.
 */
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "art.h"
#include "port.h"
#include "webp/decode.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define TAIL ".565"
/* A longer name than this is kept under the key's number: FAT stops at 255 characters. */
#define NAME_LIMIT 200
#define BLOCK 4096u

/* The cache's bookkeeping, and every moment a poster's file appears, goes or is read. */
static pthread_mutex_t shelf = PTHREAD_MUTEX_INITIALIZER;
/* One poster is stored at a time, so there is one temporary file and never a heap of them. */
static pthread_mutex_t storing = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    lv_image_dsc_t dsc;
    char name[FOIL_ART_NAME];
    uint32_t used; /* the tick it was last asked for; 0 when the slot holds nothing */
} slot_t;

static slot_t slots[FOIL_ART_CACHE];
static uint32_t tick;

/* Internal memory is nearly full on the device; anything of size comes from the PSRAM. */
static void *big_alloc(size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(size);
#endif
}

/* ------------------------------------------------------------------ names */

static bool utf8(const char *text)
{
    for (const uint8_t *p = (const uint8_t *) text; *p;) {
        const int more = *p < 0x80 ? 0 : (*p >= 0xc2 && *p < 0xe0) ? 1 : (*p >= 0xe0 && *p < 0xf0) ? 2 : (*p >= 0xf0 && *p < 0xf5) ? 3 : -1;
        if (more < 0) return false;
        p++;
        for (int i = 0; i < more; i++, p++) {
            if ((*p & 0xc0) != 0x80) return false;
        }
    }
    return true;
}

/* What a file name on FAT cannot hold, and the two signs this file gives a meaning. */
static bool plain(uint8_t c) { return c >= 32 && c != 127 && !strchr("\"*:<>?|/\\%~", c); }

bool foil_art_file_name(const char *key, char *out, size_t size)
{
    static const char hex[] = "0123456789ABCDEF";
    if (!key || !key[0] || size < 24) return false;
    const size_t length = strlen(key), room = (size < NAME_LIMIT ? size : NAME_LIMIT) - sizeof TAIL;
    size_t n = 0;
    bool fits = utf8(key);
    for (size_t i = 0; i < length && fits; i++) {
        const uint8_t c = (uint8_t) key[i];
        /* FAT drops a dot or a space at the end, and a dot in front hides the file. */
        const bool edge = (c == '.' && (i == 0 || i + 1 == length)) || (c == ' ' && i + 1 == length);
        if (plain(c) && !edge) {
            if (n + 1 > room) fits = false;
            else out[n++] = (char) c;
        } else {
            if (n + 3 > room) fits = false;
            else out[n++] = '%', out[n++] = hex[c >> 4], out[n++] = hex[c & 15];
        }
    }
    if (!fits) {
        /* Too long or not text: the name is the key's number, and the key cannot be read back. */
        uint64_t h = 1469598103934665603ull;
        for (size_t i = 0; i < length; i++) h = (h ^ (uint8_t) key[i]) * 1099511628211ull;
        n = (size_t) snprintf(out, size, "~%016llX", (unsigned long long) h);
    }
    memcpy(out + n, TAIL, sizeof TAIL);
    return true;
}

static int nibble(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static bool has_tail(const char *name, size_t length)
{
    return length > sizeof TAIL - 1 && !strcmp(name + length - (sizeof TAIL - 1), TAIL);
}

bool foil_art_file_key(const char *name, char *out, size_t size)
{
    const size_t length = strlen(name);
    if (!has_tail(name, length) || name[0] == '~') return false;
    size_t n = 0;
    for (size_t i = 0; i < length - (sizeof TAIL - 1); i++) {
        int c = (uint8_t) name[i];
        if (c == '%') {
            const int high = nibble(name[i + 1]), low = high < 0 ? -1 : nibble(name[i + 2]);
            if (low < 0) return false;
            c = high << 4 | low;
            i += 2;
        }
        if (n + 1 >= size) return false;
        out[n++] = (char) c;
    }
    out[n] = 0;
    return n > 0;
}

static bool art_path(const char *name, char *out, size_t size)
{
    return snprintf(out, size, "%s/art/%s", port_data_dir(), name) < (int) size;
}

static bool key_path(const char *key, char *name, char *path, size_t size)
{
    return foil_art_file_name(key, name, FOIL_ART_NAME) && art_path(name, path, size);
}

/* ------------------------------------------------------------------ scaling */

/* One pixel laid on the matte, added to the sums with a weight. */
static inline void add(const uint8_t *p, uint32_t weight, uint32_t sum[3])
{
    static const uint8_t matte[3] = {FOIL_ART_MATTE >> 16 & 255, FOIL_ART_MATTE >> 8 & 255, FOIL_ART_MATTE & 255};
    const uint32_t a = p[3];
    for (int c = 0; c < 3; c++) {
        sum[c] += (a == 255 ? p[c] : (p[c] * a + matte[c] * (255 - a) + 127) / 255) * weight;
    }
}

/* Sixteen bits hold too few shades for a soft gradient; a fixed pattern of thresholds
   trades the bands for a grain too fine to see. A shade the screen has exactly (black,
   white, the matte) is never touched, so flat areas stay flat. */
static inline uint16_t pack(const uint32_t rgb[3], int x, int y)
{
    static const uint8_t bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    const uint32_t threshold = bayer[y & 3][x & 3] * 255u / 16 + 8;
    const uint32_t r = (rgb[0] * 31 + threshold) / 255, g = (rgb[1] * 63 + threshold) / 255, b = (rgb[2] * 31 + threshold) / 255;
    return (uint16_t) (r << 11 | g << 5 | b);
}

void foil_art_scale(const uint8_t *rgba, int w, int h, uint16_t *out)
{
    const int side = w < h ? w : h, left = (w - side) / 2, top = (h - side) / 2;
    const int S = FOIL_ART_SIDE;
#define AT(x, y) (rgba + ((size_t) (top + (y)) * (size_t) w + (size_t) (left + (x))) * 4)
    for (int y = 0; y < S; y++) {
        for (int x = 0; x < S; x++) {
            uint32_t sum[3] = {0, 0, 0}, rgb[3];
            if (side >= S) {
                /* Smaller: every source pixel under the new one counts by the area it covers,
                   measured in 1/S of a source pixel, so nothing is skipped and nothing shimmers. */
                const int x0 = x * side, x1 = x0 + side, y0 = y * side, y1 = y0 + side;
                for (int sy = y0 / S; sy * S < y1; sy++) {
                    const int wy = (sy * S + S < y1 ? sy * S + S : y1) - (sy * S > y0 ? sy * S : y0);
                    for (int sx = x0 / S; sx * S < x1; sx++) {
                        const int wx = (sx * S + S < x1 ? sx * S + S : x1) - (sx * S > x0 ? sx * S : x0);
                        add(AT(sx, sy), (uint32_t) (wx * wy), sum);
                    }
                }
                const uint32_t all = (uint32_t) side * (uint32_t) side;
                for (int c = 0; c < 3; c++) rgb[c] = (sum[c] + all / 2) / all;
            } else {
                /* Larger: between the four nearest, by distance from their middles. */
                int px = ((2 * x + 1) * side * 256) / (2 * S) - 128, py = ((2 * y + 1) * side * 256) / (2 * S) - 128;
                if (px < 0) px = 0;
                if (py < 0) py = 0;
                const int ix = px >> 8, iy = py >> 8, fx = px & 255, fy = py & 255;
                const int jx = ix + 1 < side ? ix + 1 : ix, jy = iy + 1 < side ? iy + 1 : iy;
                add(AT(ix, iy), (uint32_t) ((256 - fx) * (256 - fy)), sum);
                add(AT(jx, iy), (uint32_t) (fx * (256 - fy)), sum);
                add(AT(ix, jy), (uint32_t) ((256 - fx) * fy), sum);
                add(AT(jx, jy), (uint32_t) (fx * fy), sum);
                for (int c = 0; c < 3; c++) rgb[c] = (sum[c] + 32768) >> 16;
            }
            out[y * S + x] = pack(rgb, x, y);
        }
    }
#undef AT
}

/* ------------------------------------------------------------------ the disk */

/* Shelf held. A slot that showed this file reads the disk again the next time it is asked. */
static void stale(const char *name)
{
    for (int i = 0; i < FOIL_ART_CACHE; i++) {
        if (slots[i].used && !strcasecmp(slots[i].name, name)) slots[i].used = 0;
    }
}

bool foil_art_store(const char *key, const uint8_t *webp, size_t size)
{
    char name[FOIL_ART_NAME], path[400], temp[400], dir[400];
    WebPBitstreamFeatures f;
    if (!webp || !key_path(key, name, path, sizeof path) || !art_path("incoming.tmp", temp, sizeof temp)) return false;
    if (WebPGetFeatures(webp, size, &f) != VP8_STATUS_OK || f.has_animation) return false;
    if (f.width < 1 || f.height < 1 || f.width > FOIL_ART_SOURCE_MAX || f.height > FOIL_ART_SOURCE_MAX) return false;

    const size_t bytes = (size_t) f.width * (size_t) f.height * 4;
    uint8_t *rgba = big_alloc(bytes);
    uint16_t *pixels = big_alloc(FOIL_ART_BYTES);
    bool done = rgba && pixels && WebPDecodeRGBAInto(webp, size, rgba, bytes, f.width * 4) != NULL;
    if (done) foil_art_scale(rgba, f.width, f.height, pixels);
    free(rgba);

    if (done) {
        pthread_mutex_lock(&storing);
        snprintf(dir, sizeof dir, "%s/art", port_data_dir());
        mkdir(dir, 0777);
        FILE *file = fopen(temp, "wb");
        done = file && fwrite(pixels, 1, FOIL_ART_BYTES, file) == FOIL_ART_BYTES;
        if (file && fclose(file) != 0) done = false;
        if (done) {
            /* FAT cannot rename over a file, and a reader must never find half of one. */
            pthread_mutex_lock(&shelf);
            remove(path);
            done = rename(temp, path) == 0;
            stale(name);
            pthread_mutex_unlock(&shelf);
        }
        if (!done) remove(temp);
        pthread_mutex_unlock(&storing);
    }
    free(pixels);
    return done;
}

bool foil_art_has(const char *key)
{
    char name[FOIL_ART_NAME], path[400];
    struct stat st;
    if (!key_path(key, name, path, sizeof path)) return false;
    pthread_mutex_lock(&shelf);
    const bool there = stat(path, &st) == 0 && st.st_size == FOIL_ART_BYTES;
    pthread_mutex_unlock(&shelf);
    return there;
}

static void drop(const char *name)
{
    char path[400];
    if (!art_path(name, path, sizeof path)) return;
    pthread_mutex_lock(&shelf);
    remove(path);
    stale(name);
    pthread_mutex_unlock(&shelf);
}

void foil_art_forget(const char *key)
{
    char name[FOIL_ART_NAME];
    if (foil_art_file_name(key, name, sizeof name)) drop(name);
}

const lv_image_dsc_t *foil_art(const char *key)
{
    char name[FOIL_ART_NAME], path[400];
    if (!key_path(key, name, path, sizeof path)) return NULL;
    pthread_mutex_lock(&shelf);
    slot_t *slot = NULL;
    for (int i = 0; i < FOIL_ART_CACHE && !slot; i++) {
        if (slots[i].used && !strcasecmp(slots[i].name, name)) slot = &slots[i];
    }
    if (!slot) {
        /* The one asked for longest ago gives way; its pixels are written over in place. */
        slot_t *oldest = &slots[0];
        for (int i = 1; i < FOIL_ART_CACHE; i++) {
            if (slots[i].used < oldest->used) oldest = &slots[i];
        }
        if (!oldest->dsc.data) {
            oldest->dsc.data = big_alloc(FOIL_ART_BYTES);
            oldest->dsc.data_size = FOIL_ART_BYTES;
            oldest->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
            oldest->dsc.header.cf = LV_COLOR_FORMAT_RGB565;
            oldest->dsc.header.w = oldest->dsc.header.h = FOIL_ART_SIDE;
            oldest->dsc.header.stride = FOIL_ART_SIDE * 2;
        }
        FILE *file = oldest->dsc.data ? fopen(path, "rb") : NULL;
        if (file) {
            oldest->used = 0; /* whatever it held is being written over */
            /* One byte more would mean the file is not a poster of this size. */
            const bool whole = fread((uint8_t *) oldest->dsc.data, 1, FOIL_ART_BYTES, file) == FOIL_ART_BYTES && fgetc(file) == EOF;
            fclose(file);
            if (whole) {
                memcpy(oldest->name, name, sizeof name);
                slot = oldest;
            }
        }
    }
    if (slot) {
        if (++tick == 0) {
            /* After four thousand million asks the order starts over; the pictures stay. */
            for (int i = 0; i < FOIL_ART_CACHE; i++) slots[i].used = slots[i].used ? 1 : 0;
            tick = 2;
        }
        slot->used = tick;
    }
    pthread_mutex_unlock(&shelf);
    return slot ? &slot->dsc : NULL;
}

/* ------------------------------------------------------------------ keeping the folder small */

typedef struct {
    char name[FOIL_ART_NAME];
    int64_t when;
    uint32_t bytes;
} kept_t;

static int by_age(const void *a, const void *b)
{
    const int64_t x = ((const kept_t *) a)->when, y = ((const kept_t *) b)->when;
    return x < y ? -1 : x > y;
}

void foil_art_trim(uint32_t keep_bytes, bool (*owned)(const char *key))
{
    char dir[400], path[700], key[FOIL_ART_NAME];
    snprintf(dir, sizeof dir, "%s/art", port_data_dir());
    DIR *d = opendir(dir);
    if (!d) return;
    kept_t *list = NULL;
    size_t count = 0, room = 0;
    uint64_t total = 0;
    struct dirent *e;
    while ((e = readdir(d)) != NULL) {
        const size_t length = strlen(e->d_name);
        struct stat st;
        if (!has_tail(e->d_name, length) || length >= FOIL_ART_NAME) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        if (stat(path, &st) != 0) continue;
        if (count == room) {
            kept_t *grown = realloc(list, (room = room ? room * 2 : 64) * sizeof *list);
            if (!grown) break;
            list = grown;
        }
        kept_t *k = &list[count++];
        memcpy(k->name, e->d_name, length + 1);
        k->when = (int64_t) st.st_mtime;
        k->bytes = (uint32_t) (((uint64_t) st.st_size + BLOCK - 1) / BLOCK * BLOCK);
        total += k->bytes;
    }
    closedir(d);
    if (list) qsort(list, count, sizeof *list, by_age);
    for (size_t i = 0; i < count && total > keep_bytes; i++) {
        if (owned && foil_art_file_key(list[i].name, key, sizeof key) && owned(key)) continue;
        drop(list[i].name);
        total -= list[i].bytes;
    }
    free(list);
}
