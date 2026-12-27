#include "rom.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

#define BLOCK_MAX (32u * 1024)
#define SIZE_MAX_ROM (16u << 20)

size_t foil_game_chances(void);
bool foil_game_unpack(const uint8_t *data, size_t size, uint8_t *out, size_t n, uint16_t *chances);

struct foil_rom {
    FILE *file;
    size_t size, block; /* block 0: the file is the game */
    uint32_t *begins;
    uint8_t *packed;    /* room for one packed block */
    uint8_t *kept;      /* one unpacked, for reads that want only a part */
    size_t kept_at;     /* its number plus one; 0 when there is none */
    uint16_t *chances;
};

static bool open_pack(foil_rom_t *r, const uint8_t *head, size_t file_size)
{
    uint32_t size, block;
    memcpy(&size, head + 8, 4);
    memcpy(&block, head + 12, 4);
    if (!size || size > SIZE_MAX_ROM || block < 1024 || block > BLOCK_MAX) return false;
    const size_t count = (size + block - 1) / block, table = (count + 1) * 4;
    r->size = size, r->block = block;
    r->begins = foil_big_alloc(table);
    r->packed = foil_big_alloc(block + 1);
#ifdef ESP_PLATFORM
    r->chances = heap_caps_malloc_prefer(foil_game_chances(), 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT);
#else
    r->chances = malloc(foil_game_chances());
#endif
    if (!r->begins || !r->packed || !r->chances || fread(r->begins, 1, table, r->file) != table) return false;
    if (r->begins[0] != FOIL_PACK_HEAD + table || r->begins[count] != file_size) return false;
    for (size_t i = 0; i < count; i++) {
        if (r->begins[i + 1] <= r->begins[i] || r->begins[i + 1] - r->begins[i] > block + 1) return false;
    }
    return true;
}

foil_rom_t *foil_rom_open(const char *path)
{
    foil_rom_t *r = calloc(1, sizeof *r);
    uint8_t head[FOIL_PACK_HEAD];
    if (!r) return NULL;
    r->file = fopen(path, "rb");
    long size = -1;
    if (r->file && fseek(r->file, 0, SEEK_END) == 0) size = ftell(r->file);
    if (size > 0 && fseek(r->file, 0, SEEK_SET) == 0) {
        r->size = (size_t) size;
        const bool pack = fread(head, 1, sizeof head, r->file) == sizeof head && !memcmp(head, FOIL_PACK_MAGIC, 8);
        if (!pack || open_pack(r, head, (size_t) size)) return r;
    }
    foil_rom_close(r);
    return NULL;
}

size_t foil_rom_size(const foil_rom_t *rom) { return rom->size; }

static bool unpack(foil_rom_t *r, size_t i, uint8_t *out, size_t n)
{
    const size_t packed = r->begins[i + 1] - r->begins[i];
    return fseek(r->file, (long) r->begins[i], SEEK_SET) == 0 && fread(r->packed, 1, packed, r->file) == packed
        && foil_game_unpack(r->packed, packed, out, n, r->chances);
}

size_t foil_rom_read(foil_rom_t *r, size_t at, void *out, size_t n)
{
    if (at >= r->size) return 0;
    if (n > r->size - at) n = r->size - at;
    if (!r->block) return fseek(r->file, (long) at, SEEK_SET) == 0 ? fread(out, 1, n, r->file) : 0;
    size_t got = 0;
    while (got < n) {
        const size_t i = (at + got) / r->block, from = (at + got) % r->block;
        const size_t whole = r->size - i * r->block < r->block ? r->size - i * r->block : r->block;
        const size_t part = whole - from < n - got ? whole - from : n - got;
        if (part == whole) {
            if (!unpack(r, i, (uint8_t *) out + got, whole)) break;
        } else {
            if (r->kept_at != i + 1) {
                if (!r->kept) r->kept = foil_big_alloc(r->block);
                r->kept_at = 0;
                if (!r->kept || !unpack(r, i, r->kept, whole)) break;
                r->kept_at = i + 1;
            }
            memcpy((uint8_t *) out + got, r->kept + from, part);
        }
        got += part;
    }
    return got;
}

void foil_rom_close(foil_rom_t *r)
{
    if (!r) return;
    if (r->file) fclose(r->file);
    foil_big_free(r->begins);
    foil_big_free(r->packed);
    foil_big_free(r->kept);
    free(r->chances);
    free(r);
}

uint8_t *foil_rom_whole(const char *path, size_t max, size_t *size)
{
    foil_rom_t *r = foil_rom_open(path);
    uint8_t *data = r && r->size <= max ? foil_big_alloc(r->size) : NULL;
    if (data && foil_rom_read(r, 0, data, r->size) != r->size) {
        foil_big_free(data);
        data = NULL;
    }
    if (data) *size = r->size;
    foil_rom_close(r);
    return data;
}
