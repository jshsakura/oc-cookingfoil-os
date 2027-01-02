/*
 * The round board's side of port_net.h: the Wi-Fi station, the setup access point with its
 * one page and name server, and HTTP. Wi-Fi is not started until it is asked for, so a
 * device without a network keeps that memory for games.
 */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_pthread.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "nvs_flash.h"
#include "app.h"
#include "hello.h"
#include "hub.h"
#include "port.h"
#include "port_net.h"

#define TAG "net"
/* Not one of the private addresses a hotspot usually has: an Android phone whose test name leads to one of those
 * takes the network for one without internet and never opens the page (NetworkMonitor, PR_PRIVATE_IP_DNS). While a
 * phone is on this hotspot it reaches nothing else, so the address hides nobody. privacy-ok */
#define PAGE_BYTES 4, 3, 2, 1
#define PAGE_ADDRESS "4.3.2.1" /* privacy-ok */
#define JOIN_TRIES 4
#define SCAN_MAX 16
#define HEARD_MAX 40
#define FORM_MAX 1024
#define PIECE 4096
#define WAIT_MS 8000

/* With code and constants in PSRAM a flash write leaves the cache on, so stacks may live
   there too and the internal memory a game needs is left alone. */
#if CONFIG_SPIRAM_XIP_FROM_PSRAM
#define STACK_CAPS (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#define STACK_CAPS (MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
#endif

static atomic_int wifi_state = PORT_WIFI_OFF;
static atomic_bool joining;
static int tries;
static bool listened; /* the radio has just heard who is here */
/* Where each network was last heard. */
static struct {
    char name[33];
    uint8_t channel;
} places[FOIL_SPOTS];
static bool wifi_ready, wifi_running;
#ifndef FOIL_TABLET
static atomic_int awake; /* how many have asked the radio not to nap */
#endif
static httpd_handle_t server;
static atomic_bool dns_run;
static SemaphoreHandle_t form_lock;
static port_setup_form_t submitted;
static bool has_form;
static char known_hub[128], known_wifi[33];

bool port_net_spawn(void *(*run)(void *))
{
    if (!form_lock) form_lock = xSemaphoreCreateMutex(); /* the threads of a widget and of the hub come here */
    /* The caller's settings are for the game thread; they are put back afterwards. */
    esp_pthread_cfg_t before;
    if (esp_pthread_get_cfg(&before) != ESP_OK) before = esp_pthread_get_default_config();
    esp_pthread_cfg_t mine = esp_pthread_get_default_config();
    mine.stack_size = 12288;
    mine.stack_alloc_caps = STACK_CAPS;
    mine.prio = 3;
    /* Either core: the second is free unless a game runs. Unpacking a poster takes most of a
     * second, and the interface on the first must not wait for it (see UI_PRIORITY in main.c). */
    mine.pin_to_core = tskNO_AFFINITY;
    mine.thread_name = "net";
    esp_pthread_set_cfg(&mine);
    pthread_t thread;
    const bool made = pthread_create(&thread, NULL, run, NULL) == 0;
    if (made) pthread_detach(thread);
    esp_pthread_set_cfg(&before);
    return made;
}

/* ------------------------------------------------------------------ wifi */

static void on_clock(struct timeval *now)
{
    port_clock_set(now->tv_sec);
    printf("CLOCK set from the network\n");
}

static atomic_uint joins; /* goes up whenever the network goes: no line of it is any good then */

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void) arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) atomic_fetch_add(&joins, 1);
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && atomic_load(&joining)) {
        /* One that is not here is looked for only twice, and a password that is not taken is not better the third
         * time: there may be another network to try. */
        const uint8_t why = ((const wifi_event_sta_disconnected_t *) data)->reason;
        const bool vain = why == WIFI_REASON_NO_AP_FOUND || why == WIFI_REASON_AUTH_FAIL ||
                          why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || why == WIFI_REASON_HANDSHAKE_TIMEOUT;
        if (++tries < (vain ? 2 : JOIN_TRIES)) {
            atomic_store(&wifi_state, PORT_WIFI_JOINING);
            esp_wifi_connect();
        } else {
            atomic_store(&wifi_state, PORT_WIFI_FAILED);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
#ifndef FOIL_TABLET
        esp_wifi_set_ps(atomic_load(&awake) ? WIFI_PS_NONE : WIFI_PS_MAX_MODEM);
#endif
        esp_netif_sntp_start();
        tries = 0;
        atomic_store(&wifi_state, PORT_WIFI_UP);
    }
}

/* The radio's driver holds some 80 KB of the memory a game needs, so it is loaded only
 * while the network is in use and let go again in wifi_off(). */
static bool driver_up;

static bool driver_on(void)
{
    if (driver_up) return true;
    const wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    const unsigned had = (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const esp_err_t err = esp_wifi_init(&config);
    printf("NET driver %s, %u bytes inside before, %u after, %u in one piece\n", err == ESP_OK ? "up" : "down", had,
           (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "the radio did not start: %s, %u bytes free inside", esp_err_to_name(err),
                 (unsigned) heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
        return false;
    }
    /* The system keeps the network itself, in one file with the rest. */
    esp_wifi_set_storage(WIFI_STORAGE_RAM);
    driver_up = true;
    return true;
}

static void page_address(esp_netif_t *ap)
{
    static const uint8_t at[] = {PAGE_BYTES};
    esp_netif_ip_info_t ip = {0};
    memcpy(&ip.ip.addr, at, sizeof at);
    ip.gw = ip.ip;
    ip.netmask.addr = htonl(0xffffff00);
    esp_netif_dhcps_stop(ap);
    const esp_err_t err = esp_netif_set_ip_info(ap, &ip);
    if (err != ESP_OK) ESP_LOGE(TAG, "the setup page has no address: %s", esp_err_to_name(err));
    esp_netif_dhcps_start(ap);
}

static bool wifi_init(void)
{
    if (wifi_ready) return driver_on();
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK || esp_netif_init() != ESP_OK) return false;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return false;
    esp_netif_create_default_wifi_sta();
    page_address(esp_netif_create_default_wifi_ap());
    esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL, NULL);
    esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL, NULL);
    /* The 1.75C has no clock chip, so a full power-off loses the time. Any network brings it back, hub or not. */
    esp_sntp_config_t clock = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    clock.start = false;
    clock.sync_cb = on_clock;
    esp_netif_sntp_init(&clock);
    wifi_ready = true;
    return driver_on();
}

static void wifi_off(void)
{
    atomic_fetch_add(&joins, 1);
    atomic_store(&joining, false);
    if (wifi_running) {
        esp_wifi_disconnect();
        esp_wifi_stop();
        wifi_running = false;
    }
    if (driver_up) {
        esp_wifi_deinit();
        driver_up = false;
    }
    atomic_store(&wifi_state, PORT_WIFI_OFF);
}

const char *port_wifi_fixed_name(void) { return NULL; }

port_wifi_state_t port_wifi_state(void) { return (port_wifi_state_t) atomic_load(&wifi_state); }

/* The place kept for a name; a new one takes the oldest. */
static int place_of(const char *name, bool make)
{
    static int next;
    for (int i = 0; i < FOIL_SPOTS; i++) {
        if (!strcmp(places[i].name, name)) return i;
    }
    if (!make) return -1;
    const int i = next;
    next = (next + 1) % FOIL_SPOTS;
    snprintf(places[i].name, sizeof places[i].name, "%s", name);
    places[i].channel = 0;
    return i;
}

bool port_wifi_listen(const char names[][33], int count, int8_t *signal, bool *veiled, port_listen_t how)
{
    const bool quick = how == PORT_LISTEN_THERE, patient = how == PORT_LISTEN_LONG;
    const int known = quick && count ? place_of(names[0], false) : -1;
    if (quick && (known < 0 || !places[known].channel)) return false;
    if (!wifi_init()) return false;
    atomic_store(&joining, false);
    if (!wifi_running) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        wifi_running = esp_wifi_start() == ESP_OK;
    }
    const wifi_scan_config_t scan = {
        .channel = quick ? places[known].channel : 0,
        .show_hidden = true,
        .scan_time = {.active = {.min = patient ? 120 : 60, .max = patient ? 200 : 100}, .passive = patient ? 360 : 150},
    };
    const int64_t since = esp_timer_get_time();
    wifi_ap_record_t *found = heap_caps_calloc(HEARD_MAX, sizeof *found, MALLOC_CAP_SPIRAM);
    uint16_t n = HEARD_MAX;
    esp_err_t err = !found ? ESP_ERR_NO_MEM : wifi_running ? esp_wifi_scan_start(&scan, true) : ESP_ERR_WIFI_NOT_STARTED;
    if (err == ESP_OK) err = esp_wifi_scan_get_ap_records(&n, found);
    int here = 0;
    for (int i = 0; err == ESP_OK && i < n; i++) {
        const char *name = (const char *) found[i].ssid;
        if (!name[0]) *veiled = true;
        for (int k = 0; name[0] && k < count; k++) {
            /* They come the strongest first. */
            if (signal[k] || strcmp(names[k], name)) continue;
            signal[k] = found[i].rssi < 0 ? found[i].rssi : -1;
            places[place_of(name, true)].channel = found[i].primary;
            here++;
        }
    }
    free(found);
    if (err != ESP_OK) ESP_LOGE(TAG, "could not listen for networks: %s", esp_err_to_name(err));
    printf("WIFI heard %d of %d saved in %d ms%s\n", here, count, (int) ((esp_timer_get_time() - since) / 1000), quick ? ", where it was" : patient ? ", listening longer" : "");
    listened = err == ESP_OK;
    return err == ESP_OK;
}

void port_wifi_join(const char *name, const char *password)
{
    if (!wifi_init()) {
        atomic_store(&wifi_state, PORT_WIFI_FAILED);
        return;
    }
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, name, strnlen(name, sizeof config.sta.ssid));
    memcpy(config.sta.password, password, strnlen(password, sizeof config.sta.password));
    /* A router with WPA3 may take only one of the two ways to agree on a password. */
    config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;
    /* It begins to look where the network was last. */
    const int place = place_of(name, false);
    if (place >= 0) config.sta.channel = places[place].channel;
    atomic_store(&joining, false);
    if (wifi_running && !listened) esp_wifi_disconnect();
    listened = false;
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &config);
    if (!wifi_running) wifi_running = esp_wifi_start() == ESP_OK;
    /* A radio that naps between beacons makes joining late. The tablet hangs on a cable and never naps; the round one
     * does once it has its address. */
    if (wifi_running) esp_wifi_set_ps(WIFI_PS_NONE);
    tries = 0;
    atomic_store(&wifi_state, PORT_WIFI_JOINING);
    atomic_store(&joining, true);
    if (!wifi_running || esp_wifi_connect() != ESP_OK) atomic_store(&wifi_state, PORT_WIFI_FAILED);
}

void port_wifi_leave(void) { wifi_off(); }

int port_wifi_look(port_wifi_seen_t *out, int max)
{
    if (!wifi_init()) return -1;
    /* The radio does not look around while it is joining. */
    if (atomic_load(&wifi_state) != PORT_WIFI_UP) {
        atomic_store(&joining, false);
        if (wifi_running) esp_wifi_disconnect();
    }
    if (!wifi_running) {
        esp_wifi_set_mode(WIFI_MODE_STA);
        wifi_running = esp_wifi_start() == ESP_OK;
    }
    uint16_t n = (uint16_t) (max * 2);
    wifi_ap_record_t *found = calloc(n, sizeof *found);
    esp_err_t err = !found ? ESP_ERR_NO_MEM : wifi_running ? esp_wifi_scan_start(NULL, true) : ESP_ERR_WIFI_NOT_STARTED;
    if (err == ESP_OK) err = esp_wifi_scan_get_ap_records(&n, found);
    int count = 0;
    /* They come the strongest first. */
    for (int i = 0; err == ESP_OK && i < n && count < max; i++) {
        const char *name = (const char *) found[i].ssid;
        bool known = !name[0];
        for (int k = 0; k < count; k++) known |= !strcmp(name, out[k].name);
        if (known) continue;
        snprintf(out[count].name, sizeof out[count].name, "%s", name);
        out[count].strength = found[i].rssi > -60 ? 3 : found[i].rssi > -75 ? 2 : 1;
        out[count++].locked = found[i].authmode != WIFI_AUTH_OPEN;
    }
    free(found);
    if (err != ESP_OK) ESP_LOGE(TAG, "could not look for networks: %s", esp_err_to_name(err));
    return err == ESP_OK ? count : -1;
}

/* ------------------------------------------------------------------ the setup page */

const char *port_setup_name(void)
{
    static char name[24];
    if (!name[0]) {
        uint8_t mac[6] = {0};
        esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
        snprintf(name, sizeof name, "CookingFoil-%02X%02X", mac[4], mac[5]);
    }
    return name;
}

const char *port_setup_page(void) { return "http://" PAGE_ADDRESS; }

/* The page speaks the language the device is set to. */
#define SAY(ko, en) (foil_settings.lang ? (en) : (ko))

static const char PAGE_HEAD[] =
    "<!doctype html><html><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'><title>CookingFoil</title><style>"
    "body{margin:0;padding:24px;background:#f2f1ee;color:#16161a;font:16px/1.5 system-ui,sans-serif}"
    "main{max-width:420px;margin:auto}h1{font-size:22px}"
    "fieldset,.card{background:#fff;border:0;border-radius:16px;padding:16px;margin:0 0 16px}"
    "legend{float:left;width:100%;font-weight:700;margin-bottom:8px}label{display:block;clear:both;padding:6px 0}"
    "input:not([type=radio]){box-sizing:border-box;width:100%;padding:12px;border:1px solid #d8d6d0;border-radius:10px;font:inherit}"
    "button{width:100%;padding:14px;border:0;border-radius:999px;background:#ffc23d;color:#16161a;font:700 17px system-ui}"
    "</style></head><body><main>";

static const char PAGE_TAIL[] = "</main></body></html>";

/* Network names come from the air and go into the page. */
static void send_text(httpd_req_t *req, const char *text)
{
    for (const char *p = text; *p; p++) {
        const char *as = *p == '&' ? "&amp;" : *p == '<' ? "&lt;" : *p == '>' ? "&gt;" : *p == '"' ? "&quot;" : *p == '\'' ? "&#39;" : NULL;
        httpd_resp_send_chunk(req, as ? as : p, as ? HTTPD_RESP_USE_STRLEN : 1);
    }
}

static void send_networks(httpd_req_t *req)
{
    wifi_ap_record_t *found = calloc(SCAN_MAX, sizeof *found);
    uint16_t n = SCAN_MAX;
    if (!found || esp_wifi_scan_start(NULL, true) != ESP_OK || esp_wifi_scan_get_ap_records(&n, found) != ESP_OK) n = 0;
    for (int i = 0; i < n; i++) {
        const char *name = (const char *) found[i].ssid;
        bool seen = !name[0];
        for (int k = 0; k < i; k++) seen |= !strcmp(name, (const char *) found[k].ssid);
        if (seen) continue;
        httpd_resp_sendstr_chunk(req, "<label><input type=radio name=ssid value=\"");
        send_text(req, name);
        httpd_resp_sendstr_chunk(req, "\"> ");
        send_text(req, name);
        httpd_resp_sendstr_chunk(req, "</label>");
    }
    free(found);
}

static esp_err_t page_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr_chunk(req, PAGE_HEAD);
    httpd_resp_sendstr_chunk(req, SAY("<h1>CookingFoil 설정</h1><form method=post action=/save><fieldset><legend>와이파이</legend>",
                                      "<h1>CookingFoil setup</h1><form method=post action=/save><fieldset><legend>Wi-Fi</legend>"));
    if (known_wifi[0]) {
        /* Chosen from the start, so the hub's address can be saved by itself. */
        httpd_resp_sendstr_chunk(req, SAY("<label><input type=radio name=ssid value='' checked> 지금 와이파이 그대로: ",
                                          "<label><input type=radio name=ssid value='' checked> Keep the current network: "));
        send_text(req, known_wifi);
        httpd_resp_sendstr_chunk(req, "</label>");
    }
    send_networks(req);
    httpd_resp_sendstr_chunk(req, SAY(
        "<label>목록에 없으면 이름을 입력합니다<input name=other maxlength=32 autocapitalize=off></label>"
        "<label>비밀번호<input name=password type=password maxlength=64></label></fieldset>"
        "<div class=card><label>쿠킹호일 허브 주소 (게임을 받으려면 필요합니다)<input name=hub maxlength=127 autocapitalize=off inputmode=url "
        "placeholder='hub.example.com' value=\"",
        "<label>Not in the list? Type its name<input name=other maxlength=32 autocapitalize=off></label>"
        "<label>Password<input name=password type=password maxlength=64></label></fieldset>"
        "<div class=card><label>CookingFoil hub address (needed to get games)<input name=hub maxlength=127 autocapitalize=off inputmode=url "
        "placeholder='hub.example.com' value=\""));
    send_text(req, known_hub);
    httpd_resp_sendstr_chunk(req, SAY("\"></label></div><button>저장하고 연결합니다</button></form>",
                                      "\"></label></div><button>Save and connect</button></form>"));
    httpd_resp_sendstr_chunk(req, PAGE_TAIL);
    return httpd_resp_sendstr_chunk(req, NULL);
}

static int hex_digit(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; }

/* One field of a posted form, decoded. "" when it is not there. */
static void field(const char *body, const char *name, char *out, size_t size)
{
    const size_t length = strlen(name);
    out[0] = 0;
    for (const char *p = body; p && *p; p = strchr(p, '&'), p = p ? p + 1 : NULL) {
        if (strncmp(p, name, length) || p[length] != '=') continue;
        size_t n = 0;
        for (p += length + 1; *p && *p != '&' && n + 1 < size; p++) {
            char c = *p == '+' ? ' ' : *p;
            if (c == '%' && hex_digit(p[1]) >= 0 && hex_digit(p[2]) >= 0) {
                c = (char) (hex_digit(p[1]) * 16 + hex_digit(p[2]));
                p += 2;
            }
            out[n++] = c;
        }
        out[n] = 0;
        return;
    }
}

static esp_err_t page_save(httpd_req_t *req)
{
    char body[FORM_MAX];
    if (req->content_len >= sizeof body) return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, NULL);
    size_t got = 0;
    while (got < req->content_len) {
        const int n = httpd_req_recv(req, body + got, req->content_len - got);
        if (n <= 0) return ESP_FAIL;
        got += (size_t) n;
    }
    body[got] = 0;

    port_setup_form_t form = {0};
    field(body, "other", form.wifi, sizeof form.wifi);
    if (!form.wifi[0]) field(body, "ssid", form.wifi, sizeof form.wifi);
    field(body, "password", form.password, sizeof form.password);
    field(body, "hub", form.hub, sizeof form.hub);

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req, PAGE_HEAD);
    const bool good = form.wifi[0] || (known_wifi[0] && form.hub[0]);
    httpd_resp_sendstr_chunk(req, good
        ? SAY("<div class=card><h1>저장했습니다</h1><p>기기가 와이파이에 연결합니다. 기기 화면을 확인해 주세요.</p></div>",
              "<div class=card><h1>Saved</h1><p>The device is joining your Wi-Fi. Look at its screen.</p></div>")
        : SAY("<div class=card><h1>와이파이를 골라 주세요</h1><p><a href=/>돌아갑니다</a></p></div>",
              "<div class=card><h1>Pick a Wi-Fi network</h1><p><a href=/>Back</a></p></div>"));
    httpd_resp_sendstr_chunk(req, PAGE_TAIL);
    httpd_resp_sendstr_chunk(req, NULL);

    if (good) {
        xSemaphoreTake(form_lock, portMAX_DELAY);
        submitted = form;
        has_form = true;
        xSemaphoreGive(form_lock);
    }
    return ESP_OK;
}

/* Whatever a phone asks for first leads to the page, which is what opens it by itself. */
static esp_err_t page_elsewhere(httpd_req_t *req, httpd_err_code_t error)
{
    (void) error;
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://" PAGE_ADDRESS "/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, "CookingFoil");
}

/* Answers every name with the device's own address. */
static void dns_task(void *unused)
{
    (void) unused;
    const int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_IP);
    const struct sockaddr_in here = {.sin_family = AF_INET, .sin_port = htons(53), .sin_addr.s_addr = htonl(INADDR_ANY)};
    const struct timeval wait = {.tv_sec = 0, .tv_usec = 200000};
    if (sock >= 0 && bind(sock, (const struct sockaddr *) &here, sizeof here) == 0) {
        setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        static const uint8_t answer[] = {0xc0, 0x0c, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, PAGE_BYTES};
        uint8_t packet[512];
        while (atomic_load(&dns_run)) {
            struct sockaddr_in from;
            socklen_t size = sizeof from;
            const int n = recvfrom(sock, packet, sizeof packet - sizeof answer, 0, (struct sockaddr *) &from, &size);
            /* A plain query with one question; the answer follows the question. */
            if (n < 17 || (packet[2] & 0x80) || packet[4] || packet[5] != 1) continue;
            int at = 12;
            while (at < n && packet[at]) at += packet[at] + 1;
            if (at + 5 > n) continue;
            const bool wants_address = packet[at + 1] == 0 && packet[at + 2] == 1;
            at += 5;
            packet[2] = 0x81, packet[3] = 0x80;
            packet[6] = 0, packet[7] = wants_address;
            memset(packet + 8, 0, 4);
            if (wants_address) {
                memcpy(packet + at, answer, sizeof answer);
                at += sizeof answer;
            }
            sendto(sock, packet, (size_t) at, 0, (struct sockaddr *) &from, size);
        }
    }
    if (sock >= 0) close(sock);
    vTaskDelete(NULL);
}

static char setup_key[9];
const char *port_setup_key(void) { return setup_key; }

bool port_setup_begin(const char *hub, const char *wifi)
{
    snprintf(known_hub, sizeof known_hub, "%s", hub);
    snprintf(known_wifi, sizeof known_wifi, "%s", wifi);
    xSemaphoreTake(form_lock, portMAX_DELAY);
    has_form = false;
    xSemaphoreGive(form_lock);
    wifi_off();
    setup_key[0] = 0;
    if (!wifi_init()) return false;

    /* The station half is only there to scan. */
    /* A password that only this screen shows keeps the form and what is typed into it
     * from anyone else in range. */
    snprintf(setup_key, sizeof setup_key, "%08u", (unsigned) (esp_random() % 100000000u));
    wifi_config_t ap = {.ap = {.channel = 1, .max_connection = 2, .authmode = WIFI_AUTH_WPA2_PSK}};
    memcpy(ap.ap.password, setup_key, sizeof setup_key);
    ap.ap.ssid_len = (uint8_t) snprintf((char *) ap.ap.ssid, sizeof ap.ap.ssid, "%s", port_setup_name());
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    wifi_running = esp_wifi_start() == ESP_OK;
    if (!wifi_running) {
        ESP_LOGE(TAG, "the setup network did not start");
        wifi_off();
        return false;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.task_caps = STACK_CAPS;
    config.lru_purge_enable = true;
    if (httpd_start(&server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "the setup page did not start");
        server = NULL;
        wifi_off();
        return false;
    }
    const httpd_uri_t get = {.uri = "/", .method = HTTP_GET, .handler = page_get};
    const httpd_uri_t post = {.uri = "/save", .method = HTTP_POST, .handler = page_save};
    httpd_register_uri_handler(server, &get);
    httpd_register_uri_handler(server, &post);
    httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, page_elsewhere);

    atomic_store(&dns_run, true);
    xTaskCreatePinnedToCore(dns_task, "dns", 3072, NULL, 3, NULL, 0);
    return true;
}

void port_setup_end(void)
{
    atomic_store(&dns_run, false);
    if (server) httpd_stop(server);
    server = NULL;
    wifi_off();
}

bool port_setup_submitted(port_setup_form_t *form)
{
    xSemaphoreTake(form_lock, portMAX_DELAY);
    const bool had = has_form;
    if (had) {
        *form = submitted;
        memset(&submitted, 0, sizeof submitted);
        has_form = false;
    }
    xSemaphoreGive(form_lock);
    return had;
}

/* ------------------------------------------------------------------ HTTP */

/* What an answer says at its head, and whether the far end hangs up after it. */
typedef struct {
    port_http_response_t *response;
    bool closes;
} on_http_t;

static esp_err_t on_http(esp_http_client_event_t *event)
{
    on_http_t *heard = event->user_data;
    if (!heard) return ESP_OK;
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Connection") && !strncasecmp(event->header_value, "close", 5)) heard->closes = true;
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Date")) {
        port_http_response_t *response = heard->response;
        snprintf(response->date, sizeof response->date, "%s", event->header_value);
    }
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "ETag")) {
        port_http_response_t *response = heard->response;
        if (strlen(event->header_value) < sizeof response->etag) strcpy(response->etag, event->header_value);
    }
#ifdef FOIL_TABLET
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Location")) {
        port_http_response_t *response = heard->response;
        if (strlen(event->header_value) < sizeof response->location) strcpy(response->location, event->header_value);
    }
#endif
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Location")) {
        port_http_response_t *response = heard->response;
        if (strlen(event->header_value) < response->moved_size) strcpy(response->moved, event->header_value);
    }
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Set-Cookie")) port_cookie_named(heard->response, event->header_value, strlen(event->header_value));
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Content-Length")) {
        port_http_response_t *response = heard->response;
        response->size = strtoll(event->header_value, NULL, 10);
    }
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Content-Type")) {
        port_http_response_t *response = heard->response;
        response->lines = strncasecmp(event->header_value, "application/x-ndjson", 20) == 0;
    }
    return ESP_OK;
}

#ifdef FOIL_TABLET
/* Some routers answer every question about a name with nothing. The system takes that for the truth and asks
 * nobody else, so from then on two public servers are asked. Names of the home itself still work until then,
 * and the router gets its next chance when the network is joined again. */
static bool ask_elsewhere(const char *url)
{
    static const char *const SERVERS[] = {"1.1.1.1", "8.8.8.8"}; /* public resolvers, privacy-ok */
    static const esp_netif_dns_type_t PLACES[] = {ESP_NETIF_DNS_MAIN, ESP_NETIF_DNS_BACKUP};
    char host[128];
    const char *from = strstr(url, "://");
    if (!from) return false;
    from += 3;
    const size_t n = strcspn(from, ":/?#");
    if (!n || n >= sizeof host) return false;
    memcpy(host, from, n);
    host[n] = 0;
    struct addrinfo *found = NULL;
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    if (getaddrinfo(host, NULL, &hints, &found) == 0) {
        freeaddrinfo(found);
        return false; /* the name is known: it failed for another reason */
    }
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_dns_info_t now = {0}, next = {0};
    next.ip.type = ESP_IPADDR_TYPE_V4;
    next.ip.u_addr.ip4.addr = esp_ip4addr_aton(SERVERS[0]);
    if (!sta || esp_netif_get_dns_info(sta, ESP_NETIF_DNS_MAIN, &now) != ESP_OK) return false;
    if (now.ip.u_addr.ip4.addr == next.ip.u_addr.ip4.addr) return false; /* asked there already */
    for (int i = 0; i < 2; i++) {
        next.ip.u_addr.ip4.addr = esp_ip4addr_aton(SERVERS[i]);
        esp_netif_set_dns_info(sta, PLACES[i], &next);
    }
    ESP_LOGW(TAG, "the router knows no names, asking elsewhere");
    return true;
}

/* How far this device gets, for the serial line. No addresses: they are the home's own. */
static int knock(uint32_t ip, int port)
{
    const int64_t began = esp_timer_get_time();
    const int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) return -1;
    struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons((uint16_t) port), .sin_addr.s_addr = ip};
    const struct timeval most = {.tv_sec = 3};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &most, sizeof most);
    const int err = connect(s, (struct sockaddr *) &to, sizeof to) == 0 ? 0 : errno;
    close(s);
    const int ms = (int) ((esp_timer_get_time() - began) / 1000);
    return err ? -err : ms;
}

void port_net_reach(void)
{
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t ip = {0};
    if (!sta || esp_netif_get_ip_info(sta, &ip) != ESP_OK || !ip.ip.addr) {
        puts("REACH no address");
        return;
    }
    wifi_ap_record_t ap = {0};
    esp_wifi_sta_get_ap_info(&ap);
    printf("REACH signal=%d gateway=%d same_net=%d default=%d\n", ap.rssi, ip.gw.addr != 0, (ip.ip.addr & ip.netmask.addr) == (ip.gw.addr & ip.netmask.addr),
           esp_netif_get_default_netif() == sta);
    for (int i = 0; i < 3; i++) {
        esp_netif_dns_info_t dns = {0};
        esp_netif_get_dns_info(sta, (esp_netif_dns_type_t) i, &dns);
        const uint32_t at = dns.ip.u_addr.ip4.addr;
        printf("REACH dns%d %s\n", i, !at ? "none" : at == ip.gw.addr ? "router" : "elsewhere");
    }
    printf("REACH router:53=%d router:80=%d outside:443=%d outside:53=%d (ms, or -errno)\n", knock(ip.gw.addr, 53), knock(ip.gw.addr, 80),
           knock(esp_ip4addr_aton("1.1.1.1"), 443), knock(esp_ip4addr_aton("8.8.8.8"), 53)); /* public resolvers, privacy-ok */
    printf("REACH outside again:");
    for (int i = 0; i < 8; i++) printf(" %d", knock(esp_ip4addr_aton("1.1.1.1"), 443)); /* public resolver, privacy-ok */
    puts("");
    struct addrinfo *found = NULL;
    const struct addrinfo hints = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    const int64_t began = esp_timer_get_time();
    const int err = getaddrinfo("example.com", "443", &hints, &found);
    printf("REACH name=%d in %d ms\n", err, (int) ((esp_timer_get_time() - began) / 1000));
    if (!err) freeaddrinfo(found);
}
#endif

static esp_http_client_method_t method_of(const char *name)
{
    static const struct { const char *name; esp_http_client_method_t method; } KNOWN[] = {
        {"POST", HTTP_METHOD_POST}, {"PUT", HTTP_METHOD_PUT}, {"PATCH", HTTP_METHOD_PATCH}, {"DELETE", HTTP_METHOD_DELETE}};
    for (size_t i = 0; i < sizeof KNOWN / sizeof *KNOWN; i++) if (!strcmp(name, KNOWN[i].name)) return KNOWN[i].method;
    return HTTP_METHOD_GET;
}

/*
 * Lines to where something was asked a moment ago stay open for the next question. Making a secure one takes this chip
 * over a second of work, and a radio station alone asks twice every few seconds: for its list and for the next piece.
 * Only a question that changes nothing goes out on an old line: it can be asked again when the far end had hung up.
 */
enum { LINES_KEPT = 2, TX_KEPT = 2048, LINE_IDLE_US = 20 * 1000000 };
typedef struct {
    esp_http_client_handle_t client;
    char to[96]; /* scheme, host and port */
    int64_t at;
    unsigned joined; /* in which network */
} line_t;
static line_t kept_lines[LINES_KEPT];
static pthread_mutex_t lines_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int http_made, http_reused;

void port_http_told(int *made, int *reused) { *made = atomic_load(&http_made), *reused = atomic_load(&http_reused); }

static bool goes_to(const char *url, char to[96])
{
    const char *host = strstr(url, "://");
    if (!host) return false;
    const size_t n = (size_t) (host + 3 - url) + strcspn(host + 3, "/?#");
    if (n >= 96 || memchr(url, '@', n)) return false;
    memcpy(to, url, n);
    to[n] = 0;
    return true;
}

/* One that leads there, and away with those nobody will use any more. */
static esp_http_client_handle_t line_take(const char *to)
{
    esp_http_client_handle_t found = NULL, old[LINES_KEPT] = {0};
    const int64_t now = esp_timer_get_time();
    pthread_mutex_lock(&lines_lock);
    for (int i = 0; i < LINES_KEPT; i++) {
        line_t *l = &kept_lines[i];
        if (!l->client) continue;
        if (now - l->at > LINE_IDLE_US || l->joined != atomic_load(&joins)) old[i] = l->client, l->client = NULL;
        else if (to && !found && !strcmp(l->to, to)) found = l->client, l->client = NULL;
    }
    pthread_mutex_unlock(&lines_lock);
    for (int i = 0; i < LINES_KEPT; i++) if (old[i]) esp_http_client_cleanup(old[i]);
    return found;
}

static void line_keep(esp_http_client_handle_t client, const char *to, unsigned joined)
{
    pthread_mutex_lock(&lines_lock);
    line_t *place = &kept_lines[0];
    for (int i = 0; i < LINES_KEPT; i++) {
        if (!kept_lines[i].client) { place = &kept_lines[i]; break; }
        if (kept_lines[i].at < place->at) place = &kept_lines[i];
    }
    esp_http_client_handle_t old = place->client;
    *place = (line_t) {.client = client, .at = esp_timer_get_time(), .joined = joined};
    strcpy(place->to, to);
    pthread_mutex_unlock(&lines_lock);
    if (old) esp_http_client_cleanup(old);
}

/* The lines of it, set or taken away again: the next one may ask for something else. */
static void head_lines(esp_http_client_handle_t client, const port_http_request_t *request, bool set)
{
    for (const char *const *h = request->headers; h && *h; h++) {
        char name[64];
        const char *value = strstr(*h, ": ");
        if (!value || value - *h >= (int) sizeof name) continue;
        snprintf(name, sizeof name, "%.*s", (int) (value - *h), *h);
        if (set) esp_http_client_set_header(client, name, value + 2);
        else esp_http_client_delete_header(client, name);
    }
}

#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY
/* IDF's bundle makes the certificate that may have signed this one, and the names in it are pieces of their own that
 * mbedTLS takes for somebody else's: every secure line left up to 200 bytes behind, most of it inside. Here the names
 * move into one piece that is the certificate's own, which goes when the certificate does. */
static mbedtls_x509_crt_ca_cb_t bundle_find;

static void names_owned(mbedtls_x509_crt *cert)
{
    size_t need = cert->subject_raw.len, at = 0;
    for (const mbedtls_x509_name *n = &cert->subject; n; n = n->next) need += n->oid.len + n->val.len;
    if (cert->raw.p || !need) return;
    uint8_t *own = calloc(1, need);
    if (!own) return; /* left behind this once */
#define MOVE(piece) do { \
        if (!(piece).p) break; \
        memcpy(own + at, (piece).p, (piece).len); \
        free((piece).p); \
        (piece).p = own + at, at += (piece).len; \
    } while (0)
    MOVE(cert->subject_raw);
    for (mbedtls_x509_name *n = &cert->subject; n; n = n->next) {
        MOVE(n->oid);
        MOVE(n->val);
    }
#undef MOVE
    cert->raw.p = own, cert->raw.len = need;
    cert->MBEDTLS_PRIVATE(own_buffer) = 1;
}

static int bundle_found(void *ctx, mbedtls_x509_crt const *child, mbedtls_x509_crt **found)
{
    const int err = bundle_find(ctx, child, found);
    if (!err && *found) names_owned(*found);
    return err;
}

static esp_err_t bundle_attach(void *conf)
{
    const esp_err_t err = esp_crt_bundle_attach(conf);
    mbedtls_ssl_config *c = conf;
    if (err != ESP_OK || !c || !c->MBEDTLS_PRIVATE(f_ca_cb)) return err;
    bundle_find = c->MBEDTLS_PRIVATE(f_ca_cb); /* always the same one */
    mbedtls_ssl_conf_ca_cb(c, bundle_found, NULL);
    return ESP_OK;
}
#else
#define bundle_attach esp_crt_bundle_attach
#endif

/* Some lines are broken the moment the server's name is read in the greeting. A server that never got to answer one is
 * greeted once more with the name in two pieces (hello.h), and the next time at once. Everybody else is greeted as ever. */
#define SHY_KEPT 4
static char shy[SHY_KEPT][96];
static int shy_next;
static _Thread_local struct {
    bool cut;  /* the next greeting goes in two */
    bool sent; /* one went out */
} greeting;

static bool is_shy(const char *to)
{
    bool is = false;
    pthread_mutex_lock(&lines_lock);
    for (int i = 0; i < SHY_KEPT; i++) is |= !strcmp(shy[i], to);
    pthread_mutex_unlock(&lines_lock);
    return is;
}

static void keep_shy(const char *to)
{
    if (is_shy(to)) return;
    pthread_mutex_lock(&lines_lock);
    strcpy(shy[shy_next], to);
    shy_next = (shy_next + 1) % SHY_KEPT;
    pthread_mutex_unlock(&lines_lock);
}

static bool send_all(int fd, const uint8_t *data, size_t size)
{
    while (size) {
        const ssize_t n = send(fd, data, size, 0);
        if (n <= 0) return false;
        data += n, size -= (size_t) n;
    }
    return true;
}

int __real_mbedtls_net_send(void *ctx, const unsigned char *data, size_t size);
int __wrap_mbedtls_net_send(void *ctx, const unsigned char *data, size_t size);
int __wrap_mbedtls_net_send(void *ctx, const unsigned char *data, size_t size)
{
    if (size < 6 || data[0] != 0x16 || data[5] != 1) return __real_mbedtls_net_send(ctx, data, size);
    greeting.sent = true;
    uint8_t *two = greeting.cut ? malloc(size + HELLO_MORE) : NULL;
    const size_t first = two ? hello_cut(data, size, two) : 0;
    if (!first) {
        free(two);
        return __real_mbedtls_net_send(ctx, data, size);
    }
    /* Each piece in a packet of its own: the first three bytes one by one, the rest of that record, the other record. */
    const int fd = ((mbedtls_net_context *) ctx)->fd, yes = 1;
    const size_t ends[] = {1, 2, 3, first, size + HELLO_MORE};
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
    bool good = true;
    for (size_t i = 0, at = 0; good && i < sizeof ends / sizeof *ends; at = ends[i++]) {
        if (i) vTaskDelay(pdMS_TO_TICKS(2) ? pdMS_TO_TICKS(2) : 1);
        good = send_all(fd, two + at, ends[i] - at);
    }
    free(two);
    return good ? (int) size : MBEDTLS_ERR_NET_SEND_FAILED;
}

/* `old`: an old line may be used. `hung_up`: it was, and nothing at all came back. */
static bool exchange_on(const port_http_request_t *request, port_http_response_t *response, bool *reached, bool old, bool *hung_up)
{
    /* One header has to fit in the send buffer. A longer one is dropped and the request still goes out. */
    int tx = TX_KEPT;
    for (const char *const *h = request->headers; h && *h; h++) {
        const int need = (int) strlen(*h) + 8;
        if (need > tx) tx = need;
    }
    const int wait_ms = request->wait_ms ? request->wait_ms : WAIT_MS;
    const unsigned joined = atomic_load(&joins);
    char to[96];
    const bool known = goes_to(request->url, to);
    on_http_t heard = {.response = response};
    esp_http_client_handle_t client = line_take(old && known && tx == TX_KEPT ? to : NULL);
    const bool is_old = client != NULL;
    if (is_old && esp_http_client_set_url(client, request->url) != ESP_OK) {
        esp_http_client_cleanup(client);
        *hung_up = true;
        return false;
    }
    if (is_old) {
        esp_http_client_set_method(client, method_of(request->method));
        esp_http_client_set_timeout_ms(client, wait_ms);
        esp_http_client_set_user_data(client, &heard);
        atomic_fetch_add(&http_reused, 1);
    } else {
        const esp_http_client_config_t config = {
            .url = request->url,
            .method = method_of(request->method),
            .timeout_ms = wait_ms,
            .crt_bundle_attach = bundle_attach,
            .event_handler = on_http,
            .user_data = &heard,
            .user_agent = "CookingFoil-OS",
            .buffer_size = PIECE,
            .buffer_size_tx = tx,
        };
        client = esp_http_client_init(&config);
        if (!client) return false;
        atomic_fetch_add(&http_made, 1);
    }
    head_lines(client, request, true);
    const int length = !request->body ? 0 : (int) (request->size ? request->size : strlen(request->body));
    uint8_t *piece = heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM);
    bool whole = false, answered = false;
    const esp_err_t opened = piece ? esp_http_client_open(client, length) : ESP_ERR_NO_MEM;
    *reached = opened == ESP_OK;
    if (!*reached) {
        int of_tls = 0, of_cert = 0;
        const esp_err_t last = piece ? esp_http_client_get_and_clear_last_tls_error(client, &of_tls, &of_cert) : opened;
        response->error = of_tls ? -abs(of_tls) : last > 0 ? last : opened;
        if (of_cert) greeting.sent = false; /* it did answer, and is not who it says */
    }
    if (*reached &&
        (!length || esp_http_client_write(client, request->body, length) == length) &&
        esp_http_client_fetch_headers(client) >= 0) {
        answered = true;
        response->status = esp_http_client_get_status_code(client);
        const bool wanted = (response->status == 200 || response->status == 206) && request->sink;
        /* "Not changed" has no body and may not say so: waiting for one would wait in vain. */
        whole = response->status == 304;
        while (!whole) {
            if (request->stop && request->stop(request->ctx)) break;
            /* A read waits until it is full, so an answer that trickles is taken byte by byte. */
            const int n = esp_http_client_read(client, (char *) piece, response->lines ? 1 : PIECE);
            if (n < 0) break;
            if (n == 0) {
                whole = esp_http_client_is_complete_data_received(client);
                break;
            }
            if (wanted && !request->sink(request->ctx, piece, (size_t) n)) break;
            if (response->status >= 400 && request->refused) request->refused(request->ctx, piece, (size_t) n);
        }
    }
    free(piece);
    if (*reached && !answered) response->error = ESP_ERR_HTTP_FETCH_HEADER;
    *hung_up = is_old && !answered;
    if (whole && known && tx == TX_KEPT && response->status != 304 && !heard.closes) {
        head_lines(client, request, false);
        esp_http_client_set_user_data(client, NULL);
        line_keep(client, to, joined);
    } else esp_http_client_cleanup(client);
    return whole;
}

static bool exchange(const port_http_request_t *request, port_http_response_t *response, bool *reached)
{
    const bool asks_only = !strcmp(request->method, "GET");
    const port_http_response_t before = *response;
    bool hung_up = false;
    char to[96];
    const bool secure = !strncmp(request->url, "https://", 8) && goes_to(request->url, to);
    greeting.cut = secure && is_shy(to);
    greeting.sent = false;
    bool whole = exchange_on(request, response, reached, asks_only, &hung_up);
    if (hung_up && !(request->stop && request->stop(request->ctx))) {
        *response = before;
        whole = exchange_on(request, response, reached, false, &hung_up);
    }
    /* Nothing of the request itself has gone out yet, so this is no second asking. */
    if (!*reached && secure && greeting.sent && !greeting.cut && !(request->stop && request->stop(request->ctx))) {
        greeting.cut = true;
        *response = before;
        whole = exchange_on(request, response, reached, false, &hung_up);
        if (*reached) keep_shy(to);
    }
    greeting.cut = false;
    return whole;
}

bool port_wake(const uint8_t mac[6])
{
    uint8_t call[6 + 16 * 6];
    memset(call, 0xff, 6);
    for (int i = 0; i < 16; i++) memcpy(call + 6 + i * 6, mac, 6);
    const int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return false;
    const int yes = 1;
    const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(9), .sin_addr.s_addr = htonl(INADDR_BROADCAST)};
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes);
    const bool good = sendto(s, call, sizeof call, 0, (const struct sockaddr *) &to, sizeof to) == (int) sizeof call;
    close(s);
    return good;
}

void port_net_awake(bool on)
{
#ifdef FOIL_TABLET
    (void) on;
#else
    const int before = atomic_fetch_add(&awake, on ? 1 : -1);
    if (wifi_running && before == (on ? 0 : 1)) esp_wifi_set_ps(on ? WIFI_PS_NONE : WIFI_PS_MAX_MODEM);
#endif
}

/* Between two requests the radio sleeps through most beacons. While one runs it must not: every answer would wait for
 * the next beacon it wakes for, up to a third of a second, and a download is hundreds of answers. */
bool port_http(const port_http_request_t *request, port_http_response_t *response)
{
    bool reached = false;
#ifdef FOIL_TABLET
    const bool whole = exchange(request, response, &reached);
    if (!reached && ask_elsewhere(request->url)) return exchange(request, response, &reached);
#else
    port_net_awake(true);
    const bool whole = exchange(request, response, &reached);
    port_net_awake(false);
#endif
    return whole;
}
