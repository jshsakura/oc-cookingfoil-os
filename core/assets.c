#include "assets.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "port.h"

/* rust/inkpress */
size_t foil_lzma_size(const uint8_t *data, size_t size);
size_t foil_lzma_work(void);
bool foil_lzma_unpack(const uint8_t *data, size_t size, uint8_t *out, size_t room, uint16_t *work);

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#define FAR_ROOM(n) heap_caps_malloc_prefer(n, 2, MALLOC_CAP_SPIRAM, MALLOC_CAP_8BIT)
/* Read and written for every bit that comes out: near memory makes it twice as quick. */
#define NEAR_ROOM(n) heap_caps_malloc_prefer(n, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT, MALLOC_CAP_8BIT)
#else
#define FAR_ROOM(n) malloc(n)
#define NEAR_ROOM(n) malloc(n)
#endif

static bool unpack(const char *name, uint8_t **out, size_t *size)
{
    char packed[40];
    size_t n = 0;
    snprintf(packed, sizeof packed, "%s.lz", name);
    const uint8_t *data = port_asset(packed, &n);
    const size_t whole = data ? foil_lzma_size(data, n) : 0;
    if (!whole || (*out && whole != *size)) return port_asset_done(data), false;
    const int64_t began = port_us();
    uint8_t *to = *out ? *out : FAR_ROOM(whole);
    uint16_t *work = NEAR_ROOM(foil_lzma_work());
    const bool good = to && work && foil_lzma_unpack(data, n, to, whole, work);
    free(work);
    port_asset_done(data);
    if (!good && !*out) free(to);
    if (good) *out = to, *size = whole;
    printf("ASSET %s %u -> %u in %d ms%s\n", name, (unsigned) n, (unsigned) whole, (int) ((port_us() - began) / 1000), good ? "" : ", broken");
    return good;
}

void foil_icons_start(void)
{
    uint8_t *to = foil_icon_px;
    size_t size = foil_icon_px_size;
    unpack("icons.bin", &to, &size);
#ifdef FOIL_TABLET
    to = foil_sys_px, size = foil_sys_px_size;
    unpack("icons_sys.bin", &to, &size);
#endif
}

const uint8_t *foil_asset(const char *name, size_t *size)
{
    static struct {
        char name[24];
        uint8_t *data;
        size_t size;
    } kept[4];
    for (int i = 0; i < 4; i++) {
        if (!kept[i].name[0]) snprintf(kept[i].name, sizeof kept[i].name, "%s", name);
        if (strcmp(kept[i].name, name)) continue;
        /* Without the memory for it now, it is tried again the next time it is asked for. */
        if (!kept[i].data) unpack(name, &kept[i].data, &kept[i].size);
        *size = kept[i].size;
        return kept[i].data;
    }
    return NULL;
}
