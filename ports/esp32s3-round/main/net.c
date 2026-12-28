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
#include "esp_pthread.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "nvs_flash.h"
#include "app.h"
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
static bool wifi_ready, wifi_running;
static httpd_handle_t server;
static atomic_bool dns_run;
static SemaphoreHandle_t form_lock;
static port_setup_form_t submitted;
static bool has_form;
static char known_hub[128], known_wifi[33];

bool port_net_spawn(void *(*run)(void *))
{
    form_lock = xSemaphoreCreateMutex();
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

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void) arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED && atomic_load(&joining)) {
        /* One that is not here is looked for only twice: there may be another one to try. */
        const bool absent = ((const wifi_event_sta_disconnected_t *) data)->reason == WIFI_REASON_NO_AP_FOUND;
        if (++tries < (absent ? 2 : JOIN_TRIES)) {
            atomic_store(&wifi_state, PORT_WIFI_JOINING);
            esp_wifi_connect();
        } else {
            atomic_store(&wifi_state, PORT_WIFI_FAILED);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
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
    const esp_err_t err = esp_wifi_init(&config);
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

void port_wifi_join(const char *name, const char *password)
{
    if (!wifi_init()) {
        atomic_store(&wifi_state, PORT_WIFI_FAILED);
        return;
    }
    wifi_config_t config = {0};
    memcpy(config.sta.ssid, name, strnlen(name, sizeof config.sta.ssid));
    memcpy(config.sta.password, password, strnlen(password, sizeof config.sta.password));
    atomic_store(&joining, false);
    if (wifi_running) esp_wifi_disconnect();
    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &config);
    if (!wifi_running) wifi_running = esp_wifi_start() == ESP_OK;
    if (wifi_running) esp_wifi_set_ps(WIFI_PS_MAX_MODEM);
    tries = 0;
    atomic_store(&wifi_state, PORT_WIFI_JOINING);
    atomic_store(&joining, true);
    if (!wifi_running || esp_wifi_connect() != ESP_OK) atomic_store(&wifi_state, PORT_WIFI_FAILED);
}

void port_wifi_leave(void) { wifi_off(); }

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

static esp_err_t on_http(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Date")) {
        port_http_response_t *response = event->user_data;
        snprintf(response->date, sizeof response->date, "%s", event->header_value);
    }
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "ETag")) {
        port_http_response_t *response = event->user_data;
        if (strlen(event->header_value) < sizeof response->etag) strcpy(response->etag, event->header_value);
    }
    if (event->event_id == HTTP_EVENT_ON_HEADER && !strcasecmp(event->header_key, "Content-Type")) {
        port_http_response_t *response = event->user_data;
        response->lines = strncasecmp(event->header_value, "application/x-ndjson", 20) == 0;
    }
    return ESP_OK;
}

static bool exchange(const port_http_request_t *request, port_http_response_t *response);

/* Between two requests the radio sleeps through most beacons. While one runs it must not: every answer would wait for
 * the next beacon it wakes for, up to a third of a second, and a download is hundreds of answers. */
bool port_http(const port_http_request_t *request, port_http_response_t *response)
{
    if (wifi_running) esp_wifi_set_ps(WIFI_PS_NONE);
    const bool whole = exchange(request, response);
    if (wifi_running) esp_wifi_set_ps(WIFI_PS_MAX_MODEM);
    return whole;
}

static bool exchange(const port_http_request_t *request, port_http_response_t *response)
{
    const esp_http_client_config_t config = {
        .url = request->url,
        .method = strcmp(request->method, "POST") ? HTTP_METHOD_GET : HTTP_METHOD_POST,
        .timeout_ms = request->wait_ms ? request->wait_ms : WAIT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = on_http,
        .user_data = response,
        .user_agent = "CookingFoil-OS",
        .buffer_size = PIECE,
        .buffer_size_tx = 1024,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return false;
    for (const char *const *h = request->headers; h && *h; h++) {
        char line[160];
        snprintf(line, sizeof line, "%s", *h);
        char *value = strstr(line, ": ");
        if (!value) continue;
        *value = 0;
        esp_http_client_set_header(client, line, value + 2);
    }
    const int length = !request->body ? 0 : (int) (request->size ? request->size : strlen(request->body));
    uint8_t *piece = heap_caps_malloc(PIECE, MALLOC_CAP_SPIRAM);
    bool whole = false;
    if (piece && esp_http_client_open(client, length) == ESP_OK &&
        (!length || esp_http_client_write(client, request->body, length) == length) &&
        esp_http_client_fetch_headers(client) >= 0) {
        response->status = esp_http_client_get_status_code(client);
        const bool wanted = response->status == 200 && request->sink;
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
        }
    }
    free(piece);
    esp_http_client_cleanup(client);
    return whole;
}
