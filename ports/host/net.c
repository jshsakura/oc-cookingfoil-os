/* The PC's side of port_net.h: the network is already there, HTTP is libcurl. */
#include <curl/curl.h>
#include <pthread.h>
#include <string.h>
#include <strings.h>

#include "port_blue.h"
#include "port_net.h"

/* The PC keeps its own time. */
bool port_blue_has(void) { return false; }
const char *port_blue_name(void) { return "CookingFoil-PC"; }
bool port_blue_paired(void) { return false; }
void port_blue_forget(void) {}
bool port_blue_begin(bool pairing) { (void) pairing; return false; }
void port_blue_end(void) {}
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
    if (status != 200 || !t->request->sink) return n;
    if (t->request->stop && t->request->stop(t->request->ctx)) return 0;
    return t->request->sink(t->request->ctx, (const uint8_t *) data, n) ? n : 0;
}

static size_t on_header(char *data, size_t size, size_t count, void *ctx)
{
    transfer_t *t = ctx;
    const size_t n = size * count;
    const struct { const char *name; char *out; size_t size; } take[2] = {
        {"date:", t->response->date, sizeof t->response->date}, {"etag:", t->response->etag, sizeof t->response->etag}};
    for (int i = 0; i < 2; i++) {
        if (n <= 6 || strncasecmp(data, take[i].name, 5)) continue;
        size_t from = 5, to = n;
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
    curl_slist_free_all(headers);
    curl_easy_cleanup(t.curl);
    return result == CURLE_OK;
}
