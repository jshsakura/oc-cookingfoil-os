/*
 * The SD card of the 1.75, on one data line. Nothing here ever formats: a card that cannot
 * be read may still hold someone's files. The 1.75C has no slot, and uses these pins for resets.
 */
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "board.h"
#include "driver/sdmmc_host.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "port.h"
#include "sdmmc_cmd.h"

#define MOUNT "/sd"
#define HOME MOUNT "/cookingfoil"
#define PIN_CMD 1
#define PIN_CLK 2
#define PIN_D0 3
#define ASK_EVERY_US 5000000

static _Atomic port_card_t state = PORT_CARD_NO_SLOT;
static sdmmc_card_t *card;
static esp_err_t last_error;

static esp_err_t take_in(int khz)
{
    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.max_freq_khz = khz;
    /* Files are read into the far memory, which the controller cannot reach: through this many sectors at a time. */
    host.unaligned_multi_block_rw_max_chunk_size = 16;
    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = PIN_CLK, slot.cmd = PIN_CMD, slot.d0 = PIN_D0;
    slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
    slot.width = 1;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 5};
    const esp_err_t err = esp_vfs_fat_sdmmc_mount(MOUNT, &host, &slot, &mount, &card);
    if (err != ESP_OK) card = NULL;
    return err;
}

/* The controller checks what it gets, so a contact that cannot keep up says so here. */
static bool reads_well(void)
{
    enum { AT_ONCE = 16, TIMES = 32 };
    void *piece = heap_caps_malloc(AT_ONCE * 512, MALLOC_CAP_SPIRAM);
    bool good = piece != NULL;
    for (int i = 0; good && i < TIMES; i++) good = sdmmc_read_sectors(card, piece, i * AT_ONCE, AT_ONCE) == ESP_OK;
    free(piece);
    return good;
}

static void look(void *unused)
{
    (void) unused;
    if (card) esp_vfs_fat_sdcard_unmount(MOUNT, card);
    card = NULL;
    /* Slower the second and the third time, for a card or a contact that does not keep up. */
    esp_err_t err = take_in(SDMMC_FREQ_HIGHSPEED);
    if (err == ESP_OK && !reads_well()) {
        esp_vfs_fat_sdcard_unmount(MOUNT, card);
        card = NULL;
        err = ESP_ERR_TIMEOUT;
    }
    if (err != ESP_OK && err != ESP_FAIL) err = take_in(SDMMC_FREQ_DEFAULT);
    if (err != ESP_OK && err != ESP_FAIL) err = take_in(5000);
    last_error = err;
    if (err == ESP_OK) {
        uint64_t total, free_bytes;
        mkdir(HOME, 0775);
        mkdir(HOME "/games", 0775);
        mkdir(HOME "/music", 0775);
        esp_vfs_fat_info(MOUNT, &total, &free_bytes); /* counted once here, and known from then on */
    }
    /* The card answered but holds no file system this system knows: that alone is ESP_FAIL. */
    atomic_store(&state, err == ESP_OK ? PORT_CARD_IN : err == ESP_FAIL ? PORT_CARD_UNREADABLE : PORT_CARD_NONE);
    board_card_print();
    vTaskDelete(NULL);
}

void port_card_look(void)
{
    const port_card_t now = atomic_load(&state);
    if (now == PORT_CARD_NO_SLOT || now == PORT_CARD_LOOKING) return;
    atomic_store(&state, PORT_CARD_LOOKING);
    if (xTaskCreatePinnedToCore(look, "card", 5120, NULL, 3, NULL, 0) != pdPASS) atomic_store(&state, PORT_CARD_NONE);
}

void board_card_start(void)
{
    atomic_store(&state, PORT_CARD_NONE);
    port_card_look();
}

void board_card_tick(void)
{
    static int64_t asked_at;
    static int silent;
    const int64_t now = esp_timer_get_time();
    if (atomic_load(&state) != PORT_CARD_IN || now - asked_at < ASK_EVERY_US) return;
    asked_at = now;
    silent = sdmmc_get_status(card) == ESP_OK ? 0 : silent + 1;
    if (silent < 2) return;
    silent = 0;
    /* It stays mounted until the next look: someone may still hold a file open. */
    atomic_store(&state, PORT_CARD_NONE);
    puts("CARD gone");
}

void board_card_print(void)
{
    static const char *const names[] = {"no slot", "none", "looking", "unreadable", "in"};
    uint64_t total = 0, free_bytes = 0;
    port_card_usage(&total, &free_bytes);
    printf("CARD %s err=%x khz=%d total_mb=%u free_mb=%u\n", names[atomic_load(&state)], (unsigned) last_error, card ? card->real_freq_khz : 0,
           (unsigned) (total >> 20), (unsigned) (free_bytes >> 20));
}

unsigned port_card_error(void) { return (unsigned) last_error; }
port_card_t port_card(void) { return atomic_load(&state); }
const char *port_card_dir(void) { return atomic_load(&state) == PORT_CARD_IN ? HOME : NULL; }

void port_card_usage(uint64_t *total, uint64_t *free_bytes)
{
    *total = *free_bytes = 0;
    if (atomic_load(&state) == PORT_CARD_IN) esp_vfs_fat_info(MOUNT, total, free_bytes);
}
