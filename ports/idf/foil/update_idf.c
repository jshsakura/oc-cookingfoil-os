/* Handing over to the updater, which lives in ota_1 (ports/esp32s3-updater), and keeping a copy of
 * this system for it to go back to. The tablet has no updater: it holds two systems, and the new one
 * is put beside the running one. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "port.h"
#include "sha256.h"

#define PIECE 4096

#ifdef FOIL_TABLET
/* Two equal halves: the system that does not run is the place of the next one. */
static const esp_partition_t *updater(void) { return esp_ota_get_next_update_partition(NULL); }
#else
static const esp_partition_t *updater(void)
{
    const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_1, NULL);
    return p == esp_ota_get_running_partition() ? NULL : p;
}
#endif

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

#ifdef FOIL_TABLET
static bool sum_flash(const esp_partition_t *p, uint32_t size, uint8_t *piece, uint8_t out[32])
{
    foil_sha256_t sum;
    bool good = true;
    foil_sha256_begin(&sum);
    for (uint32_t at = 0; good && at < size; at += PIECE) {
        const size_t n = size - at < PIECE ? size - at : PIECE;
        good = esp_partition_read(p, at, piece, n) == ESP_OK;
        foil_sha256_add(&sum, piece, n);
    }
    foil_sha256_end(&sum, out);
    return good;
}

bool port_update_place(const char *path, void (*progress)(int percent))
{
    const esp_partition_t *to = updater();
    uint8_t *piece = malloc(PIECE), want[32], have[32];
    FILE *f = to && piece ? fopen(path, "rb") : NULL;
    esp_ota_handle_t writing = 0;
    uint32_t size = 0, at = 0;
    if (f && fseek(f, 0, SEEK_END) == 0) size = (uint32_t) ftell(f), rewind(f);
    bool good = size > 0 && size <= to->size && esp_ota_begin(to, OTA_WITH_SEQUENTIAL_WRITES, &writing) == ESP_OK;
    for (size_t n; good && (n = fread(piece, 1, PIECE, f)) > 0; at += (uint32_t) n) {
        good = esp_ota_write(writing, piece, n) == ESP_OK;
        if (at % (16 * PIECE) == 0) progress((int) ((uint64_t) at * 100 / size));
    }
    if (f) fclose(f);
    /* The end checks the image; the fonts behind it are checked against the file. */
    if (writing) good = (good && at == size ? esp_ota_end(writing) : (esp_ota_abort(writing), ESP_FAIL)) == ESP_OK;
    good = good && sum_file(path, size, piece, want) && sum_flash(to, size, piece, have) && !memcmp(want, have, sizeof want);
    free(piece);
    return good;
}
#endif

bool port_update_go(void)
{
    const esp_partition_t *p = updater();
    /* Checks the whole image before it is trusted with the start. */
    if (!p || esp_ota_set_boot_partition(p) != ESP_OK) return false;
    esp_restart();
    return true;
}

void port_update_good(void) { esp_ota_mark_app_valid_cancel_rollback(); }
