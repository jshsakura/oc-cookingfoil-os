/*
 * Where games, saves and posters are kept: on the SD card when one is in at the start, else
 * on the flash chip. The place is chosen once, because everything read so far came from it.
 *
 * Without CONFIG_FOIL_SD_CARD nothing here can change a card: every command that writes or
 * erases is refused before it reaches the wire.
 */
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "board.h"
#include "driver/sdmmc_host.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "port.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdkconfig.h"
#include "sdmmc_cmd.h"

#define TAG "store"
#define CARD "/sd"
#define CARD_HOME CARD "/cookingfoil"
#define FLASH "/storage"
#define SD_LDO 4
#define ASK_EVERY_US 1000000

static sdmmc_card_t *card;
static sd_pwr_ctrl_handle_t power;
static bool on_card;
static wl_handle_t wear = WL_INVALID_HANDLE;

/* The radio's chip hangs on the other slot of the same controller, and whichever of the two
 * comes first has set the controller up. */
static esp_err_t controller_on(void)
{
    const esp_err_t err = sdmmc_host_init();
    return err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_FOUND ? ESP_OK : err;
}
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

bool store_card_mount(void)
{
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
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = 43, slot.cmd = 44, slot.d0 = 39, slot.d1 = 40, slot.d2 = 41, slot.d3 = 42;
    slot.width = 4;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    /* Never formats: a card that cannot be read holds someone's files all the same. */
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 8};
    const esp_err_t err = esp_vfs_fat_sdmmc_mount(CARD, &host, &slot, &mount, &card);
    if (err != ESP_OK) {
        card = NULL;
        ESP_LOGW(TAG, "no card taken in (%x)", err);
    }
    return card != NULL;
}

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

static void folders(const char *home)
{
    static const char *const names[] = {"", "/games", "/saves", "/config"};
    char path[64];
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        snprintf(path, sizeof path, "%s%s", home, names[i]);
        mkdir(path, 0775);
    }
}

void store_start(void)
{
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = true, .max_files = 6, .allocation_unit_size = 4096};
    ESP_ERROR_CHECK(esp_vfs_fat_spiflash_mount_rw_wl(FLASH, "storage", &mount, &wear));
#if CONFIG_FOIL_SD_CARD
    on_card = store_card_mount();
#endif
    folders(port_data_dir());
}

bool store_on_card(void) { return on_card; }
const char *port_data_dir(void) { return on_card ? CARD_HOME : FLASH; }

void port_storage_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    if (!on_card || card) esp_vfs_fat_info(on_card ? CARD : FLASH, total, free_bytes);
}

bool store_card_lost(void)
{
    static int64_t asked_at;
    static int silent;
    const int64_t now = esp_timer_get_time();
    if (!on_card || now - asked_at < ASK_EVERY_US) return false;
    asked_at = now;
    if (!card) {
        if (store_card_mount()) ESP_LOGW(TAG, "the card is back");
        return false;
    }
    silent = sdmmc_get_status(card) == ESP_OK ? 0 : silent + 1;
    if (silent < 2) return false;
    silent = 0;
    esp_vfs_fat_sdcard_unmount(CARD, card);
    card = NULL;
    return true;
}
