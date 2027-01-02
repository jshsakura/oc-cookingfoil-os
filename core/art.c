/*
 * Posters on disk and in memory. See art.h for who may call what.
 *
 * On disk a poster is the WebP it came as, a few KB; it is unpacked when it is asked for.
 * Older versions kept FOIL_ART_BYTES of plain RGB565 under the same name: those are still
 * shown, but count as not there, so that the hub's small one takes their place.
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
#include "card.h"
#include "port.h"
#include "webp/decode.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_pthread.h"
#include "freertos/FreeRTOS.h"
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

static FOIL_FAR slot_t slots[FOIL_ART_CACHE];
/* Posters cut to the sizes screens show. Memory once taken stays with their size for good. */
#define CUTS 128
static FOIL_FAR slot_t cuts[CUTS];
static uint32_t tick, page_from; /* what was asked for after page_from is on the page that stands */

/* Internal memory is nearly full on the device; anything of size comes from the PSRAM. */
static void *big_alloc(size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(size);
#endif
}

static void *big_realloc(void *ptr, size_t size)
{
#ifdef ESP_PLATFORM
    return heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return realloc(ptr, size);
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
    for (int i = 0; i < CUTS; i++) {
        if (cuts[i].used && !strcasecmp(cuts[i].name, name)) cuts[i].used = 0;
    }
}

/* A WebP to the square of a poster. False when it is no picture, or there is no memory. */
static bool unpack(const uint8_t *webp, size_t size, uint16_t *pixels)
{
    WebPBitstreamFeatures f;
    if (WebPGetFeatures(webp, size, &f) != VP8_STATUS_OK || f.has_animation) return false;
    if (f.width < 1 || f.height < 1 || f.width > FOIL_ART_SOURCE_MAX || f.height > FOIL_ART_SOURCE_MAX) return false;
    const size_t bytes = (size_t) f.width * (size_t) f.height * 4;
    uint8_t *rgba = big_alloc(bytes);
    const bool done = rgba && WebPDecodeRGBAInto(webp, size, rgba, bytes, f.width * 4) != NULL;
    if (done && pixels) foil_art_scale(rgba, f.width, f.height, pixels);
    free(rgba);
    return done;
}

bool foil_art_store(const char *key, const uint8_t *webp, size_t size)
{
    char name[FOIL_ART_NAME], path[400], temp[400], dir[400];
    if (!webp || size > FOIL_ART_FILE_MAX || size == FOIL_ART_BYTES) return false;
    if (!key_path(key, name, path, sizeof path) || !art_path("incoming.tmp", temp, sizeof temp)) return false;
    /* All of it, once, now: half a picture must not take the place of a whole one. */
    if (!unpack(webp, size, NULL)) return false;

    pthread_mutex_lock(&storing);
    snprintf(dir, sizeof dir, "%s/art", port_data_dir());
    mkdir(dir, 0777);
    FILE *file = fopen(temp, "wb");
    bool done = file && fwrite(webp, 1, size, file) == size;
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
    return done;
}

/* Shelf held. A picture that lost its end is no picture: it is taken away, so the hub is asked for it again. */
static void drop_cut(const char *path, const uint8_t *bytes, size_t size)
{
    if (size == FOIL_ART_BYTES || size < 12 || memcmp(bytes, "RIFF", 4)) return;
    const uint32_t whole = 8 + (bytes[4] | bytes[5] << 8 | bytes[6] << 16 | (uint32_t) bytes[7] << 24);
    if (size < whole) remove(path);
}

/* Shelf held. What is on disk under `path`, as a poster's pixels. */
static bool load(const char *path, uint16_t *pixels)
{
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size < 1 || st.st_size > FOIL_ART_FILE_MAX) return false;
    const size_t size = (size_t) st.st_size;
    const bool plain_dots = size == FOIL_ART_BYTES;
    uint8_t *bytes = plain_dots ? (uint8_t *) pixels : big_alloc(size);
    FILE *file = bytes ? fopen(path, "rb") : NULL;
    bool done = file && fread(bytes, 1, size, file) == size;
    if (file) fclose(file);
    if (!plain_dots) {
        if (done) drop_cut(path, bytes, size);
        done = done && unpack(bytes, size, pixels);
        free(bytes);
    }
    return done;
}

bool foil_art_has(const char *key)
{
    char name[FOIL_ART_NAME], path[400];
    struct stat st;
    if (!key_path(key, name, path, sizeof path)) return false;
    pthread_mutex_lock(&shelf);
    const bool there = stat(path, &st) == 0 && st.st_size > 12 && st.st_size != FOIL_ART_BYTES;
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

/* Shelf held. */
static uint32_t next_tick(void)
{
    if (++tick == 0) {
        /* After four thousand million asks the order starts over; the pictures stay. */
        for (int i = 0; i < FOIL_ART_CACHE; i++) slots[i].used = slots[i].used ? 1 : 0;
        for (int i = 0; i < CUTS; i++) cuts[i].used = cuts[i].used ? 1 : 0;
        tick = 2, page_from = 0;
    }
    return tick;
}

/* Pixels that were unpacked elsewhere, or NULL: then the disk is read here. */
static const lv_image_dsc_t *shelve(const char *key, const uint16_t *made)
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
        if (oldest->dsc.data) {
            oldest->used = 0; /* whatever it held is being written over */
            if (made) memcpy((void *) (uintptr_t) oldest->dsc.data, made, FOIL_ART_BYTES);
            if (made || load(path, (uint16_t *) oldest->dsc.data)) {
                memcpy(oldest->name, name, sizeof name);
                slot = oldest;
            }
        }
    }
    if (slot) {
        slot->used = next_tick();
    }
    pthread_mutex_unlock(&shelf);
    return slot ? &slot->dsc : NULL;
}

const lv_image_dsc_t *foil_art(const char *key) { return shelve(key, NULL); }

/* ------------------------------------------------------------------ unpacked on the side */

static FOIL_FAR struct {
    enum { AHEAD_IDLE, AHEAD_WORKS, AHEAD_DONE, AHEAD_FAILED } state;
    char path[400], name[FOIL_ART_NAME];
    uint16_t *pixels;
} ahead;

/* The file is read with the shelf held, as nobody may change it then; unpacking it takes much longer and needs nothing. */
static void *work_ahead(void *none)
{
    (void) none;
    uint8_t *bytes = big_alloc(FOIL_ART_FILE_MAX);
    size_t size = 0;
    pthread_mutex_lock(&shelf);
    FILE *file = bytes ? fopen(ahead.path, "rb") : NULL;
    if (file) size = fread(bytes, 1, FOIL_ART_FILE_MAX, file), fclose(file), drop_cut(ahead.path, bytes, size);
    pthread_mutex_unlock(&shelf);
    bool done = size > 0;
    if (size == FOIL_ART_BYTES) memcpy(ahead.pixels, bytes, size);
    else done = done && unpack(bytes, size, ahead.pixels);
    free(bytes);
    pthread_mutex_lock(&shelf);
    ahead.state = done ? AHEAD_DONE : AHEAD_FAILED;
    pthread_mutex_unlock(&shelf);
    return NULL;
}

foil_ahead_t foil_art_ahead(const char *key)
{
    char name[FOIL_ART_NAME], path[400];
    if (!key_path(key, name, path, sizeof path)) return FOIL_AHEAD_FAILED;
    pthread_mutex_lock(&shelf);
    const int state = ahead.state;
    pthread_mutex_unlock(&shelf);
    if (state == AHEAD_WORKS) return FOIL_AHEAD_WAIT;
    if (state != AHEAD_IDLE) {
        /* Whoever asked for it, it is here now. */
        const bool mine = !strcmp(ahead.name, name);
        ahead.state = AHEAD_IDLE;
        if (mine) return state == AHEAD_DONE && shelve(key, ahead.pixels) ? FOIL_AHEAD_READY : FOIL_AHEAD_FAILED;
    }
    if (!ahead.pixels) ahead.pixels = big_alloc(FOIL_ART_BYTES);
    if (!ahead.pixels) return FOIL_AHEAD_FAILED;
    snprintf(ahead.path, sizeof ahead.path, "%s", path);
    snprintf(ahead.name, sizeof ahead.name, "%s", name);
    ahead.state = AHEAD_WORKS;
    pthread_t thread;
#ifdef ESP_PLATFORM
    esp_pthread_cfg_t was, mine = esp_pthread_get_default_config();
    const bool had = esp_pthread_get_cfg(&was) == ESP_OK;
    mine.stack_size = 16 * 1024;
    mine.stack_alloc_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
    mine.prio = 2;
    mine.pin_to_core = !xPortGetCoreID();
    esp_pthread_set_cfg(&mine);
#endif
    const bool up = pthread_create(&thread, NULL, work_ahead, NULL) == 0;
#ifdef ESP_PLATFORM
    if (!had) was = esp_pthread_get_default_config();
    esp_pthread_set_cfg(&was);
#endif
    if (up) pthread_detach(thread);
    else work_ahead(NULL); /* a page in a browser has no other thread */
    return FOIL_AHEAD_WAIT;
}

/* ------------------------------------------------------------------ cut to size */

/* How much of the pixel at x, y is inside a square with round corners, 0 to 255. */
static uint8_t corner(int x, int y, int side, int radius)
{
    /* Twice the distance from the middle of the corner's circle, so that half pixels are whole numbers. */
    const int far = 2 * (side - radius), near = 2 * radius;
    const int px = 2 * x + 1, py = 2 * y + 1;
    const int dx = px < near ? near - px : px > far ? px - far : 0, dy = py < near ? near - py : py > far ? py - far : 0;
    if (!dx || !dy) return 255;
    /* The same in sixteenths of a pixel, by a whole number root. */
    const uint32_t square = (uint32_t) (dx * dx + dy * dy) * 64;
    uint32_t root = 0;
    for (uint32_t bit = 1u << 14; bit; bit >>= 1) {
        if ((root + bit) * (root + bit) <= square) root += bit;
    }
    const int inside = radius * 16 + 8 - (int) root;
    return inside <= 0 ? 0 : inside >= 16 ? 255 : (uint8_t) (inside * 255 / 16);
}

void foil_art_cut_pixels(const uint16_t *from, int side, int radius, uint8_t *out)
{
    enum { S = FOIL_ART_SIDE };
    uint16_t *colour = (uint16_t *) out;
    uint8_t *alpha = out + (size_t) side * (size_t) side * 2;
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            uint32_t r = 0, g = 0, b = 0, all = 0;
#define TAKE(sx, sy, w) do { \
        const uint32_t weight = (uint32_t) (w), c = from[(sy) * S + (sx)]; \
        r += (c >> 11) * weight, g += (c >> 5 & 63) * weight, b += (c & 31) * weight, all += weight; \
    } while (0)
            if (side < S) {
                /* Smaller: all that lies under the new pixel, by the area it covers. */
                const int x0 = x * S, x1 = x0 + S, y0 = y * S, y1 = y0 + S;
                for (int sy = y0 / side; sy * side < y1; sy++) {
                    const int wy = (sy * side + side < y1 ? sy * side + side : y1) - (sy * side > y0 ? sy * side : y0);
                    for (int sx = x0 / side; sx * side < x1; sx++) {
                        TAKE(sx, sy, ((sx * side + side < x1 ? sx * side + side : x1) - (sx * side > x0 ? sx * side : x0)) * wy);
                    }
                }
            } else {
                /* Larger: between the four nearest. */
                int px = (2 * x + 1) * S * 32 / side - 32, py = (2 * y + 1) * S * 32 / side - 32;
                if (px < 0) px = 0;
                if (py < 0) py = 0;
                const int ix = px >> 6, iy = py >> 6, fx = px & 63, fy = py & 63;
                const int jx = ix + 1 < S ? ix + 1 : ix, jy = iy + 1 < S ? iy + 1 : iy;
                TAKE(ix, iy, (64 - fx) * (64 - fy));
                TAKE(jx, iy, fx * (64 - fy));
                TAKE(ix, jy, (64 - fx) * fy);
                TAKE(jx, jy, fx * fy);
            }
#undef TAKE
            const uint32_t half = all / 2;
            *colour++ = (uint16_t) ((r + half) / all << 11 | (g + half) / all << 5 | (b + half) / all);
            *alpha++ = corner(x, y, side, radius);
        }
    }
}

/* Two pages of the smaller sizes, and a home screen on its way out beside one coming in. */
enum { CUT_USUAL = 200 * 1024 };
static int cut_budget = CUT_USUAL;
void foil_art_cut_budget(int bytes) { cut_budget = bytes; }

int foil_art_cut_room(int side)
{
    const int room = cut_budget / (side * side * 3);
    /* The store of the tablet holds six rows of four while it is pushed: none of those may take another's place. */
    const int most = cut_budget > CUT_USUAL ? 32 : 12;
    return room < 3 ? 3 : room > most ? most : room;
}

/* Shelf held. */
static slot_t *cut_kept(const char *name, int side)
{
    for (int i = 0; i < CUTS; i++) {
        slot_t *c = &cuts[i];
        if (c->used && c->dsc.header.w == (uint32_t) side && !strcasecmp(c->name, name)) return c;
    }
    return NULL;
}

void foil_art_page(void)
{
    pthread_mutex_lock(&shelf);
    page_from = tick;
    pthread_mutex_unlock(&shelf);
}

/* Shelf held. A place for one more of this size: a new one while there is room, then the one asked for longest ago.
 * A long list shows more of the small ones than that room: none of them gives way while the page stands, so for one more
 * there is a new place, or none (NULL). */
enum { SMALL_MOST = CUTS / 2 };
static slot_t *cut_place(int side)
{
    slot_t *oldest = NULL, *empty = NULL;
    int same = 0;
    for (int i = 0; i < CUTS; i++) {
        slot_t *c = &cuts[i];
        if (!c->dsc.data) {
            if (!empty) empty = c;
        } else if (c->dsc.header.w == (uint32_t) side) {
            same++;
            if (!oldest || c->used < oldest->used) oldest = c;
        }
    }
    const bool shown = side <= FOIL_ART_SMALL && oldest && oldest->used > page_from;
    if (shown) oldest = NULL;
    if (!empty || (shown && same >= SMALL_MOST) || (same >= foil_art_cut_room(side) && !shown)) return oldest;
    const uint32_t bytes = (uint32_t) side * (uint32_t) side * 3;
    empty->dsc.data = big_alloc(bytes);
    if (!empty->dsc.data) return oldest;
    empty->dsc.data_size = bytes;
    empty->dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    empty->dsc.header.cf = LV_COLOR_FORMAT_RGB565A8;
    empty->dsc.header.w = empty->dsc.header.h = (uint32_t) side;
    empty->dsc.header.stride = (uint32_t) side * 2;
    return empty;
}

bool foil_art_ready(const char *key, int side)
{
    char name[FOIL_ART_NAME];
    if (!key || !foil_art_file_name(key, name, sizeof name)) return false;
    pthread_mutex_lock(&shelf);
    bool there = cut_kept(name, side) != NULL;
    for (int i = 0; i < FOIL_ART_CACHE && !there; i++) there = slots[i].used && !strcasecmp(slots[i].name, name);
    pthread_mutex_unlock(&shelf);
    return there;
}

const lv_image_dsc_t *foil_art_cut(const char *key, int side, int radius)
{
    char name[FOIL_ART_NAME];
    if (side < 1 || !key || !foil_art_file_name(key, name, sizeof name)) return NULL;
    pthread_mutex_lock(&shelf);
    slot_t *c = cut_kept(name, side);
    if (c) c->used = next_tick();
    pthread_mutex_unlock(&shelf);
    if (c) return &c->dsc;

    /* Only this thread changes the pixels of either cache, so the cutting itself needs no lock. */
    const lv_image_dsc_t *whole = foil_art(key);
    if (!whole) return NULL;
    pthread_mutex_lock(&shelf);
    c = cut_place(side);
    if (c) {
        memcpy(c->name, name, sizeof name);
        c->used = next_tick();
    }
    pthread_mutex_unlock(&shelf);
    if (!c) return NULL;
    foil_art_cut_pixels((const uint16_t *) whole->data, side, radius, (uint8_t *) c->dsc.data);
    return &c->dsc;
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

static void clear_all_art(const char *dir)
{
    enum { BATCH = 24, NAME = 256 };
    char (*names)[NAME] = big_alloc(BATCH * NAME);
    char path[700];
    if (!names) return;
    for (bool more = true; more;) {
        int count = 0, gone = 0;
        DIR *d = opendir(dir);
        for (struct dirent *e; d && (e = readdir(d)) != NULL && count < BATCH;) {
            struct stat st;
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..") || strlen(e->d_name) >= NAME) continue;
            snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
            if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            snprintf(names[count++], NAME, "%s", e->d_name);
        }
        if (d) closedir(d);
        pthread_mutex_lock(&shelf);
        for (int i = 0; i < count; i++) {
            snprintf(path, sizeof path, "%s/%s", dir, names[i]);
            if (remove(path) == 0) gone++;
        }
        pthread_mutex_unlock(&shelf);
        more = count == BATCH && gone > 0;
    }
    free(names);
    pthread_mutex_lock(&shelf);
    for (int i = 0; i < FOIL_ART_CACHE; i++) slots[i].used = 0;
    for (int i = 0; i < CUTS; i++) cuts[i].used = 0;
    pthread_mutex_unlock(&shelf);
}

bool foil_art_of_game(const char *key)
{
    char path[700], name[FOIL_ART_NAME];
    if (foil_games_have(key, strlen(key))) return true;
    if (key[0] != '~') return false;
    /* A number cannot be read back, so every game is asked for its own. */
    bool found = false;
    for (int card = 0; card < 2 && !found; card++) {
        const char *home = foil_games_home(card);
        if (!home) continue;
        snprintf(path, sizeof path, "%s/games", home);
        DIR *d = opendir(path);
        for (struct dirent *e; d && !found && (e = readdir(d)) != NULL;) found = foil_art_file_name(e->d_name, name, sizeof name) && !strcmp(name, key);
        if (d) closedir(d);
    }
    return found;
}

void foil_art_trim(uint32_t keep_bytes, bool (*owned)(const char *key))
{
    char dir[400], path[700], key[FOIL_ART_NAME];
    snprintf(dir, sizeof dir, "%s/art", port_data_dir());
    if (keep_bytes == 0 && !owned) {
        clear_all_art(dir);
        return;
    }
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
            kept_t *grown = big_realloc(list, (room = room ? room * 2 : 64) * sizeof *list);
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
        if (owned && owned(foil_art_file_key(list[i].name, key, sizeof key) ? key : list[i].name)) continue;
        drop(list[i].name);
        total -= list[i].bytes;
    }
    free(list);
}
