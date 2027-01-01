/* A value out of somebody else's answer, and what is kept of what the owner typed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "app.h"
#include "foil_app.h"
#include "own.h"
#include "port.h"
#include "weather.h"
#include "widget_net.h"

static int failures;
#define CHECK(good, words) ((good) ? (void) 0 : (void) (failures++, printf("WRONG %s\n", words)))

static int64_t now = 1000000;
int64_t port_us(void) { return now; }
static char home[64] = "/tmp/foil-own-XXXXXX";
const char *port_data_dir(void) { return home; }

foil_settings_t foil_settings;
const foil_city_t foil_cities[FOIL_CITIES] = {{"Seoul", 3757, 12698}};

static struct { char url[300], auth[500]; const char *says; int status, count; } net = {.status = 200};
static foil_fetch_t *start(const char *method, const char *url, const char *lines, const char *auth, const void *body, size_t size, bool stream)
{
    (void) method, (void) lines, (void) body, (void) size;
    snprintf(net.url, sizeof net.url, "%s", url);
    snprintf(net.auth, sizeof net.auth, "%s", auth);
    net.count++;
    return (foil_fetch_t *) &net;
}
static void look(foil_fetch_t *f, foil_http_res_t *out, void *body, size_t max)
{
    (void) f;
    size_t n = net.says ? strlen(net.says) : 0;
    if (n > max) n = max;
    if (n) memcpy(body, net.says, n);
    *out = (foil_http_res_t) {.state = net.says ? FOIL_HTTP_DONE : FOIL_HTTP_ERROR, .status = net.status, .copied_len = (int) n};
}
static void end(foil_fetch_t *f) { (void) f; }
static const foil_app_net_t NET = {start, look, end, NULL};
const foil_app_net_t *foil_widget_net(void) { return &NET; }

static bool finds(const char *text, const char *path, const char *want)
{
    char out[80];
    return foil_own_find(text, path, out, sizeof out) == (want != NULL) && !strcmp(out, want ? want : "");
}

int main(void)
{
    static const char SKY[] = "{\"name\":\"Seoul\", \"main\":{\"temp\":-3.4567,\"ok\":true},\"list\":[{\"v\":1},{\"v\":\"two \\\"x\\\"\"}],\"none\":null,\"a/b\":5,\"big\":1.5e9}";
    char path[96], value[80];
    CHECK(finds(SKY, "name", "Seoul") && finds(SKY, "main/temp", "-3.46") && finds(SKY, "main/ok", "On") && finds(SKY, "list/1/v", "two \"x\""), "values are found");
    CHECK(finds(SKY, "list/2/v", NULL) && finds(SKY, "main", NULL) && finds(SKY, "none", NULL) && finds(SKY, "main/temp/x", NULL) && finds(SKY, "", NULL), "what is no value is none");
    CHECK(finds("  42 \nrest", "", "42") && finds("<html>", "", NULL) && finds("", "", NULL) && finds("\"hi\"", "", "hi"), "a line of text is one");
    CHECK(finds("{\"a\":{\"b\":", "a/b", NULL) && finds("[1,2", "5", NULL) && finds("{", "a", NULL), "a torn answer is no trouble");
    CHECK(finds(SKY, "name,main/temp", "Seoul\n-3.46") && finds(SKY, "name,nope", NULL) && finds("[{\"a\":1},{\"a\":2}]", "-1/a", "2") && finds("[]", "-1", NULL), "two of them, and the last of a list");
    int n = 0;
    while (foil_own_nth(SKY, n, path, sizeof path, value, sizeof value)) {
        char again[80];
        CHECK(foil_own_find(SKY, path, again, sizeof again) && !strcmp(again, value), path);
        n++;
    }
    CHECK(n == 6, "all that can be shown are offered");
    char *torn = strdup(SKY);
    for (size_t cut = strlen(SKY); cut-- > 0;) {
        torn[cut] = 0;
        for (int i = 0; foil_own_nth(torn, i, path, sizeof path, value, sizeof value); i++) {}
    }
    free(torn);

    if (!mkdtemp(home)) return 2;
    snprintf(path, sizeof path, "%s/config", home);
    mkdir(path, 0777);
    CHECK(foil_own_state(0) == FOIL_OWN_UNSET && !foil_own_set(0, FOIL_OWN_URL, "ftp://x.org/") && !foil_own_set(0, FOIL_OWN_URL, "a b.org") && !foil_own_set(0, FOIL_OWN_URL, "https://me@x.org/"), "only addresses are taken");
    CHECK(foil_own_set(0, FOIL_OWN_URL, "api.example.org/v1") && !strcmp(foil_own_get(0, FOIL_OWN_URL), "https://api.example.org/v1"), "the way to it is added");
    CHECK(foil_own_set(1, FOIL_OWN_URL, "192.168.0.9:8123/api") && !strcmp(foil_own_get(1, FOIL_OWN_URL), "http://192.168.0.9:8123/api"), "at home without a certificate");
    CHECK(foil_own_set(0, FOIL_OWN_TOKEN, "secret") && !strcmp(foil_own_get(0, FOIL_OWN_TOKEN), "1"), "a token is taken and not told");
    CHECK(!foil_own_set(0, FOIL_OWN_TOKEN, "a\r\nX: y"), "no second line");
    net.says = SKY;
    foil_own_tick();
    CHECK(!net.count, "nobody wants it, nobody asks");
    foil_own_want(0);
    foil_own_tick(), foil_own_tick();
    CHECK(net.count == 1 && !strcmp(net.auth, "Authorization: Bearer secret") && foil_own_state(0) == FOIL_OWN_NO_VALUE, "it asks with the token");
    CHECK(foil_own_choice(0, 1, path, sizeof path, value, sizeof value) && !strcmp(path, "main/temp"), "there is something to choose");
    CHECK(foil_own_set(0, FOIL_OWN_PATH, path) && foil_own_state(0) == FOIL_OWN_READY && !strcmp(foil_own_value(0), "-3.46"), "chosen, it is there at once");
    now += 61 * 1000000ll;
    foil_own_want(0);
    foil_own_tick(), foil_own_tick();
    float past[4];
    CHECK(net.count == 2 && foil_own_past(0, past, 4) == 1 && past[0] < -3.4f, "numbers are remembered");
    foil_own_want(0);
    foil_own_tick();
    CHECK(net.count == 2, "not again before its time");
    net.says = NULL;
    now += 301 * 1000000ll;
    foil_own_want(0);
    foil_own_tick(), foil_own_tick();
    CHECK(foil_own_state(0) == FOIL_OWN_AWAY && foil_own_value(0)[0], "away, the old value stays");
    CHECK(foil_own_set(0, FOIL_OWN_URL, "https://api.example.org/v2") && foil_own_get(0, FOIL_OWN_TOKEN)[0], "the same server keeps the token");
    CHECK(foil_own_set(0, FOIL_OWN_URL, "https://api.example.org.evil.net/v2") && !foil_own_get(0, FOIL_OWN_TOKEN)[0], "another does not get it");
    foil_own_clear(0);
    CHECK(foil_own_state(0) == FOIL_OWN_UNSET && foil_own_get(1, FOIL_OWN_URL)[0], "one goes, the other stays");
    char from[60];
    const char *group, *name;
    int ready = 0;
    for (; (name = foil_own_ready(ready, &group, from, sizeof from)); ready++) {
        foil_own_take_ready(2, ready, name);
        CHECK((ready || group) && strchr(from, '.') && !strncmp(foil_own_get(2, FOIL_OWN_URL), "http", 4), name);
        net.url[0] = 0;
        foil_own_ask(2);
        CHECK(net.url[0] && !strpbrk(net.url, "{} ") && !strchr(foil_own_get(2, FOIL_OWN_UNIT), '{') && !strchr(foil_own_get(2, FOIL_OWN_PATH), '{'), net.url);
        if (getenv("FOIL_LIST")) printf("%s\t%s\t%s\t%s\n", net.url, foil_own_get(2, FOIL_OWN_PATH), foil_own_get(2, FOIL_OWN_UNIT), name);
    }
    CHECK(ready > 30, "the list is there");
    CHECK(foil_own_take_share(2, " 005930 ") && strstr(foil_own_get(2, FOIL_OWN_URL), "/stock/005930/basic") && !strcmp(foil_own_get(2, FOIL_OWN_PATH), "closePrice"), "a Korean share");
    CHECK(foil_own_take_share(2, "brk-b") && strstr(foil_own_get(2, FOIL_OWN_URL), "/chart/BRK-B?range=1d&"), "another");
    CHECK(!foil_own_take_share(2, "") && !foil_own_take_share(2, "a/b") && !foil_own_take_share(2, "AAAAAAAAAAAAAAAAA") && !foil_own_take_share(2, "%s"), "no code");
    CHECK(finds("{\"closePrice\":\"179,100\"}", "closePrice", "179,100"), "as it writes its price");
    const struct { const char *says, *path, *shown; int past; } well[] = {
        {"[{\"trade_price\":66367000.00000000}]", "0/trade_price", "66,367,000", 1}, {"{\"t\":\"2026-12-28T07:46\"}", "t", "07:46", 0},
        {"{\"t\":\"2026-12-28\"}", "t", "2026-12-28", 0}, {"981998", "", "981,998", 1}, {"{\"a\":\"48146.97\"}", "a", "48,146.97", 1}, {"{\"a\":-1234567}", "a", "-1,234,567", 1}, {"1234", "", "1234", 1},
        {"{\"m\":5.1,\"p\":\"Chile\"}", "m,p", "5.1\nChile", 0},
    };
    for (size_t i = 0; i < sizeof well / sizeof *well; i++) {
        float was[4];
        foil_own_clear(3);
        foil_own_set(3, FOIL_OWN_URL, "https://x.org/a"), foil_own_set(3, FOIL_OWN_PATH, well[i].path);
        net.says = well[i].says;
        foil_own_ask(3), foil_own_tick();
        CHECK(!strcmp(foil_own_value(3), well[i].shown), foil_own_value(3));
        CHECK((foil_own_past(3, was, 4) > 0) == well[i].past || well[i].past == 0, well[i].shown);
    }
    printf("own: %d wrong\n", failures);
    return failures != 0;
}
