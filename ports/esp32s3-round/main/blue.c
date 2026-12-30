/*
 * Both boards' side of port_blue.h. The device is the accessory a phone finds, and at the
 * same time the one that reads: an iPhone that is paired keeps the time where any accessory can
 * ask for it (the Current Time Service). An iPhone lists the device in its own settings, and
 * comes back to it by itself, because the device says it is after the phone's notifications.
 */
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "port_blue.h"

#define TAG "blue"
#define TIME_SERVICE 0x1805
#define TIME_NOW 0x2A2B
#define TIME_ZONE 0x2A0F
#define ASK_AGAIN_US 2000000

void ble_store_config_init(void);
#if CONFIG_IDF_TARGET_ESP32P4
/* The tablet's radio is a chip of its own that also listens for game pads: pad.c wakes it, once, and it stays. */
bool pad_stack(void);
#define PHONE "phone" /* pads are bonded too, so the phone is written down by itself */
#endif

static bool on, pairing, staying;
static uint8_t address_type;
static atomic_int link_now = BLE_HS_CONN_HANDLE_NONE;
static atomic_bool asking, answered, here;
static int64_t ask_at;
static uint16_t now_at, zone_at, last_at;
static port_blue_time_t answer;

bool port_blue_has(void) { return true; }
bool port_blue_on(void) { return on; }
bool port_blue_shares(void)
{
#if CONFIG_IDF_TARGET_ESP32P4
    return true; /* both are the radio chip's, and it has the memory for them */
#else
    return false;
#endif
}

const char *port_blue_name(void)
{
    static char name[24];
    if (!name[0]) {
        uint8_t mac[6] = {0};
#if CONFIG_IDF_TARGET_ESP32P4
        esp_efuse_mac_get_default(mac);
#else
        esp_read_mac(mac, ESP_MAC_BT);
#endif
        snprintf(name, sizeof name, "CookingFoil-%02X%02X", mac[4], mac[5]);
    }
    return name;
}

static bool storage(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    return err == ESP_OK;
}

/* Where NimBLE keeps the phones it knows. */
#define BONDS "nimble_bond"

#if CONFIG_IDF_TARGET_ESP32P4
static bool phone_kept(ble_addr_t *who)
{
    nvs_handle_t h;
    size_t size = sizeof *who;
    if (!storage() || nvs_open(PHONE, NVS_READONLY, &h) != ESP_OK) return false;
    const bool has = nvs_get_blob(h, "who", who, &size) == ESP_OK && size == sizeof *who;
    nvs_close(h);
    return has;
}
static void phone_keep(const ble_addr_t *who)
{
    nvs_handle_t h;
    if (!storage() || nvs_open(PHONE, NVS_READWRITE, &h) != ESP_OK) return;
    if (who) nvs_set_blob(h, "who", who, sizeof *who);
    else nvs_erase_key(h, "who");
    nvs_commit(h);
    nvs_close(h);
}
static bool phone_is(const ble_addr_t *one)
{
    ble_addr_t who;
    return phone_kept(&who) && !ble_addr_cmp(&who, one);
}
bool port_blue_paired(void)
{
    ble_addr_t who;
    return phone_kept(&who);
}
void port_blue_forget(void)
{
    ble_addr_t who;
    if (!phone_kept(&who)) return;
    if (pad_stack()) ble_store_util_delete_peer(&who);
    phone_keep(NULL);
}
#else
bool port_blue_paired(void)
{
    if (!storage()) return false;
    nvs_iterator_t it = NULL;
    bool found = false;
    for (esp_err_t err = nvs_entry_find(NVS_DEFAULT_PART_NAME, BONDS, NVS_TYPE_ANY, &it); err == ESP_OK && it && !found; err = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        found = !strncmp(info.key, "peer_sec", 8);
    }
    nvs_release_iterator(it);
    return found;
}

void port_blue_forget(void)
{
    nvs_handle_t h;
    if (!storage() || nvs_open(BONDS, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_erase_all(h);
    nvs_commit(h);
    nvs_close(h);
}
#endif

/* ------------------------------------------------------------------ asking the time */

static void ask_ends(uint16_t conn, bool whole)
{
    (void) conn;
    if (whole) atomic_store(&answered, true);
    else ask_at = esp_timer_get_time() + ASK_AGAIN_US;
    atomic_store(&asking, false);
}

static size_t take(struct ble_gatt_attr *attr, uint8_t *out, size_t room)
{
    uint16_t size = 0;
    return attr && ble_hs_mbuf_to_flat(attr->om, out, room, &size) != BLE_HS_EUNKNOWN ? size : 0;
}

static int on_now(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void) arg;
    if (error->status == 0) answer.now_size = take(attr, answer.now, sizeof answer.now);
    else ESP_LOGW(TAG, "the phone did not tell the time: %d", error->status);
    ask_ends(conn, error->status == 0 && answer.now_size >= 7);
    return 0;
}

/* The zone comes first, so that the time is fresh when it is used. */
static int on_zone(uint16_t conn, const struct ble_gatt_error *error, struct ble_gatt_attr *attr, void *arg)
{
    (void) arg;
    answer.zone_size = error->status == 0 ? take(attr, answer.zone, sizeof answer.zone) : 0;
    if (ble_gattc_read(conn, now_at, on_now, NULL)) ask_ends(conn, false);
    return 0;
}

static int on_part(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_chr *chr, void *arg)
{
    (void) arg;
    if (error->status == 0) {
        const uint16_t id = ble_uuid_u16(&chr->uuid.u);
        if (id == TIME_NOW) now_at = chr->val_handle;
        if (id == TIME_ZONE) zone_at = chr->val_handle;
        return 0;
    }
    answer.zone_size = 0;
    if (error->status != BLE_HS_EDONE || !now_at ||
        ble_gattc_read(conn, zone_at ? zone_at : now_at, zone_at ? on_zone : on_now, NULL)) ask_ends(conn, false);
    return 0;
}

static int on_service(uint16_t conn, const struct ble_gatt_error *error, const struct ble_gatt_svc *svc, void *arg)
{
    (void) arg;
    if (error->status == 0) {
        now_at = svc->start_handle, last_at = svc->end_handle;
        return 0;
    }
    const uint16_t first = now_at;
    now_at = zone_at = 0;
    if (!first) ESP_LOGW(TAG, "the phone has no clock to ask: %d", error->status);
    if (error->status != BLE_HS_EDONE || !first || ble_gattc_disc_all_chrs(conn, first, last_at, on_part, NULL)) ask_ends(conn, false);
    return 0;
}

/* Called again and again while a phone is there: the keys are in place a moment after the link is. */
static void ask(void)
{
    const int conn = atomic_load(&link_now);
    struct ble_gap_conn_desc link;
    if (conn == BLE_HS_CONN_HANDLE_NONE || atomic_load(&asking) || esp_timer_get_time() < ask_at) return;
    if (ble_gap_conn_find((uint16_t) conn, &link) || !link.sec_state.encrypted || !link.sec_state.bonded) return;
    atomic_store(&asking, true);
    now_at = 0;
    if (ble_gattc_disc_svc_by_uuid((uint16_t) conn, BLE_UUID16_DECLARE(TIME_SERVICE), on_service, NULL)) ask_ends((uint16_t) conn, false);
}

bool port_blue_time(port_blue_time_t *out)
{
    if (!on) return false;
    if (atomic_exchange(&answered, false)) {
        *out = answer;
        return true;
    }
    ask();
    return false;
}

/* ------------------------------------------------------------------ being found */

static void show(void);

static int on_gap(struct ble_gap_event *event, void *arg)
{
    (void) arg;
    struct ble_gap_conn_desc link;
    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (event->connect.status) {
            show();
            break;
        }
        printf("BLUE a phone is here\n");
        ask_at = 0;
        atomic_store(&asking, false);
        atomic_store(&link_now, event->connect.conn_handle);
        ble_gap_security_initiate(event->connect.conn_handle);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("BLUE the phone left: %d\n", event->disconnect.reason);
        atomic_store(&link_now, BLE_HS_CONN_HANDLE_NONE);
        atomic_store(&asking, false);
        atomic_store(&here, false);
        show();
        break;
    case BLE_GAP_EVENT_ENC_CHANGE:
        printf("BLUE link locked: %d\n", event->enc_change.status);
        if (ble_gap_conn_find(event->enc_change.conn_handle, &link)) break;
#if CONFIG_IDF_TARGET_ESP32P4
        /* Open for good, the door is only for the one phone; a pairing that came through it is not kept. */
        if (!event->enc_change.status && !pairing && !phone_is(&link.peer_id_addr)) {
            ble_store_util_delete_peer(&link.peer_id_addr);
            ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
            break;
        }
#endif
        /* Pairing asks for no number, so a phone that is not known gets in only while its owner lets it. */
        if (event->enc_change.status || (!pairing && !link.sec_state.bonded)) ble_gap_terminate(event->enc_change.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
#if CONFIG_IDF_TARGET_ESP32P4
        else {
            if (pairing) phone_keep(&link.peer_id_addr);
            atomic_store(&here, true);
        }
#endif
        break;
    case BLE_GAP_EVENT_REPEAT_PAIRING:
        /* The phone forgot the device. It may start over, but again only while it is let in. */
        if (!pairing || ble_gap_conn_find(event->repeat_pairing.conn_handle, &link)) return BLE_GAP_REPEAT_PAIRING_IGNORE;
        ble_store_util_delete_peer(&link.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    case BLE_GAP_EVENT_ADV_COMPLETE: show(); break;
    default: break;
    }
    return 0;
}

static void show(void)
{
    /* Flags; after the notification service (7905F431-...); after the time service. */
    static const uint8_t WORDS[] = {2, 0x01, 0x06,
        17, 0x15, 0xD0, 0x00, 0x2D, 0x12, 0x1E, 0x4B, 0x0F, 0xA4, 0x99, 0x4E, 0xCE, 0xB5, 0x31, 0xF4, 0x05, 0x79,
        3, 0x14, 0x05, 0x18};
    if (!on || ble_gap_adv_active()) return;
    uint8_t name[31];
    const size_t n = strlen(port_blue_name());
    name[0] = (uint8_t) (n + 1), name[1] = 0x09;
    memcpy(name + 2, port_blue_name(), n);
    struct ble_gap_adv_params how = {.conn_mode = BLE_GAP_CONN_MODE_UND, .disc_mode = BLE_GAP_DISC_MODE_GEN,
                                     .itvl_min = BLE_GAP_ADV_ITVL_MS(30), .itvl_max = BLE_GAP_ADV_ITVL_MS(50)};
    uint8_t words[sizeof WORDS];
    memcpy(words, WORDS, sizeof words);
    if (staying) {
        /* Hours of it: seldom, and in no stranger's list. */
        how.disc_mode = BLE_GAP_DISC_MODE_NON;
        how.itvl_min = BLE_GAP_ADV_ITVL_MS(152), how.itvl_max = BLE_GAP_ADV_ITVL_MS(212);
        words[2] = 0x04;
    }
    int rc = ble_gap_adv_set_data(words, sizeof words);
    if (!rc) rc = ble_gap_adv_rsp_set_data(name, (int) n + 2);
    if (!rc) rc = ble_gap_adv_start(address_type, NULL, BLE_HS_FOREVER, &how, on_gap, NULL);
    printf("BLUE shown as %s: %d\n", port_blue_name(), rc);
}

static void on_sync(void)
{
    if (ble_hs_util_ensure_addr(0) || ble_hs_id_infer_auto(0, &address_type)) return;
    show();
}

#if !CONFIG_IDF_TARGET_ESP32P4
static void host(void *unused)
{
    (void) unused;
    nimble_port_run();
    nimble_port_freertos_deinit();
}
#endif

static void room(const char *when)
{
    printf("BLUE %s: %u bytes free inside, %u in one piece\n", when, (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

bool port_blue_begin(bool with_pairing)
{
    if (on) port_blue_end();
    staying = false;
    room("before");
    if (!storage()) return false;
#if CONFIG_IDF_TARGET_ESP32P4
    if (!pad_stack()) return false;
    pairing = with_pairing;
    atomic_store(&link_now, BLE_HS_CONN_HANDLE_NONE);
    atomic_store(&asking, false);
    atomic_store(&answered, false);
    ask_at = 0;
    on = true;
    on_sync();
    return true;
#else
    const esp_err_t err = nimble_port_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the radio did not start: %d", err);
        return false;
    }
    pairing = with_pairing;
    atomic_store(&link_now, BLE_HS_CONN_HANDLE_NONE);
    atomic_store(&asking, false);
    atomic_store(&answered, false);
    ask_at = 0;
    ble_hs_cfg.sync_cb = on_sync;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_NO_IO;
    ble_hs_cfg.sm_bonding = with_pairing;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_svc_gap_init();
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(port_blue_name());
    ble_store_config_init();
    on = true;
    nimble_port_freertos_init(host);
    room("on");
    return true;
#endif
}

bool port_blue_here(void) { return atomic_load(&here); }

void port_blue_stay(void)
{
    if (!on) return;
    pairing = false, staying = true;
    atomic_store(&answered, false);
    ble_gap_adv_stop();
    if (atomic_load(&link_now) == BLE_HS_CONN_HANDLE_NONE) show();
}

void port_blue_end(void)
{
    if (!on) return;
    on = false;
    ble_gap_adv_stop();
    const int conn = atomic_load(&link_now);
    if (conn != BLE_HS_CONN_HANDLE_NONE) {
        /* A phone that is told goodbye keeps the pairing in better order than one that is left. */
        ble_gap_terminate((uint16_t) conn, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 20 && atomic_load(&link_now) != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(25));
    }
#if !CONFIG_IDF_TARGET_ESP32P4
    if (nimble_port_stop() == 0) nimble_port_deinit();
    else ESP_LOGE(TAG, "the radio did not stop");
#endif
    room("off");
}
