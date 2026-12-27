/* The fonts and icons, which lie behind the running firmware image (tools/tail.py). They are read
 * where they are, in flash. The same for every Espressif board. */
#include <stdio.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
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
        return (const uint8_t *) tail + tail->file[i].at;
    }
    return NULL;
}
