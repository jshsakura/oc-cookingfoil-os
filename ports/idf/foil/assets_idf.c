/* The fonts and icons, which lie behind the running firmware image (tools/tail.py). The same for every Espressif board.
 *
 * The program itself runs from the large memory, so flash is written to while everything goes on. Whoever reads flash at
 * its address in that moment stands still for good on the P4, and the watchdog starts the device anew without a word. So
 * there a file is read through the driver, which waits for its turn, into memory. The round one, with a quarter of the
 * memory, still reads them where they are. */
#include <stdio.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "engine.h"
#include "sdkconfig.h"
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

#ifdef CONFIG_IDF_TARGET_ESP32P4
#define MOST 16

static const esp_partition_t *app;
static size_t begins;

static const tail_t *find(void)
{
    static struct { tail_t head; uint8_t files[MOST * 32]; } seen;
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
#else
static const tail_t *find(void)
{
    const esp_partition_t *app = esp_ota_get_running_partition();
    const esp_partition_pos_t place = {.offset = app->address, .size = app->size};
    esp_image_metadata_t image;
    if (esp_image_get_metadata(&place, &image) != ESP_OK) return NULL;
    const size_t at = (image.image_len + TAIL_ALIGN - 1) / TAIL_ALIGN * TAIL_ALIGN;
    tail_t head;
    if (at + sizeof head > app->size || esp_partition_read(app, at, &head, sizeof head) != ESP_OK) return NULL;
    if (memcmp(head.magic, "FOILTAIL", 8) || head.size > app->size - at || head.files > 16) return NULL;
    const void *seen = NULL;
    esp_partition_mmap_handle_t handle;
    if (esp_partition_mmap(app, at, head.size, ESP_PARTITION_MMAP_DATA, &seen, &handle) != ESP_OK) return NULL;
    return seen;
}

static const uint8_t *give(const tail_t *tail, uint32_t i) { return (const uint8_t *) tail + tail->file[i].at; }
void port_asset_done(const uint8_t *data) { (void) data; }
#endif

const uint8_t *port_asset(const char *name, size_t *size)
{
    static const tail_t *tail;
    static bool looked;
    if (!looked) {
        tail = find();
        looked = true;
        if (!tail) printf("ASSET none behind the firmware: it was not written whole\n");
    }
    for (uint32_t i = 0; tail && i < tail->files; i++) {
        if (strncmp(tail->file[i].name, name, sizeof tail->file[i].name)) continue;
        *size = tail->file[i].size;
        return give(tail, i);
    }
    return NULL;
}
