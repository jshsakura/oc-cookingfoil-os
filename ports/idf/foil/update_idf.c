/* Handing over to the updater, which lives in ota_1 (ports/esp32s3-updater, ports/esp32p4-updater), and
 * keeping a copy of this system for it to go back to. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_vfs_fat.h"
#include "port.h"
#include "sha256.h"

#define PIECE 4096

static const esp_partition_t *updater(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    return p == esp_ota_get_running_partition() ? NULL : p;
}

uint64_t port_update_room(void)
{
    uint64_t total = 0, room = 0;
    esp_vfs_fat_info(port_home_dir(), &total, &room);
    return room;
}

uint32_t port_update_size(void)
{
    const esp_partition_t *app = esp_ota_get_running_partition();
    const esp_partition_pos_t place = {.offset = app->address, .size = app->size};
    esp_image_metadata_t image;
    struct { char magic[8]; uint32_t files, size; } tail;
    if (!updater() || esp_image_get_metadata(&place, &image) != ESP_OK) return 0;
    /* The fonts lie behind the image (tools/tail.py) and are part of the system. */
    const uint32_t at = (image.image_len + PIECE - 1) / PIECE * PIECE;
    if (at + sizeof tail > app->size || esp_partition_read(app, at, &tail, sizeof tail) != ESP_OK) return 0;
    return !memcmp(tail.magic, "FOILTAIL", 8) && tail.size <= app->size - at ? at + tail.size : 0;
}

static bool sum_file(const char *path, uint32_t size, uint8_t *piece, uint8_t out[32])
{
    foil_sha256_t sum;
    uint32_t got = 0;
    FILE *f = fopen(path, "rb");
    foil_sha256_begin(&sum);
    for (size_t n; f && (n = fread(piece, 1, PIECE, f)) > 0; got += (uint32_t) n) foil_sha256_add(&sum, piece, n);
    if (f) fclose(f);
    foil_sha256_end(&sum, out);
    return f && got == size;
}

bool port_update_keep(const char *path, uint8_t out[32], void (*progress)(int percent))
{
    const esp_partition_t *app = esp_ota_get_running_partition();
    const uint32_t size = port_update_size();
    uint8_t *piece = malloc(PIECE), back[32];
    FILE *f = size && piece ? fopen(path, "wb") : NULL;
    foil_sha256_t sum;
    bool good = f != NULL;
    foil_sha256_begin(&sum);
    for (uint32_t at = 0; good && at < size; at += PIECE) {
        const size_t n = size - at < PIECE ? size - at : PIECE;
        good = esp_partition_read(app, at, piece, n) == ESP_OK && fwrite(piece, 1, n, f) == n;
        foil_sha256_add(&sum, piece, n);
        if (at % (64 * PIECE) == 0) progress((int) ((uint64_t) at * 100 / size));
    }
    if (f && fclose(f) != 0) good = false;
    foil_sha256_end(&sum, out);
    good = good && sum_file(path, size, piece, back) && !memcmp(back, out, sizeof back);
    free(piece);
    return good;
}

bool port_update_go(void)
{
    const esp_partition_t *p = updater();
    /* Checks the whole image before it is trusted with the start. */
    if (!p || esp_ota_set_boot_partition(p) != ESP_OK) return false;
    esp_restart();
    return true;
}

void port_update_good(void) { esp_ota_mark_app_valid_cancel_rollback(); }
