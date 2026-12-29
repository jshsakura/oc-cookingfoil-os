/*
 * Where games, saves and posters are kept: on the SD card when one is in at the start, else
 * on the flash chip. The place is chosen once, because everything read so far came from it.
 *
 * Without CONFIG_FOIL_SD_CARD nothing here can change a card: every command that writes or
 * erases is refused before it reaches the wire.
 */
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "board.h"
#include "diskio_impl.h"
#include "diskio_wl.h"
#include "flash_guard.h"
#include "driver/sdmmc_host.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "engine.h"
#include "port.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdkconfig.h"
#include "sdmmc_cmd.h"
#include "wear_levelling.h"

#define TAG "store"
#define CARD "/sd"
#define CARD_HOME CARD "/cookingfoil"
#define FLASH "/storage"
#define SD_LDO 4
#define ASK_EVERY_US 1000000
/* How much a file takes at the least on a card made new: FAT32 goes up to 32 GB with it, and larger cards become exFAT. */
#define UNIT 32768

static sdmmc_card_t *card;
static sd_pwr_ctrl_handle_t power;
static bool on_card;
static port_card_t found = PORT_CARD_NONE; /* what the last look into it found */
static sdmmc_host_t wires; /* how the start asked the card */
static wl_handle_t wear = WL_INVALID_HANDLE;

/* The radio's chip hangs on the other slot of the same controller, and whichever of the two
 * comes first has set the controller up. */
static esp_err_t controller_on(void)
{
    const esp_err_t err = sdmmc_host_init();
    return err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_FOUND ? ESP_OK : err;
}
/* Nothing is taken from it again: the radio's interrupt looks at both slots. So a card is taken in at the start alone,
 * and what comes to one later ends in a new start. */
static esp_err_t slot_off(int slot)
{
    (void) slot;
    return ESP_OK;
}

#if !CONFIG_FOIL_SD_CARD
static esp_err_t only_read(int slot, sdmmc_command_t *command)
{
    /* Every command that moves data towards a memory card, and the three that erase. */
    const bool writes = command->data && !(command->flags & SCF_CMD_READ);
    const bool erases = command->opcode == 32 || command->opcode == 33 || command->opcode == 38;
    if (writes || erases) {
        ESP_LOGE(TAG, "refused command %u: this build does not write to a card", (unsigned) command->opcode);
        return ESP_ERR_NOT_ALLOWED;
    }
    return sdmmc_host_do_transaction(slot, command);
}
#endif

/* With `empties` the card is made new, whatever it holds. Nothing but port_home_card_format() asks for that. */
static bool mount_card(bool empties)
{
    found = PORT_CARD_NONE;
    const sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = SD_LDO};
    if (!power && sd_pwr_ctrl_new_on_chip_ldo(&ldo, &power) != ESP_OK) return false;
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.pwr_ctrl_handle = power;
    host.init = controller_on;
    host.flags |= SDMMC_HOST_FLAG_DEINIT_ARG;
    host.deinit_p = slot_off;
#if !CONFIG_FOIL_SD_CARD
    host.do_transaction = only_read;
#endif
    wires = host;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = 43, slot.cmd = 44, slot.d0 = 39, slot.d1 = 40, slot.d2 = 41, slot.d3 = 42;
    slot.width = 4;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    /* A card that cannot be read holds someone's files all the same. */
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = empties, .max_files = 8, .allocation_unit_size = UNIT};
    const esp_err_t err = esp_vfs_fat_sdmmc_mount(CARD, &host, &slot, &mount, &card);
    if (err != ESP_OK) {
        card = NULL;
        /* It answered, but holds no file system this system knows. */
        if (err == ESP_FAIL) found = PORT_CARD_UNREADABLE;
        ESP_LOGW(TAG, "no card taken in (%x)", err);
    } else {
        found = PORT_CARD_IN;
    }
    return card != NULL;
}
bool store_card_mount(void) { return mount_card(false); }

void store_card_print(void)
{
    if (!card) {
        puts("CARD none");
        return;
    }
    uint64_t total = 0, free_bytes = 0;
    esp_vfs_fat_info(CARD, &total, &free_bytes);
    printf("CARD %s khz=%d bits=%d total_mb=%u free_mb=%u\n", card->cid.name, card->real_freq_khz, 1 << card->log_bus_width,
           (unsigned) (total >> 20), (unsigned) (free_bytes >> 20));
}

static bool copy_file(const char *from, const char *to)
{
    enum { PIECE = 16384 };
    FILE *in = fopen(from, "rb"), *out = in ? fopen(to, "wb") : NULL;
    char *piece = out ? malloc(PIECE) : NULL;
    bool good = piece != NULL;
    for (size_t n; good && (n = fread(piece, 1, PIECE, in)) > 0;) good = fwrite(piece, 1, n, out) == n;
    if (in) good = good && !ferror(in), fclose(in);
    if (out) good = fclose(out) == 0 && good;
    free(piece);
    if (out && !good) remove(to);
    return good;
}

/* What is kept on a card. A card without these cannot be used. */
static const char *const KEPT[] = {"games", "saves", "config", "notes", "chats", "rec", "art", "info"};
enum { KINDS = sizeof KEPT / sizeof *KEPT };
#define SHARED CARD_HOME "/config/shared"

/* The first time a card is used it gets what the device holds, which keeps its own. What the card has
 * already is left as it is. Cut short, it is gone on with at the next start. */
static void share_with_card(void)
{
    char from[300], to[300], temp[310];
    struct stat st;
    bool all = true;
    if (stat(SHARED, &st) == 0) return;
    for (size_t i = 0; i < KINDS; i++) {
        if (!strcmp(KEPT[i], "config")) continue; /* never leaves the device */
        snprintf(from, sizeof from, FLASH "/%s", KEPT[i]);
        DIR *d = opendir(from);
        for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
            snprintf(from, sizeof from, FLASH "/%s/%.250s", KEPT[i], e->d_name);
            snprintf(to, sizeof to, CARD_HOME "/%s/%.250s", KEPT[i], e->d_name);
            snprintf(temp, sizeof temp, "%s.foilnew", to);
            if (stat(from, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            if (stat(to, &st) == 0) continue;
            /* Any other trouble than "not there" is no leave to write. */
            if (errno == ENOENT && copy_file(from, temp) && rename(temp, to) == 0) continue;
            ESP_LOGW(TAG, "a file did not reach the card");
            all = false;
        }
        if (d) closedir(d);
    }
    FILE *f = all ? fopen(SHARED, "wb") : NULL;
    if (f) fclose(f);
}

/* Has it our folders, and does it take a file and give it back? */
static bool is_usable(void)
{
    static const char TRY[] = CARD_HOME "/config/try";
    char path[64], back[4] = "";
    int why = mkdir(CARD_HOME, 0775) && errno != EEXIST ? errno : 0;
    for (size_t i = 0; i < KINDS; i++) {
        snprintf(path, sizeof path, CARD_HOME "/%s", KEPT[i]);
        if (mkdir(path, 0775) && errno != EEXIST && !why) why = errno;
        struct stat st;
        if (stat(path, &st) != 0 || !S_ISDIR(st.st_mode)) {
            printf("CARD keeps no folder: %d\n", why); /* 0 or 2: it said yes and forgot */
            return false;
        }
    }
    FILE *f = fopen(TRY, "wb");
    bool good = f && fwrite("foil", 1, 4, f) == 4;
    if (f) good = fclose(f) == 0 && good;
    f = good ? fopen(TRY, "rb") : NULL;
    good = f && fread(back, 1, 4, f) == 4 && !memcmp(back, "foil", 4);
    if (f) fclose(f);
    remove(TRY);
    return good;
}

static void folders(const char *home)
{
    static const char *const names[] = {"", "/games", "/saves", "/config"};
    char path[64];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        snprintf(path, sizeof path, "%s%s", home, names[i]);
        mkdir(path, 0775);
    }
}

/* A storage that cannot be read is made anew, and what the person had set would be gone with it: how the glass was
 * fitted, the network, the hub, the home. So each start puts the few small files that hold it aside in another
 * partition, and takes from there one that is missing. */
static void spare(void)
{
    static const char *const FILES[] = {"foil.conf", "net.conf", "dash.conf"};
    enum { MOST = 1500 };
    nvs_handle_t aside;
    char path[64], *now = malloc(MOST), *then = malloc(MOST);
    if (!now || !then || nvs_flash_init() != ESP_OK || nvs_open("spare", NVS_READWRITE, &aside) != ESP_OK) {
        ESP_LOGW(TAG, "the settings have no copy");
        free(now), free(then);
        return;
    }
    for (size_t i = 0; i < sizeof FILES / sizeof *FILES; i++) {
        size_t had = MOST;
        snprintf(path, sizeof path, FLASH "/config/%s", FILES[i]);
        const bool has = nvs_get_blob(aside, FILES[i], then, &had) == ESP_OK;
        struct stat st;
        if (stat(path, &st) != 0) {
            /* It is written over by renaming: cut short there, the new one lies beside. */
            char beside[72];
            snprintf(beside, sizeof beside, "%s.new", path);
            const bool good = rename(beside, path) == 0 || (has && errno == ENOENT && foil_write_file(path, then, had));
            if (good) ESP_LOGW(TAG, "%s was put back", FILES[i]);
            continue;
        }
        FILE *f = fopen(path, "rb");
        const size_t n = f ? fread(now, 1, MOST, f) : 0;
        if (f) fclose(f);
        if (!n || n == MOST || (has && had == n && !memcmp(now, then, n))) continue;
        if (nvs_set_blob(aside, FILES[i], now, n) != ESP_OK) ESP_LOGW(TAG, "%s has no copy", FILES[i]);
    }
    nvs_commit(aside);
    nvs_close(aside);
    free(now), free(then);
}

/* A card that cannot be read is made new at the start that follows. Asked for once, it is done once. */
static bool wants_empty(void)
{
    nvs_handle_t h;
    uint8_t asked = 0;
    if (nvs_flash_init() != ESP_OK || nvs_open("card", NVS_READWRITE, &h) != ESP_OK) return false;
    if (nvs_get_u8(h, "empty", &asked) == ESP_OK) nvs_erase_key(h, "empty"), nvs_commit(h);
    nvs_close(h);
    return asked == 1;
}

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

static void mount_flash(void)
{
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = true, .max_files = 6, .allocation_unit_size = 4096};
    static const ff_diskio_impl_t DISK = {disk_ready, disk_ready, disk_read_sectors, disk_write_sectors, disk_control};
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_FAT, "storage");
    void *sector = is_gap_free() ? heap_caps_malloc(FOIL_GUARD_SECTOR, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) : NULL;
    foil_guard_mended_t mended = {0};
    if (sector && part && wl_mount(part, &wear) == ESP_OK) {
        const int64_t from = esp_timer_get_time();
        const bool good = foil_guard_start(&guard, &GUARDED, sector, &mended) && foil_guard_mend(&guard, &mended);
        printf("STORAGE guarded=%d finished=%d entries=%d cut=%d freed_kb=%d ms=%d\n", good, mended.finished, mended.entries,
               mended.cut, mended.freed * 4, (int) ((esp_timer_get_time() - from) / 1000));
        wl_unmount(wear);
    }
    ESP_ERROR_CHECK(esp_vfs_fat_spiflash_mount_rw_wl(FLASH, "storage", &mount, &wear));
    /* Read once more, for a storage that could not be read has just been made anew. */
    if (sector && foil_guard_start(&guard, &GUARDED, sector, &mended)) ff_diskio_register(ff_diskio_get_pdrv_wl(wear), &DISK);
}

void store_start(void)
{
    mount_flash();
#if CONFIG_FOIL_SD_CARD
    on_card = mount_card(wants_empty());
#endif
    folders(FLASH);
    spare();
    if (on_card && !is_usable()) {
        ESP_LOGW(TAG, "the card takes no files, so the device keeps its own");
        on_card = false;
        found = PORT_CARD_UNREADABLE;
    }
    if (on_card) share_with_card();
}

#if CONFIG_FOIL_SD_CARD
port_card_t port_home_card(void) { return found; }

/* Everything read so far came from the device, so a card that answers is taken in by starting anew. */
void port_home_card_look(void)
{
    if (on_card || card || !power) return;
    static sdmmc_card_t it;
    if (sdmmc_card_init(&wires, &it) == ESP_OK) esp_restart();
    found = PORT_CARD_NONE;
}

void port_home_card_format(void)
{
    esp_vfs_fat_mount_config_t with = {.max_files = 8, .allocation_unit_size = UNIT};
    nvs_handle_t h;
    if (card) {
        if (esp_vfs_fat_sdcard_format_cfg(CARD, card, &with) == ESP_OK) esp_restart();
    } else if (nvs_open("card", NVS_READWRITE, &h) == ESP_OK) {
        const bool kept = nvs_set_u8(h, "empty", 1) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        if (kept) esp_restart();
    }
    ESP_LOGE(TAG, "the card was not formatted");
}
#endif

bool store_on_card(void) { return on_card; }
bool port_on_card(void) { return on_card; }
const char *port_home_dir(void) { return FLASH; }
const char *port_data_dir(void) { return on_card ? CARD_HOME : FLASH; }

void port_storage_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    esp_vfs_fat_info(on_card ? CARD : FLASH, total, free_bytes);
}

/* A card that is gone is not unmounted: another thread may be in the middle of a file on it, and all it gets is
 * an error. When a card is in again the device starts anew, for the one that comes may be another, or have
 * been written to elsewhere. */
bool store_card_lost(void)
{
    static int64_t asked_at;
    static int silent;
    static bool is_lost;
    const int64_t now = esp_timer_get_time();
    if (!on_card || now - asked_at < ASK_EVERY_US) return false;
    asked_at = now;
    if (is_lost) {
        static sdmmc_card_t probe;
        if (sdmmc_card_init(&card->host, &probe) == ESP_OK) esp_restart();
        return false;
    }
    silent = sdmmc_get_status(card) == ESP_OK ? 0 : silent + 1;
    if (silent < 2) return false;
    is_lost = true;
    return true;
}
