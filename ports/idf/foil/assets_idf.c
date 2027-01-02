/* The fonts and icons, which lie behind the running firmware image (tools/tail.py). The same for every Espressif board.
 *
 * The program itself runs from the large memory, so flash is written to while everything goes on. Whoever reads flash at
 * its address in that moment stands still for good on the P4, and the watchdog starts the device anew without a word; the
 * S3 is built the same. So a file is read through the driver, which waits for its turn, into memory. */
#include <stdio.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "engine.h"
#include "port.h"

#define TAIL_ALIGN 4096

typedef struct {
    char magic[8];
    uint32_t files, size;
    struct {
        char name[24];
        uint32_t at, size;
    } file[];
} tail_t;

#define MOST 16

static const esp_partition_t *app;
static size_t begins;

static const tail_t *find(void)
{
    static FOIL_FAR struct { tail_t head; uint8_t files[MOST * 32]; } seen;
    app = esp_ota_get_running_partition();
    const esp_partition_pos_t place = {.offset = app->address, .size = app->size};
    esp_image_metadata_t image;
    if (esp_image_get_metadata(&place, &image) != ESP_OK) return NULL;
    begins = (image.image_len + TAIL_ALIGN - 1) / TAIL_ALIGN * TAIL_ALIGN;
    if (begins + sizeof seen > app->size || esp_partition_read(app, begins, &seen, sizeof seen) != ESP_OK) return NULL;
    if (memcmp(seen.head.magic, "FOILTAIL", 8) || seen.head.size > app->size - begins || seen.head.files > MOST) return NULL;
    return &seen.head;
}

static const uint8_t *give(const tail_t *tail, uint32_t i)
{
    uint8_t *to = foil_big_alloc(tail->file[i].size);
    if (to && esp_partition_read(app, begins + tail->file[i].at, to, tail->file[i].size) == ESP_OK) return to;
    foil_big_free(to);
    return NULL;
}

void port_asset_done(const uint8_t *data) { foil_big_free((void *) data); }

static const tail_t *tail;

/* Its number, or -1. */
static int named(const char *name)
{
    static bool looked;
    if (!looked) {
        tail = find();
        looked = true;
        if (!tail) printf("ASSET none behind the firmware: it was not written whole\n");
    }
    for (uint32_t i = 0; tail && i < tail->files; i++) if (!strncmp(tail->file[i].name, name, sizeof tail->file[i].name)) return (int) i;
    return -1;
}

const uint8_t *port_asset(const char *name, size_t *size)
{
    const int i = named(name);
    if (i < 0) return NULL;
    *size = tail->file[i].size;
    return give(tail, (uint32_t) i);
}

bool port_asset_read(const char *name, size_t at, void *to, size_t size)
{
    const int i = named(name);
    return i >= 0 && at <= tail->file[i].size && size <= tail->file[i].size - at
        && esp_partition_read(app, begins + tail->file[i].at + at, to, size) == ESP_OK;
}
