/*
 * The network, the hub and the store: one thread that does the slow work, and a state the
 * interface reads under a lock. The interface asks by setting what it wants; the thread
 * brings the world to it. The lock is never held across the network or a file write.
 */
#include <dirent.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "hub_art.h"
#include "slow.h"
#include "port_blue.h"
#include "card.h"
#include "hub_chat.h"
#include "hub_speak.h"
#include "hub_voice.h"
#include "hub_about.h"
#include "hub_internal.h"
#include "net_console.h"
#include "rom.h"
#include "widget_net.h"

#ifndef FOIL_PAIR_POLL_MS
#define FOIL_PAIR_POLL_MS 3000
#endif
#define TICK_US 50000
/* Between two blocks of a game being packed: enough for everything below this thread. */
#define PACK_US 10000
#define RETRY_US (30 * 1000000LL)
/* With someone waiting for the network it is looked for this often. */
#define EAGER_US (5 * 1000000LL)
/* A call to foil_net_use() after this long without one is a new wish, not the same one going on. */
#define WISH_US (2 * 1000000LL)
/* Weaker than this a network is taken only when there is no better one, in dBm. */
#define WEAK (-78)
#ifndef FOIL_NET_IDLE_MS
#define FOIL_NET_IDLE_MS 30000
#endif
#define IDLE_US (FOIL_NET_IDLE_MS * 1000LL)
/* Online by itself: for this long, this often, and until the clock has been set more often. */
#define PEEK_US (20 * 1000000LL)
#define PEEK_EVERY_US (3 * 3600 * 1000000LL)
#define CLOCK_EVERY_US (5 * 60 * 1000000LL)
#define CLOCK_SET 1735689600 /* 2025; a clock before this was never set */
#define PAIR_LIMIT_S (10 * 60)
#define PAIR_MISSES 5
#define ANSWER_MAX (1 << 20)

/* ------------------------------------------------------------------ what is saved */

static void conf_path(char *out, size_t size) { snprintf(out, size, "%s/config/net.conf", port_home_dir()); }

/* One line per value, so a value can hold anything but a line break. */
void keep(char *out, size_t size, const char *value)
{
    snprintf(out, size, "%s", value ? value : "");
    out[strcspn(out, "\r\n")] = 0;
}

static void load(saved_t *s)
{
    char path[200], line[200];
    conf_path(path, sizeof path);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = 0;
        if (!strcmp(line, "wifi")) keep(s->wifi, sizeof s->wifi, eq);
        else if (!strcmp(line, "password")) keep(s->password, sizeof s->password, eq);
        else if (!strcmp(line, "hub")) keep(s->hub, sizeof s->hub, eq);
        else if (!strcmp(line, "device")) keep(s->device, sizeof s->device, eq);
        else if (!strcmp(line, "secret")) keep(s->secret, sizeof s->secret, eq);
        else if (!strcmp(line, "token")) keep(s->token, sizeof s->token, eq);
        else if (!strcmp(line, "platform")) keep(s->platform, sizeof s->platform, eq);
        else for (int i = 0; i < FOIL_SPOTS - 1; i++) {
            char name[16];
            snprintf(name, sizeof name, "wifi%d", i + 2);
            if (!strcmp(line, name)) keep(s->others[i].wifi, sizeof s->others[i].wifi, eq);
            snprintf(name, sizeof name, "password%d", i + 2);
            if (!strcmp(line, name)) keep(s->others[i].password, sizeof s->others[i].password, eq);
        }
    }
    fclose(f);
}

static void save(const saved_t *s)
{
    char path[200], text[1200];
    conf_path(path, sizeof path);
    int n = snprintf(text, sizeof text, "wifi=%s\npassword=%s\nhub=%s\ndevice=%s\nsecret=%s\ntoken=%s\nplatform=%s\n",
                           s->wifi, s->password, s->hub, s->device, s->secret, s->token, s->platform);
    for (int i = 0; i < FOIL_SPOTS - 1 && s->others[i].wifi[0]; i++)
        n += snprintf(text + n, sizeof text - (size_t) n, "wifi%d=%s\npassword%d=%s\n", i + 2, s->others[i].wifi, i + 2, s->others[i].password);
    foil_write_file(path, text, (size_t) n);
}

static void save_if_changed(void)
{
    saved_t copy;
    lock();
    const bool changed = net.unsaved;
    net.unsaved = false;
    copy = net.saved;
    unlock();
    if (changed) save(&copy);
}

static void make_key(char *out)
{
    uint8_t raw[32];
    port_random(raw, sizeof raw);
    for (int i = 0; i < 32; i++) snprintf(out + i * 2, 3, "%02X", raw[i]);
}

hub_net_t net = {.lock = PTHREAD_MUTEX_INITIALIZER, .getting = -1};

/* ------------------------------------------------------------------ talking to the hub */

/* Seconds since 1970 from "Sat, 26 Dec 2026 04:52:14 GMT", or 0. */
static int64_t http_date(const char *text)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    int day, year, hour, minute, second;
    char name[4] = "";
    if (sscanf(text, "%*3s, %d %3s %d %d:%d:%d", &day, name, &year, &hour, &minute, &second) != 6) return 0;
    const char *at = strstr(months, name);
    if (!at || strlen(name) != 3 || year < 1970) return 0;
    const int month = (int) (at - months) / 3 + 1;
    const int y = year - (month <= 2);
    const int yoe = y % 400, doy = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + day - 1;
    const int64_t days = (int64_t) (y / 400) * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

/* A bare address gets a scheme: a box at home speaks plain HTTP, a domain name HTTPS. */
static void base_url(const char *address, char *out, size_t size)
{
    const char *scheme = "";
    if (!strstr(address, "://")) {
        const size_t n = strlen(address);
        const bool local = isdigit((unsigned char) address[0]) || strchr(address, ':') || !strchr(address, '.') ||
                           (n > 6 && !strcasecmp(address + n - 6, ".local"));
        scheme = local ? "http://" : "https://";
    }
    snprintf(out, size, "%s%s", scheme, address);
    for (size_t n = strlen(out); n && out[n - 1] == '/'; n--) out[n - 1] = 0;
}

bool collect(void *ctx, const uint8_t *data, size_t size)
{
    answer_t *a = ctx;
    if (a->length + size + 1 > a->room) {
        size_t room = a->room ? a->room * 2 : 16 * 1024;
        while (room < a->length + size + 1) room *= 2;
        if (room > ANSWER_MAX) return false;
        char *grown = realloc(a->text, room);
        if (!grown) return false;
        a->text = grown;
        a->room = room;
    }
    memcpy(a->text + a->length, data, size);
    a->length += size;
    a->text[a->length] = 0;
    return true;
}

call_t call_now(void)
{
    call_t c;
    lock();
    c.epoch = net.epoch;
    base_url(net.saved.hub, c.base, sizeof c.base);
    keep(c.device, sizeof c.device, net.saved.device);
    keep(c.secret, sizeof c.secret, net.saved.secret);
    keep(c.token, sizeof c.token, net.saved.token);
    unlock();
    return c;
}

bool stop_stale(void *ctx)
{
    const answer_t *a = ctx;
    lock();
    const bool old = a->epoch != net.epoch;
    unlock();
    return old;
}

/* One request with this device's headers. The HTTP status, or 0 when there was no answer. */
/* A file is worth more patience than an answer: a weak network is often silent for longer than the usual wait, and going
 * on anew takes as long again. */
#define FILE_WAIT_MS 25000
static int exchange(const call_t *c, const char *method, const char *path, const hub_body_t *body, char *etag, uint32_t from, int *said,
                    bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx)
{
    char url[400], device[90], token[120], secret[90], type[60], known[ETAG_MAX + 20], range[40];
    snprintf(url, sizeof url, "%s%s", c->base, path);
    const char *headers[9];
    int n = 0;
    headers[n++] = foil_settings.lang ? "Accept-Language: en" : "Accept-Language: ko";
    if (body) {
        snprintf(type, sizeof type, "Content-Type: %s", body->type);
        headers[n++] = type;
    }
    snprintf(device, sizeof device, "X-Device-Key: %s", c->device);
    headers[n++] = device;
    if (c->token[0]) {
        snprintf(token, sizeof token, "X-Access-Key: %s", c->token);
        headers[n++] = token;
    } else {
        snprintf(secret, sizeof secret, "X-Pair-Secret: %s", c->secret);
        headers[n++] = secret;
    }
    if (etag && etag[0]) {
        /* The rest of a file is only wanted while it is still that file; another one comes whole. */
        snprintf(known, sizeof known, "%s: %s", from ? "If-Range" : "If-None-Match", etag);
        headers[n++] = known;
    }
    if (from) {
        snprintf(range, sizeof range, "Range: bytes=%lu-", (unsigned long) from);
        headers[n++] = range;
    }
    /* How fast this device is in the hand, with the question that is asked now and then anyway. */
    static const char PACE[] = "X-Device-Pace: ";
    static FOIL_FAR char pace[700];
    if (!body && !from && !strcmp(path, "/api/homebrew")) {
        memcpy(pace, PACE, sizeof PACE);
        foil_slow_words(pace + sizeof PACE - 1, sizeof pace - sizeof PACE + 1);
        if (pace[sizeof PACE - 1]) headers[n++] = pace;
    }
    headers[n] = NULL;
    const port_http_request_t request = {.method = method, .url = url, .headers = headers, .body = body ? body->data : NULL,
                                         .size = body ? body->size : 0,
                                         .wait_ms = body ? body->wait_ms : said ? FILE_WAIT_MS : 0,
                                         .sink = sink, .stop = stop, .ctx = ctx};
    port_http_response_t response = {0};
    const bool whole = port_http(&request, &response);
    if (said) *said = response.status;
    const int64_t when = http_date(response.date);
    if (when) port_clock_set(when);
    /* Whoever goes on later has to know what the first part was a part of. */
    if (etag && (whole || said) && response.status == 200) snprintf(etag, ETAG_MAX, "%s", response.etag);
    return whole ? response.status : 0;
}

int hub_send(const call_t *c, const char *method, const char *path, const hub_body_t *body,
             bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx)
{
    return exchange(c, method, path, body, NULL, 0, NULL, sink, stop, ctx);
}

int hub_get_newer(const call_t *c, const char *path, char etag[ETAG_MAX], bool (*sink)(void *, const uint8_t *, size_t),
                  bool (*stop)(void *), void *ctx)
{
    return exchange(c, "GET", path, NULL, etag, 0, NULL, sink, stop, ctx);
}

int hub_get_from(const call_t *c, const char *path, uint32_t from, char *etag, int *said, bool (*sink)(void *, const uint8_t *, size_t),
                 bool (*stop)(void *), void *ctx)
{
    return exchange(c, "GET", path, NULL, etag, from, said, sink, stop, ctx);
}

int hub_call(const call_t *c, const char *method, const char *path, const char *body,
             bool (*sink)(void *, const uint8_t *, size_t), bool (*stop)(void *), void *ctx)
{
    const hub_body_t json = {.data = body, .size = body ? strlen(body) : 0, .type = "application/json"};
    return hub_send(c, method, path, body ? &json : NULL, sink, stop, ctx);
}

void say(const char *message) { keep(net.error, sizeof net.error, message); }

/* Only ever called with the lock held. */
void hub_fails(foil_hub_state_t state, const char *message)
{
    net.hub = state;
    if (state == FOIL_HUB_UNREACHABLE) net.check_at = port_us() + RETRY_US;
    say(message);
}

void refused(int status)
{
    if (status == 401 || status == 403 || status == 409) hub_fails(FOIL_HUB_DENIED, SAY_DENIED);
    else if (status == 429) hub_fails(FOIL_HUB_UNREACHABLE, SAY_BUSY);
    else if (status == 404) hub_fails(FOIL_HUB_UNREACHABLE, "Device pairing is off on the hub.");
    else hub_fails(FOIL_HUB_UNREACHABLE, status ? SAY_BROKEN : SAY_UNREACHABLE);
}

/* The answer to a pairing request or to a poll. Lock held. */
static void pairing_answer(const char *json, int64_t now)
{
    char status[16], link[256], code[16], token[96];
    foil_json_string(foil_json_member(json, "status"), status, sizeof status);
    foil_json_string(foil_json_member(json, "accessKey"), token, sizeof token);
    foil_json_string(foil_json_member(json, "pairUrl"), link, sizeof link);
    foil_json_string(foil_json_member(json, "pairCode"), code, sizeof code);
    if (!strcmp(status, "approved")) {
        if (token[0]) {
            keep(net.saved.token, sizeof net.saved.token, token);
            keep(net.saved.platform, sizeof net.saved.platform, PLATFORM);
            net.unsaved = true;
            net.hub = FOIL_HUB_READY;
            net.pair_qr[0] = net.pair_code[0] = 0;
            net.list_wanted = true;
            net.store = FOIL_STORE_LOADING;
        } else {
            /* Approved before and the key is gone: the next poll is answered with a new QR. */
            net.hub = FOIL_HUB_ASKING;
        }
    } else if (!strcmp(status, "pending")) {
        if (!link[0]) {
            hub_fails(FOIL_HUB_UNREACHABLE, SAY_BROKEN);
            return;
        }
        if (net.hub != FOIL_HUB_WAITING) net.pair_until = now + PAIR_LIMIT_S * 1000000LL;
        keep(net.pair_qr, sizeof net.pair_qr, link);
        keep(net.pair_code, sizeof net.pair_code, code);
        net.hub = FOIL_HUB_WAITING;
    } else {
        hub_fails(FOIL_HUB_UNREACHABLE, SAY_BROKEN);
    }
}

static void pair_request(void)
{
    const call_t c = call_now();
    char body[320];
    snprintf(body, sizeof body, "{\"deviceKey\":\"%s\",\"pairSecret\":\"%s\",\"platform\":\"" PLATFORM "\",\"label\":\"%s\"}", c.device, c.secret,
             port_setup_name());
    answer_t a = {.epoch = c.epoch};
    const int status = hub_call(&c, "POST", "/api/pair/request", body, collect, stop_stale, &a);
    lock();
    if (c.epoch == net.epoch) {
        const int64_t now = port_us();
        if (status == 200 && a.text) pairing_answer(a.text, now);
        else refused(status);
        net.poll_at = now + FOIL_PAIR_POLL_MS * 1000LL;
        net.misses = 0;
    }
    unlock();
    free(a.text);
}

static void pair_poll(void)
{
    const call_t c = call_now();
    char path[120];
    snprintf(path, sizeof path, "/api/pair/status?deviceKey=%s", c.device);
    answer_t a = {.epoch = c.epoch};
    const int status = hub_call(&c, "GET", path, NULL, collect, stop_stale, &a);
    lock();
    if (c.epoch == net.epoch) {
        const int64_t now = port_us();
        net.poll_at = now + FOIL_PAIR_POLL_MS * 1000LL;
        if (status == 200 && a.text) {
            net.misses = 0;
            pairing_answer(a.text, now);
        } else if (status == 403 || status == 409) {
            refused(status);
        } else if (status != 429 && ++net.misses >= PAIR_MISSES) {
            refused(status);
        }
    }
    unlock();
    free(a.text);
}

/* Is the saved token still good? Also the first answer after joining, which sets the clock. */
static void check(void)
{
    const call_t c = call_now();
    answer_t a = {.epoch = c.epoch};
    const int status = hub_call(&c, "GET", "/api/session", NULL, collect, stop_stale, &a);
    lock();
    if (c.epoch == net.epoch) {
        if (status == 200) {
            if (net.hub != FOIL_HUB_READY) net.error[0] = 0;
            net.hub = FOIL_HUB_READY;
        } else {
            refused(status);
        }
        net.check_at = port_us() + RETRY_US;
    }
    unlock();
    free(a.text);
}

/* ------------------------------------------------------------------ the thread */

/* Lock held. Whether the radio stays off because nobody needs it. */
static bool doze(int64_t now, bool plugged)
{
    const int mode = foil_settings.wifi;
    const bool awake = mode == FOIL_WIFI_STAYS || (mode == FOIL_WIFI_SAVES && plugged);
    if (!net.saved.wifi[0]) return net.dozing = false;
    if (mode == FOIL_WIFI_NEVER) return net.dozing = true;
    if (net.dozing && (awake || now >= net.wake_at)) {
        net.dozing = false;
        net.rejoin = true;
        net.used_at = now - IDLE_US + PEEK_US;
    } else if (!net.dozing && !awake && now - net.used_at >= IDLE_US) {
        net.dozing = true;
        net.wake_at = now + (time(NULL) < CLOCK_SET ? CLOCK_EVERY_US : PEEK_EVERY_US);
    }
    return net.dozing;
}

/* Lock held. How many networks there are besides the one in use. */
static int others(void)
{
    int n = 0;
    while (n < FOIL_SPOTS - 1 && net.saved.others[n].wifi[0]) n++;
    return n;
}

/* Lock held. Takes the one at `i` out of the others. */
static spot_t take_other(int i)
{
    const spot_t out = net.saved.others[i];
    memmove(&net.saved.others[i], &net.saved.others[i + 1], (size_t) (FOIL_SPOTS - 2 - i) * sizeof(spot_t));
    memset(&net.saved.others[FOIL_SPOTS - 2], 0, sizeof(spot_t));
    return out;
}

static void use_spot(const spot_t *s)
{
    keep(net.saved.wifi, sizeof net.saved.wifi, s->wifi);
    keep(net.saved.password, sizeof net.saved.password, s->password);
}

static spot_t spot_now(void)
{
    spot_t s;
    keep(s.wifi, sizeof s.wifi, net.saved.wifi);
    keep(s.password, sizeof s.password, net.saved.password);
    return s;
}

/* Lock held. The next one gets its turn, and the one that did not come goes to the end. */
static void next_spot(void)
{
    const int n = others();
    if (!n) return;
    const spot_t before = spot_now(), next = take_other(0);
    net.saved.others[n - 1] = before;
    use_spot(&next);
    net.turned = true;
}

/* Listens for the saved networks and puts the ones that are here first, in the order they had: the last one used stays
 * the first choice, and a phone's hotspot does not win over home by lying closer. So nobody waits for one that is not
 * here. `failed`: the first one was just tried in vain, and `held`: it had been joined until then. False when there is
 * nothing to join. */
static bool find_spots(bool quick, bool failed, bool held)
{
    char names[FOIL_SPOTS][33];
    int8_t signal[FOIL_SPOTS] = {0};
    bool veiled = false;
    lock();
    if (failed && !held) next_spot();
    const int count = 1 + others();
    keep(names[0], sizeof names[0], net.saved.wifi);
    for (int i = 1; i < count; i++) keep(names[i], sizeof names[i], net.saved.others[i - 1].wifi);
    unlock();

    /* Where the first one was the last time takes a moment; mostly that is all. */
    const bool there = quick && port_wifi_listen(names, 1, signal, &veiled, PORT_LISTEN_THERE) && signal[0] && signal[0] >= WEAK;
    bool heard = there || port_wifi_listen(names, count, signal, &veiled, PORT_LISTEN_ROUND);
    bool any = false;
    for (int i = 0; i < count; i++) any |= signal[i] != 0;
    /* A short listen misses a faint one, or one that answers late. */
    if (heard && !any) heard = port_wifi_listen(names, count, signal, &veiled, PORT_LISTEN_LONG);

    lock();
    /* Picked by hand meanwhile: that goes first. */
    if (net.rejoin) {
        unlock();
        return false;
    }
    int found = 0;
    for (int strong = 0; strong < 2; strong++) {
        for (int i = count - 1; i >= 0; i--) {
            if (!signal[i] || (signal[i] >= WEAK) != strong) continue;
            found++;
            for (int k = others() - 1; k >= 0; k--) {
                if (strcmp(net.saved.others[k].wifi, names[i])) continue;
                const spot_t before = spot_now(), next = take_other(k);
                memmove(&net.saved.others[1], &net.saved.others[0], (FOIL_SPOTS - 2) * sizeof(spot_t));
                net.saved.others[0] = before;
                use_spot(&next);
                net.turned = true;
                break;
            }
        }
    }
    net.tried = 0;
    net.listened = !there; /* if it does not work out after all, everything is listened to */
    /* One that hides its name is only found by asking for it. */
    const bool blind = !heard || veiled;
    if (blind && !found && failed && held) next_spot();
    net.more = !blind ? found - 1 : failed && others() ? others() - 1 : others();
    net.nowhere = heard && !veiled && !found;
    if (net.nowhere) net.more = 0, net.join_failed = true;
    const bool join = !net.nowhere;
    unlock();
    return join;
}

static void step_wifi(int64_t now, bool blue)
{
    port_setup_form_t form;
    char wifi[33], password[65], hub[128];
    lock();
    const bool wanted = net.setup_wanted, open = net.setup_open;
    keep(hub, sizeof hub, net.saved.hub);
    keep(wifi, sizeof wifi, net.saved.wifi);
    unlock();

    if (wanted && !open) {
        const bool up = port_setup_begin(hub, wifi);
        lock();
        net.setup_open = up;
        if (!up) net.setup_wanted = false, net.setup_failed = true;
        unlock();
        return;
    }
    if (wanted && port_setup_submitted(&form)) {
        if (form.hub[0]) foil_hub_set_address(form.hub);
        /* Without a network in it the form was for the hub alone: the one that is saved stays. */
        if (form.wifi[0]) foil_net_join(form.wifi, form.password);
        else foil_wifi_setup_end();
        /* The phone is still reading the answer. */
        usleep(1500000);
        return;
    }
    if (!wanted && open) {
        port_setup_end();
        lock();
        net.setup_open = false;
        net.rejoin = true;
        unlock();
        return;
    }
    if (wanted || port_wifi_fixed_name()) return;

    /* A lost clock is worth a try every time the screen comes on. */
    static bool plugged;
    static int64_t looked_at;
    const bool lost = time(NULL) < CLOCK_SET;
    if (now - looked_at > 1000000 || !looked_at) plugged = port_external_power(), looked_at = now;
    lock();
    /* A board that holds everything at once lets go of nothing. */
    const bool rest = (net.rest_wanted || blue) && !port_blue_shares(), resting = net.resting;
    net.resting = rest;
    if (resting && !rest) {
        /* What was off for a game or for the night comes back only for someone who needs it. */
        if (net.dozing && lost) net.wake_at = now;
        else if (!net.dozing) net.rejoin = true;
    }
    unlock();
    if (rest) {
        if (!resting) port_wifi_leave();
        return;
    }

    lock();
    const bool off = doze(now, plugged);
    unlock();
    if (off) {
        if (port_wifi_state() != PORT_WIFI_OFF) port_wifi_leave();
        return;
    }

    lock();
    const bool rejoin = net.rejoin;
    net.rejoin = false;
    const port_wifi_state_t state = rejoin ? PORT_WIFI_JOINING : net.nowhere ? PORT_WIFI_FAILED : port_wifi_state();
    bool again = rejoin, find = false, quick = false, failed = false;
    if (rejoin) {
        net.tried = net.more = 0;
        net.listened = net.nowhere = false;
        find = quick = !net.fresh; /* one asked for by hand is simply joined */
    }
    if (state == PORT_WIFI_UP) {
        net.join_failed = net.fresh = false;
        net.tried = net.more = 0;
        net.listened = false;
        net.held = true;
        if (net.turned) net.unsaved = true, net.turned = false; /* the next start begins with the one that worked */
    }
    if (state == PORT_WIFI_FAILED) {
        const bool alone = net.fresh && !others(); /* a wrong password, most likely */
        if (net.fresh) keep(net.missed, sizeof net.missed, net.saved.wifi), net.fresh = false;
        if (!net.listened && !alone) {
            again = find = failed = true;
        } else if (net.tried < net.more) {
            net.tried++;
            next_spot();
            again = true;
        } else {
            /* None of them is here. They all get another turn later. */
            net.listened = net.join_failed = true;
            if (now >= net.join_at) again = find = true;
        }
    }
    if (again) net.join_at = now + RETRY_US, net.tried_at = now;
    const bool held = net.held;
    if (again) net.held = false;
    const bool any = net.saved.wifi[0] != 0;
    unlock();

    if (rejoin) port_wifi_leave();
    if (find && any && !find_spots(quick, failed, held)) {
        port_wifi_leave(); /* nothing to join: the radio rests until the next look */
        return;
    }
    lock();
    keep(wifi, sizeof wifi, net.saved.wifi);
    keep(password, sizeof password, net.saved.password);
    unlock();
    if (again && wifi[0]) port_wifi_join(wifi, password);
}

enum { SEEN_MAX = 20 };
static FOIL_FAR struct {
    foil_look_t state;
    bool wanted;
    int count;
    port_wifi_seen_t seen[SEEN_MAX];
} look; /* under the net's lock */

static void step_look(void)
{
    static FOIL_FAR port_wifi_seen_t seen[SEEN_MAX]; /* only the net's thread */
    lock();
    const bool wanted = look.wanted && !net.setup_wanted && !net.setup_open && !net.resting;
    if (wanted) look.wanted = false;
    unlock();
    if (!wanted) return;
    const bool was_up = port_wifi_state() == PORT_WIFI_UP;
    const int count = port_wifi_look(seen, SEEN_MAX);
    lock();
    look.state = count < 0 ? FOIL_LOOK_FAILED : FOIL_LOOK_DONE;
    look.count = count < 0 ? 0 : count;
    memcpy(look.seen, seen, sizeof seen);
    const bool saved = net.saved.wifi[0] != 0;
    if (!was_up && saved) net.rejoin = true;
    unlock();
    if (!was_up && !saved) port_wifi_leave(); /* there is none to join: the radio rests until one is chosen */
}

void foil_wifi_look(void)
{
    lock();
    look.wanted = true;
    look.state = FOIL_LOOK_BUSY;
    unlock();
}

foil_look_t foil_wifi_looking(void)
{
    lock();
    const foil_look_t state = look.state;
    unlock();
    return state;
}

int foil_wifi_seen_count(void)
{
    lock();
    const int count = look.count;
    unlock();
    return count;
}

bool foil_wifi_seen(int index, char name[33], int *strength, bool *locked)
{
    lock();
    const bool there = index >= 0 && index < look.count;
    if (there) {
        keep(name, 33, look.seen[index].name);
        *strength = look.seen[index].strength;
        *locked = look.seen[index].locked;
    }
    unlock();
    return there;
}

#define COMING_US 15000000LL
#define SPOT_US 6000000LL /* and for each other network that may have to be tried first */

bool hub_coming(int64_t since, const char **why)
{
    foil_net_use();
    const foil_wifi_state_t wifi = foil_wifi_state();
    lock();
    const bool paired = net.saved.token[0] != 0, ready = wifi == FOIL_WIFI_UP && paired && net.hub == FOIL_HUB_READY;
    /* A network that failed is tried again on its own. */
    const bool comes = wifi == FOIL_WIFI_JOINING || wifi == FOIL_WIFI_FAILED || (wifi == FOIL_WIFI_UP && paired && net.hub == FOIL_HUB_UNREACHABLE);
    const bool wait = !ready && comes && port_us() - since < COMING_US + others() * SPOT_US;
    if (wait && wifi == FOIL_WIFI_UP && net.check_at > port_us() + 2000000) net.check_at = port_us() + 2000000;
    unlock();
    *why = ready ? NULL : wifi == FOIL_WIFI_UP ? SAY_UNREACHABLE : SAY_OFFLINE;
    return wait;
}

static void step_hub(int64_t now)
{
    const foil_wifi_state_t wifi = foil_wifi_state();
    const bool online = wifi == FOIL_WIFI_UP;
    lock();
    const bool paired = net.saved.token[0] != 0;
    const bool pair = online && net.pair_wanted;
    if (pair) net.pair_wanted = false;
    /* Offline while the network is still coming up is a wait, not a failure. */
    if (net.pair_wanted && wifi != FOIL_WIFI_JOINING) {
        net.pair_wanted = false;
        hub_fails(FOIL_HUB_UNREACHABLE, SAY_OFFLINE);
    }
    bool poll = online && !paired && (net.hub == FOIL_HUB_WAITING || net.hub == FOIL_HUB_ASKING) &&
                !net.pair_wanted && !pair && now >= net.poll_at;
    /* Asking is bounded too: a hub that says "approved" but hands no token must not loop. */
    if ((net.hub == FOIL_HUB_WAITING || net.hub == FOIL_HUB_ASKING) && now >= net.pair_until) {
        net.pair_qr[0] = net.pair_code[0] = 0;
        hub_fails(FOIL_HUB_NONE, "Pairing timed out. Please try again.");
        poll = false;
    }
    /* Once after joining, and again from time to time while the hub does not answer. */
    if (!online) net.check_wanted = true;
    const bool verify = online && paired && (net.check_wanted || (net.hub == FOIL_HUB_UNREACHABLE && now >= net.check_at));
    if (verify) net.check_wanted = false;
    unlock();

    if (pair && paired) check();
    else if (pair) pair_request();
    else if (poll) pair_poll();
    else if (verify) check();
}

static void *work(void *unused)
{
    (void) unused;
    for (;;) {
        const bool blue = blue_wants_radio(port_us());
        step_wifi(port_us(), blue);
        step_look();
        if (blue) step_blue(port_us());
        save_if_changed();
        step_hub(port_us());
        save_if_changed();
        step_store();
        step_update();
        step_about();
        step_voice();
        step_chat();
        step_speak();
        if (foil_store_getting() < 0) step_weather();
#ifdef FOIL_TABLET
        if (foil_store_getting() < 0) step_rows();
        if (foil_store_getting() < 0) step_feed();
#endif
        /* Posters come last and one at a time, so they never hold up anything asked for. */
        if (foil_store_getting() < 0) step_art();
        /* And packing only fills the time nobody wants. */
        usleep(foil_store_getting() < 0 && foil_shrink_step() ? PACK_US : TICK_US);
    }
    return NULL;
}

/* ------------------------------------------------------------------ what the interface calls */

void foil_net_start(void)
{
    lock();
    if (net.started) {
        unlock();
        return;
    }
    net.started = true;
    foil_widget_net_start();
    load(&net.saved);
    /* A key the hub may know as something else is of no use for pairing again. */
    if (strlen(net.saved.device) != 64 || (!net.saved.token[0] && !net.saved.platform[0])) make_key(net.saved.device), net.unsaved = true;
    if (strlen(net.saved.secret) != 64) make_key(net.saved.secret), net.unsaved = true;
    net.rejoin = true;
    net.used_at = port_us();
    if (net.saved.token[0] && net.saved.hub[0]) net.hub = FOIL_HUB_READY;
    net.check_wanted = true;
    unlock();
    foil_games_halves(false);
    if (!port_net_spawn(work)) {
        lock();
        say("The network did not start. Please restart the device.");
        unlock();
    }
}

void foil_net_use(void)
{
    lock();
    const int64_t now = port_us();
    const bool wish = now - net.used_at > WISH_US;
    net.used_at = now;
    if (foil_settings.wifi != FOIL_WIFI_NEVER && (net.dozing || (wish && net.join_failed))) {
        net.dozing = net.join_failed = false;
        net.rejoin = true;
    } else if (net.join_failed && net.join_at > net.tried_at + EAGER_US) {
        net.join_at = net.tried_at + EAGER_US;
    }
    unlock();
}

foil_wifi_state_t foil_wifi_state(void)
{
    const char *fixed = port_wifi_fixed_name();
    lock();
    const bool setup = net.setup_wanted, saved = net.saved.wifi[0] != 0, failed = net.join_failed, rejoin = net.rejoin, setup_failed = net.setup_failed, dozing = net.dozing, more = !net.listened || net.tried < net.more;
    unlock();
    if (setup) return FOIL_WIFI_SETUP;
    if (setup_failed) return FOIL_WIFI_FAILED;
    if (fixed) return FOIL_WIFI_UP;
    if (!saved) return FOIL_WIFI_NONE;
    if (foil_settings.wifi == FOIL_WIFI_NEVER) return FOIL_WIFI_OFF;
    if (dozing) return FOIL_WIFI_ASLEEP;
    if (rejoin) return FOIL_WIFI_JOINING;
    const port_wifi_state_t state = port_wifi_state();
    if (state == PORT_WIFI_UP) return FOIL_WIFI_UP;
    return failed || (state == PORT_WIFI_FAILED && !more) ? FOIL_WIFI_FAILED : FOIL_WIFI_JOINING;
}

/* Gives the interface its own copy, so the thread may change the original at any time. */
static const char *lend(char *out, size_t size, const char *value)
{
    lock();
    keep(out, size, value);
    unlock();
    return out;
}

const char *foil_wifi_name(void)
{
    static char out[33];
    const char *fixed = port_wifi_fixed_name();
    return fixed ? fixed : lend(out, sizeof out, net.saved.wifi);
}

void foil_wifi_setup_begin(void)
{
    lock();
    net.setup_wanted = true;
    net.setup_failed = false;
    interrupt();
    unlock();
}

void foil_wifi_setup_end(void)
{
    lock();
    net.setup_wanted = false;
    unlock();
}

const char *foil_wifi_setup_qr(void)
{
    static char out[80];
    snprintf(out, sizeof out, "WIFI:T:WPA;S:%s;P:%s;;", port_setup_name(), port_setup_key());
    return out;
}

const char *foil_wifi_setup_name(void) { return port_setup_name(); }

const char *foil_wifi_setup_key(void) { return port_setup_key(); }

const char *foil_wifi_setup_page(void) { return port_setup_page(); }

int foil_wifi_spots(void)
{
    lock();
    const int n = net.saved.wifi[0] ? 1 + others() : 0;
    unlock();
    return n;
}

bool foil_wifi_spot(int index, char name[33])
{
    lock();
    const bool there = index >= 0 && net.saved.wifi[0] && index <= others();
    keep(name, 33, !there ? "" : index ? net.saved.others[index - 1].wifi : net.saved.wifi);
    unlock();
    return there;
}

const char *foil_wifi_missed(void)
{
    static char out[33];
    return lend(out, sizeof out, net.missed);
}

void foil_wifi_drop(const char *name)
{
    lock();
    for (int i = others() - 1; i >= 0; i--) {
        if (!strcmp(net.saved.others[i].wifi, name)) take_other(i), net.unsaved = true;
    }
    if (net.saved.wifi[0] && !strcmp(net.saved.wifi, name)) {
        const spot_t next = take_other(0); /* nothing, when it was the only one */
        use_spot(&next);
        net.unsaved = net.rejoin = true;
        net.join_failed = net.fresh = false;
        interrupt();
    }
    if (!strcmp(net.missed, name)) net.missed[0] = 0;
    unlock();
}

void foil_wifi_forget(void)
{
    char name[33];
    if (foil_wifi_spot(0, name)) foil_wifi_drop(name);
}

bool foil_net_rest(bool rest)
{
    lock();
    const bool before = net.rest_wanted;
    net.rest_wanted = rest;
    unlock();
    return before;
}

void foil_net_join(const char *name, const char *password)
{
    spot_t asked;
    keep(asked.wifi, sizeof asked.wifi, name);
    keep(asked.password, sizeof asked.password, password);
    if (!asked.wifi[0]) {
        foil_wifi_setup_end();
        foil_wifi_forget();
        return;
    }
    lock();
    spot_t known = spot_now();
    const bool same = !strcmp(known.wifi, asked.wifi);
    for (int i = others() - 1; !same && i >= 0; i--) {
        if (strcmp(net.saved.others[i].wifi, asked.wifi)) continue;
        const spot_t kept = take_other(i);
        if (!asked.password[0]) keep(asked.password, sizeof asked.password, kept.password);
    }
    if (same && !asked.password[0]) keep(asked.password, sizeof asked.password, known.password);
    if (!same && known.wifi[0]) {
        /* The one until now is the first to be tried when this one is not there. */
        memmove(&net.saved.others[1], &net.saved.others[0], (FOIL_SPOTS - 2) * sizeof(spot_t));
        net.saved.others[0] = known;
    }
    use_spot(&asked);
    net.fresh = true;
    net.missed[0] = 0;
    net.unsaved = true;
    net.setup_wanted = false;
    net.rejoin = true;
    net.join_failed = net.dozing = false;
    net.used_at = port_us();
    net.check_wanted = true;
    interrupt();
    unlock();
}

foil_hub_state_t foil_hub_state(void)
{
    lock();
    const foil_hub_state_t state = net.hub;
    unlock();
    return state;
}

const char *foil_hub_address(void)
{
    static char out[128];
    return lend(out, sizeof out, net.saved.hub);
}

/* Lock held. A token is only ever sent to the hub that issued it. */
static void drop_pairing(void)
{
    net.epoch++;
    net.saved.token[0] = 0;
    if (!net.saved.platform[0]) make_key(net.saved.device);
    make_key(net.saved.secret);
    net.unsaved = true;
    net.hub = FOIL_HUB_NONE;
    net.pair_wanted = net.list_wanted = false;
    net.pair_qr[0] = net.pair_code[0] = net.error[0] = 0;
    net.store = FOIL_STORE_IDLE;
    net.count = 0;
    forget_lists();
    interrupt();
}

void foil_hub_set_address(const char *address)
{
    char clean[128];
    while (*address == ' ') address++;
    keep(clean, sizeof clean, address);
    for (size_t n = strlen(clean); n && (clean[n - 1] == ' ' || clean[n - 1] == '/'); n--) clean[n - 1] = 0;
    /* It goes into a URL: a space or a quote cannot be part of one. */
    if (strpbrk(clean, " \"\\")) clean[0] = 0;
    lock();
    if (strcmp(clean, net.saved.hub)) {
        keep(net.saved.hub, sizeof net.saved.hub, clean);
        drop_pairing();
    }
    unlock();
}

void foil_hub_pair_begin(void)
{
    lock();
    const bool busy = net.hub == FOIL_HUB_ASKING || net.hub == FOIL_HUB_WAITING || net.hub == FOIL_HUB_READY;
    if (!net.saved.hub[0]) {
        say("No hub address.");
    } else if (!busy) {
        /* "Try again" after a hub that did not answer keeps the pairing; only a refused one is redone. */
        if (net.saved.token[0] && net.hub == FOIL_HUB_DENIED) drop_pairing();
        net.error[0] = 0;
        net.hub = FOIL_HUB_ASKING;
        net.pair_wanted = true;
        net.pair_until = port_us() + PAIR_LIMIT_S * 1000000LL;
    }
    unlock();
}

const char *foil_hub_pair_qr(void)
{
    static char out[256];
    return lend(out, sizeof out, net.pair_qr);
}

const char *foil_hub_pair_code(void)
{
    static char out[16];
    return lend(out, sizeof out, net.pair_code);
}

/* The pairing goes, the address stays: the screen offers to connect again right away, and
   the setup page is where another address is typed. */
void foil_hub_forget(void)
{
    lock();
    drop_pairing();
    unlock();
}

const char *foil_hub_error(void)
{
    static char out[160];
    return lend(out, sizeof out, net.error);
}
