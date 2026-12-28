/*
 * The safe updater: it lives in ota_1 and writes the system in ota_0.
 *
 * The running system first puts two files in /storage/update: new.bin, fetched and checked, and
 * old.bin, a copy of itself. Then it writes config/update.conf and starts this. What
 * the "step" in there says:
 *
 *   install   write new.bin, say "trying" and start it
 *   trying    it was started and never said that it works: the boot loader came back here.
 *             Write old.bin, say "restored" and start that
 *
 * A cut in power while writing leaves the step as it was, so the next start does it again. No
 * network is needed for any of this. Without a step but with url=, as versions up to
 * 0.1.0-test4 leave it, the new system is fetched straight into ota_0. The tablet never had such a version
 * (ports/esp32p4-updater, FOIL_FILES_ONLY) and leaves the whole network out.
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_image_format.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sha256.h"
#ifndef FOIL_FILES_ONLY
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/event_groups.h"
#include "nvs_flash.h"
#endif

#define CHUNK_SIZE 4096

static void trim_crlf(char *s) { s[strcspn(s, "\r\n")] = 0; }

static bool read_kv(const char *path, const char *key, char *out, size_t out_size)
{
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[320];
    const size_t klen = strlen(key);
    bool found = false;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, key, klen) && line[klen] == '=') {
            trim_crlf(line + klen + 1);
            snprintf(out, out_size, "%s", line + klen + 1);
            found = true;
            break;
        }
    }
    fclose(f);
    return found;
}

static bool ota0_valid(const esp_partition_t *ota0)
{
    if (!ota0) return false;
    const esp_partition_pos_t pos = {.offset = ota0->address, .size = ota0->size};
    esp_image_metadata_t meta;
    return esp_image_verify(ESP_IMAGE_VERIFY, &pos, &meta) == ESP_OK;
}

static void boot_ota0(const esp_partition_t *ota0)
{
    if (ota0 && esp_ota_set_boot_partition(ota0) == ESP_OK) {
        printf("UPDATER booting main OS\n");
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }
}

static bool hex_equal(const uint8_t digest[32], const char *hex)
{
    if (strlen(hex) != 64) return false;
    for (int i = 0; i < 32; i++) {
        char pair[3];
        snprintf(pair, sizeof pair, "%02x", digest[i]);
        if (tolower((unsigned char) hex[i * 2]) != pair[0] || tolower((unsigned char) hex[i * 2 + 1]) != pair[1]) return false;
    }
    return true;
}

#ifndef FOIL_FILES_ONLY
#define WIFI_OK_BIT BIT0
#define WIFI_FAIL_BIT BIT1

static EventGroupHandle_t wifi_ev;
static int wifi_tries;

static void wifi_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void) arg;
    (void) data;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (++wifi_tries < 6) esp_wifi_connect();
        else xEventGroupSetBits(wifi_ev, WIFI_FAIL_BIT);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        xEventGroupSetBits(wifi_ev, WIFI_OK_BIT);
    }
}

static bool connect_wifi(const char *ssid, const char *pass)
{
    if (!ssid[0]) return false;
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg) != ESP_OK) return false;

    wifi_ev = xEventGroupCreate();
    wifi_tries = 0;
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_handler, NULL);

    wifi_config_t wcfg = {0};
    const size_t slen = strlen(ssid), plen = strlen(pass);
    memcpy(wcfg.sta.ssid, ssid, slen < sizeof wcfg.sta.ssid ? slen : sizeof wcfg.sta.ssid);
    memcpy(wcfg.sta.password, pass, plen < sizeof wcfg.sta.password ? plen : sizeof wcfg.sta.password);
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wcfg);
    esp_wifi_start();

    EventBits_t bits = xEventGroupWaitBits(wifi_ev, WIFI_OK_BIT | WIFI_FAIL_BIT, false, false, pdMS_TO_TICKS(20000));
    return (bits & WIFI_OK_BIT) != 0;
}

static bool flash_from_url(const esp_partition_t *ota0, const char *url, const char *token, const char *want_sha, bool *touched)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 20000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 4096,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (!client) return false;

    if (token[0]) {
        char auth[140];
        snprintf(auth, sizeof auth, "Bearer %s", token);
        esp_http_client_set_header(client, "Authorization", auth);
    }

    if (esp_http_client_open(client, 0) != ESP_OK) {
        esp_http_client_cleanup(client);
        return false;
    }

    const int64_t content_len = esp_http_client_fetch_headers(client);
    const int status = esp_http_client_get_status_code(client);
    if (status != 200 || (content_len > 0 && (uint64_t) content_len > ota0->size)) {
        printf("UPDATER http %d len %lld\n", status, (long long) content_len);
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return false;
    }

    static uint8_t buf[CHUNK_SIZE];
    int n = esp_http_client_read(client, (char *) buf, sizeof buf);
    if (n < 16 || buf[0] != 0xE9) {
        printf("UPDATER bad image header (%d bytes)\n", n);
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return false;
    }

    *touched = true;
    const size_t erase_size = content_len > 0 ? (((size_t) content_len + 4095) / 4096 * 4096) : ota0->size;
    printf("UPDATER erasing %u bytes\n", (unsigned) erase_size);
    if (esp_partition_erase_range(ota0, 0, erase_size) != ESP_OK) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return false;
    }

    foil_sha256_t sha;
    foil_sha256_begin(&sha);

    size_t offset = 0;
    bool ok = true;
    while (n > 0) {
        if (offset + (size_t) n > ota0->size) {
            ok = false;
            break;
        }
        if (esp_partition_write(ota0, offset, buf, (size_t) n) != ESP_OK) {
            ok = false;
            break;
        }
        foil_sha256_add(&sha, buf, (size_t) n);
        offset += (size_t) n;
        if ((offset & 0x3ffff) < CHUNK_SIZE) printf("UPDATER %u bytes\n", (unsigned) offset);
        n = esp_http_client_read(client, (char *) buf, sizeof buf);
    }
    if (n < 0) ok = false;
    if (content_len > 0 && (int64_t) offset != content_len) ok = false;

    uint8_t digest[32];
    foil_sha256_end(&sha, digest);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (ok && want_sha[0] && !hex_equal(digest, want_sha)) {
        printf("UPDATER sha256 mismatch\n");
        ok = false;
    }
    if (ok && !ota0_valid(ota0)) {
        printf("UPDATER image verify failed\n");
        ok = false;
    }
    printf("UPDATER %s (%u bytes)\n", ok ? "done" : "failed", (unsigned) offset);
    return ok;
}

#endif

#define CONF "/storage/config/update.conf"

static bool say_step(const char *step, const char *news, const char *olds)
{
    FILE *f = fopen(CONF ".new", "w");
    if (!f) return false;
    const bool wrote = fprintf(f, "step=%s\nnew=%s\nold=%s\n", step, news, olds) > 0;
    if (fclose(f) != 0 || !wrote) return false;
    remove(CONF);
    return rename(CONF ".new", CONF) == 0;
}

/* Whether the file is what it was when it was put there. */
static bool file_whole(const char *path, const char *want, size_t most)
{
    static uint8_t piece[CHUNK_SIZE];
    uint8_t digest[32];
    size_t size = 0;
    foil_sha256_t sha;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    foil_sha256_begin(&sha);
    for (size_t n; (n = fread(piece, 1, sizeof piece, f)) > 0; size += n) foil_sha256_add(&sha, piece, n);
    fclose(f);
    foil_sha256_end(&sha, digest);
    return size > 0 && size <= most && hex_equal(digest, want);
}

static bool flash_file(const esp_partition_t *ota0, const char *path)
{
    static uint8_t piece[CHUNK_SIZE], back[CHUNK_SIZE];
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    bool ok = true;
    size_t at = 0;
    for (size_t n; ok && (n = fread(piece, 1, sizeof piece, f)) > 0; at += CHUNK_SIZE) {
        /* Sixteen at once take little longer to erase than one. */
        ok = at + CHUNK_SIZE <= ota0->size && (at % (16 * CHUNK_SIZE) || esp_partition_erase_range(ota0, at, 16 * CHUNK_SIZE) == ESP_OK)
            && esp_partition_write(ota0, at, piece, n) == ESP_OK && esp_partition_read(ota0, at, back, n) == ESP_OK && !memcmp(piece, back, n);
    }
    ok = ok && !ferror(f) && ota0_valid(ota0);
    fclose(f);
    printf("UPDATER wrote %u bytes of %s: %s\n", (unsigned) at, path, ok ? "good" : "bad");
    return ok;
}

/* Writes one of the two files and starts it, trying a few times. Returns when it cannot. */
static void put_system(const esp_partition_t *ota0, const char *path, const char *sum, const char *step, const char *news, const char *olds)
{
    if (!file_whole(path, sum, ota0->size)) {
        printf("UPDATER %s is not whole\n", path);
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (flash_file(ota0, path) && say_step(step, news, olds)) boot_ota0(ota0);
    }
}

static void staged(const esp_partition_t *ota0, const char *step)
{
    char news[72] = {0}, olds[72] = {0};
    read_kv(CONF, "new", news, sizeof news);
    read_kv(CONF, "old", olds, sizeof olds);
    printf("UPDATER step %s\n", step);
    if (!strcmp(step, "install")) put_system(ota0, "/storage/update/new.bin", news, "trying", news, olds);
    /* Here again after "trying", or the new one could not be written. */
    if (!strcmp(step, "install") || !strcmp(step, "trying")) {
        if (!strcmp(step, "install") && !file_whole("/storage/update/new.bin", news, ota0->size) && ota0_valid(ota0)) {
            say_step("refused", news, olds); /* nothing was touched yet, or it was written whole */
            boot_ota0(ota0);
        }
        put_system(ota0, "/storage/update/old.bin", olds, "restored", news, olds);
    }
    /* Neither file will do. What is there is started if it is whole. */
    if (ota0_valid(ota0)) boot_ota0(ota0);
    printf("UPDATER no system to start: install over USB\n");
    while (true) vTaskDelay(pdMS_TO_TICKS(5000));
}

void app_main(void)
{
    const esp_partition_t *ota0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    /* Started on trial like any other: without this a second start in a row would go to ota_0, which may be half written. */
    esp_ota_mark_app_valid_cancel_rollback();
    wl_handle_t wear = WL_INVALID_HANDLE;
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 4, .allocation_unit_size = 4096};
    if (esp_vfs_fat_spiflash_mount_rw_wl("/storage", "storage", &mount, &wear) != ESP_OK) {
        printf("UPDATER storage mount failed\n");
        if (ota0_valid(ota0)) boot_ota0(ota0);
        while (true) vTaskDelay(pdMS_TO_TICKS(5000));
    }

    char step[16] = {0};
    if (read_kv(CONF, "step", step, sizeof step)) staged(ota0, step);

#ifdef FOIL_FILES_ONLY
    if (ota0_valid(ota0)) boot_ota0(ota0);
    printf("UPDATER nothing to do and no system to start: install over USB\n");
    while (true) vTaskDelay(pdMS_TO_TICKS(5000));
#else
    char url[256] = {0}, token[128] = {0}, want_sha[72] = {0}, ssid[36] = {0}, pass[68] = {0};
    if (!read_kv("/storage/config/update.conf", "url", url, sizeof url) || !url[0]) {
        if (ota0_valid(ota0)) boot_ota0(ota0);
        printf("UPDATER no pending update and no valid main OS\n");
        while (true) vTaskDelay(pdMS_TO_TICKS(5000));
    }
    read_kv("/storage/config/update.conf", "token", token, sizeof token);
    read_kv("/storage/config/update.conf", "sha256", want_sha, sizeof want_sha);
    read_kv("/storage/config/net.conf", "wifi", ssid, sizeof ssid);
    read_kv("/storage/config/net.conf", "password", pass, sizeof pass);

    bool touched = false;
    if (connect_wifi(ssid, pass) && flash_from_url(ota0, url, token, want_sha, &touched)) {
        remove("/storage/config/update.conf");
        boot_ota0(ota0);
    }

    if (!touched && ota0_valid(ota0)) {
        remove("/storage/config/update.conf");
        boot_ota0(ota0);
    }

    printf("UPDATER retrying in 10s\n");
    vTaskDelay(pdMS_TO_TICKS(10000));
    esp_restart();
#endif
}
