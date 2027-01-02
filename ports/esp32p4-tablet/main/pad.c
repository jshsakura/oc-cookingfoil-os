/*
 * Game pads over Bluetooth Low Energy (core/port_pad.h). The air is the radio chip's and is shared with Wi-Fi; the part
 * that thinks is NimBLE, here, over the same wires. The radio chip has no classic Bluetooth, so pads that know only that
 * (PlayStation, Switch) are never heard.
 *
 * One task does everything that waits. The interface leaves it wishes and reads what came of them.
 *
 * The reports are asked for here and not by esp_hid: that one reads what the keys mean while the two are still pairing,
 * and a pad such as Xbox Wireless tells that only to who has paired. Nor does it hear a pad that names no protocol.
 */
#include <stdatomic.h>
#include "usb_pad.h"
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "esp_hosted.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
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
#include "q36_k.h"
#include "pad_profiles.h"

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
static foil_pad_key_t given[FOIL_PAD_KEYS]; /* by the owner, to the keys of the pad that is known; with words_lock */
static int givens;
static atomic_bool was_given;
static portMUX_TYPE words_lock = portMUX_INITIALIZER_UNLOCKED;

void ble_store_config_init(void);

/* ------------------------------------------------------------------ what the interface asks */

port_pad_state_t port_pad_state(void) { return (port_pad_state_t) atomic_load(&state); }
const char *port_pad_name(void) { return mine.name; }
int port_pad_battery(void) { return atomic_load(&battery); }
uint32_t port_pad_held(void)
{
    return profiles_apply(PP_BLE, atomic_load(&held)) | profiles_apply(PP_USB, usb_pad_held());
}
uint32_t port_pad_says(uint16_t *code)
{
    portENTER_CRITICAL(&words_lock);
    *code = words.said;
    const uint32_t n = words.says;
    portEXIT_CRITICAL(&words_lock);
    return n;
}
/* With the lock held. */
static void hand_over(void)
{
    memcpy(words.key, given, sizeof words.key);
    words.keys = givens;
}
void port_pad_assign(uint16_t code, uint32_t held_down)
{
    portENTER_CRITICAL(&words_lock);
    foil_pad_assign(given, &givens, code, held_down);
    hand_over();
    portEXIT_CRITICAL(&words_lock);
    atomic_store(&was_given, true);
}
uint16_t port_pad_assigned(uint32_t held_down)
{
    portENTER_CRITICAL(&words_lock);
    const uint16_t code = foil_pad_assigned(given, givens, held_down);
    portEXIT_CRITICAL(&words_lock);
    return code;
}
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
/* What the owner made of its keys, beside it. */
static void keep_given(void)
{
    static foil_pad_key_t now[FOIL_PAD_KEYS];
    nvs_handle_t h;
    portENTER_CRITICAL(&words_lock);
    const int n = givens;
    memcpy(now, given, sizeof now);
    portEXIT_CRITICAL(&words_lock);
    if (nvs_open("pad", NVS_READWRITE, &h) != ESP_OK) return;
    if (n) nvs_set_blob(h, "keys", now, (size_t) n * sizeof *now);
    else nvs_erase_key(h, "keys");
    nvs_commit(h);
    nvs_close(h);
}
static void recall_given(void)
{
    static foil_pad_key_t then[FOIL_PAD_KEYS];
    size_t size = sizeof then;
    nvs_handle_t h;
    if (nvs_open("pad", NVS_READONLY, &h) != ESP_OK) return;
    const bool good = nvs_get_blob(h, "keys", then, &size) == ESP_OK && size % sizeof *then == 0;
    nvs_close(h);
    if (!good) return;
    portENTER_CRITICAL(&words_lock);
    memcpy(given, then, size);
    givens = (int) (size / sizeof *then);
    portEXIT_CRITICAL(&words_lock);
}
static void forget_given(void)
{
    portENTER_CRITICAL(&words_lock);
    givens = 0;
    portEXIT_CRITICAL(&words_lock);
    keep_given();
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
    /* Some fill up what they say with zeros (ShanWan Q36 Pro), and that alone would keep them off the list. */
    const size_t said = foil_pad_air(d->data, d->length_data);
    if (!said || ble_hs_adv_parse_fields(&f, d->data, (uint8_t) said)) return 0;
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

/* ------------------------------------------------------------------ the pad itself */

enum { PARTS = 4, CHARS = 32, DESCS = 8, REPORTS = 16, MAP = 1024, SAYS = 64 };
enum { REPORT = 0x2a4d, REPORT_MAP = 0x2a4b, PROTOCOL = 0x2a4e, BATTERY = 0x180f, LEVEL = 0x2a19, SUBSCRIBE = 0x2902, REFERENCE = 0x2908 };

/* Written by the task between two waits, or by NimBLE while the task waits. */
static struct {
    SemaphoreHandle_t done;
    volatile int status;
    volatile uint16_t conn; /* BLE_HS_CONN_HANDLE_NONE without one */
    volatile bool is_up;    /* all is known, and what it says is heard */
    int parts, chars, descs, reports, size;
    struct { uint16_t from, to; } part[PARTS];
    struct { uint16_t at, value, kind; uint8_t can; } one[CHARS];
    struct { uint16_t at, kind; } desc[DESCS];
    struct { uint16_t at; uint8_t map, id; } report[REPORTS];
    uint16_t level;
    uint8_t text[MAP];
} pad = {.conn = BLE_HS_CONN_HANDLE_NONE};

/* What is waited for. A pad that comes back begins to encrypt by itself, and that must not pass for an answer to a question. */
enum { ANSWER, LINK, KEY };
static atomic_int awaited;
static void done(int what, int status)
{
    if (what != atomic_load(&awaited)) return;
    pad.status = status;
    xSemaphoreGive(pad.done);
}
/* What was begun comes to its end, or does not. */
static int wait(int begun, int ms)
{
    if (begun) return begun;
    return xSemaphoreTake(pad.done, pdMS_TO_TICKS(ms)) ? pad.status : BLE_HS_ETIMEOUT;
}

static void hear(uint16_t at, const struct os_mbuf *om)
{
    uint8_t says[SAYS];
    uint16_t n = 0;
    if (ble_hs_mbuf_to_flat(om, says, sizeof says, &n) && !n) return;
    if (at == pad.level) {
        if (n && says[0] <= 100) atomic_store(&battery, says[0]);
        return;
    }
    for (int i = 0; i < pad.reports; i++) {
        if (pad.report[i].at != at) continue;
        portENTER_CRITICAL(&words_lock);
        words.deadzone = profiles_deadzone(PP_BLE);
        const uint32_t now = foil_pad_hear(&words, pad.report[i].map, pad.report[i].id, says, n);
        profiles_input(PP_BLE, foil_pad_sources(&words));
        portEXIT_CRITICAL(&words_lock);
        atomic_store(&held, now);
        return;
    }
}

/* On NimBLE's own task. */
static int on_link(struct ble_gap_event *e, void *unused)
{
    (void) unused;
    switch (e->type) {
    case BLE_GAP_EVENT_CONNECT:
        if (!e->connect.status) pad.conn = e->connect.conn_handle;
        done(LINK, e->connect.status);
        break;
    case BLE_GAP_EVENT_DISCONNECT:
        printf("PAD left: 0x%x\n", e->disconnect.reason);
        pad.conn = BLE_HS_CONN_HANDLE_NONE;
        atomic_store(&held, 0);
        profiles_disconnect(PP_BLE);
        if (pad.is_up) atomic_store(&is_gone, true);
        pad.is_up = false;
        done(atomic_load(&awaited), BLE_HS_ENOTCONN);
        break;
    case BLE_GAP_EVENT_ENC_CHANGE: done(KEY, e->enc_change.status); break;
    case BLE_GAP_EVENT_NOTIFY_RX: hear(e->notify_rx.attr_handle, e->notify_rx.om); break;
    case BLE_GAP_EVENT_REPEAT_PAIRING: {
        /* It has forgotten us: so do we. */
        struct ble_gap_conn_desc link;
        if (!ble_gap_conn_find(e->repeat_pairing.conn_handle, &link)) ble_store_util_delete_peer(&link.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    }
    default: break;
    }
    return 0;
}
static int on_mtu(uint16_t conn, const struct ble_gatt_error *e, uint16_t mtu, void *unused)
{
    (void) conn, (void) mtu, (void) unused;
    done(ANSWER, e->status);
    return 0;
}
static int ended(int status) { return done(ANSWER, status == BLE_HS_EDONE ? 0 : status), 0; }
static int on_part(uint16_t conn, const struct ble_gatt_error *e, const struct ble_gatt_svc *svc, void *unused)
{
    (void) conn, (void) unused;
    if (e->status) return ended(e->status);
    if (pad.parts < PARTS) pad.part[pad.parts].from = svc->start_handle, pad.part[pad.parts++].to = svc->end_handle;
    return 0;
}
static int on_char(uint16_t conn, const struct ble_gatt_error *e, const struct ble_gatt_chr *c, void *unused)
{
    (void) conn, (void) unused;
    if (e->status) return ended(e->status);
    if (pad.chars < CHARS) {
        pad.one[pad.chars].at = c->def_handle, pad.one[pad.chars].value = c->val_handle;
        pad.one[pad.chars].kind = ble_uuid_u16(&c->uuid.u), pad.one[pad.chars++].can = c->properties;
    }
    return 0;
}
static int on_desc(uint16_t conn, const struct ble_gatt_error *e, uint16_t value, const struct ble_gatt_dsc *d, void *unused)
{
    (void) conn, (void) value, (void) unused;
    if (e->status) return ended(e->status);
    if (pad.descs < DESCS) pad.desc[pad.descs].at = d->handle, pad.desc[pad.descs++].kind = ble_uuid_u16(&d->uuid.u);
    return 0;
}
static int on_text(uint16_t conn, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *is_long)
{
    (void) conn;
    if (e->status) return ended(e->status);
    uint16_t n = 0;
    if (pad.size < MAP) ble_hs_mbuf_to_flat(a->om, pad.text + pad.size, (uint16_t) (MAP - pad.size), &n);
    pad.size += n;
    return is_long ? 0 : ended(0);
}
static int on_told(uint16_t conn, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *unused)
{
    (void) conn, (void) a, (void) unused;
    return ended(e->status);
}

/* Both agree on a key. A pad that cannot do that says what it has to say all the same. */
static int secure(void)
{
    struct ble_gap_conn_desc link;
    for (int tries = 0; tries < 2; tries++) {
        if (ble_gap_conn_find(pad.conn, &link)) return BLE_HS_ENOTCONN;
        if (link.sec_state.encrypted) return 0;
        xSemaphoreTake(pad.done, 0);
        atomic_store(&awaited, KEY);
        const int begun = ble_gap_security_initiate(pad.conn);
        int status = wait(begun == BLE_HS_EALREADY ? 0 : begun, 15000);
        atomic_store(&awaited, ANSWER);
        if (status && !ble_gap_conn_find(pad.conn, &link) && link.sec_state.encrypted) status = 0; /* it was quicker */
        printf("PAD pair: 0x%x sc=%d\n", status, ble_hs_cfg.sm_sc);
        if (!status || pad.conn == BLE_HS_CONN_HANDLE_NONE) return status;
        ble_hs_cfg.sm_sc = 1; /* unless it takes nothing but the newer one */
        /* The key of one side is gone. */
        ble_store_util_delete_peer(&link.peer_id_addr);
    }
    return BLE_HS_EAUTHEN;
}
/* `at` into pad.text; asked again once it is paired, if that is what it takes. */
static bool read_text(uint16_t at, bool is_long)
{
    for (int tries = 0; tries < 2; tries++) {
        pad.size = 0;
        const int status = wait(is_long ? ble_gattc_read_long(pad.conn, at, 0, on_text, &pad) : ble_gattc_read(pad.conn, at, on_text, NULL), 6000);
        if (!status) return pad.size > 0;
        printf("PAD read %u: 0x%x\n", at, status);
        if (status != BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_AUTHEN) && status != BLE_HS_ATT_ERR(BLE_ATT_ERR_INSUFFICIENT_ENC)) break;
        if (secure()) break;
    }
    return false;
}
static bool subscribe(uint16_t at)
{
    static const uint8_t ON[2] = {1, 0};
    const int status = wait(ble_gattc_write_flat(pad.conn, at, ON, sizeof ON, on_told, NULL), 6000);
    if (status) printf("PAD subscribe %u: 0x%x\n", at, status);
    return !status;
}
static bool find_parts(uint16_t kind)
{
    const ble_uuid16_t uuid = BLE_UUID16_INIT(kind);
    pad.parts = 0;
    return !wait(ble_gattc_disc_svc_by_uuid(pad.conn, &uuid.u, on_part, NULL), 8000) && pad.parts;
}
static bool find_chars(int part)
{
    pad.chars = 0;
    return !wait(ble_gattc_disc_all_chrs(pad.conn, pad.part[part].from, pad.part[part].to, on_char, NULL), 8000);
}
/* Those between a value and what comes after it. */
static void find_descs(int part, int i)
{
    const uint16_t last = i + 1 < pad.chars ? pad.one[i + 1].at - 1 : pad.part[part].to;
    pad.descs = 0;
    if (last > pad.one[i].value) wait(ble_gattc_disc_all_dscs(pad.conn, pad.one[i].value, last, on_desc, NULL), 8000);
}

static bool learn(const char *name)
{
    static foil_pad_t learned;
    foil_pad_forget(&learned);
    pad.reports = 0, pad.level = 0;
    if (!find_parts(HID_SERVICE)) return printf("PAD no reports in it\n"), false;
    for (int part = 0; part < pad.parts; part++) {
        if (!find_chars(part)) continue;
        for (int i = 0; i < pad.chars; i++) {
            if (pad.one[i].kind == REPORT_MAP && read_text(pad.one[i].value, true)) foil_pad_learn(&learned, (uint8_t) part, pad.text, (size_t) pad.size);
            /* Some wake up speaking the short language of keyboards. */
            if (pad.one[i].kind == PROTOCOL) ble_gattc_write_no_rsp_flat(pad.conn, pad.one[i].value, (const uint8_t[]){1}, 1);
        }
        for (int i = 0; i < pad.chars && pad.reports < REPORTS; i++) {
            if (pad.one[i].kind != REPORT || !(pad.one[i].can & BLE_GATT_CHR_PROP_NOTIFY)) continue;
            find_descs(part, i);
            uint16_t bell = 0;
            uint8_t id = 0;
            for (int d = 0; d < pad.descs; d++) {
                if (pad.desc[d].kind == SUBSCRIBE) bell = pad.desc[d].at;
                if (pad.desc[d].kind == REFERENCE && read_text(pad.desc[d].at, false)) id = pad.text[0];
            }
            pad.report[pad.reports].at = pad.one[i].value, pad.report[pad.reports].map = (uint8_t) part, pad.report[pad.reports].id = id;
            pad.reports++;
            if (bell) subscribe(bell);
        }
    }
    for (int i = 0; i < pad.reports; i++) {
        if (q36_add_x(&learned, name, pad.report[i].map, pad.report[i].id)) {
            puts("PAD KM X enabled");
            break;
        }
    }
    portENTER_CRITICAL(&words_lock);
    words = learned;
    hand_over();
    portEXIT_CRITICAL(&words_lock);
    printf("PAD reports=%d keys=%d buttons=%d\n", pad.reports, learned.count, learned.buttons);
    if (!learned.count || !pad.reports) return false;
    /* How full it is, where it tells. */
    if (find_parts(BATTERY) && find_chars(0)) {
        for (int i = 0; i < pad.chars; i++) {
            if (pad.one[i].kind != LEVEL) continue;
            pad.level = pad.one[i].value;
            if (read_text(pad.level, false) && pad.text[0] <= 100) atomic_store(&battery, pad.text[0]);
            find_descs(0, i);
            for (int d = 0; d < pad.descs; d++) if (pad.desc[d].kind == SUBSCRIBE) subscribe(pad.desc[d].at);
        }
    }
    return pad.conn != BLE_HS_CONN_HANDLE_NONE;
}

static void leave(void)
{
    profiles_disconnect(PP_BLE);
    pad.is_up = false;
    if (pad.conn != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_terminate(pad.conn, BLE_ERR_REM_USER_CONN_TERM);
        for (int i = 0; i < 20 && pad.conn != BLE_HS_CONN_HANDLE_NONE; i++) vTaskDelay(pdMS_TO_TICKS(100));
    }
    atomic_store(&held, 0);
    atomic_store(&is_gone, false);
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
    if (!pad.done) pad.done = xSemaphoreCreateBinary();
    if (!pad.done) return false;
    /* A pad has nothing to show a number on or to type one with. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_mitm = 0, ble_hs_cfg.sm_bonding = 1;
    /* The newer way to pair fails here on the check of its key ("DHKey check failed", 0x50b), with phones too. The older
       one is what pads such as Xbox Wireless are used to. */
    ble_hs_cfg.sm_sc = 0;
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
    leave();
    /* It answers fast while it is asked much. */
    const struct ble_gap_conn_params how = {.scan_itvl = 0x10, .scan_window = 0x10, .itvl_min = 12, .itvl_max = 24, .supervision_timeout = 400};
    uint8_t own;
    if (ble_hs_id_infer_auto(0, &own)) return false;
    xSemaphoreTake(pad.done, 0);
    atomic_store(&awaited, LINK);
    const int met_it = wait(ble_gap_connect(own, &who->addr, 12000, &how, on_link, NULL), 14000);
    atomic_store(&awaited, ANSWER);
    printf("PAD %s: 0x%x\n", who->name, met_it);
    if (met_it) {
        ble_gap_conn_cancel();
        return leave(), false;
    }
    wait(ble_gattc_exchange_mtu(pad.conn, on_mtu, NULL), 4000);
    /* First the key, then the questions. */
    ble_hs_cfg.sm_sc = 0;
    secure();
    ble_hs_cfg.sm_sc = 0;
    if (pad.conn == BLE_HS_CONN_HANDLE_NONE || !learn(who->name)) return leave(), false;
    /* What is pressed is to be heard within a picture of a game. */
    const struct ble_gap_upd_params quick = {.itvl_min = 6, .itvl_max = 12, .supervision_timeout = 300};
    ble_gap_update_params(pad.conn, &quick);
    struct ble_gap_conn_desc link;
    if (ble_gap_conn_find(pad.conn, &link)) return leave(), false;
    profiles_connect(PP_BLE, &link.peer_id_addr, sizeof link.peer_id_addr,
                     who->name, strlen(who->name), who->name, false);
    pad.is_up = true;
    if (pad.conn == BLE_HS_CONN_HANDLE_NONE) return leave(), false;
    return true;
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
            atomic_store(&state, PORT_PAD_WAITING);
            listen(false);
        }
        if (atomic_exchange(&was_given, false)) keep_given();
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
                forget_given();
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
                if (join(&who)) {
                    /* Another pad has other keys. */
                    static known_t before;
                    before = mine;
                    recall();
                    if (ble_addr_cmp(&mine.addr, &before.addr) || strcmp(mine.name, before.name)) forget_given();
                    mine = before;
                    portENTER_CRITICAL(&words_lock);
                    hand_over();
                    portEXIT_CRITICAL(&words_lock);
                    keep(), atomic_store(&state, PORT_PAD_ON);
                }
                else recall(), listen(false), atomic_store(&state, PORT_PAD_FAILED);
                continue;
            }
            if (atomic_load(&searching)) {
                begin_search();
                listen(true);
                since = esp_timer_get_time();
            } else if (!pad.is_up) {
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
        recall(), recall_given();
        atomic_store(&state, PORT_PAD_WAITING);
        xTaskCreatePinnedToCore(pad_task, "pad", 6144, NULL, 6, NULL, 0);
    }
    atomic_store(&on, go), atomic_store(&changed, true);
}

/* "pads": what the air says, for whoever has no pad at hand. */
void pad_tell(void)
{
    usb_pad_status(atomic_load(&held));
    printf("PADS state=%d known=%s battery=%d held=%05x near=%d", port_pad_state(), mine.name[0] ? mine.name : "-", port_pad_battery(), (unsigned) port_pad_held(), nears);
    for (int i = 0; port_pad_found(i); i++) printf(" [%s]", port_pad_found(i));
    putchar('\n');
}
