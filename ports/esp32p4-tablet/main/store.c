/*
 * Where games, saves and posters are kept: on the flash chip. An SD card that is in at the start is a second place for
 * games, and the one for music, pictures and recordings. Saves and settings never go there, so it can be taken out.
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
#include "driver/sdmmc_host.h"
#include "esp_flash.h"
#include "guarded.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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

/* With `empties` the card is made new, whatever it holds. Nothing but port_card_format() asks for that. */
static bool mount_card(bool empties)
{
    found = PORT_CARD_NONE;
    const sd_pwr_ctrl_ldo_config_t ldo = {.ldo_chan_id = SD_LDO};
    if (!power && sd_pwr_ctrl_new_on_chip_ldo(&ldo, &power) != ESP_OK) return false;
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    /* What does not lie where the controller can reach it goes through this many sectors at a time, or else one by one. */
    host.unaligned_multi_block_rw_max_chunk_size = 16;
    host.pwr_ctrl_handle = power;
    host.init = controller_on;
    host.flags |= SDMMC_HOST_FLAG_DEINIT_ARG;
    host.deinit_p = slot_off;
#if !CONFIG_FOIL_SD_CARD
    host.do_transaction = only_read;
#endif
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
        puts(found == PORT_CARD_UNREADABLE ? "CARD unreadable: it answers, but holds no file system that can be used" : "CARD none");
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
static const char *const KEPT[] = {"games", "music", "photos", "voice", "config"};
enum { KINDS = sizeof KEPT / sizeof *KEPT };
/* Until 0.2.60 everything went onto the card, saves too, and this mark says that it did on this one. */
#define SHARED CARD_HOME "/config/shared"
#define ROOM_LEFT (6u << 20) /* an update needs that much */

/* What was saved on such a card comes into the device, once. A save that is in both is taken from the card when it is the
 * newer one, and the device's goes onto the card first. Nothing on the card is deleted. */
static void take_from_card(void)
{
    static const char *const OURS[] = {"saves", "notes", "chats"};
    char from[300], to[300], temp[310], aside[310];
    struct stat st, own;
    bool all = true;
    if (stat(SHARED, &st) != 0) return;
    mkdir(CARD_HOME "/before", 0775);
    for (size_t i = 0; i < sizeof OURS / sizeof *OURS; i++) {
        snprintf(to, sizeof to, FLASH "/%s", OURS[i]);
        mkdir(to, 0775);
        snprintf(from, sizeof from, CARD_HOME "/%s", OURS[i]);
        DIR *d = opendir(from);
        for (struct dirent *e; d && (e = readdir(d)) != NULL;) {
            uint64_t total = 0, left = 0;
            snprintf(from, sizeof from, CARD_HOME "/%s/%.250s", OURS[i], e->d_name);
            snprintf(to, sizeof to, FLASH "/%s/%.250s", OURS[i], e->d_name);
            snprintf(temp, sizeof temp, "%s.foilnew", to);
            if (e->d_name[0] == '.' || stat(from, &st) != 0 || !S_ISREG(st.st_mode)) continue;
            if (stat(to, &own) == 0) {
                if (own.st_mtime >= st.st_mtime) continue;
                snprintf(aside, sizeof aside, CARD_HOME "/before/%.250s", e->d_name);
                if (!copy_file(to, aside)) {
                    all = false;
                    continue;
                }
            } else if (errno != ENOENT) {
                all = false;
                continue;
            }
            esp_vfs_fat_info(FLASH, &total, &left);
            if (left > (uint64_t) st.st_size + ROOM_LEFT / 6 && copy_file(from, temp) && foil_replace_file(temp, to)) continue;
            ESP_LOGW(TAG, "a save stays on the card");
            all = false;
        }
        if (d) closedir(d);
    }
    if (all) remove(SHARED);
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

void store_start(void)
{
    guarded_mount(FLASH, &wear);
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
    if (on_card) {
        uint64_t total, left;
        take_from_card();
        esp_vfs_fat_info(CARD, &total, &left); /* counted once here, and known from then on */
    }
}

static bool is_lost; /* it was taken out after the start */

port_card_t port_card(void)
{
#if CONFIG_FOIL_SD_CARD
    return is_lost ? PORT_CARD_NONE : found;
#else
    return PORT_CARD_NO_SLOT;
#endif
}
const char *port_card_dir(void) { return on_card && !is_lost ? CARD_HOME : NULL; }
void port_card_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    if (port_card_dir()) esp_vfs_fat_info(CARD, total, free_bytes);
}

/* Whether a card answers. It is only spoken to: when it is set up a second time the first bytes read from it fail, and that
 * stops the controller for the radio's chip as well. Cards of the first kind know nothing of the second question. */
static bool answers(void)
{
    sdmmc_command_t idle = {.opcode = 0, .flags = SCF_CMD_BC | SCF_RSP_R0, .timeout_ms = 100};
    sdmmc_command_t kind = {.opcode = 8, .arg = 0x1aa, .flags = SCF_CMD_BCR | SCF_RSP_R7, .timeout_ms = 100};
    sdmmc_command_t next = {.opcode = 55, .flags = SCF_CMD_AC | SCF_RSP_R1, .timeout_ms = 100};
    if (sdmmc_host_set_card_clk(SDMMC_HOST_SLOT_0, SDMMC_FREQ_PROBING) != ESP_OK) return false;
    if (sdmmc_host_do_transaction(SDMMC_HOST_SLOT_0, &idle) != ESP_OK) return false;
    vTaskDelay(pdMS_TO_TICKS(20));
    if (sdmmc_host_do_transaction(SDMMC_HOST_SLOT_0, &kind) == ESP_OK && kind.error == ESP_OK && (kind.response[0] & 0xff) == 0xaa) return true;
    return sdmmc_host_do_transaction(SDMMC_HOST_SLOT_0, &next) == ESP_OK && next.error == ESP_OK;
}

/* A card can be taken in at the start alone, so one that answers is taken in by starting anew. */
void port_card_look(void)
{
    if (port_card_dir() || !power) return;
    if (answers()) esp_restart();
    if (!is_lost) found = PORT_CARD_NONE;
}

#if CONFIG_FOIL_SD_CARD
bool port_card_formats(void) { return true; }
void port_card_format(void)
{
    esp_vfs_fat_mount_config_t with = {.max_files = 8, .allocation_unit_size = UNIT};
    nvs_handle_t h;
    if (card && !is_lost) {
        if (esp_vfs_fat_sdcard_format_cfg(CARD, card, &with) == ESP_OK) esp_restart();
    } else if (nvs_open("card", NVS_READWRITE, &h) == ESP_OK) {
        const bool kept = nvs_set_u8(h, "empty", 1) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
        if (kept) esp_restart();
    }
    ESP_LOGE(TAG, "the card was not formatted");
}
#endif

const char *port_home_dir(void) { return FLASH; }
const char *port_data_dir(void) { return FLASH; }
const char *port_bulk_dir(void) { return port_card_dir() ? CARD_HOME : FLASH; }

void port_storage_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    esp_vfs_fat_info(FLASH, total, free_bytes);
}

/* A card that is gone is not unmounted: another thread may be in the middle of a file on it, and all it gets is
 * an error. When a card is in again the device starts anew, for the one that comes may be another, or have
 * been written to elsewhere; not while something is under way, which `is_idle` tells. */
void store_card_tick(bool is_idle)
{
    static int64_t asked_at;
    static int silent;
    const int64_t now = esp_timer_get_time();
    if (!on_card || now - asked_at < ASK_EVERY_US) return;
    asked_at = now;
    if (is_lost) {
        if (is_idle && answers()) esp_restart();
        return;
    }
    silent = sdmmc_get_status(card) == ESP_OK ? 0 : silent + 1;
    if (silent < 2) return;
    is_lost = true;
    puts("CARD gone");
}
