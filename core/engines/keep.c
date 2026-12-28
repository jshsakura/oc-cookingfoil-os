#include "keep.h"

#include <stdlib.h>
#include <string.h>

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
/* Wi-Fi, the screen and the card need this much of the chip's own memory while a game runs. */
#define QUICK_SPARE (72u * 1024)
#endif

void *foil_quick_alloc(size_t size)
{
#ifdef ESP_PLATFORM
    const uint32_t kind = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
    if (heap_caps_get_free_size(kind) > size + QUICK_SPARE) {
        void *p = heap_caps_calloc(1, size, kind);
        if (p) return p;
    }
#endif
    return foil_big_alloc(size);
}

uint32_t foil_crc32(const void *data, size_t size)
{
    static const uint32_t NIBBLE[16] = {0x00000000, 0x1db71064, 0x3b6e20c8, 0x26d930ac, 0x76dc4190, 0x6b6b51f4, 0x4db26158, 0x5005713c,
        0xedb88320, 0xf00f9344, 0xd6d6a3e8, 0xcb61b38c, 0x9b64c2b0, 0x86d3d2d4, 0xa00ae278, 0xbdbdf21c};
    uint32_t crc = ~0u;
    for (const uint8_t *p = data; size--; p++) {
        crc ^= *p;
        crc = crc >> 4 ^ NIBBLE[crc & 15];
        crc = crc >> 4 ^ NIBBLE[crc & 15];
    }
    return ~crc;
}

static uint32_t mark_of(const void *data, size_t size)
{
    const uint8_t *p = data;
    uint32_t h = 2166136261u ^ (uint32_t) size;
    for (; size >= 4; p += 4, size -= 4) {
        uint32_t word;
        memcpy(&word, p, 4);
        h = (h ^ word) * 16777619u;
        h ^= h >> 15;
    }
    while (size--) h = (h ^ *p++) * 16777619u;
    return h;
}

void foil_battery_load(foil_battery_t *b, const char *save, void *data, size_t room)
{
    snprintf(b->path, sizeof b->path, "%s.sav", save);
    FILE *f = room ? fopen(b->path, "rb") : NULL;
    if (f) {
        if (fread(data, 1, room, f) == 0) printf("SAVE empty %s\n", b->path);
        fclose(f);
    }
    b->mark = mark_of(data, room);
}

bool foil_battery_store(foil_battery_t *b, const void *data, size_t room, size_t size)
{
    const uint32_t mark = mark_of(data, room);
    if (!size || mark == b->mark) return true;
    if (!foil_write_file(b->path, data, size)) return false;
    b->mark = mark;
    return true;
}

/* The file: this head, then pairs of counts, each followed by its words. */
typedef struct {
    char magic[8], id[8];
    uint32_t size, mark;
} head_t;
typedef struct {
    uint16_t words, zeros; /* words as they are, then words of zero left out */
} run_t;
#define MAGIC "FOILSPT1"
#define SIZE_MOST (4u << 20)

static bool is_zero(const uint8_t *p)
{
    return !(p[0] | p[1] | p[2] | p[3]);
}

static size_t zeros_at(const uint8_t *p, size_t words)
{
    size_t n = 0;
    while (n < words && n < UINT16_MAX && is_zero(p + n * 4)) n++;
    return n;
}

bool foil_spot_store(const char *save, const char *id, const void *data, size_t size)
{
    char path[290], temp[300];
    snprintf(path, sizeof path, "%s.spot", save);
    snprintf(temp, sizeof temp, "%s.new", path);
    const size_t words = size / 4;
    if (size % 4 || size > SIZE_MOST) return false;
    /* A pair of counts is never worth less than the four zeros it leaves out. */
    uint8_t *out = foil_big_alloc(size + words / 8 + 4096);
    if (!out) return false;
    const uint8_t *in = data;
    size_t used = 0, at = 0;
    while (at < words) {
        size_t n = 0, zeros = 0;
        while (at + n < words && n < UINT16_MAX) {
            zeros = zeros_at(in + (at + n) * 4, words - at - n);
            if (zeros >= 8 || (zeros && at + n + zeros == words)) break;
            const size_t step = zeros + 1;
            n += step;
            zeros = 0;
            if (n > UINT16_MAX) n = UINT16_MAX;
            if (at + n > words) n = words - at;
        }
        const run_t run = {(uint16_t) n, (uint16_t) zeros};
        memcpy(out + used, &run, sizeof run);
        memcpy(out + used + sizeof run, in + at * 4, n * 4);
        used += sizeof run + n * 4;
        at += n + zeros;
    }
    head_t head = {.size = (uint32_t) size, .mark = mark_of(data, size)};
    memcpy(head.magic, MAGIC, 8);
    strncpy(head.id, id, sizeof head.id - 1);
    FILE *f = fopen(temp, "wb");
    bool ok = f && foil_spot_write(&head, sizeof head, f) && foil_spot_write(out, used, f);
    if (f) ok = fclose(f) == 0 && ok;
    foil_big_free(out);
    if (!ok) {
        remove(temp); /* half of one must not be taken for a spot */
        return false;
    }
    return foil_replace_file(temp, path);
}

uint8_t *foil_spot_fetch(const char *save, const char *id, size_t *size)
{
    char path[290];
    snprintf(path, sizeof path, "%s.spot", save);
    size_t have = 0;
    head_t head;
    uint8_t *file = foil_read_file(path, SIZE_MOST + SIZE_MOST / 8, &have), *out = NULL;
    if (!file) return NULL;
    if (have > sizeof head) memcpy(&head, file, sizeof head);
    if (have <= sizeof head || memcmp(head.magic, MAGIC, 8) || strncmp(head.id, id, sizeof head.id) || head.size > SIZE_MOST
        || !(out = foil_big_alloc(head.size))) {
        foil_big_free(file);
        return NULL;
    }
    size_t from = sizeof head, at = 0;
    while (from + sizeof(run_t) <= have && at < head.size) {
        run_t run;
        memcpy(&run, file + from, sizeof run);
        from += sizeof run;
        const size_t bytes = run.words * 4u;
        if (from + bytes > have || at + bytes + run.zeros * 4u > head.size) break;
        memcpy(out + at, file + from, bytes); /* the zeros are there already */
        from += bytes;
        at += bytes + run.zeros * 4u;
    }
    foil_big_free(file);
    if (at != head.size || mark_of(out, head.size) != head.mark) {
        foil_big_free(out);
        return NULL;
    }
    *size = head.size;
    return out;
}

bool foil_pace_due(foil_pace_t *p, int call_us, int own_us)
{
    p->credit_us += call_us;
    if (p->credit_us < own_us) return false;
    p->credit_us -= own_us;
    return true;
}

int foil_pace_sound(foil_pace_t *p, int16_t *audio, int made, int call_us)
{
    if (made > FOIL_MAX_AUDIO - p->have) made = FOIL_MAX_AUDIO - p->have;
    memcpy(p->kept + p->have * 2, audio, made * 4u);
    p->have += made;
    int out = (int) ((int64_t) FOIL_RATE * call_us / 1000000);
    if (p->have > FOIL_MAX_AUDIO / 2) out++; /* never more behind than the ear lets pass */
    if (out > p->have) out = p->have;
    memcpy(audio, p->kept, out * 4u);
    p->have -= out;
    memmove(p->kept, p->kept + out * 2, p->have * 4u);
    return out;
}
