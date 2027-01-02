/* The PC's side of port_net.h: the network is already there, HTTP is libcurl. */
#include <curl/curl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>

#include "port_blue.h"
#include "port_net.h"

/* The PC keeps its own time. */
bool port_blue_has(void) { return false; }
bool port_blue_shares(void) { return false; }
const char *port_blue_name(void) { return "CookingFoil-PC"; }
bool port_blue_paired(void) { return false; }
void port_blue_forget(void) {}
bool port_blue_begin(bool pairing) { (void) pairing; return false; }
void port_blue_end(void) {}
void port_blue_stay(void) {}
bool port_blue_here(void) { return false; }
bool port_blue_on(void) { return false; }
bool port_blue_time(port_blue_time_t *out) { (void) out; return false; }

bool port_net_spawn(void *(*run)(void *))
{
    curl_global_init(CURL_GLOBAL_DEFAULT);
    pthread_t thread;
    if (pthread_create(&thread, NULL, run, NULL) != 0) return false;
    pthread_detach(thread);
    return true;
}

const char *port_wifi_fixed_name(void) { return "PC"; }
void port_wifi_join(const char *name, const char *password) { (void) name, (void) password; }
void port_wifi_leave(void) {}
bool port_wifi_listen(const char names[][33], int count, int8_t *signal, bool *veiled, port_listen_t how)
{
    (void) names, (void) count, (void) signal, (void) veiled, (void) how;
    return false;
}
int port_wifi_look(port_wifi_seen_t *out, int max)
{
    if (max < 2) return -1;
    out[0] = (port_wifi_seen_t) {.name = "home", .strength = 3, .locked = true};
    out[1] = (port_wifi_seen_t) {.name = "cafe", .strength = 1};
    return 2;
}
port_wifi_state_t port_wifi_state(void) { return PORT_WIFI_UP; }
bool port_setup_begin(const char *hub, const char *wifi) { (void) hub, (void) wifi; return true; }
void port_setup_end(void) {}
bool port_setup_submitted(port_setup_form_t *form) { (void) form; return false; }
const char *port_setup_name(void) { return "CookingFoil-PC"; }
const char *port_setup_key(void) { return "00000000"; }
const char *port_setup_page(void) { return "http://4.3.2.1"; } /* as on the board, privacy-ok */

typedef struct {
    CURL *curl;
    const port_http_request_t *request;
    port_http_response_t *response;
} transfer_t;

static size_t on_body(char *data, size_t size, size_t count, void *ctx)
{
    transfer_t *t = ctx;
    long status = 0;
    curl_easy_getinfo(t->curl, CURLINFO_RESPONSE_CODE, &status);
    const size_t n = size * count;
    t->response->status = (int) status;
    if (status >= 400 && t->request->refused) t->request->refused(t->request->ctx, (const uint8_t *) data, n);
    if ((status != 200 && status != 206) || !t->request->sink) return n;
    if (t->request->stop && t->request->stop(t->request->ctx)) return 0;
    return t->request->sink(t->request->ctx, (const uint8_t *) data, n) ? n : 0;
}

static size_t on_header(char *data, size_t size, size_t count, void *ctx)
{
    transfer_t *t = ctx;
    const size_t n = size * count;
    const struct { const char *name; char *out; size_t size; } take[] = {
        {"date:", t->response->date, sizeof t->response->date}, {"etag:", t->response->etag, sizeof t->response->etag},
#ifdef FOIL_TABLET
        {"location:", t->response->location, sizeof t->response->location},
#endif
        {"location:", t->response->moved, t->response->moved_size},
    };
    if (n > 15 && !strncasecmp(data, "content-length:", 15)) t->response->size = strtoll(data + 15, NULL, 10);
    if (n > 11 && !strncasecmp(data, "set-cookie:", 11)) {
        size_t from = 11;
        while (from < n && data[from] == ' ') from++;
        port_cookie_named(t->response, data + from, n - from);
    }
    for (size_t i = 0; i < sizeof take / sizeof *take; i++) {
        const size_t name = strlen(take[i].name);
        if (n <= name || strncasecmp(data, take[i].name, name)) continue;
        size_t from = name, to = n;
        while (from < to && data[from] == ' ') from++;
        while (to > from && (data[to - 1] == '\r' || data[to - 1] == '\n')) to--;
        if (to - from >= take[i].size) continue;
        memcpy(take[i].out, data + from, to - from);
        take[i].out[to - from] = 0;
    }
    return n;
}

static int on_wait(void *ctx, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    (void) a, (void) b, (void) c, (void) d;
    transfer_t *t = ctx;
    return t->request->stop && t->request->stop(t->request->ctx);
}

bool port_http(const port_http_request_t *request, port_http_response_t *response)
{
    transfer_t t = {.curl = curl_easy_init(), .request = request, .response = response};
    if (!t.curl) return false;
    struct curl_slist *headers = NULL;
    for (const char *const *h = request->headers; h && *h; h++) headers = curl_slist_append(headers, *h);
    curl_easy_setopt(t.curl, CURLOPT_URL, request->url);
    curl_easy_setopt(t.curl, CURLOPT_CUSTOMREQUEST, request->method);
    if (request->body) {
        curl_easy_setopt(t.curl, CURLOPT_POSTFIELDSIZE, (long) (request->size ? request->size : strlen(request->body)));
        curl_easy_setopt(t.curl, CURLOPT_POSTFIELDS, request->body);
    }
    curl_easy_setopt(t.curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(t.curl, CURLOPT_USERAGENT, "CookingFoil-OS");
    curl_easy_setopt(t.curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(t.curl, CURLOPT_CONNECTTIMEOUT, 8L);
    curl_easy_setopt(t.curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(t.curl, CURLOPT_LOW_SPEED_TIME, request->wait_ms ? request->wait_ms / 1000L : 15L);
    curl_easy_setopt(t.curl, CURLOPT_WRITEFUNCTION, on_body);
    curl_easy_setopt(t.curl, CURLOPT_WRITEDATA, &t);
    curl_easy_setopt(t.curl, CURLOPT_HEADERFUNCTION, on_header);
    curl_easy_setopt(t.curl, CURLOPT_HEADERDATA, &t);
    curl_easy_setopt(t.curl, CURLOPT_XFERINFOFUNCTION, on_wait);
    curl_easy_setopt(t.curl, CURLOPT_XFERINFODATA, &t);
    curl_easy_setopt(t.curl, CURLOPT_NOPROGRESS, 0L);
    const CURLcode result = curl_easy_perform(t.curl);
    long status = 0;
    curl_easy_getinfo(t.curl, CURLINFO_RESPONSE_CODE, &status);
    response->status = (int) status;
    if (!status) response->error = (int) result;
    curl_slist_free_all(headers);
    curl_easy_cleanup(t.curl);
    return result == CURLE_OK;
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
