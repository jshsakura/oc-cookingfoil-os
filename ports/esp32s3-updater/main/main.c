/*
 * CookingFoil OS safe updater (lives in ota_1, updates ota_0 over Wi-Fi).
 *
 * When the main OS starts an update, it writes /storage/config/update.conf with
 * url=, token= (optional), sha256= (optional), sets the boot partition to ota_1,
 * and reboots. This small image connects to Wi-Fi using /storage/config/net.conf,
 * streams the new firmware directly into ota_0 (preserving FOILTAIL assets behind
 * the ESP image), verifies SHA-256 and the ESP image header, removes update.conf,
 * switches boot back to ota_0, and restarts.
 *
 * If power fails mid-flash, otadata still points here so the board retries instead
 * of bricking. If no update is pending or Wi-Fi fails before ota_0 is touched, it
 * boots straight back into ota_0.
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_image_format.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_vfs_fat.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "sha256.h"

#define WIFI_OK_BIT BIT0
#define WIFI_FAIL_BIT BIT1
#define CHUNK_SIZE 4096

static EventGroupHandle_t wifi_ev;
static int wifi_tries;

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

void app_main(void)
{
    const esp_partition_t *ota0 = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, NULL);
    wl_handle_t wear = WL_INVALID_HANDLE;
    const esp_vfs_fat_mount_config_t mount = {.format_if_mount_failed = false, .max_files = 4, .allocation_unit_size = 4096};
    if (esp_vfs_fat_spiflash_mount_rw_wl("/storage", "storage", &mount, &wear) != ESP_OK) {
        printf("UPDATER storage mount failed\n");
        if (ota0_valid(ota0)) boot_ota0(ota0);
        while (true) vTaskDelay(pdMS_TO_TICKS(5000));
    }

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
}
