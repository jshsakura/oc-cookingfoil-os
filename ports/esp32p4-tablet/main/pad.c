/*
 * Game pads over Bluetooth Low Energy (core/port_pad.h). The air is the radio chip's and is shared with Wi-Fi; the part
 * that thinks is NimBLE, here, over the same wires. The radio chip has no classic Bluetooth, so pads that know only that
 * (PlayStation, Switch) are never heard.
 *
 * One task does everything that waits. The interface leaves it wishes and reads what came of them.
 */
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_hidh.h"
#include "esp_hosted.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_hs.h"
#include "host/ble_store.h"
#include "host/util/util.h"
#include <pthread.h>
#include "nimble/nimble_port.h"
#include "port_blue.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include "nimble/nimble_port_freertos.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "pad.h"
#include "port_net.h"
#include "port_pad.h"

static const char *TAG = "pad";
bool pad_stack(void);

enum { NEAR = 12, NAME = 40, SEARCH_MS = 60000, HID_SERVICE = 0x1812, HUMAN_INPUT = 15, MOUSE = 0x3c2, NAMELESS = 6 };

typedef struct {
    ble_addr_t addr;
    char name[NAME];
} known_t;

typedef struct {
    known_t is;
    bool plays, listed;
    int heard;
} near_t;

static atomic_int state = PORT_PAD_OFF, battery = -1, picked = -1;
static atomic_uint held;
static atomic_bool on, searching, forgetting, changed, is_gone, met;
static known_t mine;     /* written by the task alone; empty name for none */
static ble_addr_t heard; /* it was, just now */
static near_t near_by[NEAR];
static int nears;
static uint8_t order[NEAR]; /* those that are listed, as they were found */
static atomic_int listed;
static foil_pad_t words;
static portMUX_TYPE words_lock = portMUX_INITIALIZER_UNLOCKED;
static esp_hidh_dev_t *dev;

void ble_store_config_init(void);

/* ------------------------------------------------------------------ what the interface asks */

port_pad_state_t port_pad_state(void) { return (port_pad_state_t) atomic_load(&state); }
const char *port_pad_name(void) { return mine.name; }
int port_pad_battery(void) { return atomic_load(&battery); }
uint32_t port_pad_held(void) { return atomic_load(&held); }
const char *port_pad_found(int i) { return port_pad_state() == PORT_PAD_SEARCHING && i >= 0 && i < atomic_load(&listed) ? near_by[order[i]].is.name : NULL; }
void port_pad_pick(int i) { atomic_store(&picked, i), atomic_store(&changed, true); }
void port_pad_forget(void) { atomic_store(&forgetting, true), atomic_store(&changed, true); }
void port_pad_search(bool go)
{
    if (go) atomic_store(&on, true);
    atomic_store(&searching, go), atomic_store(&changed, true);
}
void port_touch_as(int x, int y, bool down) { board_fake_touch(x, y, down); }

/* ------------------------------------------------------------------ what is kept */

static void keep(void)
{
    nvs_handle_t h;
    if (nvs_open("pad", NVS_READWRITE, &h) != ESP_OK) return;
    if (mine.name[0]) nvs_set_blob(h, "mine", &mine, sizeof mine);
    else nvs_erase_key(h, "mine");
    nvs_commit(h);
    nvs_close(h);
}
static void recall(void)
{
    nvs_handle_t h;
    size_t size = sizeof mine;
    if (nvs_open("pad", NVS_READONLY, &h) != ESP_OK) return;
    if (nvs_get_blob(h, "mine", &mine, &size) != ESP_OK || size != sizeof mine) memset(&mine, 0, sizeof mine);
    mine.name[NAME - 1] = 0;
    nvs_close(h);
}

/* ------------------------------------------------------------------ what is heard */

/* Only letters that can be shown, and none cut in half. */
static void take_name(char *out, const uint8_t *in, int size)
{
    int n = 0;
    for (int i = 0; i < size && n < NAME - 1; i++) {
        if (in[i] >= ' ' && in[i] != 0x7f) out[n++] = (char) in[i];
    }
    if (n == NAME - 1 || n < size) {
        while (n && ((uint8_t) out[n - 1] & 0xc0) == 0x80) n--;
        if (n && ((uint8_t) out[n - 1] & 0x80)) n--;
    }
    out[n] = 0;
}

static void list(near_t *d)
{
    const int n = atomic_load(&listed);
    if (d->listed || n == NEAR) return;
    d->listed = true;
    order[n] = (uint8_t) (d - near_by);
    atomic_store(&listed, n + 1);
}

/* On NimBLE's own task. */
static int on_air(struct ble_gap_event *e, void *unused)
{
    (void) unused;
    if (e->type != BLE_GAP_EVENT_DISC) return 0;
    const struct ble_gap_disc_desc *d = &e->disc;
    if (mine.name[0] && !ble_addr_cmp(&d->addr, &mine.addr) && d->event_type != BLE_HCI_ADV_RPT_EVTYPE_NONCONN_IND) {
        heard = d->addr;
        atomic_store(&met, true);
    }
    if (atomic_load(&state) != PORT_PAD_SEARCHING) return 0;
    struct ble_hs_adv_fields f;
    if (ble_hs_adv_parse_fields(&f, d->data, d->length_data)) return 0;
    bool plays = f.appearance_is_present && f.appearance >> 6 == HUMAN_INPUT && f.appearance != MOUSE;
    for (int i = 0; i < f.num_uuids16; i++) plays |= ble_uuid_u16(&f.uuids16[i].u) == HID_SERVICE && !(f.appearance_is_present && f.appearance == MOUSE);
    int i = 0;
    while (i < nears && ble_addr_cmp(&near_by[i].is.addr, &d->addr)) i++;
    if (i == nears) {
        if (!plays || nears == NEAR) return 0;
        near_by[nears++] = (near_t){.is.addr = d->addr};
    }
    near_t *p = &near_by[i];
    p->plays |= plays;
    p->heard++;
    if (p->listed) return 0;
    if (f.name_len) take_name(p->is.name, f.name, f.name_len);
    else if (p->heard >= NAMELESS) snprintf(p->is.name, sizeof p->is.name, "%02X:%02X:%02X", d->addr.val[2], d->addr.val[1], d->addr.val[0]);
    if (p->is.name[0]) list(p);
    return 0;
}

static bool listen(bool all)
{
    /* Looking for its own it has a third of the air, and the network the rest. */
    const struct ble_gap_disc_params how = {.passive = !all, .itvl = BLE_GAP_SCAN_ITVL_MS(100), .window = BLE_GAP_SCAN_WIN_MS(all ? 60 : 30)};
    uint8_t own;
    if (ble_gap_disc_active()) ble_gap_disc_cancel();
    if (ble_hs_id_infer_auto(0, &own)) return false;
    const int err = ble_gap_disc(own, BLE_HS_FOREVER, &how, on_air, NULL);
    if (err) ESP_LOGE(TAG, "cannot listen: %d", err);
    return !err;
}

/* On the task of esp_hid. */
static void on_pad(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void) arg, (void) base;
    const esp_hidh_event_data_t *e = data;
    if (id == ESP_HIDH_INPUT_EVENT) {
        portENTER_CRITICAL(&words_lock);
        const uint32_t now = foil_pad_hear(&words, e->input.map_index, (uint8_t) e->input.report_id, e->input.data, e->input.length);
        portEXIT_CRITICAL(&words_lock);
        atomic_store(&held, now);
    } else if (id == ESP_HIDH_BATTERY_EVENT) {
        if (e->battery.level <= 100) atomic_store(&battery, e->battery.level);
    } else if (id == ESP_HIDH_CLOSE_EVENT) {
        atomic_store(&held, 0);
        atomic_store(&is_gone, true);
        esp_hidh_dev_free(e->close.dev);
    }
}

/* ------------------------------------------------------------------ the task */

static void host(void *unused)
{
    (void) unused;
    nimble_port_run();
    nimble_port_freertos_deinit();
}

/* Once, whoever comes first: the game pads, or the phone that is asked the time (blue.c). */
static bool start_once(void)
{
    static bool is_up;
    if (is_up) return true;
    nvs_flash_init(); /* the network may not have been on yet */
    /* What follows gives up on the whole device when the radio chip does not answer, so it is asked first. */
    if (esp_hosted_connect_to_slave() != ESP_OK || nimble_port_init() != ESP_OK) return false;
    const esp_hidh_config_t config = {.callback = on_pad, .event_stack_size = 4096};
    if (esp_hidh_init(&config) != ESP_OK) return false;
    /* A pad has nothing to show a number on or to type one with. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_mitm = 0;
    ble_hs_cfg.sm_our_key_dist = ble_hs_cfg.sm_their_key_dist = BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
    ble_svc_gap_init(); /* a phone lists the device by its name */
    ble_svc_gatt_init();
    ble_svc_gap_device_name_set(port_blue_name());
    nimble_port_freertos_init(host);
    for (int i = 0; i < 50 && !ble_hs_synced(); i++) vTaskDelay(pdMS_TO_TICKS(100));
    if (!ble_hs_synced()) return false;
    ble_hs_util_ensure_addr(0);
    return is_up = true;
}
bool pad_stack(void)
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&one);
    const bool is_up = start_once();
    pthread_mutex_unlock(&one);
    return is_up;
}

static bool join(const known_t *who)
{
    ble_gap_disc_cancel();
    atomic_store(&state, PORT_PAD_JOINING);
    atomic_store(&is_gone, false), atomic_store(&battery, -1), atomic_store(&held, 0);
    portENTER_CRITICAL(&words_lock);
    foil_pad_forget(&words);
    portEXIT_CRITICAL(&words_lock);
    uint8_t address[6];
    memcpy(address, who->addr.val, sizeof address);
    dev = esp_hidh_dev_open(address, ESP_HID_TRANSPORT_BLE, who->addr.type);
    if (!dev) return false;
    size_t maps = 0;
    esp_hid_raw_report_map_t *map = NULL;
    static foil_pad_t learned;
    foil_pad_forget(&learned);
    if (esp_hidh_dev_report_maps_get(dev, &maps, &map) == ESP_OK) {
        for (size_t i = 0; i < maps; i++) foil_pad_learn(&learned, (uint8_t) i, map[i].data, map[i].len);
    }
    printf("PAD %s maps=%u keys=%d buttons=%d\n", who->name, (unsigned) maps, learned.count, learned.buttons);
    if (!learned.count) {
        esp_hidh_dev_close(dev);
        dev = NULL;
        return false;
    }
    portENTER_CRITICAL(&words_lock);
    words = learned;
    portEXIT_CRITICAL(&words_lock);
    /* What is pressed is to be heard within a picture of a game. */
    struct ble_gap_conn_desc link;
    if (!ble_gap_conn_find_by_addr(&who->addr, &link)) {
        const struct ble_gap_upd_params quick = {.itvl_min = 6, .itvl_max = 12, .supervision_timeout = 300};
        ble_gap_update_params(link.conn_handle, &quick);
    }
    return true;
}

static void leave(void)
{
    if (dev) esp_hidh_dev_close(dev);
    dev = NULL;
    atomic_store(&held, 0);
    vTaskDelay(pdMS_TO_TICKS(300));
    atomic_store(&is_gone, false);
}

static void begin_search(void)
{
    atomic_store(&listed, 0);
    nears = 0;
    memset(near_by, 0, sizeof near_by);
    atomic_store(&state, PORT_PAD_SEARCHING);
}

static void pad_task(void *unused)
{
    (void) unused;
    int64_t since = 0;
    for (;; vTaskDelay(pdMS_TO_TICKS(50))) {
        if (atomic_load(&is_gone)) {
            atomic_store(&is_gone, false);
            dev = NULL;
            atomic_store(&state, PORT_PAD_WAITING);
            listen(false);
        }
        if (atomic_exchange(&changed, false)) {
            if (!atomic_load(&on)) {
                leave();
                if (ble_gap_disc_active()) ble_gap_disc_cancel();
                atomic_store(&searching, false);
                atomic_store(&state, PORT_PAD_OFF);
                continue;
            }
            /* The network goes first: both wake the radio chip, and it can do that for one at a time. */
            for (int i = 0; i < 100 && port_wifi_state() == PORT_WIFI_JOINING; i++) vTaskDelay(pdMS_TO_TICKS(100));
            if (!pad_stack()) {
                atomic_store(&state, PORT_PAD_BROKEN);
                atomic_store(&searching, false);
                continue;
            }
            if (atomic_exchange(&forgetting, false)) {
                leave();
                ble_store_util_delete_peer(&mine.addr);
                memset(&mine, 0, sizeof mine);
                keep();
                atomic_store(&state, PORT_PAD_WAITING);
            }
            const int which = atomic_exchange(&picked, -1);
            if (which >= 0 && which < atomic_load(&listed)) {
                atomic_store(&searching, false);
                static known_t who;
                who = near_by[order[which]].is;
                leave();
                /* It is asked to pair anew, so what was agreed on before is of no use to either. */
                ble_store_util_delete_peer(&who.addr);
                mine = who;
                if (join(&who)) keep(), atomic_store(&state, PORT_PAD_ON);
                else recall(), listen(false), atomic_store(&state, PORT_PAD_FAILED);
                continue;
            }
            if (atomic_load(&searching)) {
                begin_search();
                listen(true);
                since = esp_timer_get_time();
            } else if (!dev) {
                atomic_store(&state, PORT_PAD_WAITING);
                listen(false);
            } else {
                ble_gap_disc_cancel();
                atomic_store(&state, PORT_PAD_ON);
            }
        }
        if (atomic_load(&state) == PORT_PAD_SEARCHING && esp_timer_get_time() - since > SEARCH_MS * 1000LL) port_pad_search(false);
        if (atomic_exchange(&met, false) && atomic_load(&state) == PORT_PAD_WAITING) {
            static known_t who;
            who = mine;
            who.addr = heard;
            if (join(&who)) {
                atomic_store(&state, PORT_PAD_ON);
            } else {
                atomic_store(&state, PORT_PAD_WAITING);
                vTaskDelay(pdMS_TO_TICKS(1000));
                listen(false);
            }
        }
    }
}

void port_pad_power(bool go)
{
    static bool has_task;
    if (!has_task) {
        if (!go) return;
        has_task = true;
        nvs_flash_init();
        recall();
        atomic_store(&state, PORT_PAD_WAITING);
        xTaskCreatePinnedToCore(pad_task, "pad", 5120, NULL, 6, NULL, 0);
    }
    atomic_store(&on, go), atomic_store(&changed, true);
}

/* "pads": what the air says, for whoever has no pad at hand. */
void pad_tell(void)
{
    printf("PADS state=%d known=%s battery=%d held=%05x near=%d", port_pad_state(), mine.name[0] ? mine.name : "-", port_pad_battery(), (unsigned) port_pad_held(), nears);
    for (int i = 0; port_pad_found(i); i++) printf(" [%s]", port_pad_found(i));
    putchar('\n');
}
