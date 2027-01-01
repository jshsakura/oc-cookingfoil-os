#include "guarded.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "diskio_impl.h"
#include "diskio_wl.h"
#include "esp_err.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "flash_guard.h"
#include "engine.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "wl_erase_block.h"

/* The round console's near memory is what its radio needs; flash is read into the far one through a piece of the near. */
#if CONFIG_IDF_TARGET_ESP32S3
#define SECTOR_IN MALLOC_CAP_SPIRAM
#else
#define SECTOR_IN MALLOC_CAP_INTERNAL
#endif

static wl_handle_t wear = WL_INVALID_HANDLE;

/* The log of the guard lies where the partition table leaves a gap, for a device in someone's hands gets a new system
 * over the air and never a new table. */
#define LOG_AT 0x12000
static bool volume_read(uint32_t sector, void *to) { return wl_read(wear, sector * FOIL_GUARD_SECTOR, to, FOIL_GUARD_SECTOR) == ESP_OK; }
/* What the time of a write goes into, for guarded_speed(). */
typedef struct { int count, us; } spent_t;
static spent_t erased, erased_blocks, no_block, filled, logged;
static bool spent(spent_t *s, int64_t from, bool good) { return s->count++, s->us += (int) (esp_timer_get_time() - from), good; }
static bool volume_erase(uint32_t sector)
{
    const int64_t from = esp_timer_get_time();
    return spent(&erased, from, wl_erase_range(wear, sector * FOIL_GUARD_SECTOR, FOIL_GUARD_SECTOR) == ESP_OK);
}
/* ESP-IDF writes what lies in the far memory 32 bytes at a time, each with a command and a wait of its own. By way of a
 * piece of the near one it goes out in whole pages. One writes at a time (turn), so there is one piece. */
enum { NEAR = 1024 };
static DRAM_ATTR uint32_t near_piece[NEAR / 4];
static bool volume_fill(uint32_t sector, const void *from)
{
    const int64_t began = esp_timer_get_time();
    for (size_t at = 0; at < FOIL_GUARD_SECTOR; at += NEAR) {
        memcpy(near_piece, (const uint8_t *) from + at, NEAR);
        if (wl_write(wear, sector * FOIL_GUARD_SECTOR + at, near_piece, NEAR) != ESP_OK) return false;
    }
    return spent(&filled, began, true);
}
static bool volume_write(uint32_t sector, const void *from) { return volume_erase(sector) && volume_fill(sector, from); }
static bool log_read(uint32_t at, void *to, size_t size) { return esp_flash_read(NULL, to, LOG_AT + at, size) == ESP_OK; }
static bool log_write(uint32_t at, const void *from, size_t size)
{
    const int64_t began = esp_timer_get_time();
    for (size_t done = 0, n; done < size; done += n) {
        n = size - done < NEAR ? size - done : NEAR;
        memcpy(near_piece, (const uint8_t *) from + done, n);
        if (esp_flash_write(NULL, near_piece, LOG_AT + at + done, n) != ESP_OK) return false;
    }
    return spent(&logged, began, true);
}
static bool log_erase(uint32_t page)
{
    const int64_t from = esp_timer_get_time();
    return spent(&erased, from, esp_flash_erase_region(NULL, LOG_AT + page * FOIL_GUARD_SECTOR, FOIL_GUARD_SECTOR) == ESP_OK);
}
static bool volume_erase_block(uint32_t sector)
{
    const int64_t from = esp_timer_get_time();
    const bool good = wl_erase_block(wear, sector);
    return spent(good ? &erased_blocks : &no_block, from, good);
}
static const foil_guard_flash_t GUARDED = {volume_read, volume_write, log_read, log_write, log_erase, volume_erase, volume_fill, volume_erase_block};
static foil_guard_t guard;
static SemaphoreHandle_t turn; /* one writes or erases at a time */
static _Atomic bool is_more, is_busy;
static _Atomic TickType_t used_at;

static bool is_gap_free(void)
{
    bool is_free = true;
    for (esp_partition_iterator_t i = esp_partition_find(ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL); i; i = esp_partition_next(i)) {
        const esp_partition_t *p = esp_partition_get(i);
        if (p->address < LOG_AT + FOIL_GUARD_PAGES * FOIL_GUARD_SECTOR && p->address + p->size > LOG_AT) is_free = false;
    }
    return is_free;
}

static DSTATUS disk_ready(BYTE drive) { return 0; }
static DRESULT disk_read_sectors(BYTE drive, BYTE *to, DWORD sector, UINT count)
{
    used_at = xTaskGetTickCount();
    return wl_read(wear, sector * FOIL_GUARD_SECTOR, to, count * FOIL_GUARD_SECTOR) == ESP_OK ? RES_OK : RES_ERROR;
}
static DRESULT disk_write_sectors(BYTE drive, const BYTE *from, DWORD sector, UINT count)
{
    bool good = true;
    xSemaphoreTake(turn, portMAX_DELAY);
    for (; good && count; count--, sector++, from += FOIL_GUARD_SECTOR) good = foil_guard_write(&guard, sector, from);
    xSemaphoreGive(turn);
    is_more = true;
    used_at = xTaskGetTickCount();
    return good ? RES_OK : RES_ERROR;
}

void guarded_hold(void) { if (turn) xSemaphoreTake(turn, portMAX_DELAY); }
void guarded_go(void) { if (turn) xSemaphoreGive(turn); }

void guarded_busy(bool on) { is_busy = on; }

/* What is free is erased while nothing is read or written and no game runs: whoever comes meanwhile waits for one erase,
 * a sixth of a second at the most. The time after a start belongs to those who read. */
static void ahead(void *unused)
{
    (void) unused;
    vTaskDelay(pdMS_TO_TICKS(20000));
    for (;;) {
        if (!is_more || is_busy || xTaskGetTickCount() - used_at < pdMS_TO_TICKS(1500)) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        xSemaphoreTake(turn, portMAX_DELAY);
        is_more = foil_guard_step(&guard);
        xSemaphoreGive(turn);
        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static DRESULT disk_control(BYTE drive, BYTE what, void *to)
{
    if (what == CTRL_SYNC) return RES_OK;
    if (what == GET_SECTOR_COUNT) return *(DWORD *) to = wl_size(wear) / FOIL_GUARD_SECTOR, RES_OK;
    if (what == GET_SECTOR_SIZE) return *(WORD *) to = FOIL_GUARD_SECTOR, RES_OK;
    return RES_ERROR;
}

void guarded_mount(const char *place, wl_handle_t *handle)
{
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = true, .max_files = 6, .allocation_unit_size = 4096};
    static const ff_diskio_impl_t DISK = {disk_ready, disk_ready, disk_read_sectors, disk_write_sectors, disk_control};
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "storage");
    void *sector = is_gap_free() ? heap_caps_malloc(FOIL_GUARD_SECTOR, SECTOR_IN | MALLOC_CAP_8BIT) : NULL;
    foil_guard_mended_t mended = {0};
    if (sector && part && wl_mount(part, &wear) == ESP_OK) {
        const int64_t from = esp_timer_get_time();
        const bool good = foil_guard_start(&guard, &GUARDED, sector, &mended) && foil_guard_mend(&guard, &mended);
        printf("STORAGE guarded=%d finished=%d entries=%d cut=%d freed_kb=%d ms=%d\n", good, mended.finished, mended.entries,
               mended.cut, mended.freed * 4, (int) ((esp_timer_get_time() - from) / 1000));
        wl_unmount(wear);
    }
    ESP_ERROR_CHECK(esp_vfs_fat_spiflash_mount_rw_wl(place, "storage", &mount, &wear));
    /* Read once more, for a storage that could not be read has just been made anew. */
    if (sector && foil_guard_start(&guard, &GUARDED, sector, &mended) && (turn = xSemaphoreCreateMutex())) {
        ff_diskio_register(ff_diskio_get_pdrv_wl(wear), &DISK);
        is_more = foil_guard_prepare(&guard);
        /* It sleeps nearly always, so its stack lies in the far memory. */
        if (is_more) xTaskCreatePinnedToCoreWithCaps(ahead, "ahead", 6144, NULL, 1, NULL, 0, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    *handle = wear;
}

static void spent_say(const char *on)
{
    printf("SPENT %s erase %d in %d ms, blocks %d in %d ms, no block %d, fill %d in %d ms, log %d in %d ms\n", on, erased.count, erased.us / 1000, erased_blocks.count,
           erased_blocks.us / 1000, no_block.count, filled.count, filled.us / 1000, logged.count, logged.us / 1000);
    erased = erased_blocks = no_block = filled = logged = (spent_t) {0};
}
static int kb_s(size_t size, int64_t from) { return (int) (size * 1000000LL / 1024 / (esp_timer_get_time() - from + 1)); }

void guarded_speed(const char *folder)
{
    enum { ALL = 1024 * 1024, PIECE = 16384, LITTLE = 300, SAVES = 10, LINES = 4096 };
    char path[120];
    uint8_t *data = foil_big_alloc(PIECE);
    snprintf(path, sizeof path, "%s/speed.tmp", folder);
    FILE *f = data ? fopen(path, "wb") : NULL;
    if (!f) {
        printf("SPEED %s cannot be written\n", folder);
        foil_big_free(data);
        return;
    }
    bool good = true;
    for (int i = 0; i < PIECE; i++) data[i] = (uint8_t) (i * 7 + (i >> 8));
    spent_say("before");
    int64_t from = esp_timer_get_time();
    for (int at = 0; good && at < ALL; at += PIECE) good = fwrite(data, 1, PIECE, f) == PIECE;
    good = fclose(f) == 0 && good;
    const int write = kb_s(ALL, from);
    spent_say("1 MB");
    from = esp_timer_get_time();
    f = fopen(path, "rb");
    for (int at = 0; f && good && at < ALL; at += PIECE) {
        good = fread(data, 1, PIECE, f) == PIECE;
        for (int i = 0; good && i < PIECE; i += 97) good = data[i] == (uint8_t) (i * 7 + (i >> 8));
    }
    if (f) fclose(f);
    const int read = kb_s(ALL, from);
    /* As text is read and written: a little at a time. */
    from = esp_timer_get_time();
    f = fopen(path, "wb");
    for (int i = 0; f && good && i < LINES; i++) good = fwrite(data, 1, 32, f) == 32;
    if (f) good = fclose(f) == 0 && good;
    const int bits_out = kb_s(LINES * 32, from);
    spent_say("128 KB by 32");
    from = esp_timer_get_time();
    f = fopen(path, "rb");
    for (int i = 0; f && good && i < LINES; i++) good = fread(data, 1, 32, f) == 32;
    if (f) fclose(f);
    const int bits_in = kb_s(LINES * 32, from);
    from = esp_timer_get_time();
    for (int i = 0; good && i < SAVES; i++) {
        data[0] = (uint8_t) i;
        good = foil_write_file(path, data, LITTLE);
    }
    const int save = (int) ((esp_timer_get_time() - from) / 1000 / SAVES);
    spent_say("10 saves");
    remove(path);
    foil_big_free(data);
    printf("SPEED %s good=%d write=%d read=%d small_write=%d small_read=%d KB/s save_ms=%d blank=%d\n", folder, good, write, read, bits_out, bits_in, save, !is_more);
}
