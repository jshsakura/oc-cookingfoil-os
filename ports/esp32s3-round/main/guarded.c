#include "guarded.h"
#include <stdio.h>

#include "diskio_impl.h"
#include "diskio_wl.h"
#include "esp_err.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "flash_guard.h"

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
static bool volume_write(uint32_t sector, const void *from)
{
    return wl_erase_range(wear, sector * FOIL_GUARD_SECTOR, FOIL_GUARD_SECTOR) == ESP_OK
           && wl_write(wear, sector * FOIL_GUARD_SECTOR, from, FOIL_GUARD_SECTOR) == ESP_OK;
}
static bool log_read(uint32_t at, void *to, size_t size) { return esp_flash_read(NULL, to, LOG_AT + at, size) == ESP_OK; }
static bool log_write(uint32_t at, const void *from, size_t size) { return esp_flash_write(NULL, from, LOG_AT + at, size) == ESP_OK; }
static bool log_erase(uint32_t page) { return esp_flash_erase_region(NULL, LOG_AT + page * FOIL_GUARD_SECTOR, FOIL_GUARD_SECTOR) == ESP_OK; }
static const foil_guard_flash_t GUARDED = {volume_read, volume_write, log_read, log_write, log_erase};
static foil_guard_t guard;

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
    return wl_read(wear, sector * FOIL_GUARD_SECTOR, to, count * FOIL_GUARD_SECTOR) == ESP_OK ? RES_OK : RES_ERROR;
}
static DRESULT disk_write_sectors(BYTE drive, const BYTE *from, DWORD sector, UINT count)
{
    for (; count; count--, sector++, from += FOIL_GUARD_SECTOR) if (!foil_guard_write(&guard, sector, from)) return RES_ERROR;
    return RES_OK;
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
    if (sector && foil_guard_start(&guard, &GUARDED, sector, &mended)) ff_diskio_register(ff_diskio_get_pdrv_wl(wear), &DISK);
    *handle = wear;
}
